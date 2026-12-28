# Linux host companion

Use **one companion per desktop user**. Choose the [native Rust tray](../host/README.md#optional-desktop-app), a [foreground process](#try-it-in-a-terminal) or the [login service](#native-linux-login-service), not all three. One-shot [CLI commands](CLI.md) work without a daemon.

Typing and touchpad gestures work without a companion. The local clock, date, system metrics and agent states need a host feed.

With matching firmware, a dashboard update also carries the local clock. If the receiver does not acknowledge the clock extension, the companion sends the original separate time update. No extra flag or service is required. See [USB transport](ARCHITECTURE.md#trace-a-host-update).

## Without the companion

Before the first time sync, Home shows receiver uptime (hours:minutes, plus completed days), keyboard link readiness and WPM. Ambient mode shows labelled uptime and both batteries. Swipe between Home, Layers, Typing and Touchpad. Settings and page indicators follow the available pages; hiding a page is still remembered.

Agents and System return with the next dashboard packet. After nine seconds without one, those pages disappear; if you were viewing either, Shuniu returns to Home. The clock is independent: a time-only update works without enabling extra pages. After 75 seconds without a time update, Home and the ambient clock replace the date or label with **ESTIMATED** and continue from the last local time while powered. The small clock beside a timer dims instead. The host supplies whole minutes, so the estimate can start nearly a minute behind and drift; it cannot track daylight-saving or timezone changes until the next sync. Restarting returns to uptime until a new sync. See [performance trials](PERFORMANCE.md) for optional overnight dimming.

## Countdown notifications

[Timer and Pomodoro](CLI.md#timer-and-pomodoro) run on the receiver without the companion. With **Settings → Timer → Options → Desktop** enabled (default), a connected Linux or macOS companion can send one **Timer finished** desktop notification. This is best effort: the companion must read the event within ten seconds of expiry and the OS must allow notifications. No agent or usage flags are needed. Pomodoro transitions do not send notifications.

## Try it in a terminal

1. Build the [native CLI](../host/README.md#build-from-source).
2. As the desktop user, run `shuniu devices`.
3. Replace `ID` with the exact receiver ID.
4. Run the command below:

```bash
shuniu serve --device ID
```

5. Make sure that the clock changes.
6. Press Ctrl+C to stop the companion.

The options `--herdr`, `--agents`, `--usage`, `--cards` and `--now-playing` enable separate integrations.

## Native Linux login service

**CAUTION:** Do not replace an existing program or service file without a backup.

1. Complete the [terminal test](#try-it-in-a-terminal).
2. Check for an existing executable and service file.
3. Keep a copy of the previous configuration.
4. For a new installation, run `install -Dm755 target/release/shuniu ~/.local/bin/shuniu` from `host/`.
5. Create `~/.config/systemd/user/shuniu.service` from the example below.
6. Replace `ID` with the exact receiver ID.
7. Remove the options for integrations that you do not need.

```ini
[Unit]
Description=Shuniu native receiver companion
After=graphical-session-pre.target
[Service]
ExecStart=%h/.local/bin/shuniu serve --device ID --wait-device --agents --herdr --cards --now-playing
Restart=on-failure
RestartSec=5
[Install]
WantedBy=default.target
```

### Start and check the service

1. Disable automatic startup for the previous companion.
2. Stop the previous companion.
3. Run `systemctl --user daemon-reload`.
4. Run `systemctl --user enable --now shuniu.service`.
5. Run `systemctl --user is-active shuniu.service`.
6. Make sure that the result is `active`.
7. Run `shuniu metadata` twice, several seconds apart.
8. Make sure that `agent_stamp` increases.

To restore the previous companion, first run `systemctl --user disable --now shuniu.service`. Then restore the previous configuration. You do not need to change the receiver firmware.

## Plan limits on Agents (page two)

![Simulated page two with three-hour and weekly Claude limits and weekly-only Codex](previews/agent-usage.png)

Choose **Herdr**, **Claude** and **Codex** independently in the desktop app.
On the receiver, **Settings → Status → Agents** saves three switches without
changing the companion's configuration. A switch marked **HOST OFF** must be
enabled on the host first. Only the agents enabled at both ends appear on
page two. Turning off Codex stops new Codex polls. Turning off Claude ignores
its incoming readings; it does not edit your Claude Code settings. Herdr is
an independent aggregate across its sessions, not a sum of the visible tiles.

For the CLI, omit `--herdr` to turn off Herdr and use `--no-codex` or
`--no-claude` to exclude an agent from both activity and usage. Examples:

```bash
# Claude only
shuniu serve --device ID --agents --usage --no-codex
# Codex only
shuniu serve --device ID --agents --usage --no-claude
```

Enable **Plan limits** in the tray, or add `--usage` to
your existing `shuniu serve` command. No third-party usage utility is required.
Do not start a second companion. This option is independent of `--agents`
(activity) and `--cards` (Home). Both the host and receiver must support plan
limits; older versions still show activity only.

Read each row as **window · percent left · time to reset**. The most depleted
window comes first. Weekly-only plans show just `7D`; there's no assumed 5H
slot. The tick marks how much would remain at a steady pace. Amber means 10%
or less left, or more than 15 percentage points behind that budget. `--` means
unknown reset time. Expired windows disappear. Missing or ten-minute-old
updates show **NO QUOTA DATA**, not a full bar. Spending, reviews and
model-specific quotas are not included.

**RESETS** on the Codex tile is the number of banked, manually redeemable
resets, not the countdown for a quota window. The badge appears only when at
least one reset is available. Zero, missing and ten-minute-old counts are hidden.
`RESETS 99+` means more than 99. Shuniu reads `rateLimitResetCredits.availableCount` on the
same `account/rateLimits/read` poll with `excludeResetCreditDetails: true`.
It never redeems a reset. Claude Code's status line supplies scheduled reset
timestamps but no banked count, so its tile has no badge.

**Quick view toggle:** With plan limits enabled and Claude or Codex visible,
hold any agent tile (including Herdr) for at least 0.6 seconds and release to
hide usage across page two. Hold again to restore it. This works in all refresh
modes, does not request a refresh or change polling, and resets on reboot.

### Refresh mode

With the companion connected and plan limits enabled, open **Settings → Status
→ Agents → Codex Refresh** on the receiver. Tap to cycle through these saved modes:

- **Auto + Tap** (default): poll every five minutes and allow a tap on either
  quota tile on page two to request a refresh.
- **Tap Only**: no startup or scheduled poll. Tap a quota tile to fetch.
- **Auto Only**: poll every five minutes and ignore taps.

The companion reads the saved mode before polling. It ignores taps during a
request and for ten seconds after a request starts. The mode controls Codex only.
Native Claude updates always come from
Claude Code's status line; a tap cannot request a new Claude response.

### Native sources (`--usage`)

- **Codex**: have a signed-in `codex` executable on the companion's PATH.
  On each poll Shuniu runs `codex app-server` and requests
  `account/rateLimits/read` for the CLI's current account. Only windows with
  an explicit duration are shown. No conversation or model request is started.
  If unavailable, check the CLI version, account plan and service PATH.
- **Claude Code**: connect the [status line](https://code.claude.com/docs/en/statusline)
  once. Claude sends the available windows after its first API response on
  supported plans. No Claude binary is launched by the companion. An idle
  status line may need another update before limits reappear. If several
  sessions report, the most recent quota snapshot wins; they aren't summed.

For Claude Code on Linux/macOS **without an existing status line**, merge
this key into your Claude settings. Replace the executable path. The redirect
keeps the CLI's JSON delivery receipt out of the terminal status line.

```json
{
  "statusLine": {
    "type": "command",
    "command": "/absolute/path/to/shuniu claude-usage >/dev/null"
  }
}
```

**Already have a status line?** Keep it. In a Bash wrapper, feed the same
stdin to both commands and keep only the original command's output:

```bash
#!/usr/bin/env bash
tee >(/absolute/path/to/shuniu claude-usage >/dev/null) | /absolute/path/to/existing-statusline
```

Use the wrapper as the status-line command. `shuniu claude-usage` filters
stdin locally and sends only percentages and reset times over the same-user
hooks endpoint. No raw input is logged or saved. The companion must be
running with hooks available. Delivery is best effort. To undo, restore your
original status-line command and turn off plan limits. Shuniu never edits
agent settings or reads login files.

## Herdr, Claude and Codex

- **Herdr:** With `--herdr`, the companion queries `herdr agent list` and, when available, `herdr-core ls --json` plus bounded status lookups. No hooks are required for supported agent sessions. Both sources are combined, so duplicate reporting is possible. Check `command -v herdr herdr-core` in the relevant environment. Avoid posting raw session output.
- **Standalone Claude / Codex:** with `--agents` but without hooks the companion looks for same-user `claude` and `codex` processes and recent CPU use. OPEN or CPU activity is not a completion signal. A wrapper with a different process name may be invisible.
- **Explicit status:** configure your installed client's supported lifecycle hooks to invoke `shuniu event` with the absolute path to the executable and `--agents` enabled on the companion, matching the examples below. These are endpoint tests, not automatic hook installation. Map start → `working`, permission/input wait → `blocked`, completion → `done`, exit → `off`. Do not send prompt data. Avoid reporting the same session through both Herdr and hooks.

```bash
shuniu event claude working demo
shuniu event claude blocked demo
shuniu event claude done demo
shuniu event claude off demo
shuniu event codex working demo
shuniu event codex off demo
```

Run **one line at a time** and wait for a refresh. Use a stable slot per session (1–24 letters, digits, underscores or hyphens). `idle` is also accepted. `done` expires after 60 seconds; other live states expire after 15 minutes without refresh. `off` removes a slot immediately except when the same poll receives `done` then `off`; completion remains visible for six seconds. Check `delivery` for `offline`; events are not queued for later. Hook events affect the matching Claude/Codex card, not Herdr's total.

The local socket checks the sender UID. USB receives aggregate counts, process-state flags, clock and CPU/RAM/GPU percentages, not terminal titles or transcripts. GPU load uses optional `nvidia-smi`; an unavailable reading does not prevent other stats.

## Live BLE timing trial

Manual timing overrides are unavailable in Adaptive mode. With firmware supporting this command, run `shuniu latency eco --device ID` to request peripheral latency 60, or `shuniu latency normal --device ID` for 30. Wait 10–20 seconds and check `shuniu metadata --device ID` for **both** negotiated links. A request is not confirmation. The choice lasts until receiver reboot; no daemon is needed. The receiver requests a 7.5 ms interval in either mode, allowing up to 457.5 ms versus 232.5 ms between idle events. Actual current savings depend on controller behavior and workload. This does not enable ZMK deep sleep on the halves or change the display timeout.

## Stats for Nerds

Tap **Settings → Status → Stats for Nerds**, or run `shuniu menu links --device ID`. Swipe left through Links, Timing, Input timing, Receiver, Bluetooth and Storage. Back returns to Status. The views work without the companion. Numbers update once a second from existing counters; radio samples may be up to five seconds old.

- **Links:** left/right subscription, RSSI, optional millivolts, negotiated interval and latency, maximum idle spacing, notification and press counts, and whether a bond was known at connection time. An amber latency differs from the requested value. A dash means unavailable. Idle spacing is a protocol limit, not measured current draw.
- **Receiver:** uptime, USB and touchpad status, telemetry ages, pixels and microseconds for the last display transfer and total batches. The stats screen itself contributes to these counters.
- **Bluetooth:** requested latency, startup, scan and connection diagnostics and subscription results. Error codes can reflect earlier attempts, not the current link.
- **Storage:** bond counts, malformed records, retry counts and settings results. No keys, Bluetooth addresses or input history are displayed.

## Battery history

Tap **Settings → Battery** or open directly with `shuniu menu battery --device ID`. Mint is left, amber is right. The chart spans approximately 48 powered hours at 30-minute resolution. Gaps indicate missing samples or reboot, not known time off. History and learned discharge rates checkpoint about every three powered hours when idle; recent unsaved history can be lost when unplugged.

Each side learns separately for negotiated BLE Skip 30 and 60. Skip 120 contributes to the chart but has no calibrated ETA. A usable segment needs at least six connected hours and a confirmed drop of five percentage points. ETA extrapolates observed drain under similar usage; it is not a fuel gauge. `RISING` means a possible charge, not confirmation of charger state. `TRACKED` counts the continuous observation window, `ACTIVE` counts minutes with keypresses, and `DAY USE` is estimated percentage points per day. Changing timing, losing a link or rebooting starts a new window. The halves can stop reporting when idle, so the latest percentage can lag. No key identities or wall-clock timestamps are stored.

## Living Hearth and optional cards

Home follows the computer's local clock: dawn at 06:00, day at 08:00, sunset at 17:00 and night at 20:00. These are fixed hours, not location-based. Without a clock the cabin stays in its night scene. Turning off Animation stops the chimney drift, not the hourly changes.

[Cards v1](PLUGINS.md) lets other local programs send short display text over a separate socket. That optional text also travels over USB. See the [todo example](../examples/todos.py).
