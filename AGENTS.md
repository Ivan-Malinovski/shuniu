# Shuniu installation assistant

Use this runbook when asked to set up a keyboard. Follow the user's machine and repository rules. A setup request is not permission to reflash hardware, clear bonds, install services or publish files.

## Start read-only, before recommending a purchase or flash

If the user only wants a compatibility check, stop after the assessment. Do not start a build or ask for private identifiers.

1. Check `git status --short --branch`, `git worktree list` and `git rev-parse --short HEAD`. Keep unrelated edits. Read [hardware](docs/HARDWARE.md), [migration](docs/MIGRATION.md), [setup](docs/SETUP.md) and [USB policy](docs/USB.md). Use Linux x86-64 for the documented installation path. Lily58 is the hardware-tested keyboard, not a requirement.
2. Inventory the actual display revision, controller on each half, shield names, current central, board-specific bootloader and known-good recovery images. Inspect the user's **designated** ZMK config, not personal directories. Check generated roles, layout transforms, BLE address source and version compatibility. Do not copy addresses from another build. Keep identifiers and backups out of logs and commits. Keep them local unless the owner explicitly selects the hosted build below.
3. Report one of: **build-only**, **compatible peripherals**, **migration needed**, **unsupported/unknown**. State what is known, what is missing and which devices would change. Ask only for missing facts. On unknown hardware, no spare input method, unclear bond ownership or missing recovery plan, stop before writes to devices.

## Decide what is compatible

- **Receiver:** confirm Guition JC4827W543 IPS (ESP32-S3-N4R8), NV3041A LCD and GT911 touch. For anything else, stop the installation and use the [community port guide](docs/BOARD-PORTS.md). A keyboard profile cannot change the display driver. Do not recommend buying an untested board as a drop-in replacement.
- **Keyboard:** check [both BLE peripheral roles](docs/MIGRATION.md#other-zmk-split-keyboards), distinct static random identities, compatible split service and the complete 16-byte position bitmap. A regular central-left split needs migration. A wired split or ordinary Bluetooth HID keyboard cannot pair directly.
- **Layout:** compare position order on both halves with the designated keymap. Check layers, encoder count and custom behaviors. Equal key counts are not enough. For a different keymap, use a [layout profile](docs/LAYOUTS.md), not the default Lily58 image. Report untested layouts as such.

## Choose a build path

- Check disk space and machine load first. Run the offline tests and bootstrap preflight in [Setup](docs/SETUP.md). Confirm large downloads first. Use a fresh checkout for bootstrap; never replace the user's SDK. `tools/smoke.sh` is a synthetic compile, not flashable firmware. For a build-only trial, pass the selected JSON path to `bash tools/smoke.sh` or omit it for the default. Stop there.
- If a half needs a role change, follow [Migration](docs/MIGRATION.md) in the owner's separate ZMK workspace. Do not assume a board, flash address, storage layout, reset method or peripheral image. No automatic settings reset. The old receiver is not a flash target.
- **Local (default):** For a compatible pair, use `tools/make_profile.py` in left/right order. Verify `profiles/local.h` stays ignored. Select a permitted USB identity and set the intended board serial. Use `bash central.sh` for the default Lily58 or `bash central.sh profiles/layout.json` for a verified [layout profile](docs/LAYOUTS.md). Record revision, non-sensitive build options and image checksum. Stop after any failed build, even if an older image remains.
- **GitHub Actions (opt-in):** Read [Personal receiver](docs/ACTIONS.md) first. Explain that the runner processes BLE addresses. Get approval before using a trusted fork. Have the owner set the two secrets and public recipient directly. Never request an age identity file or paste secrets into chat. Only use the encrypted personal artifact from the intended commit. Decrypt locally, check the hash and VID/PID against the receipt, then follow the local flash procedure. Do not use CI smoke images.

## Flash and verify

- Before each hardware write, get explicit approval for that device and image. Confirm the recovery path. For a receiver flash, start `bash watch-flash.sh --flash "$APPROVED_SHA256"` **before** asking for BOOT + RESET. It can reboot a matching running receiver automatically. Never bypass identity, access or checksum checks. Wait for successful completion; a bootloader appearance alone is not success.
- Use the [Rust CLI](docs/CLI.md) without a daemon. Run `shuniu devices`. Replace `ID` with the matching opaque device ID, not the USB serial. Stop on ambiguous selection.
- Run `shuniu status --device ID`. Check `connected` and `subscribed` on **each** side. Ask the owner to type with both hands, then repeat the command. Both `presses` counters must increase. Repeat after USB reconnection.
- After reconnect, check `remembered` on both sides. Run `shuniu metadata --device ID`. For a two-bond installation expect `loaded` = 2 and `malformed` = 0. Check [Troubleshooting](docs/TROUBLESHOOTING.md) instead of repeating flashes. Set up [the optional companion](docs/COMPANION.md) only after keyboard input works; do not install duplicate instances.

## Handoff

Report tested revision and checksum, what was changed, which checks passed on hardware versus in simulation, remaining blockers, rollback instructions and any services left running. Never claim that compilation proves pairing or that the prototype's recovery image works on another device. For contributions, see [architecture](docs/ARCHITECTURE.md) and [release gates](docs/RELEASE.md).

## Single source of truth

This checkout owns the receiver, ZMK modifications, UI, simulator, native host and installation documentation. Do not mirror edits into older hardware prototypes. Keep site-specific inputs under ignored `profiles/`, never copy their USB identity into this tree, and build release checks from source without private overrides. A successful in-house build or existing prototype test does not qualify the public descriptors or constitute a release.
