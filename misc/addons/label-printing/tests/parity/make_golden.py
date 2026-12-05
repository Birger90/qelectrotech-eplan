# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Writes the reference outputs of QElectroTech's built-in label printing
(fork 1.53, before it moved into this add-on) into golden/.

    python3 make_golden.py <qelectrotech built with sources/marking> <examples folder>

Run once, with the last core that had the code (commit 345237416 of
feature/addons); the files are kept with the tests.
"""
import os
import shutil
import subprocess
import sys
import tempfile

from cases import PROJECTS, core_commands

qet, examples = sys.argv[1], sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))
golden = os.path.join(here, "golden")
shutil.rmtree(golden, ignore_errors=True)
os.makedirs(golden)
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QET_SETTINGS_DIR=tempfile.mkdtemp(prefix="qet-golden-"))
log = []
for project in PROJECTS:
    path = os.path.join(examples, project)
    stem = project.rsplit(".", 1)[0]
    for name, command, _ in core_commands():
        out = os.path.join(golden, stem + "__" + name)
        args = [a.replace("{project}", path).replace("{out}", out) for a in command]
        p = subprocess.run([qet] + args, capture_output=True, text=True, env=env, timeout=600)
        log.append("%s %s: exit %d\n%s%s" % (stem, name, p.returncode, p.stdout, p.stderr))
        if p.returncode != 0:
            print("FAILED", stem, name, p.returncode, p.stderr.strip()[:200])
with open(os.path.join(golden, "core.log"), "w") as f:
    f.write("\n".join(log))
print("written", len(os.listdir(golden)), "entries")
