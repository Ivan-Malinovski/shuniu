import contextlib
import io
import json
import struct
import unittest
from unittest.mock import patch
import shuniu as cli

board = cli.usb.Board(0x1209, 1, '0123456789AB')
selector = ['--device', cli.selector(board)]


def response(mode=1, ack=1):
    data = bytearray(64)
    data[:13] = cli.usb.MAGIC+bytes([81,1,mode,ack,ack,30])
    data[13] = 1
    data[24] = 3
    data[28:32] = bytes([mode])+b'abc'
    return data


class Commands(unittest.TestCase):
    def run_cli(self, code, args):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            self.assertEqual(cli.main(args), code)
        self.assertNotIn(board.serial,output.getvalue())
        result = json.loads(output.getvalue())
        self.assertEqual(result['ok'],code==0)
        return result

    def setUp(self):
        self.discover = self.enterContext(patch.object(cli.usb,'discover',return_value=[(board,b'a')]))
        self.send = self.enterContext(patch.object(cli.usb,'transmit'))
        self.query = self.enterContext(patch.object(cli.usb,'query',return_value=response()))

    def test_safety(self):
        for args in [['page','home'],['raw','boot'],['power','4'],['menu','power','--wait','2']]:
            self.run_cli(2,args)
        for cmd,(_,values) in cli.COMMANDS.items():
            for value in values:
                self.run_cli(0,[cmd,value,'--dry-run'])
        self.discover.assert_not_called()
        self.discover.return_value = [(board,b'a'),(board,b'b')]
        self.run_cli(3,selector+['page','touchpad'])
        self.send.assert_not_called()

    def test_commands(self):
        self.run_cli(0,['devices'])
        for args,packet in [(['page','touchpad'],b'P\5'),(['menu','power'],b'U\x08'),
                            (['rotate','270','--save'],b'R\3\1')]:
            self.run_cli(0,selector+args)
            self.send.assert_called_with(board,[packet])

    def test_policy(self):
        self.enterContext(patch.object(cli.secrets,'token_bytes',return_value=b'abc'))
        initial = response()
        initial[29:32] = bytes(3)
        self.query.side_effect = [initial,response(2,2)]
        result = self.run_cli(0,selector+['power','balanced','--wait','5'])
        self.assertEqual(result['delivery'],'confirmed')
        self.send.assert_called_once_with(board,[b'W\2abc'])
        self.query.side_effect = [response(),response(2,254)]
        with patch.object(cli.time,'monotonic',side_effect=[0,6]):
            result = self.run_cli(6,selector+['power','balanced','--wait','5'])
            self.assertEqual(result['policy']['left']['state'],'legacy')
        self.query.side_effect = [bytes(64)]
        self.run_cli(5,selector+['power','endurance'])
        self.assertEqual(self.send.call_count,2)

    def test_adaptive(self):
        self.query.side_effect = [response()]
        self.run_cli(5,selector+['power','adaptive'])
        self.send.assert_not_called()
        report = response(3,3)
        report[14:16] = bytes([4,4])
        self.assertTrue(cli.policy(report)['sleep_armed'])
        report[9:12]=bytes([2,2,2])
        self.assertFalse(cli.policy(report)['sleep_armed'])
        self.assertEqual(cli.policy(report)['phase'],'active')
        report[12]=60
        self.assertEqual(cli.policy(report)['phase'],'eco')
        report[12]=120
        self.assertEqual(cli.policy(report)['phase'],'idle')
        self.assertEqual(cli.policy(report)['profile'],'adaptive')
        self.assertEqual(cli.policy(report)['right']['state'],'applied')

    def test_receipt(self):
        self.run_cli(2,['status','--wait','0'])
        old = response()
        old[29:32] = b'old'
        self.query.side_effect = [old,old]
        with patch.object(cli.time,'monotonic',side_effect=[0,6]):
            self.run_cli(6,selector+['power','performance','--wait','5'])
        failed = response()
        failed[28] |= 128
        self.query.side_effect = [old,failed]
        with patch.object(cli.secrets,'token_bytes',return_value=b'abc'):
            self.run_cli(7,selector+['power','performance','--wait','5'])

    def test_status(self):
        data = bytearray(64)
        struct.pack_into('<BBBbbI',data,7,1,81,255,-52,127,100)
        struct.pack_into('<6I',data,40,1,0,85,0,14,0)
        self.query.return_value = data
        info = self.run_cli(0,['status'])
        self.assertEqual(info['left']['presses'],14)
        self.assertTrue(info['left']['subscribed'])
        self.assertIsNone(info['right']['battery_pct'])
