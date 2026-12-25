import socket
import unittest
from unittest.mock import patch
import shuniu_cards as cards


class TestCards(unittest.TestCase):
    def setUp(self):
        self.receiver = cards.Cards(b'')  # Linux assigns a private test address
        self.addCleanup(self.receiver.sock.close)
        self.address = self.receiver.sock.getsockname()

    def poll(self, now):
        with patch('shuniu_cards.time.monotonic', return_value=now):
            return self.receiver.poll()

    def send(self, name, text):
        cards.publish(name, text, address=self.address)

    def test_round_trip(self):
        self.assertIsNone(self.poll(0))
        self.send('todo', '3 open')
        self.send('mail', 'Inbox: 2')
        self.assertEqual(self.poll(1), b'C\x013 OPEN')
        self.assertEqual(self.poll(9), b'C\x01')
        self.assertEqual(self.poll(17), b'C\x01INBOX: 2')
        self.send('mail', '')
        self.send('todo', '4 open')
        self.assertEqual(self.poll(18), b'C\x014 OPEN')
        self.assertEqual(self.poll(78), b'C\x01')
        self.assertIsNone(self.poll(80))

    def test_media(self):
        from examples.now_playing import frames, source
        self.assertEqual(source('brave.instance', {'xesam:url': 'https://www.youtube.com/a'}), 'YOUTUBE')
        self.assertEqual(source('brave.instance', {'xesam:url': 'https://notyoutube.com/a'}), 'BRAVE')
        self.assertEqual(source('plasma-browser-integration', {}), 'BROWSER')
        self.assertEqual(frames('A' * 40, '', 'YOUTUBE'), ['YOUTUBE:' + 'A'*34, 'YOUTUBE:' + 'A'*6])
        line = 'ABCDEFGHI:' + 'A'*34
        self.send('now-playing', line)
        self.assertEqual(self.poll(0), b'C\x02' + line.encode())
        self.assertEqual(self.poll(8), b'C\x01')
        with self.assertRaises(ValueError):
            self.send('now-playing', line + 'A')

    def test_invalid(self):
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sender:
            for msg in (b'{', b'[]', b'\xff', b'{"v":2,"id":"x","text":"hi"}',
                        b'{"v":1,"id":"x","text":"hi"}' + b' ' * 512):
                sender.sendto(msg, self.address)
        self.assertIsNone(self.poll(0))
        for text in ('\x00', 'A' * 21, 'abc\n', '   '):
            with self.assertRaises(ValueError):
                self.send('todo', text)
