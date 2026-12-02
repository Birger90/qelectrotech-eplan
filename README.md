![](logo.png)


> ## This fork: QElectroTech for EPLAN schematics and manufacturer data
>
> 🇩🇪 [Deutsche Fassung](README.de.md)
>
> This fork extends QElectroTech so that EPLAN schematics can be rebuilt as
> real, linked projects — navigating like an EPLAN PDF and carrying their data the way EPLAN does —, so that plans
> from WSCAD, sPlan and FluidSIM can be brought in, and so that manufacturer parts and cables can be used directly. The upstream
> ([qelectrotech-source-mirror](https://github.com/qelectrotech/qelectrotech-source-mirror)) is merged regularly;
> everything below exists only here.
>
> **Bringing in plans from other programs** (all imports at a glance; details further down)
> - **EPLAN project** (`.zw1`) and **EPLAN export** (`.epdz`, eView): File > *Import EPLAN project* -- a linked,
>   editable project with parts, conductors, cross references and lists.
> - **FluidSIM circuit** (`.circ`): File > *Import FluidSIM circuit* -- pneumatics, hydraulics, electrics and GRAFCET,
>   ready to simulate.
> - **sPlan schematic** (`.spl8`, Abacom): File > *Import sPlan schematic* -- drawn anew as a QET project; nets from
>   the drawing, device boxes and PLC channels from a mapping file to manufacturer macros
>   ([tools/splan_import](tools/splan_import/README.md)).
> - **WSCAD project** (project folder with `Database/WSCAD6.db` and `.wsELD` pages, ELECTRIX/SUITE 6.x and later):
>   File > *Import WSCAD project* -- an editable project with the WSCAD frame and title block, parts, conductors,
>   linked report arrows and master/slave; the parts live in the project, and with the box *keep in the company
>   collection* they and missing articles go sorted into the company collection
>   ([format description](tools/wscad_import/FORMATBESCHREIBUNG_WSCAD.md)).
> - **Elektroplanung project** (`.epr`, the German freeware): File > *Import Elektroplanung project (.epr)* -- one
>   folio per schematic sheet, every symbol with its own drawing, tag and named terminals, wires on their drawn
>   paths, terminals in their terminal strips, busbars (linked across sheets), linked cross references and
>   coil/contact links with the contact state, the title block of the file as a title block template, manufacturers
>   from the program library, pictures, rotated texts and cross references as the program prints them (6.1 and 6.4
>   files, checked against an original print); device and wire lists and the open questions next to the project,
>   also as MCP tool `qet_epr_import`
>   ([format description](tools/epr_import/FORMATBESCHREIBUNG_EPR.md)).
> - **Parts**: EPLAN macros and EDZ, manufacturer macro packages (e.g. Beckhoff), DWG, WSCAD article data (`.wspak`),
>   Asset Administration Shells (`.aasx`) and the EPLAN Data Portal (part import below).
>
> **Part import** (menu "Part import", headless: `--import-eplan`)
> - As upstream: by default only the technical data (manufacturer, order and type number, description, terminals,
>   PLC channels) with a generic symbol; the manufacturer's drawing (DXF, macro, panel layout) only with the tick
>   *Also reproduce the manufacturer's drawing* or `--manufacturer-graphics`, an `.aasx` only its nameplate unless
>   *build element* / *copy files* (`--aasx-element`, `--aasx-files`). The dialogs remember the last choice; the
>   fork's tools (MCP `qet_dataportal_import`, `tools/`) ask for the drawing explicitly.
> - EPLAN macros and EDZ packages: graphics from DXF, schematic from `.ema`, terminals and article data; black box
>   frames, channel names and broken lines are cleaned up. Terminal designations are split per line, terminal
>   descriptions come from the right EPLAN property. The macro graphics come over completely (lines, arcs, texts,
>   embedded drawings), every multi-line variant becomes a schematic of its own.
> - DWG drawings (AutoCAD 2004–2018) read directly, no converter; mounting views at the scale of the EPLAN macros.
> - Article data from WSCAD packages (`.wspak`).
> - Asset Administration Shell (`.aasx`, IEC 63278 / IDTA): manufacturer and order number from the *Digital
>   Nameplate*, all submodels and the license information of the package (`aasx.json`) into `herstellerdaten`; on
>   request the element from the embedded EDZ (else DXF/DWG), STEP into `3D` and the datasheets.
> - Manufacturer macro packages (ZIP or folder of `.ema` and article data, e.g. Beckhoff): tab *Manufacturer
>   packages* in the collection, converted per type when needed; PLC cards get their channel table from the
>   function templates. Headless: `--import-eplan <collection> --macro-package <zip|folder> --type T`.
> - Search and import straight from the EPLAN Data Portal (manufacturer list, filters, picture preview); without a
>   STEP model, *Fetch parts* takes EPLAN's 3D model (`.e3d`) from the Data Portal (with the token).
>
> **Navigation like EPLAN** (in QET and in the exported PDF)
> - EPLAN's three-way jump on a part: left third forward through the jump sequence of the device, middle to its main
>   function, right third backward (Ctrl+double-click in QET; three link areas in the PDF).
> - Free texts, parts and cables can point to a folio or to a part (`destination`): rows of terminal, cable and parts
>   lists jump to the device; Ctrl+click follows, the PDF link zooms onto it.
> - A linked folio report arrow is itself a link to its partner, not only its text. Filled report arrows in the
>   EPLAN look.
> - The PDF marks the jump target as EPLAN 2.9 does: after a click on a report arrow, cross reference or device jump
>   a red frame blinks around the target and disappears after 5 s, in Acrobat as well as in Chrome and Edge. No
>   frames in PDF/A (`--export-pdf ... --pdf-a`).
>
> **Data like EPLAN instead of typed text**
> - PLC: a card (PLC master) keeps its I/O table (address, function text, comment, terminals); each channel is bound
>   to its row (`group_index`) and shows those values through its fields — edit the table, the channels follow.
> - Siemens TIA Portal: *Project > PLC tags and TIA Portal…* lists every channel as it goes to TIA (address, name,
>   data type, comment) and writes it as PLC tag table — `.xlsx` in the format of the tag table editor's Import
>   (sheets PLCTags/TagTableProperties, as the STEP 7 help describes it) or SimaticML `.xml` for Openness. Read back
>   a table exported from TIA Portal and the window marks what differs (name, comment, address, missing, only in
>   TIA); one click takes the TIA names and comments into the plan (one undo step). EPLAN addresses (E 50.0, PEW256)
>   become %I50.0/%IW256; channels named only DI0/DQ3 are counted from the module start (element information
>   `plc_start_address`/`plc_start_address_2`, else the next free bytes). Also `--export-tia-tags`,
>   `--compare-tia-tags … [--apply out.qet]` and `qet.exportTiaTags/compareTiaTags/applyTiaTags` in scripts.
>   The same export writes a CODESYS global variable list (`.gvl`, `.st`: `VAR_GLOBAL … AT %IX0.0 : BOOL`) and
>   PLCopen XML TC6 v2.01 (`.plcopen.xml`) for CODESYS, TwinCAT and Beremiz.
> - Safety: `qet.safetyFunction(json)` gives the PL of a safety function after ISO 13849-1 (subsystems with
>   category, MTTFd or B10d, DCavg, CCF) and the required PL of S/F/P -- a planning estimate after KoperCad, not
>   table K.1 (formulas S1–S6 in `FORMELN.md`).
> - Contacts: a placed coil can carry its own contact groups (11/12/14, 21/22/24 …), like the function template of
>   an EPLAN article; the contacts take their terminal names from it and the contact mirror shows them.
> - Cross reference formula `%=M`: the plant is shown only when it differs from the sheet's own (`/42/1`,
>   `=DC/38/2`), as in EPLAN; `%=F` likewise the folio (`/4` on the same sheet, `12/4` on another).
>
> **One Check panel, like EPLAN's check run**
> - *Project > Check project* (also a toolbar button) runs every check at once and lists the findings in one panel,
>   grouped by check, each with its severity (error, warning, note), folio and cell; the tooltip gives EPLAN's
>   message number. A filter shows all findings, errors and warnings, or errors only; a double-click opens the folio
>   and selects the device or wire. Checks: duplicate labels and wire numbers, potential types, open wire ends,
>   symbols with no wire, device types, wires per terminal, terminal names, and the fork's rules: contacts, coils and
>   folio reports without their partner, PLC channels without an address, cables without a target, terminals without
>   a terminal strip, devices without a label or part, unconnected terminals and fluid ports, wire cross-section
>   against the protective device (In ≤ Iz per EN 60204-1), the voltage drop over each cable with a length (IEC
>   60364-5-52 G, at In of the protective device; limit 3 % unless `voltage_drop_limit_pct`, voltage
>   `nominal_voltage_v`), IP addresses and PROFINET names (valid, unique, in the subnet; element information
>   `ip_address`, `subnet_mask`, `network_name`, `profinet_name`), the cabinet layout.
> - The report opens with its verdict: *Correction needed* (errors), *Review* (warnings), *Read incompletely*
>   (nothing wrong found, but data were missing to check everything) or *No finding*; a missing datum is never
>   "no finding" (JSON `status`, `statusText`, `summary.incomplete`, `incomplete` per finding).
> - *Control circuit* reads the contactor logic as a graph of its potentials: contactors whose main contacts
>   short-circuit the supply when both are closed (reversing, star-delta) and that can pull in together (error),
>   an interlock in one direction only or by push-buttons alone, a self-holding without an off contact, a circuit
>   without a stable state (pumping) — EN 60204-1 9.3.4. Rails: `sim_role` supply+/supply-, wire function L+/M/24V/0V,
>   else the outputs of the protective devices and the common A2 return.
> - *Short circuit, disconnection and RCDs*: In ≤ Iz after IEC 60364-5-52 annex B (copper, methods A1, A2, B1, B2, C,
>   PVC or XLPE; element information `installation_method`, `insulation`, `ambient_c`, `grouping`, or the cable type
>   NYM/NYY/N2X/H07V), Ik3 at the feed after IEC 60909-0 (simplified; `ik3_ka`, `sk_mva`, `sr_kva` + `ukr_pct` +
>   `un_v`) against the breaking capacity (`icu_ka` or "6 kA"), Zs × Ia ≤ U0 after IEC 60364-4-41 411.4.4 (`zs_ohm`
>   or `ik1_ka`, `u0_v`; Ia from B/C/D or `ia_a`), RCDs in series (selective only with type S and 3 × IΔn;
>   `idn_ma`, `rcd_type`), socket-outlets without an RCD of at most 30 mA (411.3.3). Formulas P01–P16 in
>   `tools/simulation/FORMELN.md`, tests `tools/plancheck/pruefen_logik.py`.
> - Script API `qet.checkProject(folio = -1)`, CLI `--check-project <project.qet> [report.json]` (the same rules;
>   exit code 3 when errors are found).
>
> **Sheets and title block**
> - Light grey stamps over the sheet like an EPLAN form: title block variables `watermark` (diagonal, e.g. the print
>   date) and `watermark-side` (upright at the right edge); empty = off, per folio or as project default.
> - New title block variables `%{printdate}` and `%{saveddate-de}` (DD.MM.YYYY).
> - Script API: `outsideSheet(folio)` lists what lies outside the sheet.
>
> **Revisions like EPLAN**
> - Menu Project > Revision > *Close revision…*: index (proposed A, B, … or 01, 02, …) and a short text. The index
>   then stands in every title block (`%indexrev`) and the revision is a new row of the project's one revision list
>   (Project properties > Revisions, which can also be edited by hand; *Lists > Add a revision table* prints it on a
>   folio). The title block *revision* shows its last three rows from `%{rev1_index}`, `%{rev1_date}`,
>   `%{rev1_text}`, `%{rev1_author}` (rev1 = newest). Beside the
>   project, `<name>_Revisionen/` gets the snapshot `<name>_Rev_<index>.qet` and a PDF with the changes since the
>   previous revision marked; the project is saved.
> - *Mark changes*: whatever changed since the last revision gets a red revision cloud with a triangle (symbols,
>   texts, shapes), wires a broad stroke along their path; removed items dashed and crossed, a new sheet a note
>   above the title block. On screen, in print and in PDF; switched on from the first revision.
> - *Compare revisions…*: two states (current, a revision, any project file) as a list (double click jumps there)
>   and as a PDF with the changes marked. Matched by uuid, else like EPLAN's "alternative identification" by sheet,
>   type and device tag or the terminals joined – plans generated again can be compared too.
> - CLI: `--close-revision <project> <index> [text] [--no-pdf]`, `--revisions <project>`,
>   `--revision-marks <project> on|off`, `--compare-revisions <older|index> <newer> [out.pdf] [--json]`.
>   Script API: `closeRevision`, `revisions`, `revisionChanges`, `nextRevisionIndex`, `setRevisionMarks`,
>   `exportRevisionPdf`.

> **Function templates** (side panel *Display > Function templates*, like EPLAN macros with value sets)
> - Reusable circuit parts with placeholders: pick one in the side panel (with preview), enter a few values (device
>   tag, power, PLC address), click to place it or put it on a new folio -- linked, with article data, terminals and
>   cable, one undo step. Placing it again counts tags, terminals and cables on to the next free ones.
> - Placeholders `{BMK}`, `{P_kW}`, `{ADR}`, `{XN+1}` in labels, texts, element information, wire numbers and cable
>   types. A choice table picks the article by power (next bigger row: 3 kW takes the 4 kW breaker and contactor).
>   A PLC channel is linked to the PLC module of the project that offers its address.
> - Own templates from a selection: context menu *Save as function template…* (name, category, placeholders, a
>   pasted Excel table). Stored as `.qetmak` in the user's template folder (with `--data-dir`: `Daten\macros\Funktionsvorlagen`);
>   six examples without customer data in `funktionsvorlagen/` (regenerated by
>   `tools/funktionsvorlagen/beispiele_erzeugen.py`).
> - Script API `listTemplates()`, `templateInfo()`, `insertTemplate(folio, template, values, x, y)`,
>   `saveTemplate(folio, name, options)`; MCP: `qet_edit` operations `insert_template` and `save_template`.
>
> **Configurator** (a plan from a table, after EPLAN EEC Pro; concept in [docs/konfigurator.md](docs/konfigurator.md))
> - Menu *Project > Generate plan from configuration…*: an Excel or CSV table with one row per object (columns
>   `Objekt`, `Typical`, optionally `BMK`, `Anlage`, `Ort`, `Blatt` and the template's values such as `P_kW`, `TEXT`)
>   becomes a plan: schematic folios in table order (small objects share a folio), a PLC overview with generic
>   16-channel modules linked to the channels in the circuits (cross references both ways), and the order list,
>   terminal plan and cable list as list folios.
> - Typicals are function templates with **variants and conditions** (`<variant when="P_kW > 5.5" …>`): the typical
>   *Antrieb* takes star-delta above 5.5 kW, direct start otherwise. **Formulas** (`<formula>`) compute values from
>   values and tables: the motor starter protector comes from Siemens' SIRIUS selection guide
>   (`funktionsvorlagen/Tabellen/siemens_3RV2_direktstart.csv`, by nameplate current `I_N` or by power). Tables
>   may be CSV files beside the template.
> - **Counters:** device tags to the next free one, PLC addresses with the new parameter kind
>   `kind="address" io="DQ" count="3"` to the next free channel; `{ADR+1}` counts channels (`%Q0.7` + 1 = `%Q1.0`).
> - **Generate again** from a changed table into the same project: unchanged objects keep their folio, changed ones
>   are drawn again with the same tags and addresses. A folio changed by hand since is never overwritten silently: it
>   stays, the new one follows with "[new]" and the report lists every change (only *Overwrite* / `--overwrite`
>   replaces it). The old file stays as `<name>.vor-konfigurator.qet`.
> - **Product number** as a second input: column `Produkt` with e.g. `MS-400-7K5-D`; a rules file
>   `<family>.product.json` splits it into segments, each code a value set, rules choose template and variant.
>   Unknown codes are errors, never guessed. `--check-product-rules` checks the templates against the rules (every
>   number allowed, gaps by severity), `--decode-product <number>` shows the result; MCP `qet_product_rules`.
> - CLI `--generate-from-config <table.xlsx|csv> <project.qet> [--overwrite] [--json]` (exit 3 on conflicts),
>   MCP tool `qet_generate_from_config`. Example: `examples/konfigurator/maschine.csv`; test:
>   `python tools/konfigurator/test_konfigurator.py`.
>
> **Cables**
> - Menu Project > *Cable list (choose types)…*: every cable of the project with type, cores, colours, plant,
>   location and folios; *Choose type…* changes the type in one undo step.
> - Manufacturer catalogues: every CSV in the folder `cable-catalogs` beside the cable type file is read as a
>   read-only catalogue. Filters for catalogue, number of cores, core cross section, energy chain suitability and
>   properties (shielded, halogen free, UL/CSA, torsion …).
> - `tools/kabelkatalog/kabelkatalog_eplan.py` builds such catalogues from the free EPLAN article data of the
>   manufacturers (e.g. igus chainflex, LAPP): cores with colours, cross section, outer diameter, voltage, article
>   number.
>
> **Markers**
> - Menu Label printing > *Export labels and markers…*: wire, terminal, device and cable markers as a file for Phoenix Contact
>   MARKING system / PROJECT complete, Weidmüller M-Print PRO or WAGO Smart Script, a neutral CSV, or a plain label
>   list (one label per line in natural order, for any label printer; upstream's `--export-labels` writes it too); choose the
>   kinds, folios and plant/location. Also `--export-marking` and `qet.exportMarking()`/`qet.markings()`. No maker
>   publishes a fixed import layout, so each file is a CSV cut to what that import is documented to read; columns
>   and sources in [docs/beschriftung-export.md](docs/beschriftung-export.md).
> - Menu Label printing > *Print THM labels…* (beside Cabinet layout): the same markers printed straight on a Weidmüller THM thermal transfer
>   printer (THM MMP, THM MultiMark) over TCP port 9100 or LPD (port 515, per printer) in cab's printer language JScript, without M-Print PRO.
>   Printers, the article variant each is loaded with and its print profile are set up in the dialog; the article
>   chosen picks the printer. Status and material can be queried; nothing prints before a summary of target,
>   article and quantity is confirmed. Also `--thm-prn`, `--thm-status`, `--thm-send --yes`, `--thm-printers` and
>   `qet.exportThmJob()`. Commands and what is still to be confirmed on the printer: same document.
> - The print profile of each article can come from a layout file of your own M-Print PRO installation (JSON, chosen
>   under *Layout file…* or `--layouts`; none is shipped, nothing is decrypted): page, labels, columns, text field and
>   turn, speed and heat per device family (THM MMP, THM MultiMark). Checked against four M-Print print files: the
>   `S`, `H` and `O` commands match. Continuous material with layout rules is refused with a reason. Each printer
>   keeps its usual article apart from the one loaded now; *Change material…* (or `--thm-load`) confirms a change.
>   *Choose…* lists the materials as M-Print PRO does, with search and filters for category, size, colour and sides.

> - Weidmüller printers directly: choose PrintJet CONNECT (MultiCard) or THM MultiMark (rolls, labels); every kind
>   gets a fitting Weidmüller material (editable). *Open in M-Print PRO* hands each material a file through
>   M-Print PRO's command line (`-ImportFilter:CSV -MatNo:…`, `-p` to print at once). Also `--printer`,
>   `--material`, `--mprint [--open] [--print]` and `qet.mprintJobs()`/`qet.openInMPrintPro()`.

> **Purchase list for purchasing and ERP**
> - Project menu > *Export purchase list…*: one file dialog, nothing else. It writes an Excel workbook (`.xlsx`, or
>   CSV) with one line per article, grouped by supplier (else manufacturer), a sum per group and a grand total, with
>   quantity, packaging unit, order quantity (rounded up to it), price, price unit, total, delivery time, EAN/GTIN,
>   lifecycle and price source. Devices without an article come last, marked "Article open". Prices can be filled in
>   in Excel: order quantity, totals and sums are formulas.
> - Wires and hoses are bought by the metre: a conductor carries a length, a manufacturer and a part number
>   (conductor properties, also when editing several at once; based on gonzaguegenet's `fils-longueur-reference`).
>   Wires with a part number make one line per article in metres, the typed lengths added up; the wire list shows
>   length and part number, the view `qet_wires` ends with `wire_type,length,manufacturer,article`. Script/MCP:
>   `conductor_type`, `manufacturer`, `manufacturer_reference`. A cable core takes these from its cable.
>   The parts list lists wires with a part number by the metre too, and Search and replace knows the conductor
>   type, length, manufacturer and part number.
> - Beside it `<name>_ERP.csv`, a neutral import format: one record per article, fixed English column names
>   (`line;supplier;manufacturer;order_number;description;references;quantity;order_quantity;unit;packaging_unit;
>   unit_price;price_unit;currency;total_price;delivery_time;gtin;lifecycle;price_source;article_open`), `;`
>   separator, `.` decimals, UTF-8 without BOM, no sum lines.
> - Where the values come from (later overrides earlier): price and supplier on the element → article data from the
>   EPLAN Data Portal and the EDZ packages in `herstellerdaten` (cache `einkauf/artikeldaten.csv`, 30 days) → the
>   company price list `einkauf/preisliste.csv` in the data folder (`Bestellnummer;Preis;Lieferzeit;Lieferant`,
>   optionally `Preiseinheit;VPE;EAN;Hersteller;Währung`; its header is written on the first export).
> - Checked honestly: without a token the Data Portal gives EAN/GTIN and lifecycle, but no price, delivery time or
>   packaging unit; the commercial data CSV with a token holds master data only. EDZ packages carry packaging unit and
>   quantity unit, their price fields are 0. Prices and delivery times therefore come from the price list; anything
>   missing stays empty.
> - CLI: `--export-purchase <project> <list.xlsx|list.csv> [--online] [--erp]`, `--fetch-commercial <project>
>   [--offline]`. Script API: `purchaseList()`, `exportPurchaseList(file, '{"online":true,"erp":true}')`,
>   `fetchCommercialData()`, `purchasePriceListPath()`.
>
> **Cabinet layout and panel manufacturing** (menu *Cabinet layout*, the EPLAN Pro Panel 2D workflow)
> - *Build cabinet...*: the whole layout in six guided steps with a tick each -- enclosure with mounting plate
>   (Rittal by order number), DIN rails and ducts as a grid (ducts on the edges and between the rows, one rail per
>   row), devices and terminal strips of the schematic, check, 3D and export. The single commands stay under
>   *Single steps*. Enclosures are found by width, height and depth (closest fit first, sizes read from the
>   article description); every enclosure gets a page of its own. *Insert mounting surface* asks only for tag,
>   width and height and takes holes and edges from the nearest manufacturer plate of a series (KX, AX, VX ...),
>   stretched to the size wanted.
> - *Layout check* as a side panel: parts on each other, in a duct, beyond the surface, without holes, terminal
>   strips too short for their terminals (widths from the models); a click selects and shows the part, the list
>   follows every change. Parts of one device and a device hung onto its partner (combination list) are fine.
> - A single click on a duct, rail or surface shows its own properties in the side panel: name, length, width,
>   height, part, and for a surface where it is (plate, door, left/right wall); every change is one undo step.
> - Mounting surfaces (plate, door, wall) to scale, DIN rails, cable ducts and C profiles with their fixing rows
>   (thread or through hole, spacing, end distance, zero cut), cut-outs (round, rectangle, slot, hex, oct) and
>   keep-out areas -- ordinary shapes carrying a `<panel>` role, so they move, copy and undo like any shape.
> - *Place devices from the schematic*: each device becomes a thumbnail of its real size (stays out of the BOM),
>   snapped onto the DIN rails, carrying the drilling patterns of its part.
> - A dragged device sits with its clip (EPLAN middle offset, else its centre) on the DIN rail centre line and snaps
>   flush to a free edge of a neighbour within 4 mm, on the rail or free on the plate (Shift: free).
> - *Climate calculation...* (IEC/TR 60890 surfaces, power loss `power_loss_w` from the EDZ import, fan or cooling
>   unit needed) and the duct fill of the wires of the schematic routed through the ducts (finding from 70 %, coloured
>   in the *Duct fill view*) also show in the layout check; formulas and sources in `FORMELN.md`. Wires no duct
>   takes (a plate without ducts, or devices no duct joins) are laid on the plate as bundles: later wires follow
>   the earlier ones, with the cable ties and the bundle diameter in the summary and the bundles drawn in the view.
> - Devices are drawn with the manufacturer's panel layout drawing from the EPLAN Data Portal (by order
>   number, cached in Documents/panel-templates/devices), which also gives their size.
> - Mounting variants per part (`<drillingpatterns>`): on a DIN rail it leaves no hole, screwed it leaves its
>   pattern; the EDZ import reads width/height/depth, snap height, middle offset and the EPLAN `construction`.
> - Drilling view over the sheet, manufacturing report with warnings (hole in a keep-out area, overlaps, device
>   without pattern), export: one DXF R12 in mm per surface (layers per hole kind) plus hole list and cut list.
> - 3D view (Qt OpenGL) of plate, rails, ducts and devices; STEP models of parts are shown when QElectroTech is
>   built with Open CASCADE (MSYS2 package `opencascade`, found automatically by CMake). A click selects on the sheet
>   and lights up the whole terminal strip or the device with its carrier.
>   - Models are found by order number in the folder `3D` next to the company collection
>     (`3D/<manufacturer>/<order number>.stp`, with or without dashes) or `QET_3D_DIR`; the footprint on the plate
>     decides how a model stands, its depth is its own. Without a size a device takes its outline from the model.
>   - The enclosure (by its article) is drawn see-through; door and side walls are mounting surfaces of their own
>     (`face="door|left|right"`), their devices face outwards. The *Door* slider opens the door (0-120°, hinge on the
>     left) with its devices; scripts: `renderPanel3D(..., doorAngle)`, `exportPanel3D(..., doorAngle)`.
>   - Accessories (`accessories`, `artikel_N` of the schematic device) are mounted with the device, e.g. an ET 200SP
>     BaseUnit under its module; terminal strips show every terminal of QElectroTech's terminal strip with its model.
>   - Ducts without a model are drawn as slotted ducts with lid. Export as glTF (`.glb`) for any 3D viewer.
>   - Dark graded background, key and fill light with gloss, a floor with a soft contact shadow, edges on the
>     boxes, 4x multisampling; view buttons (iso, front, top, left, right, fit) on the picture.
> - `bohrbilder.csv` in the company or user collection: holes, threads and cut-outs for parts without a pattern
>   (order number with wildcards, from the device centre, source per line -- values from data sheets).
> - Script API: `setShapePanel`, `shapePanel`, `panelReport`, `exportPanelDxf`, `stepInfo`, `exportPanel3D`,
>   `renderPanel3D` (picture), `addPanelGrid`, `panelClimate`, `panelDuctFill`.
>
> **EPLAN projects and the built-in assistant**
> - File > *Import EPLAN project* (`.zw1`): the whole project becomes a linked QET project -- forms and title blocks,
>   PLC cards as PLC masters with their channel table, symbolic addresses traced like EPLAN, a report of channels it
>   could not link (`sps_bericht.txt`). The same command reads an EPLAN export (`.epdz`, e.g. from EPLAN eView) as
>   an editable project: every EPLAN symbol becomes a part with its terminals (names from the export), article,
>   designation and function text; the connections become conductors running where EPLAN drew them, with colour,
>   section and potential; interruption points become linked report arrows, coils and contacts master and slave;
>   frame, title block and structure boxes are kept. Beside it the device list, the connection list and the 3D
>   installation spaces (`.e3d`). Without Python the pages come in as pictures (`--import-epdz export.epdz`).
> - File > *Import WSCAD project*: a WSCAD project folder (ELECTRIX/SUITE 6.x and later, `Database/WSCAD6.db`
>   and the `.wsELD` schematic pages) becomes an editable QET project -- every page a folio with the WSCAD frame
>   and title block, every symbol a part with its graphics, terminals, device tag, article and function text; the
>   connection list becomes conductors running where WSCAD draws them (with colour, section, potential); arrows
>   with a target become linked report arrows, coils and contacts master and slave, PLC channels show their
>   addresses (E0.7, AEW1); texts in WSCAD's font Roboto Mono. Articles the company collection does not know yet
>   become parts under manufacturer/category/order number. Beside it a device and a connection list (CSV). Format:
>   [tools/wscad_import/FORMATBESCHREIBUNG_WSCAD.md](tools/wscad_import/FORMATBESCHREIBUNG_WSCAD.md).
> - Claude assistant as a dock window (button *Claude* in the main toolbar): it reads and changes the open project
>   through the MCP server below; images and PDFs can be attached. With an API key, or in own builds
>   (`-DQET_CLAUDE_KONTO=ON`) through one's own Claude account.
> - *Draw terminal strip*: one stroke across conductors places a terminal on each, from a terminal catalogue (filter,
>   preview to scale, photo), multi-level terminals (L/N/PE) included.
> - Manufacturer portals (Siemens, Rittal, 3Dfindit, SEW, WAGO, Keyence, Beckhoff, RS Components): accounts in the system key store, missing
>   parts fetched automatically (`--fetch-parts`). Runs on Windows and macOS (workflow `macos-build.yml`).
>
> **Shared storage (SharePoint, OneDrive, network drive)**
> - Project lock: opening a project a colleague has open says "open by … since …" and offers *Open read-only*,
>   *Edit anyway* (with a warning) or *Cancel*. A lock without a heartbeat for 10 minutes (crash, PC off) is offered
>   to take over; the lock of a crash on one's own PC is taken by itself. Headless: `--lock-status <project>`.
> - Read-only prevents every save to the file (also autosave, scripts and MCP); changes go to another file with
>   *Save As*.
> - OneDrive/SharePoint conflict copies ("project-<PC name>.qetz") beside the project are reported on opening.
>
> **Pneumatics, hydraulics and simulation** -- unlike the upstream note further down, this fork simulates
> - Fluid parts list: Project > *Export the fluid parts list...* or `--export-fluid-bom` -- valves, cylinders and
>   other fluid parts (identical ones grouped, with their figures) and the lines by kind and size with their lengths
>   added up. Each fluid line can carry its own length (conductor panel, script/MCP `length`, e.g. "1.5 m"); it
>   belongs to that line only, not to the whole potential.
> - Tab *Fluid power* in the properties of a valve or cylinder: a placed part's own cylinder sizes (bore, rod,
>   stroke) without changing the symbol.
> - The 437 pneumatic and hydraulic symbols of the common collection carry simulation data (graphics unchanged):
>   named ports with medium, function, positions and flow paths of every directional valve, actuation, cylinder data
>   and characteristic values (`<fluid>`, generator `tools/symbole/qet_fluid_daten.py`). Valve coil ↔ valve and relay
>   ↔ contacts as master/slave, silencers and plugs at free ports, *Project > Check fluid power*.
> - View > *Simulation*: pneumatics (ISO 6358 flow), hydraulics (orifices, pumps, relief, accumulators with gas
>   law), cylinders with force balance and friction, the electric control (buttons, limit and pressure switches,
>   relays, timers, counters, coils), PLC programs in Structured Text (IEC 61131-3 subset with step sequences) and
>   GRAFCET charts after IEC 60848 drawn with the GRAFCET symbols (redrawn on the grid, `bauteile/grafcet`), with
>   partial grafcets, enclosing steps, macro steps and forcing orders. Faults after FluidSIM (stuck spool, open coil, leak,
>   clogged part, check valve stuck, switch that never or always switches) are set per part (`sim_fault`) and repaired by an event. Stage 1 of analog electrics: R, C, L, sources
>   and diodes solved by Kirchhoff's laws (`sim_role` circuit); stage 2 couples it to the switching logic: contacts switch
>   in the circuit, relay and valve coils (R, L) pick up by their current, PLC analog inputs and outputs (AI, AQ);
>   stage 3 adds bipolar transistors (Ebers-Moll) and operational amplifiers,
>   stage 4 fuses, circuit breakers (B/C/D) and motor protection (class 10),
>   stage 5 DC motors and squirrel-cage induction motors on a three-phase supply.
>   Special drives (R12): fluidic muscle Festo DMSP from the catalogue force/displacement graphs and hydraulic pressure
>   intensifier (bypass, pump piston, pilot check valve) from data sheet values.
>   FluidSIM parts added in 1.47.0: proportional valve MPYE (Festo flow characteristic), pneumatic timers, delay valves,
>   preset counter, two-hand control block, vacuum efficiency valve; 1.48.0: step modules TAA/TAB and muscle with guide cylinders.
>   Lines under pressure turn blue/red, live wires red, active steps get a token; buttons and valves are operated in
>   the window or by clicking the symbol; a live list shows the PLC and GRAFCET variables. As in FluidSIM the symbols
>   move (1.54.0): piston and rod of a cylinder travel with the stroke, also in a turned symbol, and the fields of a
>   directional valve slide under the ports, part way while the spool switches. Only the display changes; after
>   *Stop* the plan is as before.
> - Headless: `--simulate plan.qet --event "0.2 -SF1 an" --duration 2 --csv out.csv --png folder`.
>   `--simulate-reference` checks the simulation core against analytical solutions, OpenModelica runs (motion and
>   pressures) and test projects run end to end; invalid data and computing faults stop a run with a message.
>   Every part is simulated only through the versioned model catalog (`--simulate-catalog`); parts without a
>   model stop the run before it starts. `--signals/--measure` give pressures, directed flows, cylinder travel,
>   speed and force, motor and swivel angles and suction cup holding force with SI units. Hydraulic motors, vacuum
>   generators, suction cups, vacuum switches, semi-rotary drives, pipes with length and bore, quick couplings
>   (coupled/uncoupled), clogged filters, 4/3 proportional valves, counterbalance and sequence valves, pressure
>   compensators, shock and anti-cavitation blocks, the pneumatic sequence valve, cylinders with mounting angle,
>   force profile, spring characteristic and FluidSIM friction, compressed air motors, multi-position cylinders, load sensing power units, 6/3 hand lever valves, load units, steering units, pilot joysticks, pilot operated double check valves, load sensing control blocks, priority valves, and analog
>   signals and controllers (function generator, setpoint card, PID and state controller, PT2, integrator,
>   comparator, proportional amplifiers, position controlled proportional solenoids, pressure, flow and position
>   sensors, proportional relief valve) with closed pressure and position loops are simulated too. Roadmap status: [tools/simulation/ROADMAP_STAND.md](tools/simulation/ROADMAP_STAND.md).
>   Guide: [tools/simulation/README.md](tools/simulation/README.md).
> - TIA Portal LAD/FBD blocks (SimaticML export) become Structured Text for the simulation:
>   `--simaticml-to-st block.xml [program.st]` or `qet.simaticMlToSt(path)` -- contacts, coils, set/reset,
>   comparisons, edges, TON/TOF/CTU/CTD, Move and arithmetic; calls of own blocks and SCL/STL networks are listed as
>   not translated, and the result is compiled by the simulation at once.
> - Company distribution without git: a SharePoint library synchronised by OneDrive -- install by double click,
>   update check at start, Help > *Report a bug or a wish...*, company parts from the distribution folder.
>   Guide (German): [tools/verteilung/README.md](tools/verteilung/README.md).
> - File > *Import FluidSIM circuit (.circ)*: FluidSIM 6 circuits become a project that simulates at once -- parts,
>   wires, coil and relay links, the flow paths of every valve position, all parameters with their units, the
>   electric roles (supply, push buttons, limit switches from the distance rules, valve solenoids) and the GRAFCET
>   charts with the GRAFCET PLC. Also `tools/fluidsim_import/fluidsim_plan.py` and MCP `qet_fluidsim_import`;
>   `fluidsim_batch.py` imports and simulates all FluidSIM examples as a check. Every part is drawn with the fork's
>   own symbols after ISO 1219 / IEC 60617 (only connections and data are read from the file), so anyone can
>   import a circuit, without FluidSIM installed and without Festo graphics in the project.
>
> **Tools** (`tools/symbole/`)
> - `pdf_symbol.py` / `pdf_blatt.py`: take symbols or whole sheets 1:1 from a vector PDF (e.g. an EPLAN plan), with
>   real conductors and nodes.
> - `verknuepfung_setzen.py`: set the master/slave link type of imported manufacturer symbols by their role (coil,
>   contact, protection device, PLC module, PLC channel, device pin).
> - `anschluesse_ergaenzen.py`, `nachzeichnen_symbole.py`: add missing terminals, redraw your own symbols
>   (`bauteile/nachgezeichnet/`).
>
> **MCP server** (`misc/qet-mcp/`): a Model Context Protocol server (Python standard library only) that lets an
> AI assistant read, check and change QElectroTech projects -- project info, elements, conductors, diffs, headless
> exports, edits, symbol building, EPLAN Data Portal search and import, design-rule and layout checks, SQL over the
> project database, script buttons, a live mode on the open project, the simulation (`qet_simulate`,
> `qet_simulate_reference`) and the FluidSIM import (`qet_fluidsim_import`). Set it up and see every tool in
> [misc/qet-mcp/README.md](misc/qet-mcp/README.md).
>
> **Cross-references, wire numbers, PLC addresses, network (compared with OpenWiring)**
> - Comparison list (German): [docs/vergleich-openwiring.md](docs/vergleich-openwiring.md).
> - Star folio report: one report linked to every free report of its name on other folios (+24V going out to many
>   folios); its cross-reference names all their positions. Link editor *Star*, `qet.setReportStar()`.
> - Pair cross-reference (EPLAN "Paarquerverweis"): a contact shown once more on another folio as a drawing only;
>   it follows the contact's label and terminals, the contact mirror leaves it out, the two point at each other.
>   `qet.addPairRepresentation()`.
> - One-click fixes in the Check panel (*Fix*): link a folio report or make it a star, link a contact to its coil,
>   give a label, renumber a wire number given twice, delete an orphaned pair cross-reference.
>   `qet.checkFixes()`, `qet.applyCheckFix()`.
> - Wire numbers by pattern (*Project > Wire numbers by pattern...*): `{seite}.{n:2}` (`{page}` too), column, row,
>   cabinet, plant, letters `{n:A}`; counter per folio, cabinet or project; reserve per folio; by columns or rows;
>   fixed or recalculated. `qet.setWireNumberPattern()`, `qet.numberWires()`.
> - PLC address formats per station: Siemens (I0.0, German E0.0), IEC/CODESYS, Omron, Beckhoff TwinCAT (`AT %I*`),
>   IO-Link ports, "analog first" (WAGO). `qet.setPlcStation()`, `qet.assignPlcAddresses()`.
> - Network addresses (*Project > Network addresses...*): every network device with its problems, free IP addresses
>   from the project's IP networks, PROFINET names from location and label, CSV.
> - Wiring list of the cabinet layout: each wire in wiring order with cross-section, ferrule, cut length
>   (`qet.exportPanelWireList()`).
> - QET-Text v1 for AI agents: a folio as text; MCP `qet_folio_text`, `qet_folio_text_check`, `qet_folio_text_apply`.
> - Import from a vector PDF of another CAD (SEE Electrical, ...): `tools/pdf_import/pdf_projekt.py`, all pages.
>
> **For AI assistants**: skills in `.claude/skills/` (Claude Code loads them in a clone; other tools: read the
> `SKILL.md`, it points to its sub files):
> - `qet-schaltplan-zeichnen` – how to draw, check and link EPLAN-style sheets by script, GRAFCET included.
> - `fluidtechnik` – pneumatic and hydraulic plans: data model, ports, coil ↔ valve, FluidSIM import.
> - `qet-simulation` – simulating plans: conventions, PLC programs, GRAFCET, how the core is checked, lessons.
> - `bauteile-herunterladen` – fetching manufacturer data (EPLAN macros, DXF, STEP) for missing parts.
> - `eplan-wissen` – the EPLAN platform help 2.9 in own words (PDF jumps, cross references, designations, terminals,
>   cables, PLC, reports, macros/articles, property IDs, check messages …), every rule with its source URL and its
>   meaning for QET. Start: `.claude/skills/eplan-wissen/SKILL.md`.
>
> Manufacturer files themselves are not included (terms of use of the portals).
>
> **Trademarks**: EPLAN, EPLAN Data Portal, WSCAD, FluidSIM, sPlan, Elektroplanung, AutoCAD, SEE Electrical,
> SIMATIC, TIA Portal, SOLIDWORKS, Microsoft Excel, SharePoint, OneDrive and the names of manufacturers and
> portals (Siemens, Rittal, Festo, Phoenix Contact, Weidmüller, WAGO, Beckhoff, Keyence, SEW, Lapp, 3Dfindit and
> others) are trademarks or registered trademarks of their respective owners. They are named only to say which files
> or data this program can read or write. This fork and QElectroTech are not affiliated with, endorsed or sponsored
> by any of them. The imports read the files by their published or observed format; no code of these products is
> included.

---

# QElectroTech

### What it is

QElectroTech, or QET in short, is a libre and open source desktop application to create diagrams and schematics.
The software is primarily intended to create electrical documentation but it can also be used to draw any kinds of diagrams, such as those made in pneumatics, hydraulics, process industries, electronics...
Generally speaking, QET is a **CAD/CAE editor focusing on schematics drawing features**.

This means that there are no embedded simulating or calculating functionalities and it is not planned to implement them.

The main goal of the developers is to provide a libre, easy to use and effective software for **schematics drawing purposes**.

### Version

The current stable version is 0.100 and was released on 2026.01.25.
Once it has been officially released, the stable version is always frozen and is no longer developed.

New functionalities, bug and issue fixings are further made in the development version (currently 0.100.1 or 0.200.0 if based on new Qt6 port), which can also be [downloaded](https://qelectrotech.org/download.php).

Users who want to test and take benefits from the last software implementations should use the development version. But... use it at your own risk, since things are sometimes broken or only partially implemented until they are done!

### License

The software is licensed under [GNU/GPL](https://www.gnu.org/licenses/old-licenses/gpl-2.0.en.html).
You are free to use, copy, modify and redistribute it under the terms of the license.

Like many other open source software, QElectroTech is provided as is, without any warranty.

### Trademarks

EPLAN, EPLAN Data Portal, FluidSIM, sPlan and WSCAD, and the names of manufacturers whose part data can be imported, are trademarks or registered trademarks of their respective owners. They are named only to say which files QElectroTech can read. QElectroTech is not affiliated with, endorsed or sponsored by any of them. The imports read the files by their published or observed format; no code of these products is included.

### Development / technical choices

The development follows the classical way of free and open source software: the source code, written by a community of users, is freely accessible.
*    Get sources and sub-modules
```txt
git clone --recursive https://github.com/qelectrotech/qelectrotech-source-mirror.git
```

Here are the technical choices made for the software development:

*   Integrated development environment: [Qt Framework](https://www.qt.io/ide/)
*   Libraries: Qt 6.x
*   [KF6 Framework](https://github.com/KDE)
    [Cmake](https://cmake.org/install/)
    [kcoreaddons](https://invent.kde.org/frameworks/kcoreaddons)
    [kwidgetsaddons](https://invent.kde.org/frameworks/kwidgetsaddons).
*   Coding language: [C++](https://en.wikipedia.org/wiki/C%2B%2B)
*   GUI translations: [Qt Linguist](http://doc.qt.io/qt-6/qtlinguist-index.html)
*   Version control: [GIT](https://github.com/qelectrotech/qelectrotech-source-mirror.git)
*   Doxygen documentation :[Doxygen](https://download.qelectrotech.org/qet/doxygen/html/)
*   QtCreator qch doxygen :[QElectroTech.qch](https://download.qelectrotech.org/qet/doxygen/QElectroTech.qch)
*   File format for projects, elements and titleblocks: [XML](http://www.w3schools.com/xml/xml_whatis.asp)
*   Main development platform: [GNU/Linux](http://getgnulinux.org/en/linux/)
*   Targeted platforms: Windows, GNU/Linux, Mac OS X, BSDs
*   [Forum](https://qelectrotech.org/forum/index.php)
*   [Wiki](https://qelectrotech.org/wiki_new/)
*   [Mantis_bugtracker](https://qelectrotech.org/bugtracker/my_view_page.php)

If you wish to be informed of the latest developments, browse the [archive](https://listengine.tuxfamily.org/lists.tuxfamily.org/qet/) of the project mailing list where all commits (changes) are registered. This archive is publicly available, you don't need any account to access it.


# Features

QElectroTech is a free and open source software.
No need to worry about restrictive licensing, privacy violation or dependency on a company.
Zero cost and no licensing fees!
But you are welcome to make a donation to support the development

QElectroTech runs on the 3 most widespread operating systems for desktop computers in the world.
Files that were created on an OS can be edited on another OS without any conversion or restriction.
MS Windows users can even run the "ready-to-use" version of QElectroTech from an external medium with no need to install it on an access restricted computer.


Take advantage of the modern GUI

Toolbars and panels can be enabled/disabled, moved and displayed the way you want to work.
Panels can be stacked on each other (as tabs) or docked on the sides (as docks) or completely separated from the main window (as windows).
The GUI can fit to small or big screens, and even to multi-display configurations.
![](https://download.qelectrotech.org/qet/images-features/0030.png "GUI overview")


The GUI of QElectroTech is translated in 25 languages.
You only need to restart the application for the new selected language to take effect.
![](https://download.qelectrotech.org/qet/images-features/0040.png "Lang menu")

Create technical documentation in professional quality

Size, look and informations of the folios (sheets) are fully configurable.
You can set vertical and horizontal headers (printed rulers) individually on and off, set number of columns and rows, and set width/height of each column/row.

Titlebocks can be created and edited with the embedded titleblock editor to perfectly suit your needs.
Custom variables can be defined to display the informations you wish in the titleblock.
![](https://download.qelectrotech.org/qet/images-features/0055.png "Titleblock editor")

With only 2 mouse clicks you can add a full automatic generated table of content.
Changes in the documentation are updated on the fly.
![](https://download.qelectrotech.org/qet/images-features/0060.png "Table of content")

Choose from more than 8.200 symbols...
The embedded QET collection contains a rich library of electric, logic, pneumatic, hydraulic and fluid symbols.
The library grows at every new release thanks to an active user community.
![](https://download.qelectrotech.org/qet/images-features/0070.png "Collections")

...or create your own collection

The embedded element editor is a nice tool to create your own elements (symbols or anything else).
Your own elements are stored in the user collection.
![](https://download.qelectrotech.org/qet/images-features/0080.png "Element editor")

Quickly find what you need

All collections can quickly be searched with the integrated search engine.
Furthermore, the search request can be restricted to the folder of your choice.
![](https://download.qelectrotech.org/qet/images-features/0090.png "Search engine")

Easily draw complex schematics

To add an element on the drawing area, it only needs a drag & drop from the collection panel.
![](https://download.qelectrotech.org/qet/images-features/0102.png "Drag and drop")

Elements are automatically connected if they are aligned, or connected from point to point by pulling a conductor with the mouse.
![](https://download.qelectrotech.org/qet/images-features/0105.png "Conductor connections")

The path of every conductor can be modified by moving its handles with the mouse.
![](https://download.qelectrotech.org/qet/images-features/0107.png "Conductor handles")
And of course, you can accurately zoom with the mouse wheel over the drawing area to catch the smallest details.

Link elements together to create cross references

Several types of element can be linked together to display a cross reference text.
All types of cross references are automatically updated on the fly, you don't need to think about them if you make changes.
![](https://download.qelectrotech.org/qet/images-features/0112.png "Cross ref elements")
To speed up your work, linkable elements are easily searched and shown.
![](https://download.qelectrotech.org/qet/images-features/0115.png  "Cross ref search")


Export informations to a parts list
Informations of all elements in the project can be exported to a .csv file that can be read and edited by any spreadsheet application.
![](https://download.qelectrotech.org/qet/images-features/0122.png "Element informations")

This way, you can make your own parts list or bill of material using the full power of a spreadsheet program.
![](https://download.qelectrotech.org/qet/images-features/0125.png "Spreadsheet")
Print to pdf and/or export your work to images

Your whole documentation or only selected parts of it can be printed to a real printer or to a pdf file.
Alternatively, you can export to vector (svg) or pixel (png, jpg, bmp) format images.

### And much more:

*   open and edit several projects at the same time
*   import images (.bmp, .jpg, .png, .svg) in your diagrams
*   add basic shapes (lines, rectangles, ellipses, polygons) to your drawings
*   edit the thickness, the line style and the color of conductors
*   define some autonum patterns for conductors, symbols and folios
*   take advantage of the open xml standard of elements and projects to create custom tools
*   search and replace Widget (Ctrl + F) in entire project
*   conductors num can be exported to csv file.
*   ***

Nomenclature

A new nomenclature tool appears in the menu: project -> Add a nomenclature.
The nomenclature is presented in the form of a configurable table separated into two parts: the display (the form) and the content (the background).
- Display: the size and position of the table, the margins between text and the table cell, the alignment of the text in the cells and the font. The configuration of the table headers and the table itself are separate.
- Content: the information to display in the table and the order in which it should be displayed.

![](https://download.qelectrotech.org/qet/images_depeche_linuxfr/08/dialogue_nomenclature.png "nomenclature dialogue")

In order to speed up the establishment of a nomenclature, it is possible to export / import the display and content configurations separately. This is the "Configuration" part that can be seen in the photos above.

Behind the scenes, an SQLite database does the work, so setting up the content is nothing more or less than an SQL query created using a dialog (screenshot by right).
The SQL query is configured as follows (from top to bottom in the screenshot):
- “Available information”: the information to display;
- "Filter": filter the information (is not empty, is empty, contains, does not contain, is equal to, is not equal to) only one filter can be applied per information, it is not possible combine several;
- "Type of elements": allows you to filter on what type of element you want to obtain information.

At the bottom, a checkmark "SQL query" allows you to edit a personalized query, if the basic options are not sufficient.

When a nomenclature is too large to be contained in a single folio, it is possible to separate it on several folios, the tables of each folio are then linked together. When creating a nomenclature, this option is activated by default, which has the effect of adding the necessary number of folios, adding a table in each of them and linking them together.

Finally two buttons are available in the property panel:
- "Fit the table to the folio": positions and adjusts the size and determines the number of rows in the table in relation to the folio;
- "Apply geometry to all tables linked to this one": applies the three properties mentioned above to all linked tables in order to save time and maintain aesthetic consistency.

And to finish a table
![](https://download.qelectrotech.org/qet/images_depeche_linuxfr/08/tableau.png "table")


Summary

The old summary has been completely removed from the code in order to make room for the new one which is exactly the same as the nomenclature (a large amount of the code is common), with the exception of the SQL query (and its dialog to configure it) which offers specific information for editing a summary.

Export of the internal database

The database used by the nomenclature and the summary can be exported in a “.sqlite” file.
Currently this is irrelevant, as the function was created during development for debugging purposes, we left it.
Note that the database will become increasingly important in the future of Qet.


Export of the wiring list

In order to be able to use the wiring number printers more easily, the names of conductors can be exported in CSV format, the export respects the quantity of conductors in order to print the right quantity of numbers, for example a potential numbered 240 composed of 3 wires will give 6 × 240 (2 numbers per wire × 3 wires) in the CSV. 



### Story

The QElectroTech project was founded in 2007 by two french students, Xavier and Benoit.
Xavier developed the base application itself and made all technical choices about the development.
The first version of QET (0.1) was released on 09.03.2008.
However, both Xavier and Benoit do not participate anymore in the project since 2013.

Following this period, new developers and contributors took over the project and kept it alive.
The development and the many translations are actively maintained.
New functionalities and evolutions are planned to make QET ever better.

Nowadays, QET is not only used by many individuals, teachers and students but also by professional electricians and companies all over the world.

  
### Donate Money

If you love QElectroTech, you can help developers to buy new hardware to test
and implement new features. Thanks in advance for your generous donations.

For more information, look at [Paypal](https://www.paypal.com/donate/?cmd=_s-xclick&hosted_button_id=ZZHC9D7C3MDPC&ssrt=1694606609672)



