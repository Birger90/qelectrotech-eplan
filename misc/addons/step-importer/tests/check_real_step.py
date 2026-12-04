#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Check the STEP import on real manufacturer files, without QElectroTech.

  python tests/check_real_step.py <file.stp> [<file.stp> ...] [--out folder]

For each file: read time, size, colours, triangles (coarse and fine), the
outline area against the bounding box, and everything written (STEP copy
compared byte for byte, glTF read back, layout element, sidecar). Run it
with the add-on's Python environment (it needs OCP and numpy).
"""
import argparse
import json
import os
import pathlib
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE), str(HERE.parents[1] / "qet-addon-sdk")]

import numpy as np  # noqa: E402
from qet_addon import mesh  # noqa: E402
from stepimport import geometry, importer  # noqa: E402
from stepimport.cad import Model  # noqa: E402


def check(path, out):
    r = {"file": str(path)}
    t = time.monotonic()
    model = Model(path)
    r["read_s"] = round(time.monotonic() - t, 2)
    r["header"] = model.header
    r["bbox_mm"] = model.size().round(2).tolist()
    for q in ("coarse", "fine"):
        t = time.monotonic()
        g = model.triangulate(q)
        r[f"{q}_triangles"] = geometry.triangle_count(g)
        r[f"{q}_s"] = round(time.monotonic() - t, 2)
        r["colours"] = len(g)
    info = {"modelDirs": [], "userModelDir": os.path.join(out, "3D"), "meshCache": os.path.join(out, "cache"),
            "userCollection": os.path.join(out, "custom")}
    opts = importer.Options(manufacturer="TEST", order=pathlib.Path(path).stem)
    report, oriented = importer.run(model, opts, info)
    r["copy_identical"] = open(report["model"], "rb").read() == open(path, "rb").read()
    back = mesh.read_glb(report["mesh"])
    pts = np.array([p for part in back for p in part.vertices])
    r["glb_size_mm"] = (pts.max(axis=0) - pts.min(axis=0)).round(2).tolist()
    r["glb_on_plate"] = abs(float(pts.min(axis=0)[2])) < 1e-6
    loops = geometry.outline(oriented, res=0.25, tolerance=0.2)
    area = 0.0
    for lp in loops:
        a = np.array(lp)
        area += 0.5 * (np.dot(a[:, 0], np.roll(a[:, 1], 1)) - np.dot(a[:, 1], np.roll(a[:, 0], 1)))
    lo, hi = geometry.bounds(oriented)
    r["outline_loops"] = len(loops)
    r["outline_area_vs_box"] = round(abs(area) / float((hi - lo)[0] * (hi - lo)[1]), 3)
    r["layout_element"] = report.get("layoutElement")
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("files", nargs="+")
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    out = a.out or tempfile.mkdtemp(prefix="step-check-")
    ok = True
    for f in a.files:
        try:
            r = check(f, out)
        except Exception as e:
            r = {"file": f, "error": repr(e)}
            ok = False
        print(json.dumps(r, indent=1, ensure_ascii=False))
    print("output in", out)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
