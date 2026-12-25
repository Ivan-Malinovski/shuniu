# Linux host companion

Use **one companion per desktop user**. Choose the [native Rust tray](../host/README.md#optional-desktop-app), a [foreground process](#try-it-in-a-terminal) or the [login service](#native-linux-login-service), not all three. The [Python desktop](DESKTOP.md) is a reference implementation. One-shot [CLI commands](CLI.md) work without a daemon.

Typing and touchpad gestures work without a companion. The local clock, date, system metrics and agent states need a host feed.

## Without the companion

Home shows receiver uptime (hours:minutes, plus completed days), keyboard link readiness and WPM. Ambient mode shows labelled uptime and both batteries. Swipe between Home, Layers, Typing and Touchpad. Settings and page indicators follow the available pages; hiding a page is still remembered.

Agents and System return with the next dashboard packet. After nine seconds without one, those pages disappear; if you were viewing either, Shuniu returns to Home. The clock is independent: a time-only update works without enabling extra pages, and expires after 75 seconds.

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

The options `--herdr`, `--agents`, `--cards` and `--now-playing` enable separate integrations.

For the Python alternative, set the [USB variables](SETUP.md#private-test-receiver). Run `python3 -B assistants.py` from the repository root directory instead of the native service.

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

These Python commands require the [USB environment](SETUP.md#private-test-receiver). Manual timing overrides are unavailable in Adaptive mode. With firmware supporting this command, run `python3 -B panelctl.py eco` to request peripheral latency 60, or `python3 -B panelctl.py normal` for 30. Wait 10–20 seconds and check `python3 -B panelctl.py metadata` for **both** negotiated links. A request is not confirmation. The choice lasts until receiver reboot; no daemon is needed. The receiver requests a 7.5 ms interval in either mode, allowing up to 457.5 ms versus 232.5 ms between idle events. Actual current savings depend on controller behavior and workload. This does not enable ZMK deep sleep on the halves or change the display timeout.

## Stats for Nerds

Tap **Settings → Status → Stats for Nerds**, or run `python3 -B panelctl.py stats`. Swipe left through Links, Timing, Receiver, Bluetooth and Storage. Back returns to Status. The views work without the companion. Numbers update once a second from existing counters; radio samples may be up to five seconds old.

- **Links:** left/right subscription, RSSI, optional millivolts, negotiated interval and latency, maximum idle spacing, notification and press counts, and whether a bond was known at connection time. An amber latency differs from the requested value. A dash means unavailable. Idle spacing is a protocol limit, not measured current draw.
- **Receiver:** uptime, USB and touchpad status, telemetry ages, pixels and microseconds for the last display transfer and total batches. The stats screen itself contributes to these counters.
- **Bluetooth:** requested latency, startup, scan and connection diagnostics and subscription results. Error codes can reflect earlier attempts, not the current link.
- **Storage:** bond counts, malformed records, retry counts and settings results. No keys, Bluetooth addresses or input history are displayed.

## Battery history

Tap **Settings → Battery** or open directly with `python3 -B panelctl.py battery`. Mint is left, amber is right. The chart spans approximately 48 powered hours at 30-minute resolution. Gaps indicate missing samples or reboot, not known time off. History and learned discharge rates checkpoint about every three powered hours when idle; recent unsaved history can be lost when unplugged.

Each side learns separately for negotiated BLE Skip 30 and 60. Skip 120 contributes to the chart but has no calibrated ETA. A usable segment needs at least six connected hours and a confirmed drop of five percentage points. ETA extrapolates observed drain under similar usage; it is not a fuel gauge. `RISING` means a possible charge, not confirmation of charger state. `TRACKED` counts the continuous observation window, `ACTIVE` counts minutes with keypresses, and `DAY USE` is estimated percentage points per day. Changing timing, losing a link or rebooting starts a new window. The halves can stop reporting when idle, so the latest percentage can lag. No key identities or wall-clock timestamps are stored.

## Living Hearth and optional cards

Home follows the computer's local clock: dawn at 06:00, day at 08:00, sunset at 17:00 and night at 20:00. These are fixed hours, not location-based. Without a clock the cabin stays in its night scene. Turning off Animation stops the chimney drift, not the hourly changes.

[Cards v1](PLUGINS.md) lets other local programs send short display text over a separate socket. That optional text also travels over USB. See the [todo example](../examples/todos.py).
