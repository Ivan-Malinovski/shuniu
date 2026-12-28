# Architecture

```text
Left ZMK peripheral  ─┐                        ┌─ USB keyboard → host
                      ├─ BLE → ESP32-S3 central ├─ USB touchpad or mouse → host
Right ZMK peripheral ─┘             │          ├─ HID feature reports ↔ USB companion
                                   │          └─ BLE keyboard / touchpad or mouse → selected host
                                   ├─ QSPI → NV3041A display
                                   └─ I²C ← GT911 touch
```

The display board runs the central and the UI on the same MCU. No additional nRF dongle or desktop key remapper is in the input path. The companion is optional. USB data is required for the companion, not for typing on a selected Bluetooth host.

## Trace a keypress

1. The peripheral reports a position change. `tools/make_profile.py` converts two static random identities into a local header. `work/zapp/CMakeLists.txt` copies it into the build. The central filters devices and tracks each link and key subscription in `work/zapp/src/split/bluetooth/central.c`. Address matching and stored bonds are separate concerns.
2. Split events enter the modified ZMK application. `central.sh` adds `receiver/lily58.overlay` or a generated position-only overlay to `receiver/receiver.overlay`. For profiles, `tools/layout.py` reads the resolved Zephyr devicetree to validate bindings and generate layer names and Shunya data. The receiver resolves layers and behaviors. `receiver/usb_next.c` implements USB HID integration; `receiver/shuniu_usb.c` initializes the device. `usb_identity.py` supplies the VID/PID used by `central.sh` and the flash watcher.
3. Physical presses update per-side counters. A separate 64-entry nonblocking queue sends press/release events to Shunya. The panel drains it on every page; overflow or left-link loss clears simulated held keys without modifying ZMK input. Typing speed uses a separate rolling count in `receiver/views.inc`. Changing the layout also requires checking position assumptions in the split transport and layer hints in the UI.

## Select a host

[Connections](CONNECTIONS.md) uses the third BLE connection in the peripheral role. `receiver/host_link.inc` runs inside `work/zapp/src/ble.c` and reuses the four ZMK host profiles. Only the receiver UI opens a pairing window. The host link installs per-connection passkey callbacks and requests level 4 security explicitly; the central role for the two halves is independent. A saved slot is reconnect-only. `endpoints.c` keeps USB as the volatile default; `hog.c` queues notifications for their original connection. The private management feature stays USB-only. Bluetooth appends a digitizer to the HID report map instead: input ID 4 and Contact Count Maximum feature ID 5. `receiver/ble_pad.h` packs five 28-bit slots (tip, ID and two 12-bit axes) plus a four-bit count into 18 bytes, fitting the default ATT notification payload without fragmentation. `mt_delivery.inc` keeps the contact queue tied to its transport; `test_ble_pad.c` checks packing, the HID fields, busy transfers and contact handoff. `test_connections.c` exercises the manager with synthetic callbacks, not a radio.

## Trace a touch or redraw

`receiver/panel.c` drives the UI loop. `gt911.inc` reads contacts; `canvas.inc` and `controls.inc` are shared with the [simulator](SIMULATOR.md). `burst.h` packs strided windows into FIFO blocks. `orientation.h` converts touch coordinates and rectangles. `shortcut.h` handles the three-finger shortcut; `pad.inc`, `digitizer.inc` and `multitouch.h` translate touch input to pointer or contact reports. The desktop interprets native touchpad gestures. Test all four rotations and contact releases after changes.

`views.inc`, `pages.inc`, `tall.inc`, `shell.inc`, `preferences.inc` and `idle.inc` compose the display. `dirty.h`, `mirror.inc`, `flush.inc` and `qspi.inc` handle changed regions, the display mirror and panel writes. Keep drawing code nonblocking and invalidate cached content after orientation or theme changes. See [theming](../receiver/THEMING.md).

## Trace a host update

The native companion uses `host/src/companion.rs`, `telemetry.rs`, `protocol.rs` and `usb.rs`. The flash watcher uses `receiver_usb.py` to match the board by identity, not port. The Rust CLI opens the selected device for bootloader entry. `receiver/control.inc` processes feature reports. The same interface supports screenshots, configuration and a bootloader request; limit access to the intended user.

Two optional extensions reduce the number of 64-byte USB feature reports without adding endpoints:

- The companion appends `T1` and the five local clock bytes at report offset 55 in the existing dashboard update. The receiver acknowledges accepted time with `T1` at offset 13 of the dashboard reply. Without a valid acknowledgement the companion sends the original separate clock command.
- `S` with version 1 and `RGB6R1` requests lossless full-colour runs. State 5 contains a little-endian 24-bit pixel offset and either 1–19 `(length, high byte, low byte)` triples covering 30–512 pixels, or a zero run count followed by up to 29 raw pixels. The host checks offsets and bounds and still accepts indexed state 2 and raw RGB565 state 4. An older client gets its original format. Flat areas need fewer reads; detailed artwork can fall back to raw throughout.

## Change checklist

- **New board:** check flash geometry, GPIO, USB, touch controller, display timings and power before any write. The generic build target alone does not establish compatibility.
- **New keyboard:** compare the [migration requirements](MIGRATION.md), split service, matrix, position count, keymap and UI labels. A [layout profile](LAYOUTS.md) does not change peripheral firmware.
- **New host field:** change sender, decoder, display and tests together; keep payloads bounded and aggregate-only.
- **Validation:** start with `bash tools/check-host.sh`, then `bash tools/smoke.sh` with installed dependencies. Use [hardware checks](TROUBLESHOOTING.md#acceptance-checks) separately. Neither test command flashes a device.
