# Python diagnostic client

Requires Python 3.9+ and [pySerial 3.5](https://pypi.org/project/pyserial/3.5/).
Install the pinned optional host dependency with
`python -m pip install -r tools/requirements.txt` in your preferred Python
environment. It is not a dependency of the firmware target build.

Read identity and commanded state only:

```bash
python tools/talon_cli.py --port COM5
```

After EE/PCB authorizes controlled relay testing, clear a previous link-loss
fault, select channel 3, hold it for two seconds, then command all off:

```bash
python tools/talon_cli.py --port COM5 --clear-fault --select 3 --hold 2
```

Use your actual COM-port name. The client prints the unsolicited identity/state
banner, waits for the final `EVENT LINK_READY`, checks the target hardware/firmware
identifiers and prints all requests/responses.
It sends KEEPALIVE at approximately one-second intervals only during an
explicitly requested hold. A `finally` block attempts OPEN ALL after any
selection attempt, including an error. This is not proof that contacts opened.

The default command performs no selection or fault clear. `--clear-fault` is
an explicit user action, not automatic recovery. Closing the serial session
deasserts DTR. An already-off session closes without creating a fault; loss
while selected or transitioning still inhibits and latches LINK_LOSS. Existing
faults remain visible. The client attempts DTR deassertion and closure even if
its OPEN ALL cleanup request is interrupted. An acknowledgment does not prove
that mechanical contact release has completed.

The connection uses 115200, 8-N-1, no flow control and explicitly asserted DTR.
The client buffers fragmented replies across short serial-read timeouts until
the original command deadline. Partial progress does not extend that deadline;
overlong and non-ASCII responses still fail.

Client syntax and response handling have been checked locally; USB operation
requires the physical board and remains unverified. Never regard the client
transcript as an electrical acceptance result.
