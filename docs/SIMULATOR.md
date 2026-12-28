# Develop the display without flashing

From the Shuniu checkout, `bash simulator/run.sh` builds and launches a local preview. Linux requirements: C11 compiler, Rust 1.82+ (`rustc` only), pkg-config and SDL2 development files. The temporary executable is removed on exit. No Zephyr SDK, keyboard, service, network or USB permissions are needed. Re-run after editing a theme.

| Input | Effect |
|---|---|
| Left / right | Cycle pages, scroll the Settings list or step through open diagnostics |
| 1–6 | Home, agents, system, layers, typing, pad (when available) |
| R / T / space | Next enabled rotation, theme, controls |
| H / A / F | Advance hour, toggle ambient preview, toggle companion |
| S / mouse | Settings, tap a card or drag a touchpad marker |
| K | Simulate Nav + Mute: switch USB ↔ ready Bluetooth host or open Connections |
| B / L / G | Step left battery, keyboard layer, agent state |
| Z / X / P | Left or right typing event, switch coat |
| Esc | Quit |

For [3D Shunya](ORBIT.md), run `bash simulator/run.sh --preview`, press **5**, then **O**. A long hold on the cat works too. Try **Z/X** for the paws and **P** for the coat. Export one pose with `SHUNIU_SIM_ORBIT=1 SHUNIU_SIM_MS=640 bash simulator/run.sh --preview --ppm 4 0 0 19 0 1 0` (redirect stdout to a new PPM). The preview tests also exercise both pet modes and an offline-only circular Settings scroll model.

In `bash simulator/run.sh --preview`, press **S** to try Settings. Tap Display, drag Brightness, tap Idle Display twice and swipe right to return. The toolbar stays fixed. Submenus slide for up to 72 ms, switches move for up to 64 ms and a quick vertical flick coasts for up to 320 ms depending on release speed. Tap the moving list to brake without opening a row, or catch and drag it in either direction. Slow drags stop on release. Display → Animation Off skips the motion but retains press feedback. These are elapsed-time targets in the colour renderer, not measured LCD latencies.

`simulator/model.c` substitutes fixtures for time, USB, BLE, settings writes and input. It includes the release renderer, not the private prototype artwork. This is a layout and redraw preview, **not** emulation of the RTOS, physical gestures, HID reports, display tearing, persistence or battery life. The Rust event loop owns the single-threaded C state. `window.c` handles SDL events and scaling; mouse coordinates are logical pixels.

Set `SHUNIU_SIM_USAGE=1` to preview a three-hour plus weekly Claude plan and
a weekly-only Codex plan with zero banked resets on page two. No account or usage helper is needed:

```bash
SHUNIU_SIM_USAGE=1 bash simulator/run.sh --ppm 1 0 0 19 0 1 0 > agents.ppm
```

## Colour themes

Run `bash simulator/run.sh --preview` and press **T** to cycle from Hearth through Fjord, Plum, Blue Lagoon+, NOIR Dark and NOIR Light. The last three use their own Home faces; **W** changes the landscape behind the original palettes only. Press **R** to rotate or **Space** to open the tray. In Settings, choose Display → Theme. **Display → Anti-alias** cycles through **Auto** (default), **Off** and **On**. Auto uses crisp edges on Hearth, Fjord and Plum and softens edges on Blue Lagoon+ and both NOIR variants. Off and On override every theme. The receiver saves this choice; simulator changes last only for the session.

