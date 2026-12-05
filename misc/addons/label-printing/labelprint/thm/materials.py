# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The materials to choose from, as M-Print PRO lists them: one row per
article variant with category, size, colour and sides, filtered by these.
Built from the layout file (sizes, refusals) and the catalog file (colour
from its description). Port of sources/marking/thmmaterials.cpp.
"""
import re
from dataclasses import dataclass, field

from . import job as thmjob
from .printers import normalized_material

_CODES = {"WS": "Weiß", "W": "Weiß", "IW": "Weiß", "GE": "Gelb", "Y": "Gelb", "RT": "Rot", "R": "Rot",
          "BL": "Blau", "B": "Blau", "GN": "Grün", "G": "Grün", "GR": "Grau", "SW": "Schwarz",
          "SI": "Silber", "OR": "Orange", "TU": "Türkis", "TR": "Transparent", "VI": "Violett",
          "BR": "Braun"}
_WORD = r"(?:Länge|Breite|Höhe|Length|Width|Height)"
_SIZE = re.compile(_WORD + r"\s*[x×]\s*" + _WORD + r":\s*(\d+(?:[.,]\d+)?)\s*[x×]\s*(\d+(?:[.,]\d+)?)\s*mm",
                   re.IGNORECASE)
_FARBE = re.compile(r"Farbe:\s*([^,;]+?)(?=Farbe:|,|;|$)", re.IGNORECASE)


@dataclass
class Entry:
    article: str = ""
    key: str = ""
    name: str = ""
    category: str = ""
    width: float = 0
    height: float = 0
    colour: str = ""
    two_sided: bool = False
    columns: int = 0
    refusal: str = ""
    has_layout: bool = False
    loaded_on: list = field(default_factory=list)

    def size_text(self):
        if self.width <= 0 or self.height <= 0:
            return ""
        return "%s × %s mm" % (thmjob.number(self.width), thmjob.number(self.height))


@dataclass
class Filter:
    text: str = ""
    category: str = ""
    colour: str = ""
    size: str = ""
    sides: int = 0
    printable_only: bool = True
    loaded_only: bool = False


def _size_of(description):
    m = _SIZE.search(description or "")
    if not m:
        return None
    return float(m.group(1).replace(",", ".")), float(m.group(2).replace(",", "."))


def _two_sided(name, layout):
    return name.upper().endswith("-DS") or layout.lower().endswith("_ds.mcf")


def _loaded_on(printers, article):
    return [p.name for p in printers
            if article and normalized_material(p.material_no) == normalized_material(article)]


def colour_of(name, description=""):
    """ "Farbe: Gelb" of a catalog description, else the colour code at the
    end of the name (WS, GE, RT, BL, ...)."""
    m = _FARBE.search(description or "")
    if m:
        c = m.group(1).strip()
        if c.lower() == "yellow":
            c = "Gelb"
        if c:
            return c[:1].upper() + c[1:]
    code = name.split(" ")[-1].upper() if name else ""
    code = re.sub(r"-DS$", "", code)
    code = re.sub(r"\d+(?:[.,]\d+)?M$", "", code)
    parts = []
    for part in [x for x in code.split("/") if x]:
        c = _CODES.get(part.upper(), "")
        if not c:
            return ""
        parts.append(c)
    return "/".join(parts)


def entries(layouts, catalog, printers):
    """One entry per layout variant, then the catalog's articles without
    layout; sorted by name, then article."""
    by_number = {}
    for c in catalog:
        by_number[normalized_material(c.material_no)] = c
    out, with_layout = [], set()
    for v in layouts:
        c = by_number.get(normalized_material(v.article))
        e = Entry(article=v.article, key=v.key(), name=v.name, category=v.category,
                  width=v.marker_width, height=v.marker_height)
        if (e.width <= 0 or e.height <= 0) and c:
            s = _size_of(c.description)
            if s:
                e.width, e.height = s
        e.colour = colour_of(v.name, c.description if c else "")
        e.two_sided = _two_sided(v.name, v.layout)
        e.columns = v.columns
        e.refusal = v.refusal
        e.has_layout = True
        e.loaded_on = _loaded_on(printers, v.article)
        with_layout.add(normalized_material(v.article))
        out.append(e)
    for c in catalog:
        if normalized_material(c.material_no) in with_layout:
            continue
        e = Entry(article=c.material_no, name=c.name)
        s = _size_of(c.description)
        if s:
            e.width, e.height = s
        e.colour = colour_of(c.name, c.description)
        e.two_sided = _two_sided(c.name, "")
        e.loaded_on = _loaded_on(printers, c.material_no)
        out.append(e)
    out.sort(key=lambda e: (e.name.casefold(), e.article))
    return out


def matches(e, f):
    if f.printable_only and e.refusal:
        return False
    if f.loaded_only and not e.loaded_on:
        return False
    if f.category and e.category != f.category:
        return False
    if f.colour and e.colour.lower() != f.colour.lower():
        return False
    if f.size and e.size_text() != f.size:
        return False
    if f.sides == 1 and e.two_sided:
        return False
    if f.sides == 2 and not e.two_sided:
        return False
    for word in f.text.strip().split():
        if word.lower() not in e.name.lower() and word not in e.article:
            return False
    return True


def _distinct(entries_, value):
    seen, out = set(), []
    for e in entries_:
        v = value(e)
        if v and v not in seen:
            seen.add(v)
            out.append(v)
    return sorted(out, key=str.casefold)


def categories(entries_):
    return _distinct(entries_, lambda e: e.category)


def colours(entries_):
    return _distinct(entries_, lambda e: e.colour)


def sizes(entries_):
    def num(s, i):
        try:
            return float(s.split(" ")[i])
        except (ValueError, IndexError):
            return 0.0
    return sorted(_distinct(entries_, lambda e: e.size_text()), key=lambda s: (num(s, 0), num(s, 2)))
