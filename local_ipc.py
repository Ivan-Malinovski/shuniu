"""Local-only message channels. Clients need nothing beyond Python's stdlib."""
import os
from pathlib import Path
import socket
import sys


def address(name):
    if sys.platform == 'win32':
        import hashlib
        tag = hashlib.sha256(str(Path.home()).casefold().encode()).hexdigest()[:20]
        return rf'\\.\pipe\{name}-{tag}'
    if sys.platform == 'darwin':
        return str(Path.home()/'.shuniu'/name)
    return f'\0{name}-{os.getuid()}'


def send(target, data):
    if sys.platform == 'win32':
        with os.fdopen(os.open(target, os.O_WRONLY | os.O_BINARY), 'wb', buffering=0) as pipe:
            if pipe.write(data+b'\n') != len(data)+1:
                raise OSError('Incomplete message')
        return
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
        sock.settimeout(.2)
        sock.sendto(data, target)
