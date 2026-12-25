# Shuniu Desktop preview

Start with the [native Rust app](../host/README.md) for a tray and CLI without Python or Qt. The instructions below cover the **Python reference** preview.

An optional tray or menu-bar companion. Typing, switching pointer modes and pairing do not depend on it. Use **one** companion at a time: do not run it alongside [the Linux service](COMPANION.md). These instructions cover the desktop app only; building and flashing firmware still targets Linux.

## Try it

- **Mac (Intel or Apple Silicon):** extract the source into a writable folder. In Terminal, from the extracted folder, run `bash tools/Start-Mac.command`. Review the prompt. It uses a checksum-pinned uv download, managed Python and Qt, not a system Python install. With Apple developer tools available it builds `work/mac-builds/<fingerprint>/Shuniu.app`; otherwise it runs from an isolated local environment. Keep the folder in place. For a bundle, quit and copy the app to Applications before enabling login. This is a local unsigned/unnotarized preview; don't disable Gatekeeper. If macOS asks for accessory access, check the device first.
- **Windows x64:** run `Shuniu.exe` from the extracted `Shuniu` folder. Keep `_internal` next to it. No administrator access needed.
- **Linux x64:** launch `Shuniu/Shuniu` as your desktop user. The [same scoped hidraw access](SETUP.md) as the CLI is required. Tray-less desktops can use Display controls in the window.

These are build targets, not claims of native testing or public binary downloads. Windows tests under Wine do not verify drivers. Both Mac architectures and Windows need physical testing.

1. Plug in the receiver. Confirm typing from both halves **before** starting the app. Select the matching USB identity and serial suffix, then Connect. The public app targets Shuniu firmware only. It saves the selected identity locally and retries after reconnect. Forget clears that selection, not BLE bonds.
2. Verify local time, CPU and memory. GPU is optional (NVIDIA CLI on Linux/Windows, unavailable on Mac). Keep typing while the companion is connected. If typing changes, quit the app and report the host OS and behavior, not your serial. Mac access requires shared HID mode; Windows targets the vendor collection, not the keyboard.
3. Try pointer motion, taps, scrolling and portrait. If gestures fail, on the receiver choose **Settings → Swipe Pages → Touchpad Mode → Mouse**, or hold the center of the touchpad header for 0.6 seconds. Native uses the host digitizer driver; Mouse trades gestures for compatibility. No app needed.
4. Display controls can open pages, rotate the screen and show/hide buttons. Commands need matching firmware. Unplug and reconnect; check that the clock resumes. Quit to verify standalone mode.
5. Integrations are opt-in. Enable [Plugin cards](PLUGINS.md) before sending a test card. Enable Herdr only if its CLI is on the app's PATH (a login app may not inherit shell settings). Claude/Codex use same-user process hints plus optional [hooks](COMPANION.md). Hook scripts and example plugins require Python and the adjacent `local_ipc.py` module; the bundled app does not require external Python. Agent hooks are not installed automatically. Clock, aggregate activity, metrics and any card text go over USB, not prompt or conversation content.

Closing hides the window if a tray is available. Use **Quit Shuniu** to exit. Start at login is off by default and bundle-only. Turn it off before moving/removing a bundle. It uses a per-user LaunchAgent on Mac, HKCU Run on Windows or XDG autostart on Linux. No system service is installed.

## Build locally

Use a fresh Python 3.12 virtual environment on the target OS; activate it first. From the repository root:

```sh
python -m pip install --only-binary=:all: -r tools/desktop.txt pyinstaller==6.22.3
python -m unittest test_desktop
python tools/build_desktop.py
```

For headless tests set `QT_QPA_PLATFORM=offscreen`. Output is in `work/desktop`. The builder runs an offline UI self-test, not a USB test. The manual Desktop preview workflow builds four separate targets. Keep builds private pending hardware testing, [notices](NOTICES.md), signing and release review.
