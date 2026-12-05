# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Marking export: the wire, terminal, device and cable markers of the
project, and the files for the marking software of the terminal makers
(Phoenix Contact MARKING system / PROJECT complete, Weidmüller M-Print PRO,
WAGO Smart Script) or a neutral CSV.

Everything is read through the add-on API's read-only query() from the
public views of the project database (qet_wires, qet_terminals,
qet_device_list, qet_cables), the rows the wiring list, the terminal strip
list and the cable list show, so the markers say what the drawing says.

None of the three makers publishes a fixed column layout: each import
assigns the columns once by hand and keeps that assignment (sources in
docs/marking.md of this add-on). Every format is a CSV with a header line,
cut to what that import is documented to do.

Port of sources/marking/markingexport.cpp (QElectroTech fork, up to 1.74.2). The
"label list" format is not here: QElectroTech has it itself (Project >
Export labels for printing..., --export-labels).
"""
from dataclasses import dataclass, replace

from .i18n import tr
from .thm.job import qt_trimmed

WIRE, TERMINAL, DEVICE, CABLE = 1, 2, 4, 8
ALL_KINDS = 15
NEUTRAL, PHOENIX, WEIDMUELLER, WAGO = "neutral", "phoenix", "weidmueller", "wago"
FORMATS = (NEUTRAL, PHOENIX, WEIDMUELLER, WAGO)


@dataclass
class Options:
    kinds: int = ALL_KINDS
    folio_from: int = 0       # by number, counted from 1; 0 leaves that end open
    folio_to: int = 0
    plant: str = ""           # only what lies in this plant (=) / location (+)
    location: str = ""
    full_designation: bool = True
    both_ends: bool = True
    format: str = NEUTRAL
    materials: dict = None    # Weidmüller: material number per kind key


@dataclass
class Item:
    kind: int = DEVICE
    text: str = ""
    target: str = ""
    group: str = ""
    plant: str = ""
    location: str = ""
    folio: str = ""
    folio_number: int = 0
    manufacturer: str = ""
    article: str = ""
    count: int = 1
    strip_marker: bool = False


def _unsigned(value, sign):
    return value[1:] if value.startswith(sign) else value


def _short(label):
    if not label:
        return ""
    return label if label.startswith("-") else "-" + label


def _wire_end(device, terminal):
    if not device:
        return terminal
    return device if not terminal else device + ":" + terminal


def _folio_wanted(o, n):
    if o.folio_from > 0 and n < o.folio_from:
        return False
    if o.folio_to > 0 and n > o.folio_to:
        return False
    return True


def _place_wanted(o, plant, location):
    want_plant = _unsigned(qt_trimmed(o.plant), "=")
    want_location = _unsigned(qt_trimmed(o.location), "+")
    if want_plant and _unsigned(plant, "=").lower() != want_plant.lower():
        return False
    if want_location and _unsigned(location, "+").lower() != want_location.lower():
        return False
    return True


def _terminal_number(label, strip):
    if strip:
        bare = _unsigned(strip, "-")
        for prefix in (bare + ":", "-" + bare + ":", bare + "."):
            if label.lower().startswith(prefix.lower()) and len(label) > len(prefix):
                return label[len(prefix):]
    return _unsigned(label, "-")


def _s(v):
    """QVariant::toString() of a value from query(): NULL is ""."""
    if v is None:
        return ""
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float) and v.is_integer():
        return str(int(v))
    return str(v)


def _i(v):
    try:
        return int(v)
    except (TypeError, ValueError):
        try:
            return int(float(v))
        except (TypeError, ValueError):
            return 0


class QueryError(Exception):
    pass


def _rows(api, sql):
    rows = api.query(sql)
    if not rows:
        err = api.queryError() if hasattr(api, "queryError") else ""
        if err:
            raise QueryError(err)
    return rows or []


def collect(api, o):
    """The markers of the project. Raises QueryError when a query fails."""
    items = []
    if o.kinds & WIRE:
        for r in _rows(api, (
                "SELECT w.wire_number AS n, w.folio_number AS fn, w.folio AS f, "
                "w.from_structure_id AS fs, w.from_device AS fd, w.from_terminal AS ft, "
                "w.to_structure_id AS ts, w.to_device AS td, w.to_terminal AS tt, "
                "COALESCE(f.plant, '') AS plant, COALESCE(f.location, '') AS location "
                "FROM qet_wires w LEFT JOIN qet_folios f ON f.folio_number = w.folio_number "
                "WHERE COALESCE(TRIM(w.wire_number), '') <> '' "
                "ORDER BY w.folio_number, w.wire_number, w.from_structure_id")):
            n = _i(r.get("fn"))
            plant, location = _s(r.get("plant")), _s(r.get("location"))
            if not _folio_wanted(o, n) or not _place_wanted(o, plant, location):
                continue
            frm = _wire_end(_s(r.get("fs")) if o.full_designation else _short(_s(r.get("fd"))), _s(r.get("ft")))
            to = _wire_end(_s(r.get("ts")) if o.full_designation else _short(_s(r.get("td"))), _s(r.get("tt")))
            item = Item(kind=WIRE, text=qt_trimmed(_s(r.get("n"))), folio_number=n, folio=_s(r.get("f")),
                        plant=plant, location=location, group=frm, target=to)
            items.append(item)
            if o.both_ends:
                items.append(replace(item, group=to, target=frm))
    if o.kinds & TERMINAL:
        strip_uuid, seen = None, set()
        for r in _rows(api, (
                "SELECT t.strip_id AS sid, t.plant AS plant, t.location AS location, t.strip AS strip, "
                "t.position AS pos, t.label AS label, t.folio_number AS fn, t.folio AS f, "
                "COALESCE(d.manufacturer, '') AS man, COALESCE(d.article, '') AS art, t.strip_uuid AS su "
                "FROM qet_terminals t LEFT JOIN qet_devices d ON d.device_uuid = t.element_uuid "
                "ORDER BY t.strip_id, t.strip_uuid, t.position, t.level")):
            plant, location = _s(r.get("plant")), _s(r.get("location"))
            n = _i(r.get("fn"))
            label = _s(r.get("label"))
            if not label or not _place_wanted(o, plant, location) or not _folio_wanted(o, n):
                continue
            strip = _s(r.get("strip"))
            group = _s(r.get("sid")) if o.full_designation else _short(strip)
            item = Item(kind=TERMINAL, group=group, plant=plant, location=location, folio_number=n,
                        folio=_s(r.get("f")))
            if _s(r.get("su")) != strip_uuid:
                strip_uuid = _s(r.get("su"))
                items.append(replace(item, text=group, strip_marker=True))
            item.text = _terminal_number(label, strip)
            key = "%s|%s|%s" % (strip_uuid, _s(r.get("pos")), item.text)
            if key in seen:
                continue
            seen.add(key)
            item.manufacturer = _s(r.get("man"))
            item.article = _s(r.get("art"))
            items.append(item)
    if o.kinds & DEVICE:
        for r in _rows(api, (
                "SELECT l.structure_id AS sid, l.plant AS plant, l.location AS location, l.label AS label, "
                "l.folio_number AS fn, l.folio AS f, COALESCE(l.articles, '') AS art, "
                "COALESCE(NULLIF(l.description, ''), l.designation, '') AS des, "
                "COALESCE(d.manufacturer, '') AS man "
                "FROM qet_device_list l LEFT JOIN qet_devices d ON d.device_uuid = l.head_uuid "
                "WHERE COALESCE(d.kind, '') <> 'terminal' "
                "ORDER BY l.folio_number, l.position, l.structure_id")):
            plant, location = _s(r.get("plant")), _s(r.get("location"))
            n = _i(r.get("fn"))
            if not _folio_wanted(o, n) or not _place_wanted(o, plant, location):
                continue
            text = _s(r.get("sid")) if o.full_designation else _short(_s(r.get("label")))
            if not text:
                continue
            items.append(Item(kind=DEVICE, text=text, plant=plant, location=location, folio_number=n,
                              folio=_s(r.get("f")), article=_s(r.get("art")), target=_s(r.get("des")),
                              manufacturer=_s(r.get("man"))))
    if o.kinds & CABLE:
        for r in _rows(api, (
                "SELECT structure_id AS sid, plant, location, designation AS des, COALESCE(type, '') AS type, "
                "folio_number AS fn, folio AS f FROM qet_cables "
                "WHERE COALESCE(designation, '') <> '' ORDER BY folio_number, structure_id")):
            plant, location = _s(r.get("plant")), _s(r.get("location"))
            n = _i(r.get("fn"))
            if not _folio_wanted(o, n) or not _place_wanted(o, plant, location):
                continue
            items.append(Item(kind=CABLE, text=_s(r.get("sid")) if o.full_designation else _short(_s(r.get("des"))),
                              target=_s(r.get("type")), plant=plant, location=location, folio_number=n,
                              folio=_s(r.get("f")), count=2 if o.both_ends else 1))
    for item in items:  # a folio whose title block names it nothing goes by its number
        if not item.folio and item.folio_number > 0:
            item.folio = str(item.folio_number)
    return items


def kind_key(item):
    if item.kind == WIRE:
        return "Draht"
    if item.kind == TERMINAL:
        return "Klemmleiste" if item.strip_marker else "Klemme"
    if item.kind == CABLE:
        return "Kabel"
    return "Geraet"


def material_reference(item):
    """A terminal's marker fits its terminal: its part number is what the
    import assigns the marker material from; else the kind key."""
    if item.kind == TERMINAL and not item.strip_marker and item.article:
        return item.article
    return kind_key(item)


def _record(values, latin1):
    quoted = []
    for v in values:
        v = v.replace('"', '""').replace("\r", " ").replace("\n", " ")
        quoted.append('"' + v + '"')
    line = ";".join(quoted)
    # QString::toLatin1(): a character outside Latin-1 becomes '?'
    data = line.encode("latin-1", errors="replace") if latin1 else line.encode("utf-8")
    return data + b"\r\n"


BOM = b"\xef\xbb\xbf"


def write(items, fmt, materials=None):
    """(bytes, number of markers)."""
    materials = materials or {}
    out = bytearray()
    count = 0
    if fmt == NEUTRAL:
        out += BOM + _record(["Art", "Beschriftung", "Ziel", "Gruppe", "Anlage", "Ort", "Blatt", "Blattnummer",
                              "Hersteller", "Artikel", "Referenz", "Anzahl"], False)
        for i in items:
            out += _record([kind_key(i), i.text, i.target, i.group, i.plant, i.location, i.folio,
                            str(i.folio_number), i.manufacturer, i.article, material_reference(i),
                            str(i.count)], False)
            count += i.count
    elif fmt == PHOENIX:
        # marking text first; Material is what "Material mapping" assigns from;
        # no quantity column is documented, so a marker wanted twice is a line twice
        out += BOM + _record(["Beschriftung", "Material", "Art", "Gruppe", "Ziel", "Blatt", "Anlage", "Ort",
                              "Hersteller", "Artikel"], False)
        for i in items:
            for _ in range(i.count):
                out += _record([i.text, material_reference(i), kind_key(i), i.group, i.target, i.folio,
                                i.plant, i.location, i.manufacturer, i.article], False)
                count += 1
    elif fmt == WEIDMUELLER:
        # M-Print PRO "VK Text Format": a reference column naming the material,
        # a quantity column; Windows text (ANSI)
        out += _record(["Referenz", "Anzahl", "Beschriftung", "Ziel", "Gruppe", "Art", "Blatt", "Anlage", "Ort",
                        "Artikel"], True)
        for i in items:
            reference = materials.get(kind_key(i)) or material_reference(i)
            out += _record([reference, str(i.count), i.text, i.target, i.group, kind_key(i), i.folio, i.plant,
                            i.location, i.article], True)
            count += i.count
    elif fmt == WAGO:
        # Smart Script: no material column documented, one line per marker
        out += BOM + _record(["Beschriftung", "Art", "Gruppe", "Ziel", "Blatt", "Anlage", "Ort", "Artikel"], False)
        for i in items:
            for _ in range(i.count):
                out += _record([i.text, kind_key(i), i.group, i.target, i.folio, i.plant, i.location,
                                i.article], False)
                count += 1
    else:
        raise ValueError("unknown format %r" % fmt)
    return bytes(out), count


def format_from_key(key):
    k = key.strip().lower()
    if k in ("neutral", "csv"):
        return NEUTRAL
    if k.startswith("phoenix") or k in ("pxc", "marking-system"):
        return PHOENIX
    if k.startswith("weidm") or k in ("m-print", "mprint"):
        return WEIDMUELLER
    if k.startswith("wago") or k == "smartscript":
        return WAGO
    return None


def format_title(fmt):
    return {PHOENIX: tr("Phoenix Contact MARKING system / PROJECT complete"),
            WEIDMUELLER: tr("Weidmüller M-Print PRO"), WAGO: tr("WAGO Smart Script")}.get(
        fmt, tr("Neutral CSV (all columns)"))


def kinds_from_keys(keys):
    """Comma separated: wires, terminals, devices, cables (or the German
    Draht, Klemme, Gerät, Kabel; "all"); None when a key is unknown."""
    k = 0
    for key in [x for x in keys.split(",") if x]:
        key = key.strip().lower()
        if key in ("all", "alle"):
            k |= ALL_KINDS
        elif key.startswith(("wire", "draht", "dräht")):
            k |= WIRE
        elif key.startswith(("terminal", "klemm")):
            k |= TERMINAL
        elif key.startswith(("device", "ger")):
            k |= DEVICE
        elif key.startswith(("cable", "kabel")):
            k |= CABLE
        else:
            return None
    return k or None


def kind_title(kind):
    return {WIRE: tr("Wire markers"), TERMINAL: tr("Terminal markers"), CABLE: tr("Cable markers")}.get(
        kind, tr("Device markers"))
