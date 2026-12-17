# Firmware verification record

**Target:** TalonPath-8 REVA.4, ATmega32U4-AU, 16 MHz external crystal.
**Software:** 0.1.1-diag / diagnostic protocol 0.1.
**Record date:** 15 December 2026.
**Status:** Source reviewed, native behavior tests passed and actual AVR target
compiled. Physical programming, USB enumeration and relay operation remain
unverified. This is an internal engineering deliverable, not a product release.

## Executed checks

| Check | Result / scope |
|---|---|
| Native C compilation | Passed using `-std=c99 -O2 -Wall -Wextra -Werror -pedantic`. |
| Portable core behavior | 17 test groups passed with simulated GPIO and transport. |
| Address/undefined-behavior sanitizers | The same core tests passed with ASan and UBSan. Leak checking was disabled because the execution runtime uses tracing; the core has no dynamic allocation. |
| Python client response contract | 16 tests passed with fake byte streams and mocked shutdown; no physical USB device involved. |
| Python syntax and help | `py_compile` and CLI help completed successfully. |
| AVR target compilation/link | Passed with Microchip AVR-GCC 15.1.0 on Linux, `-mmcu=atmega32u4`, `-Os`, `-Wall -Wextra -Werror`. Windows execution remains pending. |
| Target artifacts | Intel HEX, ELF and linker map produced; exact artifact hashes are in `verification/compiled_image_manifest.json`. |
| Early startup disassembly | PB0 PORT latch is set high before its DDR is enabled. MCUSR capture and inherited watchdog disable precede C data initialization. This begins only when this application's reset path runs. |
| Source review | One-of-eight mapping, PB0 polarity, preservation of other PORTB bits, disabled I2C/internal pull-ups, commanded-state reporting and USB interrupt/main-loop gate reviewed. Actual hardware behavior still requires measurement. |

Executed command output is retained in `verification/native_tests.log`,
`verification/native_sanitizers.log`, `verification/avr_build.log` and
`verification/compiler_versions.log`.

## What the behavior tests establish

The core tests exercise inhibited startup, all eight channel mappings, address
changes only while inhibited, minimum release and operate intervals, invalid
commands without an output change, busy rejection, idempotent repeated
selection, cancellation during both transition phases, host-lease expiry,
query traffic not refreshing the lease, heartbeat expiry boundaries, overlong
and malformed frames, incomplete-frame resynchronization, link-loss recovery,
nonzero/invalid IDs, unsigned uptime rollover and delayed scheduler passes.

New core checks cover normal idle close/reopen, active/pending link loss,
preservation of existing faults, and unsolicited identity/state/ready ordering.
The startup burst observed in the tests is at most 254 bytes including CRLF;
its bounded formatting limit is 404 bytes within the 512-byte transmit queue.

The client tests check that command acceptance is not treated as completion,
errors and incorrect channel replies cannot become success, incomplete replies
and missing completion fail, session changes abort an outstanding transaction,
and state payloads are accepted only under the expected response prefix. They
also check fragmented lines with empty reads, unchanged overall deadlines,
line-length/non-ASCII rejection, startup-banner draining, graceful OPEN ALL
before close, and closure even when cleanup is interrupted.

These tests run the actual portable control code with simulated hardware.
They do not simulate USB enumeration, AVR instruction execution, the analog
signal path, relay mechanics or the electrical behavior of the PCB.

## Actual compiled image

- Compiler: `avr-gcc (AVR_8_bit_GNU_Toolchain_4.0.0_52) 15.1.0`, official
  Microchip Linux archive. It uses avr-libc and LUFA without an Arduino core
  or bootloader. The archive SHA-256 is
  `cc8682bb15f26428597499bf6e120832624a25b1062034a49fe0c77e4731cd33`.
- USB dependency: LUFA **170418**, vendored with its license and a documented
  local compatibility patch; see THIRD_PARTY.md.
- Flash use: **8,784 bytes** (26.8% of 32,768 bytes).
- Static SRAM: **1,304 bytes** (50.9% of 2,560 bytes). Remaining SRAM is not a
  measured worst-case stack margin; stack high-water measurement is outstanding.
- Nominal Timer1 tick: 1 ms at 16 MHz; watchdog configured for nominal 250 ms.
- The supplied image uses **1209:0001 only under explicit private in-house
  test mode**. It must not be used on shipped, sold or distributed devices.
- No USB serial string or unit serial has been provisioned.
- No bootloader, fuse writes, programmer invocation or automatic flashing is
  included. The linked application reset starts at flash address zero.

## EE/PCB evidence still required

1. Establish the approved programmer, target power and verified reset/clock/fuse
   configuration; program and read back the exact image.
2. Confirm native USB CDC enumeration and the LINK_READY handshake on the
   intended host OS, including DTR loss, unplug/replug, suspend and USB reset.
3. Measure startup/reset/programming GPIO states and verify no unintended
   relay drive before or during application entry.
4. Verify each channel, both contact poles, OPEN ALL, RUN/COIL gating and
   the decoder/driver path under the approved electrical test setup.
5. Measure release, bounce and operate behavior to replace the provisional
   50/50 ms timing assumptions. The installed flyback path affects release.
6. Measure host-lease and watchdog fault behavior, slow-host/TX-overflow
   behavior and the timing of physical opening after commanded inhibit.
7. Check power/startup/brownout behavior, USB VBUS current, target clock accuracy,
   main-loop timing, stack high-water usage and other hardware acceptance items
   owned by EE/PCB.

No chain switching, contact feedback, welded-contact detection, independent
interboard hardware exclusion, live insertion qualification or production
USB/unit identity is implemented or established by these results.
