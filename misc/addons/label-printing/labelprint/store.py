# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Settings of the add-on: one JSON file, settings.json in the add-on's
data folder, a JSON object per group. The window and the command line
(cli.py) read the same file.

The data folder is QET_ADDON_DATA (set by QElectroTech when it starts the
add-on), else <QElectroTech data>/addon-data/<id>, found from where the
add-on is installed (<QElectroTech data>/addons/<id>/), else ~/.qet-labelprint.

The groups and their keys are those the fork up to 1.74.2 kept in its own
settings ("thm_print", "thm_print_dialog", "thm_material_dialog",
"marking_export", "mprintpro"), so legacy.py takes them over as they are.
"""
import json
import os

ADDON_ID = "org.qelectrotech.labelprint"


def data_dir():
    env = os.environ.get("QET_ADDON_DATA", "")
    if env:
        return env
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))   # the add-on folder
    parent = os.path.dirname(here)
    if os.path.basename(parent) == "addons":
        return os.path.join(os.path.dirname(parent), "addon-data", ADDON_ID)
    return os.path.join(os.path.expanduser("~"), ".qet-labelprint")


class Store:
    def __init__(self, folder=None):
        self.folder = folder if folder is not None else data_dir()
        self.path = os.path.join(self.folder, "settings.json") if self.folder else ""
        self._memory = None if self.path else {}

    def _all(self):
        if self._memory is not None:
            return self._memory
        try:
            with open(self.path, encoding="utf-8") as f:
                value = json.load(f)
            return value if isinstance(value, dict) else {}
        except (OSError, ValueError):
            return {}

    def _write(self, data):
        if self._memory is not None:
            self._memory = data
            return
        os.makedirs(self.folder, exist_ok=True)
        tmp = self.path + ".part"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, indent=1, sort_keys=True)
        os.replace(tmp, self.path)

    def exists(self):
        return self._memory is None and os.path.isfile(self.path)

    def get(self, group):
        value = self._all().get(group, {})
        return dict(value) if isinstance(value, dict) else {}

    def put(self, group, values):
        data = self._all()
        data[group] = dict(values)
        self._write(data)

    def update(self, group, **values):
        d = self.get(group)
        d.update(values)
        self.put(group, d)
        return d


def memory():
    """A store kept in memory only (tests)."""
    return Store(folder="")
