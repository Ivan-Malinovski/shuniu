# Third-party notices

The root MIT license applies to original Shuniu contributions only. Retain all upstream notices and file-specific licenses.

- `work/zapp` is a modified [ZMK](https://github.com/zmkfirmware/zmk) application. Preserve [ZMK MIT](../LICENSE.zmk) and SPDX headers, including Apache-2.0 display and board files. The app's inherited west manifest does not describe this workspace. See the [source review](SOURCE-REVIEW.md) for the base revision and changes.
- `receiver/usb_next.c`, `receiver/shuniu_usb.c` and portions of `receiver/receiver.overlay` adapt Nordic Semiconductor USB code from [Zephyr 4.3.0](https://github.com/zephyrproject-rtos/zephyr/tree/v4.3.0/samples/subsys/usb). [Apache-2.0](../LICENSE.Apache-2.0). The layout also contains MIT-licensed ZMK material.
- The first 90 initialization pairs in `receiver/panel_regs.inc` are from [Arduino_GFX](https://github.com/moononournation/Arduino_GFX/blob/e2437e3ba3cbc393f8d7b859598c0907d5fb1b69/src/display/Arduino_NV3041A.h). Keep the [BSD notice](../LICENSE.Arduino_GFX). [Touchy Pad](https://github.com/geeksville/touchy-pad) helped identify the controller and upstream table; its driver is GPL-3.0-or-later, not BSD.
- Zephyr, HALs, Espressif radio libraries, SDK, mbedTLS and Python dependencies are external. Their own terms apply. Review each binary component and its notices before redistributing firmware. This tree is for source distribution, not prebuilt binaries.

## Artwork and lettering review

- `docs/logo.svg` and `docs/icon.svg` are original vector artwork created by Ivan Malinovski. Both use rectangles and groups with no linked images, scripts or font dependencies.
- `receiver/lettering.h` contains a newly drawn 42-character 5×7 set for this release. No external font file is needed. The earlier prototype table lacked a recorded source and was excluded.
- `receiver/themes/cabin.inc` and `receiver/themes/pets.inc` draw the scene and original two-coat cat Shunya with geometric primitives. The source tree does not include personal mascot sheets, their importer or generated frames.
- The PNGs in `docs/previews/` are static simulator renders from this source, including a nearest-neighbor enlargement of the cat. The typing GIF uses simulated left and right presses and the same firmware drawing code. The [gallery](GALLERY.md) includes two 3D concept renders of the Shuniu enclosure (`float.jpg` and `slot.jpg`), with prototype dashboards on their screens. These are separate from the simulator PNGs.

## Rust host

The native host builds from `host/Cargo.toml` and the locked third-party versions in `host/Cargo.lock`. Linux media metadata is queried with zbus; it does not redistribute recordings, cover art or browser content. The small source marks are drawn in code, not downloaded artwork. Service names and marks identify third parties; no affiliation is implied. Before distributing compiled host packages, review the actual platform dependency licenses and include required notices. This release is source only.

## Python desktop preview

The optional desktop build uses Python, psutil, the hidapi Python extension and HIDAPI, PySide6 Essentials, Shiboken and Qt. These are not relicensed under Shuniu's MIT license. The preview uses dynamically loaded libraries and PyInstaller's one-directory format. Before binary distribution inventory the actual libraries and plugins on each platform, include applicable license texts and notices, provide required corresponding sources and replacement/relinking instructions, and check signing and installer restrictions against Qt/LGPL obligations. Review the PyInstaller bootloader exception and all transitive components. The Mac bootstrap downloads uv as a build tool. No desktop binary is approved for redistribution here.

## Rust host preview

`host/src/icon.rgba` is a 64×64 raster of the original Shuniu icon. The Rust host links third-party code including egui/eframe, tray-icon, sysinfo and (on macOS and Windows) HIDAPI. The dependency versions are in `host/Cargo.lock`. The source license does not relicense dependencies. Before binary redistribution, audit each target’s actual dependency graph including fonts, bundled C and runtime libraries, and ship applicable license texts and notices. Build workflow artifacts are for evaluation only.
