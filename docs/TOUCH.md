# Precision touchpad (experimental)

[CLI quick start](CLI.md) · [Restore factory settings](#restore-the-factory-configuration)

The receiver reads the controller at boot. Neither boot nor the companion changes it. Only the tested GT911 product and stock calibration fingerprint are eligible. Unknown configurations and older firmware cannot use the write path. These settings persist on the controller, not in ZMK. They affect the whole touchscreen. Use stable USB power and keep another input device available.

## Native coordinate precision

USB uses 16-bit axes with logical maximum 11520 over the same 115.2 mm
canvas (100 units/mm). With the 1920 × 1088 precision profile each raw
step now maps to exactly 4, 5 or 6 USB units at 80%, 100% or 120% speed.
Stock 480 × 272 steps map to 16, 20 or 24 units. The earlier 25-unit/mm
mapping merged three steps on each axis at 80%, including the centre,
and produced uneven increments at faster settings. Bluetooth keeps that
mapping for its 12-bit fields. Mouse mode and LCD feedback are separate.

To compare, draw slow circles centred on the pad and then off-centre at
the same speed. Compare the host pointer, not the LCD marker (whole pixels).
Test initial movement separately after lifting. Uniform report scaling does
not change sensor sampling, contact filtering or host pointer processing.

## Measure native USB report delay

With USB selected, open Touchpad in **Native Multitouch**. Read `shuniu pad-stats --device ID`, drag continuously for several seconds, lift, and read it again. `completed` should rise. The last 128 real native USB report completions give `last`, `median`, `p95`, `p99` and `max` in milliseconds (0.1 ms units internally). An empty window gives null timings. The read-only `d` v1 reply contains six little-endian 16-bit fields at offset 10 (sample count, then the five timings) and a 32-bit completion count at offset 22. No coordinates are included.

On newer firmware, `pad-stats` also shows `onset` for the latest single
contact in USB Native mode. Test one tiny horizontal movement after a short
hold, lift and leave the pad untouched until reading. The next down replaces
this RAM-only result. A second finger or tracking-ID change invalidates it.
`steps` shows the first seven nonzero changes in the first eight seconds:
elapsed `ms` since the first read, sample number and the larger absolute
axis delta in GT911 units (both sample number and delta cap at 255). No
absolute coordinates or directions are exported. `samples` counts accepted
samples during the window, not the number of USB transfers.

`usb_complete` marks whether that exact sample reached the USB completion
callback. Read after lift and allow the queue to drain: an unmarked step
may have been coalesced or still be pending. `down_usb_ms` and
`first_change_usb_ms` measure read-to-completion separately for the initial
position and first nonzero change (null until completed). On the `d` reply,
`F1` at 26 identifies this extension; 28 is held, 29 the completion bitmap
(bit 0 down), 30–31 the sample count, 32–59 seven four-byte records (u16
ms, u8 sample, u8 magnitude; zero magnitude ends list), 60–63 the two
u16 latencies in 0.1 ms. All multibyte fields are little-endian.

The latency window measures the interval from a successful contact read to the HID completion callback, including receiver queue delay. It excludes controller filtering before the read, OS processing, cursor rendering, Bluetooth and mouse mode. The callback does not prove that the OS acted on a report. Synthetic resets and completions spanning a USB epoch change are excluded. Compare long drags with the probe disabled; a delayed first movement is a separate test.

One input-first Guition trial recorded 834 completed reports. The latest 128 measured 0.9 ms median, 1.4 ms p95 and 1.5 ms maximum. Both halves registered presses, with DMA active and no replay in 383 display updates. This was the build **before** the cached slide, not a timing guarantee for future builds.

## Compare initial motion with a restart

Use `shuniu pad-compare --device ID` on a receiver with paired traces. In
Native USB mode, move one finger slowly a few millimetres, stop without
lifting for two seconds, then move slowly again in the same direction. Lift
within eight seconds and do not touch the screen again until the read.

This RAM-only reading pairs up to seven early changes per stroke. Both
`ms` timelines start at the same touchdown. `max_axis_raw` is the larger
absolute axis step in sensor units, not a cursor delta. `usb_complete`
indicates completion of that endpoint report. A restart needs at least eight
units of accumulated movement followed by 600 ms of stillness, with at
least 20 unchanged samples and no sampling gap over 50 ms during the pause.
An empty `restart` means no qualifying restart was captured. A new contact
replaces the trace; multiple contacts or an ID change invalidate it. No
absolute positions or directions are exported. The `d,1` query returns
version 2; `pad-stats` still uses `d,0` version 1.

Newer CLIs request `d,1,Q` to distinguish a short pause from no restart.
An optional `candidate` shows the steps following the longest continuously
sampled run of unchanged coordinates that ended in movement, after the
same eight-unit minimum travel. Even a one-unit drift ends a run, so a
candidate is **not** a confirmed restart. It may overlap `initial`. A strict
restart supersedes any candidate. `sample_gaps` counts intervals over 50 ms
while looking for a restart (saturates at 255). `trailing_still_ms` is the
quiet tail after enough movement if no strict restart was found. Older
receivers return only the strict comparison. Neither mode filters input.

## Native USB soft-start trial

`touch filters` now decodes raw `shake_press` (low nibble) and `shake_release`
(high nibble) from 0x804F. These are press/release de-jitter fields, not
movement distances or milliseconds. The observed values were 1 and 0.
This trial **does not program the GT911**. On the Guition the trial
submitted four midpoints on one slow start. The user still felt the jump;
the first measured endpoint took 5.7 ms to complete. Leave it off for the
paired comparison.

Add `softstart` alongside `irq` in `SHUNIU_PERF` for a test build. With
1920 × 1088 precision and Native USB, the first nonzero change starts a
55 ms window. For 4–16 raw units on the larger axis, the receiver may send
a midpoint immediately and schedule the measured endpoint for 4 ms after
sampling. Actual completion depends on scheduling and USB. Tiny steps,
busy transfers and stale samples bypass interpolation; a faster stroke,
second contact or ID change ends the trial for that contact. Pausing without
lifting never restarts it. BLE, mouse mode and the LCD marker are unchanged.
This cannot recover movement that the sensor never reported.

`pad-stats` still measures actual endpoints, including deferred delivery.
`onset.midpoints_submitted` counts extra reports accepted for submission,
not completions (reply byte 9: high bit present, low 7 bits count). Compare
slow starts, holds, quick taps and reversals at the same speed. Host pointer
acceleration can react differently to more frequent reports. To revert,
use the verified previous receiver image or rebuild without `softstart`;
no calibration restore is needed.

## Passive sensor comparison (lab only)

`SHUNIU_PERF=irq,fast,matrix` adds a one-contact USB diagnostic, not a
pointer correction. On the tested GT911 (0x1060, 21 × 12, no keys), four
idle trials of 12 reads at `0x8b98` returned plausible big-endian values
(~1520–1961; largest within-run change 18). The address is a **candidate**
from [GT9xx factory tests](https://github.com/mlm-games/android_kernel_lenovo_mt8167s/blob/79f6eb916e/drivers/input/touchscreen/mediatek/gt9xx_mtk/gt9xx_openshort.h#L435),
not a documented GT911 interface. Neither row order nor corresponding
finger motion follows from idle data. This build never enters raw mode,
changes calibration or substitutes estimated positions for real contacts.

Use the existing 64-byte feature report (ID 7, `L58S3:m`), bytes 8–15
`MATRIX02`, byte 16 = 1 to arm once or 0 to query, byte 17 = page 0–3.
Wait on the native USB pad with fingers off. The request expires after
120 seconds without contact. Hold still for a second, move very slowly
in one direction until the first cursor step, continue briefly and lift.
A second finger, a changed contact ID or leaving the pad interrupts the
measurement. A 504-byte read can slow tracking during this test; the first
read follows normal coordinate delivery and repeats at most every 40 ms
for up to eight seconds. Matrix and coordinate samples are **not atomic**.

In the reply, byte 8 is the state (0 idle, 1 queued, 2 armed, 3 tracking,
4 complete, 5 device mismatch, 6 I/O error, 7 expired, 8 interrupted,
9 noisy baseline), byte 9 the page. At offsets 10/12/14, little-endian
16-bit fields give first reported movement in ms (`0xffff` if none),
peak idle delta and capture duration. Each page contains four 500 ms bins
starting at offset 16. Each bin has two byte counts (reads, usable centers),
then five signed LE16 values: latest controller ΔX/ΔY at read time, mean
relative row/column center in 1/256 pitch and mean signed peak. Zero usable
centers means **unknown**, not stationary. Pressure changes can shift a
center, so compare stationary holds and opposite directions before inferring
motion. Only aggregates remain after capture, not raw frames.

## Early USB motion (experimental, Guition only)

**Kept on the tested receiver, not enabled by default.** In hands-on use,
tiny movements just after touching down felt better, though the start of
motion still felt slightly unusual. This is a partial improvement, not a
fix for the GT911's initial dead zone. Judge it by the computer pointer:
it can move before the ring on the display. Pausing and moving again
without lifting does not restart the estimate.

For subsequent builds of this receiver, keep the tested options together:

```sh
SHUNIU_PERF=irq,fast,sleep,psram,dma,schedule,colour,scan,twin,burst,matrix,early bash central.sh
```

This is the full performance selection for that local build, not a
requirement for other panels. Bluetooth and mouse mode are unaffected.

The touch portion alone is `SHUNIU_PERF=irq,fast,matrix,burst,early`. On one
0x1060 panel, a 7.34 s stationary hold had half-second mean offsets up to
6/15 (row/column, 1/256 pitch). On a slow out-and-back stroke the row
reached 105 **before** the first coordinate change at 3065 ms, peaked at
142 and returned to −4. The reported X peaked at +43 and returned to −7.
This supports a relative estimate, not a calibrated replacement for the
GT911. Opposite-direction trials were inconclusive; vertical response,
pressure sensitivity and variation across the glass need hardware testing.

Only native USB at 4× precision uses this estimate. Enter the pad with
fingers off so the reader can check identity, geometry and two idle frames.
An unchanged single contact lasting at least 28 ms gets one full scan
(~12 ms); subsequent scans read five rows (~3 ms) at most every 16 ms.
These reads follow packet delivery but may delay the next sample. Smoothed
row/column displacement outside a 22/256 pitch band is limited to 22 sensor
units per axis. The first coordinate change, ID change, second finger,
invalid reading, diagnostic capture or eight-second limit stops estimates.
Only matching displacement is deducted from the first burst. The LCD ring
and onset logs still show the controller coordinates, **not** USB estimates.
No touch settings are written. Omit `early` to return to the burst trial.

## USB first-burst trial (no interpolation)

Use `burst` with `irq` instead of `softstart` in `SHUNIU_PERF`. This is a
receiver-only experiment for Native USB with 1920 × 1088 precision. Fresh
contacts on one GT911 (0x1060) showed a sequence of large steps even during
slow movement. This trial **reduces the jump, not the initial dead zone**:
there is no direction to report while the controller repeats the origin.

The first nonzero change starts a window of at most five changes or 45 ms.
Steps of 4–12 sensor units on the larger axis are reduced to about 2.5,
scaling both axes together. Smaller changes pass through. Faster motion,
a reversal against the accumulated offset, a 16 ms pause between changes,
or another finger ends the adjustment. The original contact keeps its
offset through lift (limited at the USB range boundaries), so subsequent
tracking stays at normal gain without replaying the skipped distance.
A real stroke that starts in this speed range can also lose distance.

`pad-stats` and `pad-compare` show sensor motion before adjustment. USB
completion timestamps refer to the outgoing reports. No extra reports or
holds are introduced. Compare fresh slow starts, short strokes, restarts
without lifting and quick taps. The LCD ring, mouse mode, BLE and GT911
configuration are unchanged. Rebuild without `burst` or flash the verified
previous image to revert.

## Check the controller and save the original configuration

1. Run `shuniu devices`.
2. Replace `ID` with the correct receiver ID.
3. Run `shuniu touch status --device ID`.
4. Make sure that `recognized` and `profiles_supported` are true. If not, stop.
5. Check the factory values: 480×272, filter 8 and 10 ms.
6. With the factory configuration active, run `shuniu touch backup --device ID`.
7. Make sure that `backup_verified` is true.
8. Keep a private copy of `~/.shuniu/touch-ID.bak`.

The backup contains the original 186 bytes, the SHA-256 value and the receiver ID. The CLI checks an existing backup. It does not replace it.

## Change the touch profile

**CAUTION:** Do not use a backup from another board. Restore the factory configuration before you change the USB identity or install older firmware.

1. Get approval for the change.
2. Remove all fingers from the display.
3. Run `shuniu touch precision --device ID --confirm-touch`.
4. Check for 1920×1088, filter 0 and a nominal period of 7 ms.
5. If the pointer moves with a stationary finger, try `shuniu touch filter-4 --device ID --confirm-touch`.

This profile gives smaller coordinate steps. It does not change the screen resolution or guarantee better accuracy. The controller accepts filters 0–8. Tests on the prototype used only 0 and 4.

## Measure the first step without changing calibration

Run `shuniu touch filters --device ID` with the current CLI. This reads the receiver's cached controller table. It never writes a touch setting or creates a backup. `controller_version_raw` is the little-endian value from 0x8144–45 on updated receiver firmware, or null when unavailable. The [Goodix programming guide](https://www.crystalfontz.com/controllers/GOODIX/GT911ProgrammingGuide/478/) describes V1040 and later; don't assume all revisions use identical meanings.

In that guide, 0x804E bit 5 **clear** enables enlarged first debounce. 0x8050 has separate first and normal filter fields. Zero X/Y thresholds at 0x8057–58 request continuous output, but zero mini-filter at 0x805D means **four**, not off. Noise reduction (0x8052) and strong smoothing (0x8070 bit 5) are independent. These are diagnostic clues, not instructions to change the table.

The `probe` flag adds a temporary readout to **USB Native Multitouch** only. Append it to the same [performance options](PERFORMANCE.md) as the baseline. This does not change gain, calibration or gestures. The readout is visible on the screen and therefore in any mirror. There is no separate trace file or USB export.

1. Hold still briefly. Move very slowly in one direction, then lift. Repeat immediately after touchdown, then along the other axis. Also try a stationary hold. A fresh touch starts over; multiple contacts or changed tracking ID invalidate the trial until all fingers lift.
2. While held, `RAW` shows controller coordinates and `N` the number of accepted single-contact samples. At 1920 × 1088, four units equal one LCD pixel. The screen refreshes up to ten times per second while held, but detection checks each accepted sample.
3. After movement and lift, read `FIRST` (first nonzero change), `DELTA` (net displacement) and the first **seven changed samples**. `SAMPLE` counts from touchdown, `MS` is elapsed since the first accepted sample, and `DX DY` are signed steps relative to the preceding sample, before rotation. Gaps in sample numbers indicate stationary accepted frames, not necessarily dropped reports. More movement contributes to `DELTA` even after the table fills. A stationary trial shows `NO RAW CHANGE` instead. Older probe firmware shows only `END`, `DELTA`, `FIRST` and `AT`.

Time includes any deliberate pause; it is **not** USB or cursor latency. Jitter
can trigger `FIRST`. Repeated large first steps would locate the jump at or
before receiver sampling, not prove which controller setting is responsible.
Small first steps mean that at least that motion reached the receiver; the ring
rounds to LCD pixels and the host can apply its own filtering.

## Test a smaller mini-filter

The Guition with GT911 firmware `0x1060` reports raw mini-filter 0 (effective 4).
Test `mini-1` separately from first debounce: it changes only the low nibble at
0x805D and the checksum, not tap thresholds, noise, XY resolution or reporting
period. This is a persistent whole-screen experiment, not a proven cure. Watch
for stationary jitter and unintended pointer movement on taps.

1. Use the matching receiver and CLI. Check `touch status` for `recognized`,
   `profiles_supported`, `backup_verified` and `mini_supported`, no pending
   operation, 1920×1088, and `mini_filter_raw` 0. Check `touch filters` too.
2. With explicit approval, stable USB power and fingers off the glass, run
   `shuniu touch mini-1 --device ID --confirm-touch`. Wait for verified delivery.
   Reconnect after verification for the same I²C speed as the baseline. Compare
   tiny immediate and delayed movements, stationary holds, taps and two-finger scroll.
3. To undo, with approval run `shuniu touch mini-0 --device ID --confirm-touch`.
   Verify raw 0/effective 4 and the prior settings **before downgrading** to a
   receiver or CLI that does not understand this profile. `factory` instead
   resets all precision settings. Never loop writes or retry blindly.

## Test SITO software noise reduction

On the recognized GT911 `0x1060` precision profile, `sito-off` clears
0x804D bit 2 only (plus checksum). The guide labels it SITO software noise
reduction, separate from 0x8052. It does not specify a first-motion effect.
The setting persists across power cycles and affects the entire touchscreen.

1. Require `touch status` to show `sito_supported: true` (`GTi1` on page 2),
   verified backup and no pending write. Check `touch filters` for `sito_bit:
   true` and `shape_enabled: true` to isolate the SITO trial.
2. With explicit approval, stable USB power and no active touches, run
   `shuniu touch sito-off --device ID --confirm-touch`. Require verified
   readback and `sito_bit: false`. Never repeat an unconfirmed write blindly.
3. Reconnect for fast I²C. Check initial movement, stationary jitter, false
   touches and quick taps. Read `pad-stats` before another contact.
4. With approval, restore the original bit with
   `shuniu touch sito-on --device ID --confirm-touch` **before downgrading**
   the CLI or receiver. Verify `sito_bit: true` and the other original fields.
   Reflashing the receiver alone does not reset touchscreen calibration.

## Test deformation processing

`shape-off` clears only `Shape_En` (0x8070 bit 0) and updates the checksum.
`shape-on` restores the factory bit without undoing other precision tuning.
The guide calls this deformation processing; it does not establish that it
controls initial motion. This is a persistent whole-screen trial, not a
per-gesture filter. Leave stretch, SITO and smoothing unchanged.

1. Require the recognized GT911 `0x1060` precision profile, matching backup,
   `shape_supported: true` (`GTs1` or `GTi1` on page 2) and no pending write in
   `touch status`. Check `shape_enabled: true` in `touch filters` first.
2. With explicit approval, stable USB power and no active touches, run
   `shuniu touch shape-off --device ID --confirm-touch`. Require verified
   readback and `shape_enabled: false`; never retry an uncertain write blindly.
3. Reconnect for fast I²C. Compare very slow initial motion, taps, screen edges
   and two-finger scrolling. Check `pad-stats` before another contact.
4. With approval, undo with `shuniu touch shape-on --device ID --confirm-touch`
   **before downgrading** the CLI or receiver. Verify `shape_enabled: true`
   and the other original fields. Reflashing does not undo calibration.

## Test enlarged first debounce

On the recognized GT911 `0x1060` precision profile, `first-off` sets
`FirstFilter_Dis` (0x804E bit 5), disabling **only the enlargement** of
first debounce. It does not turn off all filtering. `first-on` clears the
bit again. Both preserve the mini-filter, noise, reporting period and
resolution. This is a persistent whole-screen experiment, not a proven fix
for a jump after touchdown. The matching CLI requires `GTd1`, `GTs1` or `GTi1` in the page 2
capability field; `GTm1` supports only the earlier mini-filter trial.

1. Verify `touch status` shows `first_supported`, `backup_verified`, no pending
   transaction and 1920 × 1088. Check `touch filters` for
   `enlarged_first_debounce: true`. Record `pad-stats` after a slow drag.
2. With explicit approval, stable USB power and no fingers on the screen, run
   `shuniu touch first-off --device ID --confirm-touch`. Require verified
   delivery and check that `touch filters` now reports false. If communication
   fails, stop and inspect status; do not repeat the write blindly.
3. Reconnect after verification to restore fast I²C. Repeat the same drag,
   then check for false touches, missed taps and jitter.
4. With approval, undo with `shuniu touch first-on --device ID --confirm-touch`
   **before downgrading** the receiver or CLI. Verify the prior filter values.
   Reflashing the receiver alone does not reset GT911 calibration.

## Compare noise reduction on a precision profile

This is a persistent GT911 setting for the whole touchscreen. It is separate
from the movement filter. Lower values may cause jitter or false movement;
they are not a proven fix for the initial jump. A receiver flash **does not**
apply a touch profile.

1. Use `shuniu touch status --device ID`. Check `recognized`, `backup_verified`,
   `profiles_supported` and `noise_supported` are true, `pending` is false,
   and the resolution is 1920×1088. Record `noise_reduction` (normally 5),
   `filter` and `period_ms`. Old firmware does not advertise noise adjustment.
2. Compare a stationary finger, a tiny movement immediately after contact,
   the same movement after a pause, and single taps. Use the same speed and host settings.
3. After approval, lift all fingers and run
   `shuniu touch noise-1 --device ID --confirm-touch`. Wait for verification
   and check status again. Only the noise byte (0x8052) and checksum change.
   The CLI accepts `noise-0` through `noise-5` on precision profiles only.
4. Reconnect USB **after** verification to repeat the test at the same bus
   speed. The experimental `fast` build uses standard speed during calibration
   and only tries 400 kHz at startup.
5. To undo a trial that started at 5, get approval and run
   `shuniu touch noise-5 --device ID --confirm-touch`. Verify before disconnecting.
   This keeps precision mode. Filter presets preserve the current noise level.
   `factory` restores all stock fields, including noise level 5. Restore the
   factory configuration with a compatible CLI and firmware before downgrading.

## Restore the factory configuration

1. Get approval to restore the configuration.
2. Remove all fingers from the display.
3. Run `shuniu touch factory --device ID --confirm-touch`.
4. Reconnect the receiver.
5. Run `shuniu touch status --device ID`.
6. Check the factory values again.

Do not automate repeated writes. A dry run checks only the syntax.

All changes require a matching factory backup in the CLI. The receiver accepts preset numbers only, checks the current table and contact state, verifies readback and attempts the prior profile once on failure. A failed recovery disables changes until restart. If a command times out, check status first. On missing backup, unknown calibration or unreadable status, stop; don't substitute another board's backup. A generation counter rejects stale requests; it is not authentication. Restrict hidraw permissions to trusted users.
