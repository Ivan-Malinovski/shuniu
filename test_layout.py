# SPDX-License-Identifier: MIT
from types import SimpleNamespace as NS
import unittest
from pathlib import Path
from tools.layout import cells, game_keys, header, profile, read_layers


def binding(label, usage, param='param1'):
    return NS(controller=NS(labels=[label]), data={param: 0x70000 + usage})


class LayoutTest(unittest.TestCase):
    def test_presets(self):
        for name, n in [('corne36', 36), ('corne42', 42), ('lily58', 58),
                        ('sofle60', 60), ('ferris34', 34)]:
            c = cells(name)
            self.assertEqual(len(c), n)
            self.assertEqual(sum(side for side, _, _ in c), n//2)
            self.assertTrue(all(0 <= x < 6 and 0 <= y < 5 for _, x, y in c))
        self.assertEqual([i for i, cell in enumerate(cells('lily58')) if cell[0]],
                         [i for i in range(58) if (i%12 >= 6 if i < 36 else 43 <= i < 50 or i >= 54)])

    def test_custom(self):
        self.assertEqual([p[0] for p in cells([1, [1, 2]])], [0, 1, 0, 1, 1])
        self.assertEqual(len(cells([64])), 128)
        for bad in ['other', [], [-1], [True], [[0, 0]], [[2, 0]], [65], [[1, 1, 1]]]:
            with self.assertRaises(ValueError):
                cells(bad)

    def test_games(self):
        keys = [binding('kp', 26), binding('mt', 4, 'param2'), binding('lt', 44, 'param2'),
                binding('kp', 22), binding('kp', 7), binding('macro', 225)]
        self.assertEqual(game_keys(keys, cells([3])), [0, 1, 255, 255, 255, 2])

    def test_layer_checks(self):
        keys = [binding('kp', 26)] * 4
        layer = NS(status='okay', name='lower_layer', props={'bindings': NS(val=keys)})
        edt = NS(compat2okay={'zmk,keymap': [NS(children={'lower': layer})]})
        self.assertIn('"LOWER LAYER"', header(cells([2]), read_layers(edt, 4, 0)))
        for n in [3, 5]:
            with self.assertRaisesRegex(ValueError, 'bindings'):
                read_layers(edt, n, 0)
        layer.props['sensor-bindings'] = NS(val=[keys[0]])
        with self.assertRaisesRegex(ValueError, 'sensor bindings'):
            read_layers(edt, 4, 0)

    def test_examples(self):
        for name, count in [('corne42', 42), ('lily58', 58)]:
            pos, *_ = profile(Path(f'examples/layouts/{name}.json'))
            self.assertEqual(len(pos), count)
