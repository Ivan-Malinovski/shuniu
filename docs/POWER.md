# Receiver and half power (experimental)

[CLI quick start](CLI.md) · [Adaptive sleep](#adaptive-sleep-v2-halves-rust-cli) · [Battery comparison](#battery-comparison)

## Receiver Power

Choose **Settings → Power → Receiver Power**. The selected mode is saved on the Guition (`panel/receiver1`); the active profile and USB data state are shown separately. A mint leaf in the dashboard header means Portable is active.

| Mode | Receiver behavior |
| --- | --- |
| Auto (default) | Start in Desktop. After five continuous seconds without a ready USB keyboard interface, use Portable. Return to Desktop as soon as the interface is ready. |
| Desktop | Use the saved Display preferences even on a power bank. |
| Portable | Apply the portable limits even on a computer. |

Portable caps the backlight at 35%, then 8% after 15 seconds of inactivity. It never raises a lower manual or scheduled brightness. After 60 seconds it turns off the backlight and puts the LCD to sleep, overriding **Screen Off → Never** and the keep-awake option for running timers. The receiver itself stays awake. A touch wakes the screen without pressing the control underneath. A timer finishing wakes the display; leaving the result idle for a minute lets it sleep again without dismissing it. Portable slows the cabin smoke and Lakeside scenery, not menu gestures, keyboard processing, or touch sampling.

**Connected standby** is automatic, not a fourth mode. With the [touch IRQ](PERFORMANCE.md) running and the panel fully blank and quiet, the display task can wait up to 200 ms instead of 16 ms between checks. Touch edges, keypresses and USB commands signal it immediately; the wait is shortened for a timer deadline. Without a working interrupt setup the 16 ms fallback remains. This does not put the ESP32-S3 in deep sleep or deliberately disconnect the keyboard halves or Bluetooth host. Waking the display is separate from [waking a suspended USB computer](USB.md#keyboard-boot-protocol-and-remote-wake).

These are temporary limits, not edits to Display or Half Power. Auto measures USB data readiness, not battery level, the companion, or the selected output. Switching to a phone while USB data is connected will not change profiles. On a bank or a charge-only cable, [select the intended Bluetooth host](CONNECTIONS.md#power-only-usb) separately.

**Hardware check:** compare the same scene on both profiles, test wake by touch, key and timer, and leave the LCD asleep for several minutes. Some power banks cut power at a low load. Check the first key on each half and that returning to USB restores the desktop preferences. No current draw or runtime improvement has been measured.

## Half Power

Choose **Settings → Power → Half Power**. Performance (default) disables deep sleep and requests latency 30. Balanced requests 60 and sleeps after 60 minutes; Endurance requests 60 and sleeps after 15. Latency counts connection events, **not milliseconds**. Timing is negotiated independently. A reading of 30 is possible even with both ACKs. Battery estimates use observed link timing, not projected savings.

Only matching peripheral firmware supports sleep commands. The receiver saves the selection; halves start awake and receive it over the encrypted link after reconnect. Each half sleeps independently on battery; a held matrix key prevents sleep. A waking key may be lost during reconnection. Test with spare input and wake both before switching back. `offline` means disconnected, `pending` means no matching ACK yet, `retry` means a write failed, `legacy` means discovery reached the layout without the profile characteristic, `discovery` means discovery appears incomplete, `applied` means the half acknowledged that RAM policy. For discovery failures, check typing and try a normal reconnect before further diagnosis. No power savings or wake reliability are established by the build tests.

## Connection timing (native CLI)

Open `shuniu menu timing --device ID`, or swipe once after Links in Stats for Nerds. `shuniu policy` reports optional per-side fields on newer firmware: `connect_ms` (LINK MS) and `ready_ms` (KEYS MS) count from the start of **that half's latest connection attempt** to BLE connection and successful key notification subscription respectively. They exclude time waiting for the first half, earlier failed attempts and USB startup. `timing_requests` counts update calls on this link; `timing_rc` is the last immediate Zephyr return code. Zero means no immediate error, not proof the controller adopted the request. Compare ACTUAL with TARGET after the next five-second radio sample.

When both bonds are already known, the receiver schedules the next connection 30 ms after the first link comes up, overlapping encrypted discovery. For a new pair it waits for key subscription with a two-second fallback. Only one initiation may be outstanding at once. Unmatched timing retries after approximately 5, 10, 20, 40 and then 60 seconds, independently per link. A new profile or reconnect resets the backoff. At interval 6 (7.5 ms) and supervision timeout 400 (4 s), Zephyr requires `6 * (1 + latency) < 1600`; 265 is the mathematical upper limit, not a recommended setting. Keep targets at 30/60 until hardware tests compare first-key response, current draw and recovery.


Timing also shows ENC MS (link to encrypted discovery start), GATT MS (discovery start to key characteristic), CCC MS (key characteristic to notification subscription). These measure callback elapsed time, not just air time. On supported receivers `shuniu performance` exposes those durations in `left` and `right` as `encryption_ms`, `discovery_ms`, `subscription_ms`. Report F byte 21 = 1 marks two triples of little-endian u16 durations starting at 44 and 50; 65535 is unavailable. Check current subscriptions before interpreting the latest attempt. Compare total time from boot with both halves subscribed, not just the individual durations.

## Reconnect failures

On supported receivers `shuniu performance` returns `connect_failures` and `last_connect_error` per side. Counts are since receiver boot (reported up to 65535); successful connections do not clear them. Positive errors are controller status bytes, negative errors are local return codes (slot reservation, scan stop or initiation). These cover attempts to establish a connection, not disconnect reasons or subscription failures. Report F byte 22 = 1 adds two pairs of little-endian u16 count and i16 status at offsets 56 and 60.

Pending initiations time out after three seconds. Controller failures schedule another attempt after 150 ms, local failures after 750 ms. Bonded cold starts and reconnects listen for matching connectable advertisements without periodic direct attempts. First pairing and a scan-start failure retain a direct path. All connections still require the usual security and subscription setup. Q bytes 26 and 27 count advertisement-triggered attempts and direct probes modulo 256 (`wake_hits`, `wake_probes`; older firmware returns zero). After failure the fast overlap path is disabled until both key subscriptions succeed. This does not change established-link supervision timeout or wake a non-advertising half. To validate, reset only the receiver, leave both halves untouched and record first subscriptions and errors before intervening. Repeat with either half unavailable and verify the other can type. Keep a separate input device available.

## Adaptive (experimental, opt-in)

Select **Settings → Power → Half Power → Adaptive**, or use `shuniu power adaptive --device ID --wait 25`. Return to `power balanced` to disable it. The receiver persists the selected profile, not the phases. No companion is required. The matched halves must already support Endurance; legacy peripherals cannot acknowledge deep sleep.

- A physical keyboard press on either side signals the radio worker to request latency 30 on both links. After five quiet minutes it requests 60 (Eco); after 30 minutes it requests 120 (Light, `idle` in the API). Light keeps BLE connected; the half already uses ZMK idle and the receiver does not force a new processor sleep state. The requested interval stays 7.5 ms on V2. Lost timing changes are retried independently. If two writes were acknowledged but the measured latency still differs, the receiver substitutes one direct timing request for the third write. Later retries return to peripheral control. `timing_rc` is the central request result only. Zero-latency recovery remains enabled if the link is still at zero after 20 seconds of setup and both sides are quiet. A phase is a request, not measured savings or input delay.
- On V1 halves, Adaptive starts with Balanced on both halves. After 15 minutes without keyboard presses on either side, the receiver requests Endurance on both. Its existing 15-minute guard starts on the actual profile change, for about 30 minutes total on battery. A new press requests Balanced again. Check both ACKs: `sleep_armed` reflects the requested stage, not proof of deep sleep. Reconnecting, late acknowledgements and held keys can change the total. A wake press may be consumed. A keyboard held on USB power is not a deep-sleep test.
- `shuniu policy` shows phase (`active`, `eco`, `idle`) and requested latency; inspect each half's actual latency separately. `--wait` confirms the profile save and half policy acknowledgements, not successful timing negotiation. Test both sides after 305 and 1805 seconds without typing using an automated reader, then press a key to check recovery. No savings or response improvement is assumed. The graph preserves 120 samples but does not use them in the 30/60 drain estimates.
- Wire compatibility: command W mode 4 requires Q byte 14 ≥ 4. Q byte 15 carries the receiver mode. Byte 9 and both ATT writes carry the current stage (2 or 3), so legacy readers see Balanced or Endurance. Manual latency overrides are unavailable while Adaptive is selected.

## Adaptive sleep (V2 halves, Rust CLI)

**Settings → Power → Half Power → Adaptive → Deep Sleep** uses minus and plus to select 30 seconds through 24 hours or Never. Screen Off under Display controls only the receiver display. The default Adaptive timeout is two hours on V2. It only takes effect when Adaptive is selected. Existing saved values win; use `shuniu sleep 7200 --device ID` to select the two-hour schedule. Durations shorter than 30 minutes skip Light entirely. `shuniu sleep 120 --device ID`
saves a 120-second Adaptive timeout; valid values are 30–86400 seconds or `never`.
This does not select Adaptive or change fixed profiles. `saved` confirms receiver
storage only. Check `shuniu policy` for `adaptive_seconds`, `power_version` per
connected side and the actual BLE interval and latency. A V1 side continues to use
its original timers even if the other side is V2. Upgrade the receiver first.

V2 uses an encrypted four-byte command. The receiver tracks activity across both
halves until the last 30 seconds; each half then runs its own 30-second guard. At
the minimum setting the guards run independently. Allow for periodic sampling,
radio delivery and the one-second activity tick. On receiver loss each V2 side
falls back to its normal local timeout, not the accelerated test timeout. Only
successfully delivered policy updates affect a disconnected keyboard.

V2 halves normally initiate timing changes themselves, with the bounded receiver retry above. `timing_rc` and `timing_requests`
measure **receiver** requests only. Acknowledgement means the policy was accepted,
not that the controller granted a timing change. Check actual `latency`.

## Temporary Adaptive test (Rust CLI)

With Adaptive selected, `shuniu adaptive-test start --device ID` starts an active phase.
After 10, 20 and 30 quiet seconds the receiver requests Eco, Idle and sleep arming.
Either side's keypress restarts those thresholds. V2 halves require another 30 seconds (about one minute total); V1 requires another 15 minutes. Check `shuniu policy` for `adaptive_test`, `sleep_armed`,
requested latency and actual per-side values. `shuniu adaptive-test stop --device ID`,
a profile change, reboot or 20 minutes from starting restores normal timers. No NVS writes.

## Fast initialization and measuring wake-up

Bonded starts and advertised reconnects request latency zero during setup.
Pairing and blind fallback probes retain conservative timing. After key
subscription the receiver sends the current profile. V2 writes to opposite sides are spaced by at least 800 ms. `peer_requests_mod16` and `updates_mod16` count Zephyr callbacks on that link modulo 16, not over-the-air packets. A tap during connection can have a null `touch_to_attempt_ms` but valid later deltas. If zero persists for
20 seconds, recovery waits for both halves to be quiet for five seconds
with no held keys, then reconnects only the affected side. That side uses
conservative starts until receiver reboot to avoid a disconnect loop.

`shuniu policy` reports `last_wake.left` and `last_wake.right` on supported
receivers. These refer to the most recent successful connection, even if now
offline. Check actual `latency` separately from `zero_requested`. To measure
wake, tap the screen and one sleeping half simultaneously, then tap the key
until registered. `touch_to_adv_ms` includes boot and radio detection;
`adv_to_attempt_ms` measures the receiver's delay after seeing the advertisement.
`touch_to_first_press_ms` ends at the receiver, not the computer. Timing
assumes the most recent touch before link establishment was intentional; null means
missing or outside the 65-second measurement range. Direct starts have no
advertisement timestamp. The legacy `wake-test start|stop --device ID` command
remains a right-only marker during accelerated testing, not a prerequisite.

ZZZ is inferred individually from acknowledged timers and a disconnect near
the expected deadline. It isn't proof of system-off. Diagnostics keep showing
the actual disconnected state. A receiver reboot clears this inference.

## Battery comparison

The script reads the policy. It does not change it.

1. Keep the receiver connected to USB.
2. Disconnect both halves from their chargers.
3. Select Adaptive mode.
4. Run `bash tools/battery-sample.sh /path/to/shuniu 480 > adaptive.jsonl`.
5. On a similar day, select Balanced mode.
6. Repeat the test. Use a different output file.
7. Compare the same half at similar initial charge, test duration, activity and sleep time.
8. Exclude periods with charging, test mode, missing samples or restarts.
9. Compare the actual latency with the target. An acknowledgement does not confirm the negotiated value.
10. Report the change in percentage points per hour over several days.

This procedure does not measure electrical current.

## Display and BLE skip

On the first Settings page, tap or drag the brightness track (5–100%). Changes preview live and save on release. Tap the label to cycle 100%, 55%, and 20%. The old preset remains the initial value until a new brightness is saved. The separate `panel/light1` record leaves the old `panel/display1` format intact.

Settings → Display → Idle Display disables the ambient clock scene when switched off. In Desktop the current page stays visible until Display → Screen Off turns off the backlight. To keep it on indefinitely, select Desktop and set Screen Off to Never. This preference is independent of Half Power and saved under `panel/ambient1`.

BLE Skip (portrait: Skip) counts connection events that may be skipped, not input milliseconds. With Adaptive enabled and accelerated testing off, `shuniu skip-test start --device ID` temporarily targets 120 after setup. `shuniu policy` reports `fixed120` when selected; verify actual per-side `latency` separately. The sleep timeout stays unchanged. `shuniu skip-test stop --device ID` restores automatic targets; a reboot or profile change also clears the override. If an established link keeps a previous value, reset the receiver to reconnect. The firmware does not save the test in flash.

## Input timing (experimental)

Open **Settings → Status → Stats for Nerds** and swipe past Timing. `shuniu latency-stats --device ID` reads the same data. Neither action starts Bluetooth probes. BLE Skip is not a measurement of input delay.

| Metric | Starts | Ends |
| --- | --- | --- |
| RX | Receiver notification callback | Start of USB submission |
| USB | Start of submission | Return from Zephyr's synchronous HID submission |
| BLE estimate | Half queues a position bitmap | Receiver notification callback |

RX and USB run on the USB-powered receiver. They sample keyboard reports issued synchronously during press handling, not delayed behaviors, releases or resynchronization replays. The screen and CLI use milliseconds. The window holds the latest 128 samples per stream, in RAM only. Small windows make P99 close to the maximum. These measurements exclude switch scanning, debounce, host processing and display response.

### Wireless test

1. Both halves can keep their existing firmware for RX and USB. For wireless estimates, a compatible half needs the optional `--timing` extension of `tools/power_overlay.py APP OUT`. This generates replacement sources for the matching V2 peripheral build, not a flashable image. Do not mix in other position-report extensions.
2. Tap **START 60S** or run `shuniu latency-test start --device ID`. This resets the wireless samples. Type on each half. A dash or JSON `null` means no valid sample yet.
3. Run `shuniu latency-stats --device ID`. Compare each estimate with its uncertainty, not just the difference between medians. Tap **STOP** or run `shuniu latency-test stop --device ID` to end early.

Wireless testing is off at boot. Only an explicit test requests encrypted clock reads. Probes stop after 60 seconds. A half can append four bytes to existing notifications for up to 15 seconds after its last probe. This can temporarily increase battery use. No extra key notifications are sent. The receiver retains the results until another test, disconnect or reboot.

Each clock read bounds the remote timestamp between request and response. The receiver intersects successive bounds with allowances for clock resolution and 500 ppm relative drift. It retries about every 200 ms during acquisition, then about every 1.5 seconds per synchronized side. Round trips above 50 ms and anchors older than 15 seconds are discarded. Conflicting intervals force reacquisition.

`clock_bound_ms` reports the current estimated clock uncertainty during the test, even before typing. `uncertainty` is the largest estimated error among the retained samples. Presses with uncertainty above 11 ms are excluded, so sample counts may differ and results can favor periods of good connectivity. Negative estimates within uncertainty are clipped to zero. This is not a physical keypress-to-host benchmark.
