# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Label printing: device tags, terminal, wire and cable markers of the open
project on labels, as PDF, CSV, through the printer driver, as files for
the marking software of Phoenix Contact, Weidmüller and WAGO, handed to
M-Print PRO, or printed straight on a Weidmüller THM printer.

All project data comes from the public add-on API (the read-only query,
filePath, folioCount, elementLabel): QElectroTech has nothing built in for
this add-on. Up to fork 1.74.2 the marking export and the THM print were
part of QElectroTech; they moved here unchanged (tests/parity compares the
bytes with what the core wrote).
"""
import os
import sys

from qet_addon import Addon

from labelprint import legacy, marking, model, printers
from labelprint.store import Store

addon = Addon()
_store = None


def store():
    """The settings file, QElectroTech's former settings taken over once."""
    global _store
    if _store is None:
        _store = Store()
        note = legacy.take_over(_store)
        if note:
            addon.notify(note)
    return _store


def application():
    from PySide6.QtWidgets import QApplication
    return QApplication.instance() or QApplication(sys.argv[:1])


def project():
    from labelprint.project import Project
    return Project(addon.api)


@addon.command("print-thm")
def print_thm(ctx):
    """Label printing > Print THM labels...: works without a project too
    (texts typed by hand)."""
    app = application()
    from labelprint.ui.thm_dialog import ThmPrintDialog
    has_project = bool(ctx.get("project")) or bool(addon.current_project())
    d = ThmPrintDialog(project() if has_project else None, store())
    d.show()
    d.raise_()
    d.activateWindow()
    app.exec()


@addon.command("thm-printers")
def thm_printers(ctx):
    application()
    from labelprint.ui.thm_dialog import manage_printers
    manage_printers(store())


@addon.command("export-marking")
def export_marking(ctx):
    """Label printing > Export markers...; with "path" and "format" in the
    context (tests, other add-ons) the file is written without a window."""
    if ctx.get("path"):
        fmt = marking.format_from_key(ctx.get("format", "neutral")) or marking.NEUTRAL
        kinds = marking.kinds_from_keys(ctx.get("kinds", "all")) or marking.ALL_KINDS
        o = marking.Options(kinds=kinds, format=fmt, full_designation=not ctx.get("short", False),
                            both_ends=not ctx.get("oneEnd", False))
        project().refresh()
        data, n = marking.write(marking.collect(addon.api, o), fmt)
        with open(ctx["path"], "wb") as f:
            f.write(data)
        return {"markers": n, "path": ctx["path"]}
    app = application()
    from labelprint.ui.marking_dialog import MarkingDialog
    d = MarkingDialog(project(), store())
    d.show()
    d.raise_()
    d.activateWindow()
    app.exec()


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
