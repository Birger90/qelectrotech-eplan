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

## Findings of 5.12.2026 (evening)

- The fork's German library `planvorlagen` takes its symbols from the
  **company collection** (`company://Allgemein/...`, e.g. the rail taps
  `Abzweig_Plan/*`, motor and arrow symbols). Those are not in the
  repository: the fork's sPlan, WSCAD, Elektroplanung and EPLAN imports
  run only where that collection is installed. A parity run of the
  German sPlan pipeline in a clean tree stops at the first rail tap.
  Upstream's `qet_sheet` makes its helper symbols itself
  (`symbol_builder.support()`): it runs anywhere. `blatt.Plan` also
  carries the author's name as the default author.
- Upstream's `splan_to_qet.py` runs its 13 tests in the fork tree (with
  upstream's `splan8.py`, `splan_analysis.py`, `part_mapping.py`); so does
  `wscad_to_qet.py` (27). Harness: `/tmp/parity/scripts/` (mocks
  QElectroTech, captures the operation list).
- Functions only the fork's WSCAD import has, by its function list: text
  widths of WSCAD's font Roboto Mono when installed
  (`schrift_wie_wscad`), elements kept by manufacturer and WSCAD category
  in the company collection (`hersteller_ordner`, `kategorie_wscad`,
  `in_sammlung`), sheet data from the title block
  (`_blatt_aus_schriftfeld`, `_schriftfeld_leer`). Only upstream's:
  `_title_block_values`, `_folio_graphics`, `plan_of`,
  `_label_as_text`. Not yet compared body by body.
- The import dialog reads both outputs now (`PROGRESS`/`done` and
  `FORTSCHRITT`/`fertig`) and still runs the fork's programs: switching
  waits until upstream's carry the fork's functions.

Next: port the fork-only functions into the English programs, replace
the company symbols by `qet_sheet` support symbols, compare the operation
lists of both pipelines on the test schematics with the company symbols
stubbed, then switch and remove the German twins.
