# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Markers straight to Weidmüller M-Print PRO and its printers (PrintJet
CONNECT for MultiCards, THM MultiMark for labels and continuous material).

M-Print PRO imports a file onto one material from its command line (user
manual 2025-01, p. 223, "Importieren oder Drucken einer Datei"):
    MPrintPRO.exe "file" [-p] -ImportFilter:CSV -MatNo:<material number>
The CSV filter it runs (csvfilter.mis, shipped with M-Print PRO) reads ';'
between fields, '"' around text, Windows text, column 1 the project text
and column 2 the marker text, no header and no quantity column. So every
material gets a file of its own, a line per marker, and the program is
started once per file; -p prints it without showing the window.

Port of sources/marking/mprintpro.cpp.
"""
import os
import subprocess
from dataclasses import dataclass, field

from .i18n import tr
from . import marking

PRINTJET, THM = "printjet", "thm"
WIRE, TERMINAL, STRIP, DEVICE, CABLE = range(5)
SLOTS = (WIRE, TERMINAL, STRIP, DEVICE, CABLE)

# The materials a printer takes per slot, the default first. Weidmüller
# brochures "MultiCard & PrintJet" (3194230000/01/2026) and "MultiMark
# Marking System" (2026-02-25); names as M-Print PRO's product reference.
_TABLE = {
    PRINTJET: {
        TERMINAL: [("1609801044", "DEK 5/5 MC-10 NEUTRAL WS"), ("1609860000", "WS 12/5 MC NEUTRAL")],
        STRIP: [("1876770000", "CC 15/27 MC NEUTRAL WS"), ("1609940000", "ESG 9/20 MC NEUTRAL WS")],
        DEVICE: [("1609940000", "ESG 9/20 MC NEUTRAL WS"), ("1876770000", "CC 15/27 MC NEUTRAL WS")],
        WIRE: [("1918690000", "SF 2/21 NEUTRAL WS V2"), ("1918910000", "SF 3/21 NEUTRAL WS V2"),
               ("1918630000", "SF 1/21 NEUTRAL WS V2")],
        CABLE: [("1852490000", "SFX 9/24 NEUTRAL WS V2"), ("1860120000", "SFX 11/60 MC NEUTRAL WS")],
    },
    THM: {
        TERMINAL: [("2007110000", "DEK 5/5 MM WS"), ("2007190000", "WS 12/5 MM WS")],
        STRIP: [("1753231044", "THM MT 30X 15/6 WS/M")],
        DEVICE: [("1753231044", "THM MT 30X 15/6 WS/M"), ("2005190000", "ESG 9/17 MM WS")],
        WIRE: [("2719090000", "SFM 2/12 1.8-2.5 MM WS"), ("2437870000", "HS-HF 1.6-3.2/25 MM W")],
        CABLE: [("2005320000", "SFX 9/24 MM WS"), ("1774350000", "THM WRITEON 25/76 WS")],
    },
}


@dataclass
class Settings:
    printer: str = PRINTJET
    materials: list = field(default_factory=lambda: [""] * 5)   # per slot; "" the default
    exe: str = ""
    print: bool = False


@dataclass
class Job:
    file: str = ""
    material: str = ""
    material_name: str = ""
    markers: int = 0


def printer_key(printer):
    return THM if printer == THM else PRINTJET


def printer_from_key(key):
    k = key.strip().lower()
    if k.startswith("printjet") or k == "pjc":
        return PRINTJET
    if k.startswith("thm") or k.startswith("multimark"):
        return THM
    return None


def printer_title(printer):
    return tr("THM MultiMark (labels, continuous material)") if printer == THM else tr("PrintJet CONNECT (MultiCard)")


def slot_key(slot):
    return {WIRE: "Draht", TERMINAL: "Klemme", STRIP: "Klemmleiste", CABLE: "Kabel"}.get(slot, "Geraet")


def slot_title(slot):
    return {WIRE: tr("Wires:"), TERMINAL: tr("Terminals:"), STRIP: tr("Terminal strips:"),
            CABLE: tr("Cables:")}.get(slot, tr("Devices:"))


def slot_of(item):
    if item.kind == marking.WIRE:
        return WIRE
    if item.kind == marking.TERMINAL:
        return STRIP if item.strip_marker else TERMINAL
    if item.kind == marking.CABLE:
        return CABLE
    return DEVICE


def catalog(printer, slot):
    return list(_TABLE[printer_key(printer)][slot])


def material_name(number):
    for printer in (PRINTJET, THM):
        for slot in SLOTS:
            for n, name in _TABLE[printer][slot]:
                if n == number:
                    return name
    return ""


def material(settings, slot):
    own = settings.materials[slot].strip()
    if own:
        return own
    lst = _TABLE[printer_key(settings.printer)][slot]
    return lst[0][0] if lst else ""


def materials_by_key(settings):
    return {slot_key(s): material(settings, s) for s in SLOTS}


def load(store):
    """From the add-on setting "mprintpro" (the keys the fork up to 1.74.2 kept
    in its settings group of that name)."""
    store = store or {}
    s = Settings()
    s.printer = printer_from_key(str(store.get("printer", "printjet"))) or PRINTJET
    for i in SLOTS:
        s.materials[i] = str(store.get("material_%s_%s" % (printer_key(s.printer), slot_key(i)), "") or "")
    s.exe = str(store.get("exe", "") or "")
    v = store.get("print", False)
    s.print = v if isinstance(v, bool) else str(v).lower() in ("true", "1")
    return s


def save(store, s):
    store["printer"] = printer_key(s.printer)
    for i in SLOTS:
        store["material_%s_%s" % (printer_key(s.printer), slot_key(i))] = s.materials[i]
    store["exe"] = s.exe
    store["print"] = s.print
    return store


def parse_materials(text, settings):
    """ "Draht=1852490000,Klemme=1609801044": '' when understood, else why not."""
    for pair in [p for p in text.split(",") if p]:
        key = pair.split("=", 1)[0].strip().lower()
        value = pair.split("=", 1)[1].strip() if "=" in pair else ""
        slot = -1
        if key.startswith(("draht", "wire")):
            slot = WIRE
        elif key.startswith(("klemmleiste", "strip")):
            slot = STRIP
        elif key.startswith(("klemme", "terminal")):
            slot = TERMINAL
        elif key.startswith(("ger", "device")):
            slot = DEVICE
        elif key.startswith(("kabel", "cable")):
            slot = CABLE
        if slot < 0 or not value or not value.isdigit():
            return tr('Bad material assignment "%1" (expected e.g. Klemme=1609801044)').replace("%1", pair)
        settings.materials[slot] = value
    return ""


def find_exe(settings):
    """MPrintPRO.exe: the settings' path when it exists, else under the
    Weidmüller folders of the program directories; "" when none."""
    if settings.exe and os.path.isfile(settings.exe):
        return settings.exe
    roots = []
    for var in ("ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"):
        d = os.environ.get(var, "")
        if d and d not in roots:
            roots.append(d)
    for root in roots:
        try:
            makers = sorted(m for m in os.listdir(root)
                            if m.lower().startswith("weidm") and os.path.isdir(os.path.join(root, m)))
        except OSError:
            continue
        for maker in makers:
            for folder, _, files in os.walk(os.path.join(root, maker)):
                for f in files:
                    if f.lower() == "mprintpro.exe":
                        return os.path.normpath(os.path.join(folder, f))
    return ""


def _quote(v):
    return '"' + v.replace('"', '""').replace("\r", " ").replace("\n", " ") + '"'


def _project_text(item):
    """A terminal's strip, else the plant and location it lies in."""
    if item.kind == marking.TERMINAL:
        return item.group
    place = ""
    if item.plant:
        place += ("" if item.plant.startswith("=") else "=") + item.plant
    if item.location:
        place += ("" if item.location.startswith("+") else "+") + item.location
    return place


