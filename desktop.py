"""Optional desktop companion. No firmware, pairing or bootloader operations."""
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import time

import psutil
from PySide6.QtCore import QLockFile, QSettings, QStandardPaths, QTimer
from PySide6.QtGui import QIcon
from PySide6.QtWidgets import (QApplication, QCheckBox, QComboBox, QHBoxLayout, QLabel,
                               QMenu, QMessageBox, QPushButton, QSystemTrayIcon, QVBoxLayout, QWidget)
import agent_event
import desktop_start
import desktop_usb as usb
import host
import shuniu_cards

OPTIONS = [('herdr','Herdr'), ('agents','Claude and Codex · processes and hooks'),
           ('cards','Plugin cards')]


def sample():
    groups = [{}, {}]
    names = agent_event.AGENTS
    user = psutil.Process().username()
    for proc in psutil.process_iter(['name']):
        try:
            name = (proc.info['name'] or '').lower().removesuffix('.exe')
            if name in names and proc.username() == user:
                cpu = proc.cpu_times()
                groups[names.index(name)][proc.pid, proc.create_time()] = cpu.user+cpu.system
        except (psutil.Error, OSError):
            continue
    return groups


class Dashboard:
    def __init__(self):
        self.old = [{}, {}]
        self.until = [0, 0]
        self.gpu = 255
        self.next_gpu = 0

    def metrics(self):
        now = time.monotonic()
        if now >= self.next_gpu and sys.platform != 'darwin':
            self.next_gpu = now+10
            self.gpu = host.gpu_load()
        return round(psutil.cpu_percent()), round(psutil.virtual_memory().percent), self.gpu

    def collect(self, opts, events):
        states = [0, 0]
        groups = sample() if opts['agents'] else [{}, {}]
        now = time.monotonic()
        for i, group in enumerate(groups):
            if not group:
                self.until[i] = 0
            elif sum(t-self.old[i].get(pid,t) for pid,t in group.items()) >= .05:
                self.until[i] = now+6
            states[i] = 0 if not group else 2 if self.until[i] > now else 1
        self.old = groups
        rows = host.herdr() if opts['herdr'] else None
        if not opts['agents'] and rows is not None:
            rows = [{'agent_status': row.get('agent_status')} for row in rows]
        packet = host.report(rows, states, self.metrics(), events if opts['agents'] else ())
        return packet


def send_update(board, packet, card):
    t = time.localtime()
    packets = [packet, b'T'+bytes([t.tm_hour,t.tm_min,t.tm_wday,t.tm_mday,t.tm_mon])]
    if card is not None:
        packets.append(card)
    usb.transmit(board, packets)


def listener(factory):
    try:
        return factory()
    except (OSError, ValueError, RuntimeError):
        return None


def poll(source, enabled, default):
    if source is None:
        return default
    try:
        result = source.poll()
    except (OSError, ValueError, RuntimeError):
        return default
    if enabled:
        return result
    source.rows.clear()
    if hasattr(source, 'started'):
        source.started = None
    return default


