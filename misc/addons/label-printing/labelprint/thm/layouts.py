# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The print layouts of the maker's article variants, read from a layout
file (JSON) the user chooses; nothing of it is part of the add-on, and it
decrypts nothing.

"layouts" (by layout file name) with the page size, the markers on it and
their text field, lengths in micrometres; "variants" (article, name,
layout, printer_parameters_raw). From a variant and a device family comes
a job.Profile the way the maker's software writes its THM jobs (compared
with its own .prn output). What cannot be printed that way is refused
with a reason. Port of sources/marking/thmlayouts.cpp.
"""
import json
import math
from dataclasses import dataclass

from ..i18n import tr
from . import job as thmjob


@dataclass
class Variant:
    article: str = ""
    name: str = ""
    category: str = ""
    layout: str = ""
    ribbon: str = ""
    support_plate: str = ""
    page_width: float = 0
    page_height: float = 0
    pitched_strip: bool = False
    columns: int = 0
    first_x: float = 0
    column_pitch: float = 0
    marker_y: float = 0
    marker_width: float = 0
    marker_height: float = 0
    field_x0: float = 0
    field_y0: float = 0
    field_x1: float = 0
    field_y1: float = 0
    orientation: int = 0
    font_points: float = 0
    sensor: str = ""
    print_mode: str = ""
    position_y: float = 0
    speed_multimark: int = 0
    speed_plus: int = 0
    darkness: int = 0
    rotate: bool = False
    refusal: str = ""

    def key(self):
        return self.article + "/" + self.layout


def _num(v, fallback=0.0):
    """A value the maker's file keeps as text or number."""
    if isinstance(v, bool):
        return fallback
    if isinstance(v, (int, float)):
        return float(v)
    if isinstance(v, str):
        s = v.strip()
        if not s or "_" in s:
            return fallback
        try:
            return float(s)
        except ValueError:
            return fallback
    return fallback


def _round(x):
    """std::round: halves away from zero."""
    return math.floor(x + 0.5) if x >= 0 else -math.floor(-x + 0.5)


def _mm(um):
    return _round(um) / 1000.0


def _obj(v):
    return v if isinstance(v, dict) else {}


def _str(v):
    return v if isinstance(v, str) else ""


def _prop(properties, name):
    return _num(_obj(_obj(properties).get(name)).get("value"))


def _mentions(v, word):
    if isinstance(v, (dict, list)):
        text = json.dumps(v, ensure_ascii=False, separators=(",", ":"))
    else:
        text = _str(v)
    return word in text


def _read_layout(l, v):
    page = _obj(l.get("page"))
    v.page_width = _mm(_num(page.get("width_um")))
    v.page_height = _mm(_num(page.get("height_um")))
    pitched = l.get("pitched_strip")
    v.pitched_strip = pitched if isinstance(pitched, bool) else _str(pitched) == "true"
    v.support_plate = _str(l.get("support_plate"))
    if _mentions(l.get("layout_rules_raw"), "multi_rows") or _mentions(l.get("page_rules_raw"), "multi_rows"):
        v.refusal = tr("Continuous material with layout rules (multi_rows) is not printed yet.")
        return
    markers = []
    for m in l.get("markers") if isinstance(l.get("markers"), list) else []:
        o = _obj(m)
        markers.append((_mm(_num(o.get("x_um"))), _mm(_num(o.get("y_um"))),
                        _mm(_num(o.get("width_um"))), _mm(_num(o.get("height_um")))))
    markers.sort(key=lambda m: m[0])  # stable like std::sort is not; ties keep file order
    if not markers:
        v.refusal = tr("The layout has no labels.")
        return
    for m in markers:
        if m[1] != markers[0][1] or m[2] != markers[0][2] or m[3] != markers[0][3]:
            v.refusal = tr("The labels of the layout are not in one even row.")
            return
    v.columns = len(markers)
    v.first_x = markers[0][0]
    v.column_pitch = markers[1][0] - markers[0][0] if len(markers) > 1 else 0
    for i in range(2, len(markers)):
        if abs(markers[i][0] - markers[i - 1][0] - v.column_pitch) > 0.001:
            v.refusal = tr("The labels of the layout are not evenly spaced.")
            return
    v.marker_y, v.marker_width, v.marker_height = markers[0][1], markers[0][2], markers[0][3]
    found = False
    for f in l.get("fields") if isinstance(l.get("fields"), list) else []:
        o = _obj(f)
        if _str(o.get("name")).lower() != "marker":
            continue
        p = _obj(o.get("properties"))
        v.field_x0 = _mm(_prop(p, "xstart"))
        v.field_y0 = _mm(_prop(p, "ystart"))
        v.field_x1 = _mm(_prop(p, "xend"))
        v.field_y1 = _mm(_prop(p, "yend"))
        v.orientation = int(_prop(p, "orientation"))
        v.font_points = _num(_obj(p.get("font")).get("height"))
        found = True
        break
    if not found or v.field_x1 <= v.field_x0 or v.field_y1 <= v.field_y0:
        v.refusal = tr("The layout has no text field for the marker.")
    elif v.pitched_strip and v.columns > 1:
        v.refusal = tr("Strips with several labels side by side are not printed yet.")


