# Engineering change record

## 0.1.1-diag — 15 December 2026

Implemented from the owner's latest review:

- Correct AVR-GCC 15.1/LUFA compatibility while retaining strict warnings.
- Use portable binutils size reporting.
- Buffer fragmented host replies until a complete line or the original deadline.
- Send identity and state automatically for each USB/DTR session, with LINK_READY last.
- Allow idle COM closure without creating a fault; preserve real existing faults.
- Keep active/pending disconnect inhibition and explicit recovery.
- Send OPEN ALL before graceful close after a selection. Ensure a close attempt
  even if the cleanup request is interrupted, and explicitly deassert DTR.
- Document explicit 115200, 8-N-1, no-flow-control host settings.

**Pending:** whether to remove the inherited mandatory five-second host timeout.
This revision retains it, with the utility maintaining it during a requested
hold. The decoder itself requires no keepalive. The recommended product policy
is to remove that requirement; no such change has been made without approval.

The release image was built with Microchip's Linux GCC 15.1.0 release. Seventeen
portable-core behavior groups, their ASan/UBSan run, and sixteen host tests pass.
USB enumeration, programming, physical relay operation, and the Windows build
remain unverified on the actual equipment. No GitHub publication was performed.
