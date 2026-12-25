# Changelog

## v0.1.0

First source-only release for Linux x86-64. The Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8) is the only tested receiver board. No public binary, automatic pairing wizard or permanent USB ID.

- Build-time [layout profiles](docs/LAYOUTS.md) for existing ZMK keymaps. Only Lily58 has been tested on hardware.
- ZMK central for a compatible peripheral pair, USB keyboard, native multitouch and mouse fallback.
- Hearth, four orientations, media tray, diagnostics, battery history and Shunya, the Typing page cat, with per-key slaps, a sleeping pose and a gamer mode that switches WPM to estimated APM.
- Scrollable Settings with rightward swipe to go back, illustrated rotation choices, brightness, screen-off and touchpad speed sliders. Adaptive half sleep is separate from the display timeout.
- Optional Rust companion and JSON CLI, plugin cards, Linux Now Playing and coding-agent status.
- Opt-in [precision touch profiles](docs/CLI.md#precision-touchpad-rust-only-experimental) with a per-device backup, adjustable filtering and verified restoration on matching GT911 controllers.
- Native simulator and repeatable synthetic firmware checks.

**Limits:** manually configured BLE identities; custom V2 halves required for dynamic sleep control. Fixed BLE Skip 120 is experimental. USB reconnect and suspend/resume were tested on one Linux setup. Fresh pairing, standalone BLE disconnects and recovery need more coverage. See [release gates](docs/RELEASE.md).
