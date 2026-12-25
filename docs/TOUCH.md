# Precision touchpad (experimental)

[CLI quick start](CLI.md) · [Restore factory settings](#restore-the-factory-configuration)

The receiver reads the controller at boot. Neither boot nor the companion changes it. Only the tested GT911 product and stock calibration fingerprint are eligible. Unknown configurations and older firmware cannot use the write path. These settings persist on the controller, not in ZMK. They affect the whole touchscreen. Use stable USB power and keep another input device available.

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

## Restore the factory configuration

1. Get approval to restore the configuration.
2. Remove all fingers from the display.
3. Run `shuniu touch factory --device ID --confirm-touch`.
4. Reconnect the receiver.
5. Run `shuniu touch status --device ID`.
6. Check the factory values again.

Do not automate repeated writes. A dry run checks only the syntax.

All changes require a matching factory backup in the CLI. The receiver accepts preset numbers only, checks the current table and contact state, verifies readback and attempts the prior profile once on failure. A failed recovery disables changes until restart. If a command times out, check status first. On missing backup, unknown calibration or unreadable status, stop; don't substitute another board's backup. A generation counter rejects stale requests; it is not authentication. Restrict hidraw permissions to trusted users.
