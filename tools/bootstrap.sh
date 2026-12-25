#!/usr/bin/env bash
# Fresh Linux x86_64 checkout only. Never installs system packages.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(uname -sm) == 'Linux x86_64' ]] || { echo 'Requires Linux x86_64'; exit 1; }
for cmd in git curl tar xz sha256sum dtc python3 cc; do command -v "$cmd" >/dev/null || { echo "Missing $cmd"; exit 1; }; done
python=$(command -v python3.13 || uv python find --offline 3.13) || { echo 'Install Python 3.13'; exit 1; }
"$python" -c 'import sys, venv, ensurepip; assert sys.version_info[:2] == (3,13)' || { echo 'Need Python 3.13 with venv and ensurepip'; exit 1; }
for name in zephyr hal_espressif hal_xtensa mbedtls venv zephyr-sdk-0.17.4; do
  if [[ -e work/$name || -L work/$name ]]; then echo "Already exists: work/$name; use a fresh checkout"; exit 1; fi
done
if [[ ${1:-} != --download ]]; then echo 'Preflight OK. Pass --download for large SDK, module and Python downloads.'; exit 0; fi
fetch() {
  git init -q "work/$1"
  git -C "work/$1" fetch -q --no-tags --depth=1 "https://github.com/zephyrproject-rtos/$1.git" "$2"
  git -C "work/$1" checkout -q --detach "$2"
  [[ $(git -C "work/$1" rev-parse HEAD) == "$2" ]]
}
while read -r name revision; do fetch "$name" "$revision"; done < tools/modules.lock
"$python" -m venv work/venv
work/venv/bin/python -m pip install -r tools/requirements.txt
work/venv/bin/python -B tools/esp_blobs.py --download
archives=$(mktemp -d "$PWD/work/sdk.XXXXXXXX")
trap 'rm -rf -- "$archives"' EXIT
sdk() {
  local file="$archives/$1"
  if [[ -n ${SHUNIU_SDK_CACHE:-} ]]; then
    mkdir -p "$SHUNIU_SDK_CACHE"
    file="$SHUNIU_SDK_CACHE/$1"
  fi
  if [[ ! -f $file ]]; then
    curl -fLsS --retry 3 "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v0.17.4/$1" -o "$file"
  fi
  echo "$2  $file" | sha256sum -c -
  tar -xJf "$file" -C "$3"
}
sdk zephyr-sdk-0.17.4_linux-x86_64_minimal.tar.xz a7258bf50c892c4669712b2aacdfcd5e303245bcf36cb458a296039a664594f5 work
sdk toolchain_linux-x86_64_xtensa-espressif_esp32s3_zephyr-elf.tar.xz ed2c737bb12d6b68fc13590f9e3abae6c4bc0a7bdd4b06e6a024f56ab4acd231 work/zephyr-sdk-0.17.4
