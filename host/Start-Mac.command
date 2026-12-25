#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) = Darwin ]] || { echo 'Run on macOS only.'; exit 1; }
export PATH="$HOME/.cargo/bin:/opt/homebrew/bin:/usr/local/bin:$PATH"
if ! command -v cargo >/dev/null || ! xcrun --find clang >/dev/null 2>&1; then
  echo 'Install Apple Command Line Tools (xcode-select --install) and current stable Rust from https://rustup.rs, then retry.'
  exit 1
fi
export CARGO_TARGET_DIR="$PWD/target"
cargo build --locked --release --bins
target/release/shuniu-desktop --self-test
app="$PWD/target/release/Shuniu.app"
mkdir -p "$app/Contents/MacOS"
cp target/release/shuniu-desktop "$app/Contents/MacOS/Shuniu"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Shuniu</string>
<key>CFBundleIdentifier</key><string>org.shuniu.desktop</string>
<key>CFBundleName</key><string>Shuniu</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.1.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
codesign --force --sign - "$app"
echo "App: $app · CLI: $PWD/target/release/shuniu"
if [[ ${1:-} != --build-only ]]; then open "$app"; fi
