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
| Capture the display | `shuniu screenshot desk.png --device ID` |

Use a new filename for each screenshot. These commands do not need the desktop app.

**Try a control without a receiver:** `shuniu page touchpad --dry-run`.

## More options

- [Desktop and agent status](COMPANION.md) · [Send a plugin card](PLUGINS.md)
- [Input timing](POWER.md#input-timing-experimental) · [Power, sleep and BLE timing](POWER.md) · [Touchpad calibration](TOUCH.md)
- `shuniu schema` lists commands and values. `shuniu --help` explains the flags.
