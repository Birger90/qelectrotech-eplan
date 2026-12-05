#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The update helper (qet-updater) as QElectroTech starts it, on Linux and
macOS: it waits for the program to end, puts the new version in place,
starts it with the projects that were open, and puts the old version back
when the new one fails at start. The "programs" are shell scripts that
write where they were started from.

Usage: run_helper_test.py <path to qet-updater>
"""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

HELPER = pathlib.Path(sys.argv[1]).resolve()
results = {}


def script(text, code=0):
    return f"#!/bin/sh\necho \"{text} $@\" >> \"$QET_TEST_LOG\"\nexit {code}\n"


def run(args, env):
    return subprocess.run([str(HELPER)] + args, env=env, capture_output=True, text=True, timeout=60)


def case_file(tmp, new_code, name):
    """An AppImage-like file replaced by a new one."""
    d = tmp / name
    d.mkdir()
    app = d / "QElectroTech.AppImage"
    app.write_text(script("old"))
    app.chmod(0o755)
    pkg = d / "download.AppImage"
    pkg.write_text(script("new", new_code))
    log = d / "started.log"
    log.touch()
    # a process that is still running: the helper waits for it
    # (reaped by a thread at once, as a desktop reaps QElectroTech: a
    # zombie would still look running)
    waiting = subprocess.Popen(["sleep", "1"])
    reaper = threading.Thread(target=waiting.wait)
    reaper.start()
    t0 = time.monotonic()
    env = dict(os.environ, QET_TEST_LOG=str(log))
    r = run(["--pid", str(waiting.pid), "--kind", "file", "--package", str(pkg), "--target", str(app),
             "--result", str(d / "result.json"), "--build", "7", "--watch", "3", "--", "/p/a.qet", "/p/b.qet"], env)
    reaper.join()
    waited = time.monotonic() - t0 >= 0.9
    time.sleep(0.5)
    result = json.loads((d / "result.json").read_text()) if (d / "result.json").exists() else {}
    return d, app, log.read_text(), result, r.returncode, waited


with tempfile.TemporaryDirectory() as t:
    tmp = pathlib.Path(t)

    d, app, log, result, code, waited = case_file(tmp, 0, "ok")
    results["file.waits_for_qet"] = [waited, "returned before the program ended"]
    results["file.installed"] = [code == 0 and result.get("ok") is True and "new" in app.read_text(), result]
    results["file.old_kept"] = ["old" in (d / "QElectroTech.AppImage.old").read_text(), ""]
    results["file.restarted_with_projects"] = [log.strip() == "new /p/a.qet /p/b.qet", log]

    d, app, log, result, code, waited = case_file(tmp, 3, "fails")
    results["rollback.reported"] = [code == 1 and result.get("ok") is False and result.get("rolledBack") is True
                                    and "exit code 3" in result.get("message", ""), result]
    results["rollback.old_back"] = ["old" in app.read_text() and not (d / "QElectroTech.AppImage.failed").exists(), ""]
    results["rollback.old_started"] = [log.splitlines() == ["new /p/a.qet /p/b.qet", "old /p/a.qet /p/b.qet"], log]

    # a program folder from a ZIP (the Windows package, here with a script)
    d = tmp / "zip"
    prog = d / "program"
    prog.mkdir(parents=True)
    (prog / "qelectrotech").write_text(script("old"))
    (prog / "qelectrotech").chmod(0o755)
    (prog / "old.dll").write_text("x")
    data = d / "data"
    data.mkdir()
    (data / "QElectroTech.conf").write_text("settings")
    pkg = d / "u.zip"
    with zipfile.ZipFile(pkg, "w") as z:
        info = zipfile.ZipInfo("QET/qelectrotech")
        info.external_attr = 0o755 << 16
        z.writestr(info, script("new"))
        z.writestr("QET/lib/new.dll", "y")
    log = d / "started.log"
    log.touch()
    env = dict(os.environ, QET_TEST_LOG=str(log))
    r = run(["--pid", "0", "--kind", "zip", "--package", str(pkg), "--target", str(prog),
             "--executable", "qelectrotech", "--result", str(d / "result.json"), "--build", "8", "--watch", "2"], env)
    result = json.loads((d / "result.json").read_text()) if (d / "result.json").exists() else {}
    results["zip.installed"] = [result.get("ok") is True and (prog / "lib/new.dll").exists()
                                and not (prog / "old.dll").exists() and (d / "program.old/old.dll").exists()
                                and log.read_text().strip() == "new", result]
    results["zip.data_untouched"] = [(data / "QElectroTech.conf").read_text() == "settings", ""]

    # nothing to install: the old version stays
    r = run(["--pid", "0", "--kind", "file", "--package", str(tmp / "missing"), "--target", str(app),
             "--result", str(tmp / "r.json"), "--build", "9", "--watch", "0"], dict(os.environ, QET_TEST_LOG=str(tmp / "x.log")))
    res = json.loads((tmp / "r.json").read_text())
    results["missing_package.refused"] = [r.returncode == 1 and res.get("ok") is False and "old" in app.read_text(), res]

failed = [k for k, v in results.items() if not v[0]]
for k in sorted(results):
    print(("PASS " if results[k][0] else "FAIL ") + k + ("" if results[k][0] else "  " + repr(results[k][1])))
print(f"\n{len(results) - len(failed)} passed, {len(failed)} failed")
sys.exit(1 if failed else 0)
