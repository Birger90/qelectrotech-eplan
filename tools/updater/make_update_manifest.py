#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Write qet-update.json for a release (dev_doc/updater.md).

  make_update_manifest.py --repository owner/name --build N --commit SHA
      --version 0.100.0 --out qet-update.json [--notes notes.md]
      --package linux-x86_64=file:QElectroTech.AppImage
      --package windows-x86_64=zip:qet-win64.zip:bin/QElectroTech.exe

Each package: platform=kind:path[:executable]. The file's name, size and
SHA-256 go into the manifest; the files themselves are uploaded to the
release under that name. QElectroTech refuses a manifest whose repository
is not the one it was built for, a package without SHA-256 and size, and a
package that is not an asset of the release.
"""
import argparse
import datetime
import hashlib
import json
import pathlib
import re
import sys


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--repository", required=True)
    a.add_argument("--build", type=int, required=True)
    a.add_argument("--commit", required=True)
    a.add_argument("--version", default="")
    a.add_argument("--notes", default=None)
    a.add_argument("--package", action="append", default=[])
    a.add_argument("--out", required=True)
    o = a.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", o.repository):
        sys.exit("repository must be owner/name")
    if o.build <= 0:
        sys.exit("build must be > 0")
    packages = {}
    for spec in o.package:
        platform, _, rest = spec.partition("=")
        parts = rest.split(":")
        if len(parts) < 2 or parts[0] not in ("zip", "file") or (parts[0] == "zip" and len(parts) != 3):
            sys.exit(f"bad --package {spec}")
        path = pathlib.Path(parts[1])
        p = {"file": path.name, "kind": parts[0], "sha256": sha256(path), "size": path.stat().st_size}
        if parts[0] == "zip":
            p["executable"] = parts[2]
        packages[platform] = p
    if not packages:
        sys.exit("no --package")
    manifest = {
        "format": 1,
        "repository": o.repository,
        "build": o.build,
        "commit": o.commit,
        "version": o.version,
        "date": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "notes": pathlib.Path(o.notes).read_text(encoding="utf-8") if o.notes else "",
        "packages": packages,
    }
    pathlib.Path(o.out).write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in manifest.items() if k != "notes"}, indent=1))


if __name__ == "__main__":
    main()
