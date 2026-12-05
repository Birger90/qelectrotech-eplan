# Phase 0: importers on upstream's base

Status: analysed, not converted yet. Nothing here is changed in the code.

## Findings

Two drawing libraries:

- `tools/eplan_import/planvorlagen` (fork, German names, the author's name
  hard-coded as default author in `blatt.Plan`).
- `tools/qet_sheet` (upstream, English): the same classes one to one
  (`blatt.Blatt.setze/draht/schiene` = `sheet.Sheet.place/wire/rail`), plus
  `Plan.operations()` and `qet_runner`. In the fork it is already
  identical to upstream.

Used by:

| Library | Importers |
|---|---|
| planvorlagen | `splan_nach_qet.py`, `wscad_nach_qet.py`, `epr_import`, `eplan_zw1` (ZW1, EPLAN graphics) |
| qet_sheet | `splan_to_qet.py`, `wscad_to_qet.py` (upstream copies, unused by the program) |

Which script the program runs:

| Importer | C++ caller | Script now | Progress protocol |
|---|---|---|---|
| sPlan | `sources/import/splan/splanimportdialog.cpp` | `splan_nach_qet.py` | `FORTSCHRITT n schritt` / `fertig: <file>` |
| WSCAD | same dialog | `wscad_nach_qet.py` | same |
| Elektroplanung (EPR) | same dialog | `epr_nach_qet.py` | same |
| FluidSIM | `sources/import/fluidsim/fluidsimimport.cpp` | `fluidsim_plan.py` | |
| EPLAN ZW1 | EPLAN project dialog | `eplan_nach_qet.py` | German |
| EPLAN EPDZ | same dialog (fork), own dialog (upstream) | `epdz_nach_qet.py` (fork copy) | |

History: upstream's `splan_to_qet.py` (28.11.2026) is the English
translation of the fork's `splan_nach_qet.py` after the fork's last
functional change (11.11.2026); the fork then took upstream's consent and
embedding change (0df419f83). The same holds for WSCAD. FluidSIM: upstream
`fluidsim_import.py` translates `fluidsim_plan.py` without the simulation
data (valve positions, characteristic values, switching paths, simulation
functions, electrical roles, `ALIAS`, `UMBAU`) and without
`eigene_grafik` (the graphics the valve animation needs).

Differences of upstream's sPlan script to the fork's, found so far:

- no own title block "sPlan_Import" written into the user's title block
  folder (upstream uses the default one);
- no hard-coded author;
- `plan_of()`, `questions_path()`, `default_target()` split out;
- fork module `geraetekasten.py` is used only by the fork's test.

Cross runs (from `phase0-divergence.md`):

| Importer | upstream code + upstream tests | fork code + upstream tests | fork code + fork tests |
|---|---|---|---|
| sPlan | 13 pass | 10 fail | 8 pass |
| WSCAD | 27 pass | 12 fail | 22 pass / 1 fail |
| FluidSIM | 29 pass | 3 fail + 8 errors | 23 pass |

In the fork tree the upstream sPlan script crashes at once (it imports
the fork's German `splan8`, `FormatError` missing; see
`phase0-samples.md`).

## Plan

Per importer, in this order: sPlan, WSCAD, FluidSIM, EPR, EPLAN.

1. Parity first: a harness that builds the plan of each synthetic test
   schematic with the German and the English pipeline and compares
   sheets, placed symbols (path, position), wires, links and rails. Every
   difference is either ported into the English code or recorded.
2. Take upstream's English modules (`splan8.py`, tests, README), port
   what the harness found missing.
3. The dialog runs the English script and reads both protocols
   (`PROGRESS`/`done` and `FORTSCHRITT`/`fertig`) while EPR and ZW1 are
   still German.
4. `splan_nach_qet.py` stays as a short wrapper that maps the German
   options to the English script, so command lines, scripts and the MCP
   server keep working; the German implementation files go
   (`splan_analyse.py`, `makros.py`, `geraetekasten.py`,
   `FORMATBESCHREIBUNG_SPL8.md` after merging its extra content).
5. All upstream and fork tests of the importer, the C++ dialog test and
   the MCP tests.

FluidSIM: upstream's `fluidsim_import.py` is the base; the simulation
functions and `eigene_grafik` are ported into it (English names), the
data the simulation reads stays byte for byte the same (checked with the
simulation tests and `--simulate-reference`).

EPLAN: `epdz` uses upstream's reader and dialog; `eplan_grafik` gets the
English names upstream's `epdz_nach_qet.py` needs; ZW1 keeps its own
script behind one entry point, ready to move into an add-on.

Real sample files: none with a usable licence (`phase0-samples.md`).
Every importer stays tested with synthetic files only.
