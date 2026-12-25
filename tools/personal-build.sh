#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run only in a fresh, trusted checkout. Never upload unencrypted outputs.
set -euo pipefail
umask 077
cd "$(dirname "$0")/.."
: "${AGE_RECIPIENT:?Set the public age recipient}"
[[ $AGE_RECIPIENT =~ ^age1[a-z0-9]{58}$ ]] || { echo 'Expected an age X25519 public recipient'; exit 1; }
[[ ! -e work/central && ! -e work/receiver.tar.age ]] || { echo 'Use a fresh checkout'; exit 1; }
args=()
if [[ ${LAYOUT:-default} != default ]]; then
    [[ $LAYOUT =~ ^[a-zA-Z0-9_/-]+\.json$ && -f $LAYOUT && $(realpath -e -- "$LAYOUT") == "$PWD/$LAYOUT" ]] || { echo 'Expected a repository-relative layout JSON file'; exit 1; }
    args=("$LAYOUT")
fi
python3 -B usb_identity.py >/dev/null
age -r "$AGE_RECIPIENT" </dev/null >/dev/null
python3 -B tools/make_profile.py "${LEFT_BLE:?Set LEFT_BLE}" "${RIGHT_BLE:?Set RIGHT_BLE}"
unset LEFT_BLE RIGHT_BLE
# Compiler diagnostics can quote the generated address header. Do not send them to Actions.
if ! bash central.sh "${args[@]}" >work/personal.log 2>&1; then
    echo 'Receiver build failed. Reproduce locally with tools/smoke.sh and the selected layout.' >&2
    exit 1
fi
tar -C work/central -cf - zephyr/zmk.bin shuniu.build | age -r "$AGE_RECIPIENT" -o work/receiver.tar.age
