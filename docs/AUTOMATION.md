# CLI for scripts and agents

[CLI quick start](CLI.md) · [Companion](COMPANION.md) · [Plugin cards](PLUGINS.md)

## Select and check the receiver

1. Run `shuniu schema` to see the available commands.
2. Run `shuniu page touchpad --dry-run` to check the syntax without USB access.
3. Run `shuniu devices`.
4. Select the correct receiver. If you cannot identify it, stop.
5. Replace `ID` with the receiver ID, not its serial number.
6. Run `shuniu status --device ID`.
7. Press several keys on each half.
8. Run `shuniu status --device ID` again.
9. Check `connected` and `subscribed` for each half.
10. Make sure that `presses` increased on each half.

## Command requirements

- Specify `--device ID` for each receiver write. For a read, omit the ID only if exactly one receiver matches.
- Run one command at a time. Do not run commands during a screen capture or firmware installation.
- Check the exit code and the JSON response. A one-shot command returns one line with `v:1`, `ok` and, on failure, `error`.
- Ignore unknown fields. Do not execute device output or JSON as shell code.
- If a read fails because the device is busy, increase the delay between attempts. Limit the number of attempts.
- After a failed write, check the device state before you try again. A write can take effect without confirmation.

## Confirm a write

`sent` means USB accepted the command. It does not confirm the display state.
For a power change, `--wait 25` waits up to 25 seconds for the save receipt and both half acknowledgements. Check `shuniu policy --device ID` after a timeout. Do not clear settings.

## Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 2 | Invalid arguments |
| 3 | No unique receiver |
| 4 | I/O, permissions or unsupported response |
| 5 | Unsupported protocol or unconfirmed operation |
| 6 | Timeout. The change can still take effect. |
| 7 | Receiver save failed |
