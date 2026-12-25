# Architecture

```text
Left ZMK peripheral  ─┐                        ┌─ USB keyboard → host
                      ├─ BLE → ESP32-S3 central ├─ USB touchpad or mouse → host
Right ZMK peripheral ─┘             │          └─ HID feature reports ↔ Linux companion
                                   ├─ QSPI → NV3041A display
                                   └─ I²C ← GT911 touch
```

The display board runs the central and the UI on the same MCU. No additional nRF dongle or desktop key remapper is in the input path. The companion is optional; the USB host connection is not.

## Trace a keypress

1. The peripheral reports a position change. `tools/make_profile.py` converts two static random identities into a local header. `work/zapp/CMakeLists.txt` copies it into the build. The central filters devices and tracks each link and key subscription in `work/zapp/src/split/bluetooth/central.c`. Address matching and stored bonds are separate concerns.
2. Split events enter the modified ZMK application. `central.sh` adds `receiver/lily58.overlay` or a generated position-only overlay to `receiver/receiver.overlay`. For profiles, `tools/layout.py` reads the resolved Zephyr devicetree to validate bindings and generate layer names and Shunya data. The receiver resolves layers and behaviors. `receiver/usb_next.c` implements USB HID integration; `receiver/shuniu_usb.c` initializes the device. `usb_identity.py` supplies the VID/PID used by `central.sh` and host discovery.
3. Physical presses update per-side counters. A separate 64-entry nonblocking queue sends press/release events to Shunya. The panel drains it on every page; overflow or left-link loss clears simulated held keys without modifying ZMK input. Typing speed uses a separate rolling count in `receiver/views.inc`. Changing the layout also requires checking position assumptions in the split transport and layer hints in the UI.

## Trace a touch or redraw

`receiver/panel.c` drives the UI loop. `gt911.inc` reads contacts; `canvas.inc` and `controls.inc` are shared with the [simulator](SIMULATOR.md). `burst.h` packs strided windows into FIFO blocks. `orientation.h` converts touch coordinates and rectangles. `shortcut.h` handles the three-finger shortcut; `pad.inc`, `digitizer.inc` and `multitouch.h` translate touch input to pointer or contact reports. The desktop interprets native touchpad gestures. Test all four rotations and contact releases after changes.

`views.inc`, `pages.inc`, `tall.inc`, `shell.inc`, `preferences.inc` and `idle.inc` compose the display. `dirty.h`, `mirror.inc`, `flush.inc` and `qspi.inc` handle changed regions, the display mirror and panel writes. Keep drawing code nonblocking and invalidate cached content after orientation or theme changes. See [theming](../receiver/THEMING.md).

## Trace a host update

The native companion uses `host/src/companion.rs`, `telemetry.rs`, `protocol.rs` and `usb.rs`. In the Python reference, `assistants.py` combines `host.py` metrics and Herdr status with `agent_event.py` events. `receiver_usb.py` identifies a unique device by identity, not port. `panelctl.py` opens the matching hidraw interface, checks the descriptor and takes a short exclusive lock. `receiver/control.inc` processes feature reports. The same interface supports screenshots, configuration and a bootloader request; limit access to the intended user.

## Change checklist

- **New board:** check flash geometry, GPIO, USB, touch controller, display timings and power before any write. The generic build target alone does not establish compatibility.
- **New keyboard:** compare the [migration requirements](MIGRATION.md), split service, matrix, position count, keymap and UI labels. A [layout profile](LAYOUTS.md) does not change peripheral firmware.
- **New host field:** change sender, decoder, display and tests together; keep payloads bounded and aggregate-only.
- **Validation:** start with `bash tools/check-host.sh`, then `bash tools/smoke.sh` with installed dependencies. Use [hardware checks](TROUBLESHOOTING.md#acceptance-checks) separately. Neither test command flashes a device.
