#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
: "${SHUNIU_SERIAL:?Set SHUNIU_SERIAL before watching}"
ids=$(python3 -B usb_identity.py)
if (( $# )) && [[ $# != 2 || $1 != --flash || ! ${2:-} =~ ^[0-9a-f]{64}$ ]]; then
    echo 'Usage: watch-flash.sh [--flash APPROVED_SHA256]' >&2; exit 2
fi
image=work/central/zephyr/zmk.bin
verify_build() {
    [[ -s $image && -x work/venv/bin/esptool && -f work/central/shuniu.build ]]
    [[ $(<work/central/shuniu.build) == "$approved $ids" ]]
    sha256sum -c <<<"$approved  $image"
}
if (( $# )); then
    approved=$2
    verify_build
    # Flash only the checked snapshot, even if a build starts during esptool.
    snapshot=$(mktemp)
    trap 'rm -f -- "$snapshot"' EXIT
    cp -- "$image" "$snapshot"
    sha256sum -c <<<"$approved  $snapshot"
fi
boot_port() { python3 -B receiver_usb.py boot-port 2>/dev/null; }
match() { local current; current=$(boot_port) && [[ $current == "$port" ]]; }
if [[ -n ${1:-} ]] && python3 -B receiver_usb.py keyboard 2>/dev/null; then
    # Match Board::id in host/src/usb.rs. Never pick the first connected board.
    id=$(printf '%s:%s' "${ids/ /:}" "${SHUNIU_SERIAL^^}" | sha256sum)
    cli=${SHUNIU_CLI:-shuniu}
    if [[ -z ${SHUNIU_CLI:-} && -x host/target/release/shuniu ]]; then
        cli=host/target/release/shuniu
    fi
    if ! "$cli" boot --device "${id:0:16}" --confirm-boot; then
        echo 'Automatic reboot unavailable. Use BOOT + RESET on the selected receiver.'
    fi
fi
echo 'Waiting up to 5 minutes for the JC4827W543 bootloader...'
limit=$((SECONDS+300))
while :; do
    if port=$(boot_port); then break; fi
    (( SECONDS < limit )) || { echo 'Bootloader timeout'; exit 1; }
    sleep .5
done
echo "Display ready on $port"
[[ -n ${1:-} ]] || exit 0
verify_build
match || { echo "Device changed; refusing access"; exit 1; }
if [[ ! -w $port ]]; then pkexec /usr/bin/setfacl -m "u:$USER:rw" "$port"; fi
verify_build
sha256sum -c <<<"$approved  $snapshot"
match || { echo 'Device changed; refusing to write'; exit 1; }
work/venv/bin/esptool --chip esp32s3 --port "$port" --before no-reset --after watchdog-reset write-flash 0 "$snapshot"
started=$SECONDS
for i in {1..120}; do
    if python3 -B receiver_usb.py keyboard 2>/dev/null; then
        echo "Receiver keyboard detected ~$((SECONDS-started))s after esptool"; exit 0
    fi
    sleep .5
done
echo 'Flash finished but keyboard not detected within 60 seconds'; exit 1
