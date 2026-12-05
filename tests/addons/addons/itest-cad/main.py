# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Integration test of this edition's add-on extensions (qelectrotech-eplan):
the "cad" message extension and its permission, the edition's own API
methods (org.qelectrotech-eplan.api) and the API 1 forms of the cabinet
methods. Writes $QET_ITEST_OUT/result-cad.json (run_integration.py)."""
import json
import os
import time
import traceback

from qet_addon import Addon
from qet_addon import mesh

OUT = os.environ["QET_ITEST_OUT"]
a = Addon()
results = {}


def check(name, ok, detail=""):
    results[name] = [bool(ok), str(detail)[:500]]


def wait(pred, seconds=10.0):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        a.serve_for(0.1)
        if pred():
            return True
    return pred()


def main():
    check("edition.project", wait(lambda: a.current_project() is not None, 60))
    caps = a.capabilities()
    check("edition.cad_extension", "cad@1.0" in caps["ids"] and "permission:cad" in caps["ids"], caps.get("extensions"))
    check("edition.api_extension", "org.qelectrotech-eplan.api" in caps["extensions"]
          and "revisions" in caps["extensions"]["org.qelectrotech-eplan.api"]["methods"], list(caps["extensions"]))
    # a method of the edition, under its API 1 name
    check("edition.method_callable", isinstance(a.api.revisions(), list), "")
    # API 1 form of a cabinet method this edition keeps: a text report
    rep = a.api.placePanelDevices(0)
    check("edition.api1_form_kept", isinstance(rep, str), repr(rep))

    # CAD: a mesh made for a model file is what the viewer reads for it
    info = a.cad_info()
    check("cad.info", "glb" in info["meshFormats"], info)
    exch = info["exchange"]
    os.makedirs(exch, exist_ok=True)
    src = os.path.join(exch, "dummy.stp")
    open(src, "w").write("ISO-10303-21; not a real model, the registered mesh is used\n")
    glb = mesh.write_glb(os.path.join(exch, "dummy.glb"),
                         [mesh.Part([(0, 0, 0), (45, 0, 0), (0, 90, 0), (0, 0, 70)],
                                    [(0, 1, 2), (0, 1, 3), (0, 2, 3), (1, 2, 3)], (0.2, 0.4, 0.8, 1))])
    r = a.register_mesh(src, glb)
    check("cad.registerMesh", r["triangles"] == 4, r)
    mi = a.mesh_info(src)
    check("cad.meshInfo_uses_registered_mesh", mi["triangles"] == 4 and mi["colors"]
          and abs(mi["max"][1] - 90) < 1e-3, mi)

    # the STEP import add-on's pipeline (Open CASCADE in the add-on) and
    # QElectroTech's own readers: STEP (OCCT in QElectroTech), the glTF
    # mesh, and the layout element in the user collection
    ocp = os.environ.get("QET_ITEST_OCP_PYTHON")
    if ocp:
        import subprocess
        info_file = os.path.join(OUT, "cad-info.json")
        json.dump(info, open(info_file, "w"))
        rep_file = os.path.join(OUT, "step-report.json")
        r = subprocess.run([ocp, os.path.join(os.environ["QET_ITEST_ROOT"], "tests/addons/step_pipeline.py"),
                            info_file, rep_file], capture_output=True, text=True, timeout=300)
        check("step.pipeline", r.returncode == 0, r.stderr[-400:])
        if r.returncode == 0:
            rep = json.load(open(rep_file))
            own = a.api.json("stepInfo", rep["source"])
            size = [h - l for h, l in zip(own["max"], own["min"])]
            check("step.qet_reads_source", own["ok"] and all(abs(x - y) < 0.2 for x, y in zip(size, [18, 90, 66])), own)
            reg = a.register_mesh(rep["model"], rep["mesh"])
            mi = a.mesh_info(rep["model"])
            check("step.qet_shows_simplified_mesh", mi["triangles"] == reg["triangles"] == rep["triangles"]
                  and mi["colors"] and abs(mi["min"][2]) < 1e-3 and abs(mi["max"][1] - 45) < 0.01, mi)
            a.reload_collection()
            view = a.api.json("panelDeviceView", "DEV-18", "ITEST")
            check("step.layout_view_found", view["ok"] and abs(view["width"] - 18) < 0.6
                  and abs(view["height"] - 90) < 0.6, view)



try:
    main()
except Exception:
    check("exception", False, traceback.format_exc())
with open(os.path.join(OUT, "result-cad.json"), "w") as f:
    json.dump(results, f)
a.client.close()
