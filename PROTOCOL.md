# TalonPath-8 diagnostic protocol 0.1

This contract describes the supplied **0.1.1-diag** source. It is an internal,
single-board engineering interface, not the final saleable product protocol.
Hardware compatibility is REVA.4 only. The first image has no chain control.

## Transport and framing

- Native USB CDC ACM; require DTR asserted. Use 115200, 8 data bits, no parity,
  1 stop bit, and no RTS/CTS, DSR/DTR or XON/XOFF flow control. DTR assertion is
  separate from DSR/DTR flow control. Line-coding settings are accepted as CDC
  metadata and do not determine USB transfer speed in this application.
- Open the port, assert DTR, and wait for `EVENT LINK_READY` before transmitting.
  The adapter discards its currently received USB OUT bank on each new session;
  that does not cancel requests still buffered by the host or in transit. The
  host must discard outstanding requests and stale replies, and must not
  automatically replay SELECT after reconnecting. Set DTR low and high again
  if establishing a fresh session is necessary.
- Send uppercase ASCII commands terminated by LF. CRLF is also accepted.
  CR alone does not terminate a command. A partial line expires after 1000 ms
  without another byte and is discarded through the next LF.
- Maximum payload is 63 bytes before LF (including an optional CR). An
  overlong frame is discarded completely through LF; a valid-looking prefix
  is never executed. Blank lines are ignored. Other control/non-ASCII bytes
  reject the whole frame. Spaces are significant; use exactly the forms below.
- Responses end in CRLF. Send one command at a time. `SELECT` has an acceptance
  reply and a later completion reply; queries can be used while it is pending.
  There are no request IDs in this diagnostic protocol.

## Startup and session banner

Once USB is configured and the host asserts DTR, each new session emits:

1. `EVENT ID ...` with the same identity fields as `ID?`.
2. `EVENT STATE ...` with the same state fields as `STATE?`.
3. `EVENT LINK_READY` last, after the banner has been queued.

The host reads through LINK_READY before sending commands. The banner repeats
on reconnect and reports any existing fault. It does not depend on a command
being sent. A board powered before the COM port is open waits for a host session;
it cannot guarantee delivery of a message at the instant of physical power-up.

## Commands

| Request | Response and effect |
|---|---|
| `ID?` | `OK ID MODEL=TalonPath-8 HW=REVA.4 FW=0.1.1-diag PROTO=0.1 INDEX=0 CHANNELS=8 CHAIN=UNSUPPORTED SERIAL=UNPROVISIONED RESET=xx`. `RESET` is the captured MCU reset-flags byte in hex. INDEX is the startup-sampled jumper index, not a serial number. |
| `STATE?` | `OK STATE MODE=... CMD_CH=... PENDING=... CMD_INHIBIT=... FAULT=... LEASE_MS=... CONTACTS=UNVERIFIED`. This is software command state, never physical contact confirmation. |
| `SELECT n` | Decimal channel 1..8. A new selection returns `OK ACCEPTED SELECT n`, then `OK COMPLETE SELECT n` after the provisional intervals. Repeating the already selected channel completes immediately without cycling it. Leading zeroes are accepted; signs, suffixes and spaces are not. |
| `OPEN ALL` | Immediately commands PB0 high, cancels any pending make and ends the selection lease. Returns `OK COMPLETE OPEN ALL`. An existing fault remains latched. |
| `KEEPALIVE` | While a selection is active or pending, restarts its 5000 ms lease and returns `OK KEEPALIVE`. Otherwise returns `ERR IDLE`. |
| `CLEAR FAULT` | Commands inhibit, cancels pending work and returns to OFF; does not restore a selection. Returns `OK COMPLETE CLEAR FAULT`. An unstable/invalid sampled ID cannot be cleared without a valid new startup. |
| `PING` | `OK PONG`. Does not refresh the selection lease. |

**`OPEN ALL` completion means the inhibit command has been applied. It does
not mean contacts have mechanically released.** Likewise, `SELECT`
completion means the provisional firmware intervals have elapsed; it does
not prove electrical continuity or measurement settling.

## Commanded states and timing

**Pending policy decision:** this revision retains the inherited five-second
host timeout. The CD74HC238 decoder does not need refresh commands. KEEPALIVE
is a software policy for detecting a stalled host while USB remains connected;
removing the mandatory timeout is proposed but has not yet been approved.

