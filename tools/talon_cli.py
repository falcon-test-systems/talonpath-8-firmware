#!/usr/bin/env python3
"""Read diagnostics, or explicitly exercise one REVA.4 channel over USB CDC.

Requires pyserial. By default, only ID? and STATE? are sent.
No electrical/physical relay validation is performed by this client.
"""

from __future__ import annotations

import argparse
import sys
import time


class ProtocolError(RuntimeError):
    pass


class TalonClient:
    MAX_RESPONSE_BYTES = 256

    def __init__(self, port):
        self.port = port

    def read_line(self, deadline: float) -> str:
        data = bytearray()
        original_timeout = self.port.timeout
        try:
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise ProtocolError("Timed out waiting for the device; state is uncertain")
                # A short serial-read timeout is not an incomplete protocol line.
                # Keep collecting bytes without extending the transaction deadline.
                read_timeout = (remaining if original_timeout is None else
                                min(original_timeout, remaining))
                if self.port.timeout != read_timeout:
                    self.port.timeout = read_timeout
                byte = self.port.read(1)
                if not byte:
                    continue
                data.extend(byte)
                if len(data) > self.MAX_RESPONSE_BYTES:
                    raise ProtocolError("Overlong device response")
                if byte == b"\n":
                    try:
                        line = data.decode("ascii").strip("\r\n")
                    except UnicodeDecodeError as exc:
                        raise ProtocolError("Non-ASCII device response") from exc
                    data.clear()
                    if line:
                        print(f"< {line}", flush=True)
                        return line
                elif len(data) == self.MAX_RESPONSE_BYTES:
                    raise ProtocolError("Overlong device response")
        finally:
            if self.port.timeout != original_timeout:
                self.port.timeout = original_timeout

    def wait_ready(self) -> None:
        deadline = time.monotonic() + 5.0
        while True:
            line = self.read_line(deadline)
            if line == "EVENT LINK_READY":
                return
            if line.startswith("ERR "):
                raise ProtocolError(line)

    def request(self, command: str, expected: str, timeout: float = 2.0) -> str:
        print(f"> {command}", flush=True)
        self.port.write((command + "\n").encode("ascii"))
        deadline = time.monotonic() + timeout
        while True:
            line = self.read_line(deadline)
            if line.startswith("ERR "):
                raise ProtocolError(line)
            if (line.startswith(expected) if expected.endswith(" ") else line == expected):
                return line
            if line.startswith("OK ACCEPTED SELECT "):
                continue
            if line.startswith("EVENT "):
                raise ProtocolError("USB session changed during a command")
            raise ProtocolError(f"Unexpected response to {command!r}: {line!r}")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="COM5, /dev/ttyACM0, etc.")
    parser.add_argument("--clear-fault", action="store_true",
                        help="explicitly clear a latched fault (outputs remain inhibited)")
    parser.add_argument("--select", type=int, choices=range(1, 9), metavar="1..8",
                        help="explicitly select one channel, then command OPEN ALL")
    parser.add_argument("--hold", type=float, default=2.0,
                        help="hold selected channel for 0..300 seconds; default 2")
    return parser


def main(argv=None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if not 0 <= args.hold <= 300:
        parser.error("--hold must be between 0 and 300 seconds")
    try:
        import serial
    except ImportError:
        print("Install pyserial first: python -m pip install -r tools/requirements.txt", file=sys.stderr)
        return 2

    port = serial.Serial(port=None, baudrate=115200, bytesize=serial.EIGHTBITS,
                         parity=serial.PARITY_NONE, stopbits=serial.STOPBITS_ONE,
                         xonxoff=False, rtscts=False, dsrdtr=False,
                         timeout=0.2, write_timeout=0.5)
    client = TalonClient(port)
    attempted_select = False
    failed = False
    try:
        port.dtr = False
        port.port = args.port
        port.open()
        port.reset_input_buffer()
        port.dtr = True
        client.wait_ready()
        identity = client.request("ID?", "OK ID ")
        if "HW=REVA.4 " not in identity or "FW=0.1.1-diag " not in identity:
            raise ProtocolError("This client exercise requires REVA.4 / 0.1.1-diag")
        client.request("STATE?", "OK STATE ")
        if args.clear_fault:
            client.request("CLEAR FAULT", "OK COMPLETE CLEAR FAULT")
        if args.select is not None:
            attempted_select = True
            client.request(f"SELECT {args.select}", f"OK COMPLETE SELECT {args.select}")
            end = time.monotonic() + args.hold
            next_keepalive = time.monotonic() + 1.0
            while time.monotonic() < end:
                if time.monotonic() >= next_keepalive:
                    client.request("KEEPALIVE", "OK KEEPALIVE")
                    next_keepalive = time.monotonic() + 1.0
                time.sleep(0.05)
    except (ProtocolError, OSError, serial.SerialException, KeyboardInterrupt) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        failed = True
    finally:
        try:
            if attempted_select and port.is_open:
                try:
                    client.request("OPEN ALL", "OK COMPLETE OPEN ALL")
                except (ProtocolError, OSError, serial.SerialException, KeyboardInterrupt) as exc:
                    print(f"Could not confirm the inhibit command: {exc}", file=sys.stderr)
                    failed = True
        finally:
            if port.is_open:
                try:
                    port.dtr = False
                finally:
                    port.close()
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
