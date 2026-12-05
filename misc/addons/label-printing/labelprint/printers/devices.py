# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Label printers with their own printer languages: the places where they plug in.

None of these is implemented. A backend for one of them writes the
printer's own language (for example ZPL for Zebra), and it is switched on
only once the language reference it follows is named in ``reference`` and
its output was printed on such a printer. Until then the system printer
driver (backend "system") is the way to these printers.

Weidmüller THM printers (cab JScript) are not here: they have their own
window, Label printing > Print THM labels... (labelprint.thm, moved out of
QElectroTech's core with the commands it had).
"""
from .base import Backend


class Device(Backend):
    available = False
    verified = False

    def __init__(self, ident, title, reference_hint):
        self.id = ident
        self.title = title
        self.reason = (f"{title}: not implemented. No manufacturer documentation was checked and no "
                       f"printer was available to test ({reference_hint}). Use the system printer driver.")


BACKENDS = [
    Device("brother", "Brother P-touch / QL", "P-touch Template / raster command reference"),
    Device("zebra", "Zebra (ZPL)", "ZPL II programming guide"),
    Device("brady", "Brady", "Brady printer command reference"),
]
