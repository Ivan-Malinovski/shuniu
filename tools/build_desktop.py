"""Run on the target OS with Python 3.12 and PyInstaller installed."""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'work/desktop'
preview = os.environ.get('SHUNIU_PREVIEW_ID')
if preview and sys.platform == 'darwin':
    if len(preview)!=64 or any(c not in '0123456789abcdef' for c in preview):
        raise ValueError('Invalid preview ID')
    OUT = ROOT/'work/mac-builds'/preview


def main():
    os.chdir(ROOT)
    OUT.mkdir(parents=True, exist_ok=True)
    options = ['--osx-bundle-identifier', 'org.shuniu.desktop'] if sys.platform == 'darwin' else []
    subprocess.run([sys.executable, '-m', 'PyInstaller', '--windowed', '--onedir', '--name', 'Shuniu',
                    '--distpath', str(OUT), '--workpath', str(OUT/'build'), '--specpath', str(OUT),
                    '--add-data', str(ROOT/'docs/icon.svg')+':docs', '--hidden-import', 'PySide6.QtSvg',
                    *options, 'desktop.py'], check=True)
    exe = OUT/('Shuniu.app/Contents/MacOS/Shuniu' if sys.platform == 'darwin' else
               'Shuniu/Shuniu.exe' if sys.platform == 'win32' else 'Shuniu/Shuniu')
    subprocess.run([str(exe), '--self-test'], env=dict(os.environ, QT_QPA_PLATFORM='offscreen'),
                   timeout=45, check=True)
    print('Bundle self-test passed:', exe)


if __name__ == '__main__':
    main()
