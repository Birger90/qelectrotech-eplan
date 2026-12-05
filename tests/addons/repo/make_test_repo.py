#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The test repository of tst_addonrepository: two versions of a small
add-on (org.qet.itest.repo 1.0.0 and 1.1.0) and three indexes:

  index-1.json    offers 1.0.0
  index-2.json    offers 1.1.0 (an update)
  index-bad.json  offers 1.1.0 with a wrong SHA-256 (must be refused)

The ZIP files are written byte for byte the same each time (fixed dates),
so the checked-in files and their checksums only change when this script
does. CI fetches them over https from the commit under test
(raw.githubusercontent.com), the local run reads them as files.

  python3 make_test_repo.py        (in this folder)
"""
import hashlib
import json
import pathlib
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
ID = "org.qet.itest.repo"


def manifest(version):
    return {"manifestVersion": 1, "id": ID, "name": "Repository test", "author": "The QElectroTech Team",
            "license": "GPL-2.0-or-later", "version": version, "api": "1.0", "mode": "action",
            "description": "Installed, updated and rolled back by tst_addonrepository.",
            "runtime": {"type": "python", "entry": "main.py"}, "permissions": ["ui"],
            "commands": [{"id": "hello", "title": "Hello"}]}


def package(version):
    path = HERE / f"{ID}-{version}.zip"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in (("repo-test/qet-addon.json", json.dumps(manifest(version), indent=1) + "\n"),
                           ("repo-test/main.py", "from qet_addon import Addon\na = Addon()\n\n\n"
                                                  "@a.command(\"hello\")\ndef hello(ctx):\n"
                                                  f"    a.notify(\"repository test {version}\")\n\n\n"
                                                  "raise SystemExit(a.run())\n")):
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, data)
    return path


def entry(path, version, sha=None):
    data = path.read_bytes()
    m = manifest(version)
    return {"id": ID, "name": m["name"], "description": m["description"], "version": version, "api": "1.0",
            "author": m["author"], "license": m["license"], "url": path.name,
            "sha256": sha or hashlib.sha256(data).hexdigest(), "size": len(data)}


def main():
    one, two = package("1.0.0"), package("1.1.0")
    for name, e in (("index-1.json", entry(one, "1.0.0")), ("index-2.json", entry(two, "1.1.0")),
                    ("index-bad.json", entry(two, "1.1.0", "0" * 64))):
        (HERE / name).write_text(json.dumps({"indexVersion": 1, "addons": [e]}, indent=1) + "\n")
    print("written", one.name, two.name)


if __name__ == "__main__":
    main()
