# Status of the add-on system (branch `feature/addons`, 5 Dec 2026)

Built and tested on Linux (Ubuntu 24.04, Qt 6.8.3, Python 3.13; OCP 8.0.1
in the STEP add-on; PySide6 6.8.3 for the label add-on's tests). Windows:
only in CI (`addons-windows.yml`, run 47504613162 on commit 25e310328,
passed); nothing on Windows was run by hand or on a user's computer.
macOS: not built.

## CI results (commit 25e310328)

| Where | What | Result |
|---|---|---|
| Windows (MSYS2 build, portable package) | add-on unit tests, repository over https | 5/5 |
| Windows, no Python on PATH | add-ons set up by QElectroTech with the package's embeddable Python 3.14.7, packages by pip into the add-on's folder ("target") | segno and PySide6 6.10.3 installed and run |
| Windows | label add-on through the real API: neutral, Phoenix, WAGO, Weidmüller, THM text | byte-identical to the built-in version |
| Windows | THM picture job | same structure (376 pictures), not byte-identical (other Qt and fonts) |
| Windows | label command line against the package's `--query` | 90 cases compared, passed |
| Linux (`addons-checks.yml`) | Code 128 read by zxing-cpp 3.2.1 | 376/376 equal |
| Linux | QR read by zxing-cpp and by OpenCV 5.1 | 376/376 each |
| Linux | real STEP files downloaded from pinned commits, required | 7/7 |
| Local, https | `tst_addonrepository` against raw.githubusercontent.com of the pushed commit | 5/5 |

"Synthetic" below means made-up data or fake servers; "real" means a real
QElectroTech binary, real example projects or real manufacturer files.

## Tests run on Linux

| What | Kind | Result (QtTest totals count init and cleanup) |
|---|---|---|
| `tst_addonmanifest` | synthetic | 22/22 |
| `tst_addonapi` (incl. every table method refused for each missing permission) | synthetic | 10/10 |
| `tst_addoninstaller` (incl. roll back, compatibility, repository addresses) | synthetic | 16/16 |
| `tst_addonrepository` (install, update, roll back, wrong checksum, uninstall from an index; file:// here, https in CI) | real packages, local index | 5/5 |
| `addon_api_compat` (API snapshot 1.1: nothing removed or changed without a version) | real source | pass |
| `tst_addonmanagerui` (add-on manager offscreen with the reference add-ons and a repository made from their packages; pictures) | real binary | pass |
| SDK (`misc/qet-addon-sdk/tests`) | synthetic | 13/13 |
| Tutorial code | synthetic | 1/1 |
| **Integration against the built QElectroTech** (`tests/addons/run_integration.py`) | real binary, example project | **61/61, three runs in a row** |
| Label add-on unit tests (THM, layouts, dialogs, legacy settings, labels) | synthetic printers (fake 9100/LPD servers) | 48/48 |
| Label add-on parity with the built-in label printing it replaced | real binary, six example projects | **90/90 byte-identical** (golden files from commit 345237416) |
| Label QR codes read by OpenCV 5.0 (`tests/codes/check_codes.py`) | real project texts (examples/industrial.qet, 376 labels) | 376/376 equal |
| Label Code 128 read by another decoder | – | not here (OpenCV reads no Code 128); in CI by zxing-cpp: 376/376 |
| STEP import unit tests | synthetic STEP | 6/6 |
| STEP import against real files (`tests/test_real_step.py`) | 17 real files, Phoenix Contact datasheets | 7/7 |

What the integration run checks, beyond the earlier list (handshake,
undo, transactions, batches, events, UI, settings, CAD, crash, second
project, action add-on, Python environment, MCP channel, STEP pipeline):

* a read-only add-on is refused all 189 non-read API calls and all 15
  protocol requests (incl. `transaction.commit/rollback` and an `api.batch`
  with a write) with "permission denied", also while another add-on holds a
  transaction (the permission is checked first);
* several writers: while an add-on holds a transaction, a second add-on and
  the MCP live channel get "busy", nothing of theirs ends up in that undo
  step, the second add-on succeeds after the commit, a client that retries
  on "busy" succeeds;
* connection lost during a transaction: rolled back, QElectroTech goes on.

## Found and fixed while testing

* `.qet-ready` was written but not closed before the add-on started, so the
  new requirements check read an empty file ("not set up yet").
* Permission checked after "busy" and after the project lookup: a read-only
  add-on learnt that another add-on was writing. Now first, also for every
  call of an `api.batch` before its transaction locks the project.
* `transaction.commit/rollback` did not ask for `project.write`.
* A repository given as a plain path (as the settings suggest) was refused.
* `exportPurchaseList` and `importPartFromDataPortal` need two permissions
  (`files.write` and `network`); the table now says so ("a+b").
* The add-on list of the manager cut off the names.

## STEP and the cabinet layout

* The add-on reads the TS 35 clip from the part's back (hooks and the floor
  between them) and screw holes (cylinders open at the back, Ø 2.4–8.5 mm),
  suggests the orientation, and writes into the layout element what
  `PanelLayout` reads: `depth_mm`, `snap_height_mm`, `middle_offset_mm` and
  `<drillingpatterns>` ("Hutschiene" with `din_rail="1"`,
  "Schraubbefestigung" with the holes). Mounting "auto" is the default.
* Checked with real files: Phoenix Contact 3211797, 3211802, 3210567,
  3022218 (CADENAS, AP203/214/242), 3044076 (Phoenix's own Creo export),
  3030336 (no clip, correctly none), a TS 35 rail (two Ø 5.5 holes found),
  an Inventor 2025 assembly (10 colours) and a cable gland. The depth on
  NS 35/7.5 and NS 35/15 that follows from the measured clip matches the
  datasheets within 0.35 mm (largest: 0.25 mm, 3211797).
* AP203 files carry no colours (one default colour); AP214 and AP242 agree.
* Unresolved: the FBS 2-6 datasheet gives a height of 23 mm, the model is
  3.0 mm in that direction; height is not compared for it.
* Not done: **STEP against DXF** (no manufacturer DXF available here: the
  Phoenix DXF downloads need a 3Dfindit account); a model in inches or with a
  rotated coordinate system (none found among the real files); the panel
  snapping one of these elements onto a rail in QElectroTech itself (the
  attributes are those `PanelLayout` reads, but placing one of these
  elements on a rail in QElectroTech has not been run).

## Distribution

* Packages are reproducible (`make_index.py pack`: fixed dates and order).
* `tools/addons/export_dist.py <folder>` writes the four repositories
  (SDK, template, reference add-ons, registry) with release workflows and an
  index check. Made and checked locally; **none is published**.
* Installing from a really reachable repository over https: in the Windows
  workflow (`QET_ADDONS_TEST_REPO`, raw GitHub address of the pushed commit).

## Known limits and open points

* No label printer was available: THM printing is tested against fake
  servers only.
* Windows: only on the CI machine (a fresh Windows Server image), not on a
  user's computer, not with an installer (MSI), not on ARM64.
* `run_package_test.py` was not run on Linux here (to not download
  PySide6); it runs on Windows in CI.
* Permissions do not sandbox the add-on process (security.md).
* No signatures on repository indexes, only SHA-256 per package.
* 30 files conflict with the current upstream master, all of them already
  before this work (upstream merged the cabinet layout in its reviewed form).
* German translations of the 174 new texts are drafts, marked unfinished.
