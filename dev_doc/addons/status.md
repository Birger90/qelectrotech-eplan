# Status of the add-on system (branch `feature/addons`, 5 Dec 2026)

Built and tested on Linux (Ubuntu 24.04, Qt 6.8.3, Open CASCADE 7.6.3 in
QElectroTech, OCP 8.0.1 in the STEP add-on, Python 3.13). Not built or
tested on Windows or macOS.

## Tests run

| What | Result |
|---|---|
| `tst_addonmanifest` (manifest, versions, API compatibility, consent digest, fields) | 22/22 |
| `tst_addonapi` (calls by name, types, overloads, defaults, permissions, table) | 9/9 |
| `tst_addoninstaller` (ZIP install and update, traversal refused, checksum, dependencies, consent after new permissions, settings, uninstall, broken manifest, index) | 14/14 |
| SDK (`misc/qet-addon-sdk/tests`, against FakeQet; action add-on as a real process; crash; connection lost; glTF round trip) | 13/13 |
| Tutorial code as written (`tests/addons/test_tutorial.py`) | 1/1 |
| Label printing add-on (model, filters, selection, layout, templates, CSV, Code 128, PDF pages, rendering, backends, window offscreen, command as a process) | 12/12 |
| STEP import add-on (reading with colours, orientation, outline against the footprint, preview, whole pipeline, options) | 6/6 |
| **Integration against the built QElectroTech** (`tests/addons/run_integration.py`, see the list below) | **56/56** |
| Existing test suite (`ctest`, 386 tests, built Debug, then stripped for disk space) | 381 passed, 5 failed, all 5 also on master or from the environment: see below |

Integration checks: handshake and permissions; API version and method
list; project list and current; reads; one write = one undo step; the
project.changed event with `self`; a transaction = one undo step, redo,
rollback leaving no redo; nested begin and commit without begin refused;
atomic batch undone on error; batch = one undo step; unknown method, wrong
type, wrong count, unknown protocol method; raw protocol: not JSON, request
before hello, wrong token, unsupported protocol and API versions; element
changed/removed/added events and undo restoring the element; notify,
status, dock (known and unknown), progress; settings round trip and their
event; CAD info, registering a mesh and reading it back; a reader add-on
reading during the writes, and refused a write; a crashing add-on with an
open transaction: rolled back, restarted three times, then left stopped;
a second project opened, addressed by id, written to on its own; the
project.opened event; an action add-on started by QElectroTech for a
command; an add-on with requirements: QElectroTech made its environment and
installed the pinned package with hash checking; the MCP server's live
channel running a script while the add-ons were connected; the STEP
pipeline: QElectroTech reads the copied STEP file to its size, shows the
registered mesh with colours on the plate, and finds the layout view at
18 × 90 mm; QElectroTech still running at the end.

### The 5 failures of the existing suite

| Test | Failure | Related to add-ons? |
|---|---|---|
| tst_claudebutton | needs the Python package `anthropic`, not installed here | no: environment |
| tst_selectionpanelheight | panel height 464 instead of 455 | no: fails the same way on master, built here with the same Qt |
| tst_pdfjumpmark | PDF/A still has `/Next` | no: fails the same way on master, built here with the same Qt |
| tst_pdfreproducible | two `startxref` in the PDF (incremental update) | no: fails the same way on master, built here with the same Qt |
| tst_checksettings | finding ids not unique (3 of 4) | no: fails the same way on master, built here with the same Qt |

## Phases

| Phase | State |
|---|---|
| 1 Analysis, concept | done: this folder; LiveServer (one request per connection, one client) kept for the MCP server; QetScriptApi is the shared API |
| 2 Manifest, registry, processes, IPC | done |
| 3 Authentication, permissions, API versions, transactions | done |
| 4 Python SDK, project API | done: all 246 script API methods, typed stubs |
| 5 UI extension points, manager | done: menus, sub-menus, context menus, tool bars, shortcuts, File import/export, settings pages, dialogs, docks, status items, progress, notifications; manager with install (ZIP, repositories), updates, dependencies, permissions, logs, restart, settings, developer folders |
| 6 Events | done |
| 7 Label printing add-on | done, see the limits below |
| 8 Integration tests, documentation | done on Linux; Windows and macOS not checked |
| 9 Migration of importers | prepared (migration.md); nothing removed from the core |
| CAD extension | done for STEP, glTF, STL, mesh exchange, layout views; fixing points are recorded but not used by QElectroTech's placement yet (cad.md) |

## Known limits and open points

* **Real manufacturer STEP files are not tested.** None could be fetched
  from this environment. `misc/addons/step-importer/tests/check_real_step.py`
  checks them on a computer that has them.
* **QR codes and Code 128 were not decoded by an independent reader.**
  Installing one (zbar, zxing-cpp) was not allowed here. The Code 128
  check value and patterns are tested against the standard's table.
* **No label printer was available.** Brother, Zebra, cab and Brady are
  modules marked "not available". They print through the system driver.
* Windows and macOS: not built and not run. The named pipe transport of the
  SDK and the Windows Python paths are written from documentation only.
* Python is not bundled for add-ons with packages (python-runtime.md).
* Permissions do not sandbox the add-on process (security.md).
* No signatures on repository indexes, only SHA-256 per package.
* Fixing points and DIN rail clips from `.qet3d.json` are not yet read by
  the cabinet placement.
* Import and export dialogs: add-on formats are entries in the File menu,
  not filters inside QElectroTech's own export dialog.
* No before and after screenshots of the editor were taken: the program
  ran with the offscreen platform (no `libxcb-cursor0` for the X11 one).
* Translations of the new interface texts are not done (`lang/*.ts`).
* This branch also holds a build fix for Open CASCADE before 7.8
  (TKSTEP instead of TKDESTEP), in the first commit.
