import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

import desktop_usb as usb
import desktop_start
import local_ipc
import host

BOARD = usb.Board(0x1209, 1, '0123456789AB')
ROW = dict(product_string=usb.PRODUCT, vendor_id=BOARD.vid, product_id=BOARD.pid,
           serial_number=BOARD.serial, usage_page=0xff58, usage=1, path=b'panel')


class Transport(unittest.TestCase):
    def setUp(self):
        tmp = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.object(Path,"home",return_value=Path(tmp)))

    def test_collection(self):
        rows = [ROW, dict(ROW,usage_page=1),dict(ROW,usage=2),dict(ROW,serial_number=None),
                dict(ROW,product_string='unrelated'),dict(ROW,vendor_id=0x2fe3)]
        self.assertEqual(list(usb.candidates(rows)), [(BOARD,b'panel')])

    def test_ambiguity(self):
        for rows in [[], [(BOARD,b'a'),(BOARD,b'b')]]:
            with patch('desktop_usb.discover',return_value=rows), self.assertRaises(ValueError):
                usb.transmit(BOARD, [b'T'])

    def test_mac_and_windows(self):
        for platform in ['win32','darwin']:
            hid, lib = Mock(), Mock()
            hid.__file__ = 'fake'
            hid.enumerate.return_value = [ROW,ROW]
            lib.hid_init.return_value = lib.hid_darwin_get_open_exclusive.return_value = 0
            dev = hid.device.return_value
            dev.get_product_string.return_value = usb.PRODUCT
            dev.get_serial_number_string.return_value = BOARD.serial
            dev.send_feature_report.return_value = 64
            with patch.dict(sys.modules, hid=hid),patch('ctypes.CDLL',return_value=lib),patch('sys.platform',platform):
                usb.transmit(BOARD,[b'P\5'])
                dev.send_feature_report.assert_called_once_with((usb.MAGIC+b'P\5').ljust(64,b'\0'))
                dev.close.assert_called_once()
                if platform == 'darwin':
                    lib.hid_darwin_set_open_exclusive.assert_called_once_with(0)
                    lib.hid_darwin_get_open_exclusive.return_value = 1
                    with self.assertRaises(OSError):
                        usb.transmit(BOARD,[b'P\0'])
                    dev.open_path.assert_called_once_with(b'panel')
                    lib.hid_darwin_get_open_exclusive.return_value = 0
                dev.send_feature_report.return_value = 63
                with self.assertRaises(OSError):
                    usb.transmit(BOARD,[b'H'])
                with self.assertRaises(ValueError):
                    usb.transmit(BOARD,[b'BDOWNLOAD'])
                dev.get_serial_number_string.return_value = '000000000000'
                with self.assertRaises(ValueError):
                    usb.transmit(BOARD,[b'P\0'])
                self.assertEqual(dev.send_feature_report.call_count,2)

    @unittest.skipIf(os.name=='nt','Unix sockets')
    def test_private_socket(self):
        with tempfile.TemporaryDirectory() as tmp, patch('sys.platform','darwin'):
            path = Path(tmp)/'private'/'test'
            with local_ipc.listen(str(path), 8) as sock:
                local_ipc.send(str(path), b'test')
                self.assertEqual(local_ipc.receive(sock,8),b'test')
                local_ipc.send(str(path), b'over limit')
                self.assertEqual(local_ipc.receive(sock,8),b'')
            path.parent.chmod(0o755)
            with self.assertRaises(PermissionError):
                local_ipc.listen(str(path),8)

    @unittest.skipIf(os.name=='nt','Unix startup files')
    def test_login(self):
        for platform in ['darwin','linux']:
            with tempfile.TemporaryDirectory() as tmp, patch('sys.platform',platform), \
                    patch('desktop_start.location',return_value=Path(tmp)/'start'):
                desktop_start.configure(True)
                self.assertTrue(desktop_start.enabled())
                self.assertIn(b'--tray',desktop_start.location().read_bytes())
                desktop_start.configure(False)
                self.assertFalse(desktop_start.enabled())


class DesktopTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from PySide6.QtWidgets import QApplication
        cls.app = QApplication.instance() or QApplication([])

    def test_telemetry(self):
        import desktop
        dashboard = desktop.Dashboard()
        opts = dict(herdr=False,agents=False,cards=True)
        with patch.object(dashboard,'metrics',return_value=(10,20,255)), patch.object(host,'herdr') as herdr, \
             patch.object(usb,'transmit') as send, patch('desktop.sample') as sample:
            desktop.send_update(BOARD,dashboard.collect(opts,[]),b'C\x01TEST')
            sample.assert_not_called()
            herdr.assert_not_called()
            packets = send.call_args.args[1]
            self.assertEqual(packets[0],host.report(None,[0,0],(10,20,255)))
            self.assertEqual([x[:1] for x in packets], [b'H',b'T',b'C'])

    def test_pipe(self):
        from PySide6.QtNetwork import QLocalSocket
        import uuid
        name = 'shuniu-test-'+uuid.uuid4().hex
        server = local_ipc.Pipe(name, 10)
        try:
            if os.name == 'nt':
                import subprocess
                writer = subprocess.Popen([sys.executable, '-c',
                    'import sys,local_ipc;local_ipc.send(sys.argv[1],b"hello")', server.server.fullServerName()])
                self.addCleanup(writer.wait, timeout=5)
                self.addCleanup(writer.kill)
            else:
                client = QLocalSocket()
                client.connectToServer(name)
                self.assertTrue(client.waitForConnected(500))
                client.write(b'hello\n')
                client.flush()
            for i in range(1000):
                self.app.processEvents()
                if server.queue:
                    break
                import time
                time.sleep(.005)
            if os.name == 'nt':
                self.assertEqual(writer.wait(timeout=2), 0)
            self.assertEqual(local_ipc.receive(server,10),b'hello')
        finally:
            server.close()

    def test_optional_listener_and_priority(self):
        import desktop
        from concurrent.futures import Future
        self.assertIsNone(desktop.listener(Mock(side_effect=PermissionError())))
        window = desktop.Desktop(self.app,offline=True)
        self.addCleanup(window.pool.shutdown)
        self.addCleanup(window.telemetry.shutdown)
        window.set_board(BOARD)
        window.collecting = Future()  # simulate a stuck Herdr query
        with patch.object(usb,'transmit') as send:
            window.request(b'P\5')
            window.future.result(timeout=1)
            send.assert_called_once_with(BOARD,[b'P\5'])
            self.assertFalse(window.collecting.done())

    def test_command_retry_bound(self):
        import desktop
        window = desktop.Desktop(self.app,offline=True)
        self.addCleanup(window.pool.shutdown)
        self.addCleanup(window.telemetry.shutdown)
        window.set_board(BOARD)
        window.next_update = float('inf')
        with patch.object(usb,'transmit',side_effect=OSError()) as send:
            window.request(b'P\5')
            for i in range(3):
                self.assertIsInstance(window.future.exception(timeout=1),OSError)
                window.tick()
            self.assertEqual(send.call_count,3)
            self.assertFalse(window.actions)
            self.assertTrue(window.action_failed)
