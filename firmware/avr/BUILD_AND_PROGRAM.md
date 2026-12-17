# Target build and programming handoff

This is ATmega32U4 REVA.4 diagnostic firmware. It contains a native USB CDC
implementation using LUFA 170418 and no Arduino core or bootloader. The
initial image implements one eight-channel board; it does not implement the
chain proposal. Hardware bring-up and electrical acceptance belong to EE/PCB.

## Build

The package vendors LUFA 170418 under `third_party/lufa/LUFA`; its license is
retained, with a small local compatibility patch described in
`docs/LUFA_COMPATIBILITY.md`. Install an AVR-GCC/avr-libc/binutils toolchain and GNU Make. The
verified toolchain version and build evidence are recorded by the package
release notes. An AVR-GCC compiler is required; a desktop GCC does not produce
ATmega32U4 firmware.

From `firmware/avr`, run the following only for privately operated engineering
prototypes that remain in the lab:

```sh
make BENCH_PRIVATE_TEST=1
```

If the toolchain is not on PATH, add
`AVR_PREFIX=/absolute/path/to/avr/bin/avr-` to the command. This produces
`build/talonpath8-diag.elf`, `.hex`, and `.map`. The Makefile builds but does not
flash, alter fuses, or connect to a programmer.

The current image builds with Microchip AVR 8-bit GNU Toolchain 4.0.0_52,
GCC 15.1.0. Recorded builds ran on Linux. On Windows, the existing Makefile
requires GNU Make and a POSIX-capable shell supplying `mkdir` and `rm`; the
compiler ZIP and MPLAB registration alone do not establish that environment.
An MSYS2 shell is a documented option. From the package root in that shell:

```sh
export PATH="/c/Falcon/Tools/AVR-GCC-4.0.0/bin:$PATH"
avr-gcc --version
make -C firmware/avr BENCH_PRIVATE_TEST=1
```

This uses the installed Windows AVR compiler. Check the shell/Make prerequisite
and verify the build locally before treating the Windows setup as complete.
The standard size output reports `text`, `data`, and `bss`: flash is text+data,
and static SRAM is data+bss for this application. Stack remains additional.

`BENCH_PRIVATE_TEST=1` explicitly uses pid.codes test VID:PID `1209:0001`, a
private testing identity, and labels the USB product PRIVATE DIAG. It is not a
Falcon production allocation. Do not distribute, sell, or ship devices using
that identity. Before external deployment, obtain an authorized allocation and
build with `make USB_VID=0x.... USB_PID=0x....` instead. The build refuses to
silently invent or borrow an identifier. See <https://pid.codes/1209/0001/>.

The device has **no USB serial string** and reports SERIAL=UNPROVISIONED through
the protocol. Do not treat the jumper index as an immutable serial number.

## Programmer handoff

Use the purchased PG164110 MPLAB PICkit Basic and AC31S18A AVR Programming
Adapter. Connect the adapter's J3 SPI header to the board's J4 ISP header using
the six-pin ribbon cable, matching the actual pin-1 markings. Pins 1 through 6
are MISO, target voltage, SCK, MOSI, RESET and GND. Record the installed tool
software version. Microchip lists ATmega32U4 support; exact installed-extension
SPI settings and target readback remain to be verified.

EE/PCB should first establish its permitted target-power and programming setup.
The design provides J3 JTAG and J4 ISP. The board's normal target power is
external 7-30V at J1; USB does not power its 5V rail. The programmer target
voltage connection references that rail; PICkit Basic cannot supply target power.
Keep JP1 COIL and JP2 RUN open during initial programming and
software checks. Fitting operating jumpers and energizing the board are
EE/PCB-controlled steps.

Before writing, read and retain the device identity and current flash/fuse/
lock configuration using the chosen tool. Verify the ATmega32U4-AU target,
actual 16MHz crystal clock path and intended reset vector/boot configuration.
The source sets the CPU prescaler to 1; this does not select the oscillator
fuses. Review JTAGEN, HWBE, BOOTRST/boot section, CKSEL/SUT and brownout settings
against the actual programming method and datasheet. **No unreviewed fuse bytes
are supplied.** Do not copy a Leonardo/Caterina configuration; its PB0 RX LED
activity conflicts with this board's inhibit input.

The linked application starts at flash address zero. A programmed BOOTRST or
existing bootloader can intercept reset before this application executes. The
initial `.init3` inhibit guarantee begins when this application starts; it does
not certify an unknown bootloader. Confirm the reset path before fitting RUN.
Program and verify the exact `.hex`, record its SHA-256, then record the
reported firmware version and reset flags. Physical programming and readback
have not been executed by a software compilation.

## USB session and bench observations

Use a CDC serial terminal with DTR asserted; a nominal 115200 8N1 setting is
convenient, although the link is native USB and has no UART baud timing.
Use no hardware or software flow control; explicitly assert DTR. Opening the
port emits `EVENT ID ...`, `EVENT STATE ...`, then `EVENT LINK_READY`. Wait for
that final line before sending commands. The adapter discards the bytes currently banked
in its receive endpoint at the DTR session boundary. That does not flush
host-side or in-flight USB requests. The host must cancel pending commands,
discard stale responses, and wait for LINK_READY before starting fresh
requests. Do not automatically replay a timed-out selection across sessions.
This diagnostic protocol has no transaction/session tokens.

The adapter services USB in the main loop, processes at most 16 receive bytes
per pass, and sends only when an IN endpoint is available. A 512-byte transmit
queue avoids blocking relay leases when the host stops reading. Queue overflow
immediately inhibits outputs, latches TRANSPORT, and subsequently reports
`ERR TRANSPORT`; a complete response may have been lost. Treat it as a failed
transaction, inspect STATE, and explicitly recover before selecting again.
The host should process one request at a time and continue reading responses.

USB reset, disconnect, suspend, or DTR falling immediately asserts PB0 in the
event path. The core cancels pending switching and latches LINK_LOSS if a
channel was selected or transitioning. Closing while already off creates no
new fault; an existing fault is preserved. Reopening the port does not clear that fault or
restore a channel. After USB suspend, close and reopen the port to assert DTR
again. `CLEAR FAULT` leaves the decoder inhibited; selection is a separate
command. The HAL rechecks live link state atomically before driving PB0 low.

Timer1 produces the nominal 1ms timebase and a 250ms watchdog supervises the
main loop. These values depend on the verified 16MHz target clock. Watchdog
reset returns through inhibited startup; RESET reports the captured MCUSR
bits. A heartbeat on PE6 toggles every 500ms; it indicates running code and
does not represent relay position.

The USB configuration declares self-powered operation and 2mA maximum VBUS
consumption for the sensing/protection path. Actual VBUS draw, enumeration on
the intended operating systems, suspend behavior, physical contact timing,
watchdog recovery and electrical waveforms require EE/PCB bench evidence.
