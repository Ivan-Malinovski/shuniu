# Shuniu Desktop preview

Start with the [native Rust app](../host/README.md) for a tray and CLI without Python or Qt. The instructions below cover the **Python reference** preview.

An optional tray or menu-bar companion. Typing, switching pointer modes and pairing do not depend on it. Use **one** companion at a time: do not run it alongside [the Linux service](COMPANION.md). These instructions cover the desktop app only; building and flashing firmware still targets Linux.

## Try it

- **Mac (Intel or Apple Silicon):** extract the source into a writable folder. In Terminal, from the extracted folder, run `bash tools/Start-Mac.command`. Review the prompt. It uses a checksum-pinned uv download, managed Python and Qt, not a system Python install. With Apple developer tools available it builds `work/mac-builds/<fingerprint>/Shuniu.app`; otherwise it runs from an isolated local environment. Keep the folder in place. For a bundle, quit and copy the app to Applications before enabling login. This is a local unsigned/unnotarized preview; don't disable Gatekeeper. If macOS asks for accessory access, check the device first.
- **Windows x64:** run `Shuniu.exe` from the extracted `Shuniu` folder. Keep `_internal` next to it. No administrator access needed.
- **Linux x64:** launch `Shuniu/Shuniu` as your desktop user. The [same scoped hidraw access](SETUP.md) as the CLI is required. Tray-less desktops can use Display controls in the window.

These are build targets, not claims of native testing or public binary downloads. Windows tests under Wine do not verify drivers. Both Mac architectures and Windows need physical testing.

### Connect and test the application

1. Connect the receiver.
2. Make sure that you can type with both halves before you start the application.
3. Start the application.
4. Select the matching USB identity and serial number suffix.
5. Select **Connect**.
6. Check the local time, CPU load and memory use.
7. Type with the companion connected. If typing changes, stop the application. Report the operating system and symptoms, not the serial number.
8. Test pointer movement, taps and scrolling in both orientations.
9. If gestures fail, select **Settings → Touchpad → Mouse**. Alternatively, hold the center of the touchpad header for 0.6 seconds.
10. Test the page, rotation and button controls with matching firmware.
11. Disconnect and reconnect the receiver.
12. Make sure that the clock updates again.
13. Select **Quit Shuniu** to check operation without the companion.

The application stores the selection and tries to connect again after USB reconnection. **Forget** clears the selection, not the BLE bonds. Use the Shuniu USB descriptors. macOS requires shared HID access. Windows uses the vendor collection, not the keyboard interface.

GPU data is optional. The NVIDIA CLI supplies it on Linux and Windows. It is not available on macOS. Native mode uses the host digitizer driver. Mouse mode does not provide native gestures. Neither mode needs the application.

### Optional integrations

- Enable [Plugin cards](PLUGINS.md) before you send a test card.
- Enable Herdr only if the application can find its CLI on `PATH`. Login applications can have a different `PATH`.
- Configure [hooks](COMPANION.md) separately for Claude or Codex. The application does not install hooks automatically.
- Keep `local_ipc.py` beside the Python hook and plugin scripts. These scripts need Python. The application bundle does not need an external Python installation.

USB carries clock data, aggregate activity, system data and card text. It does not carry prompts or conversations.

### Stop the application

1. Before you move or remove a bundle, disable **Start at login**.
2. Select **Quit Shuniu**. If the tray is available, closing the window only hides it.

Automatic startup is off by default. Only bundles have this option. It uses a per-user LaunchAgent on macOS, HKCU Run on Windows or XDG autostart on Linux. It does not install a system service.

## Build locally

Use a fresh Python 3.12 virtual environment on the target OS; activate it first. From the repository root:

```sh
python -m pip install --only-binary=:all: -r tools/desktop.txt pyinstaller==6.22.3
python -m unittest test_desktop
python tools/build_desktop.py
```

For headless tests set `QT_QPA_PLATFORM=offscreen`. Output is in `work/desktop`. The builder runs an offline UI self-test, not a USB test. The manual Desktop preview workflow builds four separate targets. Keep builds private pending hardware testing, [notices](NOTICES.md), signing and release review.
