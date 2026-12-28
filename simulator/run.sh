#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c11 -O2 -Ireceiver)
if [[ ${1:-} == --preview ]]; then
  export SHUNIU_SIM_PREVIEW=1
  shift
  if [[ ${1:-} == --lakeside ]]; then
    export SHUNIU_SIM_LAKESIDE=1
    shift
  fi
fi
case ${1:-} in
  --check|--ppm|--sanitize|--bench)
    [[ $1 != --sanitize ]] || flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    "${CC:-cc}" "${flags[@]}" -DHEADLESS simulator/model.c -o "$out/model"
    if [[ $1 == --bench ]]; then set -- --bench bench; fi
    shift; "$out/model" "$@" ;;
  *)
    "${CC:-cc}" "${flags[@]}" -c simulator/model.c -o "$out/model.o"
    "${CC:-cc}" "${flags[@]}" $(pkg-config --cflags sdl2) -c simulator/window.c -o "$out/window.o"
    "${RUSTC:-rustc}" --edition 2021 simulator/main.rs -C link-arg="$out/model.o" -C link-arg="$out/window.o" -l SDL2 -o "$out/simulator"
    "$out/simulator" "$@" ;;
esac
