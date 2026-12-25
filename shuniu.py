"""Shuniu control protocol v1. JSON stdout. No keyboard injection or flashing."""
import argparse
import hashlib
import json
import secrets
import struct
import sys
import time

import desktop_usb as usb

MODES = ['performance', 'balanced', 'endurance', 'adaptive']
COMMANDS = {
    'page': ('P', ['home','agents','system','layers','typing','touchpad']),
    'menu': ('U', ['settings','pages','rotation','links','battery','receiver','bluetooth','storage','power']),
    'buttons': ('V', ['hide','show']), 'pet': ('K', ['cat','silver']),
    'rotate': ('R', ['0','90','180','270']), 'power': ('W', MODES),
}
READS = ['devices','status','policy','performance','schema']


class Failure(Exception):
    def __init__(self, code, message, **info):
        self.code, self.info = code, dict(error=message, **info)


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise Failure(2, message)


def selector(board):
    key = f'{board.vid:04x}:{board.pid:04x}:{board.serial}'
    return hashlib.sha256(key.encode()).hexdigest()[:16]


def status(data):
    out = {'uptime_ms': struct.unpack_from('<I',data,12)[0]}
    for i, side in enumerate(('left','right')):
        up = bool(data[7] & (1<<i))
        level = data[8+i]
        dbm = struct.unpack_from('b',data,10+i)[0]
        out[side] = dict(connected=up, battery_pct=level if up and level<=100 else None,
                         rssi_dbm=dbm if up and dbm!=127 else None,
                         subscribed=up and struct.unpack_from('<i',data,40+4*i)[0]==1,
                         frames=struct.unpack_from('<I',data,48+4*i)[0],
                         presses=struct.unpack_from('<I',data,56+4*i)[0])
    return out


def policy(data):
    if data[7:9] != b'Q\1' or not 1<=data[9]<=3:
        raise Failure(5,'Power protocol v1 unavailable')
    out = dict(profile=MODES[data[9]-1], requested_latency=data[12])
    if data[14]>=4 and data[15]==4 and data[9] in (2,3):
        out.update(profile='adaptive',sleep_armed=data[9]==3,phase={30:'active',60:'eco',120:'idle'}.get(data[12],'unknown'))
    for i, side in enumerate(('left','right')):
        interval, latency = struct.unpack_from('<HH',data,16+i*4)
        ack = data[10+i]
        up = bool(data[24] & (1<<i))
        state = ('offline' if not up else 'applied' if ack==data[9] else
                 {253:'discovery',254:'legacy',255:'retry'}.get(ack,'pending'))
        out[side] = dict(state=state, interval_ms=interval*1.25 if up and interval else None,
                         latency=latency if up and interval else None)
    return out


def execute(argv):
    parser = Parser(description=__doc__,allow_abbrev=False)
    parser.add_argument('command', choices=READS+list(COMMANDS))
    parser.add_argument('value',nargs='?',help='Run schema for allowed values')
    parser.add_argument('--device',help='ID from devices; mandatory for writes')
    parser.add_argument('--dry-run',action='store_true',help='Validate a write offline')
    parser.add_argument('--wait',type=int,help='Power only: seconds to wait for both ACKs (1-120)')
    parser.add_argument('--save',action='store_true',help='Persist rotation; power is always persistent')
    args = parser.parse_args(argv)
    cmd = args.command
    if args.save and cmd!='rotate' or args.wait is not None and (not 1<=args.wait<=120 or cmd!='power'):
        parser.error('Invalid option for command or timeout out of range')
    if cmd in READS and (args.value is not None or args.dry_run):
        parser.error('Read commands take no value or --dry-run')
    if cmd=='schema':
        return dict(read=READS,write={k:v for k,(_,v) in COMMANDS.items()})
    if cmd in COMMANDS:
        op, choices = COMMANDS[cmd]
        if args.value not in choices:
            parser.error('Expected one of: '+', '.join(choices))
        packet = op.encode()+bytes([choices.index(args.value)+(cmd=='power')])
        if cmd=='rotate':
            packet += bytes([args.save])
        result = dict(command=cmd,value=args.value,persistent=cmd=='power' or args.save)
        if args.dry_run:
            return dict(result,delivery='dry-run')
        if not args.device:
            parser.error('Select --device using devices before writing')
    rows = list(dict.fromkeys(usb.discover()))
    if cmd=='devices':
        return dict(devices=[dict(id=selector(b),vid=f'{b.vid:04x}',pid=f'{b.pid:04x}') for b,_ in rows])
    matches = [b for b,_ in rows if args.device is None or selector(b)==args.device]
    if len(matches)!=1:
        raise Failure(3,'Need exactly one matching receiver',matches=len(matches))
    board, = matches
    if cmd=='status':
        return status(usb.query(board,b'D'))
    if cmd=='performance':
        data = usb.query(board,b'F')
        return dict(zip(('last_pixels','last_us','transfers'),struct.unpack_from('<III',data,8)))
    if cmd in ('policy','power'):
        data = usb.query(board,b'Q')
        state = policy(data)
        if cmd=='policy':
            return state
        if packet[1]==4 and data[14]<4:
            raise Failure(5,'Adaptive unavailable; update receiver')
        if data[13]!=1:
            raise Failure(5,'Power receipts unavailable; update receiver')
        token = secrets.token_bytes(3)
        if token == data[29:32] or token == bytes(3):
            token = bytes([token[0]^1])+token[1:]
        packet += token
    usb.transmit(board,[packet])
    if not args.wait:
        return dict(result,delivery='sent')
    deadline = time.monotonic()+args.wait
    while True:
        data = usb.query(board,b'Q')
        state = policy(data)
        ours = data[29:32]==token and data[28]&127==packet[1]
        if ours and data[28]&128:
            raise Failure(7,'Receiver could not save profile',policy=state)
        if ours and state['profile']==args.value and all(state[s]['state']=='applied' for s in ('left','right')):
            return dict(result,delivery='confirmed',policy=state)
        if time.monotonic()>=deadline:
            raise Failure(6,'Not confirmed; setting may still apply',policy=state)
        time.sleep(.5)


def main(argv=None):
    try:
        payload, code = execute(argv), 0
    except Failure as exc:
        payload, code = exc.info, exc.code
    except (OSError,ValueError,RuntimeError,ImportError,struct.error) as exc:
        payload, code = dict(error='Check receiver, HID permissions, firmware and dependencies',kind=type(exc).__name__),4
    print(json.dumps(dict(v=1,ok=not code,**payload),sort_keys=True))
    return code


if __name__=='__main__':
    sys.exit(main())