def _read_parameters(p, v):
    def text(key):
        return _str(p.get(key)).strip()
    v.sensor = text("sensor_type_muma") or text("sensor_type")
    v.print_mode = text("print_mode")
    v.position_y = _mm(_num(p.get("print_position_mmp")))
    v.speed_multimark = int(_num(p.get("print_speed_muma")))
    v.speed_plus = int(_num(p.get("print_speed_muma_plus")))
    v.darkness = int(_num(p.get("print_darkness_muma_plus")))
    v.rotate = text("rotate_180_degrees") == "on"
    v.ribbon = text("ribbon_muma_plus")
    if v.refusal:
        return
    if v.sensor == "continuous":
        v.refusal = tr("Continuous material is not printed yet.")
    elif v.sensor and v.sensor != "gap":
        v.refusal = tr('The label sensor "%1" is not known.').replace("%1", v.sensor)
    elif text("cut_mode") == "on":
        v.refusal = tr("Cutting is not supported yet.")


def parse(data):
    """(variants, error)."""
    try:
        root = json.loads(data.decode("utf-8") if isinstance(data, bytes) else data)
    except (ValueError, UnicodeDecodeError) as e:
        return [], tr("The layout file cannot be read: %1").replace("%1", str(e))
    if not isinstance(root, dict) or not isinstance(root.get("variants"), list) \
            or not isinstance(root.get("layouts"), dict):
        return [], tr('The file holds no "layouts" and "variants".')
    layouts = root["layouts"]
    out = []
    for value in root["variants"]:
        o = _obj(value)
        v = Variant(article=_str(o.get("article")).strip(), name=_str(o.get("name")).strip(),
                    category=_str(o.get("category")), layout=_str(o.get("layout")))
        if not v.article:
            continue
        layout = layouts.get(v.layout)
        if isinstance(layout, dict):
            _read_layout(layout, v)
        else:
            v.refusal = tr("The layout %1 is not in the file.").replace("%1", v.layout)
        _read_parameters(_obj(o.get("printer_parameters_raw")), v)
        out.append(v)
    if not out:
        return out, tr("The layout file holds no variants.")
    return out, ""


def read(path):
    try:
        with open(path, "rb") as f:
            return parse(f.read())
    except OSError as e:
        return [], tr("Cannot open %1: %2").replace("%1", path).replace("%2", e.strerror or str(e))


def find(all_, article_or_key):
    want = article_or_key.strip().replace(" ", "")
    if not want:
        return []
    for i, v in enumerate(all_):
        if v.key().lower() == want.lower():
            return [i]
    return [i for i, v in enumerate(all_) if v.article.lower() == want.lower()]


