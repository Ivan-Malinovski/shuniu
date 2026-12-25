#!/usr/bin/env python3
"""Local control of the JC4827W543. Uses HID feature reports only."""
import argparse
import fcntl
import os
from pathlib import Path
import struct
import time

import receiver_usb

MAGIC = b'\x07L58S3:'
def theme_palette():
    root = Path(__file__).resolve().parent/'receiver'
    theme = next(line.split('"')[1] for line in (root/'theme.h').read_text().splitlines()
                 if line.startswith('#include "themes/'))
    defines = {row[1]:row[2] for line in (root/theme).read_text().splitlines()
               if (row:=line.split(maxsplit=2)) and row[0]=='#define'}
    return tuple(int(defines[k.strip()],16) for k in defines['THEME_PALETTE'].split(','))

PALETTE = theme_palette()
PAGES = ('home','agents','system','layers','typing','touchpad')


def connect():
    iface = receiver_usb.interface(receiver_usb.APP)
    nodes = list(iface.glob(f'0003:{receiver_usb.VID.upper()}:{receiver_usb.PID.upper()}.*/hidraw/hidraw*'))
    if len(nodes) != 1:
        raise ValueError('Expected exactly one receiver interface')
    node = nodes[0]
    if b'\x06\x58\xff\x09\x01\xa1\x01\x85\x07' not in (node/'device/report_descriptor').read_bytes():
        raise ValueError('Firmware has no dashboard controls; use manual BOOT + RESET')
    dev = open('/dev/'+node.name, 'r+b', buffering=0)
    try:
        fcntl.flock(dev, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        dev.close()
        raise
    if os.fstat(dev.fileno()).st_rdev != os.makedev(*map(int,(node/'dev').read_text().split(':'))):
        dev.close()
        raise ValueError('USB device changed')
    return dev


def command(dev, op):
    # Linux x86_64 HIDIOCSFEATURE(64), HIDIOCGFEATURE(64)
    data = bytearray((MAGIC+op).ljust(64,b'\0'))
    if fcntl.ioctl(dev, 0xc0404806, data) != 64:
        raise ValueError('Short feature write')


def read(dev):
    data = bytearray(64)
    data[0] = 7
    if fcntl.ioctl(dev, 0xc0404807, data) != 64 or data[0] != 7:
        raise ValueError('Bad feature response')
    return data


def status(dev):
    command(dev,b'D')
    data = read(dev)
    if not data.startswith(MAGIC):
        raise ValueError('Unrecognized firmware')
    fields = 'links left_pct right_pct left_dbm right_dbm uptime_ms rememberedL rememberedR radio stage scan_error link_error first_drop attempts subL subR framesL framesR pressesL pressesR'
    values = struct.unpack_from('<BBBbbIBBH11i',data,7)
    print(' '.join(f'{k}={v}' for k,v in zip(fields.split(),values)),flush=True)


def decode(payload, palette=PALETTE):
    from PIL import Image
    pixels = bytearray()
    for value in payload:
        if value >> 5 >= len(PALETTE):
            raise ValueError('Invalid palette index')
        pixels.extend(bytes([value >> 5])*((value & 31)+1))
    if len(pixels) != 480*272:
        raise ValueError('Invalid frame length')
    image = Image.frombytes('P',(480,272),bytes(pixels))
    image.putpalette([c for v in palette for c in ((v>>11)*255//31,((v>>5)&63)*255//63,(v&31)*255//31)])
    return image.convert('RGB')


def screenshot(dev):
    command(dev,b'S\x01')
    payload = bytearray()
    end = time.monotonic()+10
    while time.monotonic()<end:
        data = read(dev)
        if data[1] == 1:
            time.sleep(.025)
            continue
        start,total = struct.unpack_from('<HH',data,2)
        if data[1]!=2 or start!=len(payload) or not start<total<=24576:
            raise ValueError('Invalid snapshot chunk')
        payload.extend(data[6:6+min(58,total-start)])
        if len(payload)==total:
            if payload.startswith(b'RGB5'):
                return decode(payload[20:], struct.unpack_from('<8H',payload,4))
            return decode(payload)
    raise TimeoutError('Snapshot timed out')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('action',choices=['eco','normal','settings','pages','rotations','stats','battery','perf','rotate',*PAGES,'hide','show','kitten','silver','metadata','status','watch','screenshot','boot'])
    parser.add_argument('angle',nargs='?',type=int,choices=(0,90,180,270))
    parser.add_argument('--allow', nargs='+', type=int, choices=(0,90,180,270))
    parser.add_argument('--preview',action='store_true')
    parser.add_argument('--output',default='work/dashboard.png')
    args = parser.parse_args()
    if (args.action=='rotate') != (args.angle is not None):
        parser.error('rotate requires an angle: 0, 90, 180 or 270')
    if args.allow and args.action != 'rotations':
        parser.error('--allow requires rotations')
    if args.action == 'watch':
        while True:
            try:
                with connect() as dev:
                    status(dev)
            except BlockingIOError:
                pass  # The companion or a screenshot owns this sample.
            time.sleep(1)
    with connect() as dev:
        status(dev)
        if args.action in ('eco', 'normal'):
            latency = 60 if args.action == 'eco' else 30
            command(dev, b'L' + bytes([latency]))
            print(f'Requested BLE latency {latency} until reboot. Check metadata after 10 seconds.')
        elif args.action=='perf':
            command(dev,b'F')
            pixels,us,count=struct.unpack_from('<III',read(dev),8)
            print(f'last update: {pixels} pixels in {us} us; batches={count}')
        elif args.action in ('settings','pages','rotations','stats','battery'):
            if args.allow:
                command(dev,b'G'+bytes([sum(1 << (a//90) for a in set(args.allow))]))
            command(dev,b'U'+bytes([('settings','pages','rotations','stats','battery').index(args.action)]))
        elif args.action=='rotate':
            command(dev,b'R'+bytes([args.angle//90,not args.preview]))
        elif args.action in ('hide','show'):
            command(dev,b'V'+bytes([int(args.action=='show')]))
        elif args.action in ('kitten','silver'):
            command(dev,b'K'+bytes([int(args.action=='silver')]))
        elif args.action in PAGES:
            command(dev,b'P'+bytes([PAGES.index(args.action)]))
        elif args.action=='metadata':
            command(dev,b'M')
            names='records malformed loaded load_rc probe_before store_rc usb_retries agent_bits agent_stamp persisted retry_rc saves_retried'.split()
            data = read(dev)
            print(dict(zip(names,struct.unpack_from('<12i',data,8))))
            for i,side in enumerate(('left','right')):
                interval, latency = struct.unpack_from('<HH',data,56+4*i)
                if interval:
                    print(f'{side}: interval={interval*1.25}ms latency={latency} max_idle={interval*1.25*(latency+1)}ms')
        elif args.action=='boot':
            command(dev,b'BDOWNLOAD')
        elif args.action=='screenshot':
            screenshot(dev).save(args.output, format='PNG')
            print(args.output)


if __name__=='__main__':
    try:
        main()
    except (OSError,ValueError) as err:
        raise SystemExit(str(err))
