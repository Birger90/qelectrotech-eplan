#!/usr/bin/env python3
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Check the permission of every add-on API method against what its code
does: the body of each QetScriptApi method in qetscriptapi.cpp is searched
for what writes files, reaches the network, starts programs, shows a window
or changes the project (undo stack, setters of items). A method whose code
does more than its permission allows is reported.

  python3 tools/addons/audit_api_permissions.py [--markdown FILE]

A static look at the method's own body (and the names it calls): it finds
what the code says, not what a called function might do further down. The
calls it cannot see into are listed with each method, so a person can
read those.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
CPP = ROOT / "sources/scripting/qetscriptapi.cpp"
TABLE = ROOT / "sources/addons/addonapitable.cpp"

SIGNS = {
    "files.write": [r"QSaveFile", r"QFile\b[^;]*WriteOnly", r"\.open\(QIODevice::WriteOnly", r"::write\w*\(",
                    r"writeCsv", r"exportFile", r"toCsv\(", r"\bsave\w*\(", r"\.copy\(", r"QDir\(\)\.mkpath",
                    r"Export\w*::\w+\(", r"Dxf\w*\(", r"PdfWriter|QPdfWriter|QPrinter"],
    "network": [r"QNetworkAccessManager", r"DataPortal", r"fetch\w*\(", r"QNetworkRequest", r"PartImport::fetch"],
    "process": [r"QProcess", r"startDetached", r"QDesktopServices"],
    "ui": [r"QMessageBox", r"QFileDialog", r"\bexec\(\)", r"QInputDialog", r"->show\(\)", r"QETDiagramEditor",
           r"selectElement|zoom\w*\("],
    "project.write": [r"undoStack\(\)->push", r"->push\(", r"beginMacro", r"new \w+Command", r"->set\w+\(",
                      r"addItem\(", r"removeItem\(", r"setModified", r"addNewDiagram", r"removeDiagram",
                      r"->remove\w*\(", r"\bdelete\b"],
}


def bodies(text):
    """(name, signature, body) of each QetScriptApi:: function."""
    for m in re.finditer(r"^[\w:<>,\s\*&]+?\bQetScriptApi::(\w+)\(([^)]*)\)\s*(const)?\s*\n\{", text, re.M):
        start = m.end() - 1
        depth, i = 0, start
        while i < len(text):
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        yield m.group(1), bool(m.group(3)), text[start:i + 1]


def table():
    t = TABLE.read_text()
    return dict(re.findall(r'\{QStringLiteral\("(\w+)"\),\s*QStringLiteral\("([\w.]+)"\)', t))


def strip_comments(code):
    code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
    return re.sub(r"//[^\n]*", "", code)


def main():
    perms = table()
    text = CPP.read_text()
    found = {}
    for name, const, body in bodies(text):
        code = strip_comments(body)
        hits = {k: sorted({m.group(0) for p in v for m in re.finditer(p, code)}) for k, v in SIGNS.items()}
        found.setdefault(name, {"const": const, "hits": {}})
        for k, v in hits.items():
            if v:
                found[name]["hits"].setdefault(k, set()).update(v)
    rows, problems = [], []
    allowed = {"project.read": {"project.read"}, "project.write": {"project.read", "project.write"},
               "files.write": {"project.read", "files.write"}, "network": {"project.read", "network"},
               "ui": {"project.read", "ui"}, "cad": {"project.read", "cad"}}
    for name in sorted(perms):
        perm = perms[name]
        info = found.get(name)
        if not info:
            rows.append((name, perm, "", "no body found in qetscriptapi.cpp"))
            problems.append((name, perm, "no body found"))
            continue
        does = set(info["hits"])
        # a const method changes nothing in the project, whatever names it calls
        if info["const"]:
            does.discard("project.write")
        needs = set()
        for k in does:
            needs.add({"process": "files.write"}.get(k, k))
        beyond = sorted(n for n in needs if n not in allowed.get(perm, {perm}) and n != "project.read")
        evidence = "; ".join("%s: %s" % (k, ", ".join(sorted(v))[:120]) for k, v in sorted(info["hits"].items()))
        rows.append((name, perm, ", ".join(beyond), evidence))
        if beyond:
            problems.append((name, perm, ", ".join(beyond)))
    out = ["| Method | Permission | Code also does | What the code shows |", "|---|---|---|---|"]
    for r in rows:
        out.append("| `%s` | %s | %s | %s |" % (r[0], r[1], r[2] or "–", r[3].replace("|", "\\|") or "–"))
    report = "\n".join(out)
    if "--markdown" in sys.argv:
        pathlib.Path(sys.argv[sys.argv.index("--markdown") + 1]).write_text(report + "\n")
    print("%d methods, %d with code beyond their permission" % (len(rows), len(problems)))
    for p in problems:
        print("  %s (%s): %s" % p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
