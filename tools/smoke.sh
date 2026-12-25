#!/usr/bin/env bash
# Disposable isolated build; never flash these synthetic addresses.
set -euo pipefail
cd "$(dirname "$0")/.."
deps=${SHUNIU_DEPS:-$PWD/work}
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
cp tools/{make_profile,esp_blobs}.py "$scratch/tools/"
for dep in venv zephyr zephyr-sdk-0.17.4 hal_xtensa hal_espressif mbedtls; do
  ln -s "$(realpath -e "$deps/$dep")" "$scratch/work/$dep"
done
cd "$scratch"
work/venv/bin/python -B tools/esp_blobs.py
python3 -B tools/make_profile.py C2:00:00:00:00:01 C2:00:00:00:00:02
SHUNIU_USB=test bash central.sh
grep -qx 'CONFIG_HWINFO=y' work/central/zephyr/.config
sum=$(sha256sum work/central/zephyr/zmk.bin)
[[ $(<work/central/shuniu.build) == "${sum%% *} 1209 0001" ]]
echo "$sum"
