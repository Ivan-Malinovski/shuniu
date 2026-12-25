# Release source and attribution review

Scope: source distribution, not hardware certification, legal clearance, signing or permission to redistribute compiled software. Repeat on the exact publication snapshot. Keep [all notices](NOTICES.md) and root license files together.

## Vendored ZMK

Compared `work/zapp/` against the Git objects for [ZMK v0.3.0 app](https://github.com/zmkfirmware/zmk/tree/edf5c0814fd3ea202e43aad2d68fd32e882a518c/app), not the local checkout. All 853 paths were present upstream. 838 match byte-for-byte; the 15 modified files are:

- `CMakeLists.txt`
- `Kconfig`
- `boards/Kconfig`
- `include/zmk/hid.h`
- `src/activity.c`
- `src/battery.c`
- `src/behavior.c`
- `src/ble.c`
- `src/main.c`
- `src/physical_layouts.c`
- `src/pointing/input_listener.c`
- `src/split/bluetooth/central.c`
- `src/split/bluetooth/service.c`
- `src/usb_hid.c`
- `west.yml`

`LICENSE.zmk` is identical to upstream `LICENSE`. Of the 853 files, 653 have MIT markers and five have Apache-2.0 markers. The rest are not individually SPDX-tagged. All five Apache-marked files match upstream. Retain the original headers and both license texts. No blanket relicensing of third-party material.

## Other sources

- Zephyr USB and the overlay include Apache-2.0 portions. The receiver carries separate MIT and Apache attributions. Arduino_GFX panel initialization data carries its BSD notice. See [specific paths and origins](NOTICES.md). No Touchy Pad driver is bundled.
- Shunya and her split keyboard are rectangular primitives in `receiver/themes/pets.inc`. No external character sheets, proprietary fonts or external media assets are needed. Source indicators identify services; they imply no endorsement. The logo and icon are original project artwork.
- `cargo metadata --locked --offline --format-version 1 --filter-platform TARGET` reported license expressions for every resolved package: Linux x86-64 292, Windows x86-64 MSVC 203, Intel and ARM macOS 200 each (counts include this crate). `self_cell` offers Apache-2.0 OR GPL-2.0-only; use the Apache alternative. These are manifest declarations, not an audit of every dependency's source, bundled fonts or linked libraries. Do not treat this as binary clearance.
- External SDK, radio libraries, Python packages and system libraries are not in the source tarball. No compiled release artifacts are authorized here.

## Publication boundary

Use the reviewed source snapshot, not an existing development history. Check the actual archive against the candidate index. Exclude test images, user profiles, service overrides, device addresses, local media, telemetry, recordings and recovery material. Review the USB policy before publishing. Report problems privately if they contain user data.
