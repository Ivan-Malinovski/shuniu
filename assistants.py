#!/usr/bin/env python3
"""Send aggregate Herdr states, system load and Claude/Codex process fallback."""
import os
import time
from pathlib import Path
import panelctl
import host
import agent_event
import shuniu_cards

NAMES = ('claude', 'codex')


def sample():
    groups = [{} for _ in NAMES]
    for path in Path('/proc').iterdir():
        if not path.name.isdigit():
            continue
        try:
            if path.stat().st_uid != os.getuid():
                continue
            name = (path/'comm').read_text().strip().removesuffix('.exe')
            if name not in NAMES:
                continue
            fields = (path/'stat').read_bytes().rsplit(b') ', 1)[1].split()
            if fields[0] != b'Z':
                groups[NAMES.index(name)][path.name, fields[19]] = int(fields[11])+int(fields[12])
        except (OSError, UnicodeError, IndexError, ValueError):
            continue
    return groups


def classify(old, new, recent, now):
    states = []
    for i, group in enumerate(new):
        ticks = sum(t - old[i].get(pid, t) for pid, t in group.items())
        if ticks >= os.sysconf('SC_CLK_TCK') * .05:
            recent[i] = now + 6
        if not group:
            recent[i] = 0
        states.append(0 if not group else 2 if recent[i] > now else 1)
    return bytes(states)


def run():
    system = host.System()
    events = agent_event.Events()
    try:
        cards = shuniu_cards.Cards()
    except OSError:
        cards = None  # optional endpoint; keep the dashboard running
    old = sample()
    recent = [0]*len(NAMES)
    while True:
        time.sleep(2)
        new = sample()
        states = classify(old, new, recent, time.monotonic())
        old = new
        packet = host.report(host.herdr(), states, system.read(), events.poll())
        try:
            card = cards.poll() if cards else None
        except OSError:
            card = None
        try:
            with panelctl.connect() as device:
                panelctl.command(device, packet)
                t = time.localtime()
                panelctl.command(device, b'T'+bytes([t.tm_hour,t.tm_min,t.tm_wday,t.tm_mday,t.tm_mon]))
                if card is not None:
                    panelctl.command(device, card)
        except (ValueError, OSError):  # unplugged, flashing or snapshot in progress
            pass


if __name__ == '__main__':
    run()
