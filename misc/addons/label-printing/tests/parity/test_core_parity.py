# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The add-on against the fork's built-in label printing (last released in 1.74.2; golden files from commit 345237416): the
same commands on the same example projects must give the same bytes (CSV
files, THM jobs with their PNG pictures, M-Print PRO job files) and the
same exit codes as the reference in golden/ (make_golden.py).

    QET_BINARY=<qelectrotech> QET_EXAMPLES=<examples folder> python3 test_core_parity.py

The project is read through `qelectrotech --query`, which the core keeps.
Needs PySide6 for the picture jobs (the same Qt version as QElectroTech
for byte-equal PNG; else those cases are reported, not hidden).
"""
import io
import os
import re
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, HERE)

from cases import PROJECTS, addon_commands  # noqa: E402
from labelprint import cli  # noqa: E402

GOLDEN = os.path.join(HERE, "golden")
# The reference was written on Linux by QElectroTech built with Qt 6.8.3. The
# THM picture jobs hold PNG pictures drawn by Qt with the system's "Arial":
# byte for byte equal only with the same Qt and fonts; elsewhere their
# structure is compared (pictures, rows, label lines) and the difference said.
REFERENCE_QT, REFERENCE_PLATFORM = "6.8.3", "linux"
QET = os.environ.get("QET_BINARY", "")
EXAMPLES = os.environ.get("QET_EXAMPLES", "")


def core_exit_codes():
    codes = {}
    with open(os.path.join(GOLDEN, "core.log"), encoding="utf-8") as f:
        for m in re.finditer(r"^(\S+) (\S+): exit (\d+)$", f.read(), re.M):
            codes[(m.group(1), m.group(2))] = int(m.group(3))
    return codes


def qt_version():
    try:
        import PySide6
        return PySide6.__version__
    except ImportError:
        return ""


def same_renderer():
    return qt_version() == REFERENCE_QT and sys.platform.startswith(REFERENCE_PLATFORM)


def structure(job):
    """A picture job without its PNG bytes: the command lines in order."""
    return re.sub(rb"\x1b:.*?\x1bend-of-data", b"<png>", job, flags=re.S)


@unittest.skipUnless(QET and EXAMPLES, "set QET_BINARY and QET_EXAMPLES")
class Parity(unittest.TestCase):
    def test_every_case(self):
        codes = core_exit_codes()
        os.environ["QT_QPA_PLATFORM"] = "offscreen"
        os.environ["QET_SETTINGS_DIR"] = tempfile.mkdtemp(prefix="qet-parity-")
        work = tempfile.mkdtemp(prefix="labelprint-parity-")
        data = tempfile.mkdtemp(prefix="labelprint-data-")
        checked = 0
        for project in PROJECTS:
            stem = project.rsplit(".", 1)[0]
            for name, command, result in addon_commands():
                with self.subTest(project=stem, case=name):
                    out = os.path.join(work, stem + "__" + name)
                    args = [a.replace("{project}", os.path.join(EXAMPLES, project)).replace("{out}", out)
                            for a in command]
                    so, se = io.StringIO(), io.StringIO()
                    code = cli.main(["--qet", QET, "--data", data] + args, so, se)
                    self.assertEqual(code, codes[(stem, name)], se.getvalue())
                    mine = result.replace("{out}", out)
                    ref = result.replace("{out}", os.path.join(GOLDEN, stem + "__" + name))
                    if os.path.isdir(ref):
                        self.assertEqual(sorted(os.listdir(mine)), sorted(os.listdir(ref)))
                        for f in os.listdir(ref):
                            with open(os.path.join(mine, f), "rb") as a, open(os.path.join(ref, f), "rb") as b:
                                self.assertEqual(a.read(), b.read(), f)
                    elif os.path.exists(ref):
                        with open(mine, "rb") as a, open(ref, "rb") as b:
                            got, want = a.read(), b.read()
                        if "picture" in name and not same_renderer() and got != want:
                            self.assertEqual(structure(got), structure(want))
                            print("\n%s %s: pictures differ (Qt %s on %s), structure equal" % (
                                stem, name, qt_version(), sys.platform))
                        else:
                            self.assertEqual(got, want)
                    else:
                        self.assertFalse(os.path.exists(mine))
                    checked += 1
        print("\n%d cases compared" % checked)


if __name__ == "__main__":
    unittest.main()
