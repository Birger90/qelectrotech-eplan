#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Add-ons with Python packages in a QElectroTech package, on any system.

Starts the QElectroTech given (offscreen) on examples/industrial.qet with
the test add-ons of tests/addons/addons, lets it set up the Python
environments of two of them by itself and runs them:

  itest-venv     segno from PyPI: the environment works at all
  itest-labels   PySide6 from PyPI and the label printing add-on's code:
                 its marking files and THM job, made through the real
                 add-on API, must equal byte for byte what the fork
                 wrote with the export it had built in (up to 1.74.2)
                 (misc/addons/label-printing/tests/parity/golden)

Which Python QElectroTech takes is its own choice (AddonPython::interpreter):
run it with a PATH without Python to test the embeddable Python of the
Windows package (the workflow addons-windows.yml does). --no-venv gives it
a Python whose venv module is missing (a wrapper around this Python), to
test the same "target folder" set-up on Linux.

Only the standard library: it runs with the embeddable Python too.

Usage: run_package_test.py <qelectrotech> [--no-venv] [--expect-target] [--timeout S]
Exit code 0 when every check passed.
"""
import hashlib
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
ADDONS = ROOT / "tests" / "addons" / "addons"
GOLDEN = ROOT / "misc" / "addons" / "label-printing" / "tests" / "parity" / "golden"
PLATFORM = "windows" if sys.platform.startswith("win") else "macos" if sys.platform == "darwin" else "linux"


def digest(manifest):
    """AddonManifest::consentDigest(), the same bytes."""
    m = json.loads(manifest.read_text(encoding="utf-8"))
    perms = ",".join(sorted(set(m.get("permissions", []))))
    entry = m["runtime"]["entry"]
    if isinstance(entry, dict):
        entry = entry.get(PLATFORM, "")
    h = hashlib.sha256()
    h.update(m["id"].encode() + b"\n" + perms.encode() + b"\n" + m["runtime"]["type"].encode() + entry.encode())
    return h.hexdigest()


def no_venv_python(folder):
    """A Python that cannot make a venv: this one with a venv module that
    fails to import put first on its path."""
    shadow = folder / "shadow"
    shadow.mkdir(parents=True)
    (shadow / "venv.py").write_text("raise ImportError('no venv in this test Python')\n")
    wrapper = folder / "python3"
    wrapper.write_text("#!/bin/sh\nPYTHONPATH=%s${PYTHONPATH:+:$PYTHONPATH} exec %s \"$@\"\n" % (shadow, sys.executable))
    wrapper.chmod(0o755)
    return wrapper


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    binary = pathlib.Path(args[0]).resolve()
    timeout = int(args[args.index("--timeout") + 1]) if "--timeout" in args else 900
    tmp = pathlib.Path(tempfile.mkdtemp(prefix="qet-package-test-"))
    out, settings = tmp / "out", tmp / "settings"
    for d in (out, settings / "QElectroTech"):
        d.mkdir(parents=True)
    project = tmp / "industrial.qet"
    shutil.copy(ROOT / "examples" / "industrial.qet", project)
    lines = ["[General]", "", "[projects]", "ask_backup_on_open=false", "", "[addons]", "enabled=true"]
    if "--no-venv" in args:
        lines.append("python=" + str(no_venv_python(tmp / "python")))
    for manifest in sorted(ADDONS.glob("*/qet-addon.json")):
        aid = json.loads(manifest.read_text(encoding="utf-8"))["id"]
        lines += [f"{aid}\\enabled=true", f"{aid}\\consent=@ByteArray({digest(manifest)})"]
        req = manifest.parent / "requirements.txt"
        if req.exists():   # agreed to install exactly this file
            lines.append(f"{aid}\\dependency_consent=@ByteArray({hashlib.sha256(req.read_bytes()).hexdigest()})")
    (settings / "QElectroTech" / "QElectroTech.ini").write_text("\n".join(lines) + "\n")
    env = dict(os.environ, QET_SETTINGS_DIR=str(settings), QET_ADDONS_DIR=str(tmp / "installed"),
               QET_ADDONS_CACHE=str(tmp / "cache"), QET_ADDONS_DEV_PATH=str(ADDONS), QET_ITEST_OUT=str(out),
               QET_ITEST_LABELPRINT=str(ROOT / "misc" / "addons" / "label-printing"), QT_QPA_PLATFORM="offscreen",
               QET_ADDONS_RUN_AT_START="org.qet.itest.venv/check,org.qet.itest.labels/export",
               XDG_DATA_HOME=str(tmp / "data"))
    env.pop("QET_ADDON_SDK", None)   # the SDK is found as the package installs it
    log_path = tmp / "qet.log"
    print("work folder:", tmp, flush=True)
    with open(log_path, "w") as log:
        qet = subprocess.Popen([str(binary), str(project)], env=env, stdout=log, stderr=subprocess.STDOUT)
        results = {}
        try:
            end = time.monotonic() + timeout
            while time.monotonic() < end and not ((out / "venv.json").exists() and (out / "labels.json").exists()):
                if qet.poll() is not None:
                    break
                time.sleep(1)
        finally:
            qet.terminate()
            try:
                qet.wait(20)
            except subprocess.TimeoutExpired:
                qet.kill()
    if (out / "venv.json").exists():
        v = json.loads((out / "venv.json").read_text())
        results["environment.segno"] = [v.get("segno") == "1.6.6", v]
    else:
        results["environment.segno"] = [False, "the add-on with requirements did not run"]
    cache = tmp / "cache" / "python-environments"
    kinds = {p.name: ((p / ".qet-kind").read_text().strip() if (p / ".qet-kind").exists() else "venv")
             for p in cache.iterdir()} if cache.exists() else {}
    if "--expect-target" in args:
        results["environment.target_folder"] = [bool(kinds) and all(k == "target" for k in kinds.values()), kinds]
    else:
        results["environment.kind"] = [True, kinds]
    if (out / "labels.json").exists():
        lab = json.loads((out / "labels.json").read_text())
        results["labels.ran"] = ["error" not in lab, lab]
        for name in ("neutral", "phoenix", "wago", "weidmueller"):
            mine, ref = out / f"labels__{name}.csv", GOLDEN / f"industrial__{name}.csv"
            results[f"labels.{name}_equals_core"] = [mine.exists() and mine.read_bytes() == ref.read_bytes(),
                                                     f"{mine.stat().st_size if mine.exists() else '-'} bytes vs {ref.stat().st_size}"]
        mine, ref = out / "labels__thm_text.prn", GOLDEN / "industrial__thm_text.prn"
        results["labels.thm_text_equals_core"] = [mine.exists() and mine.read_bytes() == ref.read_bytes(), str(mine)]
        pic = out / "labels__thm_picture.prn"
        data = pic.read_bytes() if pic.exists() else b""
        ref = (GOLDEN / "industrial__thm_picture.prn").read_bytes()
        results["labels.thm_picture_job"] = [data.startswith(b"eIMG;*\r\ndPNG;0\r\n\x1b:\x89PNG")
                                             and data.count(b"eIMG;*") == ref.count(b"eIMG;*")
                                             and data.count(b"\r\nA") == ref.count(b"\r\nA"),
                                             {"bytes": len(data), "byte_equal_to_core": data == ref,
                                              "pictures": data.count(b"eIMG;*"), "core_pictures": ref.count(b"eIMG;*")}]
    else:
        results["labels.ran"] = [False, "the label test add-on did not run"]
    failed = [k for k, v in results.items() if not v[0]]
    for k, v in results.items():
        print(("PASS " if v[0] else "FAIL ") + k + "  " + json.dumps(v[1], default=str)[:600])
    if failed:
        print("---- log of QElectroTech ----")
        print(log_path.read_text(errors="replace")[-6000:])
        roots = [tmp] + ([pathlib.Path(os.environ["APPDATA"])] if os.environ.get("APPDATA") else [])
        for root in roots:
            for f in root.rglob("addon-logs/*.log"):
                print("----", f)
                print(f.read_text(errors="replace")[-4000:])
    print("%d of %d checks passed" % (len(results) - len(failed), len(results)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
