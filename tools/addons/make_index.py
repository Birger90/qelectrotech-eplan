#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Package add-on folders and write a repository index (dev_doc/addons/repository.md).

  make_index.py pack <add-on folder> [<out dir>]   -> <id>-<version>.zip
  make_index.py index <zip>...                      -> index.json on stdout
"""
import hashlib
import json
import os
import pathlib
import sys
import zipfile

SKIP = {"__pycache__", ".git", "tests", ".pytest_cache"}


def pack(folder, out="."):
    """The same folder gives the same bytes (fixed dates, permissions and
    order), so a package's sha256 can be checked by building it again."""
    folder = pathlib.Path(folder).resolve()
    m = json.loads((folder / "qet-addon.json").read_text(encoding="utf-8"))
    path = pathlib.Path(out) / f"{m['id']}-{m['version']}.zip"
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(folder.rglob("*")):
            rel = f.relative_to(folder)
            if f.is_file() and not (set(rel.parts) & SKIP) and f.suffix != ".pyc":
                info = zipfile.ZipInfo(f"{folder.name}/{rel.as_posix()}", date_time=(1980, 1, 1, 0, 0, 0))
                info.external_attr = 0o644 << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, f.read_bytes(), compresslevel=9)
    return path


def entry(zip_path):
    data = pathlib.Path(zip_path).read_bytes()
    with zipfile.ZipFile(zip_path) as z:
        names = [n for n in z.namelist() if n.endswith("qet-addon.json") and n.count("/") <= 1]
        if len(names) != 1:
            raise SystemExit(f"{zip_path}: needs exactly one qet-addon.json")
        m = json.loads(z.read(names[0]))
    name = m["name"] if isinstance(m["name"], str) else m["name"].get("en", next(iter(m["name"].values())))
    desc = m.get("description", "")
    if isinstance(desc, dict):
        desc = desc.get("en", next(iter(desc.values()), ""))
    return {"id": m["id"], "name": name, "description": desc, "version": m["version"], "api": m["api"],
            "author": m.get("author", ""), "license": m.get("license", ""),
            "platforms": m.get("platforms", ["linux", "windows", "macos"]),
            "url": os.path.basename(zip_path), "sha256": hashlib.sha256(data).hexdigest(), "size": len(data),
            "homepage": m.get("repository", {}).get("homepage", ""),
            "dependencies": m.get("dependencies", [])}


def main(argv):
    if len(argv) >= 2 and argv[0] == "pack":
        print(pack(argv[1], argv[2] if len(argv) > 2 else "."))
        return 0
    if len(argv) >= 2 and argv[0] == "index":
        print(json.dumps({"indexVersion": 1, "addons": [entry(z) for z in argv[1:]]}, indent=1, ensure_ascii=False))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
