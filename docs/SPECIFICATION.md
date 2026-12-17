# TalonPath-8 firmware specification and readiness checklist

Falcon Test Systems | Hardware REVA.4 | Diagnostic firmware 0.1.1 | 15 December 2026

## 1. Purpose and ownership

This first deliverable supplies initial single-board diagnostic firmware and the information EE/PCB needs to exercise it. It also retains early proposals for a future sellable firmware release, subject to review. Those are distinct milestones: diagnostic software is not a qualified product release.

The source basis is the saved REVA.4 review package, version 5, including its native KiCad schematic, current netlist, design notes, and inherited powered-chain firmware proposal. The hardware files are inputs to this work. No hardware design change is included. [S1]

| Responsibility | Owner |
| --- | --- |
| MCU configuration, relay-control code, USB protocol, host utilities, software tests, builds and firmware instructions | Software/firmware |
| Initial power-up, electrical checks, programmer connection, measurements, actual relay/contact verification and hardware acceptance | EE/PCB |
| Timing qualification and fault experiments | EE/PCB measures; software/firmware supplies commands and implements the agreed behavior |
| Product scope, commercial commitments and consequential design changes | Owner/engineer, informed by engineering recommendations |

### Initial diagnostic scope

- ATmega32U4 application for the REVA.4 16 MHz hardware, using native USB CDC and LUFA without an Arduino core or bootloader.
- Identify the firmware; report commanded state; select one local channel from 1 through 8; inhibit all channels; exercise host-loss and recovery behavior.
- Sample the two ID jumpers at startup. The diagnostic image permits selection only at index 0 and reports other indices without enabling chain operation.
- Keep I2C disabled and its internal pull-ups off. The first-build R29/R30 population is DNP.

Product-release work remains: implemented and verified four-board chain operation, production identity, qualified timings, field-update policy, and completed hardware acceptance. These are requirements below, not claims about diagnostic 0.1.1.

## 2. Hardware-to-firmware contract

The actual circuit is a one-of-eight, two-pole multiplexer. A decoder controls the relay drivers; there are not eight independently addressable coil GPIOs. Each channel switches both A and B. Normally closed contacts are unused. [S1]

| Function | MCU / connection | Firmware meaning |
| --- | --- | --- |
| Decoder inhibit | PB0, U2 pin 8, U5 E1 | HIGH inhibits every decoder output. LOW permits the addressed output if the other hardware gates allow it. |
| Address bit 0 | PB4, U2 pin 28 | Bit 0 of channel minus one |
| Address bit 1 | PB5, U2 pin 29 | Bit 1 of channel minus one |
| Address bit 2 | PB6, U2 pin 30 | Bit 2 of channel minus one |
| Status LED | PE6, U2 pin 1 | HIGH drives the blue LED |
| ID bit 0 | PF0, U2 pin 41, JP4 | Fitted shunt reads low and decodes as bit 1 |
| ID bit 1 | PF1, U2 pin 40, JP5 | Fitted shunt reads low and decodes as bit 1 |
| Future I2C | PD0/SCL, PD1/SDA | Disabled in diagnostic 0.1.1; no internal pull-ups |
| Programming | J3 JTAG / J4 ISP | Externally powered target; exact programmer and fuse profile must be recorded by the bench team |
| Independent hardware gates | JP1 coil supply; JP2 RUN; RESET_N to U5 E3 | Firmware cannot sense JP1, JP2, coil power, or contact position |

**Inhibit polarity is explicit:** although the inherited notes call the control active-low, it connects to an active-low decoder enable. Therefore PB0 HIGH means OFF. Initialize the PB0 output latch HIGH before changing its data-direction bit. Keep PB0 HIGH while setting the address. Preserve unrelated PORTB bits. TI's decoder truth table corroborates this interpretation. [S1, S2]

PB0 must have one software owner. Stock Leonardo definitions use PB0 for the RX LED, so importing that core or bootloader would require a separate audit. This release uses neither. [S3]

There is no contact feedback. A state response describes the command applied to the decoder. It cannot certify closed/open contacts, jumper presence, or coil energization. A relay LED is also not contact feedback.

## 3. Diagnostic behavior and host interface

