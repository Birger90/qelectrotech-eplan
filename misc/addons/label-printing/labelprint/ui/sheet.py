# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The labels drawn as they come off the printer: the rows of the material
one under the other, each label at its place in the row with its text
field, in true proportions. Every label is a field of its own; editable,
the user types into it as in M-Print PRO: Tab or Return goes on to the
next label, and there is always an empty label after the last text.
Port of sources/marking/thmlabelsheet.cpp.
"""
from PySide6.QtCore import QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QBrush, QColor, QFontMetricsF, QPainter, QPen, QTextCursor, QTextOption, QTransform
from PySide6.QtWidgets import QGraphicsScene, QGraphicsTextItem, QGraphicsView

from ..i18n import tr
from ..thm import job as thmjob
from ..thm import render as thmrender

SCALE = 10        # scene units per millimetre
BORDER = 3        # mm around the strip
ROW_SPACE = 2     # mm between two rows
MAX_FIELDS = 2000


class LabelField(QGraphicsTextItem):
    def __init__(self, sheet, index):
        super().__init__()
        self.sheet = sheet
        self.index = index
        self.label = QRectF()
        self.field = QRectF()
        self.document().setDocumentMargin(0)
        option = self.document().defaultTextOption()
        option.setAlignment(Qt.AlignHCenter)
        option.setWrapMode(QTextOption.NoWrap)
        self.document().setDefaultTextOption(option)
        self.document().contentsChanged.connect(self._changed)

    def _changed(self):
        if self.sheet is not None and not self.sheet.building:
            self.sheet.field_edited(self)

    def keyPressEvent(self, event):
        k = event.key()
        if k in (Qt.Key_Tab, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Down):
            self.sheet.focus_next(self, 1)
            return
        if k in (Qt.Key_Backtab, Qt.Key_Up):
            self.sheet.focus_next(self, -1)
            return
        super().keyPressEvent(event)


class LabelSheet(QGraphicsView):
    textsChanged = Signal(list)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.scene_ = QGraphicsScene(self)
        self.setScene(self.scene_)
        self.setRenderHints(QPainter.Antialiasing | QPainter.TextAntialiasing)
        self.setBackgroundBrush(QColor(0xa8, 0xa8, 0xa8))
        self.setAlignment(Qt.AlignHCenter | Qt.AlignTop)
        self.setMinimumHeight(160)
        self.setObjectName("thm_label_sheet")
        self.profile = thmjob.Profile()
        self.drawn = thmjob.Profile()
        self.known = True
        self._texts = []
        self.editable = False
        self.fields = []
        self.zoom = 1.0
        self.building = False
        self.rebuild()

    # -- public ----------------------------------------------------------
    def set_profile(self, profile, known=True):
        self.profile = profile
        self.known = known
        self.rebuild()

    def set_texts(self, texts):
        if texts == self.texts() and self.fields:
            return
        self._texts = list(texts)
        self.fields = []   # the texts given win over what the fields hold
        self.rebuild()

    def texts(self):
        out = [f.toPlainText() for f in self.fields]
        while out and not out[-1].strip():   # empty labels at the end: room to type
            out.pop()
        return out

    def set_editable(self, editable):
        if self.editable == editable:
            return
        self.editable = editable
        self.rebuild()

    def field_count(self):
        return len(self.fields)

    def focus_field(self, index):
        if not self.editable or index < 0 or index >= len(self.fields):
            return
        f = self.fields[index]
        self.setFocus()
        self.scene_.setFocusItem(f)
        c = f.textCursor()
        c.movePosition(QTextCursor.End)
        f.setTextCursor(c)
        self.ensureVisible(f.label, 10, 10)

    # -- drawing -----------------------------------------------------------
    def rebuild(self):
        self.building = True
        focused, cursor = -1, 0
        for i, f in enumerate(self.fields):
            if f.hasFocus():
                focused, cursor = i, f.textCursor().position()
        if self.fields:
            self._texts = self.texts()
        for f in self.fields:
            f.sheet = None
        self.fields = []
        self.scene_.clear()
        p = self.profile
        if p.width <= 0 or p.height <= 0:   # no material yet: a plain label to type into
            p = thmjob.Profile(width=30, height=10, margin_left=1, margin_right=1)
        self.drawn = p
        columns = max(1, p.columns)
        pitch = p.column_pitch if columns > 1 and p.column_pitch > 0 else p.width
        row_width = max(thmjob.row_width(p), p.first_x + (columns - 1) * pitch + p.width)
        row_step = p.height + max(p.gap, ROW_SPACE)
        field_top = p.field_top
        field_bottom = p.field_bottom if p.field_bottom > 0 else p.height
        count = len(self._texts) + (1 if self.editable else 0)
        count = max(count, columns)
        count = ((count + columns - 1) // columns) * columns
        count = min(count, MAX_FIELDS)
        rows = count // columns
        font = thmrender.font(p, SCALE)
        strip_pen = QPen(QColor(0x80, 0x80, 0x80), 0)
        field_pen = QPen(QColor(0x20, 0x40, 0xd0), 0, Qt.DotLine)
        field_pen.setCosmetic(True)
        label_brush = QBrush(QColor(0xff, 0xe8, 0x67) if self.known else QColor(0xf0, 0xf0, 0xf0))
        for r in range(rows):
            y = (BORDER + r * row_step) * SCALE
            strip = self.scene_.addRect(QRectF(BORDER * SCALE, y, row_width * SCALE, p.height * SCALE),
                                        strip_pen, QBrush(Qt.white))
            strip.setZValue(-2)
            for c in range(columns):
                i = r * columns + c
                left = BORDER + p.first_x + c * pitch
                marker_height = p.marker_height if p.marker_height > 0 else p.height
                label = QRectF(left * SCALE, y + p.marker_top * SCALE, p.width * SCALE, marker_height * SCALE)
                field = QRectF((left + p.margin_left) * SCALE, y + field_top * SCALE,
                               (p.width - p.margin_left - p.margin_right) * SCALE,
                               (field_bottom - field_top) * SCALE)
                outline = self.scene_.addRect(label, QPen(QColor(0xc0, 0xa0, 0x20), 0), label_brush)
                outline.setZValue(-1)
                box = self.scene_.addRect(field, field_pen)
                box.setZValue(-1)
                f = LabelField(self, i)
                f.label, f.field = label, field
                f.setFont(font)
                f.setDefaultTextColor(Qt.black)
                f.setTextInteractionFlags(Qt.TextEditorInteraction if self.editable else Qt.NoTextInteraction)
                f.setPlainText(self._texts[i] if i < len(self._texts) else "")
                self.scene_.addItem(f)
                self.fields.append(f)
                self.place(f)
        below = BORDER + rows * row_step
        if len(self._texts) > MAX_FIELDS:
            more = self.scene_.addSimpleText(tr("... and %n more label(s)", len(self._texts) - MAX_FIELDS))
            more.setPos(BORDER * SCALE, below * SCALE)
            below += 6
        if not self.known:
            note = self.scene_.addSimpleText(tr("Choose the material: until then a plain label is shown."))
            note.setPos(BORDER * SCALE, below * SCALE)
        self.scene_.setSceneRect(self.scene_.itemsBoundingRect().adjusted(
            -BORDER * SCALE, -BORDER * SCALE, BORDER * SCALE, BORDER * SCALE))
        self.fit_width()
        self.building = False
        if focused < 0:
            self.verticalScrollBar().setValue(self.verticalScrollBar().minimum())
        if 0 <= focused < len(self.fields):
            f = self.fields[focused]
            self.setFocus()
            self.scene_.setFocusItem(f)
            c = f.textCursor()
            c.setPosition(min(cursor, len(f.toPlainText())))
            f.setTextCursor(c)

    def place(self, f):
        r = ((self.drawn.text_rotation % 360) + 360) % 360
        font = thmrender.font_for(self.drawn, f.toPlainText(), SCALE)
        if font != f.font():
            f.setFont(font)
        across = r in (90, 270)
        f.setTextWidth(f.field.height() if across else f.field.width())
        br = f.boundingRect()
        f.setTransformOriginPoint(br.center())
        f.setRotation(-r)
        fm = QFontMetricsF(f.font())
        shift = (fm.descent() - fm.ascent() + fm.capHeight()) / 2
        along = QTransform().rotate(-r).map(QPointF(0, shift))
        f.setPos(f.field.center() - br.center() + along)

    def field_edited(self, field):
        self.place(field)
        now = self.texts()
        if self.editable and field.index == len(self.fields) - 1 and field.toPlainText():
            QTimer.singleShot(0, self.rebuild)   # writing in the last label: a new row
        self.textsChanged.emit(now)

    def focus_next(self, field, step):
        nxt = field.index + step
        if nxt < 0:
            return
        if nxt >= len(self.fields):
            self._texts = self.texts()
            while len(self._texts) <= field.index:
                self._texts.append("")
            self.fields = []
            self.rebuild()
        self.focus_field(min(nxt, len(self.fields) - 1))

    def fit_width(self):
        r = self.scene_.sceneRect()
        if r.width() <= 0 or self.viewport().width() <= 0:
            return
        s = self.viewport().width() / r.width() * self.zoom
        self.setTransform(QTransform.fromScale(s, s))

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self.fit_width()
        if not self.scene_.focusItem():
            self.verticalScrollBar().setValue(self.verticalScrollBar().minimum())

    def wheelEvent(self, event):
        if event.modifiers() & Qt.ControlModifier:
            self.zoom = max(0.5, min(8.0, self.zoom * (1.15 if event.angleDelta().y() > 0 else 1 / 1.15)))
            self.fit_width()
            event.accept()
            return
        super().wheelEvent(event)

    def mousePressEvent(self, event):
        at = self.mapToScene(event.position().toPoint())
        for f in self.fields:   # a click anywhere on a label writes into it
            if f.label.contains(at) and not f.sceneBoundingRect().contains(at):
                self.focus_field(f.index)
                event.accept()
                return
        super().mousePressEvent(event)
