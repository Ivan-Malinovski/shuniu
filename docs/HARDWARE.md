# Hardware shopping list

**Only the Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) has been tested.** The private USB test identity was exercised on Linux; this does not qualify other revisions or USB identities.

Check the **back of the PCB**, not just the listing photo. “4.3-inch ESP32 display” is not a compatibility specification.

| Qty | Part | What to check |
| --- | --- | --- |
| 1 | Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) | Prototype: ESP32-S3-N4R8 (4 MiB flash, 8 MiB PSRAM), 480×272 NV3041A QSPI LCD, GT911 I²C touch. Verify the PCB revision, pinout, native USB data port and accessible BOOT/RESET buttons. |
| 1 | USB **data** cable | Choose the connector that fits your board and host. Start with a short known-good cable directly to the computer. A charger or UART-only adapter cannot carry the USB keyboard interface. |
| 1 pair | Wireless Lily58 halves | Each needs a supported BLE controller, power, and matching ZMK peripheral firmware. The prototype used nice!nano-class halves. Confirm the actual board target before building. |
| 1 | Linux x86-64 host | Required for the documented build and optional companion. A second keyboard or other input method is essential during migration. |
| As required | 2.4 GHz antenna | Check the module's antenna selection and connector first. If your revision requires an external antenna, use the matching part and attach with power off. Do not assume an antenna socket means it is selected. |
| Optional | Printed enclosure, stand and right-angle data cable | Measure the PCB, connector clearance, cable bend and active touch area. Keep reset buttons reachable and leave space around the antenna. No print files are included in this repository. |

## Substitutions

Only the listed display combination is targeted; the prototype is not a certification of every PCB revision. Resistive touch, a different LCD driver, USB-to-UART-only boards, different flash layouts and similar model suffixes require independent review. Compare `receiver/panel.c`, `receiver/qspi.inc`, `receiver/receiver.overlay` and `receiver/receiver.conf` with the board schematic. Do not infer the physical board from the generic Zephyr build target.

An existing nRF dongle is not required. Keep it intact for rollback. The ESP32-S3 itself is the central; the halves are wireless, the host link is wired. Test on the bench before closing the enclosure. Continue with [migration](MIGRATION.md).


### Antenna placement in an enclosure

Confirm the board revision and antenna selection before assembly. On an external-antenna board, connect the correct antenna with power removed. As a reference, put the radiating section outside the case with clear sight to both keyboard halves. Do not cover it with the display backplate, a metal stand, shielding or the USB cable. Strain-relieve the coax, allow the specified bend radius and keep the connector accessible.

Test at normal keyboard distance with hands on the keys. Compare each side's RSSI distribution, connection failures and repeated wake times before and after closing the enclosure. Use the same firmware, power profile, fallback state and desk layout. One RSSI snapshot is not a pass/fail test. Keep the external position if the enclosure degrades reception. For an internal version, prototype a plastic pocket projecting past the display's metal edge and respect the antenna manufacturer's clearance requirements.
