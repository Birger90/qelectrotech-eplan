# Plugin catalogue: new extensions

Ideas for add-ons that do something QElectroTech (upstream and this fork)
does **not** do yet. Each was checked against the sources on 2026-12-05
(`grep` over `sources/`, `misc/`, `tools/`, add-on API list in
`api-methods.md`). "Exists" names what the add-on must build on rather than
copy. Nothing here is built; none is promised.

Already add-ons: label printing (`misc/addons/label-printing`, moved out of
the core), STEP import (`misc/addons/step-importer`), hello world.

Left out on purpose, because the fork already has them: voltage drop and
short-circuit checks (`plancheck`), ISO 13849 (`safety/iso13849`), TIA Portal
tag tables, revisions with change marks, cabinet heat balance, cut list,
BOM with prices typed into the parts, project languages with CSV
import/export, EPLAN/FluidSIM import, PLC simulation.

| # | Add-on | New | Exists, to build on | API it needs | Open questions |
|---|---|---|---|---|---|
| 1 | Commissioning I/O check | A loop-check list from the PLC channels: each input/output with device, address, wire, a tick and a remark; saved in the add-on's data, printed as PDF; re-opened later to go on | `plcIOs`, `query` (views of devices, wires) | read only (`project.read`, `ui`, `files.write`) | none found in the code: 0 hits for commissioning / loop check |
| 2 | Test report after IEC 60364-6 / VDE 0100-600 and EN 60204-1 §18 | A test record per circuit (protective device, cross-section, loop impedance, insulation and RCD values typed in on site), checked against the limits the user sets; PDF | circuits and protective devices the plan check already finds (`plancheck`) | read; the circuits are **not** in the API yet | the limits come from the standards, which are not free: the add-on takes them from the user, it ships none |
| 3 | Live price and stock | Fills the BOM's costing columns from distributor APIs (e.g. Nexar/Octopart, Mouser, DigiKey) with the user's own API key, date-stamped | BOM costing (`bomexport.cpp`: unit_price, total_price from the parts' informations), `setElementInfo` | `project.write`, `network` | terms of each API; keys are the user's |
| 4 | Spare parts and maintenance list | Which parts to keep in stock (from the BOM and the user's wear classes), service intervals per part, export to CSV for a maintenance system | BOM, part informations | read | 0 hits for spare part / maintenance |
| 5 | IO-Link device descriptions (IODD) | Reads an IODD XML: process data layout and parameters become the device's PLC channels and informations | IO-Link addressing (`plcaddressing.cpp`), `addPlcIO`, `setElementInfo` | `project.write`, `files.read` via dialog | IODD files are per maker; format is public (IO-Link Community) |
| 6 | Fieldbus device files (GSDML, ESI) | PROFINET GSDML and EtherCAT ESI modules become PLC stations with channels | `plcStations`, `addPlcIO`; the macro package import only names EtherCAT groups | `project.write` | 0 hits for GSDML/ESI readers |
| 7 | AutomationML export (IEC 62714) | Plant structure, devices and PLC channels as CAEX/AML for engineering tools | `query`, `plcIOs`, structure info | read, `files.write` | which AML libraries to use (role classes) |
| 8 | KNX group addresses | Group address list for ETS from the devices of a building plan (CSV import format of ETS) | `query`, device informations | read | 0 hits for KNX (the 629 "ETS" hits were other words) |
| 9 | Machine translation of project texts | Fills the project's language table (Project languages, CSV) through DeepL or another service, with a glossary; every text stays reviewable | Project languages dialog and its CSV (`projectlanguagesdialog.cpp`) | the language table is **not** in the API yet; until then via its CSV | the user's API key; sending texts to a service |
| 10 | PV string sizing | String length and inverter input checks (voltage at the coldest and hottest cell temperature, MPPT range) for a PV plan | the example project `photovoltaique` only draws it | read | module and inverter data from the user or datasheets |
| 11 | UL 508A short-circuit rating (SCCR) | Panel SCCR from the components' ratings and current-limiting devices | part informations | read | the method is in UL 508A Supplement SB (not free); the add-on would need the user to supply it |
| 12 | Project diff for Git | A `git difftool`/textconv driver: two .qet files compared as lists of devices, wires and texts, plus a picture of the changed folios | revisions compare inside one project; the command line export | none (command line) | overlaps a little with revisions; useful only outside QElectroTech |

## How to read "needs API"

`read` means `project.read` plus `ui` and, for files, `files.write`.
Where the table says something is not in the API yet, the add-on cannot be
built without a new core method; that core change would follow the core
rules (setting, undo, tests) and is not part of the add-on.
