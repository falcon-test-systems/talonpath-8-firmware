# Dependencies and notices

## LUFA 170418

Upstream: https://github.com/abcminiuser/lufa/tree/LUFA-170418

LUFA 170418 is retained under `third_party/lufa/LUFA` together with
`License.txt`, with a small local compatibility patch for current AVR-GCC.
The patch removes invalid `const` annotations on void event stubs and gives
the CDC weak-alias targets matching parameter lists. The application Makefile
also excludes the unused HID report parser from this CDC-only build.

The exact three modified LUFA files and the rationale are documented in
`docs/LUFA_COMPATIBILITY.md`; the recorded patch and compiler evidence are in
`verification/approved_fixes/`. This is not an upstream LUFA version upgrade.
Original downloaded archive hashes remain in
`verification/dependency_download_manifest.json` and identify the upstream
archive, not the subsequently patched source tree.

LUFA's copyright, permission notice and warranty disclaimer remain intact
and must remain with copies and supporting documentation in accordance with
its license. The Falcon application uses BOARD_NONE and no LUFA board LED
driver.

## AVR toolchain

The compatibility patch has been built with AVR-GCC 15.1.0 from Microchip's
AVR 8-bit GNU Toolchain 4.0.0_52 and with the previously used AVR-GCC 7.3.0
from the official Arduino-hosted AVR-GCC 7.3.0-atmel3.6.1-arduino7
distribution. Toolchains are not included in this package. The latter
distribution name does not mean the firmware uses Arduino's core or
bootloader. Compiler output/version evidence is retained under
`verification/approved_fixes/`; the original release evidence remains under
`verification/`. See the current validation record for the final release build.

## Optional host dependency

The Python client uses pySerial 3.5, pinned in `tools/requirements.txt`, and
Python's standard library. pySerial is not vendored. Its official
documentation is https://pyserial.readthedocs.io/ and its upstream license
must accompany any later redistribution of that dependency.

## USB test identity

This engineering build explicitly uses the private-test allocation
0x1209:0x0001. It is not unique to Falcon and must not be used on distributed,
sold or manufactured devices. Read https://pid.codes/1209/0001/ and the main
README before loading or sharing any image.
