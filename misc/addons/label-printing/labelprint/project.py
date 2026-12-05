# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""What the dialogs need of the open project, through the add-on API
(permission project.read): its file, its folios, its places, its markers."""
import os

from . import marking


class Project:
    def __init__(self, api):
        self.api = api

    def refresh(self):
        """The project database rebuilt, as QElectroTech's own marking
        dialogs did before reading (API refreshDatabase, from API 1.1)."""
        try:
            self.api.refreshDatabase()
        except Exception:   # an older QElectroTech without it: read as it is
            pass

    def file_path(self):
        try:
            return self.api.filePath() or ""
        except Exception:
            return ""

    def base_name(self):
        """QFileInfo::completeBaseName(): the name without its last suffix."""
        name = os.path.basename(self.file_path())
        return name.rsplit(".", 1)[0] if "." in name else name

    def folder(self):
        p = self.file_path()
        return os.path.dirname(os.path.abspath(p)) if p else ""

    def folio_count(self):
        try:
            return int(self.api.folioCount())
        except Exception:
            return 0

    def places(self, column):
        assert column in ("plant", "location")
        rows = self.api.query("SELECT DISTINCT %s AS v FROM qet_locations "
                              "WHERE COALESCE(%s, '') <> '' ORDER BY %s" % (column, column, column))
        return [str(r.get("v", "")) for r in rows or []]

    def markers(self, options):
        return marking.collect(self.api, options)