class Desktop(QWidget):
    def __init__(self, app, offline=False):
        super().__init__()
        self.setWindowTitle('Shuniu')
        self.setMinimumWidth(360)
        self.cfg = QSettings('Shuniu', 'Desktop') if not offline else None
        self.pool = ThreadPoolExecutor(max_workers=1)
        self.telemetry = ThreadPoolExecutor(max_workers=1)
        self.collecting = None
        self.latest = None
        self.actions = deque()
        self.dashboard = Dashboard()
        self.future = None
        self.board = None
        self.next_update = 0
        self.offline = offline
        self.tray = QSystemTrayIcon(app.windowIcon(), self)
        self.menu = QMenu(self)
        self.menu.addAction('Shuniu settings', self.reveal)
        self.menu.addSeparator()
        self.commands = []
        for label, op in [('Home',b'P\0'),('Touchpad',b'P\5'),('Settings on device',b'U\0'),
                          ('Stats for Nerds',b'U\3'),('Battery history',b'U\4'),('Half power',b'U\x08')]:
            self.commands.append(self.menu.addAction(label, lambda checked=False, cmd=op: self.request(cmd)))
        for title, entries in [('Rotation', [(f'{i*90}°',b'R'+bytes([i,1])) for i in range(4)]),
                               ('Buttons',[('Show',b'V\1'), ('Hide',b'V\0')])]:
            sub = self.menu.addMenu(title)
            for label, op in entries:
                self.commands.append(sub.addAction(label, lambda checked=False, cmd=op: self.request(cmd)))
        self.menu.addSeparator()
        self.menu.addAction('Quit Shuniu', app.quit)
        self.tray.setContextMenu(self.menu)
        self.tray.activated.connect(lambda why: self.reveal() if why==QSystemTrayIcon.Trigger else None)
        layout = QVBoxLayout(self)
        layout.addWidget(QLabel('<h2>Shuniu · preview 1</h2>'))
        self.status = QLabel()
        self.status.setWordWrap(True)
        layout.addWidget(self.status)
        row = QHBoxLayout()
        layout.addLayout(row)
        self.devices = QComboBox()
        row.addWidget(self.devices,1)
        self.scan = QPushButton('Scan')
        self.scan.clicked.connect(self.search)
        row.addWidget(self.scan)
        self.bind = QPushButton('Connect')
        self.bind.clicked.connect(self.select)
        row.addWidget(self.bind)
        layout.addWidget(QLabel('<b>Integrations</b>'))
        self.options = {}
        for key, title in OPTIONS:
            box = QCheckBox(title)
            self.options[key] = box
            box.setChecked(bool(self.cfg and self.cfg.value(key, False, type=bool)))
            box.toggled.connect(lambda on, k=key: self.cfg.setValue(k,on))
            layout.addWidget(box)
        self.startup = QCheckBox('Start at login')
        self.startup.setEnabled(bool(getattr(sys,'frozen',False)))
        if not offline:
            self.startup.setChecked(desktop_start.enabled())
            self.startup.clicked.connect(self.autostart)
        layout.addWidget(self.startup)
        layout.addWidget(QLabel('Pointer issues? On Shuniu, open Settings → Swipe Pages\nand switch Touchpad Mode to Mouse.'))
        row = QHBoxLayout()
        layout.addLayout(row)
        actions = QPushButton('Display controls')
        actions.setMenu(self.menu)
        row.addWidget(actions)
        quit_button = QPushButton('Quit')
        quit_button.clicked.connect(app.quit)
        row.addWidget(quit_button)
        self.message('Select a receiver to connect.', False)
        if offline:
            return
        self.events = listener(agent_event.Events)
        self.cards = listener(shuniu_cards.Cards)
        if self.events is None:
            layout.addWidget(QLabel('Agent hooks unavailable. Process detection still works.'))
        if self.cards is None:
            self.options['cards'].setEnabled(False)
            self.options['cards'].setText('Plugin cards · local endpoint unavailable')
        saved = self.cfg.value('receiver','',type=str).split(':')
        if len(saved)==3:
            try:
                board = usb.Board(int(saved[0],16),int(saved[1],16),saved[2])
                if board.valid():
                    self.set_board(board)
            except ValueError:
                pass
        if not self.board:
            self.search()
        self.timer = QTimer(self)
        self.timer.timeout.connect(self.tick)
        self.timer.start(150)
        if QSystemTrayIcon.isSystemTrayAvailable():
            self.tray.show()

    def reveal(self):
        self.showNormal()
        self.raise_()
        self.activateWindow()

    def autostart(self,on):
        try:
            desktop_start.configure(on)
        except (OSError,ValueError):
            self.startup.setChecked(not on)
            QMessageBox.warning(self,'Shuniu','Could not update login settings.')

    def message(self, text, connected=False):
        self.status.setText(text)
        self.tray.setToolTip('Shuniu · '+text)
        for cmd in self.commands:
            cmd.setEnabled(connected)

    def request(self, cmd):
        if self.board and len(self.actions) < 16:
            self.actions.append(cmd)
            self.tick()

    def search(self):
        self.devices.clear()
        try:
            for board in dict.fromkeys(b for b,_ in usb.discover()):
                self.devices.addItem(f'{board.vid:04x}:{board.pid:04x} · …{board.serial[-4:]}',board)
            self.message('Confirm the USB identity before connecting.' if self.devices.count() else 'No matching receiver. Check USB and permissions, then scan again.')
        except (OSError,ValueError,RuntimeError):
            self.message('Could not scan HID devices.')

    def select(self):
        if not self.board and self.devices.currentData() is None:
            self.search()
            return
        board = None if self.board else self.devices.currentData()
        if not board:
            self.cfg.remove('receiver')
            self.set_board(None)
            self.devices.clear()
            self.message('Disconnected. Scan to choose a receiver.')
        else:
            self.cfg.setValue('receiver',f'{board.vid:x}:{board.pid:x}:{board.serial}')
            self.set_board(board)

    def set_board(self, board):
        self.board = board
        self.actions.clear()
        self.action_tries = 0
        self.action_failed = False
        self.latest = None
        self.next_update = 0
        self.scan.setEnabled(not board)
        self.devices.setEnabled(not board)
        self.bind.setText('Forget' if board else 'Connect')
        if board:
            self.devices.clear()
            self.devices.addItem(f'{board.vid:04x}:{board.pid:04x} · …{board.serial[-4:]}', board)
            self.message('Connecting…')

    def tick(self):
        if self.future:
            if not self.future.done():
                return
            if self.target == self.board:
                try:
                    self.future.result()
                    if self.sending_action:
                        self.actions.popleft()
                        self.action_tries = 0
                        self.action_failed = False
                    self.message('Connected · Last command failed; send again' if self.action_failed else 'Connected', True)
                except Exception as exc:
                    if self.sending_action and self.action_tries >= 3:
                        self.actions.popleft()
                        self.action_tries = 0
                        self.action_failed = True
                        self.message('Command failed after three attempts. Check connection.')
                    elif isinstance(exc, ValueError):
                        self.message('Waiting for one matching receiver…')
                    else:
                        self.message('Update failed. Check USB and HID permissions. Retrying…')
            self.future = None
            self.bind.setEnabled(True)
        opts = {k:v.isChecked() for k,v in self.options.items()}
        now = time.monotonic()
        if self.collecting and self.collecting.done():
            try:
                packet = self.collecting.result()
                if self.source == (self.board, opts):
                    self.latest = (packet, opts, now)
            except Exception:
                self.latest = None  # optional sources cannot stop the clock
            self.collecting = None
        if not self.board:
            if now >= self.next_update:
                self.next_update = now + 2
                poll(self.events, False, [])
                poll(self.cards, False, None)
            return
        self.sending_action = bool(self.actions)
        if self.sending_action:
            self.action_tries += 1
            self.future = self.pool.submit(usb.transmit, self.board, [self.actions[0]])
        elif now >= self.next_update:
            self.next_update = now+2
            events = poll(self.events, opts['agents'], [])
            card = poll(self.cards, opts['cards'], None)
            if not self.collecting:
                self.source = (self.board, opts)
                self.collecting = self.telemetry.submit(self.dashboard.collect, opts, events)
            if self.latest and self.latest[1] == opts and now-self.latest[2] < 8:
                packet = self.latest[0]
            else:
                packet = host.report(None,[0,0],(255,255,255))
            self.future = self.pool.submit(send_update, self.board, packet, card)
        else:
            return
        self.bind.setEnabled(False)
        self.target = self.board

    def closeEvent(self, event):
        if self.tray.isVisible() and QSystemTrayIcon.isSystemTrayAvailable():
            event.ignore()
            self.hide()


