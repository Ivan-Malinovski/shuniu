"""Locate the paired S3 by identity, not its current Linux USB topology."""
import os
from pathlib import Path
import sys

USB = Path('/sys/bus/usb/devices')
from usb_identity import identity
VID, PID = identity()
SERIAL = os.environ.get('SHUNIU_SERIAL', '').upper()
if len(SERIAL) != 12 or any(ch not in '0123456789ABCDEF' for ch in SERIAL):
    raise ValueError('SHUNIU_SERIAL must be exactly 12 hexadecimal digits')
APP = dict(idVendor=VID, idProduct=PID, serial=SERIAL, product='Shuniu')
ROM = dict(idVendor='303a', idProduct='1001', serial=bytes.fromhex(SERIAL).hex(':').upper())


def interface(identity):
    matches = []
    for device in USB.glob('[0-9]*-*'):
        if ':' in device.name:
            continue
        try:
            if all((device/key).read_text().strip() == val for key, val in identity.items()):
                matches.append(device)
        except OSError:  # unrelated device or disconnected while enumerating
            continue
    if len(matches) != 1:
        raise ValueError(f'Expected one matching S3, found {len(matches)}')
    device = matches[0]
    return device / (device.name + ':1.0')


def boot_port():
    iface = interface(ROM)
    nodes = list(iface.glob('tty/ttyACM*'))
    if len(nodes) != 1:
        raise ValueError('Expected one bootloader tty')
    node = nodes[0]
    port = Path('/dev') / node.name
    if (not port.is_char_device() or
            (Path('/sys/class/tty') / node.name / 'device').resolve(strict=True) != iface.resolve(strict=True) or
            port.stat().st_rdev != os.makedev(*map(int, (node/'dev').read_text().split(':')))):
        raise ValueError('Bootloader port changed')
    return port


if __name__ == '__main__':
    try:
        if sys.argv[1:] == ['boot-port']:
            print(boot_port())
        elif sys.argv[1:] == ['keyboard']:
            names = interface(APP).glob('*/input/input*/name')
            if not any(n.read_text().strip().endswith(APP['product'] + ' Keyboard') for n in names):
                raise ValueError('Receiver keyboard not ready')
        else:
            raise SystemExit('Usage: receiver_usb.py boot-port|keyboard')
    except (OSError, ValueError) as err:
        raise SystemExit(str(err))
