# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Label printing: device tags, terminal, wire and cable markers of the open
project on labels, as PDF, CSV, through the printer driver, or as files for
the marking software of Phoenix Contact, Weidmüller and WAGO.

All project data comes from the public add-on API (markings, elementLabel):
QElectroTech has nothing built in for this add-on.
"""
import os
import sys

from qet_addon import Addon

from labelprint import model, printers

addon = Addon()


def labels_and_selection(ctx):
    labels = model.collect(addon.api, "all")
    tags = model.selection_tags(addon.api, ctx) if ctx.get("selection") else set()
    return labels, tags


@addon.command("print-labels")
def print_labels(ctx):
    labels, tags = labels_and_selection(ctx)
    if not labels:
        addon.notify("The project has nothing to label (no device tags, terminals, wires or cables).", "warning")
        return
    from PySide6.QtWidgets import QApplication
    from labelprint.window import LabelWindow
    app = QApplication.instance() or QApplication(sys.argv[:1])
    templates = model.load_templates(addon.data_dir)
    w = LabelWindow(addon, labels, tags, templates, addon.data_dir)
    w.show()
    w.raise_()
    w.activateWindow()
    app.exec()


@addon.command("labels-pdf")
def labels_pdf(ctx):
    """Without a window: the selection (or everything) as PDF with the last template."""
    labels, tags = labels_and_selection(ctx)
    flt = model.Filter(only=tuple(tags)) if tags else model.Filter()
    chosen = model.apply(labels, flt)
    path = ctx.get("path") or addon.choose_file("save", "Labels as PDF", "PDF (*.pdf)",
                                                 os.path.expanduser("~/labels.pdf"))
    if not path:
        return
    template = model.load_templates(addon.data_dir)[-1]
    from PySide6.QtGui import QGuiApplication
    QGuiApplication.instance() or QGuiApplication(sys.argv[:1])
    msg = printers.by_id("pdf").output(addon, chosen, template, path)
    addon.notify(msg)
    return {"labels": len(chosen), "path": path}


@addon.command("labels-csv")
def labels_csv(ctx):
    labels, tags = labels_and_selection(ctx)
    flt = model.Filter(only=tuple(tags)) if tags else model.Filter()
    chosen = model.apply(labels, flt)
    path = ctx.get("path") or addon.choose_file("save", "Labels as CSV", "CSV (*.csv)",
                                                 os.path.expanduser("~/labels.csv"))
    if not path:
        return
    msg = printers.by_id("csv").output(addon, chosen, model.load_templates(addon.data_dir)[-1], path)
    addon.notify(msg)
    return {"labels": len(chosen), "path": path}


if __name__ == "__main__":
    raise SystemExit(addon.run())
