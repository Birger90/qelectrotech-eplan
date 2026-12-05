#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Write the four add-on repositories from this source tree, locally.

  export_dist.py <out folder>

makes <out>/qet-addon-sdk-python, qet-addon-template, qet-addon-reference
and qet-addon-registry, each a folder with its README, licence note and a
GitHub workflow that builds its release packages. This tree stays the
source: run it again after a change and commit the difference there.
Nothing is published: making the repositories on GitHub, pushing and
switching on GitHub Pages are left to a person.
"""
import json
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "addons"))
import make_index  # noqa: E402

SKIP = shutil.ignore_patterns("__pycache__", "*.pyc", ".pytest_cache", "parity")
REFERENCE = ("hello-world", "label-printing", "step-importer")
LICENCE = ("GPL-2.0-or-later, as QElectroTech. The full text: "
           "https://www.gnu.org/licenses/old-licenses/gpl-2.0.txt\n")


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def copy(src, dst):
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=SKIP)


def checkout():
    return ("      - uses: actions/checkout@v7\n"
            "        with:\n"
            "          fetch-depth: 1\n")


def sdk(out):
    d = out / "qet-addon-sdk-python"
    copy(ROOT / "misc" / "qet-addon-sdk" / "qet_addon", d / "qet_addon")
    copy(ROOT / "misc" / "qet-addon-sdk" / "tests", d / "tests")
    copy(ROOT / "misc" / "qet-addon-sdk" / "schema", d / "schema")
    version = next(line.split('"')[1] for line in (d / "qet_addon" / "__init__.py").read_text().splitlines()
                   if line.startswith("__version__"))
    write(d / "pyproject.toml", f"""[build-system]
requires = ["setuptools>=68"]
build-backend = "setuptools.build_meta"

[project]
name = "qet-addon"
version = "{version}"
description = "Python SDK for QElectroTech add-ons"
readme = "README.md"
license = {{text = "GPL-2.0-or-later"}}
requires-python = ">=3.9"

[tool.setuptools]
packages = ["qet_addon"]

[tool.setuptools.package-data]
qet_addon = ["*.pyi"]
""")
    readme = (ROOT / "misc" / "qet-addon-sdk" / "README.md").read_text(encoding="utf-8")
    write(d / "README.md", readme + "\n\nThis repository is made from QElectroTech's sources "
          "(misc/qet-addon-sdk) by tools/addons/export_dist.py. QElectroTech ships the same package "
          "and puts it on PYTHONPATH; this copy is for editors, type checkers and tests.\n")
    write(d / "LICENSE.md", LICENCE)
    write(d / ".github" / "workflows" / "release.yml", f"""name: Release
on:
  push:
    tags: ["v*"]
  workflow_dispatch:
