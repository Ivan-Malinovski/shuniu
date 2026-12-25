#!/usr/bin/env bash
# Fast offline checks; no device access or flashing.
set -euo pipefail
cd "$(dirname "$0")/.."
bash -n watch-flash.sh
bash -n central.sh
SHUNIU_USB=test SHUNIU_SERIAL=0123456789AB python3 -B -m unittest test_cli test_cards test_host test_receiver_usb test_profile test_layout test_identity test_flash
out=$(mktemp -d)
trap 'rm -f "$out"/{mt,pad,rotation,dirty,shortcut,dashboard,delivery,stats,marks,hearth,pipeline,contacts,gt}; rmdir "$out"' EXIT
for name in mt pad rotation dirty shortcut dashboard delivery stats marks hearth pipeline contacts gt; do
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra "test_$name.c" -o "$out/$name"
    "$out/$name"
done
# The headless scene suite excludes the interactive mouse/gesture path.
"${CC:-cc}" -std=c11 -Ireceiver -fsyntax-only simulator/model.c
result=$(bash simulator/run.sh --check)
echo "$result"
[[ $result == "2064 scenes bb1a8bc585c0204e | "* ]] || { echo 'Review UI changes before updating the scene digest.' >&2; exit 1; }
