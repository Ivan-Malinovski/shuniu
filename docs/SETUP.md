# Shuniu developer setup

Linux x86-64, Bash, GCC, Git, curl, tar, xz, sha256sum, device tree compiler (`dtc`), Python 3.13 with venv and pip. `uv` can locate an already-installed Python. Use a fresh checkout. Run commands from its root. The setup downloads large dependencies only with `--download`; check storage and get permission first. It installs no system packages. If interrupted, inspect the partial workspace; do not overwrite an existing one.

Check [hardware compatibility](HARDWARE.md) and [migration](MIGRATION.md) before planning a hardware install. For assistant-guided setup, start with [AGENTS.md](../AGENTS.md).

## Build without hardware

For just a UI preview, [run the simulator](SIMULATOR.md) instead. For the receiver build below, use a fresh source directory. Stop if a step fails; do not continue with an old image.

```bash
bash tools/check-host.sh
bash tools/bootstrap.sh             # preflight only
bash tools/bootstrap.sh --download  # fresh checkout; SDK, modules, radio libraries, Python
bash tools/smoke.sh                 # disposable build, no flashing
```

The smoke test checks tracked module revisions against `tools/modules.lock` and validates seven ESP libraries. The manual Receiver preview workflow runs the offline checks and fresh bootstrap without publishing an image. The smoke test uses synthetic addresses and a shared test ID. It deletes only its own temporary directory. The fresh-download workflow was tested locally with an empty HOME and minimal PATH on Linux x86-64. See [verification limits](RELEASE.md). Use the included modified `work/zapp`, not upstream ZMK or its inherited west manifest.

## Before touching hardware

1. Confirm **Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8)** (NV3041A, GT911, 4 MiB; only tested receiver) and two **already compatible** Lily58 peripherals. Verify each half's shield, matrix, static random address and split service. Both need `CONFIG_ZMK_SPLIT_ROLE_CENTRAL=n`. A stock left central needs separate peripheral firmware. This repository does not build the halves. Stop on unknown hardware, missing addresses or a different layout.
2. Have another input device ready. Preserve the old dongle, bonds, known-good images, partition information and checksums. A new profile does not transfer a bond. If changing half firmware or bonds is necessary, agree on migration and rollback first. Never erase settings as a troubleshooting shortcut.
3. Review `receiver/receiver.overlay`, `receiver/sofle58.keymap` and the layer hints. Select a [USB identity](USB.md). Get the board serial from its ROM USB serial (remove colons). Verify the intended board by unplugging/replugging. Do not select by USB port alone.

## Private test receiver

```bash
export SHUNIU_USB=test  # shared private test ID only, never distribute
export SHUNIU_SERIAL='REPLACE_WITH_12_HEX_DIGITS'
python3 -B tools/make_profile.py LEFT RIGHT  # replace with C2:11:22:33:44:55 format
bash central.sh
sha256sum work/central/zephyr/zmk.bin
python3 -B usb_identity.py --rules
```

Keep `profiles/local.h` private. Git ignores it and the profile generator never overwrites it. The generator validates static random address format and converts display order to Zephyr byte order. The rules command prints serial-scoped Linux access rules; it installs nothing. Review with your administrator before installation (e.g. `70-shuniu.rules` before seat rules), then reconnect. Set the same environment in each shell. Rebuild whenever the profile or USB identity changes.

## Flash only with explicit permission

Check the build result, identity and checksum first. Set `APPROVED_SHA256` to the exact 64 lowercase hex digits approved by the owner, not a fresh lookup at flash time. The watcher requires a matching successful `central.sh` build receipt and rechecks the image after waiting. `bash watch-flash.sh` without arguments only waits for ROM mode. For an approved write, **start `bash watch-flash.sh --flash "$APPROVED_SHA256"` before entering ROM mode**. Existing matching Shuniu firmware can enter ROM automatically. For first install, hold BOOT, tap RESET and release BOOT. The watcher writes the receiver image at offset zero, not the halves. It may prompt for port access. Stop on an identity mismatch; never bypass the check.

## Verify and recover

Run `python3 -B panelctl.py status`. Require `links=3`, `subL=1`, `subR=1`. Type on each side and run it again to confirm both press counters advance. Reconnect USB, wait for subscriptions, then check `rememberedL=1` and `rememberedR=1` in `status`. Use `python3 -B panelctl.py metadata` for `loaded=2` and `malformed=0`. If one half is missing, verify power and tap its reset once. For recovery use only an approved image and matching partition layout after checking its checksum. Do not substitute someone else's backup.

The keyboard and trackpad should work without any service. For time and telemetry, [try the Rust companion](COMPANION.md#try-it-in-a-terminal). Verify the clock and reconnect on another USB port. Use `python3 -B panelctl.py rotations --allow 180 270` to restrict the rotation cycle. Optional screenshots require Pillow in the host Python environment. The `work/` output folder is ignored except for the modified application.

For login autostart and lifecycle hooks, see [Companion](COMPANION.md). For missing links or a blank clock, see [Troubleshooting](TROUBLESHOOTING.md).
