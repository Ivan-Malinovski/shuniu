"""One explicit USB identity for firmware, hidraw discovery and udev."""
import os
import re
import sys


def identity():
    choice = os.getenv('SHUNIU_USB', '').lower()
    if choice == 'test':
        # https://pid.codes/1209/0001/ — shared private test ID, never ship.
        return '1209', '0001'
    if not re.fullmatch('[0-9a-f]{4}:[0-9a-f]{4}', choice):
        raise ValueError('Set SHUNIU_USB=test (in-house only) or an authorized VID:PID')
    vid, pid = choice.split(':')
    if vid in ('0000', 'ffff', '2fe3') or choice in ('1209:0001', '303a:1001'):
        raise ValueError('Reserved identity; use test for private testing only')
    return vid, pid


if __name__ == '__main__':
    try:
        vid, pid = identity()
    except ValueError as exc:
        sys.exit(str(exc))
    if os.environ['SHUNIU_USB'].lower() == 'test':
        print('Shared USB test ID: private testing only. Do not distribute.', file=sys.stderr)
    if sys.argv[1:] == ['--rules']:
        from receiver_usb import SERIAL, ROM
        for subsystem, v, p, serial in [('hidraw', vid, pid, SERIAL),
                                        ('tty', '303a', '1001', ROM['serial'])]:
            print(f'SUBSYSTEM=="{subsystem}", ATTRS{{idVendor}}=="{v}", '
                  f'ATTRS{{idProduct}}=="{p}", ATTRS{{serial}}=="{serial}", TAG+="uaccess"')
    else:
        print(vid, pid)
