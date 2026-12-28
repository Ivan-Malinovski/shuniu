# v0.1.0 · source-only release checklist

**Source release · limited hardware testing.** The only tested receiver board is the Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8). Prototype testing and synthetic builds are separate evidence. Do not infer testing of a new USB identity from a successful private build.

[Source and attribution review](SOURCE-REVIEW.md) · [Third-party notices](NOTICES.md) · [USB policy](USB.md)

## Candidate workflow

For a committed, clean checkout use `bash tools/package-release.sh` on Linux. It requires the bootstrapped firmware toolchain and a populated Cargo cache (run the locked Rust tests once with network access first). It builds a detached snapshot offline, runs the checks below plus native tests and desktop self-test, and verifies the archive against the Git tree, including file modes, licenses and local documentation links. Use the archive and checksum under `work/releases/<full commit>/` only if `REVISION` matches `git rev-parse HEAD`. Older archives are not updated in place. This does not publish or qualify hardware.

Run `bash tools/release-check.sh` after bootstrap from a reviewed checkout with all intended files tracked. It exports only candidate source paths, rejects local profiles and generated binaries, runs the simulator, then compares two synthetic builds against pinned dependencies. It neither flashes nor publishes. A matching pair proves repeatability only with those inputs, not across toolchains. Separately run `cd host && cargo test --locked && cargo build --locked --bins && target/debug/shuniu-desktop --self-test`.

## Hardware evidence and open tests

Checked items below are historical prototype results, not approval of the current changes. Use the [Guition desk checklist](GUITION-TEST.md) to record new hardware results separately.

- [ ] Verify the boot keyboard and USB wake with host permission enabled and denied. Previous suspend/resume coverage did not test a keyboard wake request.
- [ ] Compare colour and vector builds, standby wake sources, companion compatibility and the unresolved first-motion symptom.
- [ ] Verify a Bluetooth host alongside both halves, exclusive keyboard and pointer routing, and a power-only cold start.

- [ ] Verify authorized test identity, serial-scoped Linux access and the exact recovery image on approved hardware.
- [x] Reconnect an already paired set after a receiver flash and verify both subscriptions and advancing press counters.
- [x] On Linux, unplug the receiver while holding Shift, release Shift and reconnect USB. No stuck modifier. One run needed a left-half reset; on repeat both halves subscribed automatically within 2.85 seconds of receiver boot.
- [ ] Fresh pairing on a spare pair and isolated BLE loss while holding a modifier with the receiver still connected. The USB unplug test does not cover this.
- [x] Linux host suspend/resume and receiver unplug/reconnect during a touchpad drag on the desk setup.
- [ ] Contact ID reuse, suspend during a held drag, and physical coverage of both pointer modes in all orientations.
- [x] Verify an existing stock backup and [precision opt-in](TOUCH.md) with factory and precision readback on the desk controller.
- [ ] Create a new backup on untouched stock hardware, cold-start and test all rotations.
- [ ] Repeat with no companion, then with the Rust service, optional agents, Now Playing and plugins.
- [ ] Run 24–48 hours on one unmodified candidate; record interval, actual per-side skip, sleep, wake and missed-input reports. A reset begins a new run.
- [ ] Keep fixed 120 experimental until supported by comparable runs. Check a stock peripheral pair separately from custom V2 halves.

## Verified locally

