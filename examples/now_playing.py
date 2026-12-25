#!/usr/bin/env python3
"""Linux MPRIS → Shuniu Home. No direct USB access, title logs or player controls."""
import argparse
import re
import sys
import time
import unicodedata
import textwrap
from urllib.parse import urlsplit
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from shuniu_cards import publish

PREFIX = 'org.mpris.MediaPlayer2.'
PLAYER = 'org.mpris.MediaPlayer2.Player'


def clean(value):
    value = unicodedata.normalize('NFKD', str(value)[:512])
    value = ''.join(c for c in value if not unicodedata.combining(c))
    return re.sub(r'[^A-Z0-9 .:%+-]+| +', ' ', value.upper()).strip()


def source(player, meta):
    # Never display a raw domain, URL or MPRIS instance identifier.
    for key in ('xesam:url', 'mpris:artUrl'):
        try:
            host = urlsplit(str(meta.get(key, ''))).hostname or ''
        except ValueError:
            continue
        for domain, label in [('music.youtube.com', 'YT MUSIC'), ('youtube.com', 'YOUTUBE'),
                              ('youtu.be', 'YOUTUBE'), ('ytimg.com', 'YOUTUBE'),
                              ('spotify.com', 'SPOTIFY'), ('twitch.tv', 'TWITCH'),
                              ('soundcloud.com', 'SOUNDCLD'), ('vimeo.com', 'VIMEO')]:
            if host == domain or host.endswith('.' + domain):
                return label
    app = player.split('.')[0].lower()
    return {'brave': 'BRAVE', 'chrome': 'CHROME', 'chromium': 'CHROMIUM',
            'firefox': 'FIREFOX', 'plasma-browser-integration': 'BROWSER',
            'spotify': 'SPOTIFY', 'vlc': 'VLC', 'mpv': 'MPV'}.get(app, 'MEDIA')


def frames(title, artist, label):
    title, artist = clean(title), clean(artist)
    if not title:
        return []
    if artist and artist not in title:
        title += ' - ' + artist
    lines = textwrap.wrap(title, width=34, break_on_hyphens=False)
    return [label + ':' + line for line in lines]


def playing(bus, dbus, preferred, current):
    names = [name for name in bus.list_names() if name.startswith(PREFIX)]
    names.sort(key=lambda name: (name != current, 'plasma-browser-integration' not in name, name))
    for name in names:
        suffix = name[len(PREFIX):]
        if preferred and suffix != preferred and not suffix.startswith(preferred + '.'):
            continue
        try:
            obj = bus.get_object(name, '/org/mpris/MediaPlayer2', introspect=False)
            props = dbus.Interface(obj, 'org.freedesktop.DBus.Properties')
            if props.Get(PLAYER, 'PlaybackStatus', timeout=.5) != 'Playing':
                continue
            meta = props.Get(PLAYER, 'Metadata', timeout=.5)
            artists = meta.get('xesam:artist') or []
            artist = artists if isinstance(artists, str) else ', '.join(map(str, artists[:3]))
            pages = frames(meta.get('xesam:title', ''), artist, source(suffix, meta))
            if pages:
                return name, pages
        except (dbus.DBusException, AttributeError, TypeError, ValueError):
            continue
    return None, []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--player', help='Only accept this MPRIS player, e.g. spotify')
    args = parser.parse_args()
    try:
        import dbus
    except ImportError:
        parser.error('This optional Linux plugin requires dbus-python')
    bus = dbus.SessionBus()
    current, previous, sent, started = None, [], False, 0
    try:
        while True:
            try:
                current, pages = playing(bus, dbus, args.player, current)
                now = time.monotonic()
                if pages != previous:
                    previous, started = pages, now
                if pages:
                    # Five seconds avoids locking a page to the eight-second hidden slot.
                    publish('now-playing', pages[int((now-started)//5) % len(pages)], 12)
                    if not sent:
                        print('Now Playing card delivered', flush=True)
                    sent = True
                elif sent:
                    publish('now-playing', '', 12)
                    sent = False
            except (OSError, dbus.DBusException):
                pass  # The card expires if the companion/player disappears.
            time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        if sent:
            try:
                publish('now-playing', '', 12)
            except OSError:
                pass


if __name__ == '__main__':
    main()