Revision 0.1.1 sends EVENT ID, EVENT STATE, then EVENT LINK_READY on each new USB/DTR session. An idle close creates no fault; active/pending loss still inhibits and latches LINK_LOSS, and existing faults remain. The five-second host timeout is retained pending an owner decision on its proposed removal. It is not required by the decoder hardware.

Use a newline-delimited ASCII command interface on the board's USB COM port. Commands are case-sensitive. The implementation accepts CRLF terminal endings. The host asserts DTR and waits for EVENT LINK_READY before its first command. Complete command framing, exact replies, line-length handling, and CLI usage are documented in the package README and protocol source. Replies and asynchronous completion/fault events share the stream; clients must distinguish them.

| Command | Intended result |
| --- | --- |
| `ID?` | Model, hardware revision, firmware/protocol versions, sampled index and unprovisioned serial status |
| `STATE?` | Software state, commanded channel, pending selection and fault information; no contact verification |
| `OPEN ALL` | Immediately assert inhibit and cancel any pending selection; repeating it is harmless |
| `SELECT 1` through `SELECT 8` | Start a serialized local selection, subject to index, link, fault and range checks |
| `KEEPALIVE` | Renew the finite host lease; read-only queries do not renew it |
| `CLEAR FAULT` | Clear a recoverable software fault while leaving the decoder inhibited |

A new selection follows OFF -> RELEASE_WAIT -> OPERATE_WAIT -> SELECTED. The release interval begins after inhibit is asserted. The address is changed only while inhibited. The new output is then permitted and an operate interval is observed. SELECTED means commanded output plus elapsed software timing, not measured contact closure. A new selection first replies OK ACCEPTED SELECT n and later OK COMPLETE SELECT n; STATE? can also report progress. Repeating a pending selection replies ACCEPTED without restarting either guard; repeating the already selected channel replies COMPLETE immediately without cycling the relay. OPEN ALL completion means software inhibit was applied, not that mechanical release was measured.

Competing selections are rejected as busy. Repeating the already selected channel does not deliberately cycle the relay. Invalid syntax or range does not create a new selection. OPEN ALL, a fault, link loss, or lease expiry cancels a pending selection. Recovery never automatically restores the previous selection.

| Diagnostic parameter | Initial value / status |
| --- | --- |
| Release guard | 50 ms; provisional engineering default |
| Operate/settle interval | 50 ms; provisional engineering default |
| Host selection lease | 5,000 ms; renewed by accepted/repeated SELECT or KEEPALIVE, not queries |
| Application watchdog | 250 ms nominal; actual clock and recovery remain bench checks |
| Power-up/reset behavior | Inhibited; no saved selection restored |
| USB disconnect/reset or loss of host control | Inhibit, discard locally buffered input and require a fresh command/recovery as applicable |

The two 50 ms intervals are not measured product specifications. EE/PCB must establish release, bounce and settling behavior with the installed suppression network and intended conditions. Firmware timing cannot detect welded contacts or guarantee physical isolation. [S1]

## 4. Firmware readiness and EE/PCB handoff

This is a firmware checklist. EE/PCB retains its own power-up and electrical acceptance checklist.

| Firmware readiness item | Evidence required |
| --- | --- |
| Bind the target to REVA.4 | Pin map and source hashes; native schematic/netlist cross-check |
| Build the actual MCU image | AVR build log, toolchain version, ELF/HEX and memory usage |
| Review startup/inhibit ownership | No unrelated PB0 writes; inhibit before output configuration; no restore on reset |
| Verify parser and control logic | Recorded tests for invalid input, framing, range, transitions, cancellation, lease expiry and timer wrap |
| Verify the release content | Version identification, dependency notices, checksums, instructions and explicit limits |
| Complete physical verification | EE/PCB records actual USB operation, programming, pin behavior, relay/contact response and fault results |

### Bench handoff sequence

EE/PCB first establishes that its electrical prerequisites are satisfied. Use one board, no powered chain, and an appropriate low-energy continuity setup. Keep the RUN gate open during initial programming and communications checks, as already specified by the hardware package. EE/PCB controls when operating caps are fitted. [S1]

