# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""A stand-in for QElectroTech, to test add-ons without it.

``FakeQet`` listens on a Unix socket and speaks the add-on protocol:
session.hello with a token, api.call / api.batch against Python functions
you give it, transactions (with rollback of what those functions record),
events you send, ui.* requests answered by functions you give it (and
recorded), settings. It checks messages as QElectroTech does, so a test
against it catches protocol mistakes. Not a model of the project: you
decide what each API method answers.

    with FakeQet(api={"folioCount": lambda: 2}) as qet:
        addon = qet.addon()            # an Addon connected to it
        assert addon.api.folioCount() == 2
"""
import json
import os
import socket
import tempfile
import threading

from . import errors
API_VERSION = "2.0"   # what FakeQet says it speaks

PERMISSIONS = ["project.read", "project.write", "files.write", "network", "ui", "events", "settings", "cad"]


class FakeQet:
    def __init__(self, api=None, ui=None, permissions=None, addon_id="org.example.test", token="t0ken"):
        self.api = dict(api or {})
        self.ui = dict(ui or {})
        self.permissions = list(PERMISSIONS if permissions is None else permissions)
        self.addon_id = addon_id
        self.token = token
        self.calls = []            # (method, params) of everything received
        self.ui_requests = []      # (method, params)
        self.settings = {}
        self.subscriptions = set()
        self.transaction = None    # list of undo callbacks while open
        self.committed = []
        self._dir = tempfile.mkdtemp(prefix="qetfake")
        self.socket_path = os.path.join(self._dir, "qet.sock")
        self._server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._server.bind(self.socket_path)
        self._server.listen(4)
        self._conns = []
        self._running = True
        self._next_request = 1000
        self._answers = {}
        self._thread = threading.Thread(target=self._accept, daemon=True)
        self._thread.start()

    # --- context --------------------------------------------------------
    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        self._running = False
        for c in self._conns:
            try:
                c.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            c.close()
        self._server.close()
        try:
            os.unlink(self.socket_path)
            os.rmdir(self._dir)
        except OSError:
            pass

    def environment(self, invocation=None):
        env = {"QET_ADDON_SOCKET": self.socket_path, "QET_ADDON_TOKEN": self.token,
               "QET_ADDON_ID": self.addon_id, "QET_API_VERSION": API_VERSION}
        if invocation is not None:
            env["QET_ADDON_INVOCATION"] = json.dumps(invocation)
        return env

    def addon(self):
        from .addon import Addon
        from .client import Client
        from .transport import connect
        return Addon(Client(connect(self.socket_path), self.token))

    # --- sending to the add-on -------------------------------------------
    def send_event(self, name, data=None, **extra):
        msg = {"jsonrpc": "2.0", "method": "event", "params": dict({"name": name, "data": data or {}}, **extra)}
        for c in list(self._conns):
            self._write(c, msg)

    def request(self, method, params, timeout=10):
        """Send a request to the (first) add-on and wait for the answer."""
        rid = self._next_request
        self._next_request += 1
        ev = threading.Event()
        self._answers[rid] = [ev, None]
        self._write(self._conns[0], {"jsonrpc": "2.0", "id": rid, "method": method, "params": params})
        if not ev.wait(timeout):
            raise TimeoutError(method)
        return self._answers.pop(rid)[1]

    # --- internals --------------------------------------------------------
    def _write(self, conn, msg):
        conn.sendall(json.dumps(msg, separators=(",", ":")).encode() + b"\n")

    def _accept(self):
        while self._running:
            try:
                conn, _ = self._server.accept()
            except OSError:
                return
            self._conns.append(conn)
            threading.Thread(target=self._serve, args=(conn,), daemon=True).start()

    def _serve(self, conn):
        f = conn.makefile("rb")
        hello = False
        for line in f:
            try:
                msg = json.loads(line)
            except ValueError:
                self._write(conn, {"jsonrpc": "2.0", "id": None,
                                   "error": {"code": errors.PARSE_ERROR, "message": "not JSON"}})
                continue
            if "method" not in msg:
                slot = self._answers.get(msg.get("id"))
                if slot:
                    slot[1] = msg
                    slot[0].set()
                continue
            rid, method, params = msg.get("id"), msg["method"], msg.get("params") or {}
            self.calls.append((method, params))
            if not hello:
                if method != "session.hello" or params.get("token") != self.token or 1 not in params.get("protocol", []):
                    self._write(conn, {"jsonrpc": "2.0", "id": rid, "error": {"code": errors.UNAUTHENTICATED,
                                                                              "message": "unknown token"}})
                    conn.close()
                    return
                hello = True
                self._write(conn, {"jsonrpc": "2.0", "id": rid, "result": {
                    "protocol": 1, "api": "2.0", "qet": "fake", "session": 1, "addon": self.addon_id,
                    "permissions": self.permissions, "platform": "linux"}})
                continue
            try:
                result = self._handle(method, params)
                if rid is not None:
                    self._write(conn, {"jsonrpc": "2.0", "id": rid, "result": result})
            except errors.QetError as e:
                if rid is not None:
                    self._write(conn, {"jsonrpc": "2.0", "id": rid, "error": {"code": e.code, "message": e.message}})
            if method == "session.bye":
                conn.close()
                return

    def _need(self, permission, method):
        if permission not in self.permissions:
            raise errors.QetError(errors.PERMISSION_DENIED, f'{method} needs the permission "{permission}"')

    def _call(self, method, args):
        fn = self.api.get(method)
        if fn is None:
            raise errors.QetError(errors.METHOD_NOT_FOUND, f'no API method "{method}"')
        try:
            r = fn(*args)
        except TypeError as e:
            raise errors.QetError(errors.INVALID_PARAMS, str(e))
        if isinstance(r, tuple) and len(r) == 2 and callable(r[1]):
            value, undo = r     # a method that changes something gives its undo
            if self.transaction is not None:
                self.transaction.append(undo)
            return value
        return r

    def _handle(self, method, p):
        if method == "session.bye":
            return True
        if method == "api.call":
            return self._call(p.get("method"), p.get("args", []))
        if method == "api.batch":
            own = p.get("atomic", True) and self.transaction is None
            if own:
                self.transaction = []
            out = []
            try:
                for c in p.get("calls", []):
                    out.append(self._call(c["method"], c.get("args", [])))
            except errors.QetError:
                if own:
                    for undo in reversed(self.transaction):
                        undo()
                    self.transaction = None
                raise
            if own:
                self.committed.append(p.get("title"))
                self.transaction = None
            return out
        if method == "api.methods":
            return [{"name": n, "permission": "project.read", "params": [], "returns": "?"} for n in self.api]
        if method == "api.version":
            return {"api": "2.0", "protocol": 1, "qet": "fake"}
        if method == "api.capabilities":
            ext = {"cad": {"kind": "messages", "version": "1.0", "prefix": "cad.", "permission": "cad",
                           "methods": ["cad.info", "cad.registerMesh", "cad.meshInfo"]}} if "cad" in self.permissions else {}
            ids = ["api:" + n for n in self.api] + ["api-version:" + v for v in ("1.0", "1.1", "1.2", "2.0")]
            ids += [n for n in ext] + [n + "@" + e["version"] for n, e in ext.items()]
            return {"api": "2.0", "accepted": ["1.0", "1.1", "1.2", "2.0"], "protocol": 1,
                    "methods": sorted(self.api), "extensions": ext, "ids": sorted(ids),
                    "permissions": list(PERMISSIONS), "session": {"api": "2.0", "permissions": sorted(self.permissions)}}
        if method == "transaction.begin":
            self._need("project.write", method)
            if self.transaction is not None:
                raise errors.QetError(errors.INVALID_REQUEST, "a transaction is open already")
            self.transaction = []
            return {"transaction": 1}
        if method in ("transaction.commit", "transaction.rollback"):
            if self.transaction is None:
                raise errors.QetError(errors.NO_TRANSACTION, "no transaction is open")
            if method.endswith("rollback"):
                for undo in reversed(self.transaction):
                    undo()
            else:
                self.committed.append(len(self.transaction))
            self.transaction = None
            return {"committed": method.endswith("commit")}
        if method in ("events.subscribe", "events.unsubscribe"):
            self._need("events", method)
            for e in p.get("events", []):
                (self.subscriptions.add if method.endswith("subscribe") and not method.endswith("unsubscribe")
                 else self.subscriptions.discard)(e)
            return sorted(self.subscriptions)
        if method == "settings.get":
            self._need("settings", method)
            return self.settings.get(p["key"]) if p.get("key") else dict(self.settings)
        if method == "settings.set":
            self._need("settings", method)
            self.settings[p["key"]] = p.get("value")
            return True
        if method == "log.write":
            return True
        if method.startswith("ui."):
            self._need("ui", method)
            self.ui_requests.append((method, p))
            fn = self.ui.get(method)
            return fn(p) if fn else ({"accepted": True, "values": p.get("values", {})} if method == "ui.dialog" else True)
        if method in ("project.list", "project.current", "context.get"):
            fn = self.api.get(method)
            return fn() if fn else ([] if method == "project.list" else {})
        if method.startswith("cad."):
            self._need("cad", method)
            fn = self.api.get(method)
            if fn is None:
                raise errors.QetError(errors.METHOD_NOT_FOUND, method)
            return fn(p)
        raise errors.QetError(errors.METHOD_NOT_FOUND, f'no method "{method}"')
