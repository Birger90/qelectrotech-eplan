# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Print THM labels: the markers of the open project (or texts typed by
hand) printed straight on a Weidmüller THM printer, without the maker's
software. The article chosen picks the printer loaded with it; status and
material can be asked before; nothing is printed before a summary of
target, article and quantity has been confirmed.

Also the printer list (PrintersDialog). Port of thmprintdialog.cpp.
"""
import os
import threading
from datetime import datetime

from PySide6.QtCore import QObject, Qt, Signal
from PySide6.QtWidgets import (QAbstractItemView, QCheckBox, QComboBox, QDialog, QDialogButtonBox,
                               QDoubleSpinBox, QFileDialog, QFormLayout, QGroupBox, QHBoxLayout, QHeaderView,
                               QLabel, QLineEdit, QListWidget, QMessageBox, QPlainTextEdit, QPushButton,
                               QRadioButton, QSpinBox, QTableWidget, QTableWidgetItem, QTabWidget, QVBoxLayout,
                               QWidget)

from .. import marking
from ..i18n import tr
from ..thm import catalog as thmcatalog
from ..thm import client as thmclient
from ..thm import job as thmjob
from ..thm import layouts as thmlayouts
from ..thm import materials as thmmaterials
from ..thm import printers as thmprinters
from ..thm import render as thmrender
from .material_dialog import MaterialDialog
from .sheet import MAX_FIELDS, LabelSheet

DIALOG_GROUP = "thm_print_dialog"
PRINTERS_GROUP = "thm_print"


def _millimetres(parent, maximum=500):
    s = QDoubleSpinBox(parent)
    s.setRange(0, maximum)
    s.setDecimals(2)
    s.setSingleStep(0.5)
    s.setSuffix(" mm")
    return s


def _short_time(iso):
    if not iso:
        return ""
    try:
        return datetime.fromisoformat(iso).strftime("%x %H:%M")
    except ValueError:
        return iso


def free_labels(text, copies, merge):
    """Texts typed by hand: one label per line, "text;n" for n labels;
    empty lines skipped, equal texts merged if asked."""
    out, index = [], {}
    for raw in text.split("\n"):
        line = thmjob.qt_trimmed(raw)
        if not line:
            continue
        count = 1
        semi = line.rfind(";")
        if semi > 0:
            try:
                n = int(thmjob.qt_trimmed(line[semi + 1:]))
            except ValueError:
                n = 0
            if n > 0:
                count = n
                line = thmjob.qt_trimmed(line[:semi])
        count *= max(1, copies)
        if merge and line in index:
            out[index[line]].count += count
            continue
        index[line] = len(out)
        out.append(thmjob.Label(line, count))
    return out


DECIMAL, PLC, LETTERS = 0, 1, 2


def series(kind=DECIMAL, prefix="", suffix="", start="1", end="10", step=1, repeat=1, digits=0):
    """(texts, error): a numbered series as M-Print PRO's numbering."""
    step = max(1, abs(step))
    repeat = max(1, repeat)
    values = []

    def rng(a, b):
        if a <= b:
            v = a
            while v <= b and len(values) <= MAX_FIELDS:
                values.append(v)
                v += step
        else:
            v = a
            while v >= b and len(values) <= MAX_FIELDS:
                values.append(v)
                v -= step

    texts = []
    if kind == DECIMAL:
        try:
            a, b = int(start.strip()), int(end.strip())
        except ValueError:
            return [], tr("Start and end must be whole numbers.")
        rng(a, b)
        for v in values:   # QString::arg(v, digits, 10, '0')
            texts.append(("-" + str(-v).rjust(digits - 1, "0")) if v < 0 and digits else str(v).rjust(digits, "0"))
    elif kind == PLC:
        def bits(t):
            p = t.strip().split(".")
            try:
                byte = int(p[0])
                bit = int(p[1]) if len(p) > 1 else 0
            except ValueError:
                return None
            if len(p) > 2 or not 0 <= bit < 8 or byte < 0:
                return None
            return byte * 8 + bit
        a, b = bits(start), bits(end)
        if a is None or b is None:
            return [], tr("Start and end of a PLC series are byte.bit, e.g. 4.0 and 5.7.")
        rng(a, b)
        texts = ["%d.%d" % (v // 8, v % 8) for v in values]
    else:
        a, b = start.strip().upper(), end.strip().upper()
        if len(a) != 1 or len(b) != 1 or not a.isalpha() or not b.isalpha():
            return [], tr("Start and end of a letter series are single letters, e.g. A and Z.")
        rng(ord(a), ord(b))
        texts = [chr(v) for v in values]
    if len(values) * repeat > MAX_FIELDS:
        return [], tr("The series is too long.")
    return [prefix + t + suffix for t in texts for _ in range(repeat)], ""


def expanded(labels):
    out = []
    for l in labels:
        for _ in range(l.count):
            if len(out) > MAX_FIELDS:
                break
            out.append(l.text)
    return out


class _Replies(QObject):
    """The client's outcome, from its worker thread back to the window."""
    finished = Signal(object)


class ThmPrintDialog(QDialog):
    def __init__(self, project, store, parent=None):
        super().__init__(parent)
        self.project = project            # labelprint.project.Project or None
        self.store = store
        self.client = thmclient.Client()
        self.replies = _Replies()
        self.replies.finished.connect(self.on_reply)
        self.busy = False
        self.queue = []
        self.lines = []
        self.material = thmjob.Material()
        self.material_printer = ""
        self.sheet_typing = False
        self.setWindowTitle(tr("Print THM labels"))
        if self.project:
            self.project.refresh()
        self.printers = thmprinters.load(store.get(PRINTERS_GROUP))
        self.catalog, self.catalog_error = [], ""
        self.layouts, self.layouts_error = [], ""
        s = store.get(DIALOG_GROUP)
        main = QVBoxLayout(self)
        top = QHBoxLayout()
        main.addLayout(top)
        left = QVBoxLayout()
        top.addLayout(left, 1)
        source = QGroupBox(tr("Texts"), self)
        sl = QVBoxLayout(source)
        row = QHBoxLayout()
        self.from_project = QRadioButton(tr("From the project"), source)
        self.from_text = QRadioButton(tr("Typed by hand"), source)
        self.from_text.setObjectName("thm_from_text")
        row.addWidget(self.from_project)
        row.addWidget(self.from_text)
        row.addStretch()
        sl.addLayout(row)
        self.free_text = QPlainTextEdit(source)
        self.free_text.setObjectName("thm_free_text")
        self.free_text.setPlaceholderText(tr("One label per line, e.g.\n-K1\n-X1:1;2   (2 labels)"))
        self.free_text.setPlainText(s.get("free_text", ""))
        sl.addWidget(self.free_text)
        self.free_text.setVisible(False)
        hint = QLabel(tr("Type straight into the labels of the preview: Tab or Return goes on to the next label."),
                      source)
        hint.setWordWrap(True)
        sl.addWidget(hint)
        number_button = QPushButton(tr("Numbering..."), source)
        number_button.setObjectName("thm_numbering")
        number_button.setToolTip(tr("Fill the labels with a series: prefix, start, end, step, suffix"))
        sl.addWidget(number_button, 0, Qt.AlignLeft)
        number_button.clicked.connect(self.number_labels)
        self.from_text.toggled.connect(number_button.setEnabled)
        by_hand = not self.project or bool(s.get("by_hand", False))
        number_button.setEnabled(by_hand)
        left.addWidget(source)
        self.from_project.setEnabled(self.project is not None)
        (self.from_text if by_hand else self.from_project).setChecked(True)
        self.kinds_box = QGroupBox(tr("Markers"), self)
        kl = QHBoxLayout(self.kinds_box)
        flags = int(s.get("kinds", marking.WIRE))
        self.wires = QCheckBox(tr("Wires"), self.kinds_box)
        self.cables = QCheckBox(tr("Cables"), self.kinds_box)
        self.terminals = QCheckBox(tr("Terminals"), self.kinds_box)
        self.devices = QCheckBox(tr("Devices"), self.kinds_box)
        self.wires.setChecked(bool(flags & marking.WIRE))
        self.cables.setChecked(bool(flags & marking.CABLE))
        self.terminals.setChecked(bool(flags & marking.TERMINAL))
        self.devices.setChecked(bool(flags & marking.DEVICE))
        for b in (self.wires, self.cables, self.terminals, self.devices):
            kl.addWidget(b)
        left.addWidget(self.kinds_box)
        rng = QGroupBox(tr("Range"), self)
        rf = QFormLayout(rng)
        folios = self.project.folio_count() if self.project else 0
        fr = QHBoxLayout()
        self.folio_from = QSpinBox(rng)
        self.folio_to = QSpinBox(rng)
        for spin in (self.folio_from, self.folio_to):
            spin.setRange(1, max(1, folios))
        self.folio_from.setValue(1)
        self.folio_to.setValue(max(1, folios))
        fr.addWidget(self.folio_from)
        fr.addWidget(QLabel(tr("to"), rng))
        fr.addWidget(self.folio_to)
        fr.addStretch()
        rf.addRow(tr("Folios:"), fr)
        self.full = QCheckBox(tr("Full reference designation (=plant+location-device)"), rng)
        self.full.setChecked(bool(s.get("full_designation", False)))
        self.both_ends = QCheckBox(tr("A marker at each end of wires and cables"), rng)
        self.both_ends.setChecked(bool(s.get("both_ends", True)))
        self.merge = QCheckBox(tr("Merge equal texts"), rng)
        self.merge.setObjectName("thm_merge")
        self.merge.setChecked(bool(s.get("merge", True)))
        self.copies = QSpinBox(rng)
        self.copies.setRange(1, 99)
        self.copies.setValue(int(s.get("copies", 1) or 1))
        rf.addRow(self.full)
        rf.addRow(self.both_ends)
        rf.addRow(self.merge)
        rf.addRow(tr("Copies of each marker:"), self.copies)
        self.first = QSpinBox(rng)
        self.first.setObjectName("thm_first_label")
        self.first.setRange(1, 999)
        self.first.setValue(1)
        self.first.setToolTip(tr("On a strip begun already: the labels before this one stay empty"))
        rf.addRow(tr("Start at label:"), self.first)
        left.addWidget(rng)
        self.preview = QTableWidget(0, 2, self)
        self.preview.setHorizontalHeaderLabels([tr("Text"), tr("Labels")])
        self.preview.horizontalHeader().setSectionResizeMode(0, QHeaderView.Stretch)
        self.preview.horizontalHeader().setSectionResizeMode(1, QHeaderView.ResizeToContents)
        self.preview.verticalHeader().setVisible(False)
        self.preview.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self.preview.setSelectionMode(QAbstractItemView.NoSelection)
        self.preview.setObjectName("thm_preview")
        self.sheet = LabelSheet(self)
        self.views = QTabWidget(self)
        self.views.addTab(self.sheet, tr("Labels"))
        self.views.addTab(self.preview, tr("List"))
        self.sheet.textsChanged.connect(self.sheet_edited)
        self.count = QLabel(self)
        self.count.setObjectName("thm_count")
        left.addWidget(self.count)
        top.addWidget(self.views, 2)
        target = QGroupBox(tr("Target"), self)
        top.addWidget(target, 1)
        tl = QVBoxLayout(target)
        self.target_form = QFormLayout()
        tl.addLayout(self.target_form)
        self.article = QComboBox(target)
        self.article.setEditable(True)
        self.article.setInsertPolicy(QComboBox.NoInsert)
        self.article.setObjectName("thm_article")
        ar = QHBoxLayout()
        ar.addWidget(self.article, 1)
        choose = QPushButton(tr("Choose..."), target)
        choose.setObjectName("thm_choose_material")
        choose.setToolTip(tr("Choose the material from the catalog, filtered by category, size and colour"))
        ar.addWidget(choose)
        self.target_form.addRow(tr("Article variant:"), ar)
        choose.clicked.connect(self.choose_material)
        self.catalog_row = QHBoxLayout()
        self.catalog_label = QLabel(target)
        self.catalog_label.setWordWrap(True)
        catalog_button = QPushButton(tr("Catalog file..."), target)
        self.catalog_row.addWidget(self.catalog_label, 1)
        self.catalog_row.addWidget(catalog_button)
        self.target_form.addRow(tr("Catalog:"), self.catalog_row)
        self.layouts_row = QHBoxLayout()
        self.layouts_label = QLabel(target)
        self.layouts_label.setWordWrap(True)
        self.layouts_label.setObjectName("thm_layouts")
        layouts_button = QPushButton(tr("Layout file..."), target)
        self.layouts_row.addWidget(self.layouts_label, 1)
        self.layouts_row.addWidget(layouts_button)
        self.target_form.addRow(tr("Layouts:"), self.layouts_row)
        self.printer = QComboBox(target)
        self.printer.setObjectName("thm_printer")
        self.target_form.addRow(tr("Printer:"), self.printer)
        self.target_message = QLabel(target)
        self.target_message.setWordWrap(True)
        self.target_message.setObjectName("thm_target_message")
        tl.addWidget(self.target_message)
        self.profile_source = QLabel(target)
        self.profile_source.setWordWrap(True)
        self.profile_source.setObjectName("thm_profile_source")
        tl.addWidget(self.profile_source)
        tb = QHBoxLayout()
        printers_button = QPushButton(tr("Printers..."), target)
        change_button = QPushButton(tr("Change material..."), target)
        change_button.setObjectName("thm_change_material")
        change_button.setToolTip(tr("Load the article chosen on a printer and confirm it"))
        tb.addWidget(printers_button)
        tb.addWidget(change_button)
        tb.addStretch()
        tl.addLayout(tb)
        device = QGroupBox(tr("Printer state"), target)
        dl = QVBoxLayout(device)
        qr = QHBoxLayout()
        status_button = QPushButton(tr("Query status"), device)
        material_button = QPushButton(tr("Query material"), device)
        qr.addWidget(status_button)
        qr.addWidget(material_button)
        qr.addStretch()
        dl.addLayout(qr)
        cr = QHBoxLayout()
        pause_button = QPushButton(tr("Pause"), device)
        resume_button = QPushButton(tr("Resume"), device)
        cancel_button = QPushButton(tr("Cancel job..."), device)
        for b in (pause_button, resume_button, cancel_button):
            cr.addWidget(b)
        cr.addStretch()
        dl.addLayout(cr)
        self.device_state = QLabel(device)
        self.device_state.setWordWrap(True)
        self.device_state.setTextInteractionFlags(Qt.TextSelectableByMouse)
        dl.addWidget(self.device_state)
        tl.addWidget(device)
        tl.addStretch()
        self.device_buttons = [status_button, material_button, pause_button, resume_button, cancel_button]
        buttons = QDialogButtonBox(QDialogButtonBox.Close, self)
        self.save_button = buttons.addButton(tr("Save as .prn..."), QDialogButtonBox.ActionRole)
        self.print_button = buttons.addButton(tr("Print..."), QDialogButtonBox.AcceptRole)
        self.print_button.setObjectName("thm_print")
        main.addWidget(buttons)
        buttons.rejected.connect(self.reject)
        self.print_button.clicked.connect(self.print_)
        self.save_button.clicked.connect(self.save_job)
        catalog_button.clicked.connect(self.choose_catalog)
        printers_button.clicked.connect(self.manage_printers)
        change_button.clicked.connect(self.change_material)
        layouts_button.clicked.connect(self.choose_layouts)
        status_button.clicked.connect(lambda: self.query([thmclient.VERSION, thmclient.STATUS]))
        material_button.clicked.connect(lambda: self.query([thmclient.MATERIAL]))
        pause_button.clicked.connect(lambda: self.query([thmclient.PAUSE]))
        resume_button.clicked.connect(lambda: self.query([thmclient.RESUME]))
        cancel_button.clicked.connect(self.cancel_job)
        for b in (self.wires, self.cables, self.terminals, self.devices, self.full, self.both_ends, self.merge):
            b.toggled.connect(self.update_preview)
        for spin in (self.folio_from, self.folio_to, self.copies, self.first):
            spin.valueChanged.connect(self.update_preview)
        self.from_text.toggled.connect(self.update_source)
        self.free_text.textChanged.connect(self.update_preview)
        self.article.currentTextChanged.connect(self.update_target)
        self.printer.currentIndexChanged.connect(self._printer_changed)
        article = s.get("article", "")
        self.load_catalog()
        self.load_layouts()
        self.fill_articles()
        if article:
            self.article.setCurrentText(article)
        self.update_source()
        self.update_target()

    # -- the texts -----------------------------------------------------------
    def options(self):
        o = marking.Options()
        o.kinds = ((marking.WIRE if self.wires.isChecked() else 0) | (marking.TERMINAL if self.terminals.isChecked() else 0)
                   | (marking.DEVICE if self.devices.isChecked() else 0) | (marking.CABLE if self.cables.isChecked() else 0))
        o.folio_from = min(self.folio_from.value(), self.folio_to.value())
        o.folio_to = max(self.folio_from.value(), self.folio_to.value())
        o.full_designation = self.full.isChecked()
        o.both_ends = self.both_ends.isChecked()
        return o

    def labels(self):
        out = []
        if self.from_text.isChecked():
            out = free_labels(self.free_text.toPlainText(), self.copies.value(), self.merge.isChecked())
        elif self.project:
            o = self.options()
            if o.kinds:
                out = thmjob.to_labels(self.project.markers(o), self.copies.value(), self.merge.isChecked())
        if out and self.first.value() > 1:   # empty labels on a strip begun already
            out.insert(0, thmjob.Label("", self.first.value() - 1))
        return out

    def number_labels(self):
        d = QDialog(self)
        d.setWindowTitle(tr("Numbering"))
        form = QFormLayout(d)
        kind = QComboBox(d)
        kind.addItem(tr("Numbers (1, 2, 3)"), DECIMAL)
        kind.addItem(tr("PLC addresses (4.0 ... 4.7, 5.0)"), PLC)
        kind.addItem(tr("Letters (A, B, C)"), LETTERS)
        prefix = QLineEdit(d)
        prefix.setPlaceholderText(tr("e.g. -X1: or I"))
        start = QLineEdit("1", d)
        end = QLineEdit("10", d)
        step = QSpinBox(d)
        step.setRange(1, 1000)
        repeat = QSpinBox(d)
        repeat.setRange(1, 99)
        digits = QSpinBox(d)
        digits.setRange(0, 6)
        digits.setSpecialValueText(tr("as needed"))
        suffix = QLineEdit(d)
        where = QComboBox(d)
        where.addItem(tr("After the last text"))
        where.addItem(tr("Replace all texts"))
        preview = QLabel(d)
        preview.setWordWrap(True)
        for label, w in ((tr("Kind:"), kind), (tr("Prefix:"), prefix), (tr("Start:"), start), (tr("End:"), end),
                         (tr("Step:"), step), (tr("Each value:"), repeat), (tr("Digits:"), digits),
                         (tr("Suffix:"), suffix), (tr("Put:"), where)):
            form.addRow(label, w)
        form.addRow(preview)
        buttons = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, d)
        form.addRow(buttons)
        buttons.accepted.connect(d.accept)
        buttons.rejected.connect(d.reject)

        def read():
            return series(kind.currentData(), prefix.text(), suffix.text(), start.text(), end.text(),
                          step.value(), repeat.value(), digits.value())

        def show():
            t, error = read()
            if error:
                preview.setText(error)
            else:
                head = t[:6] + (["...", t[-1]] if len(t) > 6 else [])
                preview.setText(tr("%n label(s): %1", len(t)).replace("%1", ", ".join(head)))
            buttons.button(QDialogButtonBox.Ok).setEnabled(not error and bool(t))

        def kind_changed():
            k = kind.currentData()
            if k == PLC:
                start.setText("0.0"); end.setText("1.7")
            elif k == LETTERS:
                start.setText("A"); end.setText("F")
            else:
                start.setText("1"); end.setText("10")
            show()
        kind.currentIndexChanged.connect(kind_changed)
        for e in (prefix, start, end, suffix):
            e.textChanged.connect(show)
        for b in (step, repeat, digits):
            b.valueChanged.connect(show)
        show()
        if d.exec() != QDialog.Accepted:
            return
        added, _ = read()
        texts = [] if where.currentIndex() == 1 else self.sheet.texts()
        self.free_text.setPlainText("\n".join(texts + added))

    def sheet_edited(self, texts):
        self.sheet_typing = True
        self.free_text.setPlainText("\n".join(texts))
        self.sheet_typing = False

    def update_source(self):
        by_hand = self.from_text.isChecked()
        self.sheet.set_editable(by_hand)
        self.free_text.setEnabled(by_hand)
        self.kinds_box.setEnabled(not by_hand)
        for w in (self.folio_from, self.folio_to, self.full, self.both_ends):
            w.setEnabled(not by_hand)
        self.update_preview()

    def update_preview(self, *_):
        lst = self.labels()
        if not self.sheet_typing:
            if self.from_text.isChecked():
                self.sheet.set_texts(expanded(free_labels(self.free_text.toPlainText(), 1, False)))
            else:
                self.sheet.set_texts(expanded(lst))
        self.preview.setRowCount(len(lst))
        for i, l in enumerate(lst):
            self.preview.setItem(i, 0, QTableWidgetItem(l.text))
            c = QTableWidgetItem(str(l.count))
            c.setTextAlignment(Qt.AlignRight | Qt.AlignVCenter)
            self.preview.setItem(i, 1, c)
        if self.from_text.isChecked() and not lst:
            self.count.setText(tr("Type the texts, one label per line."))
        elif not self.from_text.isChecked() and not self.options().kinds:
            self.count.setText(tr("Choose at least one kind of marker."))
        else:
            self.count.setText(tr("%n label(s)", thmjob.label_count(lst)) + ", "
                               + tr("%n different text(s)", len(lst)))
        self.print_button.setEnabled(bool(lst) and self.current_printer() is not None and not self.busy)
        self.save_button.setEnabled(bool(lst) and self.current_printer() is not None)

    # -- the files -----------------------------------------------------------
    def _printers_store(self):
        return self.store.get(PRINTERS_GROUP)

    def load_catalog(self):
        path = thmprinters.catalog_file(self._printers_store())
        self.catalog, self.catalog_error = [], ""
        if not path:
            self.catalog_label.setText(tr("none chosen"))
            self.target_form.setRowVisible(self.catalog_row, True)
            return
        self.catalog, self.catalog_error = thmcatalog.read(path)
        self.catalog_label.setText(self.catalog_error or tr("%1 (%n variant(s))", len(self.catalog)).replace(
            "%1", os.path.basename(path)))
        self.target_form.setRowVisible(self.catalog_row, bool(self.catalog_error))

    def choose_catalog(self):
        current = thmprinters.catalog_file(self._printers_store())
        path, _ = QFileDialog.getOpenFileName(self, tr("Weidmüller catalog file"),
                                              os.path.dirname(current) if current else os.path.expanduser("~"),
                                              tr("Weidmüller catalog (my_cat*.mca *.mca);;All files (*)"))
        if not path:
            return
        self.store.update(PRINTERS_GROUP, catalogFile=path)
        article = self.article.currentText()
        self.load_catalog()
        self.fill_articles()
        self.article.setCurrentText(article)

    def load_layouts(self):
        path = thmprinters.layouts_file(self._printers_store())
        self.layouts, self.layouts_error = [], ""
        if not path:
            self.layouts_label.setText(tr("none chosen: the printer's own profile is used"))
            self.target_form.setRowVisible(self.layouts_row, True)
            return
        self.layouts, self.layouts_error = thmlayouts.read(path)
        printable = sum(1 for v in self.layouts if not v.refusal)
        self.layouts_label.setText(self.layouts_error or tr("%1 (%2 of %3 variants printable)").replace(
            "%1", os.path.basename(path)).replace("%2", str(printable)).replace("%3", str(len(self.layouts))))
        self.target_form.setRowVisible(self.layouts_row, bool(self.layouts_error))

    def choose_layouts(self):
        current = thmprinters.layouts_file(self._printers_store())
        path, _ = QFileDialog.getOpenFileName(self, tr("Weidmüller layout file"),
                                              os.path.dirname(current) if current else os.path.expanduser("~"),
                                              tr("Layout file (*.json);;All files (*)"))
        if not path:
            return
        self.store.update(PRINTERS_GROUP, layoutsFile=path)
        article = self.article.currentText()
        self.load_layouts()
        self.fill_articles()
        self.article.setCurrentText(article)
        self.update_target()

    # -- the target ----------------------------------------------------------
    def job_profile(self, printer):
        article = self.current_article()
        return thmlayouts.job_profile(self.layouts, printer.material_no if not article and printer else article,
                                      printer)

    def current_article(self):
        i = self.article.findText(self.article.currentText())
        if i >= 0 and self.article.itemData(i):
            return self.article.itemData(i)
        return self.article.currentText().strip()

    def choose_material(self):
        d = MaterialDialog(thmmaterials.entries(self.layouts, self.catalog, self.printers), self.current_article(),
                           self.store, self)
        if d.exec() != QDialog.Accepted or not d.article():
            return
        i = self.article.findData(d.article())
        if i >= 0:
            self.article.setCurrentIndex(i)
        else:
            self.article.setCurrentText(d.article())
        self.update_target()

    def change_material(self):
        article = self.current_article()
        if not article:
            QMessageBox.information(self, tr("Change material"), tr("Choose the article to load first."))
            return
        if not self.printers:
            QMessageBox.information(self, tr("Change material"), tr("No THM printer is set up yet."))
            return
        v = thmlayouts.best(self.layouts, article)
        variant = self.layouts[v] if v >= 0 else None
        name = variant.name if variant else ""
        for c in self.catalog:
            if not name and thmprinters.normalized_material(c.material_no) == thmprinters.normalized_material(article):
                name = c.name
        d = QDialog(self)
        d.setWindowTitle(tr("Change material"))
        layout = QVBoxLayout(d)
        form = QFormLayout()
        layout.addLayout(form)
        form.addRow(tr("Article to load:"), QLabel(article if not name else article + " – " + name, d))
        if variant:
            if variant.ribbon:
                form.addRow(tr("Ribbon:"), QLabel(variant.ribbon, d))
            if variant.support_plate:
                form.addRow(tr("Support:"), QLabel(variant.support_plate, d))
            if variant.refusal:
                w = QLabel(tr("The add-on cannot print it yet: %1").replace("%1", variant.refusal), d)
                w.setWordWrap(True)
                form.addRow(w)
        printer = QComboBox(d)
        printer.setObjectName("thm_change_printer")
        for p in self.printers:
            printer.addItem(p.name, p.id)
        chosen = printer.findData(self.printer.currentData())
        if chosen >= 0:
            printer.setCurrentIndex(chosen)
        form.addRow(tr("Printer:"), printer)
        state = QLabel(d)
        state.setWordWrap(True)
        form.addRow(state)
        roller = QLineEdit(d)
        roller.setPlaceholderText(tr("the roller now fitted, as on its label"))
        form.addRow(tr("Roller:"), roller)
        loaded = QCheckBox(tr("The article and its roller are loaded"), d)
        loaded.setObjectName("thm_change_loaded")
        usual = QCheckBox(tr("Make it the usual article of this printer"), d)
        usual.setObjectName("thm_change_usual")
        layout.addWidget(loaded)
        layout.addWidget(usual)
        buttons = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, d)
        layout.addWidget(buttons)
        ok = buttons.button(QDialogButtonBox.Ok)
        ok.setText(tr("Confirm loading"))
        ok.setEnabled(False)
        loaded.toggled.connect(ok.setEnabled)
        buttons.accepted.connect(d.accept)
        buttons.rejected.connect(d.reject)

        def show():
            i = thmprinters.index_of(self.printers, printer.currentData() or "")
            if i < 0:
                return
            p = self.printers[i]
            text = tr("Loaded now: %1").replace("%1", p.material_no or tr("nothing confirmed"))
            if p.loaded_at:
                text += " (" + _short_time(p.loaded_at) + ")"
            text += "\n" + tr("Usual article: %1").replace("%1", p.usual_material_no or tr("none"))
            state.setText(text)
            roller.setText(p.roller)
        printer.currentIndexChanged.connect(show)
        show()
        if d.exec() != QDialog.Accepted:
            return
        i = thmprinters.index_of(self.printers, printer.currentData() or "")
        if i < 0:
            return
        thmprinters.confirm_loading(self.printers[i], article, name, datetime.now(), usual.isChecked())
        self.printers[i].roller = roller.text().strip()
        self._save_printers()
        text = self.article.currentText()
        self.fill_articles()
        self.article.setCurrentText(text)
        self.update_target()
        keep = self.printer.findData(self.printers[i].id)
        if keep >= 0:
            self.printer.setCurrentIndex(keep)

    def _save_printers(self):
        st = self.store.get(PRINTERS_GROUP)
        thmprinters.save(st, self.printers)
        self.store.put(PRINTERS_GROUP, st)

    def fill_articles(self):
        self.article.blockSignals(True)
        text = self.article.currentText()
        self.article.clear()
        seen = set()
        for p in self.printers:   # the articles loaded on a printer first, then the catalog
            no = p.material_no.strip()
            if not no or thmprinters.normalized_material(no) in seen:
                continue
            seen.add(thmprinters.normalized_material(no))
            self.article.addItem(no if not p.material_name else "%s – %s" % (no, p.material_name), no)
        for v in self.catalog:
            if thmprinters.normalized_material(v.material_no) in seen:
                continue
            seen.add(thmprinters.normalized_material(v.material_no))
            self.article.addItem(thmcatalog.title(v), v.material_no)
            self.article.setItemData(self.article.count() - 1, v.description, Qt.ToolTipRole)
        for v in self.layouts:
            if thmprinters.normalized_material(v.article) in seen:
                continue
            seen.add(thmprinters.normalized_material(v.article))
            self.article.addItem(thmlayouts.title(v), v.article)
            if v.refusal:
                self.article.setItemData(self.article.count() - 1, v.refusal, Qt.ToolTipRole)
        self.article.setCurrentText(text)
        self.article.blockSignals(False)

    def update_target(self, *_):
        material = self.current_article()
        outcome, matches, message = thmprinters.choose(self.printers, material)
        previous = self.printer.currentData()
        self.printer.blockSignals(True)
        self.printer.clear()
        for i in matches:
            p = self.printers[i]
            self.printer.addItem("%s (%s:%d)" % (p.name, p.host, p.port), p.id)
        if outcome == thmprinters.SEVERAL:   # several fit: the user decides
            self.printer.insertItem(0, tr("(choose a printer)"), "")
            keep = self.printer.findData(previous)
            self.printer.setCurrentIndex(keep if keep > 0 else 0)
        self.printer.blockSignals(False)
        self.printer.setEnabled(bool(matches))
        p = self.current_printer()
        if p is not None and thmprinters.changed_from_usual(p):
            message += " " + tr("Usually it carries %1.").replace("%1", p.usual_material_no)
        self.target_message.setText(message)
        known = False
        profile = thmjob.Profile()
        if not material:
            self.profile_source.clear()
        else:
            prof, source, error = self.job_profile(p)
            known = prof is not None
            if known:
                profile = prof
                self.profile_source.setText(tr("Profile: %1").replace("%1", source))
            else:
                self.profile_source.setText(error)
        self.sheet.set_profile(profile if known else thmjob.Profile(), known)
        self.material = thmjob.Material()
        self.device_state.clear()
        self.update_preview()
        self.set_busy(self.busy)

    def _printer_changed(self, *_):
        self.material = thmjob.Material()
        self.device_state.clear()
        self.update_target()

    def current_printer(self):
        i = thmprinters.index_of(self.printers, self.printer.currentData() or "")
        return self.printers[i] if i >= 0 else None

    def manage_printers(self):
        d = PrintersDialog(self.printers, self.catalog, self.store, self, self.layouts)
        if d.exec() != QDialog.Accepted:
            return
        self.printers = d.printers
        self._save_printers()
        article = self.article.currentText()
        self.fill_articles()
        self.article.setCurrentText(article)
        self.update_target()

    # -- the printer -------------------------------------------------------------
    def _start(self, request, data=b""):
        def work():
            reply = self.client.run(request, data)
            self.replies.finished.emit(reply)
        threading.Thread(target=work, daemon=True).start()

    def query(self, requests):
        p = self.current_printer()
        if p is None:
            self.device_state.setText(tr("Choose a printer first."))
            return
        if self.busy:
            return
        self.client.set_target(p.host, p.port)
        self.queue = list(requests)
        self.lines = []
        self.device_state.setText(tr("Asking %1 ...").replace("%1", p.name))
        self.set_busy(True)
        self._start(self.queue.pop(0))

    def on_reply(self, reply):
        p = self.current_printer()
        if not reply.ok:
            self.queue = []
            line = tr("%1: %2").replace("%1", thmclient.request_title(reply.request)).replace("%2", reply.error)
        elif reply.request == thmclient.VERSION:
            line = tr("Printer: %1").replace("%1", thmjob.parse_version(reply.data))
        elif reply.request == thmclient.STATUS:
            line = tr("Status: %1").replace("%1", thmjob.status_text(thmjob.parse_status(reply.data)))
        elif reply.request == thmclient.MATERIAL:
            self.material = thmjob.parse_material(reply.data)
            self.material_printer = p.id if p else ""
            line = tr("Material: %1").replace("%1", thmjob.material_text(self.material))
            prof = self.job_profile(p)[0] if p else None
            if prof is not None:
                fit = thmjob.material_fit(self.material, prof)
                pitch = thmjob.number(prof.height + prof.gap)
                if fit == thmjob.FITS:
                    line += " – " + tr("fits the profile (%1 mm)").replace("%1", pitch)
                elif fit == thmjob.DIFFERS:
                    line += " – " + tr("does NOT fit the profile (%1 mm)").replace("%1", pitch)
        elif reply.request == thmclient.JOB:
            line = tr("The job was sent.")
        else:
            line = tr("%1 sent.").replace("%1", thmclient.request_title(reply.request))
        self.lines.append(line)
        self.device_state.setText("\n".join(self.lines))
        if reply.request == thmclient.JOB:
            if reply.ok:
                QMessageBox.information(self, tr("Print THM labels"), line)
            else:
                QMessageBox.warning(self, tr("Print THM labels"),
                                    tr("The job was not sent completely.\n%1").replace("%1", reply.error))
        if self.queue:
            self._start(self.queue.pop(0))
            return
        self.set_busy(False)

    def cancel_job(self):
        p = self.current_printer()
        if p is None:
            return
        if QMessageBox.question(self, tr("Cancel job"),
                                tr('Cancel the current job on "%1" and empty its buffer?\n'
                                   "Labels not yet printed are lost.").replace("%1", p.name)) != QMessageBox.Yes:
            return
        self.query([thmclient.CANCEL])

    def save_job(self):
        p = self.current_printer()
        if p is None:
            return
        prof, _, error = self.job_profile(p)
        if prof is None:
            QMessageBox.warning(self, tr("Print THM labels"), error)
            return
        data, error = thmrender.build(self.labels(), prof)
        if not data:
            QMessageBox.warning(self, tr("Print THM labels"), error)
            return
        s = self.store.get(DIALOG_GROUP)
        folder = s.get("dir", "") or (self.project.folder() if self.project else "")
        base = (self.project.base_name() if self.project else "") or tr("project")
        path, _ = QFileDialog.getSaveFileName(self, tr("Save THM print job"),
                                              os.path.join(folder, base + "_THM.prn"), tr("Print job (*.prn)"))
        if not path:
            return
        self.store.update(DIALOG_GROUP, dir=os.path.dirname(os.path.abspath(path)))
        try:
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
        except OSError as e:
            QMessageBox.warning(self, tr("Print THM labels"),
                                tr("The file could not be written: %1").replace("%1", str(e)))
            return
        self.remember()

    def print_(self):
        p = self.current_printer()
        lst = self.labels()
        if p is None or not lst:
            return
        error = thmprinters.validate(p, False)
        prof, source = None, ""
        if not error:
            prof, source, error = self.job_profile(p)
        if error or prof is None:
            QMessageBox.warning(self, tr("Print THM labels"), error)
            return
        data, error = thmrender.build(lst, prof)
        if not data:
            QMessageBox.warning(self, tr("Print THM labels"), error)
            return
        article = self.article.currentText().strip()
        if self.material.valid and self.material_printer == p.id:
            material_line = tr("Material reported: %1").replace("%1", thmjob.material_text(self.material))
            if thmjob.material_fit(self.material, prof) == thmjob.DIFFERS:
                material_line += "\n" + tr("WARNING: the label distance does not fit the profile.")
        else:
            material_line = tr("Material not queried.")
        summary = (tr("Target: %1 (%2:%3)%4\nArticle: %5\nQuantity: %n label(s)", thmjob.label_count(lst))
                   .replace("%1", p.name).replace("%2", p.host)
                   .replace("%3", "515, LPD" if p.transport == thmclient.LPD else str(p.port))
                   .replace("%4", ", " + p.model if p.model else "").replace("%5", article)
                   + "\n" + tr("%n different text(s)", len(lst))
                   + "\n" + tr("Profile: %1").replace("%1", source)
                   + "\n" + material_line + "\n\n" + tr("Print now?"))
        if QMessageBox.question(self, tr("Print THM labels"), summary) != QMessageBox.Yes:
            return
        self.remember()
        self.client.set_target(p.host, p.port)
        self.client.set_job_transport(p.transport, p.lpd_queue)
        self.queue = []
        self.lines = []
        self.device_state.setText(tr("Sending to %1 ...").replace("%1", p.name))
        self.set_busy(True)
        self._start(thmclient.JOB, data)

    def remember(self):
        self.store.update(DIALOG_GROUP, kinds=self.options().kinds, full_designation=self.full.isChecked(),
                          both_ends=self.both_ends.isChecked(), merge=self.merge.isChecked(),
                          copies=self.copies.value(), article=self.article.currentText(),
                          by_hand=self.from_text.isChecked(), free_text=self.free_text.toPlainText())

    def set_busy(self, busy):
        self.busy = busy
        printer = self.current_printer() is not None
        for b in self.device_buttons:
            b.setEnabled(not busy and printer)
        self.print_button.setEnabled(not busy and printer and self.preview.rowCount() > 0)


