# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Files for the marking software of Phoenix Contact, Weidmüller and WAGO,
written by this add-on (labelprint.marking), from the labels chosen in the
window. The column layouts are described in docs/marking.md."""
from .base import Backend
from .. import marking

_KINDS = {"wire": marking.WIRE, "cable": marking.CABLE, "device": marking.DEVICE,
          "terminal": marking.TERMINAL, "strip": marking.TERMINAL}


def to_items(labels):
    return [marking.Item(kind=_KINDS.get(l.kind, marking.DEVICE), text=l.text, target=l.target, group=l.group,
                         plant=l.plant, location=l.location, folio=l.folio_number, folio_number=l.folio,
                         manufacturer=l.manufacturer, article=l.article, count=l.count,
                         strip_marker=l.kind == "strip") for l in labels]


class Marking(Backend):
    available = True
    verified = False      # the import of each maker's software is not tried here
    needs = ()

    def __init__(self, ident, title, fmt, suffix):
        self.id = ident
        self.title = title
        self.format = fmt
        self.suffix = suffix

    def output(self, addon, labels, template, path=None, parent=None):
        data, n = marking.write(to_items(labels), self.format)
        with open(path, "wb") as f:
            f.write(data)
        return f"{n} markers for {self.title}: {path}"


BACKENDS = [
    Marking("phoenix", "Phoenix Contact marking software (file)", marking.PHOENIX, "csv"),
    Marking("weidmueller", "Weidmüller marking software (file)", marking.WEIDMUELLER, "csv"),
    Marking("wago", "WAGO marking software (file)", marking.WAGO, "csv"),
]
