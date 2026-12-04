# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Files for the marking software of Phoenix Contact, Weidmüller and WAGO.

Written by QElectroTech's own marking export (API method exportMarking),
not by this add-on: the formats are QElectroTech's, the add-on only picks
them. Needs the "files.write" permission.
"""
import json

from .base import Backend


class Marking(Backend):
    available = True
    verified = False      # verified as far as QElectroTech's export is
    needs = ("files.write",)

    def __init__(self, ident, title, fmt, suffix):
        self.id = ident
        self.title = title
        self.format = fmt
        self.suffix = suffix

    def output(self, addon, labels, template, path=None, parent=None):
        kinds = sorted({{"device": "devices", "terminal": "terminals", "strip": "terminals",
                         "wire": "wires", "cable": "cables"}[lab.kind] for lab in labels})
        n = addon.api.exportMarking(path, self.format, json.dumps({"kinds": ",".join(kinds) or "all"}))
        if n < 0:
            raise RuntimeError(f"QElectroTech could not write {path}")
        return f"{n} markers for {self.title}: {path}"


BACKENDS = [
    Marking("phoenix", "Phoenix Contact marking software (file)", "phoenix", "csv"),
    Marking("weidmueller", "Weidmüller marking software (file)", "weidmueller", "csv"),
    Marking("wago", "WAGO marking software (file)", "wago", "csv"),
]
