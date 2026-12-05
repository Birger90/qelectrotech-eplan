# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Download the real STEP files of real_step_manifest.json into a folder.

python fetch_real_step.py <folder>

Each file is checked against its sha256; a file already there with the
right checksum is not downloaded again. Standard library only.
"""
import hashlib
import json
import os
import sys
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def main(folder):
    with open(os.path.join(HERE, "real_step_manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    os.makedirs(folder, exist_ok=True)
    bad = 0
    for part in manifest["parts"]:
        for _ap, (source, path, sha) in part["files"].items():
            target = os.path.join(folder, sha + ".stp")
            if os.path.exists(target):
                with open(target, "rb") as f:
                    if hashlib.sha256(f.read()).hexdigest() == sha:
                        continue
            url = manifest["sources"][source] + urllib.parse.quote(path)
            with urllib.request.urlopen(url, timeout=120) as r:
                data = r.read()
            got = hashlib.sha256(data).hexdigest()
            if got != sha:
                print(f"checksum differs: {url}\n  expected {sha}\n  got      {got}")
                bad += 1
                continue
            with open(target + ".tmp", "wb") as f:
                f.write(data)
            os.replace(target + ".tmp", target)
            print("ok", part["id"], _ap)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "real-step"))