jobs:
  build:
    runs-on: ubuntu-24.04
    steps:
{checkout()}      - name: Tests
        run: python3 -m unittest discover -s tests -v
      - name: Wheel and source package
        run: |
          python3 -m venv /tmp/env
          /tmp/env/bin/python -m pip install --no-input build
          /tmp/env/bin/python -m build --outdir dist
      - uses: actions/upload-artifact@v7
        with:
          name: qet-addon-sdk
          path: dist/*
      - uses: softprops/action-gh-release@v3
        if: startsWith(github.ref, 'refs/tags/')
        with:
          files: dist/*
""")
    return d


def template(out):
    d = out / "qet-addon-template"
    copy(ROOT / "misc" / "addons" / "hello-world", d / "addon")
    m = json.loads((d / "addon" / "qet-addon.json").read_text(encoding="utf-8"))
    shutil.copy(ROOT / "tools" / "addons" / "make_index.py", d / "make_index.py")
    write(d / "README.md", f"""# QElectroTech add-on template

A working add-on to start from: `addon/` is QElectroTech's "{m['name'] if isinstance(m['name'], str) else m['name'].get('en')}".

1. Change `addon/qet-addon.json`: a new `id` (reverse domain, e.g.
   `org.example.myaddon`), name, author, version, permissions.
2. Write `addon/main.py`. The API: QElectroTech's `dev_doc/addons/`
   (README, tutorial, api-methods).
3. Try it without installing: Settings > Add-ons > Developer mode, add the
   `addon` folder.
4. Tag a version (`git tag v1.0.0 && git push --tags`): the workflow packs
   `addon/` into `<id>-<version>.zip` with its sha256 and attaches both to
   the release. Add the zip to a repository index with
   `python3 make_index.py index <zip> > index.json`.

The package is reproducible: the same folder gives the same bytes.
""")
    write(d / "LICENSE.md", "The template is " + LICENCE + "Your add-on may use another licence.\n")
    write(d / ".github" / "workflows" / "release.yml", f"""name: Release
on:
  push:
    tags: ["v*"]
  workflow_dispatch:
jobs:
  package:
    runs-on: ubuntu-24.04
    steps:
{checkout()}      - name: Check the manifest version matches the tag
        if: startsWith(github.ref, 'refs/tags/v')
        run: |
          v=$(python3 -c "import json;print(json.load(open('addon/qet-addon.json'))['version'])")
          test "v$v" = "${{{{ github.ref_name }}}}" || {{ echo "tag ${{{{ github.ref_name }}}}, manifest $v"; exit 1; }}
      - name: Package
        run: |
          mkdir dist
          python3 make_index.py pack addon dist
          python3 make_index.py index dist/*.zip > dist/index.json
          (cd dist && sha256sum *.zip > SHA256SUMS)
      - uses: actions/upload-artifact@v7
        with:
          name: package
          path: dist/*
      - uses: softprops/action-gh-release@v3
        if: startsWith(github.ref, 'refs/tags/')
        with:
          files: dist/*
""")
    return d


def reference(out):
    d = out / "qet-addon-reference"
    for name in REFERENCE:
        copy(ROOT / "misc" / "addons" / name, d / name)
    shutil.copy(ROOT / "tools" / "addons" / "make_index.py", d / "make_index.py")
    write(d / "README.md", "# QElectroTech reference add-ons\n\n"
          + "\n".join(f"- `{n}`" for n in REFERENCE)
          + "\n\nMade from QElectroTech's sources (misc/addons) by tools/addons/export_dist.py. "
            "The label printing add-on is what QElectroTech (fork) had built in until 1.53.\n\n"
            "A tag `<folder>-v<version>` packs that add-on; the workflow attaches the zip and its "
            "sha256 to the release.\n")
    write(d / "LICENSE.md", LICENCE)
    write(d / ".github" / "workflows" / "release.yml", f"""name: Release
on:
  push:
    tags: ["*-v*"]
  workflow_dispatch:
jobs:
  package:
    runs-on: ubuntu-24.04
    steps:
{checkout()}      - name: Package
        run: |
          mkdir dist
          if [ "${{{{ github.ref_type }}}}" = tag ]; then
            folder="${{GITHUB_REF_NAME%-v*}}"; version="${{GITHUB_REF_NAME##*-v}}"
            v=$(python3 -c "import json;print(json.load(open('$folder/qet-addon.json'))['version'])")
            test "$v" = "$version" || {{ echo "tag $version, manifest $v"; exit 1; }}
            python3 make_index.py pack "$folder" dist
          else
            for f in {' '.join(REFERENCE)}; do python3 make_index.py pack "$f" dist; done
          fi
          python3 make_index.py index dist/*.zip > dist/index.json
          (cd dist && sha256sum *.zip > SHA256SUMS)
      - uses: actions/upload-artifact@v7
        with:
          name: packages
          path: dist/*
      - uses: softprops/action-gh-release@v3
        if: startsWith(github.ref, 'refs/tags/')
        with:
          files: dist/*
""")
    return d


def registry(out):
    d = out / "qet-addon-registry"
    packages = d / "packages"
    if packages.exists():
        shutil.rmtree(packages)
    packages.mkdir(parents=True)
    zips = [make_index.pack(ROOT / "misc" / "addons" / n, packages) for n in REFERENCE]
    index = {"indexVersion": 1, "addons": [make_index.entry(z) for z in zips]}
    for e in index["addons"]:
        e["url"] = "packages/" + e["url"]
    write(d / "index.json", json.dumps(index, indent=1, ensure_ascii=False) + "\n")
    shutil.copy(ROOT / "tools" / "addons" / "make_index.py", d / "make_index.py")
    write(d / "check_index.py", '''#!/usr/bin/env python3
"""Every entry of index.json: its package is here, its sha256 and size match,
its manifest says the same id and version. Standard library only."""
import hashlib, json, pathlib, sys, zipfile
root = pathlib.Path(__file__).resolve().parent
bad = 0
for e in json.loads((root / "index.json").read_text(encoding="utf-8"))["addons"]:
    p = root / e["url"]
    if not p.is_file():
        print("missing", e["url"]); bad += 1; continue
    data = p.read_bytes()
    if hashlib.sha256(data).hexdigest() != e["sha256"] or len(data) != e["size"]:
        print("checksum or size differs", e["url"]); bad += 1
    with zipfile.ZipFile(p) as z:
        m = json.loads(z.read(next(n for n in z.namelist() if n.endswith("qet-addon.json") and n.count("/") <= 1)))
    if (m["id"], m["version"]) != (e["id"], e["version"]):
        print("manifest differs", e["url"], m["id"], m["version"]); bad += 1
print("ok" if not bad else f"{bad} problem(s)")
sys.exit(1 if bad else 0)
''')
    write(d / "README.md", """# QElectroTech add-on registry

An add-on index (`index.json`, format: QElectroTech's
dev_doc/addons/repository.md) with its packages. Served over https (for
example GitHub Pages), its address goes into QElectroTech's
Settings > Add-ons > Add-on repositories.

To add or update an add-on: put its zip (made with `make_index.py pack`,
reproducible) into `packages/`, rebuild the index with
`python3 make_index.py index packages/*.zip`, keep the `packages/` prefix of
`url`, and open a pull request. The workflow checks every entry
(`check_index.py`). Only reviewed packages are merged: an add-on is a
program that runs with the user's rights.
""")
    write(d / "LICENSE.md", "The index: CC0. Each package: the licence in its manifest.\n")
    write(d / ".github" / "workflows" / "check.yml", f"""name: Check the index
on:
  push:
  pull_request:
jobs:
  check:
    runs-on: ubuntu-24.04
    steps:
{checkout()}      - run: python3 check_index.py
""")
    return d


def main(argv):
    if len(argv) != 1:
        print(__doc__)
        return 2
    out = pathlib.Path(argv[0]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    for make in (sdk, template, reference, registry):
        d = make(out)
        if not (d / ".git").exists():
            subprocess.run(["git", "init", "-q", "-b", "main", str(d)], check=True)
        print(d)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
