#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Generate sources/addons/addonapitable.cpp from sources/scripting/qetscriptapi.h.

The add-on API reuses the script API (QetScriptApi) method by method. Each
Q_INVOKABLE method gets the permission an add-on needs to call it:

  const method                      -> project.read
  explicit UI list                  -> ui
  writes files (export*, save* ...) -> files.write
  reaches the network               -> network
  anything else                     -> project.write

The rules are applied here, once, so the table cannot drift from the header
by hand. tst_addonapi checks that every invokable method of the built
QetScriptApi has an entry: a new method without one is refused at run time
and fails the test until this script is run again.

Usage: python3 tools/addons/gen_api_table.py   (from the repository root)
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = ROOT / "sources/scripting/qetscriptapi.h"
OUT = ROOT / "sources/addons/addonapitable.cpp"
STUB = ROOT / "misc/qet-addon-sdk/qet_addon/api.pyi"
DOC = ROOT / "dev_doc/addons/api-methods.md"
# An edition with script API methods of its own lists them here: they are
# not core API, but its API extension (AddonExtensions), registered by
# AddonHost from the generated EDITION_OUT (dev_doc/addons/capabilities.md).
EDITION = ROOT / "sources/addons/edition-api.txt"
EDITION_OUT = ROOT / "sources/addons/addonapieditiontable.cpp"


def edition():
    """(id, version, title, set of method names), or None without an edition file."""
    if not EDITION.exists():
        return None
    lines = [l.split("#", 1)[0].strip() for l in EDITION.read_text(encoding="utf-8").splitlines()]
    lines = [l for l in lines if l]
    ident, version = lines[0].split()[:2]
    title = lines[1]
    return ident, version, title, set(lines[2:])

PY = {"QString": "str", "int": "int", "double": "float", "bool": "bool", "QStringList": "list[str]",
      "QVariantList": "list", "QVariantMap": "dict", "void": "None"}

UI = {"selectElement", "deselectAll", "selectedElements", "zoomFit", "zoomToContent",
      "zoomReset", "showMessage", "log"}
# methods that download: verified in qetscriptapi.cpp / panelimport.cpp
NETWORK = {"importPartFromDataPortal", "fetchParts", "fetchPart", "portalCountRequest",
           "fetchCommercialData", "panelDeviceView"}
FILES_PREFIX = ("export", "save", "renderPanel3D")
# not const in C++, but they only read
READ_ONLY = {"query", "queryError", "refreshDatabase", "checkContinuity", "checkProject", "checkFixes",
             "plcStations", "networkAddresses", "purchaseList", "compareTiaTags",
             "freeElementNumbers", "previewWireNumbers"}
# methods that need two permissions (all of them, see AddonApi::call):
# found by tools/addons/audit_api_permissions.py
BOTH = {"exportPurchaseList": "files.write+network",   # {"online": true} asks the Data Portal
        "importPartFromDataPortal": "network+files.write"}   # writes the part into the collection
# methods that are not offered to add-ons at all, with the reason
BLOCKED = {}

LICENCE = """/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
"""


def declarations(text):
    """Yield (name, is_const) for every Q_INVOKABLE declaration."""
    for m in re.finditer(r"Q_INVOKABLE\s+(.*?);", text, re.S):
        decl = " ".join(m.group(1).split())
        name = re.search(r"(\w+)\s*\(", decl).group(1)
        const = bool(re.search(r"\)\s*const\s*$", decl))
        yield name, const


def signatures(text):
    """Yield (name, [(type, name, default)], return type, comment) per declaration."""
    for m in re.finditer(r"((?:[ \t]*//[^\n]*\n)*)[ \t]*Q_INVOKABLE\s+(.*?);", text, re.S):
        comment = " ".join(l.strip().lstrip("/").strip() for l in m.group(1).splitlines() if l.strip())
        decl = " ".join(m.group(2).split())
        head, _, rest = decl.partition("(")
        ret, name = head.rsplit(" ", 1)
        args = rest.rsplit(")", 1)[0]
        params = []
        depth, cur = 0, ""
        for ch in args:
            if ch == "," and depth == 0:
                params.append(cur)
                cur = ""
                continue
            depth += ch in "(<"
            depth -= ch in ")>"
            cur += ch
        if cur.strip():
            params.append(cur)
        out = []
        for p in params:
            p = p.strip()
            default = None
            if "=" in p:
                p, default = [x.strip() for x in p.split("=", 1)]
            p = p.replace("const ", "").replace("&", " ").strip()
            ptype, pname = p.rsplit(" ", 1)
            out.append((ptype.strip(), pname.strip(), default))
        yield name, out, ret.replace("const ", "").strip(), comment


def py_default(d):
    if d is None:
        return None
    d = d.strip()
    if d in ("QString()", "QStringLiteral(\"\")"):
        return '""'
    m = re.match(r'QStringLiteral\("(.*)"\)', d)
    if m:
        return '"%s"' % m.group(1)
    if d in ("QVariantMap()",):
        return "{}"
    if d in ("QVariantList()", "QStringList()"):
        return "[]"
    if d in ("true", "false"):
        return d.capitalize()
    return d


