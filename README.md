# TalonPath-8 REVA.4 - initial firmware handoff

**Falcon Test Systems | 0.1.1-diag | 15 December 2026**

This package contains the revised single-board engineering firmware, command
reference, build/programming handoff and recorded software checks. Hardware
bring-up and electrical acceptance remain with EE/PCB.

The actual ATmega32U4 image has been compiled. The portable control logic and
host response handling have been tested with simulated interfaces. The image
has not yet been flashed to a prototype or verified against physical USB,
GPIO, relay contacts, or timing. The five-second host timeout remains unchanged
pending an owner decision; it is a software policy, not a decoder requirement.

## Start here

| File | Purpose |
| --- | --- |
| `CHANGELOG.md` | Approved changes in this revision and the remaining timeout decision |
| `docs/SPECIFICATION.md` | Editable source of the specification/checklist |
| `firmware/avr/BUILD_AND_PROGRAM.md` | Exact target build, USB session behavior and programming handoff |
| `PROTOCOL.md` | Command grammar, exact response meanings, asynchronous completion and fault behavior |
| `VALIDATION.md` | Executed tests and checks; physical validation still required |
| `tools/README.md` | Python utility instructions |
| `verification/` | Logs, image hashes, dependency manifest and independent hardware-interface review |

This repository contains source, dependencies, documentation and verification
records. Building creates `firmware/avr/build/talonpath8-diag.hex`, with its ELF
and map alongside it; Git ignores that generated directory. The separate
engineering ZIP contains the already compiled image. **That image uses a
private-test USB identity and must remain in-house.** See the identity
restrictions below.

Verification hashes describe the recorded engineering archive and build. They
are not a checksum inventory of a Git checkout, whose text line endings may
differ on Windows. The archive checksum file is kept with the engineering ZIP.

## What the initial firmware does

- Uses native USB CDC through LUFA on the actual ATmega32U4/16 MHz target.
- Inhibits the decoder at application startup; PB0 HIGH means inhibit.
- Implements `ID?`, `STATE?`, `OPEN ALL`, `SELECT 1` through `SELECT 8`,
  `KEEPALIVE`, `CLEAR FAULT` and `PING`.
- Selects one two-pole channel at a time. Both pins of a selected channel
  switch together; arbitrary multiple-relay masks are not supported by this
  board's decoder topology.
- Uses provisional 50 ms release and 50 ms operate intervals and a finite
  5-second host lease, whose removal is proposed. EE/PCB must measure actual contact timing.
- Reports commanded state, not verified contact state. JP1/JP2 and coil power
  cannot be read by the MCU.
- Starts with I2C disabled. Only index 0 may select; nonzero indices report
  `CHAIN_UNSUPPORTED`. The 32-channel chain is specified but not implemented
  in this initial diagnostic image.
- Sends identity and state automatically on each host session, then LINK_READY.
- Inhibits on host-session loss and never automatically restores a selection.
  Closing while already off creates no fault; losing an active selection still
  latches LINK_LOSS. Existing faults survive reconnects.

## First use with EE/PCB

1. Read the specification and build/programming handoff. EE/PCB establishes
   its electrical setup and verifies the actual programmer, clock and reset
   configuration before programming the application-only image.
2. Begin with one board and the design's initial operating gates open. EE/PCB
   decides when the operating caps can be fitted for controlled relay tests.
3. Open the USB COM port with DTR asserted and wait for `EVENT LINK_READY`.
   Read `ID?` and `STATE?`. Opening/closing the COM session can inhibit an
   existing selection; this is not passive monitoring of another controller.
4. Follow the firmware exercise table. Keep a transcript and have EE/PCB
   record the actual electrical/contact observations separately from replies.

The Python client defaults to identity/state queries and makes no automatic
channel selection. Explicitly exercising a channel:

```sh
python -m pip install -r tools/requirements.txt
python tools/talon_cli.py --port COM5 --clear-fault --select 3 --hold 2
```

Use the actual port name. This command explicitly clears a prior fault,
selects channel 3, maintains its lease for two seconds, then requests OPEN ALL
and closes the session. It requires the physical board. The protocol and
client documents explain completion, timeouts and recovery.

## Build and verification

For host-side tests, run `make test` with a native C compiler and Python. To
rebuild the MCU image, use the instructions under `firmware/avr/` and the
appropriate AVR toolchain. No build target flashes hardware or writes fuses.
LUFA 170418 is vendored with a documented local GCC compatibility patch.
pySerial 3.5 is the optional host dependency. Current compiler checks ran on
Linux; the Windows build/programming workflow still needs a check on the PC.

Recorded results: **17 core behavior groups passed**, those same groups
passed ASan/UBSan, and **16 Python client tests passed**. The Microchip AVR-GCC
15.1.0 build uses 8,784 bytes of flash and 1,304 bytes of static SRAM. Stack use is additional
and remains unmeasured on hardware. See `VALIDATION.md` for scope and evidence.

## Private-test identity and production scope

The compiled image was built with explicit `BENCH_PRIVATE_TEST=1`, using
pid.codes `1209:0001`. That allocation is for private in-house testing only;
it is not a Falcon production allocation. Its owner prohibits redistributed,
sold or manufactured devices using it: <https://pid.codes/1209/0001/>.
Do not include this image in a PCBA manufacturing package.

Source supports an explicitly supplied authorized VID/PID for later builds.
Changing the USB identity alone does not qualify the firmware for shipment.
Product release additionally requires the applicable chain implementation,
provisioned unit identity, qualified timing, agreed update/recovery process
and completed hardware/software acceptance described in the specification.

## Source basis and dependency notices

The firmware map was checked against a fresh export of the native REVA.4
schematic and its saved verification netlist; the assignments agree. Source
hashes and the review limits are preserved in `verification/`. The original
hardware review package remains the design authority.

LUFA's license is retained at `third_party/lufa/LUFA/License.txt`. The optional
pySerial dependency is obtained separately. See `THIRD_PARTY.md`.
