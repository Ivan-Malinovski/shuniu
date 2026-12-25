import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import receiver_usb as usb


class Discovery(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        swap = patch.object(usb, 'USB', self.root)
        swap.start()
        self.addCleanup(swap.stop)

    def attach(self, name, identity):
        device = self.root / name
        device.mkdir()
        for key, value in identity.items():
            (device / key).write_text(value + '\n')
        return device / (name + ':1.0')

    def test_move_and_duplicate(self):
        old = self.attach('3-4', usb.APP)
        self.assertEqual(usb.interface(usb.APP), old)
        new = self.attach('1-2.3', usb.APP)
        with self.assertRaises(ValueError):
            usb.interface(usb.APP)
        (old.parent / 'serial').unlink()
        self.assertEqual(usb.interface(usb.APP), new)

    def test_bootloader_identity(self):
        self.attach('3-4', dict(usb.ROM, serial='other'))
        with self.assertRaises(ValueError):
            usb.boot_port()
        iface = self.attach('3-1.4', dict(idVendor='303a', idProduct='1001', serial=':'.join(usb.SERIAL[i:i+2] for i in range(0,12,2))))
        tty = iface / 'tty/ttyACM8'
        tty.mkdir(parents=True)
        (tty / 'dev').write_text('166:8')
        with patch.object(Path, 'is_char_device', return_value=True), \
             patch.object(Path, 'resolve', return_value=iface) as resolve, \
             patch.object(Path, 'stat', return_value=type('Stat', (), {'st_rdev':usb.os.makedev(166,8)})):
            self.assertEqual(usb.boot_port(), Path('/dev/ttyACM8'))
            resolve.side_effect = [self.root / 'other', iface]
            with self.assertRaises(ValueError):
                usb.boot_port()
