# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Export markers: the wire, terminal, device and cable markers of the
project for the marking software of Phoenix Contact, Weidmüller or WAGO,
or as neutral CSV; with Weidmüller also handed to M-Print PRO.
Port of sources/marking/markingexportdialog.cpp. The label list of the
same dialog is QElectroTech's own (Export labels for printing...)."""
import os
import tempfile

from PySide6.QtWidgets import (QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFileDialog, QFormLayout,
                               QGroupBox, QHBoxLayout, QLabel, QLineEdit, QMessageBox, QPushButton, QSpinBox,
                               QVBoxLayout)

from .. import marking, mprintpro
from ..i18n import tr

GROUP = "marking_export"
MPRINT_GROUP = "mprintpro"


class MarkingDialog(QDialog):
    def __init__(self, project, store, parent=None):
        super().__init__(parent)
        self.project = project
        self.store = store
        self.setWindowTitle(tr("Export markers"))
        project.refresh()
        s = store.get(GROUP)
        main = QVBoxLayout(self)
        ff = QFormLayout()
        self.format = QComboBox(self)
        for f in (marking.PHOENIX, marking.WEIDMUELLER, marking.WAGO, marking.NEUTRAL):
            self.format.addItem(marking.format_title(f), f)
        remembered = marking.format_from_key(str(s.get("format", "phoenix"))) or marking.PHOENIX
        self.format.setCurrentIndex(max(0, self.format.findData(remembered)))
        ff.addRow(tr("Marking software:"), self.format)
        main.addLayout(ff)
        self.hint = QLabel(self)
        self.hint.setWordWrap(True)
        self.hint.setStyleSheet("color: palette(mid);")
        main.addWidget(self.hint)
        kinds = QGroupBox(tr("Markers"), self)
        kl = QHBoxLayout(kinds)
        flags = int(s.get("kinds", marking.ALL_KINDS))
        self.wires = QCheckBox(tr("Wires"), kinds)
        self.terminals = QCheckBox(tr("Terminals"), kinds)
        self.devices = QCheckBox(tr("Devices"), kinds)
        self.cables = QCheckBox(tr("Cables"), kinds)
        for box, flag in ((self.wires, marking.WIRE), (self.terminals, marking.TERMINAL),
                          (self.devices, marking.DEVICE), (self.cables, marking.CABLE)):
            box.setChecked(bool(flags & flag))
            kl.addWidget(box)
        main.addWidget(kinds)
        rng = QGroupBox(tr("Range"), self)
        rf = QFormLayout(rng)
        folios = project.folio_count()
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
        self.plant = QComboBox(rng)
        self.plant.addItem(tr("All"), "")
        for p in project.places("plant"):
            self.plant.addItem("=" + p, p)
        self.location = QComboBox(rng)
        self.location.addItem(tr("All"), "")
        for l in project.places("location"):
            self.location.addItem("+" + l, l)
        rf.addRow(tr("Plant (=):"), self.plant)
        rf.addRow(tr("Location (+):"), self.location)
        main.addWidget(rng)
        self.full = QCheckBox(tr("Full reference designation (=plant+location-device)"), self)
        self.full.setChecked(bool(s.get("full_designation", True)))
        self.both_ends = QCheckBox(tr("A marker at each end of wires and cables"), self)
        self.both_ends.setChecked(bool(s.get("both_ends", True)))
        main.addWidget(self.full)
        main.addWidget(self.both_ends)
        mp = mprintpro.load(store.get(MPRINT_GROUP))
        self.weidmueller = QGroupBox(tr("Weidmüller printer"), self)
        wf = QFormLayout(self.weidmueller)
        self.printer = QComboBox(self.weidmueller)
        for p in (mprintpro.PRINTJET, mprintpro.THM):
            self.printer.addItem(mprintpro.printer_title(p), p)
        self.printer.setCurrentIndex(max(0, self.printer.findData(mp.printer)))
        wf.addRow(tr("Printer:"), self.printer)
        self.materials = []
        for slot in mprintpro.SLOTS:
            c = QComboBox(self.weidmueller)
            c.setEditable(True)
            c.setToolTip(tr("Weidmüller material number; type another one if your markers differ"))
            wf.addRow(mprintpro.slot_title(slot), c)
            self.materials.append(c)
        er = QHBoxLayout()
        self.exe = QLineEdit(mprintpro.find_exe(mp), self.weidmueller)
        self.exe.setPlaceholderText(tr("MPrintPRO.exe not found"))
        pick = QPushButton(tr("..."), self.weidmueller)
        er.addWidget(self.exe)
        er.addWidget(pick)
        wf.addRow(tr("M-Print PRO:"), er)
        self.print_now = QCheckBox(tr("Print at once (without showing M-Print PRO)"), self.weidmueller)
        self.print_now.setChecked(mp.print)
        wf.addRow("", self.print_now)
        self.open = QPushButton(tr("Open in M-Print PRO"), self.weidmueller)
        wf.addRow("", self.open)
        main.addWidget(self.weidmueller)
        self.count = None
        self.fill_materials()
        for slot in mprintpro.SLOTS:
            own = mp.materials[slot]
            if own:
                at = -1
                for i in range(self.materials[slot].count()):
                    if self.materials[slot].itemText(i).startswith(own):
                        at = i
                        break
                if at >= 0:
                    self.materials[slot].setCurrentIndex(at)
                else:
                    self.materials[slot].setEditText(own)
        self.printer.currentIndexChanged.connect(self.fill_materials)
        pick.clicked.connect(self._pick_exe)
        self.open.clicked.connect(self.open_in_mprintpro)
        self.count = QLabel(self)
        main.addWidget(self.count)
        buttons = QDialogButtonBox(QDialogButtonBox.Cancel, self)
        export_button = buttons.addButton(tr("Export..."), QDialogButtonBox.AcceptRole)
        export_button.setDefault(True)
        main.addWidget(buttons)
        buttons.rejected.connect(self.reject)
        export_button.clicked.connect(self.export_file)
        for b in (self.wires, self.terminals, self.devices, self.cables, self.full, self.both_ends):
            b.toggled.connect(self.update_count)
        for spin in (self.folio_from, self.folio_to):
            spin.valueChanged.connect(self.update_count)
        for c in (self.format, self.plant, self.location):
            c.currentIndexChanged.connect(self.update_count)
        self.update_count()

    def _pick_exe(self):
        path, _ = QFileDialog.getOpenFileName(self, tr("M-Print PRO"), self.exe.text(),
                                              tr("M-Print PRO (MPrintPRO.exe)"))
        if path:
            self.exe.setText(os.path.normpath(path))

    def options(self):
        o = marking.Options()
        o.kinds = ((marking.WIRE if self.wires.isChecked() else 0) | (marking.TERMINAL if self.terminals.isChecked() else 0)
                   | (marking.DEVICE if self.devices.isChecked() else 0) | (marking.CABLE if self.cables.isChecked() else 0))
        o.folio_from = min(self.folio_from.value(), self.folio_to.value())
        o.folio_to = max(self.folio_from.value(), self.folio_to.value())
        o.plant = self.plant.currentData() or ""
        o.location = self.location.currentData() or ""
        o.full_designation = self.full.isChecked()
        o.both_ends = self.both_ends.isChecked()
        o.format = self.format.currentData()
        if o.format == marking.WEIDMUELLER:
            o.materials = mprintpro.materials_by_key(self.mprint_settings())
        return o

    def update_count(self, *_):
        if self.count is None:
            return
        o = self.options()
        self.weidmueller.setVisible(o.format == marking.WEIDMUELLER)
        self.open.setEnabled(o.kinds != 0)
        self.hint.setText({
            marking.PHOENIX: tr('In PROJECT complete: File > Data exchange, assign the column "Material" once in '
                                "the material mapping."),
            marking.WEIDMUELLER: tr("Open in M-Print PRO hands every material its own file. Export... writes one "
                                    'file for the import filter "VK Text Format": reference column "Referenz" '
                                    '(material numbers), quantity column "Anzahl".'),
            marking.WAGO: tr('In Smart Script: import with a template and assign the column "Beschriftung"; choose '
                             "the marker type there."),
        }.get(o.format, tr("Every column, for any other marking software.")))
        if not o.kinds:
            self.count.setText(tr("Choose at least one kind of marker."))
            return
        _, n = marking.write(self.project.markers(o), o.format, o.materials)
        self.count.setText(tr("%n marker(s) will be exported.", n))

    def remember(self):
        o = self.options()
        self.store.update(GROUP, format=o.format, kinds=o.kinds, full_designation=o.full_designation,
                          both_ends=o.both_ends)
        if o.format == marking.WEIDMUELLER:
            self.store.put(MPRINT_GROUP, mprintpro.save(self.store.get(MPRINT_GROUP), self.mprint_settings()))

    def fill_materials(self, *_):
        printer = self.printer.currentData()
        for slot in mprintpro.SLOTS:
            self.materials[slot].clear()
            for number, name in mprintpro.catalog(printer, slot):
                self.materials[slot].addItem(number + " – " + name, number)
        self.update_count()

    def mprint_settings(self):
        s = mprintpro.Settings(printer=self.printer.currentData())
        for slot in mprintpro.SLOTS:   # the number is what the line starts with
            s.materials[slot] = self.materials[slot].currentText().split(" ")[0].strip()
        s.exe = self.exe.text().strip()
        s.print = self.print_now.isChecked()
        return s

    def open_in_mprintpro(self):
        o = self.options()
        if not o.kinds:
            return
        s = self.mprint_settings()
        if not mprintpro.find_exe(s):
            QMessageBox.warning(self, tr("Open in M-Print PRO"),
                                tr('M-Print PRO was not found. Choose MPrintPRO.exe with "...".'))
            return
        folder = os.path.join(self.project.folder(), "Beschriftung") if self.project.file_path() \
            else os.path.join(tempfile.gettempdir(), "qet_beschriftung")
        base = self.project.base_name() or tr("project")
        jobs, error = mprintpro.write_jobs(self.project.markers(o), s, folder, base)
        if not jobs:
            QMessageBox.warning(self, tr("Open in M-Print PRO"), error or tr("No markers to print."))
            return
        self.remember()
        error = mprintpro.open_jobs(jobs, s)
        if error:
            QMessageBox.warning(self, tr("Open in M-Print PRO"), error)
            return
        lines = [tr("%1 – %2: %n marker(s)", j.markers).replace("%1", j.material).replace(
            "%2", j.material_name or tr("own material")) for j in jobs]
        QMessageBox.information(self, tr("Open in M-Print PRO"),
                                tr("Handed to M-Print PRO:") + "\n" + "\n".join(lines) + "\n\n" + os.path.normpath(folder))

    def export_file(self):
        o = self.options()
        if not o.kinds:
            return
        s = self.store.get(GROUP)
        folder = s.get("dir", "") or self.project.folder()
        base = self.project.base_name() or tr("project")
        suggested = os.path.join(folder, base + "_Beschriftung_" + o.format + ".csv")
        path, _ = QFileDialog.getSaveFileName(self, tr("Export markers"), suggested, tr("CSV files (*.csv)"))
        if not path:
            return
        self.store.update(GROUP, dir=os.path.dirname(os.path.abspath(path)))
        self.remember()
        try:
            data, n = marking.write(self.project.markers(o), o.format, o.materials)
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
        except (OSError, marking.QueryError) as e:
            QMessageBox.warning(self, tr("Export markers"), tr("The file could not be written: %1").replace("%1", str(e)))
            return
        QMessageBox.information(self, tr("Export markers"),
                                tr("%n marker(s) written to %1.", n).replace("%1", os.path.normpath(path)))
        self.accept()
