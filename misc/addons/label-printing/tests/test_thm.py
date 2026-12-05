# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The THM print, marking export and M-Print PRO of the add-on: the checks
of the fork's own tests up to 1.74.2 (tests/qttest/tst_thmprint.cpp,
tst_thmlayouts.cpp, tst_thmprintdialog.cpp), ported with the same
expected values when the code left the core.

  QT_QPA_PLATFORM=offscreen python -m unittest discover -s tests
"""
import os
import pathlib
import socket
import sys
import tempfile
import threading
import time
import unittest
from datetime import datetime

HERE = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE), str(HERE.parents[1] / "qet-addon-sdk")]
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ["QET_ADDON_LANG"] = "en"

from labelprint import legacy, marking, mprintpro  # noqa: E402
from labelprint.store import Store, memory  # noqa: E402
from labelprint.thm import catalog as thmcatalog  # noqa: E402
from labelprint.thm import client as thmclient  # noqa: E402
from labelprint.thm import job as thmjob  # noqa: E402
from labelprint.thm import layouts as thmlayouts  # noqa: E402
from labelprint.thm import materials as thmmaterials  # noqa: E402
from labelprint.thm import printers as thmprinters  # noqa: E402

FIXTURES = HERE / "tests" / "fixtures"
L = thmjob.Label


def small():
    return thmjob.Profile(width=12, height=6, gap=2, sensor=thmjob.GAP, margin_left=0, margin_right=0)


class FakePrinter:
    """A THM printer on localhost: answers v, ESC s, ESC l."""

    def __init__(self):
        self.version = b"9.99 Jan 01, 2026 (TEST MODEL)\r"
        self.status = b"Y-000000Y"
        self.material = b"Y0037"
        self.silent = False
        self.received = b""
        self.connections = 0
        self.closed = 0
        self.server = socket.socket()
        self.server.bind(("127.0.0.1", 0))
        self.server.listen(8)
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while True:
            try:
                c, _ = self.server.accept()
            except OSError:
                return
            self.connections += 1
            threading.Thread(target=self._one, args=(c,), daemon=True).start()

    def _one(self, c):
        with c:
            while True:
                try:
                    data = c.recv(65536)
                except OSError:
                    break
                if not data:
                    break
                self.received += data
                if self.silent:
                    continue
                if data == b"v\r":
                    c.sendall(self.version)
                elif data == b"\x1bs":
                    c.sendall(self.status)
                elif data == b"\x1bl":
                    c.sendall(self.material)
        self.closed += 1

    def close(self):
        self.server.close()


class FakeLpd:
    """An LPD queue (RFC 1179): a zero byte for the queue, each subcommand
    line and each file; refuse_at answers 1 to that step instead."""

    def __init__(self, refuse_at=0):
        self.received = b""
        self.refuse_at = refuse_at
        self.steps = 0
        self.server = socket.socket()
        self.server.bind(("127.0.0.1", 0))
        self.server.listen(4)
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        c, _ = self.server.accept()
        buf, file_left, opened = b"", 0, False
        with c:
            while True:
                data = c.recv(65536)
                if not data:
                    return
                buf += data
                while True:
                    if file_left > 0:
                        if len(buf) < file_left:
                            break
                        used, file_left = file_left, 0
                    else:
                        end = buf.find(b"\n")
                        if end < 0:
                            break
                        used = end + 1
                        if opened:
                            file_left = int(buf[1:end].split(b" ")[0]) + 1
                        opened = True
                    self.received += buf[:used]
                    buf = buf[used:]
                    self.steps += 1
                    c.sendall(b"\1" if self.steps == self.refuse_at else b"\0")


def wait_for(condition, seconds=2.0):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if condition():
            return True
        time.sleep(0.01)
    return condition()


class Job(unittest.TestCase):
    def test_one_label(self):
        data, error = thmjob.build([L("X1", 3)], small())
        self.assertEqual(error, "")
        self.assertEqual(data, b"m m\rJ\rS l1;0,0,6,8,12\rT 0,4.5,0,3,3;[J:c12]X1\rA 3\r")

    def test_heat_rotate_margins(self):
        p = small()
        p.sensor, p.gap, p.margin_left, p.margin_right, p.offset_x = thmjob.ENDLESS, 0.5, 1, 1.5, 0.25
        p.text_size, p.baseline, p.font = 2.5, 5, 5
        p.set_heat, p.speed, p.heat, p.transfer, p.rotate = True, 50, -2, True, True
        data, _ = thmjob.build([L("-K1", 1), L("-K2", 2)], p)
        self.assertEqual(data, b"m m\rJ\rH 50,-2,T\rS e;0.25,0,6,6.5,12\rO R\rT 1,5,0,5,2.5;[J:c9.5]-K1\rA 1\r"
                               b"m m\rJ\rH 50,-2,T\rS e;0.25,0,6,6.5,12\rO R\rT 1,5,0,5,2.5;[J:c9.5]-K2\rA 2\r")
        p.transfer = False
        self.assertIn(b"H 50,-2,D\r", thmjob.build([L("A", 1)], p)[0])

    def test_utf8_and_escaping(self):
        data, _ = thmjob.build([L("Ü1[2]\nB", 1)], small())
        self.assertTrue(data.startswith(b"\x1boUTF-8;m m\r"))
        self.assertIn("[J:c12]Ü1[U:$5B]2] B\r".encode(), data)
        two, _ = thmjob.build([L("A", 1), L("µ", 1)], small())
        self.assertEqual(two.count(b"\x1boUTF-8;"), 1)
        self.assertTrue(two.startswith(b"m m\r"))

    def test_columns(self):
        p = small()
        p.columns, p.column_pitch = 3, 15
        data, _ = thmjob.build([L("A", 2), L("B", 1), L("C", 4)], p)
        size = b"S l1;0,0,6,8,42\r"
        self.assertEqual(data, b"m m\rJ\r" + size +
                         b"T 0,4.5,0,3,3;[J:c12]A\rT 15,4.5,0,3,3;[J:c12]A\rT 30,4.5,0,3,3;[J:c12]B\rA 1\r"
                         b"m m\rJ\r" + size +
                         b"T 0,4.5,0,3,3;[J:c12]C\rT 15,4.5,0,3,3;[J:c12]C\rT 30,4.5,0,3,3;[J:c12]C\rA 1\r"
                         b"m m\rJ\r" + size + b"T 0,4.5,0,3,3;[J:c12]C\rA 1\r")
        same, _ = thmjob.build([L("D", 6)], p)
        self.assertEqual(same.count(b"J\r"), 1)
        self.assertTrue(same.endswith(b"A 2\r"))

    def test_refused(self):
        self.assertEqual(thmjob.build([L("X", 1)], thmjob.Profile())[0], b"")
        p = small()
        p.margin_left = p.margin_right = 6
        self.assertTrue(thmjob.validate(p))
        p = small()
        p.set_heat, p.speed, p.heat = True, 50, 21
        self.assertTrue(thmjob.validate(p))
        p.heat = -11
        self.assertTrue(thmjob.validate(p))
        p.heat = -10
        self.assertEqual(thmjob.validate(p), "")
        p.speed = 60
        self.assertTrue(thmjob.validate(p))
        for s in (30, 40, 50, 75, 100, 125):
            p.speed = s
            self.assertEqual(thmjob.validate(p), "")
        p = small()
        p.width, p.column_pitch, p.columns = 20, 21, 5
        self.assertEqual(thmjob.validate(p), "")
        p.columns = 6
        self.assertTrue(thmjob.validate(p))
        data, error = thmjob.build([], small())
        self.assertEqual(data, b"")
        self.assertTrue(error)

    def test_defaults_and_numbers(self):
        self.assertEqual((thmjob.Profile().margin_left, thmjob.Profile().margin_right), (0.5, 0.5))
        self.assertEqual(thmjob.number(6), "6")
        self.assertEqual(thmjob.number(6.5), "6.5")
        self.assertEqual(thmjob.number(0.126), "0.13")
        self.assertEqual(thmjob.number(-0.001), "0")

    def test_labels_merged(self):
        a = marking.Item(text="101")
        b = marking.Item(text="W1", count=2)
        empty = marking.Item(text="  ")
        items = [a, a, b, empty, a]
        merged = thmjob.to_labels(items, 2, True)
        self.assertEqual([(l.text, l.count) for l in merged], [("101", 6), ("W1", 4)])
        self.assertEqual(thmjob.label_count(merged), 10)
        single = thmjob.to_labels(items, 1, False)
        self.assertEqual((len(single), thmjob.label_count(single)), (4, 5))

    def test_status_replies(self):
        s = thmjob.parse_status(b"Y-000000Y")
        self.assertTrue(s.valid and s.online and not s.has_error() and s.pending == 0 and s.interpreter_active)
        s = thmjob.parse_status(b"NE000012N\r\n")
        self.assertTrue(s.valid and not s.online and s.has_error())
        self.assertEqual((s.error, s.pending, s.interpreter_active), ("E", 12, False))
        self.assertIn(thmjob.error_text("E"), thmjob.status_text(s))
        self.assertEqual(thmjob.parse_status(b"YF000001Y").error, "F")
        self.assertIn("?", thmjob.error_text("?"))
        for bad in (b"Y-00a000Y", b"Y-000000", b"X-000000Y", b"Y#000000Y", b""):
            self.assertFalse(thmjob.parse_status(bad).valid, bad)

    def test_material_replies(self):
        m = thmjob.parse_material(b"Y0037")
        self.assertTrue(m.valid and m.synchronized and m.pitch == 37)
        m = thmjob.parse_material(b"N0000\r")
        self.assertTrue(m.valid and not m.synchronized and m.pitch == 0)
        for bad in (b"Y00x7", b"Y037", b"A0037"):
            self.assertFalse(thmjob.parse_material(bad).valid)
        p = small()
        p.height, p.gap = 35, 2
        fit = lambda r: thmjob.material_fit(thmjob.parse_material(r), p)  # noqa: E731
        self.assertEqual([fit(b"Y0037"), fit(b"Y0038"), fit(b"Y0039"), fit(b"Y0000")],
                         [thmjob.FITS, thmjob.FITS, thmjob.DIFFERS, thmjob.UNKNOWN])


def printer(ident, material):
    return thmprinters.Printer(id=ident, name="Printer " + ident, host="127.0.0.1", material_no=material,
                               profile=small())


class Printers(unittest.TestCase):
    def test_choice(self):
        self.assertEqual(thmprinters.choose([], "BSP-1")[0], thmprinters.NO_PRINTERS)
        lst = [printer("a", "BSP-1"), printer("b", "bsp - 2"), printer("c", "BSP-2")]
        self.assertEqual(thmprinters.choose(lst, "")[0], thmprinters.NO_MATERIAL)
        outcome, matches, message = thmprinters.choose(lst, "BSP-3")
        self.assertEqual(outcome, thmprinters.NO_MATCH)
        self.assertIn("BSP-3", message)
        self.assertEqual(thmprinters.choose(lst, " bsp-1 ")[:2], (thmprinters.UNIQUE, [0]))
        self.assertEqual(thmprinters.choose(lst, "BSP-2")[:2], (thmprinters.SEVERAL, [1, 2]))

    def test_settings_round_trip(self):
        p = printer("THM1", "BSP-1001")
        p.profile.columns, p.profile.column_pitch, p.profile.sensor, p.profile.rotate = 2, 12.5, thmjob.REFLECT_TOP, True
        st = {}
        thmprinters.save(st, [p, printer("THM2", "BSP-1002")])
        back = thmprinters.load(st)
        self.assertEqual(back[0].profile.column_pitch, 12.5)
        self.assertEqual(back[0].profile.sensor, thmjob.REFLECT_TOP)
        self.assertTrue(back[0].profile.rotate)
        self.assertEqual(thmjob.build([L("Z", 5)], back[0].profile), thmjob.build([L("Z", 5)], p.profile))
        self.assertEqual(thmprinters.index_of(back, "thm2"), 1)
        self.assertEqual(thmprinters.validate(back[0]), "")
        no_host = thmprinters.from_dict(thmprinters.to_dict(back[0]))
        no_host.host = ""
        self.assertTrue(thmprinters.validate(no_host))
        no_material = thmprinters.from_dict(thmprinters.to_dict(back[0]))
        no_material.material_no = "  "
        self.assertTrue(thmprinters.validate(no_material))
        thmprinters.save(st, [back[1]])
        self.assertEqual(len(thmprinters.load(st)), 1)

    def test_files_found_in_data_folder(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "mprint-multimark-layouts.json")
            open(path, "w").close()
            thmprinters.set_data_dirs([d])
            try:
                self.assertEqual(thmprinters.layouts_file({"layoutsFile": os.path.join(d, "gone.json")}),
                                 path.replace("\\", "/"))
            finally:
                thmprinters.set_data_dirs([])

    def test_usual_and_loaded(self):
        p = thmprinters.Printer(id="thm1", name="Test", host="127.0.0.1")
        thmprinters.confirm_loading(p, "9900000001", "TEST SINGLE GE", datetime(2026, 1, 2, 3, 4, 5), True)
        self.assertFalse(thmprinters.changed_from_usual(p))
        thmprinters.confirm_loading(p, "9900000002", "TEST THREE GE", datetime(2026, 1, 3, 8, 0))
        self.assertTrue(thmprinters.changed_from_usual(p))
        p.roller = "test roller"
        st = {}
        thmprinters.save(st, [p])
        back = thmprinters.load(st)[0]
        self.assertEqual((back.material_no, back.usual_material_no, back.loaded_at, back.roller),
                         ("9900000002", "9900000001", "2026-01-03T08:00:00", "test roller"))
        self.assertEqual(thmprinters.choose([back], "9900000002")[0], thmprinters.UNIQUE)
        self.assertEqual(thmprinters.choose([back], "9900000001")[0], thmprinters.NO_MATCH)
        self.assertEqual(thmprinters.validate(back, False), "")
        self.assertTrue(thmprinters.validate(back))


class Catalog(unittest.TestCase):
    def test_catalog(self):
        v, error = thmcatalog.read(str(FIXTURES / "thm_catalog_example.mca"))
        self.assertEqual(error, "")
        self.assertEqual(len(v), 3)
        self.assertEqual((v[0].material_no, v[0].name), ("BSP-1001", "Example 12 x 6"))
        self.assertEqual(v[1].description, "Example card, 17 x 9 mm")
        self.assertEqual((v[2].material_no, v[2].name), ("BSP-1003", "Example sleeve ÄÖÜ"))
        self.assertEqual(thmcatalog.title(v[0]), "BSP-1001 – Example 12 x 6")
        self.assertEqual(thmcatalog.parse(b"<other/>")[0], [])
        self.assertTrue(thmcatalog.parse(b"<other/>")[1])
        empty, error = thmcatalog.parse(b'<multiprint_catalog><cat_item title="X"/></multiprint_catalog>')
        self.assertEqual(empty, [])
        self.assertIn("MultiMark", error)
        self.assertTrue(thmcatalog.parse(b"<multiprint_catalog><cat_item")[1])
        self.assertEqual(thmcatalog.read("/no/such/file.mca")[0], [])


class Layouts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.all, error = thmlayouts.read(str(FIXTURES / "thm_layouts_example.json"))
        assert error == "", error
        assert len(cls.all) == 6

    def variant(self, article):
        return self.all[thmlayouts.best(self.all, article)]

    def profile(self, article, family):
        p, error = thmlayouts.profile(self.variant(article), family)
        self.assertIsNotNone(p, error)
        return p

    def test_geometry(self):
        v = self.variant("9900000002")
        self.assertEqual((v.columns, v.first_x, v.column_pitch, v.marker_width, v.page_width, v.orientation,
                          v.position_y, v.refusal), (3, 2.0, 16.0, 14.0, 50.0, 90, -0.5, ""))

    def test_best_skips_refused(self):
        both = thmlayouts.find(self.all, "9900000001")
        self.assertEqual(len(both), 2)
        self.assertTrue(self.all[both[1]].refusal)
        self.assertEqual(thmlayouts.best(self.all, "9900000001"), both[0])
        self.assertEqual(thmlayouts.find(self.all, "9900000001/test_missing.mcf"), [both[1]])

    def test_single_label(self):
        p = self.profile("9900000001", thmjob.MULTIMARK)
        self.assertLess(abs(p.text_size - 3.175), 0.01)
        data, error = thmjob.build([L("A1", 2)], p)
        self.assertEqual(error, "")
        expected = ("m m\rzO\rJ\rH 40,12,T\rS l1;0,-0.5,9,9,60\rO P\rT 31," + thmjob.number(2.5 + p.text_size / 2)
                    + ",0,3," + thmjob.number(p.text_size) + ";[J:c14]A1\rA 2\r").encode()
        self.assertEqual(data, expected)

    def test_three_columns_turned(self):
        p = self.profile("9900000002", thmjob.MULTIMARK)
        self.assertEqual(p.text_size, 2.82)
        data, _ = thmjob.build([L("A", 1), L("B", 1), L("C", 1)], p)
        self.assertEqual(data, b"m m\rzO\rJ\rH 40,10,T,B30\rS l1;0,-0.5,12,12,50\rO T,P\r"
                               b"T 10.41,12,90,3,2.82;[J:c12]A\rT 26.41,12,90,3,2.82;[J:c12]B\r"
                               b"T 42.41,12,90,3,2.82;[J:c12]C\rA 1\r")
        self.assertEqual(self.profile("9900000002", thmjob.MMP).speed, 50)

    def test_pitched_strip(self):
        p = self.profile("9900000003", thmjob.MULTIMARK)
        self.assertEqual(p.text_size, 2.12)
        data, _ = thmjob.build([L("X", 1)], p)
        self.assertEqual(data, b"m m\rzO\rJ\rH 40,12,T\rS l1;0,0,3,3,5\rO P\rT 0,2.56,0,3,2.12;[J:c5]X\rA 1\r")

    def test_refused(self):
        endless = self.variant("9900000004")
        self.assertIn("multi_rows", endless.refusal)
        p, error = thmlayouts.profile(endless, thmjob.MULTIMARK)
        self.assertIsNone(p)
        self.assertIn("multi_rows", error)
        p, error = thmlayouts.profile(self.variant("9900000005"), thmjob.MULTIMARK)
        self.assertIsNone(p)
        self.assertIn("106", error)

    def test_family_limits(self):
        p = self.profile("9900000001", thmjob.MULTIMARK)
        p.heat = -15
        self.assertEqual(thmjob.validate(p), "")
        p.family = thmjob.MMP
        self.assertTrue(thmjob.validate(p))
        p.heat, p.speed = 0, 150
        self.assertTrue(thmjob.validate(p))
        p.family = thmjob.MULTIMARK
        self.assertEqual(thmjob.validate(p), "")
        self.assertEqual(thmjob.family_from_model("5.36 Feb 23, 2021 (THM MultiMark)"), thmjob.MULTIMARK)
        self.assertEqual(thmjob.family_from_model("4.29 Jan 03, 2017 (THM MMP)"), thmjob.MMP)
        self.assertEqual(thmjob.family_from_model(""), thmjob.MMP)

    def test_job_profile_source(self):
        own = thmprinters.Printer(name="Test", model="THM MultiMark")
        own.profile.width, own.profile.height = 12, 6
        p, source, _ = thmlayouts.job_profile(self.all, "9900000002", own)
        self.assertEqual(p.speed, 40)
        self.assertIn("test_three.mcf", source)
        p, _, _ = thmlayouts.job_profile(self.all, "1234", own)
        self.assertEqual(p.width, 12.0)
        self.assertIsNone(thmlayouts.job_profile(self.all, "9900000004", own)[0])

    def test_materials(self):
        c = thmmaterials.colour_of
        self.assertEqual(c("TEST SINGLE GE"), "Gelb")
        self.assertEqual(c("X 9", "Marker, Farbe: weiß, Halogenfrei"), "Weiß")
        self.assertEqual(c("X W-DS"), "Weiß")
        self.assertEqual(c("X Y30M"), "Gelb")
        self.assertEqual(c("X RT/WS"), "Rot/Weiß")
        self.assertEqual(c("X VPE100"), "")
        loaded = thmprinters.Printer(name="Halle", material_no="9900000002")
        entries = thmmaterials.entries(self.all, [], [loaded])
        self.assertEqual(len(entries), 6)

        def count(**kw):
            f = thmmaterials.Filter(**kw)
            return sum(1 for e in entries if thmmaterials.matches(e, f))
        self.assertEqual(count(), 4)
        self.assertEqual(count(printable_only=False), 6)
        self.assertEqual(count(colour="gelb"), 2)
        self.assertEqual(count(size="14 × 12 mm"), 1)
        self.assertEqual(count(text="strip ws"), 1)
        self.assertEqual(count(text="9900000001"), 1)
        self.assertEqual(count(loaded_only=True), 1)
        self.assertEqual([e.loaded_on for e in entries if e.article == "9900000002"], [["Halle"]])
        self.assertEqual(thmmaterials.sizes(entries), ["3 × 5 mm", "14 × 12 mm", "16 × 5 mm", "110 × 10 mm"])


class Client(unittest.TestCase):
    def test_queries(self):
        fake = FakePrinter()
        c = thmclient.Client("127.0.0.1", fake.port)
        c.set_timeouts(2000, 2000)
        r = c.run(thmclient.VERSION)
        self.assertTrue(r.ok, r.error)
        self.assertEqual(thmjob.parse_version(r.data), "9.99 Jan 01, 2026 (TEST MODEL)")
        r = c.run(thmclient.STATUS)
        self.assertEqual((r.ok, r.data), (True, b"Y-000000Y"))
        r = c.run(thmclient.MATERIAL)
        self.assertEqual(thmjob.parse_material(r.data).pitch, 37)
        fake.status = b"NE000002N\r\n"
        r = c.run(thmclient.STATUS)
        self.assertEqual(thmjob.parse_status(r.data).error, "E")
        self.assertEqual(fake.received, b"v\r\x1bs\x1bl\x1bs")
        self.assertEqual(fake.connections, 4)
        fake.close()

    def test_sends(self):
        fake = FakePrinter()
        c = thmclient.Client("127.0.0.1", fake.port)
        c.set_pauses(0, 0)
        data, _ = thmjob.build([L("101", 2)], small())
        self.assertTrue(c.run(thmclient.JOB, data).ok)
        self.assertTrue(wait_for(lambda: fake.received == data))
        self.assertTrue(wait_for(lambda: fake.closed == 1))
        fake.received = b""
        for r in (thmclient.PAUSE, thmclient.RESUME, thmclient.CANCEL):
            self.assertTrue(c.run(r).ok)
        self.assertTrue(wait_for(lambda: fake.received == b"\x1bp1\x1bp0\x1bt"), fake.received)
        fake.close()

    def test_lpd_steps(self):
        steps = thmclient.lpd_steps("lp", b"A 1\r", 7)
        control = b"Hqet\nPqet\nldfA007qet\nNdfA007qet\n"
        self.assertEqual(steps, [b"\x02lp\n", b"\x034 dfA007qet\n", b"A 1\r\0",
                                 b"\x02" + str(len(control)).encode() + b" cfA007qet\n", control + b"\0"])
        self.assertEqual(thmclient.transport_from_key("LPD"), thmclient.LPD)
        self.assertEqual(thmclient.transport_from_key("anything"), thmclient.RAWIP)

    def test_lpd(self):
        lpd, raw = FakeLpd(), FakePrinter()
        c = thmclient.Client("127.0.0.1", raw.port)
        c.set_job_transport(thmclient.LPD, "lp", lpd.port)
        data, _ = thmjob.build([L("101", 2)], small())
        r = c.run(thmclient.JOB, data)
        self.assertTrue(r.ok, r.error)
        self.assertEqual(lpd.steps, 5)
        self.assertTrue(lpd.received.startswith(b"\x02lp\n\x03"))
        self.assertIn(data + b"\0", lpd.received)
        self.assertEqual(raw.received, b"")   # nothing of the job on RawIP; queries still go there
        self.assertTrue(c.run(thmclient.STATUS).ok)
        self.assertEqual(raw.received, b"\x1bs")
        raw.close()

    def test_lpd_refused(self):
        lpd = FakeLpd(refuse_at=3)
        c = thmclient.Client("127.0.0.1", 9100)
        c.set_job_transport(thmclient.LPD, "lp", lpd.port)
        r = c.run(thmclient.JOB, b"A 1\r")
        self.assertFalse(r.ok)
        self.assertIn("LPD", r.error)
        self.assertEqual(lpd.steps, 3)

    def test_waits_between_queries(self):
        fake = FakePrinter()
        c = thmclient.Client("127.0.0.1", fake.port)
        c.set_pauses(300, 400)
        self.assertTrue(c.run(thmclient.STATUS).ok)
        t = time.monotonic()
        self.assertTrue(c.run(thmclient.STATUS).ok)
        self.assertGreaterEqual(time.monotonic() - t, 0.25)
        self.assertTrue(c.run(thmclient.CANCEL).ok)
        t = time.monotonic()
        self.assertTrue(c.run(thmclient.MATERIAL).ok)
        self.assertGreaterEqual(time.monotonic() - t, 0.35)
        fake.close()

    def test_errors(self):
        c = thmclient.Client()
        c.set_timeouts(2000, 300)
        r = c.run(thmclient.STATUS)
        self.assertFalse(r.ok)
        self.assertTrue(r.error)
        probe = socket.socket()
        probe.bind(("127.0.0.1", 0))
        closed_port = probe.getsockname()[1]
        probe.close()
        c.set_target("127.0.0.1", closed_port)
        r = c.run(thmclient.STATUS)
        self.assertFalse(r.ok)
        self.assertIn(str(closed_port), r.error)
        fake = FakePrinter()
        fake.silent = True
        c.set_target("127.0.0.1", fake.port)
        t = time.monotonic()
        r = c.run(thmclient.STATUS)
        self.assertFalse(r.ok)
        self.assertLess(time.monotonic() - t, 3)
        fake.silent = False
        fake.material = b"Y00"
        r = c.run(thmclient.MATERIAL)
        self.assertFalse(r.ok)
        self.assertIn("Y00", r.error)
        fake.close()


class Marking(unittest.TestCase):
    ITEMS = [marking.Item(kind=marking.WIRE, text="1.01", group="-K1:A1", target="-Q1:2", folio="2", folio_number=2),
             marking.Item(kind=marking.TERMINAL, text="-X1", group="-X1", strip_marker=True),
             marking.Item(kind=marking.TERMINAL, text="3", group="-X1", article="1020000000", manufacturer="W"),
             marking.Item(kind=marking.CABLE, text='-W"1', target="ÖLFLEX\n3G1,5", count=2),
             marking.Item(kind=marking.DEVICE, text="-K1", plant="A1", location="S1")]

    def test_formats(self):
        data, n = marking.write(self.ITEMS, marking.PHOENIX)
        self.assertEqual(n, 6)    # no quantity column: the cable twice
        self.assertTrue(data.startswith(marking.BOM + b'"Beschriftung";"Material"'))
        self.assertIn(b'"-W""1";"Kabel";"Kabel";"";"\xc3\x96LFLEX 3G1,5"', data)
        data, n = marking.write(self.ITEMS, marking.WEIDMUELLER, {"Klemme": "2007110000"})
        self.assertEqual(n, 6)
        self.assertFalse(data.startswith(marking.BOM))   # Windows text, no BOM
        self.assertIn(b'"Kabel";"2";"-W""1";"\xd6LFLEX 3G1,5"', data)
        self.assertIn(b'"2007110000";"1";"3"', data)
        data, _ = marking.write(self.ITEMS, marking.NEUTRAL)
        self.assertIn(b'"Klemme";"3";"";"-X1";"";"";"";"0";"W";"1020000000";"1020000000";"1"', data)
        self.assertEqual(marking.kinds_from_keys("Draht, kabel"), marking.WIRE | marking.CABLE)
        self.assertIsNone(marking.kinds_from_keys("x"))
        self.assertEqual(marking.format_from_key("M-Print"), marking.WEIDMUELLER)

    def test_mprintpro_jobs(self):
        s = mprintpro.Settings(printer=mprintpro.THM)
        self.assertEqual(mprintpro.parse_materials("Klemme=123,draht=45", s), "")
        self.assertEqual(s.materials[mprintpro.TERMINAL], "123")
        self.assertTrue(mprintpro.parse_materials("Klemme=12a", s))
        with tempfile.TemporaryDirectory() as d:
            jobs, error = mprintpro.write_jobs(self.ITEMS, s, d, "p r")
            self.assertEqual(error, "")
            self.assertEqual([j.material for j in jobs], ["45", "1753231044", "123", "2005320000"])
            self.assertEqual(os.path.basename(jobs[1].file), "p_r_Klemmleiste+Geraet_1753231044.csv")
            with open(jobs[1].file, "rb") as f:
                self.assertEqual(f.read(), b'"-X1";"-X1"\r\n"=A1+S1";"-K1"\r\n')
            self.assertEqual(mprintpro.arguments(jobs[0], True), [jobs[0].file, "-p", "-ImportFilter:CSV", "-MatNo:45"])


class Legacy(unittest.TestCase):
    INI = r'''[General]
x=1

[thm_print]
catalogFile=/data/my_cat.mca
printers\1\host=192.0.2.7
printers\1\id=thm1
printers\1\name="Halle 2, links"
printers\1\port=9100
printers\1\materialNo=1753231044
printers\1\setHeat=true
printers\1\speed=75
printers\1\width=15
printers\size=1

[mprintpro]
printer=thm
material_thm_Klemme=2007110000
'''

    def test_ini(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "QElectroTech"))
            with open(os.path.join(d, "QElectroTech", "QElectroTech.ini"), "w") as f:
                f.write(self.INI)
            old = os.environ.get("QET_SETTINGS_DIR")
            os.environ["QET_SETTINGS_DIR"] = d
            try:
                store = Store(os.path.join(d, "data"))
                note = legacy.take_over(store)
                self.assertIn("1 THM printer", note)
                p = thmprinters.load(store.get("thm_print"))[0]
                self.assertEqual((p.id, p.name, p.host, p.port, p.material_no, p.usual_material_no),
                                 ("thm1", "Halle 2, links", "192.0.2.7", 9100, "1753231044", "1753231044"))
                self.assertTrue(p.profile.set_heat)
                self.assertEqual((p.profile.speed, p.profile.width), (75, 15.0))
                self.assertEqual(thmprinters.catalog_file(store.get("thm_print")), "/data/my_cat.mca")
                self.assertEqual(mprintpro.load(store.get("mprintpro")).materials[mprintpro.TERMINAL], "2007110000")
                self.assertEqual(legacy.take_over(store), "")   # once only
            finally:
                if old is None:
                    del os.environ["QET_SETTINGS_DIR"]
                else:
                    os.environ["QET_SETTINGS_DIR"] = old


try:
    import PySide6  # noqa: F401
    HAVE_QT = True
except ImportError:
    HAVE_QT = False


@unittest.skipUnless(HAVE_QT, "needs PySide6")
class Ui(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from PySide6.QtWidgets import QApplication
        cls.app = QApplication.instance() or QApplication([])

    def test_picture_job(self):
        from PySide6.QtGui import qGray
        from labelprint.thm import render as thmrender
        p = thmjob.Profile(family=thmjob.MULTIMARK, width=18, height=10.5, page_width=65, first_x=32,
                           margin_left=1, margin_right=1, field_top=0, field_bottom=4, text_size=3, offset_y=-0.5)
        row = thmrender.render_row(["-X1:1"], p)
        self.assertEqual((row.width(), row.height()), (768, 124))
        black = outside = 0
        for y in range(row.height()):
            for x in range(row.width()):
                if qGray(row.pixel(x, y)) < 128:
                    black += 1
                    mx, my = x / thmrender.DOTS_PER_MM, y / thmrender.DOTS_PER_MM
                    if mx < 33 or mx > 49 or my > 4.2:
                        outside += 1
        self.assertGreater(black, 100)
        self.assertEqual(outside, 0)
        data, error = thmrender.build([L("-X1:1", 2), L("-X1:2", 1)], p)
        self.assertEqual(error, "")
        self.assertTrue(data.startswith(b"eIMG;*\r\ndPNG;0\r\n\x1b:\x89PNG"))
        self.assertEqual(data.count(b"eIMG;*"), 2)
        self.assertIn(b"Sl1;0,-0.5,10.5,10.5,65\r\nI:Field1;0,0,0;0\r\nA2\r\n", data)
        self.assertIn(b"\x1bend-of-data\r\nmm\r\nJ\r\n", data)
        self.assertTrue(thmrender.overflows(p, "-X100:1234567890"))
        self.assertFalse(thmrender.overflows(p, "-K1"))

    def test_series_and_typed_labels(self):
        from labelprint.ui import thm_dialog as d
        self.assertEqual(d.series(prefix="-X1:", start="1", end="5", step=2)[0], ["-X1:1", "-X1:3", "-X1:5"])
        self.assertEqual(d.series(start="3", end="1", repeat=2, digits=2)[0], ["03", "03", "02", "02", "01", "01"])
        self.assertEqual(d.series(d.PLC, prefix="I", start="4.6", end="5.1")[0], ["I4.6", "I4.7", "I5.0", "I5.1"])
        self.assertEqual(d.series(d.LETTERS, start="a", end="C")[0], ["A", "B", "C"])
        texts, error = d.series(d.PLC, start="4.8", end="5.1")
        self.assertEqual(texts, [])
        self.assertTrue(error)
        labels = d.free_labels(" -K1 \n\n-X1:1;3\n-K1\nA;B", 2, True)
        self.assertEqual([(l.text, l.count) for l in labels], [("-K1", 4), ("-X1:1", 6), ("A;B", 2)])
        self.assertEqual(len(d.free_labels("-K1\n-K1", 1, False)), 2)

    def test_dialog_by_hand_and_target(self):
        from PySide6.QtWidgets import QComboBox, QLabel, QPlainTextEdit, QPushButton, QRadioButton, QSpinBox, QTableWidget
        from labelprint.ui.thm_dialog import PRINTERS_GROUP, ThmPrintDialog
        store = memory()
        st = {}
        thmprinters.save(st, [printer("thm1", "BSP-1"), printer("thm2", "BSP-2"), printer("thm3", "BSP-2")])
        store.put(PRINTERS_GROUP, st)
        dialog = ThmPrintDialog(None, store)
        text = dialog.findChild(QPlainTextEdit, "thm_free_text")
        preview = dialog.findChild(QTableWidget, "thm_preview")
        self.assertTrue(dialog.findChild(QRadioButton, "thm_from_text").isChecked())
        text.setPlainText("T1\nT2;2")
        self.assertEqual(preview.rowCount(), 2)
        self.assertEqual(preview.item(1, 0).text(), "T2")
        self.assertEqual(thmjob.label_count(dialog.labels()), 3)
        first = dialog.findChild(QSpinBox, "thm_first_label")
        first.setValue(3)
        self.assertEqual(dialog.labels()[0].text, "")
        self.assertEqual(thmjob.label_count(dialog.labels()), 5)
        first.setValue(1)
        self.assertEqual(dialog.sheet.texts(), ["T1", "T2", "T2"])
        article = dialog.findChild(QComboBox, "thm_article")
        target = dialog.findChild(QComboBox, "thm_printer")
        message = dialog.findChild(QLabel, "thm_target_message")
        print_button = dialog.findChild(QPushButton, "thm_print")
        self.assertGreaterEqual(article.findData("BSP-1"), 0)
        article.setCurrentText("BSP-1")
        self.assertEqual((target.count(), target.currentData()), (1, "thm1"))
        self.assertTrue(print_button.isEnabled())
        article.setCurrentText("BSP-2")
        self.assertEqual(target.count(), 3)
        self.assertFalse(target.currentData())
        self.assertFalse(print_button.isEnabled())
        article.setCurrentText("BSP-77")
        self.assertEqual(target.count(), 0)
        self.assertIn("BSP-77", message.text())
        shot = os.environ.get("LABELPRINT_SCREENSHOT")
        if shot:
            article.setCurrentText("BSP-1")
            dialog.resize(1000, 640)
            dialog.show()
            self.app.processEvents()
            dialog.grab().save(shot)


if __name__ == "__main__":
    unittest.main()
