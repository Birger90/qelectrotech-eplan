# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The local channel to QElectroTech: a Unix socket, or a Windows named pipe.

QElectroTech passes the full name in QET_ADDON_SOCKET (QLocalServer's
fullServerName(): a path on Linux and macOS, \\\\.\\pipe\\name on Windows).
Messages are one compact JSON object per line, UTF-8.
"""
import os
import socket
import sys
import threading


class Transport:
    def send_line(self, data: bytes):
        raise NotImplementedError

    def read_line(self):
        """The next line without its newline, or None at the end."""
        raise NotImplementedError

    def close(self):
        raise NotImplementedError


class SocketTransport(Transport):
    def __init__(self, sock):
        self._sock = sock
        self._file = sock.makefile("rb")
        self._lock = threading.Lock()

    @classmethod
    def connect_unix(cls, path):
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.connect(path)
        return cls(sock)

    def send_line(self, data):
        with self._lock:
            self._sock.sendall(data + b"\n")

    def read_line(self):
        line = self._file.readline()
        if not line:
            return None
        return line.rstrip(b"\r\n")

    def close(self):
        try:
            self._sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self._sock.close()


class PipeTransport(Transport):
    """A Windows named pipe opened as a file (byte mode, as QLocalServer makes it).

    Windows runs synchronous reads and writes on one handle one after the
    other: a read waiting for data would hold back every write. So the
    reader asks PeekNamedPipe how much is there and reads only that, and
    sleeps briefly when nothing is.
    """

    def __init__(self, name):
        import ctypes
        import msvcrt
        self._handle = open(name, "r+b", buffering=0)
        self._os_handle = msvcrt.get_osfhandle(self._handle.fileno())
        self._peek = ctypes.windll.kernel32.PeekNamedPipe
        self._ctypes = ctypes
        self._lock = threading.Lock()
        self._buffer = b""
        self._closed = False

    def _available(self):
        ctypes = self._ctypes
        avail = ctypes.c_ulong(0)
        if not self._peek(ctypes.c_void_p(self._os_handle), None, 0, None, ctypes.byref(avail), None):
            return -1
        return avail.value

    def send_line(self, data):
        with self._lock:
            self._handle.write(data + b"\n")
            self._handle.flush()

    def read_line(self):
        import time
        while b"\n" not in self._buffer:
            if self._closed:
                return None
            n = self._available()
            if n < 0:
                return None
            if n == 0:
                time.sleep(0.005)
                continue
            with self._lock:
                chunk = self._handle.read(n)
            if not chunk:
                return None
            self._buffer += chunk
        line, self._buffer = self._buffer.split(b"\n", 1)
        return line.rstrip(b"\r")

    def close(self):
        self._closed = True
        try:
            self._handle.close()
        except OSError:
            pass


def connect(name):
    if sys.platform == "win32" or name.startswith("\\\\.\\pipe\\"):
        return PipeTransport(name)
    if not os.path.exists(name):
        raise ConnectionRefusedError(f"no QElectroTech socket at {name}")
    return SocketTransport.connect_unix(name)