def job_file(items):
    out = bytearray()
    for item in items:
        for _ in range(item.count):
            out += (_quote(_project_text(item)) + ";" + _quote(item.text)).encode("latin-1", errors="replace") + b"\r\n"
    return bytes(out)


def _safe_name(s):
    return "".join("_" if c in '\\/:*?"<>| ' else c for c in s)


def write_jobs(items, settings, folder, base):
    """(jobs, error): one CSV per material, grouped in the order the
    materials first appear."""
    order, by_material = [], {}
    for item in items:
        m = material(settings, slot_of(item))
        if not m:
            continue
        if m not in by_material:
            order.append(m)
            by_material[m] = []
        by_material[m].append(item)
    try:
        os.makedirs(folder, exist_ok=True)
    except OSError:
        return [], tr("Cannot create the folder %1").replace("%1", folder)
    jobs = []
    for m in order:
        lst = by_material[m]
        kinds = "+".join(slot_key(s) for s in SLOTS if material(settings, s) == m)
        path = os.path.normpath(os.path.join(folder, _safe_name("%s_%s_%s.csv" % (base, kinds, m))))
        data = job_file(lst)
        try:
            tmp = path + ".part"
            with open(tmp, "wb") as f:
                f.write(data)
            os.replace(tmp, path)
        except OSError as e:
            return [], str(e)
        jobs.append(Job(path, m, material_name(m), sum(i.count for i in lst)))
    return jobs, ""


def arguments(job, print_):
    args = [job.file]
    if print_:
        args.append("-p")
    return args + ["-ImportFilter:CSV", "-MatNo:" + job.material]


def open_jobs(jobs, settings):
    """Start M-Print PRO once per job: '' or why not."""
    exe = find_exe(settings)
    if not exe:
        return tr("M-Print PRO was not found. Choose MPrintPRO.exe in the export dialog.")
    for job in jobs:
        try:
            subprocess.Popen([exe] + arguments(job, settings.print), close_fds=True,
                             creationflags=getattr(subprocess, "DETACHED_PROCESS", 0))
        except OSError:
            return tr("M-Print PRO could not be started: %1").replace("%1", exe)
    return ""
