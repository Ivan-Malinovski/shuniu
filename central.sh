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
layout="$PWD/receiver/lily58.overlay"
custom=OFF
if (( $# > 1 )); then echo 'Usage: bash central.sh [layout.json]' >&2; exit 2; fi
if (( $# )); then
  mkdir -p work/central
  python3 -B tools/layout.py "$1" --stage overlay
  layout="$PWD/work/central/layout.overlay"
  custom=ON
fi
# Named, independent Guition experiments. Explicitly reset both CMake lists
# on each build so an ordinary rebuild cannot inherit a previous experiment.
conf="$PWD/receiver/receiver.conf"
overlays="$PWD/receiver/receiver.overlay;$layout"
if [[ -n ${SHUNIU_PERF:-} ]]; then
  [[ $SHUNIU_PERF =~ ^(irq|fast|sleep|psram|dma|schedule|probe|colour|vector|scan|twin|softstart|burst|matrix|early)(,(irq|fast|sleep|psram|dma|schedule|probe|colour|vector|scan|twin|softstart|burst|matrix|early))*$ ]] || {
    echo 'SHUNIU_PERF expects comma-separated irq,fast,sleep,psram,dma,schedule,probe,colour,vector,scan,twin,softstart,burst,matrix,early' >&2; exit 2;
  }
  if [[ ,$SHUNIU_PERF, == *,early,* && ( ,$SHUNIU_PERF, != *,matrix,* || ,$SHUNIU_PERF, != *,burst,* ) ]]; then
    echo 'early requires matrix and burst' >&2; exit 2
  fi
  if [[ ,$SHUNIU_PERF, == *,matrix,* && ( ,$SHUNIU_PERF, != *,irq,* || ,$SHUNIU_PERF, != *,fast,* ) ]]; then
    echo 'matrix requires irq and fast' >&2; exit 2
  fi
  if [[ ,$SHUNIU_PERF, == *,burst,* && ( ,$SHUNIU_PERF, != *,irq,* || ,$SHUNIU_PERF, == *,softstart,* ) ]]; then
    echo 'burst requires irq and cannot be combined with softstart' >&2; exit 2
  fi
  if [[ ,$SHUNIU_PERF, == *,twin,* ]]; then
    [[ ,$SHUNIU_PERF, == *,dma,* ]] || SHUNIU_PERF=dma,$SHUNIU_PERF
    [[ ,$SHUNIU_PERF, == *,colour,* ]] || SHUNIU_PERF=colour,$SHUNIU_PERF
  fi
  if [[ ,$SHUNIU_PERF, == *,vector,* && ,$SHUNIU_PERF, != *,colour,* ]]; then
    SHUNIU_PERF=colour,$SHUNIU_PERF
  fi
  if [[ ,$SHUNIU_PERF, == *,colour,* && ,$SHUNIU_PERF, != *,psram,* ]]; then
    SHUNIU_PERF=psram,$SHUNIU_PERF
  fi
  IFS=, read -ra features <<<"$SHUNIU_PERF"
  for feature in "${features[@]}"; do
    part="$PWD/receiver/perf/$feature"
    conf+=";$part.conf"
    if [[ -f $part.overlay ]]; then overlays+=";$part.overlay"; fi
  done
fi
cmake -GNinja -DSHUNIU_CUSTOM_LAYOUT="$custom" -DBUILD_VERSION=3568e1b6d5cd -S work/zapp -B work/central -DSHUNIU_VID="$vid" -DSHUNIU_PID="$pid" -DBOARD=esp32s3_devkitc/esp32s3/procpu -DZEPHYR_MODULES="$PWD/work/hal_xtensa;$PWD/work/hal_espressif;$PWD/work/mbedtls" -DDTC_OVERLAY_FILE="$overlays" -DEXTRA_CONF_FILE="$conf"
if [[ ,${SHUNIU_PERF:-}, == *,colour,* ]]; then
  grep -qx 'CONFIG_SHUNIU_COLOUR=y' work/central/zephyr/.config || {
    echo 'Requested RGB565 compositor not enabled' >&2; exit 1;
  }
fi
if [[ ,${SHUNIU_PERF:-}, == *,vector,* ]]; then
  grep -qx 'CONFIG_SHUNIU_VECTOR=y' work/central/zephyr/.config || {
    echo 'Requested S3 vector path not enabled' >&2; exit 1;
  }
fi
if [[ ,${SHUNIU_PERF:-}, == *,twin,* ]]; then
  grep -qx 'CONFIG_SHUNIU_TWIN=y' work/central/zephyr/.config || {
    echo 'Requested S3 graphics worker not enabled' >&2; exit 1;
  }
fi
if (( $# )); then python3 -B tools/layout.py "$1" --stage header; fi
cmake --build work/central -j4
image=work/central/zephyr/zmk.bin
[[ -s $image ]]
sum=$(sha256sum "$image")
printf '%s %s\n' "${sum%% *}" "$ids" > "$receipt"
printf 'Successful build: %s\n' "${sum%% *}"
