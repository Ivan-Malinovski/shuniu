"""Opt-in per-user startup for installed bundles; no system services."""
import os
from pathlib import Path
import plistlib
import subprocess
import sys

LABEL = 'org.shuniu.desktop'
RUN = r'Software\Microsoft\Windows\CurrentVersion\Run'


def location():
    if sys.platform == 'darwin':
        return Path.home()/'Library/LaunchAgents'/f'{LABEL}.plist'
    return Path(os.getenv('XDG_CONFIG_HOME') or Path.home()/'.config')/'autostart'/f'{LABEL}.desktop'


def enabled():
    if sys.platform != 'win32':
        return location().is_file()
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN) as key:
            winreg.QueryValueEx(key, LABEL)
        return True
    except FileNotFoundError:
        return False


def configure(on):
    args = [sys.executable, '--tray']
    if sys.platform == 'win32':
        import winreg
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, RUN) as key:
            if on:
                winreg.SetValueEx(key, LABEL, 0, winreg.REG_SZ, subprocess.list2cmdline(args))
            elif enabled():
                winreg.DeleteValue(key, LABEL)
        return
    dest = location()
    if not on:
        dest.unlink(missing_ok=True)
        return
    if sys.platform == 'darwin':
        data = plistlib.dumps(dict(Label=LABEL, ProgramArguments=args, RunAtLoad=True))
    else:
        exe = sys.executable
        if any(c in exe for c in '\n\r"`$\\'):
            raise ValueError('Unsupported install path')
        data = ('[Desktop Entry]\nType=Application\nName=Shuniu\nExec="'+exe.replace('%','%%')+'" --tray\n').encode()
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
