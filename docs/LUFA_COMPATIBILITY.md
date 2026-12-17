# LUFA 170418 compatibility with AVR-GCC 15.1

## Scope

This is a narrow compatibility patch to the vendored LUFA 170418 USB CDC
dependency and the AVR Makefile. It retains `-Wall -Wextra -Werror`; no warning
category is disabled. It does not change the command interface, selection
lease policy, MCU pin map, application startup routine or USB event handlers.
The patch does not claim to qualify every LUFA class, host mode or target
architecture with current compilers.

## Changes and reasons

| File | Correction |
|---|---|
| `third_party/lufa/LUFA/Drivers/USB/Core/Events.h` | Remove `ATTR_CONST` from the void-returning, no-argument USB default event stub. The device-event weak aliases retain their original names and correct `void(void)` type. |
| `third_party/lufa/LUFA/Drivers/USB/Class/Device/CDCClassDevice.h` | Remove `ATTR_CONST` and declare separate signature-matched default stubs: one accepts a CDC interface pointer; the other accepts that pointer and the break-duration byte. Match the existing non-null argument annotation. |
| `third_party/lufa/LUFA/Drivers/USB/Class/Device/CDCClassDevice.c` | Define the two typed no-op stubs and explicitly mark their unused parameters. Application-supplied strong event callbacks continue to override the weak defaults. |
| `firmware/avr/Makefile` | Filter `HIDParser.c` out of LUFA's generic device source list for this CDC-only image. Replace the older toolchain-specific `avr-size -C --mcu=...` display with standard `--format=berkeley`. |

GCC requires a function alias to have the same type as its target. A function
marked `const` cannot have observable side effects, so a void-returning
function with that attribute is invalid. The original CDC weak defaults
violated both requirements. The local patch corrects their declarations
instead of suppressing `attributes`, `missing-attributes` or `attribute-alias`
diagnostics. The active stubs did not have a `naked` attribute; the application's
separate `.init3` startup routine is outside this patch. See the official
[GCC 15.1 function attribute reference](https://gcc.gnu.org/onlinedocs/gcc-15.1.0/gcc/Common-Function-Attributes.html).

The inherited generic LUFA source list also included an unused HID parser
whose copy operation triggers GCC 15.1's overlap diagnostic. The TalonPath
image exposes CDC and does not call this parser, so it is excluded from this
application's compilation. Its upstream source remains unchanged. A future
HID feature must review that implementation; this patch does not claim that
the HID warning has been repaired.

The modern Microchip toolchain's GNU `avr-size` does not implement the older
`-C` AVR summary extension. Berkeley format works in both tested toolchains.
For this application's linker layout, flash use is `text + data`, and static
SRAM is `data + bss` (including `.noinit` in the displayed bss total). The `dec`
column is their generic section total, not the flash-use figure. Section-level
`avr-size -A` output is retained to verify those totals explicitly.

## Verification

The patched working copy compiled and linked successfully with both:

- AVR-GCC **15.1.0**, Microchip AVR 8-bit GNU Toolchain **4.0.0_52**.
- AVR-GCC **7.3.0**, the original Atmel 3.6.1 / Arduino7 distribution.

Both used the same strict flags and explicit private bench USB identity.
Symbol inspection confirms that the application's USB and CDC callbacks
remain strong symbols and the unimplemented events remain weak defaults.
Disassembly confirms each retained default stub is a no-op return.

Compiler logs, section sizes, symbol tables, disassemblies and image hashes
are under `verification/approved_fixes/`. The compatibility result is a source
and build check; it does not constitute USB enumeration or hardware testing.
The parent release's final integrated build and version record take precedence
over the intermediate compatibility images in that evidence directory.

## Windows build recommendation

Use the Windows AVR toolchain already installed, together with GNU Make in a
POSIX-capable shell that provides `/bin/sh`, `mkdir` and `rm`. An MSYS2 shell
is a practical choice; see [MSYS2 documentation](https://www.msys2.org/docs/what-is-msys2/).
No IDE or new build system is required. The following is a proposed Windows
invocation; the recorded compiler checks above ran on Linux, not Windows.

From the extracted package root in that shell, put the actual Windows
toolchain's `bin` directory on the current session's PATH, for example:

```sh
export PATH="/c/Falcon/Tools/AVR-GCC-4.0.0/bin:$PATH"
avr-gcc --version
make -C firmware/avr BENCH_PRIVATE_TEST=1
```

Replace the example directory with the installed toolchain's path. Adding its
directory to PATH also avoids an unquoted compiler-prefix path containing
spaces in a make recipe. Use the AVR subdirectory target directly for firmware;
the package-root default target runs desktop software tests and requires their
separate host tools.

These commands build the private engineering image only. The explicit private
test flag remains unsuitable for a sold or distributed device. Programming,
fuse changes and installation are separate actions and are not performed by
the Makefile.
