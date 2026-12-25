"""Exercise the watcher in a private fixture; no real discovery, reboot or write."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class FlashTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = root = Path(tmp.name)
        for name in ('watch-flash.sh', 'usb_identity.py', 'central.sh'):
            shutil.copy(name, root)
        self.image = root / 'work/central/zephyr/zmk.bin'
        self.image.parent.mkdir(parents=True)
        self.image.write_bytes(b'approved')
        self.digest = hashlib.sha256(self.image.read_bytes()).hexdigest()
        self.receipt = root / 'work/central/shuniu.build'
        self.receipt.write_text(self.digest + ' 1209 0001\n')
        (root / 'port').touch()
        (root / 'receiver_usb.py').write_text('''import sys, pathlib
pathlib.Path('discovery').touch()
if sys.argv[1] == 'boot-port': print('port')
''')
        (root / 'panelctl.py').write_text("from pathlib import Path; Path('reboot').touch()")
        tool = root / 'work/venv/bin/esptool'
        tool.parent.mkdir(parents=True)
        tool.write_text('#!/bin/bash\ncat "${!#}" > written\n')
        tool.chmod(0o700)

    def invoke(self, *args):
        return subprocess.run(['bash','watch-flash.sh',*args], cwd=self.root, timeout=4,
            env=dict(os.environ,SHUNIU_USB='test',SHUNIU_SERIAL='0123456789AB'),
            capture_output=True)

    def test_bad_approval(self):
        for args in [(), ('bad',), ('0'*64,), (self.digest, 'extra')]:
            self.assertNotEqual(self.invoke('--flash', *args).returncode, 0)
        self.assertFalse((self.root / 'discovery').exists())

    def test_failed_build(self):
        self.assertNotEqual(subprocess.run(['bash','central.sh'], cwd=self.root,
                                           capture_output=True).returncode, 0)
        self.assertNotEqual(self.invoke('--flash',self.digest).returncode, 0)
        self.assertFalse((self.root / 'reboot').exists())

    def test_swap_while_waiting(self):
        (self.root / 'panelctl.py').write_text("from pathlib import Path; Path('work/central/zephyr/zmk.bin').write_bytes(b'changed')")
        self.assertNotEqual(self.invoke('--flash', self.digest).returncode, 0)
        self.assertEqual(self.image.read_bytes(), b'changed')
        self.assertFalse((self.root / 'written').exists())

    def test_watch_then_approved(self):
        self.assertEqual(self.invoke().returncode, 0)
        self.assertFalse((self.root / 'reboot').exists())
        result = self.invoke('--flash',self.digest)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.root / 'written').read_bytes(), b'approved')
