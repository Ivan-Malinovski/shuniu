# Build with GitHub Actions

| Trigger | Result |
| --- | --- |
| Pull request or push to `main` | Rust host builds and tests on Linux, Windows, Intel Mac and Apple Silicon. Receiver checks use synthetic addresses. |
| Push a version tag, e.g. `v0.1.0` | Same checks plus a source archive and SHA-256 checksum. The tag must match `host/Cargo.toml`. |
| Run **Rust host preview** manually | Downloadable evaluation builds for each OS, kept for seven days. |
| Run **Personal receiver** manually | An encrypted receiver image and build receipt, kept for one day. |

Find artifacts on the workflow run page. Check **both** the host and receiver workflows before release. Nothing publishes a GitHub Release or flashes hardware. Cargo downloads and checksum-verified SDK archives are cached. Personal firmware and profiles are not cached.

## Build your receiver

Use a trusted fork you control. GitHub runs the build and can access the addresses during compilation. If that is not acceptable, [build locally](SETUP.md). Only the artifact is encrypted. Do not put private information in your keymap, profile, workflow inputs or Git history.

1. Check [keyboard compatibility](MIGRATION.md) and [USB policy](USB.md). This builds the receiver, not the halves.
2. Enable Actions on your fork. Use its default branch. For a custom layout, commit a [layout JSON and keymap](LAYOUTS.md) with relative paths. Review all build code before adding secrets.
3. Install [age](https://github.com/FiloSottile/age) locally. Create a classic X25519 identity **outside the repository**. Keep the identity file private. Use a new filename.

   ```bash
   # age 1.4 or newer. If your version does not recognize -pq=false, omit that flag.
   age-keygen -pq=false -o "$HOME/shuniu.agekey"
   age-keygen -y "$HOME/shuniu.agekey"
   ```

4. In **Settings → Secrets and variables → Actions**, add the following repository entries. Use only the public `age1…` output, never the identity file.

   | Type | Name | Value |
   | --- | --- | --- |
   | Secret | `SHUNIU_LEFT` | Left static random BLE address, six colon-separated bytes |
   | Secret | `SHUNIU_RIGHT` | Right static random BLE address |
   | Variable | `SHUNIU_RECIPIENT` | Classic X25519 public recipient (`age1…`, 62 characters) |
   | Variable | `SHUNIU_USB` | Authorized `vvvv:pppp` or `test` for private tests only |

5. Select **Actions → Personal receiver → Run workflow**. Keep `default` for Lily58 or enter a path such as `examples/layouts/corne42.json`. Never use the example unless the position order matches your halves.
6. Download the artifact from your own successful run. Extract the ZIP. Keep the decrypted files private. Do not distribute test-ID firmware.

## Verify locally (Linux)

Use a fresh checkout of the exact commit shown on the run. Replace `ARTIFACT` with the extracted ZIP directory. Stop on any error. Do not replace an existing build.

```bash
# Run these commands in Bash.
set -eo pipefail
umask 077
mkdir work/central
age -d -i "$HOME/shuniu.agekey" ARTIFACT/receiver.tar.age | tar -xf - -C work/central
sha256sum work/central/zephyr/zmk.bin
cat work/central/shuniu.build
```

Compare the hash with the first field of the receipt. Check the last two fields against your intended VID and PID. The watcher requires `esptool` but not the full SDK:

```bash
python3.13 -m venv work/venv
work/venv/bin/python -m pip install esptool==5.7.0
```

[Set the USB identity and serial locally](SETUP.md#private-test-receiver). Skip local profile generation and compilation. Follow the [approval and flash procedure](SETUP.md#flash-only-with-explicit-permission). The watcher verifies the receipt again. Never upload the decrypted image or the identity file to a bug report.
