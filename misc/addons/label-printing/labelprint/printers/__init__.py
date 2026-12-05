# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Where labels go. Each backend is a module with a class derived from Backend.

``verified`` says whether the output was checked against the device or the
manufacturer's software. Only verified backends are offered by default;
the others are listed as "not available" with the reason, so nobody takes
them for working printer support.

Status (December 2026):
  pdf        PDF file, vector, sheet size of the template           verified (PDF read back in tests)
  system     the operating system's printer driver (QPrinter)       verified for "print to PDF" only;
                                                                    real printers depend on their driver
  csv        CSV file for any label software                        verified (read back in tests)
  phoenix    file for Phoenix Contact's marking software            written by labelprint.marking (port
  weidmueller file for Weidmüller's marking software                of the fork's built-in export (up to 1.74.2), compared
  wago       file for WAGO's marking software                       byte for byte in test_core_parity)
  brother, zebra, cab, brady: printer languages                     NOT AVAILABLE: no documentation
                                                                    checked, no device to test
"""
from .base import Backend, NotAvailable
from . import files, marking, devices

BACKENDS = files.BACKENDS + marking.BACKENDS + devices.BACKENDS


def available():
    return [b for b in BACKENDS if b.available]


def by_id(backend_id):
    for b in BACKENDS:
        if b.id == backend_id:
            return b
    raise KeyError(backend_id)


__all__ = ["Backend", "NotAvailable", "BACKENDS", "available", "by_id"]
