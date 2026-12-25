"""Shuniu cards v1: local JSON datagrams, no plugin code inside the companion."""
import argparse
import json
import re
import local_ipc
import time

ADDRESS = local_ipc.address('shuniu-cards')


def validate(obj):
    if not isinstance(obj, dict) or type(obj.get('v')) is not int or obj['v'] != 1:
        raise ValueError('Expected v:1')
    name, text, ttl = obj.get('id'), obj.get('text'), obj.get('ttl', 60)
    if not isinstance(name, str) or not re.fullmatch('[a-z0-9_-]{1,24}', name):
        raise ValueError('Invalid card id')
    # Reserved media extension; ordinary v1 cards keep their original limits.
    media = name == 'now-playing' and isinstance(text, str) and re.fullmatch(
        r'[A-Za-z0-9 ]{1,9}:[A-Za-z0-9 .:%+-]{1,34}', text)
    if not media and (not isinstance(text, str) or not re.fullmatch(r'[A-Za-z0-9 .:%+-]{0,20}', text)
                      or (text and not text.strip())):
        raise ValueError('Use up to 20 letters, digits, spaces or .:%+-')
    if type(ttl) is not int or not 10 <= ttl <= 3600:
        raise ValueError('TTL must be 10..3600 seconds')
    return name, text.upper(), ttl


def publish(name, text, ttl=60, *, address=ADDRESS):
    obj = dict(v=1, id=name, text=text, ttl=ttl)
    validate(obj)
    local_ipc.send(address, json.dumps(obj).encode())


class Cards:
    def __init__(self, address=ADDRESS):
        self.rows = {}
        self.started = None
        self.sock = local_ipc.listen(address, 512)

    def poll(self):
        now = time.monotonic()
        self.rows = {k: v for k, v in self.rows.items() if v[1] > now}
        for _ in range(32):
            msg = local_ipc.receive(self.sock, 512)
            if msg is None:
                break
            try:
                name, text, ttl = validate(json.loads(msg.decode('utf-8')))
            except (ValueError, RecursionError):
                continue
            if not text:
                self.rows.pop(name, None)
            elif name in self.rows or len(self.rows) < 8:
                self.rows[name] = (text, now + ttl)
        if not self.rows:
            if self.started is None:
                return None
            self.started = None
            return b'C\x01'
        if self.started is None:
            self.started = now
        # Alternate eight seconds of normal status with eight of a card.
        slot = int((now - self.started) // 8)
        text = ''
        if slot % 2 == 0:
            name, (text, _) = list(self.rows.items())[(slot // 2) % len(self.rows)]
            if name == 'now-playing' and re.fullmatch(r'[A-Z0-9 ]{1,9}:[A-Z0-9 .:%+-]{1,34}', text):
                return b'C\x02' + text.encode('ascii')
        return b'C\x01' + text.encode('ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('id')
    parser.add_argument('text', help='Empty string clears this card')
    parser.add_argument('--ttl', type=int, default=60)
    args = parser.parse_args()
    try:
        publish(args.id, args.text, args.ttl)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
