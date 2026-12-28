# Shuniu developer setup

Use Linux x86-64. You need Bash, GCC, Git, curl, tar, xz, sha256sum and the device tree compiler (`dtc`). Use Python 3.13 with `venv` and `pip`. The `uv` tool can find an existing Python installation.

1. Check [hardware compatibility](HARDWARE.md).
2. Read the [migration procedure](MIGRATION.md).
3. For installation with a coding assistant, start with [AGENTS.md](../AGENTS.md).
4. Open a terminal in the root directory of a new source checkout.

To build on GitHub instead, see [Personal receiver](ACTIONS.md). You still need local tools to flash.

## Build without hardware

For a display preview only, use the [simulator](SIMULATOR.md).

**CAUTION:** The test image contains simulated addresses. Do not write this image to a receiver.

1. Check the available disk space.
2. Get approval for the large downloads before you use `--download`.
3. Run the commands below one at a time.
4. If a command fails, stop. Do not replace an existing workspace or use an old image.

```bash
bash tools/check-host.sh
bash tools/bootstrap.sh             # preflight only
bash tools/bootstrap.sh --download  # fresh checkout; SDK, modules, radio libraries, Python
bash tools/smoke.sh                 # disposable build, no flashing
```

The setup script does not install system packages. Only `--download` starts the dependency downloads.
The smoke test checks the revisions in `tools/modules.lock` and seven ESP libraries. It removes its temporary directory after the test.
The manual Receiver preview workflow does not publish an image. See [verification limits](RELEASE.md) for the clean installation tests.

Use the modified application in `work/zapp`. Do not substitute upstream ZMK or use the inherited west manifest.

## Before touching hardware

The supplied configuration is for Lily58. For a different keyboard, do the [compatibility checks](MIGRATION.md#other-zmk-split-keyboards) first.

**CAUTION:** Stop if the hardware, layout or addresses do not match. Do not erase settings to correct a connection fault.

1. Make sure that the receiver is a Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8).
2. Check for an NV3041A display controller, a GT911 touch controller and 4 MiB of flash memory.
3. Check the shield, matrix, static random BLE address and split service on each half.
4. Make sure that both halves use `CONFIG_ZMK_SPLIT_ROLE_CENTRAL=n`.
5. If a half operates as a central, follow [Migration](MIGRATION.md). This repository does not build firmware for the halves.
6. Prepare a second input device.
7. Keep the old dongle, bonds, firmware images, partition data and checksums.
8. Agree on a recovery procedure before you change firmware or bonds.
9. Check the default `receiver/sofle58.keymap` or prepare a [layout profile](LAYOUTS.md).
10. Select a [USB identity](USB.md).
11. Remove the colons from the ROM USB serial number.
12. Disconnect the receiver, then reconnect it to confirm its identity. Do not use the port alone for identification.

## Private test receiver

**CAUTION:** Use `SHUNIU_USB=test` only for private tests. Do not distribute devices or firmware with this ID.

Replace the serial number and the two address placeholders before you run these commands. Put the left address first.

```bash
export SHUNIU_USB=test  # shared private test ID only, never distribute
export SHUNIU_SERIAL='REPLACE_WITH_12_HEX_DIGITS'
python3 -B tools/make_profile.py LEFT RIGHT  # replace with C2:11:22:33:44:55 format
bash central.sh  # for a custom layout, use: bash central.sh profiles/layout.json
sha256sum work/central/zephyr/zmk.bin
python3 -B usb_identity.py --rules
```

Keep `profiles/local.h` private. Git ignores this file. The generator does not replace an existing profile.
It checks the static random address format and converts the addresses to Zephyr byte order. It does not transfer bonds.

1. Ask your administrator to check the serial-specific Linux access rules that `--rules` prints.
2. After approval, install the rules before the seat rules, for example as `70-shuniu.rules`.
3. Reconnect the receiver.
4. Set the same USB variables in each terminal that uses the firmware tools.
5. If the profile or USB identity changes, build the firmware again.

## Flash only with explicit permission

**CAUTION:** The script writes the receiver image at offset zero. Do not use it for the keyboard halves.

For automatic reboot, [build the Rust CLI](CLI.md). The watcher uses `SHUNIU_CLI` if set, then `host/target/release/shuniu`, then `shuniu` on PATH. Manual boot also works without the CLI.

1. Check the build result, receiver identity and image checksum.
2. Get the owner's approval for this receiver and this image.
3. Set `APPROVED_SHA256` to the approved checksum (64 lowercase hexadecimal digits). Do not substitute a newly calculated value.
4. Before you enter ROM mode, run `bash watch-flash.sh --flash "$APPROVED_SHA256"`.
5. If the receiver does not enter ROM mode automatically, use this sequence:
   1. Hold BOOT.
   2. Press and release RESET.
   3. Release BOOT.
6. If the identity or checksum does not match, stop. Do not bypass the checks.
7. If the system requests port access, check the device before you approve access.
8. Wait for the script to confirm the write and detect the keyboard.

**NOTE:** The script checks the build receipt and image checksum again after the wait. Without arguments, `bash watch-flash.sh` only waits for ROM mode.

## Verify and recover

Run `shuniu devices` with the [Rust CLI](CLI.md). Replace `ID` with the matching receiver ID.

1. Run `shuniu status --device ID`.
2. Check for `connected` and `subscribed` set to `true` on both sides.
3. Press keys on each half.
4. Run the status command again.
5. Make sure that both press counters increase.
6. Disconnect and reconnect the USB cable.
7. Wait for both subscriptions.
8. Run the status command again.
9. Check for `remembered: true` on each side.
10. Run `shuniu metadata --device ID`.
11. Check for `malformed=0`. With only the two halves bonded, expect `loaded=2`. This counts all bonds loaded at startup, so a saved [Bluetooth host](CONNECTIONS.md) can raise the count after reboot. Do not erase bonds to force a count of two.

If a half does not connect, check its power supply. Press its reset button once. If the fault continues, see [Troubleshooting](TROUBLESHOOTING.md).

**CAUTION:** For recovery, use only an approved image with the correct checksum and partition layout. Do not use a backup from another device.

### Optional checks

For the current experiments use the [Guition desk checklist](GUITION-TEST.md), including the colour reference and vector comparison builds.

- Test the keyboard and touchpad without the companion.
- To check the clock and telemetry, [start the Rust companion](COMPANION.md#try-it-in-a-terminal).
- Reconnect the receiver to a different USB port.
- To restrict rotation to two angles, run `shuniu rotations 180,270 --device ID`.
- Save a screenshot to a new file with `shuniu screenshot desk.png --device ID`.

Git ignores the output in `work/` except for the modified application. For automatic startup and hooks, see [Companion](COMPANION.md).
