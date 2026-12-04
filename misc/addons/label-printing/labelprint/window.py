# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The label printing window: a window of the add-on's own (PySide6), next
to QElectroTech, not embedded in it."""
import dataclasses
import os

from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QImage, QPainter, QPixmap
from PySide6.QtWidgets import (QCheckBox, QComboBox, QDialog, QDoubleSpinBox, QFileDialog,
                               QFormLayout, QGroupBox, QHBoxLayout, QInputDialog, QLabel,
                               QLineEdit, QListWidget, QListWidgetItem, QMessageBox,
                               QPlainTextEdit, QPushButton, QScrollArea, QSpinBox,
                               QSplitter, QVBoxLayout, QWidget)

from . import model, printers, render


class LabelWindow(QDialog):
    def __init__(self, addon, labels, selection_tags=(), templates=None, data_dir=""):
        super().__init__()
        self.addon = addon
        self.all = labels
        self.data_dir = data_dir
        self.templates = templates or [model.Template()]
        self.setWindowTitle("Label printing – QElectroTech")
        self.resize(1100, 720)
        self.selection_tags = set(selection_tags)

        split = QSplitter(Qt.Horizontal, self)
        left = QWidget()
        ll = QVBoxLayout(left)

        flt = QGroupBox("What")
        fl = QFormLayout(flt)
        self.kind_boxes = {}
        kinds_row = QHBoxLayout()
        for k, title in (("device", "Devices"), ("terminal", "Terminals"), ("strip", "Strips"),
                         ("wire", "Wires"), ("cable", "Cables")):
            cb = QCheckBox(title)
            cb.setChecked(k in ("device", "terminal"))
            cb.toggled.connect(self.refresh)
            kinds_row.addWidget(cb)
            self.kind_boxes[k] = cb
        fl.addRow(kinds_row)
        self.search = QLineEdit()
        self.search.setPlaceholderText("part of the text, or /regular expression/")
        self.search.textChanged.connect(self.refresh)
        fl.addRow("Filter:", self.search)
        self.plant = QComboBox()
        self.plant.addItem("")
        self.plant.addItems(sorted({lab.plant for lab in labels if lab.plant}))
        self.plant.currentTextChanged.connect(self.refresh)
        fl.addRow("Plant (=):", self.plant)
        self.location = QComboBox()
        self.location.addItem("")
        self.location.addItems(sorted({lab.location for lab in labels if lab.location}))
        self.location.currentTextChanged.connect(self.refresh)
        fl.addRow("Location (+):", self.location)
        self.only_selection = QCheckBox(f"Only the elements selected in the drawing ({len(self.selection_tags)})")
        self.only_selection.setEnabled(bool(self.selection_tags))
        self.only_selection.setChecked(bool(self.selection_tags))
        self.only_selection.toggled.connect(self.refresh)
        fl.addRow(self.only_selection)
        self.copies = QCheckBox("As many copies as the project counts")
        self.copies.setChecked(True)
        self.copies.toggled.connect(self.refresh)
        fl.addRow(self.copies)
        ll.addWidget(flt)

        self.list = QListWidget()
        self.list.itemChanged.connect(lambda _: self.update_preview())
        ll.addWidget(self.list, 1)
        row = QHBoxLayout()
        for title, state in (("All", True), ("None", False)):
            b = QPushButton(title)
            b.clicked.connect(lambda _=False, s=state: self.check_all(s))
            row.addWidget(b)
        row.addStretch()
        ll.addLayout(row)
        split.addWidget(left)

        mid = QWidget()
        ml = QVBoxLayout(mid)
        tpl = QGroupBox("Label")
        tl = QFormLayout(tpl)
        trow = QHBoxLayout()
        self.template_box = QComboBox()
        self.template_box.addItems([t.name for t in self.templates])
        self.template_box.currentIndexChanged.connect(self.load_template)
        save = QPushButton("Save as…")
        save.clicked.connect(self.save_template)
        trow.addWidget(self.template_box, 1)
        trow.addWidget(save)
        tl.addRow("Template:", trow)

        def dspin(lo, hi, dec=1, suffix=" mm"):
            s = QDoubleSpinBox()
            s.setRange(lo, hi)
            s.setDecimals(dec)
            s.setSuffix(suffix)
            s.valueChanged.connect(self.from_widgets)
            return s
        self.w_width, self.w_height = dspin(1, 500), dspin(1, 500)
        size = QHBoxLayout()
        size.addWidget(self.w_width)
        size.addWidget(QLabel("×"))
        size.addWidget(self.w_height)
        tl.addRow("Size:", size)
        self.w_lines = QPlainTextEdit()
        self.w_lines.setMaximumHeight(70)
        self.w_lines.setToolTip("One line per line. Fields: {text} {group} {target} {plant} {location} "
                                "{folioNumber} {manufacturer} {article} {kind}")
        self.w_lines.textChanged.connect(self.from_widgets)
        tl.addRow("Lines:", self.w_lines)
        self.w_font_size = dspin(1, 72, 1, " pt")
        tl.addRow("Font size:", self.w_font_size)
        self.w_bold = QCheckBox("bold")
        self.w_bold.toggled.connect(self.from_widgets)
        tl.addRow("", self.w_bold)

        def combo(items):
            c = QComboBox()
            c.addItems(items)
            c.currentTextChanged.connect(self.from_widgets)
            return c
        self.w_align = combo(["left", "center", "right"])
        tl.addRow("Alignment:", self.w_align)
        self.w_rotation = combo(["0", "90", "180", "270"])
        tl.addRow("Rotation:", self.w_rotation)
        self.w_code = combo(["none", "qr", "code128"])
        tl.addRow("Code:", self.w_code)
        self.w_code_data = QLineEdit()
        self.w_code_data.textChanged.connect(self.from_widgets)
        tl.addRow("Code content:", self.w_code_data)
        self.w_code_size = dspin(2, 100)
        tl.addRow("Code size:", self.w_code_size)
        self.w_code_pos = combo(["left", "right", "top", "bottom"])
        tl.addRow("Code position:", self.w_code_pos)
        self.w_border = QCheckBox("frame around each label")
        self.w_border.toggled.connect(self.from_widgets)
        tl.addRow("", self.w_border)
        self.w_sheet_w, self.w_sheet_h = dspin(10, 2000), dspin(10, 20000)
        sheet = QHBoxLayout()
        sheet.addWidget(self.w_sheet_w)
        sheet.addWidget(QLabel("×"))
        sheet.addWidget(self.w_sheet_h)
        tl.addRow("Sheet:", sheet)
        self.w_margin_l, self.w_margin_t = dspin(0, 200), dspin(0, 200)
        margins = QHBoxLayout()
        margins.addWidget(self.w_margin_l)
        margins.addWidget(self.w_margin_t)
        tl.addRow("Margin left, top:", margins)
        self.w_gap_x, self.w_gap_y = dspin(0, 100), dspin(0, 100)
        gaps = QHBoxLayout()
        gaps.addWidget(self.w_gap_x)
        gaps.addWidget(self.w_gap_y)
        tl.addRow("Gap across, down:", gaps)
        ml.addWidget(tpl)

        out = QGroupBox("Output")
        ol = QFormLayout(out)
        self.backend = QComboBox()
        for b in printers.BACKENDS:
            missing = [n for n in b.needs if n not in addon.client.permissions]
            self.backend.addItem(b.title + ("" if b.available and not missing else " – not available"), b.id)
        ol.addRow("To:", self.backend)
        go = QPushButton("Print / write…")
        go.setDefault(True)
        go.clicked.connect(self.output)
        ol.addRow(go)
        ml.addWidget(out)
        ml.addStretch()
        split.addWidget(mid)

        self.preview = QLabel()
        self.preview.setAlignment(Qt.AlignTop | Qt.AlignHCenter)
        scroll = QScrollArea()
        scroll.setWidget(self.preview)
        scroll.setWidgetResizable(True)
        self.sheet_info = QLabel()
        right = QWidget()
        rl = QVBoxLayout(right)
        rl.addWidget(self.sheet_info)
        rl.addWidget(scroll, 1)
        split.addWidget(right)
        split.setSizes([320, 360, 420])

        lay = QVBoxLayout(self)
        lay.addWidget(split)
        self._loading = False
        self.load_template(0)
        self.refresh()

    # ---------------------------------------------------------------- data
    def current_filter(self):
        return model.Filter(
            kinds=tuple(k for k, cb in self.kind_boxes.items() if cb.isChecked()),
            text=self.search.text().strip(), plant=self.plant.currentText(),
            location=self.location.currentText(),
            only=tuple(self.selection_tags) if self.only_selection.isChecked() else ())

    def refresh(self):
        labels = model.apply(self.all, self.current_filter(), copies=False)
        self.list.blockSignals(True)
        self.list.clear()
        for lab in labels:
            item = QListWidgetItem(f"{lab.text}    [{lab.kind}{', ×%d' % lab.count if lab.count > 1 else ''}]")
            item.setData(Qt.UserRole, lab)
            item.setFlags(item.flags() | Qt.ItemIsUserCheckable)
            item.setCheckState(Qt.Checked)
            self.list.addItem(item)
        self.list.blockSignals(False)
        self.update_preview()

    def check_all(self, state):
        self.list.blockSignals(True)
        for i in range(self.list.count()):
            self.list.item(i).setCheckState(Qt.Checked if state else Qt.Unchecked)
        self.list.blockSignals(False)
        self.update_preview()

    def chosen(self):
        out = []
        for i in range(self.list.count()):
            it = self.list.item(i)
            if it.checkState() == Qt.Checked:
                lab = it.data(Qt.UserRole)
                out += [lab] * (lab.count if self.copies.isChecked() else 1)
        return out

    # ------------------------------------------------------------ template
    def load_template(self, index):
        t = self.templates[max(0, index)]
        self._loading = True
        self.w_width.setValue(t.width)
        self.w_height.setValue(t.height)
        self.w_lines.setPlainText(t.lines)
        self.w_font_size.setValue(t.font_size)
        self.w_bold.setChecked(t.bold)
        self.w_align.setCurrentText(t.align)
        self.w_rotation.setCurrentText(str(t.rotation))
        self.w_code.setCurrentText(t.code)
        self.w_code_data.setText(t.code_data)
        self.w_code_size.setValue(t.code_size)
        self.w_code_pos.setCurrentText(t.code_position)
        self.w_border.setChecked(t.border)
        self.w_sheet_w.setValue(t.sheet_width)
        self.w_sheet_h.setValue(t.sheet_height)
        self.w_margin_l.setValue(t.margin_left)
        self.w_margin_t.setValue(t.margin_top)
        self.w_gap_x.setValue(t.gap_x)
        self.w_gap_y.setValue(t.gap_y)
        self._loading = False
        self.template = dataclasses.replace(t)
        self.update_preview()

    def from_widgets(self, *_):
        if self._loading:
            return
        self.template = dataclasses.replace(
            self.template, width=self.w_width.value(), height=self.w_height.value(),
            lines=self.w_lines.toPlainText(), font_size=self.w_font_size.value(), bold=self.w_bold.isChecked(),
            align=self.w_align.currentText(), rotation=int(self.w_rotation.currentText()),
            code=self.w_code.currentText(), code_data=self.w_code_data.text(), code_size=self.w_code_size.value(),
            code_position=self.w_code_pos.currentText(), border=self.w_border.isChecked(),
            sheet_width=self.w_sheet_w.value(), sheet_height=self.w_sheet_h.value(),
            margin_left=self.w_margin_l.value(), margin_top=self.w_margin_t.value(),
            gap_x=self.w_gap_x.value(), gap_y=self.w_gap_y.value())
        self.update_preview()

    def save_template(self):
        name, ok = QInputDialog.getText(self, "Save template", "Name:", text=self.template.name)
        if not ok or not name.strip():
            return
        t = dataclasses.replace(self.template, name=name.strip())
        self.templates = [x for x in self.templates if x.name != t.name] + [t]
        model.save_templates(self.data_dir, self.templates)
        self.template_box.blockSignals(True)
        self.template_box.clear()
        self.template_box.addItems([x.name for x in self.templates])
        self.template_box.setCurrentText(t.name)
        self.template_box.blockSignals(False)

    # ------------------------------------------------------------- preview
    def update_preview(self):
        if not hasattr(self, "template"):
            return
        labels = self.chosen()
        errs = self.template.validate()
        n = render.sheets(labels, self.template)
        self.sheet_info.setText("; ".join(errs) if errs else
                                f"{len(labels)} labels, {self.template.columns()} × {self.template.rows()} per sheet, "
                                f"{n} sheet(s). First sheet:")
        if errs:
            self.preview.clear()
            return
        self.preview.setPixmap(QPixmap.fromImage(sheet_image(labels, self.template, 0, 3.0)))

    # -------------------------------------------------------------- output
    def output(self):
        backend = printers.by_id(self.backend.currentData())
        labels = self.chosen()
        if not labels:
            QMessageBox.information(self, "Label printing", "No label is chosen.")
            return
        errs = self.template.validate()
        if errs:
            QMessageBox.warning(self, "Label printing", "\n".join(errs))
            return
        missing = [n for n in backend.needs if n not in self.addon.client.permissions]
        if not backend.available or missing:
            QMessageBox.information(self, "Label printing",
                                    backend.reason or f"Needs the permission {', '.join(missing)}.")
            return
        path = None
        if backend.suffix:
            path, _ = QFileDialog.getSaveFileName(self, backend.title, os.path.expanduser("~/labels." + backend.suffix),
                                                  f"*.{backend.suffix}")
            if not path:
                return
        try:
            msg = backend.output(self.addon, labels, self.template, path, self)
        except Exception as e:
            QMessageBox.warning(self, "Label printing", str(e))
            return
        self.addon.log(msg)
        QMessageBox.information(self, "Label printing", msg)


def sheet_image(labels, template, sheet=0, px_per_mm=4.0):
    """One sheet as an image (preview, tests)."""
    from PySide6.QtGui import QColor
    w = max(1, int(template.sheet_width * px_per_mm))
    h = max(1, int(template.sheet_height * px_per_mm))
    img = QImage(w, h, QImage.Format_ARGB32)
    img.setDotsPerMeterX(int(px_per_mm * 1000))
    img.setDotsPerMeterY(int(px_per_mm * 1000))
    img.fill(QColor(255, 255, 255))
    p = QPainter(img)
    p.setRenderHint(QPainter.Antialiasing)
    render.begin_mm(p, img)
    render.draw_sheet(p, labels, template, sheet)
    p.end()
    return img
