#!/usr/bin/env bash
# Check the actual distributable files, not a local tree with optional art.
# No network, hardware access, publishing, index edits or installation.
set -euo pipefail
cd "$(dirname "$0")/.."
export SHUNIU_DEPS=$(realpath -e "${SHUNIU_DEPS:-$PWD/work}")
scratch=$(mktemp -d "$PWD/work/release-check.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
src=$scratch/shuniu
mkdir "$src"
python3 -B - "$src" <<'PY'
import os, shutil, subprocess, sys
from pathlib import Path
out = Path(sys.argv[1])
files = subprocess.check_output(['git', 'ls-files', '-z', '--cached']).split(b'\0')
extra = subprocess.check_output(['git','ls-files','-z','--others','--exclude-standard']).split(b'\0')
if any(extra):
    raise SystemExit('Untracked files: review and include intended sources in the candidate index first.')
for raw in filter(None,files):
    p = Path(os.fsdecode(raw))
    if (p.parts[0] == 'profiles' or (p.parts[0]=='work' and p.parts[1]!='zapp') or
        any(k in p.parts for k in ('target','.ssh','__pycache__')) or p.name.startswith('.env') or
        p.suffix.lower() in {'.pem','.key','.p12','.bin','.uf2','.hex','.elf','.log','.jsonl'} or
        p.name in {'local_pets.h','local.h','local.inc'} or p.is_symlink() or not p.is_file()):
        raise SystemExit('Unexpected private, non-regular or generated candidate path: '+str(p))
    target=out/p
    target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(p,target)
print('Checked and copied',len(files)-1,'source files')
PY
cd "$src"
unset GIT_INDEX_FILE GIT_DIR GIT_WORK_TREE
unset SHUNIU_USB SHUNIU_SERIAL
bash tools/bootstrap.sh
bash tools/check-host.sh
bash simulator/run.sh --sanitize
SDL_VIDEODRIVER=dummy bash simulator/run.sh --test
bash tools/smoke.sh --layouts >"$scratch/layouts.log" 2>&1 || { tail -30 "$scratch/layouts.log"; exit 1; }
for n in 1 2; do
  bash tools/smoke.sh >"$scratch/build-$n.log" 2>&1 || { tail -30 "$scratch/build-$n.log"; exit 1; }
  tail -1 "$scratch/build-$n.log" | awk '{print $1}' >"$scratch/hash-$n"
  grep -Ex '[0-9a-f]{64}' "$scratch/hash-$n"
done
cmp "$scratch/hash-1" "$scratch/hash-2" || { echo 'Synthetic hashes differ'; exit 1; }
