# Shuniu CLI

[Build the Rust CLI](../host/README.md#linux-cli-and-foreground-service) · [Troubleshooting](TROUBLESHOOTING.md) · [For scripts and agents](AUTOMATION.md)

## Check your keyboard

```sh
shuniu devices
```

Find your receiver’s `id` in the output. Replace `ID` below with that value, **not the USB serial number**.

```sh
shuniu status --device ID
```

Look for `connected: true` and `subscribed: true` on **both** sides. Type a few letters with each hand. Run the command again and check that both `presses` counters increased.

## Everyday controls

| I want to… | Run |
| --- | --- |
| Open the touchpad | `shuniu page touchpad --device ID` |
| Return Home | `shuniu page home --device ID` |
| See battery history | `shuniu menu battery --device ID` |
| Hide the media tray | `shuniu buttons hide --device ID` |
| Try a rotation | `shuniu rotate 270 --device ID` |
| Keep that rotation | `shuniu rotate 270 --save --device ID` |
| Read [UI worker and slide results](PERFORMANCE.md#second-core-limit) and [3D turn and staging measurements](ORBIT.md#measure-a-real-spin) | `shuniu graphics --device ID` |
| Compare [first motion and restart](TOUCH.md#compare-initial-motion-with-a-restart) | `shuniu pad-compare --device ID` |
| Read [native touch-to-USB timing](TOUCH.md#measure-native-usb-report-delay) | `shuniu pad-stats --device ID` |
| Inspect [GT911 motion filters](TOUCH.md#measure-the-first-step-without-changing-calibration) without calibration | `shuniu touch filters --device ID` |
| Capture the display | `shuniu screenshot desk.png --device ID` |

Use a new filename for each screenshot. These commands do not need the desktop app.

With the [colour trial](PERFORMANCE.md#colour-trial) and an updated CLI, a screenshot captures the last composed native 480 × 272 RGB565 frame. It can take several seconds to read. This does not verify physical panel output. The updated CLI requests lossless runs and accepts raw RGB565 and older palette captures. A client with raw RGB565 support can still capture the colour scene; palette-only clients see an indexed approximation. No extra flags are needed. See [transport details](ARCHITECTURE.md#trace-a-host-update).

**Try a control without a receiver:** `shuniu page touchpad --dry-run`.

## Timer and Pomodoro

Tap the **Home clock** (or uptime) to open the timer. Choose **Timer** or **Pomodoro**, then **Start**. Tap the countdown to pause, resume, skip a Pomodoro phase or cancel. **Back** or a right swipe leaves the timer running. Hold the Home clock for 0.6 seconds to start the last timer, pause it or resume it. The initial shortcut is a 25-minute countdown.

- **Countdown:** tap the seconds digits to adjust seconds, or tap minutes to switch back. The underline marks the selected pair (minutes by default). **−** and **+** adjust that pair by one; hold to accelerate. Seconds wrap between 00 and 59 without changing minutes. You can start or save any duration from `00:01` to `99:59`.
- **Presets:** tap **Presets** in landscape; portrait shows the five presets inline. Tap a preset to select it, or hold a slot for 0.75 seconds to save the displayed duration there, including seconds.
- **Pomodoro:** the defaults are 25 minutes of focus, 5 minutes of rest and a 15-minute long break after every fourth focus session. Breaks start automatically; the next focus session waits for **Start**. Transitions are silent. Change the durations and number of rounds (1–8) in **Settings → Timer**.
- **Settings → Timer → Options:** change automatic starts for breaks and focus independently. **Idle Timer** keeps the countdown visible on the dimmed ambient display while running, if ambient display is enabled. **Mute Agents** hides the receiver's agent alert strip during running focus sessions. **Desktop** enables an optional [countdown notification](COMPANION.md#countdown-notifications).

The receiver runs one timer using elapsed time, independent of the computer clock. Presets and settings survive a restart; the running timer and last-start shortcut do not.

**When a countdown finishes**, the receiver wakes and shows a wobbling pixel alarm clock, confetti and an adjustable extension. The amber counter shows time since expiry (`+MM:SS`, then `+H:MM:SS` after an hour), even when dimmed or with animation off. Tap **−** or **+** to change the extra time without starting it. Each finish defaults to **+5 MIN**. Adjust in whole minutes up to 99, or go below one minute for 45, 30 or 15 seconds. Tap the amount to start that countdown, or **Dismiss** to clear the screen. The screen dims after 30 seconds without activity but waits for acknowledgment. A CLI or keyboard start also clears it. Status stays `done` after dismissal until cancellation, another start or a restart.

- Turn off **Settings → Timer → Options → Full Screen** for a subtle ten-second amber strip and `00:00` on Home instead.
- Turn off **Settings → Display → Animation** for a still clock without the bounce, falling confetti or glints. Neither finish style interrupts Pomodoro transitions.

### Control from a script

Use a matching CLI and receiver firmware. No background service is required. Replace `ID` with the ID from `shuniu devices`. These are individual examples, not a sequence:

```sh
shuniu timer start 15m --device ID
shuniu pomodoro start --device ID
shuniu timer status --device ID
shuniu timer pause --device ID
shuniu timer resume --device ID
shuniu timer skip --device ID       # Pomodoro only
shuniu timer cancel --device ID
shuniu timer toggle --device ID     # same as holding the Home clock
```

Use a single whole duration: `1s`–`5999s`, `1m`–`99m` or `1h`. For an offline check, try `shuniu timer start 15m --dry-run`. Both modes share the same controls. Cancel an active, paused or waiting timer before starting a replacement. A `waiting` phase needs `resume`, not a new start.

The JSON reply includes `phase`, `state`, `round`, `remaining_seconds` and `duration_seconds`. If a command loses its reply, check status before retrying, especially for `skip` or `toggle`.

For a dedicated keyboard key, see [Optional timer key](LAYOUTS.md#optional-timer-key).

## More options

- [Desktop and agent status](COMPANION.md) · [Send a plugin card](PLUGINS.md)
- [Input timing](POWER.md#input-timing-experimental) · [Power, sleep and BLE timing](POWER.md) · [Touchpad calibration](TOUCH.md)
- `shuniu schema` lists commands and values. `shuniu --help` explains the flags.
