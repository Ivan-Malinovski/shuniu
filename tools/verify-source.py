# SPDX-License-Identifier: MIT
"""Check a source archive against HEAD without extracting it."""
import hashlib
import posixpath
import re
import subprocess
import sys
import tarfile
import tomllib

from pathlib import Path

VERSION = tomllib.loads(Path('host/Cargo.toml').read_text())['package']['version']
PREFIX = f'shuniu-v{VERSION}/'
REQUIRED = {'LICENSE', 'LICENSE.Apache-2.0', 'LICENSE.Arduino_GFX', 'LICENSE.zmk',
            'docs/NOTICES.md', 'docs/RELEASE-NOTES.md', 'README.md', 'AGENTS.md'}


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def verify(path):
    files = {}
    tree = subprocess.check_output(['git', 'ls-tree', '-rz', 'HEAD'])
    for entry in tree.decode().split('\0')[:-1]:
        header, name = entry.split('\t', 1)
        mode, kind, oid = header.split()
        require(kind == 'blob' and mode in ('100644', '100755'), 'Unexpected Git object')
        files[name] = (mode, oid)
    require(REQUIRED <= files.keys(), 'Missing license or release documentation')
    seen = set()
    links = 0
    with tarfile.open(path, 'r:gz') as archive:
        for item in archive:
            name = item.name.removeprefix(PREFIX)
            if item.isdir():
                require(item.name == PREFIX[:-1] or (item.name.startswith(PREFIX) and
                        any(p.startswith(name + '/') for p in files)), 'Unexpected directory')
                continue
            require(item.isfile() and item.name.startswith(PREFIX) and name in files
                    and name not in seen, 'Unexpected or duplicate archive entry')
            seen.add(name)
            mode, oid = files[name]
            data = archive.extractfile(item).read()
            digest = hashlib.new('sha1' if len(oid) == 40 else 'sha256')
            digest.update(f'blob {len(data)}\0'.encode())
            digest.update(data)
            require(digest.hexdigest() == oid and bool(item.mode & 0o111) == (mode == '100755'),
                    f'Content or executable bit differs: {name}')
            if name.endswith('.md') and not name.startswith('work/'):
                for link in re.findall(r'(?:\]\(|src=")([^\s\)"]+)', data.decode()):
                    if ':' in link or link.startswith('#'):
                        continue
                    target = posixpath.normpath(posixpath.join(posixpath.dirname(name), link.split('#')[0]))
                    require(target in files or any(p.startswith(target + '/') for p in files),
                            f'Broken local link in {name}: {link}')
                    links += 1
    require(seen == files.keys(), 'Archive missing tracked files')
    print(f'Checked {len(seen)} files and {links} local documentation links')


if __name__ == '__main__':
    verify(sys.argv[1])
