# Shunya in orbit

[Open the offline turntable](shunya.html) · [Simulator instructions](SIMULATOR.md) · [Guition desk test](GUITION-TEST.md)

![Shunya turning on the Typing page in the colour simulator](previews/shunya.gif)

**Software 3D works on one core.** The optional [Twin UI worker](PERFORMANCE.md#second-core-limit) can also produce geometry on Core 1. The same C renderer builds for the receiver, native simulator and browser. The GIF above is a simulator capture, not a recording of the LCD. The single-core model ran on a Guition. Do not infer hardware frame rate from the GIF.

## Try it without flashing

- Open `docs/shunya.html` directly in a modern browser. If a repository browser shows source, open the local file instead. No server, network or installation needed. Drag to rotate and tilt, use the arrow keys with the model focused, or select **Spin**. Try **Silver**, **Wireframe**, **LCD updates**, and alternate **F** and **J**. The smaller display uses a simulator backdrop and a second 192 px render. Browser draw time includes RGBA conversion, not the second view or LCD transfers. Notes are not uploaded.
- Run `bash simulator/run.sh --preview`, press **5** for Typing and **O** for Orbit. Use **Z/X** for the paws and **P** to change coat. Test all four orientations, with and without the media tray. `SHUNIU_SIM_ORBIT=1` starts with Orbit selected. The normal indexed build still uses the original pet.
- On a **colour** receiver with working PSRAM, open Typing, hold the pet for **750 ms**, then release. Repeat to go back. A short tap changes the coat. The choice is not written to flash. A swipe still changes pages; browser-only camera controls do not take over the touchscreen.

With Animation enabled, the model makes one turn over 4.096 seconds and then faces you. Each keyboard half drives its own paw. After 20 seconds without typing or a new turn, the pet closes its eyes and stops scheduling animation. Turning Animation off requests a still pose. Portable targets 125 ms between routine frames instead of 40 ms, with a separate trigger for new paw hits. These are scheduling targets, **not measured FPS**.

## Measure a real spin

Follow the [input and recovery checks](GUITION-TEST.md) first. Use an updated local CLI, not an installed service from an older checkout. For an initial trial use the colour reference flags in that checklist. Never flash a smoke image. Don't change the keyboard halves, calibration or bonds for this test.

1. Select Desktop, landscape, tray closed and Animation on. Stop screen capture. Start in 2D and hold Shunya until the mode switches on release. Leave the page alone for five seconds. Don't poll USB during the turn.
2. Run `shuniu devices`, then `shuniu graphics --device ID` with the matching opaque ID. Stop on ambiguous selection. `spin.frames`, `spin.elapsed_ms` and `spin.fps` cover the introductory turn only. FPS is `(frames − 1) × 1000 / elapsed_ms`, between completed draw/scan batches. It is null with insufficient samples. The result remains readable after the turn. `spin.max_gap_ms` is the longest interval between finished batches, not a key latency. `spin.mean_draw_us` and `spin.mean_scan_send_us` average all batches of that turn, including the first. The CLI requests these only when the base `E` report advertises a latched pacing page; it checks the frame number before combining the two. Unavailable measurements are null. Skipped views, swipes and screen blanking can invalidate the comparison; restart by toggling off and back on.
3. `frames` is cumulative. `last_frame_ms` is receiver uptime. `side`, `triangles`, `draw_us`, `scan_send_us` and `pixels_sent` describe the latest batch, not necessarily a spin frame. The scan includes the writer and may include other dirty UI. `peak_draw_scan_us` is a running maximum. None measure physical panel scanout. `colour_build` and `vector_build` reflect compiled features, not successful allocation or hardware operation. Older firmware lacks report `E`.
4. In a vector build only, `copy_256_bytes` compares matched scalar and vector staging requests for up to 64 frames per boot. Each pair alternates order and compares scratch results. A mismatch stops the trial and switches staging back to scalar until reboot. **Stop testing that image if mismatches is nonzero.** A copy microbenchmark does not establish a whole-frame gain. Compare multiple complete turns on matching builds, with and without `vector`.
5. Repeat while typing on both halves. Check subscriptions, presses, latency and stuck keys with the [desk test](GUITION-TEST.md). Try Portable separately. Record the glass appearance, including tearing and wake. Check both paws after 20 seconds of quiet. Verify the idle display can still blank. A screenshot cannot diagnose bus or panel artifacts.

### Compare captures offline

Open [Compare two receiver runs](shunya.html#measure) and expand section 04. Paste the successful JSON line from `graphics`, `latency-stats`, or both (one per line) for each trial. Match the pose size, power profile and host workload. For a fresh [USB timing window](POWER.md#input-timing-experimental), type until the previous 128 samples have been replaced before each capture. RX and USB are separate timing segments, not end-to-end delay. The table shows B minus A in the row’s units. Missing samples stay blank or dashed. A copy mismatch invalidates that run. Downloading saves only the formatted results, notices and your own notes. The page never opens the USB device.

## What the simulator measured

`receiver/orbit.h` projects a procedural low-poly mesh with integer trigonometry, directional lighting, triangle spans and a 16-bit depth buffer. There are no frame assets in the receiver. The colour compositor [draws into the logical page](../receiver/colour_panel.inc); depth is disposable. Only the model rectangle needs scanning on otherwise idle animation frames. Unshifted native landscape spans with even boundaries compare two RGB565 pixels per aligned word. Odd boundaries, shifts and rotations have the scalar path. The existing 16 × 8 tile writer sends only changed tiles.

`test_colour.c` checked 824 frames: four rotations × two tray positions × 103 poses. Each bounded update matched the full result. The table excludes the initial paint; means cover 102 intervals at 40 ms. Pixels include whole dirty tiles, not just individual changed samples.

| View | Square | Mean pixels sent | Peak pixels | Mean windows |
| --- | ---: | ---: | ---: | ---: |
| Landscape 0° | 192 | 20,654 | 23,040 | 12 |
| Landscape 0°, tray | 120 | 9,190 | 10,112 | 6 |
| Portrait 90° | 192 | 20,965 | 23,040 | 10 |
| Portrait 90°, tray | 160 | 15,186 | 16,768 | 9 |

A full 480 × 272 RGB565 transfer costs 261,120 bytes. At 40 MHz × 4 bits the ideal payload ceiling is 20 MB/s: **13.06 ms full screen vs 2.07 ms for the mean landscape spin update**. That is a lower bound before setup, rendering, cache stalls and bus gaps. A 25 Hz spin at this mean would require 1.03 MB/s. The browser tile inspector compares successive browser poses, not necessarily the same path or cadence.

On one x86-64 host, reusing lighting terms reduced median CPU time from 191.3 to 174.3 µs/frame over three 2,048-frame 192 px runs. A separate 2,048-image comparison at 120/160/192/512 px matched before and after. A synthetic dense-change scan at 192 px went from 47.3 to 12.5 µs including mutation. These are host development observations, not ESP32-S3 speedups. The Xtensa object used paired aligned loads after making alignment explicit. Another 2,048 partial-rectangle cases checked boundaries under sanitizers.

## Is a second core worth it?

**Not required for the model.** The combined synthetic build used 293,896 / 327,168 bytes of internal DRAM, leaving 33,272 bytes at link time. The baseline used 284,744. These builds differ in several options; the difference is not the cost of 3D alone. IRAM was 75,664 vs 73,052 bytes. The external graphics block is 1,248,768 bytes including 73,728 bytes for depth, plus a separate 65,280-byte cabin cache. The configured external heap is 2 MiB. Linker headroom is not a runtime heap or stack watermark. The panel thread still has a 4 KiB stack; individual compiler frames (e.g. 384 B for `orbit_ball`) are not a worst-case stack proof.

[The offline worker](../tools/orbit_worker.c) tests a one-slot mailbox with acquire/release ownership. A producer submits a pose; a busy slot refuses overwrites. Rotation/navigation can change the generation while work is in flight. The producer drops stale results instead of replacing the current page. Two host threads matched 1,792 current frames, dropped 256 stale ones and rejected three malformed poses. The mailbox was 24 B, the independent RGB and depth surfaces 147,456 B. Those surfaces are for the prototype, **not** an additional allocation in the receiver.

The freestanding worker object was 4,385 B of text/constants, no static data, with `memset` unresolved. This excludes the caller-owned buffers, stack, startup, vectors and IPC. A separate temporary renderer-only wrapper using Zephyr panel flags measured 4,652 B; the two sizes are alternatives, not additive. Neither is bootable. Stock Zephyr AMP reserves 128 KiB by default, needs MCUboot and an APP image, and changes the partition/recovery plan. The reservation is configurable, not a proven minimum. These constraints concern the standalone prototype. The single-image Twin experiment instead keeps all Core 1 work internal and streams small batches to Core 0.

## Display controller experiment

The simulator's Settings test holds 48 header rows fixed and models the other 224 as a circular display buffer. Across 622 vertical scrolling frames in both directions it reproduced the same pixels with **1,576,064 vs 27,453,952 tiled pixels** (94.3% less traffic). It does not save that percentage of CPU time. The firmware never sends scrolling commands. A real port must validate the NV3041A's `0x33`/`0x37` direction and scan timing, map writes through wraparound, update the scrollbar and restore normal mode plus repaint on exit. This is not a solution for horizontal swipes or rotated lists.

Don't raise the QSPI clock: the datasheet gives a quad RGB565 write period **greater than 25 ns**; 40 MHz is already the 25 ns boundary. A published board pin map associates tearing sync with GPIO0 (BOOT). Do not enable TE without verifying routing and isolation on the physical revision.

## Reproduction and limits

Local development evidence at `071e535` **plus uncommitted changes**, synthetic identities. Raw firmware sizes: baseline 496,084 B; combined 562,884 B. No personal image, deployment or device write is represented here. The following were temporary non-flashable build hashes, not release artifacts:

| Configuration | SHA-256 |
| --- | --- |
| Baseline | `e7cc5b673f619290e58fba4b9877b05c80a9fd19064c9ba49a20b2337e800899` |
| `irq,fast,sleep,psram,dma,schedule,probe,colour,vector` | `4ede4bc39869c29b7b5a5b7e8e3ebb1225c6d66d2ce27325a2adbf44425dc8d5` |

```sh
bash tools/check-host.sh
bash simulator/run.sh --preview --sanitize
(cd host && cargo test --offline --locked --no-default-features)
python3 tools/orbit_web.py --check
```

The HTML refresh script needs a C compiler, Clang with `wasm-ld`, and Python with Pillow. Omit `--check` to refresh the embedded WebAssembly and backdrop. Compiler or PNG encoder versions can change the bytes. Viewing the page requires none of these. To export an individual simulator frame, set `SHUNIU_SIM_ORBIT=1 SHUNIU_SIM_MS=640` before `bash simulator/run.sh --preview --ppm 4 0 0 19 0 1 0` and redirect stdout to a new `.ppm` file.

For the worker only, use a fresh temporary output directory and a C11 threads implementation:

```sh
out=$(mktemp -d)
cc -std=c11 -O1 -g -pthread -fsanitize=address,undefined -fno-sanitize-recover=all tools/orbit_worker.c -o "$out/worker"
"$out/worker"
# Optional Xtensa object, not a flash target. Use the pinned SDK compiler.
t=xtensa-espressif_esp32s3_zephyr-elf
ccprefix=work/zephyr-sdk-0.17.4/$t/bin/$t
"$ccprefix-gcc" -std=c11 -Os -ffreestanding -fstack-usage -DORBIT_OBJECT_ONLY -c tools/orbit_worker.c -o "$out/slot.o"
"$ccprefix-size" "$out/slot.o"
```

Ten thousand synthetic output changes and ten thousand busy touch handoffs exercise the local callbacks and contact queues, not live BLE disconnects or radio scheduling. The combined build allows three concurrent links (two halves and a host). Verify contention, input latency, actual panel throughput and power on hardware. See [touch diagnostics](TOUCH.md#measure-the-first-step-without-changing-calibration) for a separate, unresolved first-motion issue.

## Sources and comparisons

- [a3d performance](https://github.com/0015/a3d#performance) and [ESP32 3D viewer](https://github.com/v-cu/esp32-3d-viewer#how-it-works): other S3 software-rendering approaches. Their frame rates use different panels, cores and workloads. The Shunya model and renderer here are original.
- [Zephyr 4.3 ESP32-S3 AMP](https://docs.zephyrproject.org/4.3.0/boards/espressif/esp32s3_devkitc/doc/index.html#asymmetric-multiprocessing-amp) and [Espressif external RAM restrictions](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/external-ram.html#restrictions). Compare the pinned SDK's `soc/espressif/common/Kconfig.amp`, `soc/espressif/esp32s3/memory.h` and `dts/vendor/espressif/partitions_0x0_amp_4M.dtsi`.
- [NV3041A v1.2](https://github.com/profi-max/JC4827W543_4.3inch_ESP32S3_board/blob/main/Docs/NV_3041_A_Datasheet_V1_2_20221011.pdf) §§7.2.18, 7.2.20, 7.2.22, 8.3.2.1; [public board pin table](https://github.com/profi-max/JC4827W543_4.3inch_ESP32S3_board/blob/main/Docs/4.3%20inches%20IO%20pin%20distribution.pdf) and [GPIO0 boot selection](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html#gpio0).
