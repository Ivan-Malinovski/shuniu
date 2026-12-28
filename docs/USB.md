# USB identity and registration

No permanent VID/PID has been allocated to Shuniu. The firmware build and flash watcher use `SHUNIU_USB` via `usb_identity.py`. The Rust CLI discovers receivers directly. Set `SHUNIU_USB=test` explicitly for in-house experiments. [1209:0001](https://pid.codes/1209/0001/) is a shared, non-unique **private test ID**. Never redistribute, manufacture or sell devices with it. An explicit `vvvv:pppp` requires permission to use that pair. The validator cannot establish ownership. Do not use Zephyr's sample VID. The ESP ROM is a separate interface with its own immutable ID.

## Keyboard boot protocol and remote wake

Earlier firmware used numbered HID reports. Some UEFI implementations can read those directly, so working in setup before this change is plausible. HID0 now also advertises a boot keyboard. It starts in report mode. When the host selects boot mode, it sends only the eight keyboard bytes (modifiers, reserved byte, six keys), with no report ID. Switching back restores numbered keyboard, consumer and mouse reports. HID1 remains the separate digitizer. No bootloader or keyboard-half changes are needed.

With USB selected, a new keyboard key or modifier during suspend can request wake once per suspension. The PC must keep the port powered and explicitly enable USB remote wake. A release, repeat, pointer movement or typing on the selected Bluetooth host is not a wake trigger. A tap released before resume is not replayed; held keys are reconciled on resume. This is not power-on from shutdown.

**On-device checks:** with spare input available, cold-boot into setup, let both halves connect, try arrows and modifiers, and exit without saving changes. In the OS check the keyboard, media keys, touchpad and companion. Test suspend with wake permitted and denied, both halves separately, and Bluetooth selected. Check for stuck keys after resume and reconnect. Verify suspend current separately; advertising remote wake does not establish USB power compliance.

## Application draft — not submitted

Follow [pid.codes instructions](https://pid.codes/howto/) after a reviewed source repository is public. Confirm eligibility for firmware on an off-the-shelf board, owner slug and a free PID. Submit organization and PID entries by pull request only with approval. Do not claim a PID before acceptance.

- **Name:** Shuniu
- **Owner:** Ivan Malinovski (confirm organization slug)
- **License:** MIT for original work; retain third-party terms
- **Source/site:** public repository URL required before submission
- **Purpose:** Shuniu is open firmware for a JC4827W543 development board. It connects two ZMK split peripherals to a composite USB keyboard and multitouch device. One project identity gives Linux consistent device discovery, permission rules and host telemetry across user builds. The project does not design the commercial PCB.

After allocation, rebuild with the authorized pair, regenerate udev rules, check USB descriptors, keyboard, touchpad, companion and bootloader recovery on spare hardware. Record the assigned pair in documentation. Never use another project's PID as a fallback.