1. Startup: PB0 high, OFF, no saved relay selection restored. Index 0 permits
   standalone selection; indices 1..3 report `ERR CHAIN_UNSUPPORTED` on SELECT.
2. SELECT: inhibit first, write PB4/PB5/PB6 to `n-1`, enter RELEASE_WAIT.
3. At least **50 ms** later: command PB0 low and enter OPERATE_WAIT.
4. At least another **50 ms** later: enter SELECTED and send completion.
5. OPEN ALL, link loss, lease expiry or transport fault cancels pending selection.

The 50/50 ms constants are **provisional diagnostic values**. EE/PCB must
measure actual release, bounce and operate behavior with the installed relay
suppression before any switching timing is qualified or advertised. A late
main-loop pass extends a guard interval; it never skips the operate interval.

There is only one selected local channel. Requesting a different channel while
selection is pending returns `ERR BUSY` without changing it. Repeating the same
pending SELECT returns acceptance and refreshes its lease without restarting
switching. Repeating the same already selected channel returns completion and
refreshes the lease without cycling the relay.

The lease begins when SELECT is accepted. Only a valid accepted SELECT for
that pending/current selection or KEEPALIVE renews it. ID?, STATE?, PING,
malformed commands and rejected SELECT requests do not. At expiry, the board
commands inhibit and latches HOST_TIMEOUT. A KEEPALIVE arriving at or after
expiry cannot revive the selection. The host must clear the fault and submit
a new SELECT deliberately.

## Faults and errors

| Response or fault | Meaning / recovery |
|---|---|
| `ERR RANGE` | Invalid SELECT parameter; no change to the existing command. |
| `ERR SYNTAX` | Unknown or malformed command; no change. |
| `ERR BUSY` | A different selection is pending; wait for completion or OPEN ALL. |
| `ERR CHAIN_UNSUPPORTED` | Nonzero sampled board index; this image cannot act as a follower. |
| `ERR FAULT` | A fault is latched; inspect STATE?, correct the cause and CLEAR FAULT. |
| `ERR IDLE` | KEEPALIVE without an active selection lease. |
| `ERR FRAME_LONG` / `ERR FRAME_CHAR` | Entire input frame rejected. Next frame starts after LF. |
| `ERR FRAME_TIMEOUT` | Partial frame expired; send LF to resynchronize before a new command. |
| `HOST_TIMEOUT` | Selection lease expired; inhibit commanded. An asynchronous `ERR HOST_TIMEOUT` is sent if connected. |
| `LINK_LOSS` | A CDC session ended while a channel was selected or transitioning: DTR low, USB reset/disconnect/suspend. Inhibit commanded; reconnect does not clear the fault. An already-off session closes normally; an existing fault is preserved. |
| `TRANSPORT` | Adapter overflow or endpoint/transport error. Inhibit commanded. Drain responses, inspect the error and explicitly recover. |
| `INVALID_ID` | ID sampling did not yield a stable supported index. Inhibit remains commanded; correct jumpers and reset. |

The host must treat a timeout or lost reply as an uncertain transaction,
request OPEN ALL when communication permits, and inspect the board. A missing
reply is not evidence that a relay is open. Firmware has no feedback for
JP1/JP2, coil supply, relay contacts or contact welding.

For graceful shutdown after a selection, the supplied utility sends OPEN ALL,
waits for its acknowledgment, then deasserts DTR and closes the port. The
acknowledgment confirms commanded inhibit, not physical contact release. Even
if that request times out or is interrupted, the utility attempts to lower DTR
and close. A generic terminal's close operation does not itself send OPEN ALL;
firmware inhibits when it observes DTR loss or another supported USB-loss event.

## Minimal exercise

With EE/PCB having authorized controlled relay testing, wait for LINK_READY:

```text
ID?
STATE?
CLEAR FAULT
OPEN ALL
SELECT 1
# Wait for OK COMPLETE SELECT 1. The lines beginning # are explanations,
# not commands. EE/PCB verifies the expected physical channel separately.
KEEPALIVE
STATE?
OPEN ALL
```

KEEPALIVE must recur before 5000 ms if a selected channel needs to remain
commanded. Opening a new terminal session does not authorize clearing an
existing fault automatically. Do not use this image to connect multiple
boards into a common analog mux.
