# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Labels: what is printed (from the project), how it looks (a template),
where each label sits on a sheet. No Qt here, so it is tested on its own.

Everything about the project comes through the public add-on API: the
read-only ``query`` (labelprint.marking reads the project database views)
and, for "only the selection", ``elementLabel``.
"""
import csv
import dataclasses
import io
import json
import os
import re

KINDS = ("device", "terminal", "strip", "wire", "cable")


@dataclasses.dataclass
class Label:
    kind: str
    text: str
    target: str = ""
    group: str = ""
    plant: str = ""
    location: str = ""
    folio: int = 0
    folio_number: str = ""
    manufacturer: str = ""
    article: str = ""
    count: int = 1

    def fields(self):
        d = dataclasses.asdict(self)
        d["folioNumber"] = self.folio_number
        return d


def collect(api, kinds="all", full_designation=False, both_ends=False):
    """The labels of the project, collected as the marking export does
    (labelprint.marking, through the API's read-only query)."""
    from . import marking
    flags = marking.kinds_from_keys(kinds) if isinstance(kinds, str) else kinds
    o = marking.Options(kinds=flags or marking.ALL_KINDS, full_designation=full_designation, both_ends=both_ends)
    names = {marking.WIRE: "wire", marking.CABLE: "cable", marking.DEVICE: "device"}
    out = []
    for i in marking.collect(api, o):
        kind = ("strip" if i.strip_marker else "terminal") if i.kind == marking.TERMINAL else names[i.kind]
        out.append(Label(kind=kind, text=i.text, target=i.target, group=i.group, plant=i.plant,
                         location=i.location, folio=i.folio_number, folio_number=i.folio,
                         manufacturer=i.manufacturer, article=i.article, count=max(1, i.count)))
    return out


def selection_tags(api, context):
    """Device tags of the elements selected in the drawing (from the command's context)."""
    folio = context.get("folio")
    tags = set()
    if folio is None:
        return tags
    for uuid in context.get("selection", []):
        label = api.elementLabel(int(folio), uuid)
        if label:
            tags.add(label)
    return tags


@dataclasses.dataclass
class Filter:
    kinds: tuple = KINDS
    text: str = ""            # part of the text, or /regex/
    plant: str = ""
    location: str = ""
    only: tuple = ()          # these texts only (a selection), empty: all
    folio_from: int = 0
    folio_to: int = 0         # 0: no limit

    def matches(self, label):
        if label.kind not in self.kinds:
            return False
        if self.only and label.text not in self.only and label.group not in self.only:
            return False
        if self.plant and label.plant != self.plant:
            return False
        if self.location and label.location != self.location:
            return False
        if self.folio_from and label.folio < self.folio_from:
            return False
        if self.folio_to and label.folio > self.folio_to:
            return False
        if self.text:
            t = self.text
            if len(t) > 2 and t.startswith("/") and t.endswith("/"):
                try:
                    return re.search(t[1:-1], label.text) is not None
                except re.error:
                    return False
            return t.lower() in label.text.lower()
        return True


def apply(labels, flt, copies=True):
    out = []
    for lab in labels:
        if flt.matches(lab):
            out += [lab] * (lab.count if copies else 1)
    return out


@dataclasses.dataclass
class Template:
    """How one label looks and how labels fill a sheet. Lengths in mm."""
    name: str = "Default 25 x 9"
    width: float = 25.0
    height: float = 9.0
    lines: str = "{text}"                 # one line per line; {text} {group} {target} {plant} {location} {folioNumber} {article}
    font: str = "DejaVu Sans"
    font_size: float = 8.0               # pt
    bold: bool = False
    align: str = "center"                 # left, center, right
    valign: str = "middle"                # top, middle, bottom
    rotation: int = 0                     # 0, 90, 180, 270
    code: str = "none"                    # none, qr, code128
    code_data: str = "{text}"
    code_size: float = 7.0                # mm: QR side, or bar height
    code_position: str = "left"           # left, right, top, bottom
    border: bool = True
    padding: float = 0.8
    sheet_width: float = 210.0
    sheet_height: float = 297.0
    margin_left: float = 10.0
    margin_top: float = 10.0
    gap_x: float = 2.0
    gap_y: float = 2.0

    def text_lines(self, label):
        f = label.fields()
        out = []
        for line in self.lines.split("\n"):
            try:
                out.append(line.format(**f))
            except (KeyError, IndexError, ValueError):
                out.append(line)
        return out

    def code_text(self, label):
        try:
            return self.code_data.format(**label.fields())
        except (KeyError, IndexError, ValueError):
            return label.text

    def columns(self):
        usable = self.sheet_width - 2 * self.margin_left + self.gap_x
        return max(1, int(usable // (self.width + self.gap_x)))

    def rows(self):
        usable = self.sheet_height - 2 * self.margin_top + self.gap_y
        return max(1, int(usable // (self.height + self.gap_y)))

    def per_sheet(self):
        return self.columns() * self.rows()

    def position(self, index):
        """(sheet, x, y) of label ``index``, top-left corner in mm."""
        per = self.per_sheet()
        sheet, i = divmod(index, per)
        row, col = divmod(i, self.columns())
        return sheet, self.margin_left + col * (self.width + self.gap_x), self.margin_top + row * (self.height + self.gap_y)

    def validate(self):
        errors = []
        if self.width <= 0 or self.height <= 0:
            errors.append("the label must be wider and higher than 0 mm")
        if self.width + 2 * self.margin_left > self.sheet_width + 1e-6 or self.height + 2 * self.margin_top > self.sheet_height + 1e-6:
            errors.append("one label does not fit on the sheet with these margins")
        if self.rotation not in (0, 90, 180, 270):
            errors.append("rotation must be 0, 90, 180 or 270")
        if self.code not in ("none", "qr", "code128"):
            errors.append("code must be none, qr or code128")
        if self.font_size <= 0:
            errors.append("the font size must be above 0")
        return errors


def load_templates(folder):
    path = os.path.join(folder, "templates.json")
    if not os.path.exists(path):
        return [Template()]
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    names = {fl.name for fl in dataclasses.fields(Template)}
    out = [Template(**{k: v for k, v in t.items() if k in names}) for t in data]
    return out or [Template()]


def save_templates(folder, templates):
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "templates.json")
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump([dataclasses.asdict(t) for t in templates], f, indent=1, ensure_ascii=False)
    os.replace(tmp, path)
    return path


def to_csv(labels, template=None, delimiter=";"):
    """CSV: one row per label (copies repeated), the printed lines and the code content."""
    buf = io.StringIO()
    w = csv.writer(buf, delimiter=delimiter, lineterminator="\r\n")
    w.writerow(["kind", "text", "line1", "line2", "line3", "code", "group", "target", "plant",
                "location", "folio", "manufacturer", "article"])
    for lab in labels:
        lines = (template.text_lines(lab) if template else [lab.text]) + ["", "", ""]
        code = template.code_text(lab) if template and template.code != "none" else ""
        w.writerow([lab.kind, lab.text, lines[0], lines[1], lines[2], code, lab.group, lab.target,
                    lab.plant, lab.location, lab.folio_number or lab.folio, lab.manufacturer, lab.article])
    return buf.getvalue()
