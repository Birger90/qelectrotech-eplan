# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The connection to one THM printer: raw TCP (port 9100 unless the
printer list says otherwise), one request at a time, each on a connection
of its own that is closed when the request is done. Every step has a time
limit, so an unreachable or silent printer ends in an error, never a wait.

Commands of the cab JScript manual (07/2026): v (p. 68), ESC s (p. 29),
ESC l (p. 24), ESC p1 / ESC p0 (p. 26-27), ESC t (p. 31). At least 0.5 s
between two status queries and 1 s after ESC t before more data.

A job can go by LPD instead (RFC 1179, port 515, queue "lp" on cab
printers): LPD confirms every step with a zero byte. Queries and control
commands always use RawIP.

Port of sources/marking/thmclient.cpp. Blocking (socket with time limits);
the window runs it in a worker thread so it never freezes.
"""
import socket
import time
from dataclasses import dataclass

from ..i18n import tr

VERSION, STATUS, MATERIAL, PAUSE, RESUME, CANCEL, JOB = (
    "Version", "Status", "Material", "Pause", "Resume", "Cancel", "Job")
RAWIP, LPD = "RawIp", "Lpd"

_COMMANDS = {VERSION: b"v\r", STATUS: b"\x1bs", MATERIAL: b"\x1bl",
             PAUSE: b"\x1bp1", RESUME: b"\x1bp0", CANCEL: b"\x1bt"}


@dataclass
class Reply:
    request: str = STATUS
    ok: bool = False
    data: bytes = b""
    error: str = ""


def command(request):
    return _COMMANDS.get(request, b"")


def reply_length(request):
    return {STATUS: 9, MATERIAL: 5}.get(request, 0)


def expects_reply(request):
    return request in (VERSION, STATUS, MATERIAL)


def request_title(request):
    return tr({VERSION: "Firmware version", STATUS: "Status", MATERIAL: "Material", PAUSE: "Pause",
               RESUME: "Resume", CANCEL: "Cancel", JOB: "Print job"}[request])


def transport_key(transport):
    return "lpd" if transport == LPD else "rawip"


def transport_from_key(key):
    return LPD if key.strip().lower() == "lpd" else RAWIP


def lpd_steps(queue, job, number, host="qet"):
    """The LPD conversation for one job (RFC 1179): open the queue, data
    file, control file; each part waits for a zero byte."""
    h = host.encode("latin-1")
    n = ("%d" % (abs(number) % 1000)).rjust(3, "0").encode()
    data_name = b"dfA" + n + h
    control = b"H" + h + b"\nPqet\nl" + data_name + b"\nN" + data_name + b"\n"
    return [b"\x02" + queue.encode("latin-1") + b"\n",
            b"\x03" + str(len(job)).encode() + b" " + data_name + b"\n",
            job + b"\0",
            b"\x02" + str(len(control)).encode() + b" cfA" + n + h + b"\n",
            control + b"\0"]


def _seconds(ms):
    s = "%g" % (ms / 1000.0)
    return s


def _trim(b):
    return b.strip(b" \t\n\v\f\r")


class Client:
    def __init__(self, host="", port=9100):
        self.host = host.strip()
        self.port = port
        self.connect_ms = 3000
        self.reply_ms = 3000
        self.status_pause_ms = 500
        self.cancel_pause_ms = 1000
        self.transport = RAWIP
        self.lpd_queue = "lp"
        self.lpd_port = 515
        self._lpd_number = 0
        self._last_status = None
        self._last_cancel = None

    def set_target(self, host, port):
        self.host = host.strip()
        self.port = port

    def set_job_transport(self, transport, queue="lp", lpd_port=515):
        self.transport = transport
        self.lpd_queue = queue.strip() or "lp"
        self.lpd_port = lpd_port or 515

    def set_timeouts(self, connect_ms, reply_ms):
        self.connect_ms = max(1, connect_ms)
        self.reply_ms = max(1, reply_ms)

    def set_pauses(self, status_ms, cancel_ms):
        self.status_pause_ms = max(0, status_ms)
        self.cancel_pause_ms = max(0, cancel_ms)

    def run(self, request, job=b""):
        """Send @p request and wait for its outcome."""
        out = job if request == JOB else command(request)
        lpd = request == JOB and self.transport == LPD
        if not self.host or not self.port:
            return Reply(request, False, b"", tr("No printer address is set."))
        if not out:
            return Reply(request, False, b"", tr("There is nothing to send."))
        wait = 0.0
        now = time.monotonic()
        if request == STATUS and self._last_status is not None:
            wait = max(wait, self.status_pause_ms / 1000.0 - (now - self._last_status))
        if self._last_cancel is not None:
            wait = max(wait, self.cancel_pause_ms / 1000.0 - (now - self._last_cancel))
        if wait > 0:
            time.sleep(wait)
        if request == STATUS:
            self._last_status = time.monotonic()
        port = self.lpd_port if lpd else self.port
        try:
            sock = socket.create_connection((self.host, port), timeout=self.connect_ms / 1000.0)
        except socket.timeout:
            return Reply(request, False, b"",
                         tr("The printer %1:%2 cannot be reached (no connection within %3 s).")
                         .replace("%1", self.host).replace("%2", str(port))
                         .replace("%3", _seconds(self.connect_ms)))
        except OSError as e:
            return Reply(request, False, b"", tr("The printer %1:%2 cannot be reached: %3")
                         .replace("%1", self.host).replace("%2", str(self.port)).replace("%3", str(e)))
        try:
            sock.settimeout(self.reply_ms / 1000.0)
            if lpd:
                self._lpd_number += 1
                return self._lpd(sock, request, lpd_steps(self.lpd_queue, out, self._lpd_number))
            return self._raw(sock, request, out)
        finally:
            try:
                sock.close()
            except OSError:
                pass

    def _raw(self, sock, request, out):
        try:
            sock.sendall(out)
        except socket.timeout:
            return Reply(request, False, b"", tr("Sending to the printer did not finish within %1 s.")
                         .replace("%1", _seconds(self.reply_ms)))
        except OSError as e:
            return Reply(request, False, b"", tr("Connection to the printer failed: %1").replace("%1", str(e)))
        if not expects_reply(request):
            if request == CANCEL:
                self._last_cancel = time.monotonic()
            try:  # all handed over: close gracefully, the job goes on in the printer
                sock.shutdown(socket.SHUT_WR)
            except OSError:
                pass
            return Reply(request, True, b"", "")
        data = b""
        length = reply_length(request)
        deadline = time.monotonic() + self.reply_ms / 1000.0
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                break
            sock.settimeout(left)
            try:
                chunk = sock.recv(4096)
            except socket.timeout:
                break
            except OSError as e:
                return Reply(request, False, data, tr("Connection to the printer failed: %1").replace("%1", str(e)))
            if not chunk:  # closed by the printer
                if request == VERSION and _trim(data):
                    return Reply(request, True, data, "")
                return Reply(request, False, data, tr("The printer closed the connection."))
            data += chunk
            if length > 0:
                t = _trim(data)
                if len(t) >= length:
                    return Reply(request, True, t[:length], "")
            elif request == VERSION and (b"\r" in data or b"\n" in data) and _trim(data):
                return Reply(request, True, data, "")
        # a version without line end is complete when nothing more comes
        if request == VERSION and _trim(data):
            return Reply(request, True, data, "")
        if not data:
            return Reply(request, False, data, tr("The printer did not answer within %1 s.")
                         .replace("%1", _seconds(self.reply_ms)))
        return Reply(request, False, data, tr('The printer\'s answer is incomplete: "%1".')
                     .replace("%1", data.decode("latin-1")))

    def _lpd(self, sock, request, steps):
        for number, step in enumerate(steps, 1):
            try:
                sock.sendall(step)
                ack = sock.recv(1)
            except socket.timeout:
                return Reply(request, False, b"", tr("The printer did not confirm the LPD job within %1 s.")
                             .replace("%1", _seconds(self.reply_ms)))
            except OSError as e:
                return Reply(request, False, b"", tr("Connection to the printer failed: %1").replace("%1", str(e)))
            if not ack:
                return Reply(request, False, b"",
                             tr("The printer closed the LPD connection before the job was taken over."))
            if ack != b"\0":
                return Reply(request, False, b"", tr("The printer refused the LPD job (answer %1 in step %2).")
                             .replace("%1", str(ack[0])).replace("%2", str(number)))
        return Reply(request, True, b"", "")
