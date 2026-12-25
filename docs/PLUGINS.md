# Shuniu cards v1

### Send a card with the native companion

1. Enable **Plugin cards** in the [Rust application](../host/README.md). Alternatively, run `shuniu serve --device ID --cards` with your receiver ID.
2. From the same user account, run `shuniu card todos "TODO: PRINT CASE" --ttl 120`.
3. Check the Home page during the next card interval.
4. To show the number of open tasks from a Markdown file, run `shuniu todos tasks.md`.
5. To remove the card, run `shuniu card todos ''`.

### Python alternative

Use firmware with card support. Start the [Linux companion](COMPANION.md) or enable **Plugin cards** in the [desktop application](DESKTOP.md). Use the same user account for the commands below. The Python helpers use the same v1 endpoints.

```sh
python3 shuniu_cards.py todos 'TODO: PRINT CASE' --ttl 120
python3 shuniu_cards.py todos ''  # clear
python3 examples/todos.py tasks.md
```

The [standalone example](../examples/todos.py) counts unchecked Markdown list items once. Run it on save or every minute. Only the count is shared. There is no plugin installation, Python package dependency, network listener or direct USB access. Plugins are separate programs; run only programs you trust.

## Stable boundary

Send one UTF-8 JSON object, maximum 512 bytes. Keep `local_ipc.py` beside `shuniu_cards.py`; on Windows use `py -3.12` instead of `python3`. The helpers select the local transport:

- Linux: `AF_UNIX` datagram to abstract `\0shuniu-cards-<uid>` (leading NUL, decimal UID, no trailing NUL). The companion checks sender UID.
- macOS: `AF_UNIX` datagram to `~/.shuniu/shuniu-cards` in a private directory (0700).
- Windows: one line per user-only named pipe connection, append LF after the JSON. Use `shuniu_cards.ADDRESS` for the path (`\\.\pipe\shuniu-cards-` plus the first 20 lowercase hex digits of SHA-256 of the UTF-8 casefolded home path).

Example:

```json
{"v":1,"id":"todos","text":"TODO: 3 OPEN","ttl":90}
```

- `v` integer 1. Within v1, new fields must remain optional. Receivers ignore unknown fields. Breaking changes require a new version alongside v1. Target this protocol, not the internal HID packets or companion classes.
- `id` is 1–24 lowercase ASCII letters, digits, underscores or hyphens. Reusing an ID replaces its card. Any process of this user can update or clear it.
- `text` is 1–20 ASCII letters, digits, spaces or `.:%+-`, with at least one non-space. Letters display uppercase. Empty string clears the ID. This is visible on the device and in screenshots; never send secrets.
- `ttl` optional integer seconds, 10–3600, default 60. Refresh before expiry. Up to eight IDs in memory. Allow at least 16 seconds per active ID for a full rotation. At the default 60-second TTL, a burst of eight cards can expire before all appear. Use `--ttl 150` for such a burst and refresh long-lived cards before expiry. Restarting the companion clears all cards.

Delivery is best effort, no acknowledgement. Invalid messages, unknown versions and overflow are dropped. Handle offline errors and republish periodically. Home alternates cards and regular status every eight seconds; Herdr WAIT takes priority. The companion samples approximately every two seconds. If it stops, the receiver clears stale text within nine seconds of the last report. No cards means the ordinary footer, with no reserved space.

### Now Playing (Linux)

**Native:** enable Plugin cards and Now Playing in the Rust tray, or run
`shuniu serve --device ID --wait-device --cards --now-playing`. This is opt-in.
Titles and artists are visible on the receiver and in screenshots. Local MPRIS
queries run outside the USB loop. No Python or browser extension is required;
site-specific badges depend on the metadata supplied by the player.

**Alternative:** run `python3 examples/now_playing.py` alongside the companion with cards enabled, **instead of** the native reader.
Requires `dbus-python` and a user session with MPRIS. Add `--player spotify` to
restrict the source; otherwise browser playback (including videos) is eligible.
One playing source is selected at a time. When available, Plasma browser integration
provides the site name; otherwise the badge identifies the player. No URLs are sent.
The reserved `now-playing` ID supports `SOURCE:line` (1–9 alphanumerics/spaces,
then 1–34 normal card characters). This requires the updated companion and
receiver (`C` report version 2); other IDs keep the v1 limit. Long titles and
artists wrap onto additional cards, changing every five seconds. Portrait uses
a smaller font for longer lines.
The existing Home footer rotation and agent waiting priority still apply.
Titles use the device's limited ASCII alphabet. Pausing all players clears the
card. Ctrl+C removes it; an abrupt exit leaves a 12-second expiry. This example
doesn't write media history or send playback controls.
