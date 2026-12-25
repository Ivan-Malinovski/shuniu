"""Local-only message channels. Clients need nothing beyond Python's stdlib."""
import os
from pathlib import Path
import socket
import struct
import sys


def address(name):
    if sys.platform == 'win32':
        import hashlib
        tag = hashlib.sha256(str(Path.home()).casefold().encode()).hexdigest()[:20]
        return rf'\\.\pipe\{name}-{tag}'
    if sys.platform == 'darwin':
        return str(Path.home()/'.shuniu'/name)
    return f'\0{name}-{os.getuid()}'


def send(target, data):
    if sys.platform == 'win32':
        with os.fdopen(os.open(target, os.O_WRONLY | os.O_BINARY), 'wb', buffering=0) as pipe:
            if pipe.write(data+b'\n') != len(data)+1:
                raise OSError('Incomplete message')
        return
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
        sock.settimeout(.2)
        sock.sendto(data, target)


def listen(target, limit):
    if sys.platform == 'win32':
        return Pipe(target, limit)
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    try:
        if sys.platform == 'darwin':
            import stat
            path = Path(target)
            path.parent.mkdir(mode=0o700, exist_ok=True)
            info = path.parent.lstat()
            if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
                raise PermissionError('Expected a private socket directory')
            # The desktop single-instance lock is held for this lifetime.
            if path.is_socket():
                path.unlink()
        else:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED, 1)
        sock.bind(target)
        sock.setblocking(False)
        return sock
    except Exception:
        sock.close()
        raise


def receive(sock, limit):
    if isinstance(sock, Pipe):
        return sock.queue.popleft() if sock.queue else None
    try:
        if sys.platform == 'darwin':
            data = sock.recv(limit+1)
            return data if len(data) <= limit else b''
        data, ancillary, flags, _ = sock.recvmsg(limit, socket.CMSG_SPACE(12))
    except BlockingIOError:
        return None
    if not flags and any(level == socket.SOL_SOCKET and typ == socket.SCM_CREDENTIALS and
                         struct.unpack('iII', raw)[1] == os.getuid() for level, typ, raw in ancillary):
        return data
    return b''


class Pipe:
    """One newline-terminated frame per Windows user-only named pipe connection."""
    def __init__(self, target, limit):
        from collections import deque
        from PySide6.QtNetwork import QLocalServer
        self.queue = deque(maxlen=128)
        self.limit = limit
        self.server = QLocalServer()
        self.server.setSocketOptions(QLocalServer.SocketOption.UserAccessOption)
        self.server.newConnection.connect(self.accept)
        if not self.server.listen(target):
            raise OSError('Cannot listen on local pipe')

    def accept(self):
        from PySide6.QtCore import QTimer
        while self.server.hasPendingConnections():
            client = self.server.nextPendingConnection()
            client.setReadBufferSize(self.limit+2)
            timer = QTimer(client)
            timer.setSingleShot(True)
            timer.timeout.connect(lambda c=client: c.abort())
            timer.start(1000)
            client.readyRead.connect(lambda c=client: self.read(c))
            client.disconnected.connect(client.deleteLater)
            self.read(client)

    def read(self, client):
        if client.canReadLine():
            data = bytes(client.readLine())
            if len(data) <= self.limit+1:
                self.queue.append(data[:-1])
            client.abort()
        elif client.bytesAvailable() > self.limit:
            client.abort()

    def close(self):
        self.server.close()
