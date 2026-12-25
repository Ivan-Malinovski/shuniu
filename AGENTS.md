# Shuniu installation assistant

Use this runbook when asked to set up a keyboard. Follow the user's machine and repository rules. A setup request is not permission to reflash hardware, clear bonds, install services or publish files.

## Start read-only

1. Check `git status --short --branch`, `git worktree list` and `git rev-parse --short HEAD`. Keep unrelated edits. Read [hardware](docs/HARDWARE.md), [migration](docs/MIGRATION.md), [setup](docs/SETUP.md) and [USB policy](docs/USB.md). This checkout targets Linux x86-64 and a specific Lily58 configuration, not arbitrary boards.
2. Inventory the actual display revision, controller on each half, shield names, current central, board-specific bootloader and known-good recovery images. Inspect the user's **designated** ZMK config, not personal directories. Check generated roles, layout transforms, BLE address source and version compatibility. Do not copy addresses from another build. Keep serial numbers, addresses, backups and generated profiles local and out of logs/commits.
3. Report one of: **build-only**, **compatible peripherals**, **migration needed**, **unsupported/unknown**. State what is known, what is missing and which devices would change. Ask only for missing facts. On unknown hardware, no spare input method, unclear bond ownership or missing recovery plan, stop before writes to devices.

## Build and verification gates

- Check disk space and machine load first. Run the offline tests and bootstrap preflight in [Setup](docs/SETUP.md). Confirm large downloads first. Use a fresh checkout for bootstrap; never replace the user's SDK. `tools/smoke.sh` is a synthetic compile, not flashable firmware. A build-only request ends here.
- If a half needs a role change, follow [Migration](docs/MIGRATION.md) in the owner's separate ZMK workspace. Do not assume a board, flash address, storage layout, reset method or peripheral image. No automatic settings reset. The old receiver is not a flash target.
- For a compatible pair, use `tools/make_profile.py` in left/right order. Verify `profiles/local.h` stays ignored. Select a permitted USB identity and set the intended board serial. Use `bash central.sh` for the default Lily58 or `bash central.sh profiles/layout.json` for a verified [layout profile](docs/LAYOUTS.md). Record revision, non-sensitive build options and image checksum. Stop after any failed build, even if an older image remains.
- Before each hardware write, get explicit approval for that device and image. Confirm the recovery path. For a receiver flash, start `bash watch-flash.sh --flash "$APPROVED_SHA256"` **before** asking for BOOT + RESET. It can reboot a matching running receiver automatically. Never bypass identity, access or checksum checks. Wait for successful completion; a bootloader appearance alone is not success.
- Require both subscriptions and advancing counters from **each** side, including after USB reconnection. Check [Troubleshooting](docs/TROUBLESHOOTING.md) instead of repeating flashes. Set up [the optional companion](docs/COMPANION.md) only after keyboard input works; do not install duplicate instances.

## Handoff

Report tested revision and checksum, what was changed, which checks passed on hardware versus in simulation, remaining blockers, rollback instructions and any services left running. Never claim that compilation proves pairing or that the prototype's recovery image works on another device. For contributions, see [architecture](docs/ARCHITECTURE.md) and [release gates](docs/RELEASE.md).

## Single source of truth

This checkout owns the receiver, ZMK modifications, UI, simulator, native host and installation documentation. Do not mirror edits into older hardware prototypes. Keep site-specific inputs under ignored `profiles/`, never copy their USB identity into this tree, and build release checks from source without private overrides. A successful in-house build or existing prototype test does not qualify the public descriptors or constitute a release.
