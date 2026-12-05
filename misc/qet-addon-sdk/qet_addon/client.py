# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Talking to QElectroTech: requests, answers, events, server requests."""
import itertools
import json
import os
import queue
import threading

from . import errors
from .transport import connect as _connect

PROTOCOL = 1
API = None    # not said at "hello": QElectroTech takes the API the add-on's manifest names
              # ("api": "1.0" runs through its API 1 compatibility, "2.0" is API 2); a
              # method this QElectroTech lacks ends in MethodNotFound, see api.capabilities


class Client:
    """One session with QElectroTech.

    Requests are sent from any thread and wait for their answer. A reader
    thread takes everything QElectroTech sends: answers go to the waiting
    caller, events and QElectroTech's own requests (command.invoke,
    ui.dockChanged ...) are queued for :meth:`dispatch`, which runs the
    handlers on one thread, so a handler may call QElectroTech itself.
    """

    def __init__(self, transport, token, api=API, client_name="qet_addon"):
        self._t = transport
        self._ids = itertools.count(1)
        self._lock = threading.Lock()
        self._waiting = {}
        self._incoming = queue.Queue()
        self._closed = threading.Event()
        self.handlers = {}          # server request method -> fn(params) -> result
        self.event_handlers = {}    # event name -> [fn(event)]
        self._reader = threading.Thread(target=self._read, name="qet-reader", daemon=True)
        self._reader.start()
        hello = {"token": token, "protocol": [PROTOCOL], "client": {"name": client_name}}
        if api:
            hello["api"] = api
        self.session = self.request("session.hello", hello)
        self.permissions = set(self.session.get("permissions", []))
        self.addon_id = self.session.get("addon")

    @classmethod
    def from_environment(cls, **kw):
        """Connect as the add-on QElectroTech started (QET_ADDON_SOCKET, QET_ADDON_TOKEN)."""
        socket_name = os.environ.get("QET_ADDON_SOCKET")
        token = os.environ.get("QET_ADDON_TOKEN")
        if not socket_name or not token:
            raise errors.ConnectionLost("not started by QElectroTech: QET_ADDON_SOCKET and QET_ADDON_TOKEN are not set")
        return cls(_connect(socket_name), token, **kw)

    # --- plumbing -------------------------------------------------------
    def _read(self):
        try:
            while True:
                line = self._t.read_line()
                if line is None:
                    break
                if not line.strip():
                    continue
                try:
                    msg = json.loads(line)
                except ValueError:
                    continue
                if "method" in msg:
                    self._incoming.put(msg)
                    continue
                with self._lock:
                    slot = self._waiting.pop(msg.get("id"), None)
                if slot is not None:
                    slot.put(msg)
        except OSError:
            pass
        finally:
            self._closed.set()
            with self._lock:
                waiting, self._waiting = self._waiting, {}
            for slot in waiting.values():
                slot.put({"error": {"code": errors.INTERNAL_ERROR, "message": "connection closed"}})
            self._incoming.put(None)

    def _send(self, msg):
        if self._closed.is_set():
            raise errors.ConnectionLost()
        self._t.send_line(json.dumps(msg, separators=(",", ":"), ensure_ascii=False).encode("utf-8"))

    def request(self, method, params=None, timeout=None):
        """Send a request and wait for its result (raises QetError)."""
        rid = next(self._ids)
        slot = queue.Queue(maxsize=1)
        with self._lock:
            self._waiting[rid] = slot
        self._send({"jsonrpc": "2.0", "id": rid, "method": method, "params": params or {}})
        try:
            answer = slot.get(timeout=timeout)
        except queue.Empty:
            with self._lock:
                self._waiting.pop(rid, None)
            raise errors.QetError(errors.INTERNAL_ERROR, f"{method}: no answer within {timeout} s")
        if "error" in answer and answer["error"] is not None:
            raise errors.from_error(answer["error"])
        return answer.get("result")

    def notify(self, method, params=None):
        self._send({"jsonrpc": "2.0", "method": method, "params": params or {}})

    @property
    def closed(self):
        return self._closed.is_set()

    def dispatch(self, timeout=None):
        """Handle the next event or server request. False when the connection is gone."""
        try:
            msg = self._incoming.get(timeout=timeout)
        except queue.Empty:
            return True
        if msg is None:
            return False
        method = msg.get("method")
        params = msg.get("params") or {}
        if method == "event":
            for fn in self.event_handlers.get(params.get("name"), []) + self.event_handlers.get("*", []):
                try:
                    fn(params)
                except Exception as e:  # a handler must not end the add-on
                    self.log(f"event handler for {params.get('name')} failed: {e!r}", "error")
            return True
        rid = msg.get("id")
        fn = self.handlers.get(method)
        try:
            if fn is None:
                raise errors.QetError(errors.METHOD_NOT_FOUND, f"the add-on does not handle {method}")
            result = fn(params)
            if rid is not None:
                self._send({"jsonrpc": "2.0", "id": rid, "result": result})
        except errors.QetError as e:
            if rid is not None:
                self._send({"jsonrpc": "2.0", "id": rid, "error": {"code": e.code, "message": e.message}})
        except Exception as e:
            self.log(f"{method} failed: {e!r}", "error")
            if rid is not None:
                self._send({"jsonrpc": "2.0", "id": rid,
                            "error": {"code": errors.CALL_FAILED, "message": str(e)}})
        return True

    def log(self, message, level="info"):
        try:
            self.request("log.write", {"level": level, "message": str(message)})
        except errors.QetError:
            pass

    def close(self):
        try:
            if not self.closed:
                self.request("session.bye", timeout=2)
        except errors.QetError:
            pass
        self._t.close()
