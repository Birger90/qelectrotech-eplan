# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Tests of the label printing add-on against qet_addon.testing.FakeQet.

Needs the add-on's requirements (PySide6, segno). Run from the add-on folder:
  QT_QPA_PLATFORM=offscreen python -m unittest discover -s tests
"""
import csv
import io
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parents[1]
SDK = HERE.parents[1] / "qet-addon-sdk"
sys.path[:0] = [str(HERE), str(SDK)]
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from qet_addon.testing import FakeQet  # noqa: E402
from labelprint import code128, model, printers  # noqa: E402

# The rows QElectroTech's project database views give (query(), as the
# marking export reads them): two devices, a strip with two terminals,
# one wire (both ends) and a cable
VIEWS = {
    "qet_device_list": [
        {"sid": "=A1+S1-K1", "plant": "A1", "location": "S1", "label": "K1", "fn": 2, "f": "2",
         "art": "3RT2015-1BB41", "des": "Contactor", "man": "Siemens"},
        {"sid": "=A1+S1-Q1", "plant": "A1", "location": "S1", "label": "Q1", "fn": 1, "f": "1",
         "art": "", "des": "", "man": ""}],
    "qet_terminals": [
        {"sid": "=A1+S1-X1", "plant": "A1", "location": "S1", "strip": "X1", "pos": 1, "label": "X1:1",
         "fn": 3, "f": "3", "man": "", "art": "", "su": "{s1}"},
        {"sid": "=A1+S1-X1", "plant": "A1", "location": "S1", "strip": "X1", "pos": 2, "label": "X1:2",
         "fn": 3, "f": "3", "man": "", "art": "", "su": "{s1}"}],
    "qet_wires": [
        {"n": "1.01", "fn": 2, "f": "2", "fs": "=A1+S1-K1", "fd": "K1", "ft": "A1", "ts": "=A1+S1-Q1",
         "td": "Q1", "tt": "2", "plant": "", "location": ""}],
    "qet_cables": [
        {"sid": "-W1", "plant": "", "location": "", "des": "W1", "type": "ÖLFLEX 3G1,5", "fn": 4, "f": "4"}],
}


def query(sql):
    for view, rows in VIEWS.items():
        if "FROM " + view in sql:
            return rows
    return []


def fake():
    return FakeQet(api={
        "query": query,
        "queryError": lambda: "",
        "elementLabel": lambda folio, uuid: {"{a}": "-K1", "{b}": ""}.get(uuid, ""),
    })


class ModelTest(unittest.TestCase):
    def test_collect_and_filter(self):
        with fake() as qet:
            a = qet.addon()
            labels = model.collect(a.api, full_designation=True, both_ends=True)
            # wire end, wire end, strip, terminal, terminal, device, device, cable
            self.assertEqual([x.kind for x in labels], ["wire", "wire", "strip", "terminal", "terminal",
                                                        "device", "device", "cable"])
            self.assertEqual([x.text for x in labels[2:5]], ["=A1+S1-X1", "1", "2"])
            self.assertEqual(labels[5].article, "3RT2015-1BB41")
            only_devices = model.apply(labels, model.Filter(kinds=("device",)))
            self.assertEqual([x.text for x in only_devices], ["=A1+S1-K1", "=A1+S1-Q1"])
            self.assertEqual(len(model.apply(labels, model.Filter(location="S1"))), 5)
            self.assertEqual(len(model.apply(labels, model.Filter(text="/^=A1\\+S1-[KQ]1$/"))), 2)
            self.assertEqual(len(model.apply(labels, model.Filter(folio_from=3))), 5)
            # copies: the cable has two ends
            self.assertEqual(len(model.apply(labels, model.Filter(kinds=("cable",)))), 2)
            self.assertEqual(len(model.apply(labels, model.Filter(kinds=("cable",)), copies=False)), 1)
            a.client.close()

    def test_selection(self):
        with fake() as qet:
            a = qet.addon()
            labels = model.collect(a.api)
            tags = model.selection_tags(a.api, {"folio": 1, "selection": ["{a}", "{b}"]})
            self.assertEqual(tags, {"-K1"})
            chosen = model.apply(labels, model.Filter(only=tuple(tags)))
            self.assertEqual([x.text for x in chosen], ["-K1"])
            self.assertIn(("api.call", {"method": "elementLabel", "args": [1, "{a}"]}), qet.calls)
            a.client.close()

    def test_template_layout(self):
        t = model.Template(width=25, height=9, sheet_width=210, sheet_height=297, margin_left=10, margin_top=10,
                           gap_x=2, gap_y=2)
        self.assertEqual(t.columns(), 7)      # (190 + 2) // 27
        self.assertEqual(t.rows(), 25)        # (277 + 2) // 11
        self.assertEqual(t.position(0), (0, 10, 10))
        self.assertEqual(t.position(8), (0, 37, 21))
        self.assertEqual(t.position(175)[0], 1)
        self.assertEqual(model.Template(width=300).validate()[0][:7], "one lab")
        lab = model.Label("device", "-K1", group="-K1", article="X")
        t.lines = "{text}\n{article}\n{nothing}"
        self.assertEqual(t.text_lines(lab), ["-K1", "X", "{nothing}"])

    def test_templates_saved(self):
        with tempfile.TemporaryDirectory() as d:
            model.save_templates(d, [model.Template(name="A", width=30, code="qr")])
            back = model.load_templates(d)
            self.assertEqual((back[0].name, back[0].width, back[0].code), ("A", 30, "qr"))

    def test_csv(self):
        labels = [model.Label("wire", "1.01", target="-K1:A1"), model.Label("device", "-K1; x")]
        text = model.to_csv(labels, model.Template(lines="{text}\n{target}", code="qr"))
        rows = list(csv.reader(io.StringIO(text), delimiter=";"))
        self.assertEqual(rows[1][:6], ["wire", "1.01", "1.01", "-K1:A1", "", "1.01"])
        self.assertEqual(rows[2][1], "-K1; x")


class Code128Test(unittest.TestCase):
    def test_known_value(self):
        # "PJJ123C" from the worked example of Code 128 B: check value 54
        # computed by hand: start 104 + weighted sum of values
        values = [ord(c) - 32 for c in "PJJ123C"]
        check = (104 + sum(i * v for i, v in enumerate(values, 1))) % 103
        widths = code128.encode("PJJ123C")
        self.assertEqual(len(widths), 6 * (1 + 7 + 1) + 7)
        self.assertEqual(widths[:6], [2, 1, 1, 2, 1, 4])          # start B
        self.assertEqual(widths[-7:], [2, 3, 3, 1, 1, 1, 2])      # stop
        self.assertEqual("".join(map(str, widths[-13:-7])), code128.PATTERNS[check])
        # every symbol is 11 modules, stop 13
        self.assertEqual(sum(widths), 11 * 9 + 13)

    def test_refuses_outside_set_b(self):
        with self.assertRaises(ValueError):
            code128.encode("Ä")


class RenderTest(unittest.TestCase):
    def setUp(self):
        # QApplication, not QGuiApplication: the window test needs widgets,
        # and there can be only one application object
        from PySide6.QtWidgets import QApplication
        self.app = QApplication.instance() or QApplication([])

    def test_pdf_pages_and_text(self):
        from labelprint import render
        labels = [model.Label("device", f"-K{i}") for i in range(30)]
        t = model.Template(width=60, height=20, code="qr", sheet_width=100, sheet_height=100,
                           margin_left=5, margin_top=5, gap_x=0, gap_y=0)
        self.assertEqual(t.per_sheet(), 4 * 1)
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "l.pdf")
            n = render.write_pdf(path, labels, t)
            self.assertEqual(n, 8)
            data = open(path, "rb").read()
            self.assertTrue(data.startswith(b"%PDF"))
            self.assertEqual(data.count(b"/Type /Page\n") + data.count(b"/Type /Page "), 8)

    def test_image_has_ink_where_labels_are(self):
        from labelprint.window import sheet_image
        t = model.Template(width=40, height=12, code="code128", sheet_width=100, sheet_height=50,
                           margin_left=5, margin_top=5)
        img = sheet_image([model.Label("device", "-K1")], t, 0, 4.0)
        # dark pixels inside the first label, none in the empty corner
        dark_in = sum(1 for x in range(20, 180) for y in range(20, 68) if img.pixelColor(x, y).lightness() < 100)
        dark_out = sum(1 for x in range(300, 400) for y in range(150, 200) if img.pixelColor(x, y).lightness() < 100)
        self.assertGreater(dark_in, 200)
        self.assertEqual(dark_out, 0)

    def test_backends(self):
        with fake() as qet, tempfile.TemporaryDirectory() as d:
            a = qet.addon()
            labels = model.collect(a.api, both_ends=True)
            msg = printers.by_id("csv").output(a, labels, model.Template(), os.path.join(d, "x.csv"))
            self.assertIn("8 labels", msg)
            msg = printers.by_id("phoenix").output(a, labels, model.Template(), os.path.join(d, "p.csv"))
            self.assertIn("9 markers", msg)    # the cable twice: one line per marker
            text = open(os.path.join(d, "p.csv"), encoding="utf-8-sig").read()
            self.assertIn('"-W1";"Kabel";"Kabel";"";"ÖLFLEX 3G1,5"', text)
            msg = printers.by_id("system").output(a, labels[:2], model.Template(), os.path.join(d, "s.pdf"))
            self.assertTrue(os.path.getsize(os.path.join(d, "s.pdf")) > 500)
            for dev in ("brother", "zebra", "brady"):
                b = printers.by_id(dev)
                self.assertFalse(b.available)
                with self.assertRaises(printers.NotAvailable):
                    b.output(a, labels, model.Template(), "x")
            a.client.close()


class ProcessTest(unittest.TestCase):
    def test_labels_pdf_command_as_qet_starts_it(self):
        with fake() as qet, tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "sel.pdf")
            env = dict(os.environ, PYTHONPATH=os.pathsep.join([str(SDK), str(HERE)]), QET_ADDON_DATA=d,
                       **qet.environment({"command": "labels-pdf", "folio": 1, "selection": ["{a}"], "path": out}))
            r = subprocess.run([sys.executable, str(HERE / "main.py")], env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertTrue(open(out, "rb").read().startswith(b"%PDF"))
            self.assertEqual(qet.ui_requests[-1][0], "ui.notify")
            self.assertIn("1 labels", qet.ui_requests[-1][1]["message"])


if __name__ == "__main__":
    unittest.main()


class WindowTest(unittest.TestCase):
    def test_window_builds_filters_and_previews(self):
        from PySide6.QtWidgets import QApplication
        app = QApplication.instance() or QApplication([])
        from labelprint.window import LabelWindow
        with fake() as qet, tempfile.TemporaryDirectory() as d:
            a = qet.addon()
            labels = model.collect(a.api)
            w = LabelWindow(a, labels, {"-K1"}, [model.Template(), model.Template(name="QR", code="qr", width=40, height=15)], d)
            w.show()
            app.processEvents()
            # only the selection: one device
            self.assertEqual(w.list.count(), 1)
            w.only_selection.setChecked(False)
            for cb in w.kind_boxes.values():
                cb.setChecked(True)
            self.assertEqual(w.list.count(), 7)
            self.assertEqual(len(w.chosen()), 7)          # one end each: the window asks for one
            w.search.setText("/^-[KQ]1$/")
            self.assertEqual(w.list.count(), 2)
            w.template_box.setCurrentIndex(1)
            self.assertEqual(w.template.code, "qr")
            w.w_width.setValue(50)
            self.assertEqual(w.template.width, 50)
            self.assertFalse(w.preview.pixmap().isNull())
            shot = os.path.join(d, "window.png")
            self.assertTrue(w.grab().save(shot))
            if os.environ.get("LABEL_SCREENSHOT"):
                import shutil
                shutil.copy(shot, os.environ["LABEL_SCREENSHOT"])
            w.close()
            a.client.close()