| Firmware exercise | Expected software behavior / observation to record |
| --- | --- |
| Load and verify the identified image | Programmer verification result; hardware revision, firmware version and exact fuse readback |
| Connect USB, open the COM port with DTR asserted, wait for EVENT LINK_READY; send ID? | Correct diagnostic identity, index 0 and unprovisioned serial; clear a retained LINK_LOSS fault before a new selection |
| Send STATE? and OPEN ALL | Inhibited commanded state; no pending selection |
| Send SELECT 1; poll STATE? | Release wait, operate wait, then commanded channel 1; EE/PCB observes corresponding address/drive/contact behavior |
| Repeat for channels 2-8, opening between tests | Correct channel-to-address mapping and both poles; short selections finish before the 5-second lease or use KEEPALIVE |
| Send invalid values such as SELECT 0, SELECT 9 and SELECT 1junk | Error; no new output selection |
| Send OPEN ALL during a pending selection | Immediate inhibit; the cancelled selection must never subsequently enable |
| Select a channel, then stop KEEPALIVE | Lease expiration inhibits and records the defined fault; queries alone do not extend it |
| Disconnect/reset the host or MCU during selection | Inhibited startup/recovery; no automatic re-selection |
| Try ID jumper combinations while unpowered/reset between settings | Index reporting is correct; nonzero index cannot select in this diagnostic image |

Programming instructions must use the actual purchased AVR-compatible tool. Before loading an application-only image, EE/PCB and firmware must verify the external 16 MHz clock configuration and reset-vector/boot settings. Preserve access through the chosen JTAG or ISP interface. Do not copy Leonardo fuse bytes or write unknown fuse values. The image does not install a bootloader.

### Bench record

Record board identifier, REVA.4 marking, image filename and SHA-256, firmware version, programmer/tool version, fuse readback, supply/setup reference, operator/date, command transcript, and EE/PCB observations. An unperformed check remains pending. A command acknowledgment is not a physical pass.

## 5. Future product proposals for later review

The following carries forward the existing chain proposal as planning material, with limitations made explicit. Cross-board coordination and follower timeout policy require separate agreement, including coordinated Kelvin operation. It does not claim these functions exist in diagnostic 0.1.1. [S1]

| ID | Product-release requirement |
| --- | --- |
| V1-01 | One host COM port controls one local board and up to three followers, initially 32 channels total. |
| V1-02 | Keep standalone operation as the default. Enable chain mode only with explicit configuration and qualified electrical setup. |
| V1-03 | Sample/debounce JP4/JP5 while inhibited and freeze the index until reset. Proposed follower addresses remain 0x31, 0x32 and 0x33. |
| V1-04 | Validate the expected inventory, protocol, provisioned serial, revision and reported channel count. Do not silently remove a missing board or renumber channels during an active session. |
| V1-05 | Map channels by cumulative reported counts in index order. Future 16/32-channel capability is architectural allowance, not present hardware support. |
| V1-06 | Define coordinated switching for each wiring mode: a shared-common mux may require global exclusivity, while Kelvin banks can require multiple boards selected together. Preserve one selected local channel per board. Detailed group timing and acknowledgments remain to be agreed. |
| V1-07 | Bound every bus operation. Use defined frame lengths, byte order, corruption detection, session/transaction matching and idempotent retry behavior. |
| V1-08 | Agree follower timeout and fault behavior for the intended use. A follower lease is one proposed option, not an approved universal requirement. Never assume an unreachable follower is open. |
| V1-09 | Recovery establishes a fresh valid session and all-off synchronization; it never automatically restores a prior selection. |
| V1-10 | Provision a unique Falcon unit identity and an authorized production USB VID/PID. Jumper index and MCU device type are not unit serial numbers. |
| V1-11 | Publish tested timing, software compatibility, update/recovery instructions, production acceptance steps and known limits. |

Duplicate I2C addresses cannot always be detected by scanning or identical replies. Require unique physical IDs during setup and test representative collision failures; do not promise universal automatic collision detection. The five-wire chain has no shared independent hardware inhibit. Global exclusion is supervised by firmware and does not constitute a hardware safety interlock. [S1]

J16/J17 carry power and I2C, not analog common signals. A larger mux requires the intended external COM A/COM B harness. Powered-off-node tolerance, live insertion and a cable-length rating require separate hardware evidence. These are coordination inputs to firmware qualification, not additional tasks assigned to firmware.

## 6. Release decisions and verification status

### Decisions already made for the diagnostic handoff

