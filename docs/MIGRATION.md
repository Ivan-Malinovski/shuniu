# Migrating a ZMK split keyboard

Shuniu replaces the **central**, not just the USB cable. A typical split ships with one central half. Shuniu needs **two peripherals**, each reporting positions for the same complete layout. The receiver holds the active keymap. There is no pairing wizard or half-flashing script in this release.

| Starting point | Plan |
| --- | --- |
| No hardware yet | Run the [build-only trial](SETUP.md#build-without-hardware). Never flash its synthetic image. |
| Stock central left, peripheral right (or reversed) | Convert the current central to a peripheral in your ZMK workspace. Check the existing peripheral for compatible services, address and bonds before deciding whether it needs changes. |
| Existing external dongle | Both halves may already be peripherals. Verify them first. Keep the dongle and its storage unchanged; unplug it during the approved new-pair test. |
| Both peripherals already compatible and available to pair | Skip half builds. Go to the address and profile checks below. |
| Different ZMK split layout | Do the [compatibility checks](#other-zmk-split-keyboards) first. Do not install the Lily58 image. |
| Unknown controller or no stable addresses | Stop after the build test. |

## Other ZMK split keyboards

Lily58 is the tested layout. Shuniu does not identify a keyboard by its model name. The receiver uses key positions, not the USB key codes from a complete keyboard.

A different split can use the same design if its peripherals and receiver configuration are compatible. Support for ZMK alone is not sufficient. A wired split or a standard Bluetooth HID keyboard cannot connect directly to this receiver.

### Check compatibility before installation

1. Make sure that both halves can operate as ZMK BLE split peripherals.
2. Check the static random identity address of each half.
3. Compare the peripheral split service with `work/zapp/src/split/bluetooth/central.c`.
4. Check the first 16 bytes of the key position report. They must contain the complete position bitmap.
5. Compare the position numbers on both halves with the receiver matrix transform.
6. If the layout differs, stop the standard installation. Prepare a receiver configuration for that layout first.

### Select a receiver layout

Use a [layout profile](LAYOUTS.md) to select your existing ZMK keymap. Check position order, layer names and side activity. A successful build does not verify BLE compatibility or V2 power control.

## 1. Make rollback possible

**CAUTION:** A firmware backup does not normally contain the bond database. Firmware recovery alone might not restore pairing.

1. Prepare a second input device.
2. Record the current central, board revisions, shield names, bootloaders, ZMK revision, build options and storage layout.
3. Save the original keymap and working firmware for each device.
4. Record the checksum of each image.
5. Record the original pairing procedure.

## 2. Prepare peripherals only if needed

1. Use the [ZMK build workspace](https://zmk.dev/docs/development/local-toolchain/build-flash) that matches the installed firmware revision.
2. Check the controller revision on each half. Do not guess the nice!nano revision.
3. Keep the original shield, matrix transform, bootloader and partition settings for each half.
4. Start with the working build matrix.
5. Apply these settings only to the half builds. Do not apply them to the Shuniu receiver.

```ini
CONFIG_ZMK_SPLIT=y
CONFIG_ZMK_SPLIT_ROLE_CENTRAL=n
CONFIG_ZMK_BLE=y
CONFIG_ZMK_SPLIT_BLE=y
```

These settings specify roles only. A custom shield can override a role in Kconfig.

6. Build each necessary half in a separate output directory.
7. Set `BUILD_DIR` to the output directory for the applicable half.
8. Check the generated configuration for each half:

```bash
grep -E '^(# )?CONFIG_ZMK_(SPLIT|SPLIT_ROLE_CENTRAL|BLE)(=| is not set)' "$BUILD_DIR/zephyr/.config"
```

9. Make sure that the configuration enables split operation, BLE and the BLE split transport.
10. Check for `# CONFIG_ZMK_SPLIT_ROLE_CENTRAL is not set`. A missing symbol does not prove compatibility.
11. Compare the split position service and position numbers with `work/zapp/src/split/bluetooth/central.c`.
12. Make sure that each peripheral sends a complete 16-byte position bitmap in receiver layout order.

**CAUTION:** Stop if a report is shorter than 16 bytes or the position order differs.

The file `receiver/sofle58.keymap` uses a Lily58 transform. Its rows have 12, 12, 12, 14 and 8 positions.
Read the [architecture guide](ARCHITECTURE.md) before you transfer custom bindings and behaviors to the receiver.

## 3. Establish identities and plan pairing

1. Get each static random BLE identity address from the peripheral configuration or verified board diagnostics.
2. Make sure that the addresses are different. If you cannot verify both addresses, stop.
3. Follow the [profile instructions](SETUP.md#private-test-receiver). Enter the left address first.
4. Use display order. Do not reverse the bytes.
5. If the halves have bonds, agree on a migration and pairing procedure before you install firmware.

**CAUTION:** Do not use a USB serial number, a temporary scan address or the old dongle address.
Do not copy settings, credentials or identities from another board.

The generator checks the address format only. It does not replace `profiles/local.h` or transfer pairing keys.
A normal reset does not clear a bond. A change to the host Bluetooth profile does not necessarily release the split connection.
If you need immediate access to the original keyboard, use spare hardware. See [ZMK connection troubleshooting](https://zmk.dev/docs/troubleshooting/connection-issues).

## 4. Cut over and prove it works

1. Get approval for each device and image that you must change.
2. Check each target immediately before you write to it.
3. Install only the necessary half images with the applicable bootloader procedure.
4. Switch off the old central during pairing.
5. Follow the [receiver installation procedure](SETUP.md#flash-only-with-explicit-permission).
6. Supply power to both halves near the receiver.
7. Wait for USB detection and both key subscriptions.
8. Do the [acceptance checks](TROUBLESHOOTING.md#acceptance-checks) on each half.
9. Test modifiers across halves and all layers.
10. Repeat the checks after USB reconnection and after a cold start.

### If a test fails

1. Stop the installation.
2. Disconnect Shuniu.
3. Get approval to restore the devices that changed.
4. Use only the original working image for each device.
5. Reconnect the original central.
6. If the bonds changed, use the agreed pairing procedure.
