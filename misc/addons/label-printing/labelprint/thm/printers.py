# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The THM printers a user has set up: each with its address and the
article variant it is loaded with, and the print profile of that material.
No address is built in: a printer exists only once the user entered it.

Kept in the add-on's settings (key "thm_print") with the keys QElectroTech
up to 1.74.2 used in its own settings group "thm_print", so legacy.py can take
them over unchanged. Port of sources/marking/thmprinters.cpp.
"""
import os
from dataclasses import dataclass, field
from datetime import datetime

from ..i18n import tr
from . import job as thmjob
from .client import LPD, RAWIP


@dataclass
class Printer:
    id: str = ""
    name: str = ""
    model: str = ""
    host: str = ""
    port: int = 9100
    transport: str = RAWIP
    lpd_queue: str = "lp"
    material_no: str = ""
    material_name: str = ""
    loaded_at: str = ""          # ISO date and time, "" unknown
    usual_material_no: str = ""
    usual_material_name: str = ""
    roller: str = ""
    profile: thmjob.Profile = field(default_factory=thmjob.Profile)

    def family(self):
        return thmjob.family_from_model(self.model)


def _bool(v, default):
    if v is None:
        return default
    if isinstance(v, bool):
        return v
    return str(v).strip().lower() in ("true", "1", "yes")


def _num(v, default, kind=float):
    try:
        return kind(v)
    except (TypeError, ValueError):
        return default


def from_dict(d, existing=()):
    """One printer from the keys of QElectroTech's settings array."""
    p = Printer()
    p.id = str(d.get("id", "") or "")
    p.name = str(d.get("name", "") or "")
    p.model = str(d.get("model", "") or "")
    p.host = str(d.get("host", "") or "")
    p.port = _num(d.get("port", 9100), 9100, int)
    p.transport = LPD if str(d.get("transport", "rawip")).lower() == "lpd" else RAWIP
    p.lpd_queue = str(d.get("lpdQueue", "lp") or "")
    p.material_no = str(d.get("materialNo", "") or "")
    p.material_name = str(d.get("materialName", "") or "")
    p.loaded_at = str(d.get("loadedAt", "") or "")
    # printers set up before the usual article existed: what they carry is usual
    p.usual_material_no = str(d.get("usualMaterialNo", p.material_no) or "") if "usualMaterialNo" in d else p.material_no
    p.usual_material_name = str(d.get("usualMaterialName", p.material_name) or "") if "usualMaterialName" in d else p.material_name
    p.roller = str(d.get("roller", "") or "")
    f = p.profile
    f.width = _num(d.get("width", 0.0), 0.0)
    f.height = _num(d.get("height", 0.0), 0.0)
    f.gap = _num(d.get("gap", 0.0), 0.0)
    f.sensor = thmjob.sensor_from_key(str(d.get("sensor", "l1"))) or thmjob.GAP
    f.columns = _num(d.get("columns", 1), 1, int)
    f.column_pitch = _num(d.get("columnPitch", 0.0), 0.0)
    f.margin_left = _num(d.get("marginLeft", 0.5), 0.5)
    f.margin_right = _num(d.get("marginRight", 0.5), 0.5)
    f.offset_x = _num(d.get("offsetX", 0.0), 0.0)
    f.offset_y = _num(d.get("offsetY", 0.0), 0.0)
    f.font = _num(d.get("font", 3), 3, int)
    f.text_size = _num(d.get("textSize", 3.0), 3.0)
    f.baseline = _num(d.get("baseline", 0.0), 0.0)
    f.set_heat = _bool(d.get("setHeat"), False)
    f.speed = _num(d.get("speed", 0), 0, int)
    f.heat = _num(d.get("heat", 0), 0, int)
    f.transfer = _bool(d.get("transfer"), True)
    f.rotate = _bool(d.get("rotate"), False)
    if not p.id:
        p.id = new_id(existing)
    return p


def to_dict(p):
    f = p.profile
    return {"id": p.id, "name": p.name, "model": p.model, "host": p.host, "port": p.port,
            "transport": "lpd" if p.transport == LPD else "rawip", "lpdQueue": p.lpd_queue,
            "materialNo": p.material_no, "materialName": p.material_name, "loadedAt": p.loaded_at,
            "usualMaterialNo": p.usual_material_no, "usualMaterialName": p.usual_material_name,
            "roller": p.roller, "width": f.width, "height": f.height, "gap": f.gap,
            "sensor": thmjob.sensor_key(f.sensor), "columns": f.columns, "columnPitch": f.column_pitch,
            "marginLeft": f.margin_left, "marginRight": f.margin_right, "offsetX": f.offset_x,
            "offsetY": f.offset_y, "font": f.font, "textSize": f.text_size, "baseline": f.baseline,
            "setHeat": f.set_heat, "speed": f.speed, "heat": f.heat, "transfer": f.transfer,
            "rotate": f.rotate}


