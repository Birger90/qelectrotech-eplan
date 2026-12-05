# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The MultiMark article variants of a Weidmüller catalog file
(my_cat*.mca) the user chooses; nothing of it is part of the add-on.

Read: the root multiprint_catalog, in it the cat_item titled "MultiMark",
and below it every element with a material number (materialno), its name
and description, each as attribute or child element.
Port of sources/marking/thmcatalog.cpp.
"""
import xml.etree.ElementTree as ET
from dataclasses import dataclass

from ..i18n import tr


@dataclass
class Variant:
    material_no: str
    name: str = ""
    description: str = ""


def _local(tag):
    return tag.rsplit("}", 1)[-1].lower()


def _text(el):
    return "".join(el.itertext()).strip()


def parse(data):
    """(variants, error)."""
    try:
        root = ET.fromstring(data)
    except ET.ParseError as e:
        if not data.strip():
            return [], tr("The catalog file is empty.")
        line = e.position[0] if getattr(e, "position", None) else 0
        return [], tr("The catalog cannot be read (line %1): %2").replace("%1", str(line)).replace("%2", str(e))
    if _local(root.tag) != "multiprint_catalog":
        return [], tr("Not a Weidmüller catalog: the root element is <%1>, not <multiprint_catalog>.").replace(
            "%1", _local(root.tag) if "}" not in root.tag else root.tag.rsplit("}", 1)[-1])
    variants, seen = [], set()
    state = {"multimark": False}

    def walk(el, parent_inside):
        name = _local(el.tag)
        multimark = name == "cat_item" and el.get("title", "").strip().lower() == "multimark"
        state["multimark"] = state["multimark"] or multimark
        inside = parent_inside or multimark
        frame = {"materialno": "", "name": "", "description": ""}
        if inside:
            for k, v in el.attrib.items():
                k = _local(k)
                if k in frame:
                    frame[k] = v.strip()
        for child in el:
            cname = _local(child.tag)
            if inside and cname in frame:   # a field written as child element
                frame[cname] = _text(child)
                continue
            walk(child, inside)
        if inside and frame["materialno"] and frame["materialno"] not in seen:
            seen.add(frame["materialno"])
            variants.append(Variant(frame["materialno"], frame["name"], frame["description"]))

    walk(root, False)
    if not state["multimark"]:
        return variants, tr('The catalog has no entry "MultiMark".')
    if not variants:
        return variants, tr('The entry "MultiMark" of the catalog lists no material numbers.')
    return variants, ""


def read(path):
    try:
        with open(path, "rb") as f:
            return parse(f.read())
    except OSError as e:
        return [], tr("Cannot open %1: %2").replace("%1", path).replace("%2", e.strerror or str(e))


def title(v):
    return v.material_no if not v.name else "%s – %s" % (v.material_no, v.name)
