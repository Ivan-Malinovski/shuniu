#!/usr/bin/env python3
"""Optional local hook endpoint. Never inspect hook stdin or agent files."""
import argparse
import re
import local_ipc
import time

AGENTS = ('claude', 'codex')
STATES = ('idle', 'working', 'blocked', 'done', 'off')
ADDRESS = local_ipc.address('lily58-dashboard')


def event(agent, state, slot):
    if agent not in AGENTS or state not in STATES or not re.fullmatch('[a-zA-Z0-9_-]{1,24}', slot):
        raise ValueError('Invalid event')
    return f'{agent} {state} {slot}'.encode('ascii')


class Events:
    def __init__(self, address=ADDRESS):
        self.sock = local_ipc.listen(address, 64)
        self.rows = {}

    def poll(self):
        now = time.monotonic()
        completed = set()
        for _ in range(64):
            msg = local_ipc.receive(self.sock, 64)
            if msg is None:
                break
            try:
                agent, state, slot = msg.decode('ascii').split()
                event(agent, state, slot)
            except ValueError:
                continue
            key = agent, slot
            if state == 'off':
                if key in completed:
                    self.rows[key] = ('done', now + 6)
                else:
                    self.rows.pop(key, None)
            elif key in self.rows or len(self.rows)<64:
                if state == 'done':
                    completed.add(key)
                else:
                    completed.discard(key)
                self.rows[key] = (state, now + (60 if state == 'done' else 900))
        self.rows = {k:v for k,v in self.rows.items() if v[1] > now}
        return [{'agent':a,'agent_status':s} for (a,_),(s,_) in self.rows.items()]


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('agent',choices=AGENTS)
    parser.add_argument('state',choices=STATES)
    parser.add_argument('slot',nargs='?',default='default')
    args = parser.parse_args()
    try:
        local_ipc.send(ADDRESS, event(args.agent, args.state, args.slot))
    except OSError:
        pass  # An offline panel must never break an agent hook.
