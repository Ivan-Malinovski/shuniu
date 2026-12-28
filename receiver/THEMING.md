# Making a Shuniu theme

**Hearth is the default.** Try [the comparison grid](../docs/GALLERY.md#colour-themes) or run `bash simulator/run.sh --preview` and press **T**. The simulator and receiver use the same registry, art and painters. No browser, font service or USB connection is required. On the [colour receiver](../docs/PERFORMANCE.md#colour-trial), tap **Settings → Display → Theme** to cycle. Home Scene applies to Hearth, Fjord and Plum; switching to a custom face does not erase the landscape selection.

## Start with one registry entry

To recolour an existing face, append an entry inside the `SHUNIU_FACES` block at the end of [`themes/registry.inc`](themes/registry.inc). For example, this uses the NOIR layout in warm ink on ivory:

```c
{"IVORY", {0xffbc,0x2104,0x3288,0x9960,0xf737,0x632c,0xa514,0x7bcf}, FLAT, noir_face, 0, true},
```

That one line adds it to the picker, preference loader, simulator **T** key and preview export range. No input, BLE or USB changes are needed. Rebuild the simulator after editing.

- Use a short uppercase name (at most 14 characters). **Append only**: the array index is a stored byte. Do not reorder or reuse IDs. IDs 0–2 are the legacy palettes; 3 is Blue Lagoon+, 4 and 5 are the two NOIR variants.
- The eight RGB565 slots are `BG`, `INK`, `MINT`, `AMBER`, `TILE`, `DIM`, `SKY`, `DUSK`. Check text on both background and tiles. Shared pages keep these semantic colours and established gestures. The art on Home can use the full RGB565 range.
- Choose `STEPPED`, `GLASS` or `FLAT` for Settings cards. Use `NULL` for the landscape layout, or a painter for a custom clock and timer. The motion interval is in milliseconds. Use `0` for static artwork; time and timer changes still redraw.
- The final field, `prefer_aa`, controls **Auto**: `false` for crisp edges, `true` for smoothed edges. Ask `use_aa()` for the effective mode rather than checking a theme ID. Design at native size with AA off first, then check on. `panel/aa1` stores Off = 0, On = 1 or Auto = 2. A missing or invalid record leaves the default Auto; saved overrides survive a theme change.
- The receiver keeps an old-format `panel/display1` record (Hearth when a new theme is selected) and a one-byte `panel/style1` override. The override loads only when the colour buffer is available and the ID exists. Legacy firmware can still read display settings. Do not raise `LEGACY_THEMES`.

## Draw a new face

Use [`themes/noir.inc`](themes/noir.inc) as a small example or [`themes/lagoon.inc`](themes/lagoon.inc) for layered artwork. Declare `static face_painter my_face;` beside the other declarations in the registry, put `static void my_face(const struct face_frame *f)` in a new `.inc`, and include it beside `noir.inc` in [`themes/faces.inc`](themes/faces.inc). Register `my_face` as above.

1. Fill `f->pixels` in logical row-major order, width `f->w`, rows `[0, f->bottom)`. The header overlays the first `HEADER_ROWS` rows. Keep this area quiet and use the remaining rows for content. The shell owns the footer, media tray, input, rotation and page swipes. Do not write past `f->bottom`, even if the buffer is larger.
2. Handle both widths (480 and 272) and the shorter height with the tray open. `face_time` takes a native `FORM_*` or `DIVE_*` size, not scale factors. `face_label` uses the same 8 × 12 grid as small custom-theme UI text. See [`themes/controls.inc`](themes/controls.inc) for shared switches, sliders, arrows and category icons. Use `f->clock`, `f->label` and `f->date` to preserve estimated time, uptime and focus rounds. The clock feed has minute precision. In timer mode, `f->progress` is elapsed thousandths, not seconds.
3. Draw deterministically from the frame. Use `f->ms` for motion: it freezes with Animation off and advances in coarser steps in Portable. Avoid I/O, allocation, sleeps and global animation state. Keep the timer readable without motion.
4. For new binary art, add attribution and regeneration instructions under [`themes/art`](themes/art/README.md). Declare exact dimensions in [`themes/assets.inc`](themes/assets.inc) and add the file to `OBJECT_DEPENDS` in `work/zapp/CMakeLists.txt`. The assembler checks lengths. Existing assets ship ready to use; Pillow is needed only for regeneration.

## Check the result

```sh
bash simulator/run.sh --preview --sanitize
bash simulator/run.sh --check
bash tools/check-host.sh
```

The [preview checks](../simulator/preview_check.inc) walk registered themes, exercise the picker and legacy fallback, compare full and partial Settings renders, and cover clocks and timers at all rotations with both tray states. NOIR also has an inversion check. Compare `SHUNIU_SIM_AA=off`, `on` and `auto` in [PPM exports](../docs/SIMULATOR.md#colour-themes) for overlap and contrast. Test no-feed mode, Animation off, swipes and restart on a receiver before calling a theme hardware-tested. Check flash size on a clean colour build before adding more art.

## Shared pages and the original artwork

`theme.h` selects the base palette and the six existing page IDs in `sequence`. Keep the USB page numbers stable; enum order and swipe order are intentionally different. Use the existing colour tokens for `box()` and `text()`, not arbitrary RGB565 values.

* `themes/cabin.inc`: living_hearth(ground, now, repaint) paints the background on entry and hourly. Reserve 22×30 above the chimney for smoke. Keep the clock sky clear; the clock and date redraw in TILE on minute changes. `themes/pets.inc`: `slap_cat(x, y, now, force)` draws Shunya in 190×142 pixels starting at (x−105, y−10). A press lands immediately, then rebounds over about 130 ms. WASD activity adds a headset and mouse; after 20 seconds of quiet she naps independently of keyboard power. Tap to change coats. Test both coats, tray states, and all rotations with `bash simulator/run.sh --check`. Use original artwork or licensed user-provided sprites.
* `views.inc` handles changing values; `shell.inc` owns header, tray handle, dots and dispatch; `pages.inc` and `tall.inc` hold the telemetry cards. Update key hints in layers_view when changing the keymap. Never block on host or Bluetooth activity in a painter. Cache fields and honor repaint after orientation, page or tray changes.
* `orientation.h` converts touch to logical coordinates and separates tray, rotation and mascot gestures. Keep action bindings in `panel.c`. Run `bash tools/check-host.sh` before receiver builds. Test `shuniu page`, `buttons`, `pet` and `rotate` with the [CLI](../docs/CLI.md). Use `screenshot` after each redraw. The mirror represents native pixels, not backlight brightness.
