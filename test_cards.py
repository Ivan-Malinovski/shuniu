import socket
import unittest
import json
import shuniu_cards as cards


class TestCards(unittest.TestCase):
    def setUp(self):
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
        self.addCleanup(sock.close)
        sock.bind(b'')
        sock.settimeout(1)
        self.sock = sock

    def send(self, name, text):
        cards.publish(name, text, address=self.sock.getsockname())

    def test_sender(self):
        for text in ('3 open', ''):
            self.send('todo', text)
            self.assertEqual(json.loads(self.sock.recv(512)),
                             dict(v=1, id='todo', text=text, ttl=60))

    def test_media(self):
        from examples.now_playing import frames, source
        self.assertEqual(source('brave.instance', {'xesam:url': 'https://www.youtube.com/a'}), 'YOUTUBE')
        self.assertEqual(source('brave.instance', {'xesam:url': 'https://notyoutube.com/a'}), 'BRAVE')
        self.assertEqual(source('plasma-browser-integration', {}), 'BROWSER')
        self.assertEqual(frames('A' * 40, '', 'YOUTUBE'), ['YOUTUBE:' + 'A'*34, 'YOUTUBE:' + 'A'*6])
        line = 'ABCDEFGHI:' + 'A'*34
        self.send('now-playing', line)
        self.assertEqual(json.loads(self.sock.recv(512))['text'], line)
        with self.assertRaises(ValueError):
            self.send('now-playing', line + 'A')

    def test_invalid(self):
        for text in ('\x00', 'A' * 21, 'abc\n', '   '):
            with self.assertRaises(ValueError):
                self.send('todo', text)
