<p align="center">
  <img src="docs/logo.svg" width="360" alt="Shuniu">
</p>

# Shuniu · 枢纽

**The center of your split keyboard.**

[**Gallery**](docs/GALLERY.md) · [Display simulator](docs/SIMULATOR.md) · [Native Rust host](host/README.md) · [Control Shuniu from a terminal or coding agent](docs/CLI.md) · [Linux setup](docs/SETUP.md)

Shuniu turns a 4.3-inch ESP32-S3 touchscreen into the Bluetooth central for a split ZMK keyboard. Plug it into a computer over USB and put it between the halves. It receives keystrokes, shows the active layer and battery levels, and doubles as a multitouch trackpad.

<p align="center">
  <img src="docs/previews/hearth.png" width="48%" alt="Hearth clock and nighttime landscape">
  <img src="docs/previews/typing.png" width="48%" alt="Typing speed and Shunya on a split keyboard">
</p>

**New colour experiment: [3D Shunya](docs/ORBIT.md)** · [Interactive offline HTML](docs/shunya.html) · [Watch the simulator spin](docs/previews/shunya.gif). In a colour build, hold the Typing cat for 750 ms and release to switch between 2D and 3D.

*Simulator captures using the firmware renderer. [See the cat in motion](docs/previews/typing-cat.gif). Each half of the split keyboard moves its own paw. Tap the cat to switch between cream and silver.*

**v0.1.0 · Linux · source only.** Tested on one Linux desk setup with a private test USB identity. [Read the release notes](docs/RELEASE-NOTES.md) before building. No universal firmware image, assigned product ID or automatic pairing wizard.

| Part | Target |
| --- | --- |
| Receiver | **Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8)** — the only display board tested. NV3041A LCD, GT911 capacitive touch. |
| Keyboard | Two compatible ZMK **peripheral** halves with known static random BLE addresses. [Layout profiles](docs/LAYOUTS.md) support existing keymaps. Only Lily58 has been hardware-tested. |
| Host | Linux; keyboard and trackpad work without the companion |
| Optional companion | Rust CLI, tray or foreground service for Linux, Windows and macOS (preview); clock, system stats, agents and plugin cards |

A normal central-left ZMK-split keyboard is **not** ready to pair as-is, although it is very easy. [Read the setup and recovery guide](docs/SETUP.md) before touching either half. For a build-only trial, use [the smoke test](docs/SETUP.md#build-without-hardware). Never distribute devices using the shared private test ID.

## Where to start

| I want to… | Read |
| --- | --- |
| Buy the right display and accessories | [Hardware checklist](docs/HARDWARE.md) |
| Follow compact display support or suggest a board | [Roadmap](ROADMAP.md) |
| Switch from a central half or nRF dongle | [Migration guide](docs/MIGRATION.md) |
| Have a coding assistant guide installation | [Assistant runbook](AGENTS.md) |
| Build on GitHub without the ESP32 SDK | [GitHub Actions](docs/ACTIONS.md) |
| Try a build without touching hardware | [Build-only trial](docs/SETUP.md#build-without-hardware) |
| Test the latest Guition firmware and compare graphics performance | [Desk checklist](docs/GUITION-TEST.md) · [Build options](docs/PERFORMANCE.md) |
| Run the Linux tray or headless service | [Native Rust host](host/README.md) |
| Enable the clock, system stats and agent updates at login | [Linux companion](docs/COMPANION.md#native-linux-login-service) |
| Switch keyboard and touchpad output between USB and a Bluetooth host | [Connections (experimental)](docs/CONNECTIONS.md) |
| Diagnose a missing half, blank clock or touchpad issue | [Troubleshooting](docs/TROUBLESHOOTING.md) |
| Port a layout or contribute code | [Architecture](docs/ARCHITECTURE.md) |

**Example assistant prompt:** “Read `AGENTS.md` in https://github.com/Ivan-Malinovski/shuniu and assess my keyboard for Shuniu. Start with a read-only inventory. Tell me which devices would need changes, what to back up and how to roll back. Stop before writes or flashing.”

## Release scope

Linux x86-64, a Lily58 peripheral pair and the board above. No other receiver model has been tested. Windows and macOS builds are experimental. A compatible ZMK peripheral pair is required; the optional V2 power protocol is not part of stock ZMK. Do not expect configurable half sleep on stock firmware. See the [release checklist](docs/RELEASE.md) for what has and has not been validated.

## At your fingertips

[View the new Settings layout and rotation controls](docs/RELEASE-NOTES.md#settings)

- Swipe between Home, Agents, Layers, Typing, System and Touchpad. Tap the cog to adjust brightness, sleep, theme, rotation choices, animations and page visibility. Settings returns to Home after a minute without a screen touch, even if you keep typing.
- Three-finger tap to jump to the touchpad. Tap **EXIT** to return. The host handles multitouch gestures. Tap the speed indicator to change gain.
- Swipe up for playback, mute and volume controls; swipe down to hide them. On Typing, each paw taps the matching keyboard half.
- Tap **USB / BT** or press **Nav + Mute** (default Lily58) to switch keyboard and touchpad together. Hold the badge for [Connections and local names](docs/CONNECTIONS.md#quick-switch-and-local-names), or double-tap for brightness. Rotation is under **Settings → Display → Rotation**.
- The Linux companion can show [Now Playing](docs/PLUGINS.md#now-playing-linux) from a local player or browser. It is off by default.
- Tap the Home clock for a [countdown or Pomodoro](docs/CLI.md#timer-and-pomodoro). Hold the clock to start the last timer, pause or resume. No companion required.
- Hearth is the default. In colour builds, tap **Settings → Display → Theme** to cycle through the original palettes, Blue Lagoon+, NOIR Dark and NOIR Light. **Anti-alias** defaults to **Auto**: crisp edges for Hearth, Fjord and Plum; smoothing for Blue Lagoon+ and both NOIR themes. Choose **Off** or **On** to override it across themes. [Compare the designs](docs/GALLERY.md#colour-themes) or [make a theme](receiver/THEMING.md).

## Try it without hardware

On Linux with a C compiler, Rust, pkg-config and SDL2 development headers:

```bash
bash simulator/run.sh
```

Open Typing with `5`, tap `Z` and `X` to tap the split keyboard, and use `P` to switch coats. [All controls](docs/SIMULATOR.md) · [Changelog](CHANGELOG.md) · [Contributing](CONTRIBUTING.md)

## Development

<img src="docs/icon.svg" width="52" align="right" alt="Shuniu icon">


Run `bash tools/check-host.sh` for offline tests. Firmware lives in `receiver/` and a modified ZMK application in `work/zapp/`. For the headless [Rust companion](host/README.md), select your receiver with `shuniu devices`, then run `shuniu serve --device ID --agents` using its ID. It sends aggregate states, not conversation text. Process activity alone cannot tell whether an agent finished a task.

Original Shuniu contributions are [MIT licensed](LICENSE). See [third-party notices](docs/NOTICES.md), [USB policy](docs/USB.md) and [release checks](docs/RELEASE.md).
