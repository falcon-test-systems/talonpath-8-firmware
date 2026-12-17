"""Host response-contract checks using a fake byte stream, not a USB device."""
import contextlib
import importlib.util
import io
from pathlib import Path
import types
import unittest
from unittest import mock

module_path = Path(__file__).parents[1] / "tools" / "talon_cli.py"
spec = importlib.util.spec_from_file_location("talon_cli", module_path)
cli = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cli)


class Port:
    def __init__(self, responses, on_read=None):
        self.responses = list(responses)
        self.writes = []
        self.timeout = 0.2
        self.on_read = on_read

    def write(self, data):
        self.writes.append(data)

    def read(self, limit):
        if self.on_read is not None:
            self.on_read()
        if not self.responses:
            return b""
        data = self.responses.pop(0)
        if len(data) > limit:
            self.responses.insert(0, data[limit:])
        return data[:limit]


class ClientTests(unittest.TestCase):
    def call(self, responses, command="SELECT 1", expected="OK COMPLETE SELECT 1"):
        port = Port(responses)
        with contextlib.redirect_stdout(io.StringIO()):
            result = cli.TalonClient(port).request(command, expected, timeout=0.01)
        return result, port

    def test_acceptance_is_not_completion(self):
        result, port = self.call([b"OK ACCEPTED SELECT 1\r\n", b"OK COMPLETE SELECT 1\r\n"])
        self.assertEqual(result, "OK COMPLETE SELECT 1")
        self.assertEqual(port.writes, [b"SELECT 1\n"])

    def test_error_never_becomes_success(self):
        with self.assertRaises(cli.ProtocolError):
            self.call([b"ERR FAULT\r\n"])

    def test_wrong_channel_does_not_match_prefix(self):
        with self.assertRaises(cli.ProtocolError):
            self.call([b"OK COMPLETE SELECT 10\r\n"])

    def test_acceptance_without_completion_times_out(self):
        with self.assertRaises(cli.ProtocolError):
            self.call([b"OK ACCEPTED SELECT 1\r\n"])

    def test_incomplete_response_times_out(self):
        with self.assertRaises(cli.ProtocolError):
            self.call([b"OK COMPLETE SELECT 1"])

    def test_fragmented_response_survives_empty_reads(self):
        result, port = self.call([b"OK COM", b"", b"PLETE SEL", b"", b"ECT 1\r", b"\n"])
        self.assertEqual(result, "OK COMPLETE SELECT 1")
        self.assertEqual(port.timeout, 0.2)

    def test_fragmented_acceptance_then_completion(self):
        result, _ = self.call([b"OK ACC", b"EPTED SELECT 1\r", b"", b"\n",
                               b"OK COMPLETE ", b"", b"SELECT 1\r\n"])
        self.assertEqual(result, "OK COMPLETE SELECT 1")

    def test_partial_progress_does_not_extend_deadline(self):
        now = [0.0]

        def advance():
            now[0] += 0.003

        port = Port([b"OK COMPLETE SELECT 1\r\n"], on_read=advance)
        with contextlib.redirect_stdout(io.StringIO()), \
                mock.patch.object(cli.time, "monotonic", side_effect=lambda: now[0]):
            with self.assertRaisesRegex(cli.ProtocolError, "Timed out"):
                cli.TalonClient(port).request("SELECT 1", "OK COMPLETE SELECT 1", timeout=0.01)
        self.assertEqual(port.timeout, 0.2)

    def test_fragmented_overlong_response_rejected(self):
        with self.assertRaisesRegex(cli.ProtocolError, "Overlong"):
            self.call([b"OK STATE " + b"X" * 240, b"Y" * 7, b"\n"], "STATE?", "OK STATE ")

    def test_maximum_length_response_accepted(self):
        data = b"OK STATE " + b"X" * (255 - len(b"OK STATE ")) + b"\n"
        result, _ = self.call([data], "STATE?", "OK STATE ")
        self.assertEqual(len(result), 255)

    def test_non_ascii_fragment_rejected(self):
        with self.assertRaisesRegex(cli.ProtocolError, "Non-ASCII"):
            self.call([b"OK COMPLETE ", b"\xff", b"SELECT 1\n"])

    def test_fragmented_startup_banner_drained_before_commands(self):
        port = Port([b"EVENT ID MODEL=Talon", b"Path-8\r\n",
                     b"EVENT STATE MODE=OFF\r", b"", b"\nEVENT LINK_", b"READY\r\n",
                     b"OK PONG\r\n"])
        with contextlib.redirect_stdout(io.StringIO()):
            client = cli.TalonClient(port)
            client.wait_ready()
            result = client.request("PING", "OK PONG", timeout=0.01)
        self.assertEqual(result, "OK PONG")
        self.assertEqual(port.writes, [b"PING\n"])

    def run_shutdown(self, interrupt_open=False):
        actions = []
        port = mock.Mock(is_open=True)
        port.close.side_effect = lambda: actions.append("CLOSE")
        client = mock.Mock()

        def request(command, expected):
            actions.append(command)
            if command == "ID?":
                return "OK ID HW=REVA.4 FW=0.1.1-diag PROTO=0.1"
            if command == "OPEN ALL" and interrupt_open:
                raise KeyboardInterrupt()
            return expected

        client.request.side_effect = request
        fake_serial = types.SimpleNamespace(Serial=mock.Mock(return_value=port),
                                            SerialException=OSError, EIGHTBITS=8,
                                            PARITY_NONE="N", STOPBITS_ONE=1)
        with mock.patch.dict(cli.sys.modules, {"serial": fake_serial}), \
                mock.patch.object(cli, "TalonClient", return_value=client), \
                contextlib.redirect_stderr(io.StringIO()):
            result = cli.main(["--port", "COM5", "--select", "1", "--hold", "0"])
        return result, actions, port

    def test_graceful_shutdown_opens_outputs_before_close(self):
        result, actions, port = self.run_shutdown()
        self.assertEqual(result, 0)
        self.assertEqual(actions[-2:], ["OPEN ALL", "CLOSE"])
        self.assertFalse(port.dtr)

    def test_interrupt_during_open_all_still_closes_port(self):
        result, actions, port = self.run_shutdown(interrupt_open=True)
        self.assertEqual(result, 1)
        self.assertEqual(actions[-2:], ["OPEN ALL", "CLOSE"])
        self.assertFalse(port.dtr)

    def test_session_change_aborts_transaction(self):
        with self.assertRaises(cli.ProtocolError):
            self.call([b"EVENT LINK_READY\r\n"])

    def test_query_allows_expected_payload(self):
        result, _ = self.call([b"OK STATE MODE=OFF CONTACTS=UNVERIFIED\r\n"], "STATE?", "OK STATE ")
        self.assertIn("CONTACTS=UNVERIFIED", result)


if __name__ == "__main__":
    unittest.main()
