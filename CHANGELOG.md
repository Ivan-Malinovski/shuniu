# Changelog

## Unreleased · Guition trials

Hardware verification is pending. See the [desk checklist](docs/GUITION-TEST.md) for build options, comparison steps and rollback.

- Redrew NOIR and Lagoon digits, watch dials, small lettering and controls at their final pixel sizes. **Settings → Display → Anti-alias** now offers Auto (crisp for Hearth, Fjord and Plum, smoothed for Lagoon and NOIR), Off and On. Existing saved Off and On choices survive upgrades.
- [Colour themes](docs/GALLERY.md#colour-themes): Blue Lagoon+ and two NOIR variants add clock and timer layouts, typography and Settings finishes. Hearth remains the default. The simulator and receiver share a [theme registry](receiver/THEMING.md).
- [Shunya in orbit](docs/ORBIT.md): optional software 3D in colour Typing, offline interactive preview, measured spin and staging diagnostics, and paired native RGB565 scanning. The worker and circular Settings scroll remain offline experiments.
- [Touch diagnostics](docs/TOUCH.md#measure-the-first-step-without-changing-calibration): read-only GT911 filter decoding and seven relative raw changes on lift in USB-native probe builds.
- [USB keyboard](docs/USB.md#keyboard-boot-protocol-and-remote-wake): explicit boot reports for stricter firmware and host-authorized wake on a new USB keypress.
- [Companion transport](docs/ARCHITECTURE.md#trace-a-host-update): acknowledged dashboard clock updates and lossless RGB565 screenshot runs with legacy fallback.
- [Display experiments](docs/PERFORMANCE.md): PSRAM, DMA, optional S3 vector staging, touch interrupts and faster reads, timed dimming, LCD sleep, Winter and Lakeside, swipe transitions and a first-motion probe. Settings now gives immediate feedback and draws partially visible rows.
- [Connections](docs/CONNECTIONS.md): one additional Bluetooth host at a time, four saved slots, keyboard and touchpad switching, local names and power-only startup.
- [Receiver Power](docs/POWER.md#receiver-power): Auto, Desktop and Portable, plus connected standby for the blank display. No deep sleep of the receiver or battery-backed clock.
- [Countdown and Pomodoro](docs/CLI.md#timer-and-pomodoro), optional desktop notification and [estimated time](docs/COMPANION.md#without-the-companion) after a feed stops.

## v0.1.0

First source-only release for Linux x86-64. The Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) is the only tested receiver board. No public binary, automatic pairing wizard or permanent USB ID.

- Build-time [layout profiles](docs/LAYOUTS.md) for existing ZMK keymaps. Only Lily58 has been tested on hardware.
- ZMK central for a compatible peripheral pair, USB keyboard, native multitouch and mouse fallback.
- Hearth, four orientations, media tray, diagnostics, battery history and Shunya, the Typing page cat, with per-key slaps, a sleeping pose and a gamer mode that switches WPM to estimated APM.
- Scrollable Settings with rightward swipe to go back, illustrated rotation choices, brightness, screen-off and touchpad speed sliders. Adaptive half sleep is separate from the display timeout.
- Optional Rust companion and JSON CLI, plugin cards, Linux Now Playing and coding-agent status.
- Opt-in [precision touch profiles](docs/TOUCH.md) with a per-device backup, adjustable filtering and verified restoration on matching GT911 controllers.
- Native simulator and repeatable synthetic firmware checks.

**Limits:** manually configured BLE identities; custom V2 halves required for dynamic sleep control. Fixed BLE Skip 120 is experimental. USB reconnect and suspend/resume were tested on one Linux setup. Fresh pairing, standalone BLE disconnects and recovery need more coverage. See [release gates](docs/RELEASE.md).
