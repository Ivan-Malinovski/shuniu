# Connections: USB and one Bluetooth host (experimental)

Power the Guition from the main computer for wired switching and companion features, or see [power-only USB](#power-only-usb) below. The receiver can use its third BLE link for a phone, tablet or second computer; the other two belong to the keyboard halves. It has four numbered host slots, **one live Bluetooth host at a time**. The Linux companion and management interface stay on USB. This is receiver firmware, not a change to the halves.

## Pair and choose the keyboard destination

1. Open the cog → **Connections**. Tap **Pair new** in an empty slot. On the other device, open Bluetooth settings and choose **Shuniu**. Start only one pairing attempt at a time.
2. Enter all six digits shown by that host, including any leading zeroes, on the **Guition touchscreen**, then tap **OK**. The bars show the digit count only. Use **Del** to correct a digit or Back to cancel. Never share the code. Discovery and setup have a 60-second window; leaving the page cancels an unfinished attempt.
3. Wait for **Use keyboard**. The host must have an authenticated bond and subscribe to keyboard reports. Pairing alone does not move your input. Release held keys, then tap **Use keyboard** in the ready slot. Look for **BT1** through **BT4** in the header.
4. Tap **Use USB** to switch back while keeping the wireless link available. **Disconnect** drops the link, not the bond. To change Bluetooth hosts, disconnect first, then tap **Reconnect** on a saved slot or pair another. Select **Use keyboard** again when ready.

USB is the startup destination. A lost wireless link or keyboard subscription returns output to USB; **check the indicator before continuing to type**. If USB is not ready, reconnect it. USB suspend alone does not select a standby Bluetooth host. Typing is not mirrored.

If setup fails, dismiss the message and check that the intended host supports Bluetooth LE secure keyboard pairing with passkey entry. Reconnect will not replace a saved host. A stale bond, a full store or a host that cannot show a passkey may need investigation. There is no slot deletion action on this page. Do not clear the keyboard bonds or reset the receiver to recover a host slot. A host adds a bond beyond the two normally expected in `shuniu metadata` after restart.

## Power-only USB

The receiver starts looking for both halves after its normal startup delay, even if USB never enumerates. It also retries lost halves independently of USB. A power bank or charger supplies power only; the receiver does not automatically choose a Bluetooth destination.

For a cold start, open **Connections**, tap **Reconnect** for the intended saved host (or pair a new one), then **Use keyboard**. Confirm the BT slot in the header before typing. If the link drops, repeat those steps: with USB offline there is no fallback computer. USB management and companion feeds require a data connection.

Hardware check still required: boot with no USB data host, type with each half, check the pad, and confirm a sleeping half can rejoin. Leave the display off through a normal idle period and check that the bank keeps supplying power; some banks shut down at low load. [Receiver Power](POWER.md#receiver-power) defaults to Auto and applies Portable limits after five seconds without USB data. Half Power controls the halves separately.

## Quick switch and local names

- **Tap the upper-left USB / BT badge** to switch the keyboard and touchpad between USB and the one ready Bluetooth host, keeping both links up. The receiver waits 260 ms after lift to distinguish a double tap. Release other keys first and wait for the badge to change before typing. If the other destination isn't ready, Connections opens instead. The shortcut never starts pairing or cycles through offline slots.
- **Double-tap** for brightness (100%, 55%, 20%). **Hold for 750 ms and release** to open Connections. Rotation is under **Settings → Display → Rotation**. On the touchpad the corner is still **EXIT**.
- **Nav + Mute** on the default Lily58 switches without the tap delay. Hold Nav and press the physical Mute key; pressing Mute alone still mutes. The shortcut is ignored during pairing. For a custom receiver layout, bind `&shuniu_switch` (no arguments) in the receiver keymap only.
- **Tap the pencil** on USB or BT1–BT4 to edit a local name. Enter up to nine characters (A–Z, digits, space and hyphen). **SP** inserts a space and **DEL** removes a character. Tap **Save** to store the name or **Back** to discard changes. Save an empty name to restore the default. The name appears under the active badge and on its Connections card. Names identify local slots, not the computer connected by cable or a Bluetooth identity. They do not change discovery names or bonds.

## Touchpad

The touchpad follows the selected keyboard destination. After selecting **BT1**–**BT4**, open **Settings → Touchpad** and choose **Native** or **Mouse**. You can also hold the top of the pad away from the back button for 600 ms to toggle. Each Bluetooth slot remembers its mode separately from USB. Speed remains shared. Switching hosts cancels the gesture; lift and touch again.

The pad shows the actual route, which can differ from the preferred mode:

- **BT Multitouch**: Native is preferred by default. Shuniu sends up to five independent contacts. The host decides whether to support pointer motion, tapping, scrolling, pinch or other gestures. A Bluetooth subscription does not guarantee OS gesture support. If the pad appears unresponsive, choose **Mouse**.
- **BT Mouse**: movement, clicks, dragging and two-finger scrolling use mouse reports. Native falls back to this when the host subscribes to mouse reports but not touch reports.
- **Keyboard only**: no suitable pointer subscription for this mode. Neither cursor receives movement. Try **Native** if the host offers only touch reports, or switch back to USB.

**Use USB** restores the wired pad preference. The first-motion diagnostic stays on USB Native. Media keys depend on consumer report support. Desktop companion information continues to describe the USB computer.

## Verification

`bash tools/check-host.sh` covers the manager with synthetic callbacks and the screen with simulated taps. In the [simulator](SIMULATOR.md) an empty slot opens a mock keypad immediately; use any six dummy digits. This never pairs a real host.

Hardware acceptance still required, with a spare input method and a verified recovery image. Use only a receiver build approved for that board, not test images. Pair only with an authorized host:

- Check both split subscriptions, then type harmless test text with each half into blank documents on USB and Bluetooth in turn. Verify exclusive delivery, modifiers, key releases, media keys, the active badge and continued USB companion updates.
- Check single tap and Nav + Mute in both directions. Double-tap and hold must not reroute input. Rename USB and one slot, check the header and confirm the names persist after power cycling.
- Check switching back, wireless link loss, a cancelled attempt and a power cycle. Confirm the saved slot reconnects, starts on USB and requires explicit Bluetooth selection. Both split links must still work. Check latency with all three BLE links active.
- Only then check the pad label and try one-finger motion, individual lifts and two-finger scrolling in Native. Test clicks, dragging and scrolling in Mouse. Check switching during a gesture, reconnecting with the chosen preference and returning to USB native gestures. If switching fails, stop typing, choose USB and disconnect the Bluetooth host. Do not repeat flashes or erase bonds as a troubleshooting step.
