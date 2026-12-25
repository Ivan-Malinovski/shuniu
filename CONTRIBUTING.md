# Contributing to Shuniu

**Have another ESP32-S3 display?** [Offer to test or start a board port](docs/BOARD-PORTS.md).

The release targets the **Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8)** on Linux. Lily58 is the tested keyboard layout. See [other ZMK splits](docs/MIGRATION.md#other-zmk-split-keyboards) for porting requirements. Start with the [architecture](docs/ARCHITECTURE.md). You do not need a receiver for UI work.

- Run `bash tools/check-host.sh` and `bash simulator/run.sh --sanitize`. Use `bash simulator/run.sh` for visual checks. Include portrait and landscape comparisons for UI changes; explain intentional pixel changes before updating the golden digest.
- For host changes run `cd host && cargo test --locked && cargo build --locked --bins && target/debug/shuniu-desktop --self-test`. Do not interact with a live keyboard in automated tests.
- For firmware builds follow [Setup](docs/SETUP.md). Keep the first known-good recovery image. Never flash the synthetic build. Report actual hardware results separately from simulator checks.
- Keep changes small. Include reproduction steps, the tests run and any compatibility impact. Document the origin and license of assets and upstream changes. Original contributions are MIT; retain upstream terms.
- Never submit private addresses, serials, local configuration, key logs, personal media titles or firmware dumps. See [private reporting](SECURITY.md).
