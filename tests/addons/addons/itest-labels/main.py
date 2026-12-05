"""The label printing add-on's code (misc/addons/label-printing, on the
path from QET_ITEST_LABELPRINT) run inside QElectroTech against the open
project through the real add-on API: the files the fork's built-in export
(up to 1.74.2) wrote, compared by run_package_test.py with
misc/addons/label-printing/tests/parity/golden."""
import json
import os
import sys
import traceback

from qet_addon import Addon

sys.path.insert(0, os.environ["QET_ITEST_LABELPRINT"])
a = Addon()


@a.command("export")
def export(ctx):
    out = os.environ["QET_ITEST_OUT"]
    result = {"python": sys.version, "executable": sys.executable}
    try:
        from labelprint import marking, mprintpro
        from labelprint.thm import job as thmjob
        try:
            result["refresh"] = a.api.refreshDatabase()
        except Exception as e:  # noqa
            result["refresh"] = repr(e)
        materials = mprintpro.materials_by_key(mprintpro.Settings())
        for fmt in (marking.NEUTRAL, marking.PHOENIX, marking.WAGO, marking.WEIDMUELLER):
            items = marking.collect(a.api, marking.Options(format=fmt))
            data, n = marking.write(items, fmt, materials if fmt == marking.WEIDMUELLER else None)
            with open(os.path.join(out, "labels__%s.csv" % fmt), "wb") as f:
                f.write(data)
            result[fmt] = n
        # the case "thm_text" of tests/parity/cases.py
        profile = thmjob.Profile(width=15, height=6, gap=2, text_size=2.5)
        labels = thmjob.to_labels(marking.collect(a.api, marking.Options()), 1, True)
        data, error = thmjob.build(labels, profile)
        with open(os.path.join(out, "labels__thm_text.prn"), "wb") as f:
            f.write(data)
        result["thm_text"] = error or len(data)
        # the picture job needs PySide6 from the add-on's environment
        from PySide6.QtGui import QGuiApplication
        from PySide6 import __version__ as pyside
        result["pyside6"] = pyside
        QGuiApplication.instance() or QGuiApplication([])
        from labelprint.thm import render
        data, error = render.build(labels, profile)
        with open(os.path.join(out, "labels__thm_picture.prn"), "wb") as f:
            f.write(data)
        result["thm_picture"] = error or len(data)
    except Exception:
        result["error"] = traceback.format_exc()
    with open(os.path.join(out, "labels.json"), "w") as f:
        json.dump(result, f, indent=1)


raise SystemExit(a.run())