- `bash tools/check-host.sh`: 19 Python tests covering layout profiles, mocked flash, USB selection and plugin examples, 19 C programs and a [2,952-scene simulator gate](SIMULATOR.md) covering input delivery, geometry, touchpad, multitouch, repaint, shortcuts and dashboard state.
- Guition working tree based on `071e535` **with local changes**, not that commit alone: scene digest `a38406093dcfdc2e`; `cargo test --offline --locked --no-default-features --manifest-path host/Cargo.toml -j2` passed 47 tests, with the live playback test ignored. Default and combined vector configurations from the [desk checklist](GUITION-TEST.md#which-build-tests-what) compiled in isolated synthetic workspaces. S3 vector opcodes were present in the linked image. No device write, speed, current, wake or pairing result follows from these checks.
- Offline capture fixtures used 255 data reports for a solid RGB565 screen and 4,503 for an incompressible one. These are packet counts, not measured USB throughput. The elapsed time on actual artwork is unknown.
- On 2026-12-22 a fresh dependency download verified both SDK archives and all seven ESP32-S3 libraries. Tests and two builds from staged source with an empty HOME, minimal PATH and synthetic profiles passed on Linux x86-64. Both fresh-workspace builds yielded SHA-256 `0ad99c8470a2d669c5dc04c8055be83ba6fd0e0c92acec26513c226c70bde1a4`.
- The earlier locally installed dependency tree yielded `d789c2d794934aa1ba8918218dcb19eb0274443c5ed763c402a5434d151b51af` despite matching the Zephyr version string. The cause remains open. Do not claim cross-environment reproducibility or flash smoke-test images.
- On 2026-12-23 the candidate enumerated on Linux with the private test ID. Both paired V2 halves reconnected; both press counters and Rust companion telemetry advanced. The GT911 returned the stock 480×272 table and then 1920×1088 with filter 0 after explicit CLI commands. This covers one existing installation, not first-time pairing, recovery or a permanent USB identity.

## Before publishing source

- Recheck the file list and third-party notices at publication. Keep the [artwork attribution](NOTICES.md). Use only release-firmware captures.
- Bootstrap an independent checkout and repeat the synthetic build. Compare toolchain, module hashes, ESP libraries and generated configuration on any mismatch.
- Test an approved spare board: fresh pairing, cold reconnect, both counters, battery reporting, Linux USB detection, moving ports, touchpad gestures, sleep/wake, rotation persistence and recovery. Record an extended idle/typing battery run. Photograph the printed enclosure, then film real typing and cursor movement.
- Obtain explicit publication approval. Public source is a prerequisite for the proposed pid.codes application. Do not distribute test-ID devices or firmware binaries. See [USB policy](USB.md).

## Reliability changes awaiting hardware checks

- **Key releases:** Bluetooth queues full bitmaps; USB resends the latest report per ID after overflow, suspend or failed submission, excluding relative motion. Host tests check recovery, not controller timing. Under sustained overload intermediate taps can still be lost. Test a stalled consumer, six-key releases, disconnect with a modifier held, and suspend/resume.
- **Touch:** native lifts are queued separately from motion. Mouse button references roll back on submission failure. Test quick reuse of a contact ID, drag release, USB interruption and external navigation mid-touch.
- **Reconnect:** configured identities select slots without rewriting bonds. The receiver discovers CCC descriptors, requests an initial position bitmap and disconnects an unsubscribed half after a setup grace period. Test stale slots, missing services, held modifiers, and typing on the healthy half during recovery.
- **Flash selection:** simulated tests check watch-only, approval, failed builds and image replacement. Test the approved-digest workflow on a spare device before publication.
- **Companion:** verify simultaneous `shuniu watch --device ID` and telemetry. Stop and restart the companion on every page, in both orientations, including from Settings and ambient mode. Check hidden pages persist and WPM does not spike on leaving Settings.
- Synthetic builds check `CONFIG_HWINFO`; verify matching ROM/application serials on hardware. Include the installation runbook and all linked guides in the release commit. Record the vendored ZMK revision and dependency hashes; automate clean-checkout checks.

## Native host acceptance on Windows and macOS

Cross-compilation is not a hardware test. Use a disposable user profile and a fallback keyboard. Record host architecture, OS and build revision. Do not include receiver identifiers or playback metadata in reports.

1. Follow the [native source instructions](../host/README.md). Run the desktop self-test before connecting the device. Check `shuniu devices` with the receiver absent, attached and moved to another port. Confirm the same opaque ID survives reconnect and a second device cannot be selected accidentally.
2. Without a companion, type across halves and release a cross-half modifier. Check pointer movement, tap, scroll and lift in both orientations. Note whether the OS identifies a native touchpad; test mouse fallback separately. Suspend mid-drag, lift during sleep, resume and check for a stuck contact or replayed tap.
3. Run only one companion, select the receiver, and enable cards and agent hooks. Exercise the [CLI examples](../host/README.md#cli) with synthetic data. Confirm expired cards disappear and a reconnect restores fresh telemetry. On Windows check two concurrent senders; on macOS include a long home-directory path. Check the `hooks` and `cards` availability flags in `serve` output, not just successful process startup.
4. Check tray hide, quit, login startup, logout/login and startup removal. On macOS test from the installed app location on both Apple Silicon and Intel; on Windows use a standard user without elevation. Verify standalone keyboard input again after quitting. Linux Now Playing is not part of this test.