- Direct AVR application with LUFA native USB; no Arduino core or bootloader.
- One board, index 0, channels 1-8; chain disabled.
- Inhibit on reset or host loss; no automatic selection restoration.
- Provisional 50 ms release and operate guards. The inherited five-second lease remains pending a decision on its proposed removal.
- No persistent settings or claimed unit-unique serial in this diagnostic release.

### Items to close before using or shipping later releases

- **Before first programming:** record the actual programmer/adapter and verify clock/reset fuse configuration with EE/PCB.
- **Before timing claims:** obtain measured timing limits from EE/PCB and replace provisional values with a qualified profile.
- **Before customer use:** settle the host-loss behavior for measurement workflows, implement chain requirements where promised, provision identities and complete hardware/software acceptance.
- **Before distribution:** use an authorized product USB identity and define the update/recovery process.

The internal engineering build may use test VID/PID 0x1209:0x0001 only when explicitly enabled. Its owner authorizes private in-house testing and forbids its use on redistributed, sold or manufactured devices. This is not Falcon's production USB identity. Source/configuration and any internal image must carry that limitation. [S4]

Actual software verification and target build results are recorded in VALIDATION.md in this package. Physical programming, USB enumeration and relay/contact measurements require the prototype boards and remain EE/PCB acceptance work. No bench result is implied by a successful build or host test.

### Completed software verification

| Check | Recorded result |
| --- | --- |
| Native schematic cross-check | Fresh KiCad netlist agrees with saved net assignments; no differences |
| Portable core behavior | 17 test groups passed using simulated GPIO and transport |
| Memory/undefined-behavior checks | The same 17 groups passed AddressSanitizer and UndefinedBehaviorSanitizer on the host |
| Python client response handling | 16 tests passed using simulated serial interfaces and shutdown mocks |
| Actual AVR target build | Microchip AVR-GCC 15.1.0 on Linux; -Wall -Wextra -Werror; compiled successfully |
| Image size | 8,784 bytes program storage; 1,304 bytes static SRAM. Stack is additional and has not been measured on hardware. |
| Compiled startup review | PB0 latch HIGH before output direction enabled; address writes preserve unrelated PORTB bits |

The built HEX SHA-256 is recorded in verification/compiled_image_manifest.json and the separate engineering archive's checksum list. These results establish software/build readiness for EE/PCB's first bench evaluation, not product qualification.

## Sources and traceability

- **S1.** TalonPath-8_REVA4_Review_Package.zip, saved version 5. Primary inputs: native schematic; verification/current_schematic.net.xml; DESIGN_NOTES.txt; engineering/firmware_chain_proposal.txt. The chain proposal is explicitly proposed behavior inherited from A.3. Hashes below bind the actual files reviewed.
- **S2.** Texas Instruments, CDx4HC238 datasheet, SCHS147J, decoder truth table. https://www.ti.com/lit/ds/symlink/cd74hc238.pdf
- **S3.** Arduino's official Leonardo pin definitions; PB0 RX LED assignments. https://github.com/arduino/ArduinoCore-avr/blob/master/variants/leonardo/pins_arduino.h
- **S4.** pid.codes, test PID 0x1209:0x0001 usage conditions. https://pid.codes/1209/0001/
- **S5.** Microchip, ATmega16U4/32U4 datasheet, Atmel-7766J. https://ww1.microchip.com/downloads/en/DeviceDoc/Atmel-7766-8-bit-AVR-ATmega16U4-32U4_Datasheet.pdf
- **S6.** LUFA upstream, release LUFA-170418; exact dependency and license retained with the firmware. https://github.com/abcminiuser/lufa/tree/LUFA-170418

| Input | SHA-256 |
| --- | --- |
| Native REVA.4 schematic | 48a39612cb4629c0d5fefb14ed02828ff647e851eb999e86edd7a0dc3d671de0 |
| Current schematic netlist | 7037bf44e4e6114a9b8fa467d738e950eae85bf18d86cde0750372d0de445d26 |
| DESIGN_NOTES.txt | 8a7957122a828fd57f3320ff8129637a032d0228fc8e62bd91aad5a6abb19e5c |
| Inherited chain proposal | 0626d530bc3633f0a86488c3a4c20f38e3a498626fdc26c9298e09c3fd31b8da |

