"""Dashboard-only access. Never claim the keyboard or digitizer for input."""
from contextlib import contextmanager
from dataclasses import dataclass
import re
import os
import sys
from pathlib import Path

MAGIC = b'\x07L58S3:'
COLLECTION = b'\x06\x58\xff\x09\x01\xa1\x01\x85\x07'
PRODUCT = 'Shuniu'


@dataclass(frozen=True)
class Board:
    vid: int
    pid: int
    serial: str

    def valid(self):
        return (0 < self.vid < 65535 and 0 < self.pid < 65535 and
                self.vid != 0x2fe3 and (self.vid, self.pid) != (0x303a, 0x1001) and
                bool(re.fullmatch('[0-9A-F]{12}', self.serial)))


def shared_open(lib):
    # hidapi resets this global to exclusive during initialization. Call only
    # after enumeration, on the same loaded extension, before every open.
    if lib.hid_init() != 0:
        raise OSError('HID initialization failed')
    lib.hid_darwin_set_open_exclusive.restype = None
    lib.hid_darwin_set_open_exclusive(0)
    if lib.hid_darwin_get_open_exclusive() != 0:
        raise OSError('Cannot share keyboard')


def candidates(rows):
    for r in rows:
        if r.get('product_string') != PRODUCT or not r.get('path'):
            continue
        if (r.get('usage_page'), r.get('usage')) != (0xff58, 1):
            continue
        board = Board(r['vendor_id'], r['product_id'], (r.get('serial_number') or '').upper())
        if board.valid():
            yield board, r['path']


def discover(board=None):
    if not sys.platform.startswith('linux'):
        import hid
        return list(candidates(hid.enumerate(board.vid, board.pid) if board else hid.enumerate()))
    # Avoid libusb HIDAPI builds: detaching hid-generic would interrupt typing.
    matches = []
    for node in Path('/sys/class/hidraw').glob('hidraw*'):
        try:
            dev = (node/'device').resolve(strict=True)
            if not dev.name.startswith('0003:') or not dev.parent.name.endswith(':1.0'):
                continue
            root = dev.parent.parent
            if (root/'product').read_text().strip() != PRODUCT:
                continue
            found = Board(*(int((root/key).read_text(), 16) for key in ('idVendor','idProduct')),
                          (root/'serial').read_text().strip().upper())
            if found.valid() and COLLECTION in (dev/'report_descriptor').read_bytes():
                matches.append((found, node.resolve(strict=True)))
        except (OSError, ValueError):
            continue
    return matches


@contextmanager
def transaction():
    # Linux uses the device lock below. Other platforms share this per-user
    # lock across the packaged tray and standalone Python CLI.
    if sys.platform.startswith('linux'):
        yield
        return
    folder = Path.home()/'.shuniu'
    folder.mkdir(mode=0o700, exist_ok=True)
    with (folder/'dashboard.lock').open('a+b') as lock:
        lock.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield  # close releases either OS lock


@contextmanager
def connect(board):
    with transaction(), _connect(board) as session:
        yield session


@contextmanager
def _connect(board):
    paths = {path for candidate, path in discover(board) if candidate == board}
    if not board.valid() or len(paths) != 1:
        raise ValueError('Receiver absent or ambiguous')
    path, = paths
    if sys.platform.startswith('linux'):
        import fcntl
        import os
        with open('/dev/'+path.name, 'r+b', buffering=0) as dev:
            fcntl.flock(dev, fcntl.LOCK_EX | fcntl.LOCK_NB)
            if os.fstat(dev.fileno()).st_rdev != os.makedev(*map(int,(path/'dev').read_text().split(':'))):
                raise ValueError('Device changed')
            def send(data):
                return fcntl.ioctl(dev, 0xc0404806, bytearray(data))
            def read():
                buf = bytearray(64)
                buf[0] = 7
                if fcntl.ioctl(dev, 0xc0404807, buf) != 64:
                    raise OSError('Short HID feature read')
                return bytes(buf)
            yield send, read
        return
    import hid
    if sys.platform == 'darwin':
        import ctypes
        try:
            shared_open(ctypes.CDLL(hid.__file__))
        except AttributeError as exc:
            raise OSError('Nonexclusive HID unavailable') from exc
    dev = hid.device()
    dev.open_path(path)
    try:
        if dev.get_product_string() != PRODUCT or (dev.get_serial_number_string() or '').upper() != board.serial:
            raise ValueError('Device changed')
        yield dev.send_feature_report, lambda: bytes(dev.get_feature_report(7, 64))
    finally:
        dev.close()


def transmit(board, packets):
    with connect(board) as (send, _):
        for packet in packets:
            if len(packet) > 57 or packet[:1] not in (b'H', b'T', b'C', b'P', b'U', b'V', b'R', b'K', b'G', b'W'):
                raise ValueError('Not a dashboard operation')
            if send((MAGIC+packet).ljust(64, b'\0')) != 64:
                raise OSError('Short HID feature write')


def query(board, command):
    if command not in (b'D', b'Q', b'F'):
        raise ValueError('Unknown query')
    with connect(board) as (send, read):
        if send((MAGIC+command).ljust(64, b'\0')) != 64:
            raise OSError('Short HID feature write')
        data = read()
        if len(data) != 64 or not data.startswith(MAGIC):
            raise OSError('Bad feature response')
        if (command == b'F' and data[7]!=ord('F')) or (command == b'D' and data[7]>3):
            raise OSError('Wrong or unsupported feature response')
        return data