The third number in a PPM export is the registry ID. The last number selects the menu (`0` for none, `19` for Display). For preview exports, `SHUNIU_SIM_AA` accepts `auto`, `off` or `on`. Here are three examples from the [comparison grid](GALLERY.md#colour-themes):

```sh
export SHUNIU_SIM_AA=off
bash simulator/run.sh --preview --ppm 0 0 3 10 0 1 0 > lagoon.ppm
SHUNIU_SIM_TIMER=1 bash simulator/run.sh --preview --ppm 0 0 4 10 0 1 0 > noir-timer.ppm
bash simulator/run.sh --preview --ppm 0 0 5 10 0 1 19 > light-settings.ppm
unset SHUNIU_SIM_AA
```

## Winter and Lakeside preview

Run `bash simulator/run.sh --preview` for **Winter**. Press **W** to switch between the winter cabin and **Lakeside**, or start the lake directly with `bash simulator/run.sh --preview --lakeside`. The selection lasts for the simulator session. Omit `--preview` for the regular firmware renderer. Both run locally without a receiver.

[Winter swipe demo](previews/winter-swipe.gif) · [Lakeside swipe demo](previews/lakeside-swipe.gif) · [Lakeside at the same four hours](previews/lakeside.png)

![Winter at dawn, midday, sunset and night](previews/winter.png)

- Press **H** for the next hour, **T** for the palette, **R** for rotation and **Space** for the tray. Winter keeps the original clock, date, open sky, cabin and slow chimney smoke. A single snow-capped peak sits below the date, with a soft sky gradient and a gently lit sun or moon. Lakeside has shimmering reflections, a cat beside the lantern, drifting clouds and a fine pixel edge on the lettering. The transparent status header draws icons and labels directly over the sky or page background. Without a clock feed it uses a night sky. With Anti-alias enabled, small labels and icons use corner smoothing; the large clock keeps its original pixel grid.
- Drag horizontally across a page. Release before one fifth of the screen width to return, or farther to commit. Reverse mid-drag to see the other neighbour. The header, page indicators and controls stay fixed. On the touchpad start at the top (first 60 pixels) to keep the pad itself usable. Arrow keys also slide between pages. Turning **Animation** off disables drift and skips the slide.
- The preview and [optional colour firmware](PERFORMANCE.md#colour-trial) share the scene compositor. The simulator exercises experimental finger-following transitions; hardware defaults to [single-redraw swipes](PERFORMANCE.md#diagnosing-slow-colour-updates). The simulator freezes two desktop RGB565 surfaces during a drag. It never writes to the receiver. Desktop timings are not Guition performance measurements.

```bash
bash simulator/run.sh --preview --check       # 1152 landscapes and input tests
bash simulator/run.sh --preview --sanitize    # same tests under ASan and UBSan
SDL_VIDEODRIVER=dummy bash simulator/run.sh --preview --test
SHUNIU_SIM_MS=2500 bash simulator/run.sh --preview --ppm 0 0 0 19 0 1 0 > winter.ppm
```

## Offline checks (C only)

```bash
bash simulator/run.sh --check
bash simulator/run.sh --sanitize   # compiler with ASan + UBSan
bash simulator/run.sh --bench      # 6,000 redraws, host CPU time only
bash simulator/run.sh --ppm 0 270 0 19 0 1 0 > sunset.ppm
```

PPM arguments: page 0–5, rotation in degrees, palette 0–2, hour 0–23, controls 0/1, feed 0/1, settings section 0–9 (10 for ambient, 11 for Timing). Output is binary [P6](https://netpbm.sourceforge.net/doc/ppm.html) RGB. Invisible pages fall back to Home.

`tools/check-host.sh` pins the digest of 2,952 settled scenes including palette values. The model also checks the simulated LCD after each incremental flush, identical repaint suppression and slide settling. For intentional artwork changes, compare exports of affected layouts and update the digest only after review. Use `SDL_VIDEODRIVER=dummy bash simulator/run.sh --test` for a noninteractive frontend check.

## Why these changes

- The [pinned Zephyr GT911 driver](https://github.com/zephyrproject-rtos/zephyr/blob/3568e1b6d5cdd51a6b964a2a1d6d29200fea2056/drivers/input/input_gt911.c) reads status separately. At 100 kHz reading one rather than nine bytes saves 72 clock periods (720 µs) on a no-data poll. An initial contact needs a second transaction. Tracking still reads the first point together with status. Check actual poll rate and first-contact delay on hardware.
- [ESP-IDF SPI transaction overhead](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/spi_master.html) motivated filling the 64-byte FIFO across row boundaries, not a bus speed change. A 16×8 window takes four starts instead of eight. Simulated scene mix: 3,648,696 row-wise vs 2,901,552 packed starts. Payload bytes and window count do not decrease. Timeout still replays the entire window over GPIO. DMA and another touch thread are deferred until hardware profiling justifies them.
- The synthetic host benchmark measured median 226.67 → 208.78 ms across five paired runs with glyph batching and short-fill handling. This is not an ESP32-S3 speedup measurement. A slide avoids repainting the fixed header on intermediate frames; footer dots still redraw.

## Device acceptance after an approved flash

Compare the same rotations, home/typing/pad transitions, single-key layer changes, continuous drags and 1–5 finger lifts against the old build. Use `shuniu performance` before and after each run. Feature report F keeps offsets 8/12/16 (last pixels, last transfer µs, nonempty batches); byte 20 equal to 1 enables little-endian u32 values at 24/28/32/36/40 (peak transfer µs, completed FIFO bursts, timeout replays, skipped pending batches, poll attempts). Counters wrap; read deltas over a timed interval. Peak is since boot. Duration includes dirty detection and display writes, plus final composition in colour mode, but not USB latency. Any replay, stuck contact, new seam, lost key release or repeated disconnect needs investigation before rollout.

Check [ZMK low-power behavior](https://zmk.dev/docs/features/low-power-states) with a spare input method. Verify runtime wake enablement, held-key inhibition, both subscriptions and applied profile after wake, USB suspend/resume and cold restart. Compare matched typing and idle intervals with the same cells and negotiated parameters; do not infer savings from the requested profile. The history estimator breaks its discharge segment across missed samples. A failed policy write backs off independently per half, up to 60 seconds between retries.
