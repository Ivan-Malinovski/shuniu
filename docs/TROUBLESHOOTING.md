# Troubleshooting Shuniu

Start with the least disruptive test. Do not clear settings, erase flash or replace a half's firmware to diagnose a missing clock.

## Acceptance checks

With the [Rust CLI](../host/README.md), run `shuniu devices`, then `shuniu status --device ID` and `shuniu metadata --device ID` with the matching ID. In `status`, check `connected`, `subscribed`, `presses` and `remembered` under both `left` and `right`. In `metadata`, check `loaded` and `malformed`. The native CLI returns JSON; the labels below are for the Python tools.

For the Python equivalents, use a normal desktop terminal with the [USB environment](SETUP.md#private-test-receiver) set. Do not use the test USB identity on distributed devices.

```bash
python3 -B receiver_usb.py keyboard
python3 -B panelctl.py status
python3 -B panelctl.py metadata
```

1. Check `links`. A value of `3` indicates two connections. `1` indicates left only, `2` right only and `0` no connections.
2. Wait for `subL=1` and `subR=1`. A connection alone does not confirm a key subscription.
3. Open an empty document in a text editor.
4. Type several letters with each half separately.
5. Run `python3 -B panelctl.py status` again.
6. Make sure that `pressesL` and `pressesR` increased. The `framesL/R` counters alone do not prove key delivery.
7. Test Shift across both halves.
8. Check the layer keys and key releases.
9. Exit the touchpad.
10. Disconnect and reconnect the receiver.
11. Wait for both subscriptions.
12. Check for `rememberedL=1` and `rememberedR=1` in `status`.
13. Check for `loaded=2` and `malformed=0` in `metadata` for a two-bond installation.
14. Repeat the checks after a cold start.

**NOTE:** The remembered flags show the bond state before connection. Initial pairing does not prove that the bonds persist.

## Symptoms

| Symptom | First checks |
| --- | --- |
| Display reboots or only powers on | Try a known-good data cable, direct USB port, stable power and the board's native USB connector. Check model and pinout. A backlight alone does not establish a data link. |
| Watcher waits indefinitely | It times out after five minutes. Confirm USB environment, start the watcher first, then hold BOOT, tap RESET and release BOOT. `python3 -B receiver_usb.py boot-port` should find exactly one matching ROM device. A normal running keyboard is not in ROM mode. |
| Expected one matching S3 / receiver not ready | Check board serial, authorized application VID/PID and firmware product name. ESP ROM uses a different identity. Disconnect duplicate test devices. Do not broaden matching or guess a tty. |
| Permission denied | Review `python3 -B usb_identity.py --rules` locally, check active-seat access and reconnect after approved rule installation. Avoid global device permissions. |
| Keyboard works, no clock or feed | USB input and hidraw access are separate. Check `panelctl.py metadata` and [the companion](COMPANION.md). A working keyboard already proves a data connection. Check the service's environment, not just the shell. |
| Precision settings unavailable | Run `shuniu touch status --device ID`. Check `recognized`, `profiles_supported` and `backup_verified` against the [precision guide](CLI.md#precision-touchpad-rust-only-experimental). Do not force a write or use another device’s backup. |
| Address already in use | Another companion may own the per-user socket, including an older prototype service. Choose one instance; do not kill unrelated processes. |
| Herdr idle despite active work | Check executable PATH and the reported session state. Process fallback is only for Claude/Codex. Hook events do not increment the Herdr card. |
| One half absent or cycling | Verify power, antenna setup and proximity; disconnect the old central. Check the correct static address, role and original bond plan. Try one normal reset of the missing half, not a settings reset. |
| Both links up but no input | Inspect subscriptions, then counters. A missing subscription calls for checking peripheral service compatibility. Advancing counters with wrong keys suggests the keymap or position transform. See [Migration](MIGRATION.md). |
| Settings lost on power cycle | Record `loaded`, `malformed`, `store_rc` and `load_rc`. Check the flash layout against the intended firmware. Stop before changing partitions or erasing storage. |
| No touchpad gestures | Open Touchpad with a three-finger tap. Check whether Linux identifies a touchpad versus a mouse (`libinput list-devices` if installed). Hold the pad's header outside EXIT for at least 600 ms to switch modes. Check desktop gesture settings. Tap EXIT to return. |
| Screen looks rotated | Select **Settings → Display → Rotation**. Enable the necessary angles. Select **Rotate to**. `python3 -B panelctl.py rotate 0 --preview` is temporary. Screenshots use the physical panel orientation. |

## If the issue persists

Record the source revision, board revision, operating system, whether this is a cold start, subscription flags and counter changes. Redact serials, addresses and local paths. Never attach profiles, agent output, personal screenshots or firmware backups. Follow [recovery guidance](SETUP.md#verify-and-recover); a failed flash or identity mismatch is a reason to stop, not to disable a check.
