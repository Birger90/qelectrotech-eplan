# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Choose a material as in M-Print PRO: the article variants in a table,
filtered by text, category, size, colour and sides, only the printable
ones or only those loaded on a printer. Port of thmmaterialdialog.cpp."""
from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QAbstractItemView, QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFormLayout,
                               QHBoxLayout, QHeaderView, QLabel, QLineEdit, QTableWidget, QTableWidgetItem,
                               QVBoxLayout)

from ..i18n import tr
from ..thm import materials as thmmaterials

GROUP = "thm_material_dialog"


def _choices(all_text, values, parent):
    c = QComboBox(parent)
    c.addItem(all_text, "")
    for v in values:
        c.addItem(v, v)
    return c


def _select(combo, value):
    i = combo.findData(value)
    if i >= 0:
        combo.setCurrentIndex(i)


class MaterialDialog(QDialog):
    def __init__(self, entries, current, store, parent=None):
        super().__init__(parent)
        self.entries = entries
        self.store = store
        self.setWindowTitle(tr("Choose material"))
        self.setObjectName("thm_material_dialog")
        layout = QVBoxLayout(self)
        s = store.get(GROUP)
        filters = QFormLayout()
        layout.addLayout(filters)
        self.text = QLineEdit(self)
        self.text.setObjectName("thm_material_text")
        self.text.setPlaceholderText(tr("name or number, e.g. ESG 6/15 or 2619950000"))
        self.text.setClearButtonEnabled(True)
        filters.addRow(tr("Search:"), self.text)
        row = QHBoxLayout()
        self.category = _choices(tr("All categories"), thmmaterials.categories(entries), self)
        self.category.setObjectName("thm_material_category")
        self.size = _choices(tr("All sizes"), thmmaterials.sizes(entries), self)
        self.size.setObjectName("thm_material_size")
        self.colour = _choices(tr("All colours"), thmmaterials.colours(entries), self)
        self.colour.setObjectName("thm_material_colour")
        self.sides = QComboBox(self)
        self.sides.setObjectName("thm_material_sides")
        self.sides.addItem(tr("One- and two-sided"), 0)
        self.sides.addItem(tr("One-sided"), 1)
        self.sides.addItem(tr("Two-sided"), 2)
        for c in (self.category, self.size, self.colour, self.sides):
            row.addWidget(c)
        filters.addRow(tr("Filter:"), row)
        _select(self.category, s.get("category", ""))
        _select(self.colour, s.get("colour", ""))
        _select(self.size, s.get("size", ""))
        self.sides.setCurrentIndex(max(0, min(2, int(s.get("sides", 0) or 0))))
        checks = QHBoxLayout()
        self.printable = QCheckBox(tr("Only what the add-on can print"), self)
        self.printable.setObjectName("thm_material_printable")
        self.printable.setChecked(bool(s.get("printable", True)))
        self.loaded = QCheckBox(tr("Only what a printer is loaded with"), self)
        self.loaded.setObjectName("thm_material_loaded")
        self.loaded.setChecked(bool(s.get("loaded", False)))
        checks.addWidget(self.printable)
        checks.addWidget(self.loaded)
        checks.addStretch()
        layout.addLayout(checks)
        self.table = QTableWidget(0, 9, self)
        self.table.setObjectName("thm_material_table")
        self.table.setHorizontalHeaderLabels([tr("Name"), tr("Number"), tr("Category"), tr("Size"), tr("Colour"),
                                              tr("Columns"), tr("Sides"), tr("Loaded on"), tr("Note")])
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeToContents)
        self.table.horizontalHeader().setStretchLastSection(True)
        self.table.verticalHeader().setVisible(False)
        self.table.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self.table.setSelectionBehavior(QAbstractItemView.SelectRows)
        self.table.setSelectionMode(QAbstractItemView.SingleSelection)
        self.table.setSortingEnabled(True)
        layout.addWidget(self.table, 1)
        self.count = QLabel(self)
        self.count.setObjectName("thm_material_count")
        layout.addWidget(self.count)
        buttons = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, self)
        layout.addWidget(buttons)
        ok = buttons.button(QDialogButtonBox.Ok)
        ok.setText(tr("Take material"))
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        self.table.cellDoubleClicked.connect(lambda *_: self.chosen() and self.accept())
        self.table.itemSelectionChanged.connect(lambda: ok.setEnabled(self.chosen() is not None))
        self.text.textChanged.connect(self.fill)
        for c in (self.category, self.size, self.colour, self.sides):
            c.currentIndexChanged.connect(self.fill)
        for c in (self.printable, self.loaded):
            c.toggled.connect(self.fill)
        self.finished.connect(self._remember)
        self.fill()
        if current.strip():
            for r in range(self.table.rowCount()):
                if self.table.item(r, 1).text() == current.strip():
                    self.table.selectRow(r)
                    self.table.scrollToItem(self.table.item(r, 0))
                    break
        ok.setEnabled(self.chosen() is not None)
        self.resize(max(self.width(), 900), max(self.height(), 520))

    def _remember(self):
        self.store.put(GROUP, {"category": self.category.currentData(), "colour": self.colour.currentData(),
                               "size": self.size.currentData(), "sides": self.sides.currentIndex(),
                               "printable": self.printable.isChecked(), "loaded": self.loaded.isChecked()})

    def fill(self):
        f = thmmaterials.Filter(text=self.text.text(), category=self.category.currentData() or "",
                                size=self.size.currentData() or "", colour=self.colour.currentData() or "",
                                sides=int(self.sides.currentData() or 0),
                                printable_only=self.printable.isChecked(), loaded_only=self.loaded.isChecked())
        self.table.setSortingEnabled(False)
        self.table.setRowCount(0)
        shown = 0
        for i, e in enumerate(self.entries):
            if not thmmaterials.matches(e, f):
                continue
            r = self.table.rowCount()
            self.table.insertRow(r)
            values = [e.name, e.article, e.category, e.size_text(), e.colour,
                      str(e.columns) if e.columns > 0 else "", tr("two") if e.two_sided else tr("one"),
                      ", ".join(e.loaded_on),
                      e.refusal or ("" if e.has_layout else tr("no layout: the printer's own profile"))]
            for column, text in enumerate(values):
                item = QTableWidgetItem(text)
                if column == 0:
                    item.setData(Qt.UserRole, i)
                if e.refusal:
                    item.setToolTip(e.refusal)
                self.table.setItem(r, column, item)
            shown += 1
        self.table.setSortingEnabled(True)
        self.count.setText(tr("%1 of %2 materials").replace("%1", str(shown)).replace("%2", str(len(self.entries))))

    def chosen(self):
        for item in self.table.selectedItems():
            first = self.table.item(item.row(), 0)
            if first is None:
                continue
            i = first.data(Qt.UserRole)
            if isinstance(i, int) and 0 <= i < len(self.entries):
                return self.entries[i]
        return None

    def article(self):
        e = self.chosen()
        return e.article if e else ""

    def name(self):
        e = self.chosen()
        return e.name if e else ""
