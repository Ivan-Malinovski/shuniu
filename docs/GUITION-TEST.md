# Guition desk test

**Status: offline checks and partial Guition trials; repeat live checks on each build.** This is a checklist for the JC4827W543 IPS (ESP32-S3-N4R8, NV3041A, GT911) with a compatible split. It is not a flash receipt. The input-first colour trial is separate from the probe and vector comparisons.

## Start here

1. Keep a working spare keyboard and a verified recovery image, checksum and partition layout for this receiver. Confirm the layout and both peripheral roles. No half firmware changes, bond resets or GT911 writes are part of this test.
2. Before changing anything, record the current behavior using the checks below. Keep device IDs, addresses, local names, backups and screenshots private. If you have only a few minutes, check both halves, reconnect USB and repeat the first-motion test.
3. For a new receiver image follow [Setup](SETUP.md#private-test-receiver) using the existing private profile and authorized USB identity. Record the source revision **and local changes**, layout, options and successful build checksum. Stop after any failed build. Never flash synthetic or CI smoke images.
4. Each write needs explicit approval for that receiver and image. Follow [the watcher procedure](SETUP.md#flash-only-with-explicit-permission) **before** BOOT + RESET. Wait for successful completion. Do not treat ROM detection as a successful flash.

### Which build tests what?

| Configuration | `SHUNIU_PERF` value | Purpose |
| --- | --- | --- |
| Default | Unset | Boot keyboard, remote wake, dashboard clock batching and the existing indexed renderer. No touch IRQ: the short standby fallback remains. |
| Input-first colour | `irq,fast,sleep,psram,dma,schedule,colour` | Normal feedback, no live probe. Check `pad-stats` before and after a sustained native USB drag. |
| Colour reference | `irq,fast,sleep,psram,dma,schedule,probe,colour` | Winter and Lakeside, touch IRQ standby, raw first-motion readout and full-colour captures, without vector staging. |
| Vector comparison | `irq,fast,sleep,psram,dma,schedule,probe,colour,vector` | Same features, with S3 vector staging for aligned RGB565 strips. |

Use [the build options](PERFORMANCE.md#build-options) on the normal local build, not as CLI flags. For a speed comparison change only `vector`, not the other options. A single build can check functionality but cannot establish a speedup. Use the [matching Rust CLI](CLI.md) for new diagnostics and capture support. Do not start a second companion.

## 1. Check input first

- [ ] Run `shuniu devices`. Use the one matching opaque ID in place of `ID` below, not the USB serial. Stop on ambiguity.
- [ ] Run `shuniu status --device ID`. Both halves must be `connected` and `subscribed`. Type harmless text with both hands, including Shift on one half and a letter on the other. Release Shift and type again. Repeat status: both `presses` counters must increase.
- [ ] Reconnect USB, wait for both subscriptions, then repeat the typing and counter checks. Both sides should be `remembered`. Run `shuniu metadata --device ID`: expect `malformed=0` and `loaded=2` for just the two halves. Saved Bluetooth hosts can increase `loaded` after reboot.
- [ ] In USB Native Multitouch, test a quick tap, tiny movement, drag, two-finger scroll and lift. Check that the pointer stops. With `probe`, compare immediate movement, a stationary hold, then a slow move after a pause. Lift between trials. After lifting, record `FIRST`, `DELTA`, sample count and the `SAMPLE / MS / DX / DY` rows (or `AT` on older firmware). Note when the ring and desktop pointer move. [How to read the probe](TOUCH.md#measure-the-first-step-without-changing-calibration).

**Open issue:** a small first movement can still feel delayed even after waiting, while later movement is smooth. One earlier trial showed `FIRST 1 0` and `DELTA 5 -26`. The first sample is not the total movement or proof of a fix. Keep calibration unchanged for this comparison.

### 3D Shunya (colour builds)

- [ ] Use **Typing** in landscape, tray closed, Animation on. Hold the pet 750 ms and release. Wait five seconds without capturing the screen; read `shuniu graphics --device ID`. Check `side` = 192 and `spin.fps` is non-null. Record `spin.max_gap_ms` and both spin means, then repeat while typing to look for stalls. In a vector build check `copy_256_bytes.mismatches` = 0. See [the measurement protocol](ORBIT.md#measure-a-real-spin).
- [ ] Short tap for the other coat. Test each paw, the tray, portrait and a swipe reversal, then return to 2D with another hold. Compare key latency and both press counters while turning. A reboot should leave the 2D pet selected.
- [ ] For the unresolved touch jump, record `shuniu touch filters --device ID` and the [relative step table](TOUCH.md#measure-the-first-step-without-changing-calibration) separately. Do not apply a profile.

## 2. Test the five changes

| Check | What to do | What counts as a pass |
| --- | --- | --- |
| Vector staging | Repeat Home → Typing → Touchpad → Home on the two colour builds. Try each rotation, dragging and reversing a swipe, and scrolling Settings slowly. | No torn strips, stale edges or dark partial rows on the **physical display**. Timing improves consistently at comparable pixel counts without missed keys or worse input latency. Otherwise keep `vector` off. |
| USB remote wake | Select USB. Suspend a PC with powered USB and wake permitted. Try one key on each half in separate suspends. Compare with wake denied if available. | Wake only when permitted. A quick tap released before resume need not type. Check a held modifier releases normally. Touch motion and input routed to Bluetooth should not wake the PC. This is not power-on from shutdown. |
| Companion traffic | With one matching companion, check local time and dashboard updates. Run `shuniu screenshot trial.png --device ID` with a **new filename** on a static colour scene. Check the image and compare elapsed times on the same scene. | Correct time, dashboard and complete 480 × 272 capture. Older clients/receivers retain legacy formats. Correct output alone does not prove compression or batching; see [wire formats](ARCHITECTURE.md#trace-a-host-update). |
| Boot keyboard | Cold boot into BIOS/UEFI with USB selected. Use spare input to enter setup if needed. Let both halves connect, try arrows and modifiers, then exit without saving. | Both halves work in setup and in the OS afterward. Recheck media keys, touchpad and companion. UEFI navigation alone does not prove the host requested [boot protocol](USB.md#keyboard-boot-protocol-and-remote-wake). |
| Connected standby | Select [Portable](POWER.md#receiver-power). Wait 60 seconds without input. Try a key, a touch and a 90-second countdown on separate runs. Start the timer before waiting for blanking. | Screen blanks; input stays connected. First touch wakes without activating a control. Timer expiry wakes the display. LCD restoration may take a moment. The 200 ms IRQ watchdog replaces the 16 ms fallback only when quiet; neither interval measures current draw. |

For each graphics run keep brightness, theme, rotation, feeds and USB port fixed. Sample `shuniu performance --device ID` after comparable redraws: note `last_pixels`, `last_us`, `peak_us`, and changes in `transfers` and `gpio_replays`. Compare `shuniu latency-stats --device ID` receiver and USB sample counts, median and p95 in **milliseconds** while typing. These are not end-to-end cursor timings. Avoid polling during a standby test: USB commands signal the panel task.

## 3. Check everyday use

- [ ] **Artwork and menus:** Winter is the initial colour scene. Select Lakeside under **Settings → Pages → Home Scene** and check persistence. Check the transparent header, clock contrast, press feedback, quick back navigation and interrupted swipes. Restore the preferred scene.
- [ ] **Bluetooth:** follow [Connections](CONNECTIONS.md) with an authorized host. Verify keyboard first, then Native and Mouse. Test badge tap and Nav + Mute on the default Lily58, hold for Connections, double-tap for brightness, and local names after reconnect. Confirm exclusive delivery in blank documents and no stuck keys on handoff. USB remains the companion link.
- [ ] **Power bank:** after a power-only start, Auto should select Portable after five seconds without USB data. Reconnect the saved Bluetooth slot and explicitly choose **Use keyboard**. Check both halves, the pad and bank power through a long blank period. Reconnect USB data and check Auto returns to Desktop. Restore the original power settings.
- [ ] **Clock:** after a sync, keep power connected and let the feed lapse for 75 seconds. Expect **ESTIMATED** and continued time. Re-sync to clear it. A restart needs a fresh sync; the board has no independent backup supply for the clock. See [clock behavior](COMPANION.md#without-the-companion) and [scheduled brightness](PERFORMANCE.md#build-options).

## Stop and recover

If typing goes to the wrong host, release keys, stop typing and select USB. If input is unreliable, use the spare keyboard. For a missing half, check power, subscriptions and [troubleshooting](TROUBLESHOOTING.md) before considering any reflash. Do not clear bonds. A failed trial is not authorization to write another image. For rollback use only the verified image for this board, with fresh approval and the [recovery procedure](SETUP.md#verify-and-recover). Removing a flag affects the next build, not the running receiver.

### Private run notes

```text
Date / board revision / OS / USB wake policy:
Source + local changes / layout / options / image SHA-256 / CLI revision:
Both halves before and after reconnect / remembered / loaded / malformed:
Native first step (FIRST, DELTA, N) / ring / pointer:
Changed samples (SAMPLE / MS / DX / DY; AT on old firmware):
Pixels / last and peak µs / transfer and replay deltas / RX and USB p95 ms:
Wake left and right / UEFI / dashboard and capture / timer wake:
Bluetooth keyboard and pad / power bank / settings restored:
Failures, skipped checks and steps to reproduce:
```
