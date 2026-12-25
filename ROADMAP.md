# Shuniu roadmap

## Next: make it easy to port your own display

The goal is for a contributor to copy a reference board profile, adapt it and share test results without waiting for a maintainer to buy the board. [Start a community port](docs/BOARD-PORTS.md).

Switching display boards should not require rewriting your keymap or changing host tools. A new physical receiver still needs its own pairing. The [Guition JC4827W543 IPS](docs/HARDWARE.md) is the only board tested so far. The sizes below are design targets, not buying recommendations.

| Target | What the first screen should show | Status |
| --- | --- | --- |
| 480 × 272 rectangle | Full Hearth dashboard and touchpad | Tested on the Guition |
| 240 × 280 compact rectangle | Both batteries, active layer and one swipeable detail at a time | Possible community port |
| 240 × 240 square | Shunya, typing speed and a compact status strip | Planned simulator target |
| 240 × 240 round | Centered layer or clock, battery arcs and Shunya inside the circle | Exploratory |

### 1. Separate the board from the keyboard

- [ ] Move the Guition pin assignments, display initialization, touch driver, backlight and memory requirements into a board profile. Keep it as the default.
- [ ] Select the board independently of the [ZMK layout](docs/LAYOUTS.md) in local builds and [GitHub Actions](docs/ACTIONS.md). Include the board name in the build receipt and check it before flashing.
- [ ] Keep keyboard input running if display or touch initialization fails. Verify the existing board still passes its simulator and hardware checks.

### 2. Make compact screens usable

- [ ] Add simulator sizes and circular clipping. Test every supported rotation, including long layer names and operation without a companion.
- [ ] Reflow pages instead of shrinking text and touch targets. Keep the two battery readings and active layer visible. Move extra controls into detail views.
- [ ] Report screen dimensions to the Rust screenshot decoder. Keep older 480 × 272 receivers working.
- [ ] Match gestures and USB reports to the touch controller and physical dimensions. Omit unsupported gestures on single-touch panels. Never apply Guition calibration to another controller.

### 3. Help board owners develop and verify ports

- [x] Provide a [porting guide and hardware test checklist](docs/BOARD-PORTS.md).
- [ ] Provide a copyable reference profile, a validator and a per-board CI build.
- [ ] Check the schematic for **native USB data** to the S3, not just a USB-to-serial bridge. Verify BLE antenna placement, flash, PSRAM, display bus, controller IDs and recovery controls.
- [ ] Build with synthetic addresses in CI. On hardware, check both halves, reconnect, sleep/wake, held modifiers, touch accuracy and recovery. Measure input responsiveness during redraws.
- [ ] Publish a per-revision feature table based on community test reports. Label simulator-only, build-tested and hardware-tested results separately.

## Suggest a board

[Open a board request](https://github.com/Ivan-Malinovski/shuniu/issues/new?template=display-board.yml) with the exact model and PCB revision, a listing or vendor link, and a schematic or demo if available. AliExpress listings often group several variants. Include the specific size and touch option, and say whether you can test it. Leave out serial numbers, BLE addresses and private firmware.
