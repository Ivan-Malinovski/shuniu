# Hardware shopping list

**Only the Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) has been tested.** The private USB test identity was exercised on Linux; this does not qualify other revisions or USB identities.

Check the **back of the PCB**, not just the listing photo. “4.3-inch ESP32 display” is not a compatibility specification.

| Qty | Part | What to check |
| --- | --- | --- |
| 1 | Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) | Prototype: ESP32-S3-N4R8 (4 MiB flash, 8 MiB PSRAM), 480×272 NV3041A QSPI LCD, GT911 I²C touch. Verify the PCB revision, pinout, native USB data port and accessible BOOT/RESET buttons. |
| 1 | USB **data** cable | Choose the connector that fits your board and host. Start with a short known-good cable directly to the computer. A charger or UART-only adapter cannot carry the USB keyboard interface. |
| 1 pair | ZMK BLE peripheral halves (Lily58 tested) | Each needs a supported BLE controller, power, and matching ZMK peripheral firmware. The prototype used nice!nano-class halves. Confirm the actual board target before building. |
| 1 | Linux x86-64 host | Required for the documented build and optional companion. A second keyboard or other input method is essential during migration. |
| As required | 2.4 GHz antenna | Check the module's antenna selection and connector first. If your revision requires an external antenna, use the matching part and attach with power off. Do not assume an antenna socket means it is selected. |
| Optional | Printed enclosure, stand and right-angle data cable | Measure the PCB, connector clearance, cable bend and active touch area. Keep reset buttons reachable and leave space around the antenna. No print files are included in this repository. |

## Substitutions

For other keyboards, check the [split protocol and layout](MIGRATION.md#other-zmk-split-keyboards). A ZMK build does not guarantee a compatible position map.

Only the listed display combination is targeted; the prototype is not a certification of every PCB revision. Resistive touch, a different LCD driver, USB-to-UART-only boards, different flash layouts and similar model suffixes require independent review. Compare `receiver/panel.c`, `receiver/qspi.inc`, `receiver/receiver.overlay` and `receiver/receiver.conf` with the board schematic. Do not infer the physical board from the generic Zephyr build target.

An existing nRF dongle is not required. Keep it intact for rollback. The ESP32-S3 itself is the central; the halves are wireless, the host link is wired. Test on the bench before closing the enclosure. Continue with [migration](MIGRATION.md).


### Antenna placement in an enclosure

**CAUTION:** Disconnect power before you connect an external antenna.

1. Check the board revision and the antenna selection.
2. If the board uses an external antenna, connect the specified antenna with the power off.
3. Put the radiating section outside the enclosure with a clear path to both halves.
4. Keep the antenna clear of the display backplate, metal stand, shields and USB cable.
5. Install strain relief on the coaxial cable.
6. Keep the specified bend radius and access to the connector.
7. Test the keyboard at the usual distance with your hands on the keys.
8. Record signal strength (RSSI), connection failures and wake times for each half.
9. Close the enclosure.
10. Repeat the test with the same firmware, power profile, fallback state and desk layout.
11. Compare several measurements. Do not use one RSSI value to accept or reject the installation.
12. If reception decreases, keep the antenna outside the enclosure.

For an internal antenna, test a plastic pocket beyond the metal edge of the display. Keep the clearance that the antenna manufacturer specifies.
