# Shuniu v0.1.0 · release notes

Shuniu puts the receiver between the two halves of a split keyboard. A single USB cable carries keyboard input and multitouch gestures to the computer. The display shows the active layer and the battery level of each half. The keyboard and trackpad keep working when the companion is closed.

**Source only · Linux x86-64 · manual setup.** This release is for people comfortable building ZMK and recovering their own hardware. It does not include ready-to-flash images.

## Try it without flashing

From the source root, follow the [simulator prerequisites](SIMULATOR.md), then run:

```bash
bash simulator/run.sh
```

Explore the Hearth dashboard, swipe between pages, and try the Typing view. Shunya responds to each keyboard half separately. For a compile-only trial, use the [isolated smoke build](SETUP.md#build-without-hardware). Never flash a smoke build.

## Before connecting a keyboard

- **Display:** Guition HMI W5 JC4827W543 IPS (ESP32-S3-N4R8). This is the only board tested.
- **Keyboard:** two compatible ZMK BLE peripherals. Lily58 is the tested default. Use [layout profiles](LAYOUTS.md) to reuse existing ZMK keymaps. [Other splits](MIGRATION.md#other-zmk-split-keyboards) can require changes. A standard central-left build needs [migration](MIGRATION.md). No pairing wizard is included. Keep a working fallback keyboard and recovery images.
- **Receiver:** follow [setup](SETUP.md) and [USB policy](USB.md). No permanent product ID is assigned. Do not distribute test-ID devices or images.
- **Optional host:** the [Rust companion](../host/README.md) adds clock, desktop metrics, agent status and plugin cards. Linux playback titles are opt-in. Windows and macOS are experimental.

## Settings

Tap the cog, scroll vertically and tap a category. Swipe right to go back or close Settings. After 60 seconds without touch, Settings returns to Home. Typing does not restart this timer. Pairing and unsaved connection names suspend it, and the standalone timer panel is unaffected. If the idle clock or blank screen is already active, the return happens in the background without waking the display. **Display → Screen Off** controls the screen; **Power → Half Power → Adaptive → Deep Sleep** controls compatible V2 halves. **Status → Stats for Nerds** opens detailed diagnostics.

![Settings category list](previews/settings.png) ![Available display rotations](previews/rotation.png)

## Known limitation

On one receiver reconnect, the left half stayed offline until a normal reset. A repeat reconnected both halves automatically. If this happens, check power and antenna placement, then tap reset once on the missing half. Do not clear bonds. See [troubleshooting](TROUBLESHOOTING.md).

## What to test

Try a modifier on one half and a letter on the other, reconnect USB, then test a drag and a two-finger scroll. Check that the pointer stops on lift. Close the companion and confirm that typing and gestures still work. [Precision touch](TOUCH.md) is optional; leave it off unless the controller is recognized and the original configuration is backed up.

Half sleep control needs the custom V2 peripheral protocol. Battery estimates are not a measured runtime guarantee. See [validation status](RELEASE.md) for remaining tests.

When reporting a problem, include the board revision, operating system, build revision and reproduction steps. Remove device identifiers, addresses, media titles and personal paths. Keep calibration backups and private profiles out of reports. See [contributing](../CONTRIBUTING.md) and [security](../SECURITY.md).

Original contributions are MIT licensed. See [third-party notices](NOTICES.md) for upstream terms.
