# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The cases compared between the fork's built-in label printing (last released in 1.74.2; golden files from commit 345237416)
(the reference, run once by make_golden.py while it was still in the core)
and this add-on (test_core_parity.py). Each case: a name, the command of
the old core (after "qelectrotech") and of the add-on's cli.py, with
{project} and {out} filled in."""

PROJECTS = ["industrial.qet", "schema_indus.qet", "tableau_domestique.qet", "affuteuse_250h.qet",
            "cablage-eclairages_sikli-v5.qet", "photovoltaique.qet"]

THM_PROFILE = ["--width", "15", "--height", "6", "--gap", "2", "--text-size", "2.5"]
THM_COLUMNS = ["--width", "15", "--height", "6", "--gap", "2", "--columns", "4", "--pitch", "17",
               "--text-size", "2.5", "--speed", "75", "--heat", "5"]

MARKING = [
    ("neutral", ["--format", "neutral"]),
    ("phoenix", ["--format", "phoenix"]),
    ("wago", ["--format", "wago"]),
    ("weidmueller", ["--format", "weidmueller"]),
    ("weidmueller_thm", ["--printer", "thm"]),
    ("weidmueller_material", ["--material", "Klemme=2007190000,Draht=2437870000"]),
    ("short_oneend", ["--format", "neutral", "--short", "--one-end"]),
    ("terminals", ["--format", "phoenix", "--kinds", "terminals"]),
    ("folios_1_2", ["--format", "neutral", "--folios", "1-2"]),
]
THM = [
    ("thm_text", ["--kinds", "all"] + THM_PROFILE),
    ("thm_text_columns", ["--kinds", "wires,terminals", "--copies", "2"] + THM_COLUMNS),
    ("thm_text_nomerge", ["--kinds", "devices", "--no-merge", "--full", "--rotate"] + THM_PROFILE),
    ("thm_picture", ["--kinds", "all", "--picture"] + THM_PROFILE),
    ("thm_picture_columns", ["--kinds", "terminals,cables", "--picture"] + THM_COLUMNS),
]
MPRINT = [("mprint_jobs", ["--mprint", "--printer", "thm"])]


def core_commands():
    for name, args in MARKING:
        yield name, ["--export-marking", "{project}", "{out}.csv"] + args, "{out}.csv"
    for name, args in THM:
        yield name, ["--thm-prn", "{project}", "{out}.prn"] + args, "{out}.prn"
    for name, args in MPRINT:
        yield name, ["--export-marking", "{project}", "{out}"] + args, "{out}"


def addon_commands():
    for name, args in MARKING:
        yield name, ["export-marking", "{project}", "{out}.csv"] + args, "{out}.csv"
    for name, args in THM:
        yield name, ["thm-prn", "{project}", "{out}.prn"] + args, "{out}.prn"
    for name, args in MPRINT:
        yield name, ["export-marking", "{project}", "{out}"] + args, "{out}"
