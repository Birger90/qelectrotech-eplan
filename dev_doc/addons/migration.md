# Moving the fork's importers and tools into add-ons (phase 9, preparation)

Nothing has been removed from the core yet, and nothing will be until the
add-on version of a feature produces the same result. The rule:

1. Build the add-on next to the core feature. Both stay available.
2. Prove they are equal on the fork's real test files. The same input goes
   through both, and the projects must come out the same, compared by
   `qelectrotech --export-info` / `--export-wiring` / `--export-links` and,
   where the importer has one, its own check script.
3. Only then remove the core entry, in a commit of its own that names the
   comparison.

## Inventory (fork master, 4 Dec 2026)

| Feature | Today | Python tool | Candidate | Why |
|---|---|---|---|---|
| sPlan 8 import | C++ dialog starts `splan_nach_qet.py` with QProcess | `tools/splan_import` (9 files, 3.9k lines) | **first** | already a Python program writing the project through the script API; only the dialog is C++ |
| WSCAD import | same dialog, `wscad_nach_qet.py` | `tools/wscad_import` (5, 3.5k) | yes | as sPlan |
| Elektroplanung (.epr) | same dialog, `epr_nach_qet.py` | `tools/epr_import` (3, 3.7k) | yes | as sPlan |
| FluidSIM (.circ) | C++ starts `fluidsim_plan.py` | `tools/fluidsim_import` (8, 5.7k) | yes | as sPlan; needs `project.write` |
| EPLAN export archive (.epdz) | C++ starts `epdz_nach_qet.py` | `tools/eplan_import` (40, 11.9k) | yes, later | large; check the import consent text moves along |
| PDF plan import | Python only | `tools/pdf_import` | yes | not in the menu today; an importer contribution adds it |
| DWG reader | C++ (`sources/import/eplandxf/dwgreader.*`) | `tools/dwg` | maybe | used by the C++ part importer too; it would need a mesh/outline exchange like the CAD one |
| EPLAN .zw1 project import | C++ | – | no | C++, tied to the EPLAN part importer |
| EDZ / Data Portal / macro packages / manufacturer portals | C++ | `tools/herstellerportale` | no for now | network and account handling in the core; an add-on would need the `network` permission and the tokens |
| THM, M-Print PRO, marking files | was C++ | `misc/addons/label-printing` | done | moved into the label printing add-on; the core keeps upstream's label list export |
| Simulation | C++ core | `tools/simulation` (checks) | no | the simulation is C++; add-ons get `simulation.started/stopped` |

## Steps for the first one (sPlan)

1. An add-on `org.qelectrotech.splan` with
   `contributes.importers: [{"id": "spl8", "extensions": ["spl8"], "command": "import"}]`,
   permissions `project.write`, `ui`.
2. Its `main.py` calls the existing `splan_nach_qet.py` functions, unchanged,
   to write a `.qet` file into `QET_ADDON_DATA`, and opens it with
   `ui.openProject`. The script already writes through the script API, so
   it can later write straight into an open project with `api.batch`.
3. The consent text (`ImportConsent::Source::Splan`) becomes the add-on's
   description, and the permission dialog asks for it.
4. Comparison: every `.spl8` in the fork's test material, imported both
   ways; `--export-info` and `--export-wiring` must be identical.
5. Then the C++ menu entry goes, and `SplanImportDialog` stays for WSCAD
   and .epr until those move as well.

The import dialogs in C++ start Python today with their own lookup
(`FluidSimImport::pythons()`). The add-on host has the same lookup
(`AddonPython::interpreter`), so moving them removes one copy, not adds one.
