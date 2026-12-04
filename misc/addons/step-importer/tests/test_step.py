# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Tests of the STEP import add-on (needs its requirements: OCP, numpy).

Run from the add-on folder: python -m unittest discover -s tests
The model is tests/make_test_step.py (known sizes and colours).
"""
import json
import os
import pathlib
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = pathlib.Path(__file__).resolve().parents[1]
SDK = HERE.parents[1] / "qet-addon-sdk"
sys.path[:0] = [str(HERE), str(SDK), str(HERE / "tests")]

import numpy as np  # noqa: E402
from qet_addon import mesh  # noqa: E402
from qet_addon.testing import FakeQet  # noqa: E402
from stepimport import geometry, importer  # noqa: E402
from stepimport.cad import Model  # noqa: E402
import make_test_step  # noqa: E402


class StepTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.step = make_test_step.make(os.path.join(cls.tmp.name, "device.stp"))
        cls.model = Model(cls.step)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def info(self, root):
        return {"modelDirs": [], "userModelDir": os.path.join(root, "3D"), "meshCache": os.path.join(root, "cache"),
                "userCollection": os.path.join(root, "custom")}

    def test_read(self):
        lo, hi = self.model.bounds
        size = hi - lo
        # OCC bounding boxes carry a small gap: within 0.1 mm
        np.testing.assert_allclose(size, [18, 90, 66], atol=0.1)
        groups = self.model.triangulate()
        self.assertEqual(len(groups), 3, groups.keys())
        self.assertIn((0.1, 0.3, 0.8, 1.0), groups)
        self.assertIn((1.0, 0.5, 0.0, 1.0), groups)

    def test_orient(self):
        groups = self.model.triangulate()
        o, m = geometry.orient(groups)
        lo, hi = geometry.bounds(o)
        np.testing.assert_allclose(lo, [-9, -45, 0], atol=0.01)
        np.testing.assert_allclose(hi, [9, 45, 66], atol=0.01)
        o, m = geometry.orient(groups, rz=90)
        lo, hi = geometry.bounds(o)
        np.testing.assert_allclose(hi - lo, [90, 18, 66], atol=0.01)
        o, m = geometry.orient(groups, rx=90)
        lo, hi = geometry.bounds(o)
        np.testing.assert_allclose(hi - lo, [18, 66, 90], atol=0.01)
        self.assertAlmostEqual(lo[2], 0.0, places=6)
        # the matrix maps the model as the mesh was mapped
        p = geometry.transform(np.array([[100.0, 200.0, 300.0]]), m)
        self.assertTrue(np.all(np.isfinite(p)))

    def test_outline_matches_footprint(self):
        o, _ = geometry.orient(self.model.triangulate())
        loops = geometry.outline(o, res=0.2, tolerance=0.1)
        self.assertEqual(len(loops), 1)
        pts = np.array(loops[0])
        x, y = pts[:, 0], pts[:, 1]
        area = 0.5 * abs(np.dot(x, np.roll(y, 1)) - np.dot(y, np.roll(x, 1)))
        self.assertAlmostEqual(area, 18 * 90, delta=18 * 90 * 0.03)
        np.testing.assert_allclose([x.min(), x.max(), y.min(), y.max()], [-9, 9, -45, 45], atol=0.5)
        side = geometry.outline(o, res=0.2, tolerance=0.1, view="side")
        # seen from the side the DIN rail slot is a notch: more corners than a rectangle
        self.assertGreater(len(side[0]), 4)

    def test_preview_png(self):
        o, _ = geometry.orient(self.model.triangulate())
        png = geometry.preview_png(o, 200)
        self.assertTrue(png.startswith(b"\x89PNG"))
        self.assertGreater(len(png), 1000)

    def test_import_pipeline(self):
        with tempfile.TemporaryDirectory() as root, FakeQet(api={"setElementInfo": lambda f, u, k, v: True}) as qet:
            a = qet.addon()
            opts = importer.Options(manufacturer="ACME", order="DEV-18", rz=0, mounting="din-rail-ts35",
                                    assign=True)
            report, oriented = importer.run(self.model, opts, self.info(root), a.api,
                                            {"folio": 2, "selection": ["{e}"]})
            self.assertTrue(report["model"].endswith(os.path.join("3D", "ACME", "DEV-18.stp")))
            self.assertEqual(open(report["model"], "rb").read(), open(self.step, "rb").read())
            back = mesh.read_glb(report["mesh"])
            pts = np.array([p for part in back for p in part.vertices])
            np.testing.assert_allclose(pts.min(axis=0), [-9, -45, 0], atol=0.01)
            self.assertEqual(sum(len(p.triangles) for p in back), report["triangles"])
            side = json.load(open(report["sidecar"]))
            self.assertEqual(side["mounting"][0]["railWidth"], 35.0)
            self.assertEqual(side["source"]["sha256"], self.model.sha256)
            np.testing.assert_allclose(side["size"], [18, 90, 66], atol=0.01)
            root_el = ET.parse(report["layoutElement"]).getroot()
            infos = {i.get("name"): i.text for i in root_el.iter("elementInformation")}
            self.assertEqual(infos["manufacturer_reference"], "DEV-18")
            self.assertEqual(infos["width_mm"], "18,0")
            self.assertEqual(infos["height_mm"], "90,0")
            self.assertGreaterEqual(len(list(root_el.iter("line"))), 4)
            self.assertIn(("api.call", {"method": "setElementInfo",
                                        "args": [2, "{e}", "manufacturer_reference", "DEV-18"]}), qet.calls)
            a.client.close()

    def test_options_checked(self):
        self.assertTrue(importer.Options("", "x").validate())
        self.assertTrue(importer.Options("a", "x", rx=45).validate())
        self.assertTrue(importer.Options("a", "x", mounting="screws", screw_points="1,2,3").validate())
        self.assertEqual(importer.Options("a", "x", mounting="screws", screw_points="1,2; 3,4").points(), [[1, 2], [3, 4]])


if __name__ == "__main__":
    unittest.main()
