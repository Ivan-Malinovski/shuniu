# Use an existing ZMK keymap

A layout profile selects a keymap at build time. It does not set BLE addresses or change the halves. Only Lily58 has had hardware tests. Check [peripheral compatibility](MIGRATION.md#other-zmk-split-keyboards) first.

## Try the Corne example

Install the [build dependencies](SETUP.md#build-without-hardware). From the repository root, run:

```bash
bash tools/smoke.sh examples/layouts/corne42.json
```

This test uses temporary addresses. Do not flash the test image.

## Use your own file

1. Save a file named `profiles/layout.json`. For example:

   ```json
   {"layout":"corne42", "keymap":"/path/to/zmk-config/config/corne.keymap"}
   ```

2. Replace the path with your file path. Relative paths start at the JSON file. Keep local includes beside the keymap.
3. Select a layout from the table. Check the position order on both halves. Equal key counts do not guarantee equal order.
4. Run `bash tools/smoke.sh profiles/layout.json`. Check the reported position and layer counts.
5. Follow [Setup](SETUP.md#private-test-receiver). Use `bash central.sh profiles/layout.json` instead of `bash central.sh` for each receiver build.

Without an argument, `central.sh` selects the original Lily58 configuration. It does not remember the last profile.

| Layout | Keys per side, by row |
| --- | --- |
| `lily58` | 6, 6, 6, 7, 4 |
| `corne42` | 6, 6, 6, 3 |
| `corne36` | 5, 5, 5, 3 |
| `ferris34` | 5, 5, 5, 2 |
| `sofle60` | 6, 6, 6, 7, 5 |

For other layouts, replace the name with row counts: `"layout":[6,6,6,[3,2]]`. Each row lists left keys first, then right keys. The last row in this example has three left keys and two right keys. The profile does not reorder bindings.

## Optional timer key

In the keymap used to build the **receiver**, replace one existing binding with `&shuniu_timer` (no arguments). Each press starts the last timer, pauses the current phase or resumes it, just like holding the [Home clock](CLI.md#timer-and-pomodoro). The binding is defined by the Shuniu receiver overlay, not stock ZMK. Keep it out of builds for the halves. No default key is reassigned.

## Check the result

- Use 1–32 enabled layers. Each layer must have one binding per position, up to 128. Use `&none` for gaps.
- For encoder bindings, add `"encoders":1` or `"encoders":2`. The optional `"triggers"` value defaults to 40. Check the [Lily58 example](../examples/layouts/lily58.json).
- The build uses ZMK to resolve includes and macros. It does not import your shield, modules or Kconfig. Missing behaviors and hardware references can require edits.
- Check every key and layer on hardware. Check the indicated side on the Typing page. Shunya uses an approximate drawing. Gamer detection recognizes common left-side base bindings, not all custom behaviors.
