#!/usr/bin/env bash
# Private source preview. No sudo, system Python install, or Gatekeeper changes.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $(uname -s) != Darwin ]]; then echo 'This launcher is for macOS.'; exit 1; fi
mode=local
if xcode-select -p >/dev/null 2>&1; then mode=bundle; fi
fingerprint=$({ echo "$(uname -m) $mode"; shasum -a 256 desktop*.py host.py agent_event.py local_ipc.py shuniu_cards.py docs/icon.svg tools/{Start-Mac.command,build_desktop.py,desktop.txt}; } | shasum -a 256 | cut -d' ' -f1)
export SHUNIU_PREVIEW_ID="$fingerprint"
output="work/mac-builds/$fingerprint"
app="$PWD/$output/Shuniu.app"
if [[ -f $output/verified && -d "$app" ]]; then exec open "$app"; fi
envdir="$PWD/work/mac-preview/$(uname -m)"
if [[ -f "$envdir/$fingerprint.ready" && -x "$envdir/env/bin/python" ]]; then
    exec "$envdir/env/bin/python" desktop.py
fi
case "$(uname -m)" in
 arm64) url=https://files.pythonhosted.org/packages/b7/0b/9487d83adf5b7fd1e20ced33f78adf84cb18239c3d7e91f224cedba46c08/uv-0.9.18-py3-none-macosx_11_0_arm64.whl
        sha=cf33f4146fd97e94cdebe6afc5122208eea8c55b65ca4127f5a5643c9717c8b8;;
 x86_64) url=https://files.pythonhosted.org/packages/81/b1/b0e5808e05acb54aa118c625d9f7b117df614703b0cbb89d419d03d117f3/uv-0.9.18-py3-none-macosx_10_12_x86_64.whl
         sha=d91abfd2649987996e3778729140c305ef0f6ff5909f55aac35c3c372544a24f;;
 *) echo 'Unsupported architecture'; exit 1;;
esac
echo 'This downloads uv, Python 3.12 and Qt to build a local preview. Allow about 2 GB free.'
read -r -p 'Build Shuniu? [y/N] ' answer
[[ "$answer" == [yY] ]] || exit 0
tmp=$(mktemp -d "${TMPDIR:-/tmp}/shuniu.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
curl --fail --silent --show-error --location "$url" -o "$tmp/uv.zip"
actual=$(shasum -a 256 "$tmp/uv.zip" | cut -d' ' -f1)
[[ "$actual" == "$sha" ]] || { echo 'Download checksum mismatch'; exit 1; }
unzip -p "$tmp/uv.zip" '*/scripts/uv' > "$tmp/uv"
chmod 700 "$tmp/uv"
export UV_PYTHON_INSTALL_DIR="$tmp/python" UV_CACHE_DIR="$tmp/cache" PYINSTALLER_CONFIG_DIR="$tmp/pyinstaller"
if [[ $mode == local ]]; then
    echo 'Running from a local environment without Apple developer tools. Keep this folder in place.'
    export UV_PYTHON_INSTALL_DIR="$envdir/python"
    if [[ ! -x "$envdir/env/bin/python" ]]; then
        "$tmp/uv" venv --managed-python --python 3.12 "$envdir/env"
    fi
    "$tmp/uv" pip install --python "$envdir/env/bin/python" --only-binary :all: -r tools/desktop.txt
    "$envdir/env/bin/python" desktop.py --self-test
    touch "$envdir/$fingerprint.ready"
    "$envdir/env/bin/python" desktop.py
    exit 0
fi
"$tmp/uv" venv --managed-python --python 3.12 "$tmp/env"
"$tmp/uv" pip install --python "$tmp/env/bin/python" --only-binary :all: -r tools/desktop.txt pyinstaller==6.22.3
"$tmp/env/bin/python" tools/build_desktop.py
touch "$output/verified"
open "$app"
