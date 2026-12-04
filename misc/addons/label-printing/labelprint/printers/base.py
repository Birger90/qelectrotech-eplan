# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The interface every label output implements."""


class NotAvailable(Exception):
    pass


class Backend:
    id = ""
    title = ""
    available = False
    verified = False
    reason = ""            # why it is not available
    suffix = ""            # file suffix, empty: no file (printer)
    needs = ()             # permissions it needs beyond project.read

    def output(self, addon, labels, template, path=None, parent=None):
        """Write or print ``labels``. Returns a short text for the user."""
        raise NotAvailable(self.reason or f"{self.title} is not available")
