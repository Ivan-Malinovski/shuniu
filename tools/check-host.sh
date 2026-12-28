#!/usr/bin/env bash
# Fast offline checks; no device access or flashing.
set -euo pipefail
cd "$(dirname "$0")/.."
bash -n watch-flash.sh
bash -n central.sh
SHUNIU_USB=test SHUNIU_SERIAL=0123456789AB python3 -B -m unittest test_cards test_receiver_usb test_profile test_layout test_identity test_flash
out=$(mktemp -d)
trap 'rm -f "$out"/{early,burst,softstart,twin,connections,ble_pad,colour,probe,performance,focus,mt,pad,rotation,dirty,shortcut,dashboard,delivery,stats,marks,hearth,pipeline,contacts,gt,gt_matrix}; rmdir "$out"' EXIT
for name in connections ble_pad colour probe performance focus mt pad rotation dirty shortcut dashboard delivery stats marks hearth pipeline contacts gt gt_matrix; do
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra "test_$name.c" -o "$out/$name"
    "$out/$name"
done
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -DCONFIG_SHUNIU_PAD_SOFTSTART=1 test_ble_pad.c -o "$out/softstart"
"$out/softstart"
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -DCONFIG_SHUNIU_PAD_BURST=1 test_ble_pad.c -o "$out/burst"
"$out/burst"
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -DCONFIG_SHUNIU_PAD_BURST=1 -DCONFIG_SHUNIU_PAD_EARLY=1 test_ble_pad.c -o "$out/early"
"$out/early"
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -pthread test_twin.c receiver/twin_worker.c -o "$out/twin"
timeout 15 "$out/twin"
# The headless scene suite excludes the interactive mouse/gesture path.
"${CC:-cc}" -std=c11 -Ireceiver -fsyntax-only simulator/model.c
result=$(bash simulator/run.sh --check)
echo "$result"
[[ $result == "2952 scenes a38406093dcfdc2e | "* ]] || { echo 'Review UI changes before updating the scene digest.' >&2; exit 1; }
