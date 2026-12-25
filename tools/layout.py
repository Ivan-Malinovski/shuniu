#!/usr/bin/env python3
"""Build a position-only ZMK central overlay and derive UI data from Zephyr's EDT."""
import argparse
import json
from pathlib import Path
import re
import sys

# Left/right key counts per row, in binding order (outside to inside on left).
PRESETS = {
    'lily58': [6, 6, 6, 7, 4], 'corne42': [6, 6, 6, 3],
    'corne36': [5, 5, 5, 3], 'ferris34': [5, 5, 5, 2],
    'sofle60': [6, 6, 6, 7, 5],
}


def cells(layout):
    rows = PRESETS.get(layout) if isinstance(layout, str) else layout
    if not isinstance(rows, list) or not rows:
        raise ValueError('expected rows or one of: ' + ', '.join(PRESETS))
    result = []
    for r, row in enumerate(rows):
        pair = [row, row] if type(row) is int else row
        if not isinstance(pair, list) or len(pair) != 2 or not all(
                type(n) is int and 0 <= n <= 128 for n in pair) or not sum(pair):
            raise ValueError('use positive row widths or [left, right] counts')
        for side, width in enumerate(pair):
            for i in range(width):
                col = width - 1 - i if side else i
                # Fit any row to the six columns of Shunya's miniature keyboard.
                result.append((side, min(5, col + max(0, 6-width)), min(4, r + max(0, 5-len(rows)))))
    if len(result) > 128 or len({c[0] for c in result}) != 2:
        raise ValueError('need two halves and at most 128 positions')
    return result


def profile(path):
    obj = json.loads(path.read_text())
    if not isinstance(obj, dict) or set(obj) - {'layout', 'keymap', 'encoders', 'triggers'}:
        raise ValueError('expected layout, keymap and optional encoders, triggers')
    name = obj.get('keymap')
    if not isinstance(name, str) or not name.endswith('.keymap'):
        raise ValueError('specify a .keymap file')
    keymap = (path.parent / name).absolute()
    if not keymap.is_file() or re.search(r'["\\\r\n]', str(keymap)):
        raise ValueError('invalid or missing keymap file')
    enc, triggers = obj.get('encoders', 0), obj.get('triggers', 40)
    if type(enc) is not int or not 0 <= enc <= 2 or type(triggers) is not int or not 1 <= triggers <= 255:
        raise ValueError('expected 0–2 encoders and 1–255 triggers')
    return cells(obj.get('layout')), keymap, enc, triggers


def overlay(count, keymap, enc, triggers):
    # The peripherals already applied their matrix transforms. Preserve position i.
    nodes = ''.join(f'encoder{i}: encoder-{i} {{ status = "disabled"; }};\n' for i in range(enc))
    if enc:
        refs = ' '.join(f'&encoder{i}' for i in range(enc))
        nodes += f'''sensors: sensors {{ compatible = "zmk,keymap-sensors";
            sensors = <{refs}>; triggers-per-rotation = <{triggers}>; }};'''
    return f'''/ {{
    chosen {{ zmk,physical-layout = &shuniu_layout; }};
    shuniu_layout: layout {{ compatible = "zmk,physical-layout";
        display-name = "Split"; transform = <&shuniu_transform>; }};
    shuniu_transform: transform {{ compatible = "zmk,matrix-transform";
        rows = <1>; columns = <{count}>; map = <{' '.join(map(str, range(count)))}>; }};
    {nodes}
}};
#include "{keymap}"
'''


def read_layers(edt, count, enc):
    maps = edt.compat2okay.get('zmk,keymap', [])
    if len(maps) != 1:
        raise ValueError('expected one enabled zmk,keymap')
    layers = []
    for node in maps[0].children.values():
        if node.status != 'okay':
            continue
        keys = node.props['bindings'].val
        sensors = node.props.get('sensor-bindings')
        if len(keys) != count or not all(keys):
            raise ValueError(f'{node.name}: expected {count} bindings, got {len(keys)}; use &none for gaps')
        if sensors and len(sensors.val) != enc:
            raise ValueError(f'{node.name}: expected {enc} sensor bindings, got {len(sensors.val)}')
        title = node.props.get('display-name') or node.props.get('label')
        label = re.sub('[^A-Z0-9 ]', ' ', (title.val if title else node.name).upper()).strip()
        layers.append((label or f'LAYER {len(layers)}', keys))
    if not 1 <= len(layers) <= 32:
        raise ValueError('expected 1–32 enabled layers')
    return layers


def game_keys(bindings, positions):
    # USB keyboard usages: W A S D left Shift Space. Ignore opaque behaviors.
    usages = [26, 4, 22, 7, 225, 44]
    result = [255] * len(usages)
    for i, binding in enumerate(bindings):
        if positions[i][0] != 0:
            continue
        labels = binding.controller.labels
        param = 'param1' if 'kp' in labels else 'param2' if {'mt','lt'}.intersection(labels) else None
        code = binding.data.get(param, 0) - 0x70000
        if code in usages and result[usages.index(code)] == 255:
            result[usages.index(code)] = i
    return result


def header(positions, layers):
    games = game_keys(layers[0][1], positions)
    labels = ', '.join(f'"{label[:19]}"' for label, _ in layers)
    coords = ', '.join('{%d,%d,%d}' % cell for cell in positions)
    return f'''#pragma once
#define LAYOUT_COUNT {len(positions)}
static const uint8_t layout_cells[LAYOUT_COUNT][3] = {{{coords}}};
static const uint8_t slap_keys[6] = {{{', '.join(map(str, games))}}};
static const char *const layout_names[] = {{{labels}}};
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('profile', type=Path)
    parser.add_argument('--stage', choices=['overlay','header'])
    args = parser.parse_args()
    positions, path, enc, triggers = profile(args.profile)
    build = Path('work/central')
    print(f'Layout: {len(positions)} positions, {enc} encoders')
    if args.stage == 'overlay':
        (build / 'layout.overlay').write_text(overlay(len(positions), path, enc, triggers))
    elif args.stage == 'header':
        # Only load the EDT produced by the local Zephyr configure step.
        import pickle
        sys.path.insert(0, 'work/zephyr/scripts/dts/python-devicetree/src')
        with (build / 'zephyr/edt.pickle').open('rb') as f:
            layers = read_layers(pickle.load(f), len(positions), enc)
        (build / 'layout_generated.h').write_text(header(positions, layers))
        print(f'Checked {len(layers)} layers')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError) as exc:
        sys.exit(f'Layout: {exc}')
