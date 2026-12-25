"""Shuniu cards v1: local JSON datagrams, no plugin code inside the companion."""
import json
import re
import local_ipc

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
