# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""PDF, CSV and the system printer."""
from .base import Backend
from .. import model


class Pdf(Backend):
    id = "pdf"
    title = "PDF file"
    available = True
    verified = True
    suffix = "pdf"

    def output(self, addon, labels, template, path=None, parent=None):
        from .. import render
        n = render.write_pdf(path, labels, template)
        return f"{len(labels)} labels on {n} sheet(s): {path}"


class Csv(Backend):
    id = "csv"
    title = "CSV file"
    available = True
    verified = True
    suffix = "csv"

    def output(self, addon, labels, template, path=None, parent=None):
        with open(path, "w", encoding="utf-8-sig", newline="") as f:
            f.write(model.to_csv(labels, template))
        return f"{len(labels)} labels: {path}"


class System(Backend):
    id = "system"
    title = "Printer (system driver)"
    available = True
    verified = False     # depends on each printer's driver
    reason = ""

    def output(self, addon, labels, template, path=None, parent=None):
        from PySide6.QtPrintSupport import QPrintDialog, QPrinter
        from .. import render
        printer = QPrinter(QPrinter.HighResolution)
        if path:  # tests and "print to file"
            printer.setOutputFormat(QPrinter.PdfFormat)
            printer.setOutputFileName(path)
        else:
            dialog = QPrintDialog(printer, parent)
            if dialog.exec() != QPrintDialog.Accepted:
                return "not printed"
        n = render.print_labels(printer, labels, template)
        return f"{len(labels)} labels sent to {printer.printerName() or 'the printer'} ({n} sheet(s))"


BACKENDS = [Pdf(), Csv(), System()]
