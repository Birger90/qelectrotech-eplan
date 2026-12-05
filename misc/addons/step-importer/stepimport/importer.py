# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Importing a STEP model for the cabinet layout, without any window.

1. the original STEP file is copied, unchanged, to <3D folder>/<manufacturer>/<order>.stp,
   where QElectroTech finds models by order number (PanelStep::findModel);
2. a simplified, oriented mesh is written as binary glTF (with the colours
   of the model) to the add-on mesh cache and registered for that copy, so
   QElectroTech's 3D view shows it instead of meshing the STEP file again;
3. orientation, mounting points and the DIN rail clip go into
   <order>.qet3d.json next to the copy;
4. the outline seen from the front becomes the layout element
   "<order> Aufbau" in the user collection (see element.py);
5. optionally the selected device gets the manufacturer and order number.
"""
import dataclasses
import hashlib
import json
import os
import shutil

import numpy as np

from qet_addon import mesh as qmesh

from . import element, geometry, mounting

# auto: the TS 35 clip and screw holes read from the geometry (mounting.py)
MOUNTINGS = ("auto", "din-rail-ts35", "din-rail-ts15", "screws", "none")


@dataclasses.dataclass
class Options:
    manufacturer: str
    order: str
    rx: int = 0
    ry: int = 0
    rz: int = 0
    quality: str = "coarse"
    mounting: str = "auto"
    rail_offset: float = 0.0           # mm from the centre of the outline, in y
    screw_points: str = ""             # "x,y; x,y" in mm, on the mounting side
    screw_diameter: float = 0.0        # hole diameter for screw_points, mm; 0: none written
    snap_height: float = -1.0          # mm behind the rail top; < 0: measured (auto) or none
    layout_view: bool = True
    assign: bool = False

    def validate(self):
        errors = []
        if not self.manufacturer.strip():
            errors.append("the manufacturer is missing")
        if not self.order.strip():
            errors.append("the order number is missing")
        for r in (self.rx, self.ry, self.rz):
            if r % 90:
                errors.append("rotations are in steps of 90°")
                break
        if self.mounting not in MOUNTINGS:
            errors.append(f"mounting must be one of {', '.join(MOUNTINGS)}")
        try:
            self.points()
        except ValueError as e:
            errors.append(str(e))
        return errors

    def points(self):
        out = []
        for part in self.screw_points.replace("\n", ";").split(";"):
            part = part.strip()
            if not part:
                continue
            xy = [float(v) for v in part.replace(" ", "").split(",")]
            if len(xy) != 2:
                raise ValueError(f"a screw point is x,y in mm, not {part!r}")
            out.append(xy)
        return out


def detect(model, oriented, matrix, lo, hi, fine=True):
    """What the geometry shows: (rail clip or None, screw holes).

    The clip is measured on the fine mesh (the coarse one is up to about
    0.1 mm off), moved by the same @p matrix."""
    if fine:
        oriented = {k: (geometry.transform(v, matrix), t) for k, (v, t) in model.triangulate("fine").items()}
    rail = mounting.din_rail(oriented)
    try:
        holes = mounting.screw_holes(model.cylinders(), matrix, lo, hi)
    except Exception:          # a model without B-rep faces
        holes = []
    return rail, holes


def mounting_points(opts, lo, hi, rail=None, holes=()):
    """Where the part is fixed, on its mounting side (z = 0), in mm."""
    if opts.mounting == "auto":
        out = []
        if rail:
            out.append({"type": "din-rail-ts35", "x": 0.0, "y": rail["centre_y"], "z": 0.0,
                        "railWidth": 35.0, "axis": "x", "snapHeight": rail["snap_height"],
                        "detected": True})
        out += [{"type": "screw", "x": h["x"], "y": h["y"], "z": 0.0, "d": h["d"], "detected": True}
                for h in holes]
        return out
    if opts.mounting.startswith("din-rail"):
        width = 35.0 if opts.mounting.endswith("ts35") else 15.0
        return [{"type": opts.mounting, "x": 0.0, "y": opts.rail_offset, "z": 0.0,
                 "railWidth": width, "axis": "x"}]
    if opts.mounting == "screws":
        return [dict({"type": "screw", "x": x, "y": y, "z": 0.0},
                     **({"d": opts.screw_diameter} if opts.screw_diameter > 0 else {}))
                for x, y in opts.points()]
    return []


def layout_mounting(opts, points, rail):
    """(informations, rail pattern?, holes) for the layout element."""
    infos, on_rail, holes = {}, False, []
    for p in points:
        if p["type"].startswith("din-rail"):
            on_rail = True
            infos["middle_offset_mm"] = round(-p["y"], 2)
            snap = opts.snap_height if opts.snap_height >= 0 else p.get("snapHeight", -1)
            if snap is not None and snap >= 0:
                infos["snap_height_mm"] = round(snap, 2)
        elif p["type"] == "screw" and p.get("d"):
            holes.append({"x": p["x"], "y": p["y"], "d": p["d"]})
    return infos, on_rail, holes


def run(model, opts, info, project_api=None, context=None):
    """Do the import. ``info`` is cad.info from QElectroTech. Returns a report dict."""
    errors = opts.validate()
    if errors:
        raise ValueError("; ".join(errors))
    model_dir = (info.get("modelDirs") or [info["userModelDir"]])[0]
    manufacturer_dir = os.path.join(model_dir, element.safe_name(opts.manufacturer))
    os.makedirs(manufacturer_dir, exist_ok=True)
    target = os.path.join(manufacturer_dir, element.safe_name(opts.order) + ".stp")
    if os.path.abspath(target) != os.path.abspath(model.path):
        shutil.copyfile(model.path, target)
    with open(target, "rb") as f:
        copied = hashlib.sha256(f.read()).hexdigest()
    if copied != model.sha256:
        raise RuntimeError("the copy of the STEP file differs from the original")

    groups = model.triangulate(opts.quality)
    oriented, matrix = geometry.orient(groups, opts.rx, opts.ry, opts.rz)
    lo, hi = geometry.bounds(oriented)
    rail, holes = detect(model, oriented, matrix, lo, hi) if opts.mounting != "none" else (None, [])
    points = mounting_points(opts, lo, hi, rail, holes)
    if opts.mounting == "din-rail-ts35" and rail:
        points[0]["snapHeight"] = rail["snap_height"]   # measured; opts.snap_height wins

    cache = os.path.join(info["meshCache"], "step-importer")
    os.makedirs(cache, exist_ok=True)
    glb = os.path.join(cache, f"{model.sha256[:16]}-{opts.rx}-{opts.ry}-{opts.rz}-{opts.quality}.glb")
    parts = [qmesh.Part(v.tolist(), t.tolist(), rgba) for rgba, (v, t) in oriented.items()]
    qmesh.write_glb(glb, parts)

    sidecar = os.path.splitext(target)[0] + ".qet3d.json"
    doc = {"format": "qet3d", "version": 1,
           "source": {"file": os.path.basename(target), "sha256": model.sha256,
                      "original": os.path.basename(model.path), "header": model.header},
           "article": {"manufacturer": opts.manufacturer, "order": opts.order},
           "transform": matrix.round(9).tolist(),
           "size": (hi - lo).round(3).tolist(),
           "coordinateSystem": "mm; x right, y up, z out of the mounting surface; mounting side on z = 0",
           "mounting": points,
           "mesh": {"file": glb, "triangles": geometry.triangle_count(oriented), "quality": opts.quality}}
    with open(sidecar + ".tmp", "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
    os.replace(sidecar + ".tmp", sidecar)

    report = {"model": target, "sidecar": sidecar, "mesh": glb, "size": doc["size"],
              "triangles": doc["mesh"]["triangles"], "colours": len(oriented)}
    if opts.layout_view:
        loops = geometry.outline(oriented, res=max(0.1, float(max(hi - lo)) / 600.0), tolerance=0.15)
        folder = os.path.join(info["userCollection"], "3D-Import", element.safe_name(opts.manufacturer))
        infos, on_rail, layout_holes = layout_mounting(opts, points, rail)
        infos["depth_mm"] = round(float(hi[2] - lo[2]), 2)
        report["layoutElement"] = element.write_layout_element(
            folder, opts.manufacturer, opts.order, loops, extra_infos=infos,
            patterns=mounting.patterns_xml(on_rail, layout_holes))
        report["mounting"] = points
        report["outlineLoops"] = len(loops)
    if opts.assign and project_api is not None and context:
        sel = context.get("selection") or []
        if len(sel) == 1 and context.get("folio") is not None:
            f = int(context["folio"])
            project_api.setElementInfo(f, sel[0], "manufacturer", opts.manufacturer)
            project_api.setElementInfo(f, sel[0], "manufacturer_reference", opts.order)
            report["assigned"] = sel[0]
    return report, oriented
