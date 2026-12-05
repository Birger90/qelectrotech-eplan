# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The add-on object: commands, events, the project API, dialogs, transactions."""
import contextlib
import json
import os
import sys

from . import errors
from .client import Client


class Api:
    """The project API: ``addon.api.elementUuids(0)`` calls api.call.

    Every method of QElectroTech's script API is here by its name (the
    list: ``addon.api.methods()``, or the stubs in api.pyi). Elements,
    conductors and folios are named by uuid strings (folios also by
    index). Many methods answer with a JSON text; ``json(...)`` reads it.
    """

    def __init__(self, client, project=None):
        self._client = client
        self._project = project

    def call(self, method, *args):
        params = {"method": method, "args": list(args)}
        if self._project:
            params["project"] = self._project
        return self._client.request("api.call", params)

    def json(self, method, *args):
        """Call a method that answers with JSON text and read it."""
        value = self.call(method, *args)
        return json.loads(value) if isinstance(value, str) and value else value

    def batch(self, calls, atomic=True, title="batch"):
        """Several calls at once: [("addText", 0, "A", 10, 10), ...].

        atomic: all of them are one undo step, and none stays if one fails.
        """
        params = {"calls": [{"method": c[0], "args": list(c[1:])} for c in calls],
                  "atomic": atomic, "title": title}
        if self._project:
            params["project"] = self._project
        return self._client.request("api.batch", params)

    def methods(self):
        return self._client.request("api.methods")

    def capabilities(self):
        """What this QElectroTech has (api.capabilities): the API versions
        it accepts, the core methods, the extensions of this build and the
        capability ids a manifest can name in "requires"."""
        return self._client.request("api.capabilities")

    def has(self, capability):
        """Whether ``capability`` ("api:addFolio", "cad", "cad@1.0") is there."""
        return capability in self.capabilities()["ids"]

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        return lambda *args: self.call(name, *args)