class PrintersDialog(QDialog):
    """The THM printers: address, the article variant loaded and the print
    profile of that material. Nothing is filled in for the user."""

    def __init__(self, printers, catalog, store, parent=None, layouts=()):
        super().__init__(parent)
        self.printers = [thmprinters.from_dict(thmprinters.to_dict(p)) for p in printers]
        self.catalog = list(catalog)
        self.layouts = list(layouts)
        self.store = store
        self.row = -1
        self.showing = False
        self.setWindowTitle(tr("THM printers"))
        layout = QVBoxLayout(self)
        split = QHBoxLayout()
        layout.addLayout(split, 1)
        lc = QVBoxLayout()
        self.list = QListWidget(self)
        lc.addWidget(self.list, 1)
        lb = QHBoxLayout()
        add_button = QPushButton(tr("Add"), self)
        remove_button = QPushButton(tr("Remove"), self)
        lb.addWidget(add_button)
        lb.addWidget(remove_button)
        lc.addLayout(lb)
        split.addLayout(lc, 1)
        self.form = QWidget(self)
        form = QFormLayout(self.form)
        self.id = QLabel(self.form)
        self.name = QLineEdit(self.form)
        self.model = QLineEdit(self.form)
        self.model.setPlaceholderText(tr("as the printer reports it"))
        self.host = QLineEdit(self.form)
        self.host.setPlaceholderText(tr("IP address or host name"))
        self.port = QSpinBox(self.form)
        self.port.setRange(1, 65535)
        self.transport = QComboBox(self.form)
        self.transport.addItem(tr("RawIP on the port above"), "rawip")
        self.transport.addItem(tr("LPD (port 515, queue lp)"), "lpd")
        self.transport.setToolTip(tr("Choose LPD when the printer takes the connection on its RawIP port but prints "
                                     "nothing; status and material are still asked by RawIP."))
        self.material = QComboBox(self.form)
        self.material.setEditable(True)
        self.material.setInsertPolicy(QComboBox.NoInsert)
        self.usual = QComboBox(self.form)
        self.usual.setEditable(True)
        self.usual.setInsertPolicy(QComboBox.NoInsert)
        seen = set()
        for v in self.catalog:
            seen.add(thmprinters.normalized_material(v.material_no))
            self.material.addItem(thmcatalog.title(v), v.material_no)
            self.usual.addItem(thmcatalog.title(v), v.material_no)
        for v in self.layouts:
            if thmprinters.normalized_material(v.article) in seen:
                continue
            seen.add(thmprinters.normalized_material(v.article))
            self.material.addItem(thmlayouts.title(v), v.article)
            self.usual.addItem(thmlayouts.title(v), v.article)
        self.roller = QLineEdit(self.form)
        self.roller.setPlaceholderText(tr("e.g. the colour and number of the roller fitted"))
        self.loaded_at = QLabel(self.form)
        form.addRow(tr("ID:"), self.id)
        form.addRow(tr("Name:"), self.name)
        form.addRow(tr("Model:"), self.model)
        form.addRow(tr("Address:"), self.host)
        form.addRow(tr("Port:"), self.port)
        form.addRow(tr("Send jobs by:"), self.transport)
        form.addRow(tr("Usual article:"), self._with_choice(self.usual))
        form.addRow(tr("Roller:"), self.roller)
        form.addRow(tr("Article variant loaded:"), self._with_choice(self.material))
        form.addRow(tr("Loading confirmed:"), self.loaded_at)
        self.width_ = _millimetres(self.form)
        self.height_ = _millimetres(self.form)
        self.gap = _millimetres(self.form, 100)
        self.sensor = QComboBox(self.form)
        for s in (thmjob.GAP, thmjob.ENDLESS, thmjob.REFLECT_TOP, thmjob.REFLECT_BOTTOM):
            self.sensor.addItem(thmjob.sensor_title(s), thmjob.sensor_key(s))
        self.columns = QSpinBox(self.form)
        self.columns.setRange(1, 50)
        self.pitch = _millimetres(self.form)
        self.pitch.setSpecialValueText(tr("= label width"))
        self.margin_left = _millimetres(self.form, 100)
        self.margin_right = _millimetres(self.form, 100)
        self.offset_x = _millimetres(self.form, 100)
        self.offset_x.setMinimum(-100)
        self.offset_y = _millimetres(self.form, 100)
        self.offset_y.setMinimum(-100)
        self.font = QSpinBox(self.form)
        self.font.setRange(-5, 9999)
        self.text_size = _millimetres(self.form, 100)
        self.baseline = _millimetres(self.form, 500)
        self.baseline.setSpecialValueText(tr("centred"))
        self.set_heat = QCheckBox(tr("Set speed and heat (H command)"), self.form)
        self.speed = QSpinBox(self.form)
        steps = thmjob.speed_steps(thmjob.MULTIMARK)
        self.speed.setRange(steps[0], steps[-1])
        self.speed.setSuffix(" mm/s")
        self.heat = QSpinBox(self.form)
        self.heat.setRange(thmjob.heat_min(thmjob.MULTIMARK), thmjob.heat_max(thmjob.MULTIMARK))
        self.transfer = QCheckBox(tr("Thermal transfer (with ribbon)"), self.form)
        self.rotate = QCheckBox(tr("Turn the print by 180°"), self.form)
        for label, w in ((tr("Label width:"), self.width_), (tr("Label height:"), self.height_), (tr("Gap:"), self.gap),
                         (tr("Sensor:"), self.sensor), (tr("Columns:"), self.columns),
                         (tr("Column pitch:"), self.pitch), (tr("Margin left:"), self.margin_left),
                         (tr("Margin right:"), self.margin_right), (tr("Offset x:"), self.offset_x),
                         (tr("Offset y:"), self.offset_y), (tr("Font number:"), self.font),
                         (tr("Text size:"), self.text_size), (tr("Text baseline:"), self.baseline)):
            form.addRow(label, w)
        form.addRow(self.set_heat)
        form.addRow(tr("Speed:"), self.speed)
        form.addRow(tr("Heat correction:"), self.heat)
        form.addRow(self.transfer)
        form.addRow(self.rotate)
        split.addWidget(self.form, 2)
        hint = QLabel(tr("An article found in the layout file is printed with its layout; the profile below is for "
                         "articles without one. Label sizes, font and heat are those of your material; the add-on "
                         "fills none in. Try a new profile on one label first."), self)
        hint.setWordWrap(True)
        layout.addWidget(hint)
        buttons = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, self)
        layout.addWidget(buttons)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        add_button.clicked.connect(self.add)
        remove_button.clicked.connect(self.remove_current)
        self.list.currentRowChanged.connect(self._row_changed)
        self.name.textEdited.connect(lambda t: self.list.currentItem() and self.list.currentItem().setText(t))
        for p in self.printers:
            self.list.addItem(p.name)
        if self.printers:
            self.list.setCurrentRow(0)
        else:
            self.show_printer(-1)

    def _with_choice(self, combo):
        box = QWidget(self.form)
        row = QHBoxLayout(box)
        row.setContentsMargins(0, 0, 0, 0)
        row.addWidget(combo, 1)
        button = QPushButton(tr("..."), box)
        button.setToolTip(tr("Choose the material from the catalog, filtered by category, size and colour"))
        row.addWidget(button)

        def choose():
            d = MaterialDialog(thmmaterials.entries(self.layouts, self.catalog, self.printers),
                               combo.currentData() or "", self.store, self)
            if d.exec() != QDialog.Accepted or not d.article():
                return
            i = combo.findData(d.article())
            if i >= 0:
                combo.setCurrentIndex(i)
            else:
                combo.setCurrentText(d.article())
        button.clicked.connect(choose)
        return box

    def _row_changed(self, row):
        self.store_()
        self.show_printer(row)

    def show_printer(self, row):
        self.row = row
        self.form.setEnabled(0 <= row < len(self.printers))
        if not self.form.isEnabled():
            return
        self.showing = True
        p = self.printers[row]
        f = p.profile
        self.id.setText(p.id)
        self.name.setText(p.name)
        self.model.setText(p.model)
        self.host.setText(p.host)
        self.port.setValue(p.port)
        self.transport.setCurrentIndex(max(0, self.transport.findData(thmclient.transport_key(p.transport))))
        for combo, value in ((self.material, p.material_no), (self.usual, p.usual_material_no)):
            i = combo.findData(value)
            if i >= 0:
                combo.setCurrentIndex(i)
            else:
                combo.setCurrentText(value)
        self.roller.setText(p.roller)
        self.loaded_at.setText(_short_time(p.loaded_at) if p.loaded_at else tr("not yet"))
        self.width_.setValue(f.width)
        self.height_.setValue(f.height)
        self.gap.setValue(f.gap)
        self.sensor.setCurrentIndex(max(0, self.sensor.findData(thmjob.sensor_key(f.sensor))))
        self.columns.setValue(f.columns)
        self.pitch.setValue(f.column_pitch)
        self.margin_left.setValue(f.margin_left)
        self.margin_right.setValue(f.margin_right)
        self.offset_x.setValue(f.offset_x)
        self.offset_y.setValue(f.offset_y)
        self.font.setValue(f.font)
        self.text_size.setValue(f.text_size)
        self.baseline.setValue(f.baseline)
        self.set_heat.setChecked(f.set_heat)
        self.speed.setValue(f.speed)
        self.heat.setValue(f.heat)
        self.transfer.setChecked(f.transfer)
        self.rotate.setChecked(f.rotate)
        self.showing = False

    def store_(self):
        if self.showing or not 0 <= self.row < len(self.printers):
            return
        p = self.printers[self.row]
        f = p.profile
        p.name = self.name.text().strip()
        p.model = self.model.text().strip()
        p.host = self.host.text().strip()
        p.port = self.port.value()
        p.transport = thmclient.transport_from_key(self.transport.currentData())

        def chosen(combo):
            i = combo.findText(combo.currentText())
            if i >= 0 and combo.itemData(i):
                return combo.itemData(i)
            return combo.currentText().strip()
        loaded = chosen(self.material)
        if thmprinters.normalized_material(loaded) != thmprinters.normalized_material(p.material_no):
            thmprinters.confirm_loading(p, loaded, self.name_of(loaded), datetime.now())   # entered here: confirmed now
            self.loaded_at.setText(_short_time(p.loaded_at))
        p.usual_material_no = chosen(self.usual)
        p.usual_material_name = self.name_of(p.usual_material_no)
        p.roller = self.roller.text().strip()
        f.width = self.width_.value()
        f.height = self.height_.value()
        f.gap = self.gap.value()
        f.sensor = thmjob.sensor_from_key(self.sensor.currentData()) or thmjob.GAP
        f.columns = self.columns.value()
        f.column_pitch = self.pitch.value()
        f.margin_left = self.margin_left.value()
        f.margin_right = self.margin_right.value()
        f.offset_x = self.offset_x.value()
        f.offset_y = self.offset_y.value()
        f.font = self.font.value()
        f.text_size = self.text_size.value()
        f.baseline = self.baseline.value()
        f.set_heat = self.set_heat.isChecked()
        f.speed = self.speed.value()
        f.heat = self.heat.value()
        f.transfer = self.transfer.isChecked()
        f.rotate = self.rotate.isChecked()

    def name_of(self, material_no):
        want = thmprinters.normalized_material(material_no)
        for v in self.catalog:
            if thmprinters.normalized_material(v.material_no) == want:
                return v.name
        for v in self.layouts:
            if thmprinters.normalized_material(v.article) == want:
                return v.name
        return ""

    def add(self):
        self.store_()
        p = thmprinters.Printer(id=thmprinters.new_id(self.printers),
                                name=tr("THM printer %1").replace("%1", str(len(self.printers) + 1)))
        self.printers.append(p)
        self.list.addItem(p.name)
        self.list.setCurrentRow(len(self.printers) - 1)
        self.name.setFocus()

    def remove_current(self):
        row = self.list.currentRow()
        if row < 0:
            return
        if QMessageBox.question(self, tr("THM printers"), tr('Remove the printer "%1"?').replace(
                "%1", self.printers[row].name)) != QMessageBox.Yes:
            return
        self.row = -1
        del self.printers[row]
        self.list.takeItem(row)
        self.show_printer(self.list.currentRow())

    def accept(self):
        self.store_()
        for i, p in enumerate(self.printers):
            own_profile = thmlayouts.best(self.layouts, p.material_no) < 0   # with a layout: no own profile needed
            error = thmprinters.validate(p, own_profile)
            if error:
                self.list.setCurrentRow(i)
                QMessageBox.warning(self, tr("THM printers"), error)
                return
        super().accept()


def manage_printers(store, parent=None):
    """Label printing > THM printers...: needs no project."""
    st = store.get(PRINTERS_GROUP)
    catalog, layouts = [], []
    path = thmprinters.catalog_file(st)
    if path:
        catalog, _ = thmcatalog.read(path)
    path = thmprinters.layouts_file(st)
    if path:
        layouts, _ = thmlayouts.read(path)
    d = PrintersDialog(thmprinters.load(st), catalog, store, parent, layouts)
    if d.exec() == QDialog.Accepted:
        st = store.get(PRINTERS_GROUP)
        thmprinters.save(st, d.printers)
        store.put(PRINTERS_GROUP, st)
        return True
    return False
