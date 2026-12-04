# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""STEP import for the cabinet layout: preview, orientation, mounting points,
article assignment and a 2D layout view projected from the model.

The CAD work is done here, in the add-on, with Open CASCADE (OCP); QElectroTech
only gets files (the STEP copy, a glTF mesh, an element) and their paths.
The dialogs are QElectroTech's own, described by this add-on (no window of
its own, so no Qt is needed here).
"""
import base64
import json
import os

from qet_addon import Addon

from stepimport import geometry, importer
from stepimport.cad import Model

addon = Addon()

ROT = ["0", "90", "180", "270"]


def dialog_fields(model, opts, groups, info):
    lo, hi = geometry.bounds(groups)
    size = hi - lo
    loops = geometry.outline(groups, res=max(0.2, float(max(size)) / 250.0), tolerance=0.3)
    return [
        {"type": "label", "label": f"{os.path.basename(model.path)} – {size[0]:.1f} × {size[1]:.1f} × {size[2]:.1f} mm "
                                   f"(width × height × depth on the plate), {geometry.triangle_count(groups)} triangles, "
                                   f"{len(groups)} colours"},
        {"key": "preview", "type": "image", "data": base64.b64encode(geometry.preview_png(groups)).decode(), "width": 360},
        {"key": "outline", "type": "image", "data": base64.b64encode(geometry.outline_png(loops)).decode(), "width": 360},
        {"type": "label", "label": "Left: the model as it will stand on the plate. Right: its outline seen from the front "
                                   "(the layout view). Turn it until the mounting side is at the back."},
        {"key": "manufacturer", "type": "string", "label": "Manufacturer"},
        {"key": "order", "type": "string", "label": "Order number"},
        {"key": "rx", "type": "choice", "label": "Turn about x (°)", "choices": ROT},
        {"key": "ry", "type": "choice", "label": "Turn about y (°)", "choices": ROT},
        {"key": "rz", "type": "choice", "label": "Turn about z (°)", "choices": ROT},
        {"key": "mounting", "type": "choice", "label": "Mounting", "choices": list(importer.MOUNTINGS)},
        {"key": "rail_offset", "type": "double", "label": "DIN rail centre from the outline centre (y)", "unit": "mm",
         "min": -500, "max": 500},
        {"key": "screw_points", "type": "string", "label": "Screw points x,y; x,y (mm)"},
        {"key": "quality", "type": "choice", "label": "Mesh", "choices": ["coarse", "fine"]},
        {"key": "layout_view", "type": "bool", "label": "Make the layout view (element \"<order> Aufbau\")"},
        {"key": "assign", "type": "bool", "label": "Give the selected device this manufacturer and order number"},
        {"key": "step", "type": "choice", "label": "Next", "choices": ["Show again", "Import"]},
    ]


@addon.command("import-step")
def import_step(ctx):
    path = ctx.get("path") or addon.choose_file("open", "STEP model", "STEP (*.stp *.step *.STP *.STEP)")
    if not path:
        return
    addon.progress(0, 0, "Reading the STEP file", "step")
    try:
        model = Model(path)
    finally:
        addon.progress(0, done=True, pid="step")
    info = addon.cad_info()
    base = os.path.splitext(os.path.basename(path))[0]
    values = {"manufacturer": ctx.get("manufacturer", ""), "order": ctx.get("order", base),
              "rx": "0", "ry": "0", "rz": "0", "mounting": "din-rail-ts35", "rail_offset": 0.0,
              "screw_points": "", "quality": "coarse", "layout_view": True,
              "assign": len(ctx.get("selection") or []) == 1, "step": "Show again"}
    groups = model.triangulate("coarse")
    while True:
        oriented, _ = geometry.orient(groups, int(values["rx"]), int(values["ry"]), int(values["rz"]))
        got = addon.dialog("STEP import for the cabinet layout", dialog_fields(model, None, oriented, info),
                           values, ok_label="OK", width=520)
        if got is None:
            return
        values.update(got)
        if values["step"] == "Import":
            break
    opts = importer.Options(manufacturer=values["manufacturer"], order=values["order"], rx=int(values["rx"]),
                            ry=int(values["ry"]), rz=int(values["rz"]), quality=values["quality"],
                            mounting=values["mounting"], rail_offset=float(values["rail_offset"]),
                            screw_points=values["screw_points"], layout_view=bool(values["layout_view"]),
                            assign=bool(values["assign"]))
    errors = opts.validate()
    if errors:
        addon.message("\n".join(errors), "STEP import", "warning")
        return
    with addon.transaction(f"STEP model {opts.order}") if opts.assign else _nothing():
        report, _ = importer.run(model, opts, info, addon.api, ctx)
    r = addon.register_mesh(report["model"], report["mesh"])
    if report.get("layoutElement"):
        addon.reload_collection()
    addon.notify(f"{opts.manufacturer} {opts.order}: model {report['size'][0]:.0f} × {report['size'][1]:.0f} × "
                 f"{report['size'][2]:.0f} mm, {r['triangles']} triangles"
                 + (", layout view made" if report.get("layoutElement") else "")
                 + (", given to the selected device" if report.get("assigned") else ""))
    addon.log(json.dumps(report))
    return report


class _nothing:
    def __enter__(self):
        return None

    def __exit__(self, *a):
        return False


if __name__ == "__main__":
    raise SystemExit(addon.run())