def permission(name, const):
    if name in BOTH:
        return BOTH[name]
    if name in BLOCKED:
        return "blocked"
    if name in UI:
        return "ui"
    if name in NETWORK:
        return "network"
    if name.startswith(FILES_PREFIX):
        return "files.write"
    if const or name in READ_ONLY:
        return "project.read"
    return "project.write"


def main():
    text = HEADER.read_text(encoding="utf-8")
    table = {}
    for name, const in declarations(text):
        p = permission(name, const)
        # overloads (tables() and tables(int)): the strictest one wins
        order = ["project.read", "ui", "project.write", "files.write", "network", "blocked"]
        if name not in table or order.index(p) > order.index(table[name]):
            table[name] = p
    ed = edition()
    extra = {}
    if ed:
        unknown = ed[3] - set(table)
        if unknown:
            print("edition-api.txt names methods the header does not have: " + ", ".join(sorted(unknown)))
            return 1
        extra = {n: table.pop(n) for n in sorted(ed[3])}
    lines = [LICENCE,
             "// Generated by tools/addons/gen_api_table.py from sources/scripting/qetscriptapi.h.",
             "// Do not edit by hand: change the rules in the script and run it again.",
             '#include "addonapi.h"', "",
             "const QHash<QString, QString> &AddonApi::permissionTable()", "{",
             "\tstatic const QHash<QString, QString> table{"]
    for name in sorted(table):
        lines.append('\t\t{QStringLiteral("%s"), QStringLiteral("%s")},' % (name, table[name]))
    lines += ["\t};", "\treturn table;", "}", ""]
    OUT.write_text("\n".join(lines), encoding="utf-8")
    print(f"{len(table)} methods -> {OUT.relative_to(ROOT)}")
    if ed:
        e = [LICENCE,
             "// Generated by tools/addons/gen_api_table.py from sources/scripting/qetscriptapi.h",
             "// and sources/addons/edition-api.txt. Do not edit by hand.",
             '#include "addonapi.h"', "",
             "namespace AddonApi {",
             "QString editionName() { return QStringLiteral(\"%s\"); }" % ed[0],
             "QString editionVersion() { return QStringLiteral(\"%s\"); }" % ed[1],
             "QString editionTitle() { return QStringLiteral(\"%s\"); }" % ed[2].replace('"', '\\"'),
             "const QHash<QString, QString> &editionTable()", "{",
             "\tstatic const QHash<QString, QString> table{"]
        for name in sorted(extra):
            e.append('\t\t{QStringLiteral("%s"), QStringLiteral("%s")},' % (name, extra[name]))
        e += ["\t};", "\treturn table;", "}", "}", ""]
        EDITION_OUT.write_text("\n".join(e), encoding="utf-8")
        print(f"{len(extra)} methods of the edition {ed[0]} -> {EDITION_OUT.relative_to(ROOT)}")
    table.update(extra)

    # Python stubs (types for editors) and the method list for the docs
    stub = ['# Generated by tools/addons/gen_api_table.py from sources/scripting/qetscriptapi.h.',
            '"""Types of the project API (qet_addon.Api): one method per script API method."""',
            "from typing import Any", "", "", "class Api:",
            "    def call(self, method: str, *args: Any) -> Any: ...",
            "    def json(self, method: str, *args: Any) -> Any: ...",
            "    def batch(self, calls: list, atomic: bool = True, title: str = ...) -> list: ...",
            "    def methods(self) -> list: ..."]
    doc = ["# Project API methods", "",
           "Generated by `tools/addons/gen_api_table.py` from `sources/scripting/qetscriptapi.h`. "
           "Call them with `api.call` (protocol) or `addon.api.<name>(...)` (Python SDK). "
           "Defaults can be left out; each needs the permission shown.", "",
           "| Method | Parameters | Returns | Permission |", "|---|---|---|---|"]
    seen = set()
    for name, params, ret, comment in signatures(text):
        args = ", ".join(f"{n}: {PY.get(t, 'Any')}" + (f" = {py_default(d)}" if d is not None else "")
                         for t, n, d in params)
        key = (name, args)
        if key in seen:
            continue
        seen.add(key)
        overload = sum(1 for k in seen if k[0] == name) > 1
        stub.append(("    @overload\n" if overload else "") + f"    def {name}(self{', ' if args else ''}{args}) -> {PY.get(ret, 'Any')}: ...")
        doc.append(f"| `{name}` | " + (", ".join(f"{n}: {PY.get(t, t)}" + (f" = {py_default(d)}" if d is not None else "")
                                                   for t, n, d in params) or "–")
                   + f" | {PY.get(ret, ret)} | {table[name]} |")
    # every variant of an overloaded name is marked, as type checkers want
    stub = [l.replace("    @overload\n", "") for l in stub]
    names = [re.search(r"def (\w+)\(", l).group(1) for l in stub if "def " in l]
    stub = [("    @overload\n" + l) if "def " in l and names.count(re.search(r"def (\w+)\(", l).group(1)) > 1
            else l for l in stub]
    if any("@overload" in l for l in stub):
        stub[2] = "from typing import Any, overload"
    STUB.write_text("\n".join(stub) + "\n", encoding="utf-8")
    DOC.parent.mkdir(parents=True, exist_ok=True)
    DOC.write_text("\n".join(doc) + "\n", encoding="utf-8")
    print(f"stubs -> {STUB.relative_to(ROOT)}, list -> {DOC.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
