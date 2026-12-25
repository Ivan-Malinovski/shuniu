"""Local dashboard telemetry. No terminal reads or prompt/title forwarding."""
import json
from pathlib import Path
import subprocess
import sys
import shutil
import time


def _output(command, **kwargs):
    if sys.platform == 'win32':
        # Never search the current working directory for a tray helper.
        import os
        exe = shutil.which(command[0]+'.exe', path=os.environ.get('PATH', ''))
        if not exe or not Path(exe).is_absolute():
            raise FileNotFoundError(command[0])
        command = [exe, *command[1:]]
        kwargs['creationflags'] = subprocess.CREATE_NO_WINDOW
    return subprocess.check_output(command, **kwargs)


def classic():
    try:
        raw = _output(['herdr', 'agent', 'list'], timeout=1.2,
                                      stderr=subprocess.DEVNULL)
        agents = json.loads(raw)['result']['agents']
        if isinstance(agents, list) and all(isinstance(a, dict) for a in agents):
            return agents
    except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError):
        pass
    return None


_cursor = 0
_core_cache = {}


def core():
    global _cursor
    # The short list exposes lifetime state, not the current agent turn.
    # Project the detailed response onto status fields only; never log it.
    def query(*args):
        return json.loads(_output(['herdr-core', *args],
                          stderr=subprocess.DEVNULL, timeout=.45))
    try:
        terms = query('ls', '--json')['terminals']
    except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError):
        return None
    if not isinstance(terms, list):
        return None
    addresses = list(dict.fromkeys(t['address'] for t in terms if isinstance(t, dict)
        and isinstance(t.get('address'), str) and t['address']
        and not t['address'].startswith('-') and '\0' not in t['address']
        and t.get('agent') not in (None, 'fish', 'bash', 'zsh', 'sh', 'python3')))
    now = time.monotonic()
    active = set(addresses)
    for addr, (expiry, _) in list(_core_cache.items()):
        if addr not in active or expiry <= now:
            del _core_cache[addr]
    # Resume at the first unvisited terminal instead of starving the tail.
    for _ in addresses:
        if time.monotonic() >= now + 1.2:
            break
        address = addresses[_cursor % len(addresses)]
        _cursor = (_cursor + 1) % len(addresses)
        try:
            status = query('get', '--json', address).get('status')
        except (OSError, subprocess.SubprocessError, ValueError, AttributeError):
            continue
        _core_cache.pop(address, None)
        if isinstance(status, dict) and isinstance(status.get('app'), str) and status['app']:
            state = status.get('state')
            if state in ('waiting','needs_input','attention'):
                state = 'blocked'
            _core_cache[address] = (now + 15, {'agent':status['app'], 'agent_status':state})
    return [row for _, row in _core_cache.values()]


def herdr():
    cli, live = classic(), core()
    if cli is None and live is None:
        return None
    return (cli or []) + (live or [])


def summary(agents, fallback):
    # total, working, blocked, done, unknown, fallback (0 off, 1 open, 2 CPU)
    agents = agents or []
    statuses = [str(a.get('agent_status')).lower() for a in agents]
    counts = [statuses.count(s) for s in ('working', 'blocked', 'done', 'idle')]
    return bytes(min(n, 255) for n in [len(agents), *counts[:3],
                 len(agents)-sum(counts), fallback])


def report(agents, processes, metrics, standalone=()):
    data = b'H' + bytes([1, agents is not None]) + summary(agents, 0)
    for i, name in enumerate(('claude', 'codex')):
        subset = [a for a in [*(agents or []), *standalone] if str(a.get('agent')).lower() in (name, name+'-code')]
        data += summary(subset, processes[i])
    return data + bytes(metrics)


def cpu():
    with open('/proc/stat') as f:
        counters = list(map(int, f.readline().split()[1:9]))
    return sum(counters), sum(counters[3:5])


class System:
    def __init__(self):
        self.last = cpu()
        self.gpu = 255
        self.next_gpu = 0

    def read(self):
        total, idle = self.last
        self.last = cpu()
        pct = round(100*(1-(self.last[1]-idle)/max(1,self.last[0]-total)))
        mem = {k:int(v.split()[0]) for k,v in (s.split(':') for s in Path('/proc/meminfo').read_text().splitlines())}
        ram = round(100*(1-mem['MemAvailable']/mem['MemTotal']))
        if time.monotonic() >= self.next_gpu:
            self.next_gpu = time.monotonic()+6
            self.gpu = gpu_load()
        return max(0,min(100,pct)),ram,self.gpu


def gpu_load():
    try:
        value = int(_output(['nvidia-smi','--query-gpu=utilization.gpu',
                    '--format=csv,noheader,nounits'], stderr=subprocess.DEVNULL,timeout=1).splitlines()[0])
        return value if 0 <= value <= 100 else 255
    except (OSError, subprocess.SubprocessError, ValueError, IndexError):
        return 255
