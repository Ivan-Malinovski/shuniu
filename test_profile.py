import unittest
from tools.make_profile import profile


class ProfileTests(unittest.TestCase):
    def test_order_and_no_migration(self):
        data = profile('C2:11:22:33:44:55', 'FF:11:22:33:44:56')
        self.assertIn('0x55, 0x44, 0x33, 0x22, 0x11, 0xc2', data)
        self.assertNotIn('REMAP', data)

    def test_invalid_or_duplicate(self):
        left = 'C2:11:22:33:44:55'
        for bad in [left.lower(), '12:11:22:33:44:55', 'invalid',
                    'C0:00:00:00:00:00', 'FF:FF:FF:FF:FF:FF']:
            with self.assertRaises(ValueError):
                profile(left, bad)
