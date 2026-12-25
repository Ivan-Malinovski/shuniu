# Shuniu native host

The native host includes a command-line interface (CLI) and a desktop application. Neither program needs Python or Qt.

**CAUTION:** Use only one companion for each receiver. Before migration, disable automatic startup in the old application.

The local protocols for hooks and v1 cards have not changed. Select the receiver and the integrations again after migration. You do not need to install new firmware for existing commands.

## Build from source

This release includes source files only. You need current stable Rust, Cargo and a system linker. The first build needs network access and several GB of free disk space.

### Linux CLI and foreground service

1. Open a terminal in the repository root directory.
2. Run these commands in sequence:

```bash
cd host
cargo build --locked --release --no-default-features --bin shuniu
./target/release/shuniu devices
```

This procedure does not build the tray application. If `shuniu` is not on `PATH`, use `./target/release/shuniu` in the examples.

The native host detects receivers directly. Only the firmware tools need `SHUNIU_USB` and `SHUNIU_SERIAL`.

## Optional desktop app

Use the procedure for your operating system. For development tests, run `cargo test --locked` in `host/`.

### Linux

1. Use a standard user account with [access to the receiver](../docs/SETUP.md#private-test-receiver).
2. In `host/`, run `cargo build --locked --release --bins` instead of the CLI build command.
3. Run `./target/release/shuniu-desktop --self-test`.
4. If the test passes, run `./target/release/shuniu-desktop`.

The tray uses StatusNotifierItem. The application window also has controls.

### Windows (experimental)

1. Install the MSVC build tools.
2. In `host/`, run `cargo build --locked --release --bins`.
3. Run `target\release\shuniu-desktop.exe`.

### macOS (experimental)

1. Install current stable Rust with rustup and the Apple Command Line Tools.
2. Open `host/` in a checkout with write access.
3. For a test, run `bash Start-Mac.command`.

The script builds for the local processor, does a self-test and opens the application. The local signature is ad hoc. The application is not notarized.

For permanent installation:

1. Run `bash Start-Mac.command --build-only`.
2. Copy `target/release/Shuniu.app` to Applications.
3. Start the application from Applications before you enable automatic startup.

If the application cannot find Herdr on `PATH`, use the terminal companion instead.

### Connect the receiver

1. Select **Scan**.
2. Select the correct receiver.
3. Select **Connect**.
4. Make sure that you can type with both halves.
5. Make sure that the clock and system data change.
6. Disconnect the receiver.
7. Connect the receiver again.
8. Check the clock again.
9. Enable one optional integration at a time.

If native gestures do not operate correctly, select **Settings → Touchpad → Mouse** on the receiver. Power controls, cards and menus need compatible firmware. The application does not install firmware.

Keep `~/.shuniu/host.json` private. It contains the USB identity, serial number and selected options. **Forget** disconnects the receiver and removes the selection.

Disable **Start at login** before you move or remove the application. This option uses XDG autostart, a per-user LaunchAgent or HKCU Run. To stop the application, select **Quit**. If a tray is available, closing the window only hides it.

## Linux release

For [automatic startup](../docs/COMPANION.md#native-linux-login-service), use the service instead of the tray.

1. Run `shuniu devices`.
2. Replace `ID` with the exact receiver ID.
3. Remove the options for integrations that you do not need.
4. Run `shuniu serve --device ID --wait-device --herdr --agents --cards --now-playing`.

**NOTE:** The Linux `--now-playing` option enables cards and reads MPRIS data. Titles can appear in screenshots. Do not start a second media publisher. In the tray, use **Plugin cards**. The host requires the release USB descriptors, not the prototype descriptors.

## CLI

[Quick start and everyday controls](../docs/CLI.md) · [Automation](../docs/AUTOMATION.md)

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

Instead of the tray, run `shuniu serve --device ID --wait-device --herdr --agents --cards`. Omit unneeded flags. Without `--wait-device` the selected receiver must be present at startup. The foreground companion reconnects; Ctrl+C stops it. Use one process per user. `--agents` enables process detection and explicit Claude/Codex hooks. No prompts needed. Add `--usage` for [plan limits on Agents](../docs/COMPANION.md#plan-limits-on-agents-page-two) from Codex and the Claude Code status line. Use `--no-codex` or `--no-claude` to exclude a provider. The receiver can also hide agents in **Settings → Status → Agents**. In a separate terminal:

```sh
shuniu event claude working editor
shuniu event codex blocked terminal
shuniu card todos 'TODO: 3 OPEN' --ttl 90
shuniu todos tasks.md
shuniu notify 'BUILD DONE'
shuniu card todos ''
```

`event` accepts working, blocked, idle, done or off. Hooks are best effort; check `delivery` for offline. Cards are local, not executable, up to 20 display characters. Empty text removes a card. Sending to a local endpoint does not confirm display or enable a disabled integration.
