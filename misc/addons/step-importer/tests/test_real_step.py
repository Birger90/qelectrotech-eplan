# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The STEP import against real manufacturer files and their datasheets.

The files are not in the repository: QET_REAL_STEP_DIRS names folders
(separated by os.pathsep) that hold them under any name; they are found by
sha256. fetch_real_step.py downloads them. Without them every test skips,
unless QET_REAL_STEP_REQUIRED is set (CI): then a missing file fails.

What is compared with what:
- the model's size with the datasheet's width, height and depth;
- the measured clip (mounting.din_rail) with the datasheet's depth on
  NS 35/7.5 and NS 35/15: model depth - snap height + rail height;
- AP203, AP214 and AP242 exports of one part with each other;
- the rail's holes with the holes in its own model (no datasheet);
- the layout element written with what PanelLayout reads.
"""
import hashlib
import json
import os
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

try:
    from stepimport import cad, element, geometry, mounting
except ImportError as e:   # no OCP
    cad = None
    IMPORT_ERROR = str(e)

# datasheet values have one decimal; models are slightly simplified
TOL = 0.35

with open(os.path.join(HERE, "real_step_manifest.json"), encoding="utf-8") as f:
    MANIFEST = json.load(f)


def _index():
    out = {}
    for folder in filter(None, os.environ.get("QET_REAL_STEP_DIRS", "").split(os.pathsep)):
        for root, _dirs, files in os.walk(folder):
            for name in files:
                if name.lower().endswith((".stp", ".step")):
                    p = os.path.join(root, name)
                    with open(p, "rb") as f:
                        out.setdefault(hashlib.sha256(f.read()).hexdigest(), p)
    return out


FILES = _index()
_cache = {}


def load(sha):
    if sha not in _cache:
        m = cad.Model(FILES[sha])
        _cache[sha] = (m, m.triangulate("fine"))
    return _cache[sha]


def parts(rail=None):
    for p in MANIFEST["parts"]:
        if rail is None or p.get("rail") == rail:
            yield p


class RealStep(unittest.TestCase):
    def setUp(self):
        if cad is None:
            self.skipTest("OCP missing: " + IMPORT_ERROR)

    def files_of(self, part):
        out = {ap: f[2] for ap, f in part["files"].items() if f[2] in FILES}
        missing = [ap for ap, f in part["files"].items() if f[2] not in FILES]
        if missing and os.environ.get("QET_REAL_STEP_REQUIRED"):
            self.fail(f"{part['id']}: {', '.join(missing)} not found in QET_REAL_STEP_DIRS")
        if not out:
            self.skipTest(f"{part['id']}: no file found in QET_REAL_STEP_DIRS")
        return out

    def test_size_matches_datasheet(self):
        for part in parts():
            if "width" not in part:
                continue
            for ap, sha in self.files_of(part).items():
                with self.subTest(part=part["id"], ap=ap):
                    _m, g = load(sha)
                    lo, hi = geometry.bounds(geometry.orient(g)[0])
                    size = hi - lo
                    self.assertAlmostEqual(size[0], part["width"], delta=TOL)
                    if part.get("height"):
                        self.assertAlmostEqual(size[1], part["height"], delta=TOL)
                    if part.get("depth"):
                        self.assertAlmostEqual(size[2], part["depth"], delta=TOL)

    def test_clip_matches_datasheet_depth_on_rail(self):
        for part in parts(rail=True):
            for ap, sha in self.files_of(part).items():
                with self.subTest(part=part["id"], ap=ap):
                    _m, g = load(sha)
                    o = geometry.orient(g)[0]
                    lo, hi = geometry.bounds(o)
                    r = mounting.din_rail(o)
                    self.assertIsNotNone(r, "no TS 35 clip found")
                    depth = hi[2] - lo[2]
                    self.assertAlmostEqual(depth - r["snap_height"] + 7.5, part["depth_ns35_75"], delta=TOL)
                    self.assertAlmostEqual(depth - r["snap_height"] + 15, part["depth_ns35_15"], delta=TOL)
                    # the channel lies inside the 35 mm between the hooks
                    self.assertLess(r["channel_width"], 35.0)
                    self.assertGreater(r["channel_width"], 25.0)
                    self.assertLess(abs(r["centre_y"]), part["height"] / 2 - 17.5)

    def test_orientation_found(self):
        for part in parts():
            if "rail" not in part:
                continue
            sha = next(iter(self.files_of(part).values()))
            with self.subTest(part=part["id"]):
                _m, g = load(sha)
                found = mounting.suggest_orientation(g, geometry.orient)
                if part["rail"]:
                    self.assertTrue(found)
                    # these files have their back towards -z already
                    self.assertIn((0, 0, 0), [f[1] for f in found])
                else:
                    self.assertEqual(found, [])

    def test_exports_agree(self):
        for part in parts():
            files = self.files_of(part)
            if len(files) < 2:
                continue
            with self.subTest(part=part["id"]):
                results = {}
                for ap, sha in files.items():
                    m, g = load(sha)
                    o = geometry.orient(g)[0]
                    r = mounting.din_rail(o)
                    results[ap] = (m.size().round(2).tolist(), r and r["snap_height"], len(g))
                values = list(results.values())
                for v in values[1:]:
                    for a, b in zip(v[0], values[0][0]):
                        self.assertAlmostEqual(a, b, delta=0.01, msg=str(results))
                    self.assertEqual(v[1], values[0][1], str(results))
                # AP203 (configuration controlled design) carries no
                # colours: one default colour; AP214 and AP242 agree
                if "AP203" in results:
                    self.assertEqual(results["AP203"][2], 1, str(results))
                if "AP214" in results and "AP242" in results:
                    self.assertEqual(results["AP214"][2], results["AP242"][2], str(results))
                    self.assertGreater(results["AP214"][2], 1, str(results))

    def test_rail_holes(self):
        part = next(p for p in parts() if p["id"] == "TS35-rail")
        sha = next(iter(self.files_of(part).values()))
        m, g = load(sha)
        o, matrix = geometry.orient(g)
        lo, hi = geometry.bounds(o)
        for a, b in zip((hi - lo).tolist(), part["size"]):
            self.assertAlmostEqual(a, b, delta=0.01)
        holes = mounting.screw_holes(m.cylinders(), matrix, lo, hi)
        self.assertEqual(holes, part["holes"])

    def test_layout_element(self):
        part = next(p for p in parts() if p["id"] == "3211797")
        sha = next(iter(self.files_of(part).values()))
        _m, g = load(sha)
        o = geometry.orient(g)[0]
        lo, hi = geometry.bounds(o)
        r = mounting.din_rail(o)
        loops = geometry.outline(o, res=0.1, tolerance=0.15)
        with tempfile.TemporaryDirectory() as tmp:
            path = element.write_layout_element(
                tmp, "Phoenix Contact", "3211797", loops,
                extra_infos={"depth_mm": round(float(hi[2] - lo[2]), 2),
                             "snap_height_mm": r["snap_height"],
                             "middle_offset_mm": round(-r["centre_y"], 2)},
                patterns=mounting.patterns_xml(True, [{"x": 0, "y": 30, "d": 4.5}]))
            root = ET.parse(path).getroot()
        infos = {e.get("name"): e.text for e in root.iter("elementInformation")}
        self.assertEqual(infos["manufacturer_reference"], "3211797")
        self.assertEqual(infos["snap_height_mm"], f"{r['snap_height']:g}".replace(".", ","))
        self.assertIn("depth_mm", infos)
        self.assertIn("middle_offset_mm", infos)
        pats = root.find("drillingpatterns").findall("pattern")
        self.assertEqual([p.get("variant") for p in pats], ["Hutschiene", "Schraubbefestigung"])
        self.assertEqual(pats[0].get("din_rail"), "1")
        hole = pats[1].find("hole")
        self.assertEqual((hole.get("type"), hole.get("d1"), hole.get("y")), ("1", "4.5", "30"))

    def test_import_run(self):
        """importer.run with mounting "auto": the element and the sidecar
        carry the measured clip."""
        sys.path.insert(0, os.path.join(os.path.dirname(HERE), "..", "..", "qet-addon-sdk"))
        from stepimport import importer
        part = next(p for p in parts() if p["id"] == "3044076")
        sha = next(iter(self.files_of(part).values()))
        model, _g = load(sha)
        with tempfile.TemporaryDirectory() as tmp:
            info = {"userModelDir": os.path.join(tmp, "3D"), "meshCache": os.path.join(tmp, "cache"),
                    "userCollection": os.path.join(tmp, "elements")}
            opts = importer.Options(manufacturer="Phoenix Contact", order="3044076")
            report, _ = importer.run(model, opts, info)
            root = ET.parse(report["layoutElement"]).getroot()
            with open(report["sidecar"], encoding="utf-8") as f:
                side = json.load(f)
        infos = {e.get("name"): e.text for e in root.iter("elementInformation")}
        snap = float(infos["snap_height_mm"].replace(",", "."))
        depth = float(infos["depth_mm"].replace(",", "."))
        self.assertAlmostEqual(depth - snap + 7.5, part["depth_ns35_75"], delta=TOL)
        self.assertEqual(root.find("drillingpatterns/pattern").get("din_rail"), "1")
        self.assertEqual(side["mounting"][0]["type"], "din-rail-ts35")
        self.assertTrue(side["mounting"][0]["detected"])


if __name__ == "__main__":
    unittest.main()