class Addon:
    """An add-on. Typical use::

        addon = Addon()

        @addon.command("hello")
        def hello(ctx):
            addon.notify(f"{addon.api.folioCount()} folios")

        addon.run()

    An action add-on is started for one command and ends when its handler
    returned; a service add-on stays and gets commands and events until
    QElectroTech closes or stops it.
    """

    def __init__(self, client=None):
        self.client = client or Client.from_environment()
        self.api = Api(self.client)
        self.id = self.client.addon_id
        self.data_dir = os.environ.get("QET_ADDON_DATA", "")
        self.folder = os.environ.get("QET_ADDON_FOLDER", os.getcwd())
        self._commands = {}
        self._events = {}
        self._dock_handlers = {}
        self.client.handlers["command.invoke"] = self._invoke
        self.client.handlers["ui.dockChanged"] = self._dock_changed
        self.client.handlers["ui.dockButton"] = self._dock_button

    # --- registration ---------------------------------------------------
    def command(self, name):
        """Decorator: handle the command ``name`` of the manifest. fn(context dict)."""
        def deco(fn):
            self._commands[name] = fn
            return fn
        return deco

    def on(self, *events):
        """Decorator: handle events (``project.saved``, ``element.added`` ...). fn(event dict)."""
        def deco(fn):
            for e in events:
                self._events.setdefault(e, []).append(fn)
                self.client.event_handlers.setdefault(e, []).append(fn)
            return fn
        return deco

    def on_dock(self, dock):
        """Decorator for changes and button presses in a dock: fn(kind, key, value)."""
        def deco(fn):
            self._dock_handlers[dock] = fn
            return fn
        return deco

    def _invoke(self, params):
        name = params.get("command")
        fn = self._commands.get(name)
        if fn is None:
            raise errors.QetError(errors.METHOD_NOT_FOUND, f"no command {name}")
        return fn(params)

    def _dock_changed(self, p):
        fn = self._dock_handlers.get(p.get("dock"))
        if fn:
            fn("changed", p.get("key"), p.get("value"))

    def _dock_button(self, p):
        fn = self._dock_handlers.get(p.get("dock"))
        if fn:
            fn("button", p.get("button"), None)

    # --- running --------------------------------------------------------
    def run(self):
        """Run: one command (action add-on) or until QElectroTech stops it (service)."""
        if self._events:
            self.client.request("events.subscribe", {"events": sorted(self._events)})
        invocation = os.environ.get("QET_ADDON_INVOCATION")
        code = 0
        try:
            if invocation:
                ctx = json.loads(invocation)
                try:
                    self._invoke(ctx)
                except Exception as e:
                    code = 1
                    self.client.log(f"command {ctx.get('command')} failed: {e!r}", "error")
                    with contextlib.suppress(errors.QetError):
                        self.notify(f"{ctx.get('command')}: {e}", "error")
                    raise
            else:
                while self.client.dispatch():
                    pass
        finally:
            self.client.close()
        return code

    def serve_for(self, seconds):
        """Handle events and requests for a while (tests, waiting for an event)."""
        import time
        end = time.monotonic() + seconds
        while time.monotonic() < end and not self.client.closed:
            self.client.dispatch(timeout=min(0.1, max(0.0, end - time.monotonic())))

    # --- project --------------------------------------------------------
    def projects(self):
        return self.client.request("project.list")

    def current_project(self):
        return self.client.request("project.current")

    def project(self, project_id):
        """The API bound to one open project (by its uuid)."""
        return Api(self.client, project_id)

    def context(self):
        return self.client.request("context.get")

    @contextlib.contextmanager
    def transaction(self, title="changes", project=None):
        """All calls inside are one undo step; an exception undoes them all."""
        params = {"title": title}
        if project:
            params["project"] = project
        self.client.request("transaction.begin", params)
        try:
            yield self.api
        except BaseException:
            with contextlib.suppress(errors.QetError):
                self.client.request("transaction.rollback")
            raise
        else:
            self.client.request("transaction.commit")

    # --- user interface -------------------------------------------------
    def notify(self, message, level="info", timeout=5000):
        return self.client.request("ui.notify", {"message": message, "level": level, "timeout": timeout})

    def status(self, text, item="default"):
        return self.client.request("ui.status", {"text": text, "item": item})

    def progress(self, value, maximum=100, label="", pid="default", done=False):
        return self.client.request("ui.progress", {"id": pid, "value": value, "maximum": maximum,
                                                   "label": label, "done": done})

    def message(self, text, title=None, level="info", buttons=("ok",)):
        p = {"text": text, "level": level, "buttons": list(buttons)}
        if title:
            p["title"] = title
        return self.client.request("ui.message", p)

    def dialog(self, title, fields, values=None, ok_label=None, width=460):
        """A dialog QElectroTech builds from ``fields``; None if cancelled, else the values."""
        p = {"title": title, "fields": fields, "values": values or {}, "width": width}
        if ok_label:
            p["okLabel"] = ok_label
        r = self.client.request("ui.dialog", p)
        return r["values"] if r.get("accepted") else None

    def choose_file(self, mode="open", title="", filter="", path=""):
        files = self.client.request("ui.chooseFile", {"mode": mode, "title": title, "filter": filter, "path": path})
        if mode == "openMany":
            return files
        return files[0] if files else None

    def dock(self, dock, values=None, fields=None, buttons=None, visible=None):
        p = {"dock": dock, "values": values or {}}
        if fields is not None:
            p["fields"] = fields
        if buttons is not None:
            p["buttons"] = buttons
        if visible is not None:
            p["visible"] = visible
        return self.client.request("ui.dock", p)

    def open_project(self, path):
        return self.client.request("ui.openProject", {"path": str(path)})

    def reload_collection(self):
        return self.client.request("ui.reloadCollection")

    # --- settings and log -----------------------------------------------
    def settings(self):
        return self.client.request("settings.get")

    def setting(self, key, default=None):
        v = self.client.request("settings.get", {"key": key})
        return default if v is None else v

    def set_setting(self, key, value):
        return self.client.request("settings.set", {"key": key, "value": value})

    def log(self, message, level="info"):
        self.client.log(message, level)

    def capabilities(self):
        return self.api.capabilities()

    # --- CAD (an extension: only where this build has "cad") ----------
    def cad_info(self):
        return self.client.request("cad.info")

    def register_mesh(self, source, mesh):
        """Show ``mesh`` (.glb or .stl) in the 3D view for the model file ``source``."""
        return self.client.request("cad.registerMesh", {"source": str(source), "mesh": str(mesh)})

    def mesh_info(self, path):
        return self.client.request("cad.meshInfo", {"path": str(path)})


def main(addon_factory=Addon):
    """Entry point helper: build, run, exit with its code."""
    addon = addon_factory()
    sys.exit(addon.run())