def main():
    app = QApplication(sys.argv)
    app.setApplicationName('Shuniu')
    app.setWindowIcon(QIcon(str(Path(__file__).parent/'docs/icon.svg')))
    if '--self-test' in sys.argv:
        if sys.platform in ('win32','darwin'):
            import hid
            from PySide6.QtNetwork import QLocalServer
            if sys.platform == 'darwin':
                import ctypes
                lib = ctypes.CDLL(hid.__file__)
                for name in ('hid_init','hid_darwin_set_open_exclusive','hid_darwin_get_open_exclusive'):
                    getattr(lib, name)
        window = Desktop(app, offline=True)
        return int(app.windowIcon().pixmap(32,32).isNull() or len(window.commands)!=12)
    directory = Path(QStandardPaths.writableLocation(QStandardPaths.AppLocalDataLocation))
    directory.mkdir(parents=True,exist_ok=True)
    lock = QLockFile(str(directory/'desktop.lock'))
    lock.setStaleLockTime(0)
    if not lock.tryLock():
        QMessageBox.information(None,'Shuniu','Already running. Open Shuniu from the tray.')
        return 1
    try:
        window = Desktop(app)
    except OSError:
        QMessageBox.warning(None,'Shuniu','Cannot start. Check for an existing companion and local IPC permissions.')
        return 1
    if '--tray' not in sys.argv or not window.tray.isVisible() or not window.board:
        window.show()
    result = app.exec()
    window.pool.shutdown(wait=True)
    window.telemetry.shutdown(wait=True)
    return result


if __name__ == '__main__':
    sys.exit(main())
