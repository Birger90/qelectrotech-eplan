# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Tests of the add-on SDK against qet_addon.testing.FakeQet (no QElectroTech needed).

Run: python3 -m unittest discover -s misc/qet-addon-sdk/tests
"""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import threading
import time
import unittest

SDK = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SDK))

from qet_addon import Addon, Client, QetError  # noqa: E402
from qet_addon import errors, mesh  # noqa: E402
from qet_addon.testing import FakeQet  # noqa: E402
from qet_addon.transport import connect  # noqa: E402


class SdkTest(unittest.TestCase):
    def test_hello_and_call(self):
        with FakeQet(api={"folioCount": lambda: 3, "folioTitle": lambda i: f"F{i}"}) as qet:
            a = qet.addon()
            self.assertEqual(a.id, "org.example.test")
            self.assertEqual(a.api.folioCount(), 3)
            self.assertEqual(a.api.folioTitle(2), "F2")
            self.assertEqual(qet.calls[0][0], "session.hello")
            self.assertEqual(qet.calls[0][1]["protocol"], [1])
            a.client.close()

    def test_capabilities(self):
        # API 2: what this QElectroTech has, asked before using it; the
        # SDK leaves the API to the manifest (no "api" at hello)
        with FakeQet(api={"folioCount": lambda: 1}, permissions=["project.read"]) as qet:
            a = qet.addon()
            self.assertNotIn("api", qet.calls[0][1])
            caps = a.capabilities()
            self.assertIn("1.0", caps["accepted"])
            self.assertIn("2.0", caps["accepted"])
            self.assertTrue(a.api.has("api:folioCount"))
            self.assertFalse(a.api.has("cad"))
            a.client.close()
        with FakeQet(api={}, permissions=["cad"]) as qet:
            a = qet.addon()
            self.assertTrue(a.api.has("cad@1.0"))
            a.client.close()

    def test_wrong_token_is_refused(self):
        with FakeQet() as qet:
            with self.assertRaises(QetError) as cm:
                Client(connect(qet.socket_path), "wrong")
            self.assertEqual(cm.exception.code, errors.UNAUTHENTICATED)

    def test_errors_become_exceptions(self):
        with FakeQet(api={"x": lambda: 1}, permissions=["project.read"]) as qet:
            a = qet.addon()
            with self.assertRaises(errors.MethodNotFound):
                a.api.nothing()
            with self.assertRaises(errors.InvalidParams):
                a.api.x(1, 2)
            with self.assertRaises(errors.PermissionDenied):
                a.notify("hi")
            a.client.close()

    def test_json_helper(self):
        with FakeQet(api={"markings": lambda opts: json.dumps({"devices": [{"tag": "-K1"}]})}) as qet:
            a = qet.addon()
            self.assertEqual(a.api.json("markings", "")["devices"][0]["tag"], "-K1")
            a.client.close()

    def test_transaction_commit_and_rollback(self):
        texts = []

        def add_text(folio, text, x, y):
            texts.append(text)
            return len(texts) - 1, (lambda: texts.pop())
        with FakeQet(api={"addText": add_text}) as qet:
            a = qet.addon()
            with a.transaction("two texts"):
                a.api.addText(0, "A", 1.0, 1.0)
                a.api.addText(0, "B", 1.0, 2.0)
            self.assertEqual(texts, ["A", "B"])
            with self.assertRaises(RuntimeError):
                with a.transaction("fails"):
                    a.api.addText(0, "C", 1.0, 3.0)
                    raise RuntimeError("stop")
            self.assertEqual(texts, ["A", "B"], "rollback took C away")
            a.client.close()

    def test_atomic_batch_undoes_all_on_error(self):
        texts = []

        def add_text(folio, text, x, y):
            texts.append(text)
            return len(texts) - 1, (lambda: texts.pop())
        with FakeQet(api={"addText": add_text}) as qet:
            a = qet.addon()
            r = a.api.batch([("addText", 0, "A", 0, 0), ("addText", 0, "B", 0, 0)])
            self.assertEqual(r, [0, 1])
            with self.assertRaises(errors.MethodNotFound):
                a.api.batch([("addText", 0, "C", 0, 0), ("nope",)])
            self.assertEqual(texts, ["A", "B"])
            a.client.close()

    def test_events_reach_handlers(self):
        with FakeQet() as qet:
            a = qet.addon()
            seen = []

            @a.on("element.added")
            def added(ev):
                seen.append(ev["data"]["uuid"])
            a.client.request("events.subscribe", {"events": ["element.added"]})
            self.assertIn("element.added", qet.subscriptions)
            qet.send_event("element.added", {"uuid": "{1}"})
            qet.send_event("project.saved", {})
            a.serve_for(0.3)
            self.assertEqual(seen, ["{1}"])
            a.client.close()

    def test_service_command_invoke(self):
        with FakeQet(api={"folioCount": lambda: 5}) as qet:
            a = qet.addon()

            @a.command("count")
            def count(ctx):
                return a.api.folioCount() + ctx.get("extra", 0)
            t = threading.Thread(target=a.serve_for, args=(2.0,))
            t.start()
            answer = qet.request("command.invoke", {"command": "count", "extra": 1})
            self.assertEqual(answer["result"], 6)
            answer = qet.request("command.invoke", {"command": "missing"})
            self.assertEqual(answer["error"]["code"], errors.METHOD_NOT_FOUND)
            t.join()
            a.client.close()

    def test_dialog_and_settings(self):
        with FakeQet(ui={"ui.dialog": lambda p: {"accepted": True, "values": {"w": 20}}}) as qet:
            a = qet.addon()
            v = a.dialog("Size", [{"key": "w", "type": "double", "label": "Width"}], {"w": 10})
            self.assertEqual(v, {"w": 20})
            a.set_setting("template", {"w": 20})
            self.assertEqual(a.setting("template"), {"w": 20})
            self.assertEqual(a.setting("missing", 7), 7)
            a.client.close()

    def test_action_addon_runs_one_command_as_process(self):
        """An action add-on as QElectroTech starts it: env variables, one command, exit 0."""
        with FakeQet(api={"folioCount": lambda: 4}) as qet, tempfile.TemporaryDirectory() as d:
            script = pathlib.Path(d, "main.py")
            script.write_text(
                "from qet_addon import Addon\n"
                "addon = Addon()\n"
                "@addon.command('hello')\n"
                "def hello(ctx):\n"
                "    addon.notify(f\"{addon.api.folioCount()} folios, folio {ctx['folio']}\")\n"
                "raise SystemExit(addon.run())\n")
            env = dict(os.environ, PYTHONPATH=str(SDK), **qet.environment({"command": "hello", "folio": 2}))
            r = subprocess.run([sys.executable, str(script)], env=env, capture_output=True, text=True, timeout=30)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(qet.ui_requests[0], ("ui.notify", {"message": "4 folios, folio 2", "level": "info", "timeout": 5000}))

    def test_crashing_handler_reports_and_exits_nonzero(self):
        with FakeQet() as qet, tempfile.TemporaryDirectory() as d:
            script = pathlib.Path(d, "main.py")
            script.write_text(
                "from qet_addon import Addon\naddon = Addon()\n"
                "@addon.command('boom')\ndef boom(ctx):\n    raise ValueError('broken')\n"
                "raise SystemExit(addon.run())\n")
            env = dict(os.environ, PYTHONPATH=str(SDK), **qet.environment({"command": "boom"}))
            r = subprocess.run([sys.executable, str(script)], env=env, capture_output=True, text=True, timeout=30)
            self.assertNotEqual(r.returncode, 0)
            self.assertEqual(qet.ui_requests[0][0], "ui.notify")
            self.assertEqual(qet.ui_requests[0][1]["level"], "error")

    def test_connection_lost_fails_waiting_calls(self):
        qet = FakeQet(api={"slow": lambda: time.sleep(5)})
        a = qet.addon()
        threading.Timer(0.3, qet.close).start()
        with self.assertRaises(QetError):
            a.api.slow()
        self.assertTrue(a.client.closed)

    def test_glb_round_trip(self):
        with tempfile.TemporaryDirectory() as d:
            p = mesh.Part([(0, 0, 0), (10, 0, 0), (0, 5, 0), (0, 0, 2)], [(0, 1, 2), (0, 1, 3)], (1, 0, 0, 1), name="red")
            path = mesh.write_glb(os.path.join(d, "m.glb"), [p])
            back = mesh.read_glb(path)
            self.assertEqual(len(back), 1)
            self.assertEqual(back[0].triangles, [(0, 1, 2), (0, 1, 3)])
            self.assertEqual(back[0].vertices[1], (10.0, 0.0, 0.0))
            self.assertEqual(tuple(back[0].color), (1.0, 0.0, 0.0, 1.0))
            stl = mesh.write_stl(os.path.join(d, "m.stl"), [p])
            self.assertEqual(os.path.getsize(stl), 84 + 2 * 50)


if __name__ == "__main__":
    unittest.main()
