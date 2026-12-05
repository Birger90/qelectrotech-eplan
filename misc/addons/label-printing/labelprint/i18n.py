# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Texts for people, written in English; other languages from
i18n/<lang>.json beside this package ({"English text": "translation"}).

The language is QElectroTech's (QET_ADDON_LANG, set by the add-on host),
else the system's. A text without a translation stays English.
"""
import json
import locale
import os

_HERE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "i18n")
_table = None


def language():
    lang = os.environ.get("QET_ADDON_LANG", "")
    if not lang:
        try:
            lang = locale.getlocale()[0] or ""
        except ValueError:
            lang = ""
    return lang.split("_")[0].split("-")[0].lower()


def _load():
    global _table
    if _table is None:
        _table = {}
        path = os.path.join(_HERE, language() + ".json")
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as f:
                _table = {k: v for k, v in json.load(f).items() if v}
    return _table


def tr(text, n=None):
    """The translation of @p text; with @p n, "%n" becomes n (and the
    plural form "(s)" is kept as the table gives it)."""
    out = _load().get(text, text)
    if n is not None:
        out = out.replace("%n", str(n))
    return out


def reset(lang=None):
    """For the tests: use another language from now on."""
    global _table
    _table = None
    if lang is not None:
        os.environ["QET_ADDON_LANG"] = lang
