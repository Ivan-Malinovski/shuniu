"""Create an untracked Shuniu profile from two static random BLE addresses."""
from pathlib import Path
import argparse
import re


def address(text):
    if not re.fullmatch(r'(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}', text):
        raise ValueError('Expected six hexadecimal bytes separated by colons')
    value = int(text.replace(':', ''), 16)
    if not (0xc00000000000 < value < 0xffffffffffff):
        raise ValueError('Expected a static random BLE address with nonconstant random bits')
    return value.to_bytes(6, 'little')


def profile(left, right):
    pair = address(left), address(right)
    if pair[0] == pair[1]:
        raise ValueError('The two halves must have different identities')
    lines = ['#pragma once', '#include <zephyr/bluetooth/addr.h>']
    for side, data in zip(('left', 'right'), pair):
        values = ', '.join(f'0x{x:02x}' for x in data)
        lines.extend([f'static const bt_addr_le_t receiver_{side} = {{',
                      '    .type = BT_ADDR_LE_RANDOM,',
                      '    .a.val = {' + values + '},', '};'])
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('left')
    parser.add_argument('right')
    args = parser.parse_args()
    target = Path(__file__).resolve().parents[1] / 'profiles/local.h'
    try:
        text = profile(args.left, args.right)
        target.parent.mkdir(exist_ok=True)
        with target.open('x') as out:
            out.write(text)
    except (ValueError, FileExistsError) as exc:
        parser.error(str(exc))
