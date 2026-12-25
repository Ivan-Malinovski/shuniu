#!/usr/bin/env bash
# Disposable isolated build; never flash these synthetic addresses.
set -euo pipefail
cd "$(dirname "$0")/.."
deps=${SHUNIU_DEPS:-$PWD/work}
if [[ $# == 1 && $1 != --layouts ]]; then set -- "$(realpath -e "$1")"; fi
while read -r name revision; do
  module="$deps/$name"
  [[ $(git -C "$module" rev-parse HEAD) == "$revision" ]] || { echo "Wrong module: $name" >&2; exit 1; }
  git --no-optional-locks -C "$module" diff --quiet HEAD -- || { echo "Modified module: $name" >&2; exit 1; }
done < tools/modules.lock
scratch=$(mktemp -d "$PWD/work/smoke.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
cp -r central.sh usb_identity.py receiver work/zapp "$scratch/"
mkdir "$scratch/work" "$scratch/tools"
mv "$scratch/zapp" "$scratch/work/"
cp tools/{make_profile,esp_blobs,layout}.py "$scratch/tools/"
for dep in venv zephyr zephyr-sdk-0.17.4 hal_xtensa hal_espressif mbedtls; do
  ln -s "$(realpath -e "$deps/$dep")" "$scratch/work/$dep"
done
mkdir "$scratch/examples"
cp -r examples/layouts "$scratch/examples/"
cd "$scratch"
work/venv/bin/python -B tools/esp_blobs.py
python3 -B tools/make_profile.py C2:00:00:00:00:01 C2:00:00:00:00:02
export SHUNIU_USB=test
if [[ ${1:-} == --layouts ]]; then
  bash central.sh examples/layouts/corne42.json
  grep -Fq 'slap_keys[6] = {2, 13, 14, 15, 24, 38}' work/central/layout_generated.h
  grep -Fq '"BASE", "NAVIGATION"' work/central/layout_generated.h
  sed 's/corne42/corne36/' examples/layouts/corne42.json > examples/layouts/mismatch.json
  if bash central.sh examples/layouts/mismatch.json > mismatch.log 2>&1; then
    echo 'Accepted 42 bindings for a 36-position layout' >&2; exit 1
  fi
  grep -Fq 'expected 36 bindings, got 42' mismatch.log
  [[ $(<work/central/shuniu.build) == incomplete ]]
  bash central.sh examples/layouts/lily58.json
  grep -Fq 'slap_keys[6] = {14, 25, 26, 27, 24, 53}' work/central/layout_generated.h
  set -- # Return to the default in the same CMake cache.
fi
bash central.sh "$@"
grep -qx 'CONFIG_HWINFO=y' work/central/zephyr/.config
sum=$(sha256sum work/central/zephyr/zmk.bin)
[[ $(<work/central/shuniu.build) == "${sum%% *} 1209 0001" ]]
echo "$sum"
