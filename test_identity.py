import os
import unittest
from unittest.mock import patch
from usb_identity import identity


class IdentityTests(unittest.TestCase):
    def test_reserved(self):
        for choice in ('', '2FE3:0007', '303a:1001', '1209:0001', 'g123:0'):
            with patch.dict(os.environ, SHUNIU_USB=choice), self.assertRaises(ValueError):
                identity()

    def test_opt_in(self):
        with patch.dict(os.environ, SHUNIU_USB='test'):
            self.assertEqual(identity(), ('1209', '0001'))
