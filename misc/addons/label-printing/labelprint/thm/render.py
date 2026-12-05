# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Labels printed as pictures, as M-Print PRO does: each row of the
material drawn into a black and white PNG at the printer's resolution and
sent with the label data, so the print is what the preview shows.

The job has the form of M-Print PRO's own THM output (compared with its
.prn files): eIMG;* (erase the stored pictures), dPNG;0 with the picture
between ESC : and ESC end-of-data, then the label lines with
I:Field1;0,0,0;0 putting picture 0 at the top left, and A n.
Port of sources/marking/thmrender.cpp (needs PySide6).
"""
from PySide6.QtCore import QBuffer, QByteArray, QIODevice, QPointF, Qt
from PySide6.QtGui import QFont, QFontMetricsF, QImage, QPainter

from ..i18n import tr
from . import job as thmjob

DOTS_PER_MM = 300.0 / 25.4


def _qround(x):
    """qRound: halves away from zero."""
    return int(x + 0.5) if x >= 0 else int(x - 0.5)


def _geometry(p):
    pitch = p.column_pitch if p.columns > 1 and p.column_pitch > 0 else p.width
    field_bottom = p.field_bottom if p.field_bottom > 0 else p.height
    return (pitch, p.margin_left, p.width - p.margin_right, p.field_top, field_bottom,
            ((p.text_rotation % 360) + 360) % 360)


def _room(g):
    _, fl, fr, ft, fb, rot = g
    w, h = fr - fl, fb - ft
    return (h, w) if rot in (90, 270) else (w, h)


def font(profile, units_per_mm):
    """The size is the height of a capital; Arial's em is 1/0.716 of it."""
    f = QFont("Arial")
    f.setPixelSize(max(1, _qround(profile.text_size / 0.716 * units_per_mm)))
    f.setHintingPreference(QFont.PreferNoHinting)
    return f


def fit(f, text, room):
    if not text or room <= 0:
        return 1.0
    w = QFontMetricsF(f).horizontalAdvance(text)
    return room / w if w > room else 1.0


def _fitted(p, text, room, units):
    f = font(p, units)
    along = fit(f, text, room[0] * units)
    cap = QFontMetricsF(f).capHeight()
    across = min(1.0, room[1] * units / cap) if cap > 0 else 1.0
    s = min(along, across)
    if s < 1:
        f.setPixelSize(max(1, int(f.pixelSize() * s)))
    return f


def font_for(profile, text, units_per_mm):
    return _fitted(profile, text, _room(_geometry(profile)), units_per_mm)


def overflows(profile, text):
    return fit(font(profile, 10), text, _room(_geometry(profile))[0] * 10) < 1


def render_row(texts, p):
    g = _geometry(p)
    pitch, fl, fr, ft, fb, rot = g
    w = max(1, _qround(thmjob.row_width(p) * DOTS_PER_MM))
    h = max(1, _qround(p.height * DOTS_PER_MM))
    image = QImage(w, h, QImage.Format_RGB32)
    image.fill(Qt.white)
    painter = QPainter(image)
    painter.setRenderHint(QPainter.TextAntialiasing, False)
    painter.setRenderHint(QPainter.Antialiasing, False)
    painter.setPen(Qt.black)
    for c in range(min(len(texts), max(1, p.columns))):
        text = texts[c]
        if not text:
            continue
        left = p.first_x + c * pitch
        centre = QPointF(((left + fl + left + fr) / 2) * DOTS_PER_MM, ((ft + fb) / 2) * DOTS_PER_MM)
        f = _fitted(p, text, _room(g), DOTS_PER_MM)
        painter.setFont(f)
        fm = QFontMetricsF(f)
        painter.save()
        painter.translate(centre)
        painter.rotate(-rot)
        painter.drawText(QPointF(-fm.horizontalAdvance(text) / 2, fm.capHeight() / 2), text)
        painter.restore()
    painter.end()
    return image.convertToFormat(QImage.Format_Mono, Qt.ThresholdDither | Qt.AvoidDither)


def _line(s):
    return (s + "\r\n").encode("latin-1")


def build(labels, p):
    """(bytes, error): the whole job, one picture per different row."""
    error = thmjob.validate(p)
    if error:
        return b"", error
    if thmjob.label_count(labels) <= 0:
        return b"", tr("There is nothing to print.")
    columns = max(1, p.columns)
    cells = []
    for l in labels:
        cells.extend([l.text] * max(0, l.count))
    rows = []
    for i in range(0, len(cells), columns):
        texts = cells[i:i + columns]
        texts += [""] * (columns - len(texts))
        if rows and rows[-1][0] == texts:
            rows[-1][1] += 1
        else:
            rows.append([texts, 1])
    heat = "H%d,%s%d,%s" % (p.speed, "+" if p.heat >= 0 else "", p.heat, "T" if p.transfer else "D")
    if p.heat_options:
        heat += "," + p.heat_options
    options = list(p.print_options)
    if p.rotate and "R" not in options:
        options.insert(0, "R")
    size = "S%s;%s,%s,%s,%s,%s" % (thmjob.sensor_key(p.sensor), thmjob.number(p.offset_x),
                                   thmjob.number(p.offset_y), thmjob.number(p.height),
                                   thmjob.number(p.height + p.gap), thmjob.number(thmjob.row_width(p)))
    out = bytearray()
    for texts, count in rows:
        data = QByteArray()
        buf = QBuffer(data)
        buf.open(QIODevice.WriteOnly)
        render_row(texts, p).save(buf, "PNG")
        buf.close()
        out += _line("eIMG;*")
        out += _line("dPNG;0")
        out += b"\x1b:" + bytes(data) + b"\x1bend-of-data\r\n"
        lines = ["mm"]
        if p.plain_zero:
            lines.append("zO")
        lines.append("J")
        if p.set_heat:
            lines.append(heat)
        if options:
            lines.append("O " + ",".join(options))
        lines.append(size)
        lines.append("I:Field1;0,0,0;0")
        lines.append("A%d" % count)
        for l in lines:
            out += _line(l)
    return bytes(out), ""
