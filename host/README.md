# Shuniu native host

Two binaries, no Python or Qt runtime. Do not run two companions for one receiver. Disable login startup in the old app before migrating. Existing hooks and v1 cards use the same local protocols; receiver selection and integration preferences do **not** migrate automatically. No reflash needed for existing firmware commands.

## Build from source

This release includes source, not prebuilt applications. Use current stable Rust, Cargo and a system linker. The first build needs network access and several GB of free space. From the repository root on Linux:

```bash
cd host
cargo build --locked --release --no-default-features --bin shuniu
./target/release/shuniu devices
```

This builds the CLI and foreground service without the tray. Examples below assume `shuniu` is on your PATH; otherwise use `./target/release/shuniu`. For login startup, see the [Linux service guide](../docs/COMPANION.md#native-linux-login-service). The native host discovers receivers directly; the `SHUNIU_USB` and `SHUNIU_SERIAL` shell settings are for firmware tooling and Python helpers.

## Optional desktop app

Run `cargo build --locked --release --bins` from `host/` instead. For development, run `cargo test --locked` there too.

* Linux: run `./target/release/shuniu-desktop --self-test`, then `./target/release/shuniu-desktop` as a normal user with [scoped hidraw access](../docs/SETUP.md#private-test-receiver). The tray uses StatusNotifierItem; the window also has controls.
* Windows (experimental): install MSVC build tools and run `target\release\shuniu-desktop.exe` after building.
* macOS (experimental): from `host/` in a writable checkout, use the app bundle script instead of the generic build. With current stable Rust (rustup) and Apple Command Line Tools installed, run `bash Start-Mac.command`. First build needs network access and several GB free. It builds for the Mac's current architecture, self-tests and opens a locally ad-hoc signed app. No notarization. For a permanent install use `bash Start-Mac.command --build-only`, copy `target/release/Shuniu.app` to Applications and launch there before enabling login. GUI login sessions may not have Herdr on PATH; use the terminal companion if necessary.

Scan, select the receiver, Connect. Verify typing still works, clock and metrics update, then unplug/replug. Enable optional integrations individually. Use Settings → Touchpad → Mouse on recent receivers if native touchpad input fails. Power, cards and newer menus require matching firmware. No updater or automatic flashing.

The app remembers the USB identity (including serial) and opt-ins locally in `~/.shuniu/host.json`; don't publish that file. Forget disconnects and removes the selection. Start at login uses XDG autostart, a per-user LaunchAgent or HKCU Run. Disable it before moving/removing the app. Quit via the menu or window; closing with a tray hides it.

## Linux release

Use `shuniu devices` and pass the exact opaque ID to `shuniu serve --device ID --wait-device --herdr --agents --cards --now-playing`. All integrations are optional. The Linux-only `--now-playing` flag enables cards and samples MPRIS; the tray exposes it under Plugin cards. Do not start a second media publisher. Titles can appear in screenshots. The CLI and tray target the release USB descriptors, not legacy prototypes.

## CLI

Use the binary beside the desktop executable (`.exe` on Windows). Examples assume it is on PATH. `schema` lists supported values. Commands return JSON v1; check both the exit code and `ok`. `watch` and `serve` stream JSON lines. IDs are opaque and local. Use the exact ID returned by `devices` for changes. Never guess which receiver to control.

```sh
shuniu schema
shuniu doctor
shuniu devices
shuniu status
shuniu policy
shuniu performance
shuniu page touchpad --dry-run
shuniu page touchpad --device ID
shuniu rotate 270 --save --device ID
shuniu rotations 180,270 --device ID
shuniu screenshot new.png
shuniu power balanced --device ID --wait 25
```

`sent` means transport success only. A confirmed power update needs this write's save receipt and both half acknowledgements; timeout doesn't undo a save. Check `policy` before retrying. `boot` is a separate maintenance operation requiring explicit device and confirmation; use the project's approved flash procedure instead. Do not overlap captures, updates or firmware writes. Screenshots require a new filename; older captures without a palette use Hearth.

Instead of the tray, run `shuniu serve --device ID --wait-device --herdr --agents --cards`. Omit unneeded flags. Without `--wait-device` the selected receiver must be present at startup. The foreground companion reconnects; Ctrl+C stops it. Use one process per user. `--agents` enables process detection and explicit Claude/Codex hooks. No prompts needed. In a separate terminal:

```sh
shuniu event claude working editor
shuniu event codex blocked terminal
shuniu card todos 'TODO: 3 OPEN' --ttl 90
shuniu todos tasks.md
shuniu notify 'BUILD DONE'
shuniu card todos ''
```

`event` accepts working, blocked, idle, done or off. Hooks are best effort; check `delivery` for offline. Cards are local, not executable, up to 20 display characters. Empty text removes a card. Sending to a local endpoint does not confirm display or enable a disabled integration.
