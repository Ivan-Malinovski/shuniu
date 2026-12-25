# Migrating a ZMK split keyboard

Shuniu replaces the **central**, not just the USB cable. A typical split ships with one central half. Shuniu needs **two peripherals**, each reporting positions for the same complete layout. The receiver holds the active keymap. There is no pairing wizard or half-flashing script in this preview.

| Starting point | Plan |
| --- | --- |
| No hardware yet | Run the [build-only trial](SETUP.md#build-without-hardware). Never flash its synthetic image. |
| Stock central left, peripheral right (or reversed) | Convert the current central to a peripheral in your ZMK workspace. Check the existing peripheral for compatible services, address and bonds before deciding whether it needs changes. |
| Existing external dongle | Both halves may already be peripherals. Verify them first. Keep the dongle and its storage unchanged; unplug it during the approved new-pair test. |
| Both peripherals already compatible and available to pair | Skip half builds. Go to the address and profile checks below. |
| Other split, unknown controller or no stable addresses | Stop at build-only. Porting the matrix, split protocol or identity strategy is a separate task. |

## 1. Make rollback possible

Keep a second input device available. Record board revisions, exact left/right shield names, bootloaders, ZMK revision, build options, storage layout and current central. Save the original keymap and known-good firmware for **each** target with checksums. Document the owner's original pairing procedure. A firmware file does not normally contain the live bond database. Reverting firmware alone may not restore a previous pairing.

## 2. Prepare peripherals only if needed

Use your existing, version-matched [ZMK build workspace](https://zmk.dev/docs/development/local-toolchain/build-flash). Do not use the Shuniu ESP32 build or guess a nice!nano revision. Preserve each side's physical shield, matrix transform, bootloader and partition settings. Start from the working build matrix and apply these settings to **the half builds only**, never globally to the receiver:

```ini
CONFIG_ZMK_SPLIT=y
CONFIG_ZMK_SPLIT_ROLE_CENTRAL=n
CONFIG_ZMK_BLE=y
CONFIG_ZMK_SPLIT_BLE=y
```

Verify the generated configuration enables the BLE split transport. Both peripherals must send the 16-byte full position bitmap in the receiver’s layout order. A shorter report is incompatible.

These are role requirements, not a complete board configuration. A custom shield may force a role in Kconfig. Build in separate output directories and verify the **generated** `zephyr/.config` for each, not just the input fragment:

```bash
grep -E '^(# )?CONFIG_ZMK_(SPLIT|SPLIT_ROLE_CENTRAL|BLE)(=| is not set)' "$BUILD_DIR/zephyr/.config"
```

Expect split and BLE enabled and `# CONFIG_ZMK_SPLIT_ROLE_CENTRAL is not set`. A missing symbol is not proof of compatibility. Confirm the split position service and position numbering against `work/zapp/src/split/bluetooth/central.c`. The bundled `receiver/sofle58.keymap` is used with a Lily58 transform despite its filename. It expects rows of 12, 12, 12, 14 and 8 positions. Transfer custom bindings and required behaviors to the receiver deliberately. See [architecture](ARCHITECTURE.md) before changing layouts.

## 3. Establish identities and plan pairing

Obtain the two distinct **static random BLE identity addresses** from the peripheral configurations or verified board-specific diagnostics. Do not use the receiver USB serial, a rotating scan address or an old dongle's address. If firmware uses a generated identity that cannot be established reliably, stop. The generator validates address shape, not ownership or radio behavior.

Use the [profile instructions](SETUP.md#private-test-receiver) with the left address first. Use display order, not reversed Zephyr bytes. `profiles/local.h` is ignored and creation refuses to overwrite an existing profile. A profile identifies candidates; it does not transfer pairing keys. Never copy another board's settings, credentials or identity.

If halves are already bonded, agree on a board-specific migration and re-pairing plan **before** flashing. See [ZMK split troubleshooting](https://zmk.dev/docs/troubleshooting/connection-issues). A single reset is not a bond reset. Do not assume a normal host Bluetooth profile switch frees the split link. Prefer spare hardware if the original pair must remain immediately usable.

## 4. Cut over and prove it works

1. With approval, flash only necessary halves using their documented bootloader procedure and matching images. Recheck each target before writing. Leave the old central powered off during pairing.
2. Follow [receiver setup](SETUP.md#flash-only-with-explicit-permission). Power the halves near the receiver and wait for USB and both subscriptions.
3. Verify both sides independently with [the acceptance checks](TROUBLESHOOTING.md#acceptance-checks). Test modifiers across halves and every layer. Reconnect USB, then repeat after cold starts.
4. If unsuccessful, stop. Restore only changed devices using their matching known-good images with approval. Disconnect Shuniu before reconnecting the previous central. If the original bonds changed, use the agreed re-pairing procedure. Never try unrelated recovery images.
