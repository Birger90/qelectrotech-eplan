# Phase 0: public sample files for the importers

Searched on 2026-12-05. Goal: real, lawfully usable files for the EPLAN,
FluidSIM, WSCAD and sPlan importers.

## Where we looked

| Place | Query | Result |
|---|---|---|
| This repository, all branches | `git log --all --diff-filter=A` for `*.circ *.ct *.spl *.spl7 *.spl8 *.epdz *.zw1 *.edz *.wpr *.epr` | none |
| GitHub code search | `extension:circ fluidsim`, `extension:ct fluidsim`, `filename:*.circ festo` | 0 hits |
| GitHub code search | `extension:epdz`, `extension:zw1` | 0 hits |
| GitHub code search | `wscad extension:wpr` | 0 hits |
| GitHub code search | `extension:spl7` | 1 hit: `skaben/storage`, `LaserLock/circuits/*.spl7` (3 files) |
| Web search | FluidSIM `.circ` examples, EPLAN `.epdz` samples, sPlan examples | no downloadable files with a licence |

Notes:

- FluidSIM ships example circuits with the program; they are Festo's and come
  only with an installation. Not redistributable.
- The "EPLAN Sample Project" ships with an EPLAN installation; the engineering
  templates need a login. Not redistributable.
- Manufacturer `.edz` downloads (Siemens, Schneider, B&R) are part macros, not
  projects, and come under the manufacturer's terms.

## The one hit: `skaben/storage`

- The repository has no licence file, so no right to copy it is granted.
  The files were cloned for a local check only, kept outside the repository,
  and are **not** committed.
- They are sPlan **7** files (header `\x07SPLAN70`). Both importers read
  sPlan **8** only (`\x07SPLAN80`).
- Result of the local check:
  - `splan_nach_qet.py` (fork): rejects the file with
    `FormatFehler: keine sPlan-8-Datei` — correct behaviour.
  - `splan_to_qet.py` (upstream copy in the fork): crashes with
    `AttributeError: module 'splan8' has no attribute 'FormatError'`, because
    the fork's `splan8` module has German names. This is a duplicate-code bug,
    fixed by the importer convergence (area F).

## Gap

No real EPLAN (.epdz/.zw1), FluidSIM (.circ/.ct), WSCAD or sPlan 8 file under
a usable licence was found. The importers stay tested with the synthetic
files in the test folders only. **No importer counts as tested with real
files.** To close the gap, a user has to supply own files (not customer
drawings) or create them with a licensed program.
