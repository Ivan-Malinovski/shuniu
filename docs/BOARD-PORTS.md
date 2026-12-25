# Bring your own ESP32-S3 display

**You can help without writing code.** If you own a board, [open a board issue](https://github.com/Ivan-Malinovski/shuniu/issues/new?template=display-board.yml) or offer to test in an existing one. A developer can work from your schematic while you verify the result on your hardware.

Only the [Guition JC4827W543 IPS](HARDWARE.md) has been tested. Board selection is [planned](../ROADMAP.md), not implemented. A [keyboard profile](LAYOUTS.md) does not change the display driver. **Do not flash the Guition image to a different board.**

## Start with the schematic

1. Identify the PCB revision and the exact LCD and touch options. A single listing can cover several incompatible variants.
2. Trace the USB data lines. Shuniu needs native USB to the S3. A USB-to-serial bridge alone cannot provide keyboard HID. If there are two ports, identify which one supports native USB.
3. Find the flash and PSRAM sizes, display bus, controller, GPIO assignments and backlight polarity. Check for shared pins and I/O expanders.
4. Identify BOOT and RESET, the recovery method and a known-good original image. Stop before hardware writes if recovery is uncertain.

## For the person writing the port

Start with the smallest change you can test. Keep the existing Guition build as the default. Link the vendor documentation and state the license for any reused code.

| Bring-up step | Current code to inspect | What the owner can verify |
| --- | --- | --- |
| USB and memory | `central.sh`, `receiver/receiver.overlay`, `receiver/receiver.conf` | USB enumerates reliably, including after a cold start. |
| Display | `receiver/panel.c`, `panel_regs.inc`, `qspi.inc`, `flush.inc` | Draw red, green and blue bars and a one-pixel border. Check color order, offsets and orientation. |
| Touch | `receiver/gt911.inc`, `orientation.h`, `digitizer.inc` | Tap the center and each visible edge. Check lift and rotation. Disable gestures the controller cannot report. |
| Layout and capture | `receiver/views.inc`, `tall.inc`, `mirror.inc`, `host/src/protocol.rs` | Text and controls fit. Screenshots match the visible area. |

The current driver writes GPIO registers directly. Changing only the pin numbers may be insufficient. Never apply GT911 calibration data from another unit. The current simulator and Rust screenshot decoder assume 480 × 272; a passing simulation does not validate different geometry.

## Report the result

Run the [contribution checks](../CONTRIBUTING.md) and state which board configuration they actually built. Synthetic images are never for flashing. Use a private, board-specific build and a recovery plan for hardware checks.

Copy this table into the issue or pull request. Use **pass**, **fail**, **not tested** or **not supported**. Include the commit, PCB revision and host OS.

| Check | Result |
| --- | --- |
| Native USB, cold boot and reconnect | |
| Both halves type; Shift releases correctly across halves | |
| Display edges, rotations and screenshot | |
| Touch down, motion, lift and supported gestures | |
| Typing during full-screen redraws | |
| Sleep and wake on each half | |
| Operation without the companion | |

A successful compile is **build-tested**. A board owner’s report can establish **hardware-tested** status for that revision and the features actually checked. A maintainer does not need to own a second copy.
