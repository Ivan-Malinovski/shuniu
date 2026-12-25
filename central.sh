#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
# Invalidate the previous receipt even if configuration fails before CMake.
receipt=work/central/shuniu.build
if [[ -d work/central ]]; then printf 'incomplete\n' > "$receipt"; fi
source work/venv/bin/activate
ids=$(python3 -B usb_identity.py)
read -r vid pid <<<"$ids"
export SOURCE_DATE_EPOCH=1797897600
export ZEPHYR_BASE="$PWD/work/zephyr" ZEPHYR_SDK_INSTALL_DIR="$PWD/work/zephyr-sdk-0.17.4" ZEPHYR_TOOLCHAIN_VARIANT=zephyr
cmake -GNinja -DBUILD_VERSION=3568e1b6d5cd -S work/zapp -B work/central -DSHUNIU_VID="$vid" -DSHUNIU_PID="$pid" -DBOARD=esp32s3_devkitc/esp32s3/procpu -DZEPHYR_MODULES="$PWD/work/hal_xtensa;$PWD/work/hal_espressif;$PWD/work/mbedtls" -DDTC_OVERLAY_FILE="$PWD/receiver/receiver.overlay" -DEXTRA_CONF_FILE="$PWD/receiver/receiver.conf"
cmake --build work/central -j4
image=work/central/zephyr/zmk.bin
[[ -s $image ]]
sum=$(sha256sum "$image")
printf '%s %s\n' "${sum%% *}" "$ids" > "$receipt"
printf 'Successful build: %s\n' "${sum%% *}"