def best(all_, article_or_key):
    found = find(all_, article_or_key)
    for i in found:
        if not all_[i].refusal:
            return i
    return found[0] if found else -1


def title(v):
    return "%s – %s" % (v.name, v.article)


def profile(v, family):
    """(profile or None, error)."""
    if v.refusal:
        return None, tr("%1: %2").replace("%1", title(v)).replace("%2", v.refusal)
    p = thmjob.Profile()
    p.family = family
    p.sensor = thmjob.GAP
    p.gap = 0
    p.offset_y = v.position_y
    if v.pitched_strip:
        p.width = v.marker_height
        p.height = v.page_width
        p.page_width = v.page_height
        p.first_x = v.marker_y
        p.margin_left = v.field_y0
        p.margin_right = v.marker_height - v.field_y1
        p.field_top = v.marker_y + v.field_x0
        p.field_bottom = v.marker_y + v.field_x1
        p.marker_top = v.marker_y
        p.marker_height = v.marker_width
    else:
        p.width = v.marker_width
        p.height = v.page_height
        p.page_width = v.page_width
        p.columns = max(1, v.columns)
        p.column_pitch = v.column_pitch if v.columns > 1 else 0
        p.first_x = v.first_x
        p.margin_left = v.field_x0
        p.margin_right = v.marker_width - v.field_x1
        p.field_top = v.marker_y + v.field_y0
        p.field_bottom = v.marker_y + v.field_y1
        p.marker_top = v.marker_y
        p.marker_height = v.marker_height
    p.text_rotation = ((v.orientation % 360) + 360) % 360
    if p.text_rotation in (90, 270):
        across = p.width - p.margin_left - p.margin_right
    else:
        across = (p.field_bottom if p.field_bottom > 0 else p.height) - p.field_top
    size = v.font_points * 25.4 / 72 if v.font_points > 0 else across * 0.6
    size = min(size, across * 0.9)
    p.text_size = _round(size * 100) / 100
    p.set_heat = True
    if family == thmjob.MULTIMARK:
        p.speed = v.speed_multimark or v.speed_plus
    else:
        p.speed = v.speed_plus or v.speed_multimark
    p.heat = v.darkness
    p.transfer = True
    tear_off = v.print_mode == "tear_off"
    p.heat_options = "B30" if tear_off else ""
    p.print_options = ["T", "P"] if tear_off else ["P"]
    p.rotate = v.rotate
    p.plain_zero = True
    why = thmjob.validate(p)
    if why:
        return None, tr("%1: %2").replace("%1", title(v)).replace("%2", why)
    return p, ""


def job_profile(layouts, article, printer=None):
    """(profile or None, source, error): the layout's when the file has the
    article (refused variants are not printed with anything else), else
    the own profile of @p printer."""
    i = best(layouts, article)
    if i >= 0:
        family = printer.family() if printer else thmjob.MMP
        p, error = profile(layouts[i], family)
        if p is None:
            return None, "", error
        return p, tr("Layout %1 of %2 (%3)").replace("%1", layouts[i].layout).replace(
            "%2", title(layouts[i])).replace("%3", thmjob.family_key(family)), ""
    if printer:
        why = thmjob.validate(printer.profile)
        if why:
            return None, "", tr('No layout for article %1, and the own profile of "%2": %3').replace(
                "%1", article.strip()).replace("%2", printer.name).replace("%3", why)
        return printer.profile.copy(), tr('Own profile of "%1"').replace("%1", printer.name), ""
    return None, "", tr("No layout for article %1 and no printer profile.").replace("%1", article.strip())


_cache = {"path": None, "error": "", "variants": []}


def settings_layouts(path):
    """The layout file at @p path, read once per path: (variants, error)."""
    if path != _cache["path"]:
        _cache["path"] = path
        _cache["variants"], _cache["error"] = read(path) if path else ([], "")
    return _cache["variants"], _cache["error"]
