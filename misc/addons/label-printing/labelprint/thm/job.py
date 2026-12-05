# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Print jobs and replies of the THM printers (THM MMP, THM MultiMark),
built on cab technology and speaking cab's JScript.

Pure functions: the bytes of a job from labels and a material profile, and
what the replies to the status queries mean. Every command and reply is
from the cab "JScript Programming Manual", edition 07/2026, firmware 5.48
(https://www.cab.de/media/pushfile.cfm?file=3047); the page is given where
it is used. cab cannot guarantee every function on OEM printers, so a
profile is to be tried on the real printer first.

Port of sources/marking/thmjob.cpp (QElectroTech fork, up to 1.74.2).
"""
from dataclasses import dataclass, field, replace

from ..i18n import tr

# Sensor (S command ptype, manual p. 220)
ENDLESS, GAP, REFLECT_TOP, REFLECT_BOTTOM = "Endless", "Gap", "ReflectTop", "ReflectBottom"
# Device families: THM MMP (firmware 4.29) and THM MultiMark (5.36)
MMP, MULTIMARK = "Mmp", "MultiMark"

HEAT_MIN = -10
HEAT_MAX = 20
PRINT_WIDTH_MM = 105.7
DOTS_PER_MM = 11.8

CR = b"\r"


@dataclass
class Profile:
    """The material a printer is loaded with and how to print on it, in
    millimetres. Width and height 0 make validate() fail until filled in."""
    width: float = 0
    height: float = 0
    gap: float = 0
    sensor: str = GAP
    columns: int = 1
    column_pitch: float = 0
    margin_left: float = 0.5
    margin_right: float = 0.5
    offset_x: float = 0
    offset_y: float = 0
    font: int = 3
    text_size: float = 3
    baseline: float = 0
    set_heat: bool = False
    speed: int = 0
    heat: int = 0
    transfer: bool = True
    rotate: bool = False
    family: str = MMP
    page_width: float = 0
    first_x: float = 0
    field_top: float = 0
    field_bottom: float = 0
    marker_top: float = 0
    marker_height: float = 0
    text_rotation: int = 0
    print_options: list = field(default_factory=list)
    heat_options: str = ""
    plain_zero: bool = False

    def copy(self):
        return replace(self, print_options=list(self.print_options))


@dataclass
class Label:
    text: str
    count: int = 1


def number(value):
    """Numbers as JScript reads them: '.' as decimal point, at most two
    decimals, no trailing zeros (manual p. 8)."""
    s = "%.2f" % value
    while "." in s and (s.endswith("0") or s.endswith(".")):
        s = s[:-1]
    if s == "-0":
        s = "0"
    return s


def speed_steps(family=MMP):
    if family == MULTIMARK:
        return [30, 40, 50, 75, 100, 125, 150]
    return [30, 40, 50, 75, 100, 125]


def heat_min(family):
    return -20 if family == MULTIMARK else HEAT_MIN


def heat_max(family):
    return HEAT_MAX


def print_width(family):
    return 106.0 if family == MULTIMARK else PRINT_WIDTH_MM


def family_key(family):
    return "multimark" if family == MULTIMARK else "mmp"


def family_from_key(key):
    k = key.strip().lower().replace(" ", "")
    if k in ("mmp", "thmmmp"):
        return MMP
    if k in ("multimark", "thmmultimark"):
        return MULTIMARK
    return None


def family_from_model(model):
    m = model.lower()
    return MULTIMARK if "multimark" in m and "mmp" not in m else MMP


def total_width(p):
    pitch = p.column_pitch if p.columns > 1 and p.column_pitch > 0 else p.width
    return (max(1, p.columns) - 1) * pitch + p.width


def row_width(p):
    return p.page_width if p.page_width > 0 else p.first_x + total_width(p)


def validate(p):
    """'' when the profile can be printed, else why not."""
    if p.width <= 0 or p.height <= 0:
        return tr("The label width and height are not set.")
    if p.gap < 0:
        return tr("The gap must not be negative.")
    if p.columns < 1:
        return tr("At least one column is needed.")
    if p.columns > 1 and p.column_pitch > 0 and p.column_pitch < p.width:
        return tr("The column pitch is smaller than the label width.")
    if p.margin_left < 0 or p.margin_right < 0 or p.margin_left + p.margin_right >= p.width:
        return tr("The margins leave no room for the text.")
    if p.text_size <= 0:
        return tr("The text size is not set.")
    if p.baseline < 0 or p.baseline > p.height:
        return tr("The text baseline lies outside the label.")
    if (p.field_top < 0 or p.field_bottom < 0 or p.field_bottom > p.height + 1e-9
            or (p.field_bottom > 0 and p.field_bottom <= p.field_top)):
        return tr("The text field lies outside the label.")
    if p.text_rotation not in (0, 90, 180, 270):
        return tr("The text can only be turned by 0, 90, 180 or 270 degrees.")
    if (p.first_x < 0 or p.page_width < 0
            or (p.page_width > 0 and p.first_x + total_width(p) > p.page_width + 1e-9)):
        return tr("The columns do not fit the row width.")
    if p.set_heat and p.speed <= 0:
        return tr("The print speed is not set.")
    if p.set_heat and p.speed not in speed_steps(p.family):
        return tr("This printer only knows the speeds %1 mm/s.").replace(
            "%1", ", ".join(str(s) for s in speed_steps(p.family)))
    if p.set_heat and (p.heat < heat_min(p.family) or p.heat > heat_max(p.family)):
        return tr("The heat correction must lie between %1 and +%2.").replace(
            "%1", str(heat_min(p.family))).replace("%2", str(heat_max(p.family)))
    if row_width(p) > print_width(p.family) + 1e-9:
        return tr("The labels are wider than the print head (%1 mm).").replace(
            "%1", number(print_width(p.family)))
    return ""


def escape_text(text):
    """Line breaks and other control characters become spaces, '[' becomes
    [U:$5B] so that it is not a special content field (manual p. 241, 353);
    trimmed as QString::trimmed() does."""
    out = []
    for c in text:
        u = ord(c)
        if u < 0x20 or u == 0x7F:
            out.append(" ")
        elif c == "[":
            out.append("[U:$5B]")
        else:
            out.append(c)
    return qt_trimmed("".join(out))


def qt_trimmed(s):
    """QString::trimmed(): white space at both ends, as QChar::isSpace()."""
    return s.strip(" \t\n\v\f\r\u0085        "
                   "         　")


def _is_ascii(text):
    return all(ord(c) <= 0x7E for c in text)


def rows(labels, columns):
    """The columns filled label by label; equal rows one after the other
    become one row printed several times. [(texts, count)]."""
    out = []
    if columns <= 1:
        for l in labels:
            if l.count > 0:
                out.append([[l.text], l.count])
        return out
    cells = []
    for l in labels:
        cells.extend([l.text] * max(0, l.count))
    for i in range(0, len(cells), columns):
        texts = cells[i:i + columns]
        if out and out[-1][0] == texts:
            out[-1][1] += 1
        else:
            out.append([texts, 1])
    return out


def label_count(labels):
    return sum(max(0, l.count) for l in labels)


def build(labels, p):
    """(bytes, error): the job, CR after each line. Empty with an error
    when the profile is not valid or there is nothing to print."""
    error = validate(p)
    if error:
        return b"", error
    if label_count(labels) <= 0:
        return b"", tr("There is nothing to print.")
    pitch = p.column_pitch if p.columns > 1 and p.column_pitch > 0 else p.width
    field_left = p.margin_left
    field_right = p.width - p.margin_right
    field_top = p.field_top
    field_bottom = p.field_bottom if p.field_bottom > 0 else p.height
    centre_y = (field_top + field_bottom) / 2
    # S [ptype;]xo,yo,ho,dy,wd (manual p. 220-221)
    size_line = "S %s;%s,%s,%s,%s,%s" % (sensor_key(p.sensor), number(p.offset_x), number(p.offset_y),
                                          number(p.height), number(p.height + p.gap), number(row_width(p)))
    # H speed[,h][,t] (manual p. 196)
    heat_line = "H %d,%d,%s" % (p.speed, p.heat, "T" if p.transfer else "D")
    if p.heat_options:
        heat_line += "," + p.heat_options
    options = list(p.print_options)
    if p.rotate and "R" not in options:
        options.insert(0, "R")

    def place(column):
        left = p.first_x + column * pitch
        centre_x = left + (field_left + field_right) / 2
        if p.text_rotation == 90:
            return centre_x + p.text_size / 2, field_bottom, field_bottom - field_top
        if p.text_rotation == 180:
            return left + field_right, centre_y - p.text_size / 2, field_right - field_left
        if p.text_rotation == 270:
            return centre_x - p.text_size / 2, field_top, field_bottom - field_top
        return (left + field_left, p.baseline if p.baseline > 0 else centre_y + p.text_size / 2,
                field_right - field_left)

    out = bytearray()
    for texts, count in rows(labels, p.columns):
        texts = [escape_text(t) for t in texts]
        ascii_ = _is_ascii("".join(texts))
        if not ascii_:
            out += b"\x1boUTF-8;"   # ESC o codepage (manual p. 25)
        lines = ["m m"]             # millimetres (p. 53)
        if p.plain_zero:
            lines.append("zO")
        lines.append("J")           # job start (p. 202)
        if p.set_heat:
            lines.append(heat_line)
        lines.append(size_line)
        if options:                 # O right after S (p. 212)
            lines.append("O " + ",".join(options))
        for c, text in enumerate(texts):
            if not text:
                continue
            x, y, w = place(c)
            # T x,y,r,font,size;text (p. 224), [J:cW] centres (p. 329)
            lines.append("T %s,%s,%d,%d,%s;[J:c%s]%s" % (number(x), number(y), p.text_rotation, p.font,
                                                        number(p.text_size), number(w), text))
        lines.append("A %d" % count)  # A <num> (p. 72)
        for l in lines:
            out += (l.encode("latin-1") if ascii_ else l.encode("utf-8")) + CR
    return bytes(out), ""


def to_labels(items, copies=1, merge=True):
    """The markers as labels: @p copies of each; with @p merge equal texts
    in one label, in the order they first come; empty texts left out."""
    labels, index = [], {}
    copies = max(1, copies)
    for item in items:
        text = qt_trimmed(item.text)
        if not text or item.count <= 0:
            continue
        count = item.count * copies
        if merge:
            if text in index:
                labels[index[text]].count += count
                continue
            index[text] = len(labels)
        labels.append(Label(text, count))
    return labels


def sensor_key(sensor):
    return {ENDLESS: "e", REFLECT_TOP: "l0", REFLECT_BOTTOM: "l2"}.get(sensor, "l1")


def sensor_from_key(key):
    k = key.strip().lower()
    if k in ("e", "endless", "endlos"):
        return ENDLESS
    if k in ("l1", "gap", "luecke", "lücke"):
        return GAP
    if k in ("l0", "reflect", "reflex"):
        return REFLECT_TOP
    if k == "l2":
        return REFLECT_BOTTOM
    return None


def sensor_title(sensor):
    return {ENDLESS: tr("Endless material (e)"), REFLECT_TOP: tr("Reflective mark, top (l0)"),
            REFLECT_BOTTOM: tr("Reflective mark, bottom (l2)")}.get(sensor, tr("Labels with gap (l1)"))


@dataclass
class Status:
    """The reply to ESC s (manual p. 29-30): XYNNNNNNZ."""
    valid: bool = False
    online: bool = False
    error: str = "-"
    pending: int = 0
    interpreter_active: bool = False
    raw: bytes = b""

    def has_error(self):
        return self.valid and self.error != "-"


def _qt_trim_bytes(b):
    return b.strip(b" \t\n\v\f\r")


def parse_status(reply):
    s = Status(raw=_qt_trim_bytes(reply))
    r = s.raw
    if len(r) != 9:
        return s
    if r[0:1] not in (b"Y", b"N") or r[8:9] not in (b"Y", b"N"):
        return s
    if not all(0x30 <= c <= 0x39 for c in r[2:8]):
        return s
    e = chr(r[1])
    if e != "-" and not e.isascii() or (e != "-" and not e.isalpha()):
        return s
    s.online = r[0:1] == b"Y"
    s.error = e
    s.pending = int(r[2:8])
    s.interpreter_active = r[8:9] == b"Y"
    s.valid = True
    return s


_ERRORS = {
    "-": "No error",
    "a": "Applicator did not reach the upper position",
    "b": "Applicator did not reach the lower position",
    "c": "Vacuum plate is empty",
    "d": "Label not deposited",
    "e": "Host stop/error",
    "f": "Reflective sensor blocked",
    "g": "Tamp pad 90° error",
    "h": "Tamp pad 0° error",
    "i": "Table not in front position",
    "j": "Table not in rear position",
    "k": "Head lifted",
    "l": "Head down",
    "m": "Scan result negative",
    "n": "Global network error",
    "o": "Compressed air error",
    "r": "RFID error",
    "s": "System fault",
    "u": "USB error",
    "x": "Stacker full, printer goes on pause",
    "A": "Applicator error",
    "B": "Protocol error / invalid barcode data",
    "C": "Memory card error",
    "D": "Printhead or pinch roller open",
    "E": "Synchronization error (no label found)",
    "F": "Out of ribbon",
    "G": "PPP reload required",
    "H": "Heating voltage problem",
    "I": "Cutter jammed",
    "N": "Label material too thick (cutter)",
    "O": "Out of memory",
    "P": "Out of paper",
    "R": "Ribbon detected in thermal direct mode",
    "S": "Ribbon saver malfunction",
    "U": "User error",
    "V": "Input buffer overflow",
    "W": "Print head overheated",
    "X": "External I/O error",
    "Y": "Printhead error",
    "Z": "Printhead damaged",
}


def error_text(code):
    """The meaning of an ESC s error letter (manual p. 29-30)."""
    if code in _ERRORS:
        return tr(_ERRORS[code])
    return tr("Error code %1 (not in the manual's table)").replace("%1", code)


def status_text(s):
    if not s.valid:
        return tr('Status reply not understood: "%1"').replace("%1", s.raw.decode("latin-1"))
    text = tr("online") if s.online else tr("offline")
    text += ", " + error_text(s.error)
    text += ", " + tr("%n label(s) to print", s.pending)
    text += ", " + (tr("interpreter active") if s.interpreter_active else tr("standby"))
    return text


@dataclass
class Material:
    """The reply to ESC l (manual p. 24): XNNNN."""
    valid: bool = False
    synchronized: bool = False
    pitch: int = 0
    raw: bytes = b""


def parse_material(reply):
    m = Material(raw=_qt_trim_bytes(reply))
    r = m.raw
    if len(r) != 5 or r[0:1] not in (b"Y", b"N"):
        return m
    if not all(0x30 <= c <= 0x39 for c in r[1:5]):
        return m
    m.synchronized = r[0:1] == b"Y"
    m.pitch = int(r[1:])
    m.valid = True
    return m


def material_text(m):
    if not m.valid:
        return tr('Material reply not understood: "%1"').replace("%1", m.raw.decode("latin-1"))
    sync = tr("synchronized") if m.synchronized else tr("not synchronized")
    if m.pitch <= 0:
        return tr("%1, label distance unknown").replace("%1", sync)
    return tr("%1, label distance %2 mm").replace("%1", sync).replace("%2", str(m.pitch))


# materialFit
UNKNOWN, FITS, DIFFERS = "Unknown", "Fits", "Differs"


def material_fit(m, p):
    """The printer reports whole millimetres, so up to 1 mm apart fits."""
    if not m.valid or m.pitch <= 0 or p.height <= 0:
        return UNKNOWN
    return FITS if abs(m.pitch - (p.height + p.gap)) <= 1.0 else DIFFERS


def parse_version(reply):
    return reply.decode("latin-1").strip()
