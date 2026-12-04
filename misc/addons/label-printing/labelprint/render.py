# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Drawing labels with Qt (PySide6): on screen, into a PDF, on a printer.

One painter routine for all three, in millimetres: what the preview shows
is what the PDF and the printer get.
"""
from PySide6.QtCore import QMarginsF, QPointF, QRectF, QSizeF, Qt
from PySide6.QtGui import (QColor, QFont, QPageLayout, QPageSize,
                           QPainter, QPdfWriter, QPen)

from . import code128

MM_PER_PT = 25.4 / 72.0


def qr_matrix(text):
    """QR code modules as rows of booleans (segno, error correction M)."""
    import segno
    q = segno.make(text, error="m", micro=False)
    return [[bool(v) for v in row] for row in q.matrix], q.default_border_size


def draw_label(p: QPainter, rect: QRectF, label, t):
    """Draw one label into ``rect`` (mm units on the painter)."""
    p.save()
    if t.border:
        p.setPen(QPen(QColor(150, 150, 150), 0.1))
        p.drawRect(rect)
    p.translate(rect.center())
    p.rotate(t.rotation)
    w, h = (rect.width(), rect.height()) if t.rotation in (0, 180) else (rect.height(), rect.width())
    inner = QRectF(-w / 2 + t.padding, -h / 2 + t.padding, w - 2 * t.padding, h - 2 * t.padding)
    text_rect = QRectF(inner)

    if t.code != "none":
        data = t.code_text(label)
        side = min(t.code_size, inner.height() if t.code_position in ("left", "right") else inner.width())
        if t.code == "qr":
            box = QRectF(0, 0, side, side)
        else:
            box = QRectF(0, 0, inner.width() if t.code_position in ("top", "bottom") else inner.width() * 0.5,
                         min(t.code_size, inner.height()))
        if t.code_position == "left":
            box.moveTopLeft(QPointF(inner.left(), inner.center().y() - box.height() / 2))
            text_rect.setLeft(box.right() + t.padding)
        elif t.code_position == "right":
            box.moveTopRight(QPointF(inner.right(), inner.center().y() - box.height() / 2))
            text_rect.setRight(box.left() - t.padding)
        elif t.code_position == "top":
            box.moveTopLeft(QPointF(inner.center().x() - box.width() / 2, inner.top()))
            text_rect.setTop(box.bottom() + t.padding)
        else:
            box.moveBottomLeft(QPointF(inner.center().x() - box.width() / 2, inner.bottom()))
            text_rect.setBottom(box.top() - t.padding)
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(0, 0, 0))
        if t.code == "qr":
            matrix, border = qr_matrix(data)
            n = len(matrix)
            module = box.width() / (n + 2)        # a two-module quiet zone, not segno's four
            for y, row in enumerate(matrix):
                for x, on in enumerate(row):
                    if on:
                        p.drawRect(QRectF(box.left() + (x + 1) * module, box.top() + (y + 1) * module, module, module))
        else:
            try:
                widths = code128.encode(data)
                total = sum(widths) + 20            # ten modules quiet zone each side
                module = box.width() / total
                x = box.left() + 10 * module
                for i, wd in enumerate(widths):
                    if i % 2 == 0:
                        p.drawRect(QRectF(x, box.top(), wd * module, box.height()))
                    x += wd * module
            except ValueError:
                p.setPen(QPen(QColor(200, 0, 0), 0.2))
                p.drawLine(box.topLeft(), box.bottomRight())

    lines = [ln for ln in t.text_lines(label)]
    font = QFont(t.font)
    # the painter is scaled to mm (begin_mm), and Qt sizes a font in
    # device pixels from the device's dpi: undo that scale for the font
    font.setPointSizeF(t.font_size * 25.4 / max(1, p.device().logicalDpiY()))
    font.setBold(t.bold)
    p.setFont(font)
    p.setPen(QColor(0, 0, 0))
    line_h = t.font_size * MM_PER_PT * 1.15
    total_h = line_h * len(lines)
    if t.valign == "top":
        y = text_rect.top()
    elif t.valign == "bottom":
        y = text_rect.bottom() - total_h
    else:
        y = text_rect.center().y() - total_h / 2
    flags = {"left": Qt.AlignLeft, "right": Qt.AlignRight}.get(t.align, Qt.AlignHCenter) | Qt.AlignVCenter
    for ln in lines:
        p.drawText(QRectF(text_rect.left(), y, text_rect.width(), line_h), int(flags), ln)
        y += line_h
    p.restore()


def begin_mm(p: QPainter, device):
    """Make the painter work in millimetres on ``device``."""
    dpi = device.logicalDpiX()
    p.scale(dpi / 25.4, device.logicalDpiY() / 25.4)


def draw_sheet(p: QPainter, labels, t, sheet):
    per = t.per_sheet()
    for i, lab in enumerate(labels[sheet * per:(sheet + 1) * per]):
        _, x, y = t.position(sheet * per + i)
        draw_label(p, QRectF(x, y, t.width, t.height), lab, t)


def sheets(labels, t):
    return max(1, -(-len(labels) // t.per_sheet()))


def write_pdf(path, labels, t, title="Labels"):
    """All labels into a PDF of the template's sheet size, in vector form."""
    pdf = QPdfWriter(path)
    pdf.setTitle(title)
    pdf.setCreator("QElectroTech label printing add-on")
    pdf.setResolution(600)
    layout = QPageLayout(QPageSize(QSizeF(t.sheet_width, t.sheet_height), QPageSize.Millimeter),
                         QPageLayout.Portrait, QMarginsF(0, 0, 0, 0), QPageLayout.Millimeter)
    pdf.setPageLayout(layout)
    p = QPainter(pdf)
    try:
        begin_mm(p, pdf)
        n = sheets(labels, t)
        for s in range(n):
            if s:
                pdf.newPage()
            draw_sheet(p, labels, t, s)
    finally:
        p.end()
    return n


def print_labels(printer, labels, t):
    """Through the system's printer driver (a QPrinter the user set up)."""
    printer.setFullPage(True)
    printer.setPageSize(QPageSize(QSizeF(t.sheet_width, t.sheet_height), QPageSize.Millimeter))
    p = QPainter(printer)
    try:
        begin_mm(p, printer)
        n = sheets(labels, t)
        for s in range(n):
            if s:
                printer.newPage()
            draw_sheet(p, labels, t, s)
    finally:
        p.end()
    return n