def load(store):
    """@p store: the dict kept under the add-on setting "thm_print"."""
    out = []
    for d in (store or {}).get("printers", []):
        out.append(from_dict(d, out))
    return out


def save(store, printers):
    store["printers"] = [to_dict(p) for p in printers]
    return store


# -- where the Weidmüller files are looked for --------------------------------

_data_dirs = []


def set_data_dirs(dirs):
    global _data_dirs
    _data_dirs = list(dirs)


def data_dirs():
    """The folder "weidmueller" beside the add-on, then those set
    (the add-on's data folder, beside QElectroTech's company collection)."""
    here = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "weidmueller")
    return [here] + _data_dirs


def _first_existing(files):
    for f in files:
        if f and os.path.exists(f):
            return f.replace("\\", "/")
    return ""


def catalog_file(store):
    """The catalog (my_cat*.mca): the one chosen, else M-Print PRO's,
    else my_cat_DE.mca / my_cat.mca in the data folders; "" if none."""
    chosen = (store or {}).get("catalogFile", "")
    if chosen and os.path.exists(chosen):
        return chosen
    files = []
    program_data = os.environ.get("ProgramData", "")
    if program_data:
        products = program_data + "/weidmueller/M-Print PRO/products/"
        files += [products + "my_cat_DE.mca", products + "my_cat.mca"]
    for d in data_dirs():
        files += [d + "/my_cat_DE.mca", d + "/my_cat.mca"]
    return _first_existing(files) or chosen


def layouts_file(store):
    """The layout file (JSON): the one chosen, else QET_THM_LAYOUTS, else
    mprint-multimark-layouts.json in the data folders; "" if none."""
    chosen = (store or {}).get("layoutsFile", "")
    if chosen and os.path.exists(chosen):
        return chosen
    files = [os.environ.get("QET_THM_LAYOUTS", "")]
    files += [d + "/mprint-multimark-layouts.json" for d in data_dirs()]
    return _first_existing(files) or chosen


# -- rules ---------------------------------------------------------------------

def new_id(existing):
    used = {p.id for p in existing}
    n = 1
    while "thm%d" % n in used:
        n += 1
    return "thm%d" % n


def normalized_material(material_no):
    return material_no.replace(" ", "").strip().upper()


def validate(p, check_profile=True):
    """'' when the printer can take a job, else why not."""
    if not p.id.strip():
        return tr("The printer has no ID.")
    if not p.name.strip():
        return tr("The printer has no name.")
    if not p.host.strip():
        return tr('The printer "%1" has no address.').replace("%1", p.name)
    if not p.port:
        return tr('The printer "%1" has no port.').replace("%1", p.name)
    if not normalized_material(p.material_no):
        return tr('No article variant is set for the printer "%1".').replace("%1", p.name)
    if check_profile:
        e = thmjob.validate(p.profile)
        if e:
            return tr('Print profile of "%1": %2').replace("%1", p.name).replace("%2", e)
    return ""


def confirm_loading(p, material_no, material_name, when=None, usual=False):
    """Material change confirmed by the user."""
    p.material_no = material_no.strip()
    p.material_name = material_name.strip()
    p.loaded_at = (when or datetime.now()).replace(microsecond=0).isoformat()
    if usual:
        p.usual_material_no = p.material_no
        p.usual_material_name = p.material_name


def changed_from_usual(p):
    return bool(normalized_material(p.usual_material_no)) and \
        normalized_material(p.usual_material_no) != normalized_material(p.material_no)


def index_of(printers, ident):
    for i, p in enumerate(printers):
        if p.id.lower() == ident.strip().lower():
            return i
    return -1


NO_PRINTERS, NO_MATERIAL, NO_MATCH, UNIQUE, SEVERAL = range(5)


def choose(printers, material_no):
    """(outcome, matches, message): the printers loaded with the article."""
    want = normalized_material(material_no)
    if not printers:
        return NO_PRINTERS, [], tr('No THM printer is set up. Add one under "Printers...".')
    if not want:
        return NO_MATERIAL, [], tr("Choose the article variant to print on.")
    matches = [i for i, p in enumerate(printers) if normalized_material(p.material_no) == want]
    if not matches:
        return NO_MATCH, [], tr('No printer is loaded with article %1. Load it on a printer and confirm it '
                                'with "Change material...".').replace("%1", material_no.strip())
    if len(matches) == 1:
        return UNIQUE, matches, tr('Printer "%1" is loaded with article %2.').replace(
            "%1", printers[matches[0]].name).replace("%2", material_no.strip())
    return SEVERAL, matches, tr("%1 printers are loaded with article %2: choose one.").replace(
        "%1", str(len(matches))).replace("%2", material_no.strip())
