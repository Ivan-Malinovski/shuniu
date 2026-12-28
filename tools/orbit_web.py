#!/usr/bin/env python3
"""Refresh the module and simulator backdrop in the self-contained Shunya demo."""
import argparse
import base64
import io
import os
from PIL import Image
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true', help='fail if the local build differs')
args = parser.parse_args()
with tempfile.TemporaryDirectory() as tmp:
    wasm = Path(tmp) / 'orbit.wasm'
    subprocess.run(['clang', '--target=wasm32', '-Oz', '-nostdlib', '-ffreestanding',
                    '-Wl,--no-entry,--export=draw,--export=triangles,--export=fragments,--strip-all',
                    str(root / 'tools/orbit_web.c'), '-o', str(wasm)], check=True)
    code = base64.b64encode(wasm.read_bytes()).decode('ascii')
# Export a synthetic Typing page and erase the model square; the browser
# renders that square live in WebAssembly. Avoid inheriting simulator fixtures.
env = {k: v for k, v in os.environ.items() if not k.startswith('SHUNIU_SIM_')}
env['SHUNIU_SIM_ORBIT'] = '1'
ppm = subprocess.check_output(['bash', 'simulator/run.sh', '--preview', '--ppm',
                               '4', '0', '0', '19', '0', '1', '0'], cwd=root, env=env)
background = Image.open(io.BytesIO(ppm))
if background.size != (480, 272):
    raise SystemExit('Expected the landscape simulator fixture')
background.paste(background.getpixel((0, 100)), (266, 45, 458, 237))
png = io.BytesIO()
background.save(png, 'PNG')
image = base64.b64encode(png.getvalue()).decode('ascii')
page = root / 'docs/shunya.html'
text = page.read_text()
updated, count = re.subn(r"const module64 = '[A-Za-z0-9+/=]*';", f"const module64 = '{code}';", text)
if count != 1:
    raise SystemExit('Expected exactly one embedded Shunya module')
updated, count = re.subn(r'data:image/png;base64,[A-Za-z0-9+/=]+',
                         'data:image/png;base64,' + image, updated)
if count != 1:
    raise SystemExit('Expected exactly one simulator backdrop')
if args.check and text != updated:
    raise SystemExit('Refresh the module with python3 tools/orbit_web.py')
if updated != text:
    page.write_text(updated)
