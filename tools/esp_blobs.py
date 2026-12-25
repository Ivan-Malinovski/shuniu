"""Check only ESP32-S3 libraries against the pinned Zephyr HAL manifest."""
from pathlib import Path
from hashlib import sha256
from urllib.request import urlopen
import argparse
import yaml

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--download', action='store_true')
args = parser.parse_args()
root = Path('work/hal_espressif/zephyr')
entries = yaml.safe_load((root / 'module.yml').read_text())['blobs']
selected = [b for b in entries if Path(b['path']).parent == Path('lib/esp32s3')]
if len(selected) != 7:
    raise SystemExit('Unexpected HAL manifest; verify the pinned revision')
for entry in selected:
    file = root / 'blobs' / entry['path']
    if not file.exists() and args.download:
        if not entry['url'].startswith('https://github.com/espressif/'):
            raise SystemExit('Unexpected dependency origin')
        with urlopen(entry['url'], timeout=60) as response:
            data = response.read()
        if sha256(data).hexdigest() != entry['sha256']:
            raise SystemExit(f'Bad download: {file.name}')
        file.parent.mkdir(parents=True, exist_ok=True)
        with file.open('xb') as dest:
            dest.write(data)
    if not file.is_file() or sha256(file.read_bytes()).hexdigest() != entry['sha256']:
        raise SystemExit(f'Missing or incorrect: {file.name}')
print('Verified seven ESP32-S3 libraries')
