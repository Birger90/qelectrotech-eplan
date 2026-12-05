# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Takes over what the QElectroTech fork (up to 1.74.2) kept in its own settings
for the label printing that is now this add-on: the THM printers, the
catalog and layout files chosen, the last choices of the dialogs and the
M-Print PRO materials. Read once, when the add-on has no settings yet;
QElectroTech's settings are only read, never changed.

Where QElectroTech keeps its settings (QSettings, organisation and
application "QElectroTech"):
  QET_SETTINGS_DIR set:  <dir>/QElectroTech/QElectroTech.ini (every system)
  Linux and BSD:         ~/.config/QElectroTech/QElectroTech.conf
  Windows:               registry HKEY_CURRENT_USER\\Software\\QElectroTech\\QElectroTech
  macOS:                 not read (a binary property list; take the printers over by hand)
"""
import os
import sys

GROUPS = ("thm_print", "thm_print_dialog", "thm_material_dialog", "marking_export", "mprintpro")


def _unquote(value):
    """A value as QSettings writes it into an INI file."""
    v = value.strip()
    if len(v) >= 2 and v[0] == '"' and v[-1] == '"':
        out, i = [], 1
        while i < len(v) - 1:
            c = v[i]
            if c == "\\" and i + 1 < len(v) - 1:
                n = v[i + 1]
                out.append({"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"', "0": "\0"}.get(n, n))
                i += 2
                continue
            out.append(c)
            i += 1
        v = "".join(out)
    if v.startswith("@Invalid()"):
        return ""
    return v


def parse_ini(text):
    """{group: {key: value}} of a QSettings INI file; keys keep their
    backslashes ("printers\\1\\id")."""
    groups, group = {}, "General"
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        if line.startswith("[") and line.endswith("]"):
            group = line[1:-1]
            continue
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        groups.setdefault(group, {})[key.strip().replace("%20", " ")] = _unquote(value)
    return groups


def _arrays(values):
    """QSettings arrays ("printers\\size", "printers\\1\\id") as lists."""
    out, plain = {}, {}
    for key, value in values.items():
        parts = key.split("\\")
        if len(parts) == 3 and parts[1].isdigit():
            out.setdefault(parts[0], {}).setdefault(int(parts[1]), {})[parts[2]] = value
        elif len(parts) == 2 and parts[1] == "size":
            out.setdefault(parts[0], {})
        else:
            plain[key] = value
    for name, rows in out.items():
        plain[name] = [rows[i] for i in sorted(rows)]
    return plain


def _ini_path():
    folder = os.environ.get("QET_SETTINGS_DIR", "")
    if folder:
        return os.path.join(folder, "QElectroTech", "QElectroTech.ini")
    if sys.platform.startswith("win") or sys.platform == "darwin":
        return ""
    base = os.environ.get("XDG_CONFIG_HOME", "") or os.path.join(os.path.expanduser("~"), ".config")
    return os.path.join(base, "QElectroTech", "QElectroTech.conf")


def _registry_group(group):
    import winreg   # noqa: only on Windows
    values = {}

    def walk(key, prefix):
        i = 0
        while True:
            try:
                name, value, _ = winreg.EnumValue(key, i)
            except OSError:
                break
            values[prefix + name] = str(value)
            i += 1
        i = 0
        while True:
            try:
                sub = winreg.EnumKey(key, i)
            except OSError:
                break
            with winreg.OpenKey(key, sub) as k:
                walk(k, prefix + sub + "\\")
            i += 1
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Software\\QElectroTech\\QElectroTech\\" + group) as key:
            walk(key, "")
    except OSError:
        return {}
    return values


def read():
    """(groups, source): QElectroTech's settings of the label printing,
    {} when none is found."""
    path = _ini_path()
    raw = {}
    source = ""
    if path and os.path.isfile(path):
        with open(path, encoding="utf-8", errors="replace") as f:
            ini = parse_ini(f.read())
        raw = {g: ini.get(g, {}) for g in GROUPS if ini.get(g)}
        source = path
    elif sys.platform.startswith("win"):
        raw = {g: _registry_group(g) for g in GROUPS}
        raw = {g: v for g, v in raw.items() if v}
        source = "HKEY_CURRENT_USER\\Software\\QElectroTech\\QElectroTech"
    return {g: _arrays(v) for g, v in raw.items()}, source


def take_over(store):
    """Copy QElectroTech's settings into @p store when it has none yet.
    Returns a sentence for the user, or "" when nothing was done."""
    if store.exists():
        return ""
    groups, source = read()
    if not groups:
        store.put("legacy", {"checked": True})
        return ""
    for group, values in groups.items():
        store.put(group, values)
    store.put("legacy", {"checked": True, "from": source})
    printers = len(groups.get("thm_print", {}).get("printers", []))
    return "Settings of QElectroTech's former label printing taken over (%d THM printer(s)) from %s." % (
        printers, source)
