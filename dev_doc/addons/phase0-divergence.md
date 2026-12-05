# Phase 0: Fork und Original angleichen – Inventar

Stand 05.12.2026, Zweig `phase0/upstream-sync`. Original: master f9501660b.

## Was Schritt 0.1 (Merge-Commit c50341551) gemacht hat

Das Original ist gemergt, alle 30 Konflikte gelöst:

- **Übernommen aus dem Original:**
  - Klemmenliste (Tabelle und CSV-Export, #2067)
  - Sperre gegen globales Überschreiben an Leitern (#2071)
  - Symbol in der Farbe seines Leiters (#2087)
  - Kabel- und Brückenkorrekturen (#2083, #2084)
  - CI mit Open CASCADE
  - 265 geprüfte deutsche Übersetzungen, die im Fork leer waren
- **Beides behalten, wo beide Seiten ergänzt haben:**
  - Leiter-Eigenschaften (Endbeschriftung und Sperre)
  - Mehrfachbearbeitung von Leitern (eigene Länge je Leitung und Sperre); der Fork-Test ist an die neue Parameterreihenfolge angepasst
  - `Element` (Sternverweis und Leiterfarbe)
  - Hauptfenster (TIA, Kabelübersicht und Klemmenlisten-Export)
- **Fork-Fassung vorerst behalten:** Schrank, .epdz-Leser, Importer. Grund siehe unten.

## Regressionslauf von Schritt 0.1 (Linux, Debug, Qt 6.8.3)

Merge-Stand 51702e22d (Merge + Achsen-Korrektur des Originals im Schrank).

| Prüfung | Ergebnis |
|---|---|
| Vollbuild (alle 2 320 Ziele) | ohne Fehler |
| `ctest` (390 Tests) | 384 bestanden, 1 übersprungen, 5 fehlgeschlagen |
| neue Tests des Originals (`tst_terminallisttable`, `tst_symbolconductorcolor`, `tst_conductorblockoverwrite`, `tst_cableorphan`) | bestanden |
| Add-on-Integration (`run_integration.py`) | 61/61 |
| Etikettendruck-Parität (90 Fälle) | 90/90 bytegleich |
| Python-Testsätze (FluidSIM, sPlan, WSCAD, Elektroplanung, .epdz, Symbole, Assistent, SDK, i18n) | wie vor dem Merge (gleiche Fehler, siehe unten) |

Die 5 Fehlschläge:

- `tst_selectionpanelheight`, `tst_pdfjumpmark`, `tst_pdfreproducible`,
  `tst_checksettings`: schon vor dem Merge, gleiche Meldung (siehe
  `status.md`).
- `tst_dockminwidth::gridOfCheckBoxesWidensAgain`: einmal unter Volllast
  (`ctest -j2`); allein und mit zweiter Instanz parallel 8 von 8 Läufen
  grün. Der Test wartet mit festen Zeiten (`qWait(200)`), weder Test
  noch Code sind vom Merge berührt – zeitabhängig, nicht vom Merge.
- `tst_claudebutton` übersprungen: kein Python-Paket `anthropic`.

Schon vor dem Merge fehlschlagend, durch die Divergenz verursacht:
`test_wscad_import` (1 von 24) und `test_epdz_nach_qet` (7 von 20) – dort
laufen die Tests des Originals gegen den älteren Fork-Code.

Eigener Befund, nicht vom Merge: `tools/konfigurator/test_konfigurator.py`
findet unter Linux die Funktionsvorlagen nicht. Mit
`QET_FUNCTION_TEMPLATES_DIR` laufen 41 Prüfungen, 3 scheitern an einer
Vorlage in einem Unterordner (`Sensoren/DI-Sensor mit Kabel`). Ursache
liegt in der Vorlagensuche, noch nicht behoben.

Echte Eingabedateien für einen Vergleich der Importer (FluidSIM `.circ`,
sPlan `.spl8`, EPLAN `.epdz`/`.zw1`, WSCAD) liegen nicht im Repository;
ohne sie lässt sich die Gleichheit der beiden Importer-Fassungen nur mit
den vorhandenen Testsätzen zeigen, nicht an echten Projekten.

## Das eigentliche Problem

18 PRs aus diesem Fork wurden im Original **überarbeitet** übernommen
(Review: englische Namen, Aufteilung in kleinere Klassen, zusätzliche
Tests). Bei jedem späteren Merge des Originals in den Fork hat der Fork
seine eigene, ältere Fassung behalten. Deshalb stehen heute zwei
Fassungen derselben Funktion nebeneinander:

| | Dateien |
|---|---|
| Aus Fork-PRs, im Original anders als im Fork | 97 |
| davon nach dem Merge im Baum: Fork-Fassung | 76 |
| Original-Fassung | 8 |
| gemischt (Konflikt gelöst) | 7 |
| nur im Original, im Fork nicht eingebaut | 6 |

Nachweis an den Python-Importern (Tests über Kreuz, je mit vollständigem
`tools/`-Baum):

| Importer | Original-Code + Original-Tests | Fork-Code + Original-Tests | Fork-Code + Fork-Tests | Original-Code + Fork-Tests |
|---|---|---|---|---|
| sPlan | 13 bestanden, 2 übersprungen | 10 fehlgeschlagen, 3 bestanden | 8 bestanden | lädt nicht (`planvorlagen` fehlt) |
| WSCAD | 27 bestanden | 12 fehlgeschlagen, 15 bestanden | 22 bestanden, 1 fehlgeschlagen | lädt nicht (`wscad_nach_qet` fehlt) |
| FluidSIM | 29 bestanden | 3 fehlgeschlagen, 8 Fehler, 18 bestanden | 23 bestanden | lädt nicht (`fluidsim_plan` fehlt) |

Das Programm ruft im Fork die deutschen Fork-Skripte auf
(`splan_nach_qet.py`, `wscad_nach_qet.py`, `epr_nach_qet.py`,
`fluidsim_plan.py`, `eplan_nach_qet.py`). Die englischen Original-Skripte
(`splan_to_qet.py`, `wscad_to_qet.py`, `fluidsim_import.py`) liegen
ebenfalls im Fork, werden aber nicht benutzt. Das sind **schon heute
doppelte Implementierungen**.

Der Fork-Schrank (`sources/panel`, 12 256 Zeilen) gegenüber dem des
Originals (6 902 Zeilen): fast jede Zeile ist anders. Der Fork kann mehr,
zum Beispiel:

- Tür öffnen, Gehäuse, Zubehör, Bündel, Gehäusesuche
- Bohrbilder aus `bohrbilder.csv`, Montagevarianten, E3D
- Data-Portal-Zeichnungen, EPLAN-Layout-Import

Das Original hat:

- die dialogfreie Aufteilung (`PanelBuilder`, `Panel3D`, `PanelCheck`)
- 64 Testfälle (`tst_panellayout`, `tst_panel3d`); der Fork hat davon keine
- eine Korrektur, die dem Fork fehlt (`bebf4fd64`: ein Gerät kippt nicht
  mehr auf den Rücken, wenn eine andere Achsenreihenfolge nur knapp besser
  passt)

## Vorgehen je Bereich (Schritt 0.2 ff.)

Regel: Die Original-Fassung ist die Basis. Die Fork-Zusätze werden darauf
umgesetzt. Beide Testsätze müssen grün sein, bevor die Fork-Fassung
entfernt wird. Nichts wird überschrieben, ohne dass seine Funktion vorher
in der Original-Fassung nachgewiesen ist.

| # | Bereich | Dateien | Vorgehen | Nachweis |
|---|---|---|---|---|
| A | sPlan-Import | `tools/splan_import` (Fork zusätzlich `splan_nach_qet`, `geraetekasten`, `makros`, `splan_analyse`), Dialog | Original-Skript als Basis; Gerätekästen und Makros als Module darauf; Dialog auf `splan_to_qet.py` | Original- und Fork-Tests grün, `tst_splanimportdialog` (Original-Fassung) |
| B | WSCAD-Import | `tools/wscad_import` (Fork zusätzlich `wscad_nach_qet`) | ebenso | ebenso, `tst_wscadimportdialog` |
| C | FluidSIM-Import | `tools/fluidsim_import` (Fork zusätzlich `fluidsim_plan`, `eigene_grafik`) | ebenso; die Simulationsdaten aus dem Fork bleiben | `test_fluidsim_import` beider Seiten, `tst_fluidsimimport` |
| D | EPLAN .epdz und .zw1 | `eplan_zw1/*` (Fork: 22 eigene Dateien; `eplan_grafik` 1 157 gegen 424 Zeilen) | `.epdz`: Original-Leser und Original-Dialog übernehmen; `.zw1`: bleibt Fork, nutzt die englischen Hilfsfunktionen von `eplan_grafik` | `test_epdz_nach_qet` (heute 2 Fehler im Fork), `tst_eplanprojectimport` (Original-Fassung) |
| E | Elektroplanung (.epr) | nur Fork | bleibt; hängt im Dialog von A | `test_epr_import`, `tst_eprimportdialog` |
| F | Bauteil-Import, Makropakete, AASX, EDZ, Import-Zustimmung | `eplandxf`, `macropackage`, `edz`, `importconsent` (kleine Abweichungen) | Zeile für Zeile angleichen | `tst_eplanpartimport` (Original 1 319 gegen Fork 1 169 Zeilen) |
| G | Schrank | `sources/panel/*`, `tst_panellayout`, `tst_panel3d`, Beispiel `examples/cabinet_layout_3d` | Fork-Logik in die Klassen des Originals (`PanelBuilder`, `Panel3D`, `PanelCheck`) umziehen; Fork-Zusätze als weitere Funktionen; Korrektur `bebf4fd64` | 64 Original-Testfälle, `tst_panelreview`, `tst_enclosuresize`, Probes |
| H | Skript-API, Kommandozeile | `qetscriptapi`, `cli_export` | Fork ist Obermenge, aber das Original hat Schrank-Funktionen, die dem Fork fehlen (`addPanelSurface`, `placePanelTerminalStrip`, `panelCheck`, `panelWiring`) oder mit anderer Signatur (`addPanelGrid`, `placePanelDevices`, `exportPanel3D`) | Skripte fürs Original laufen im Fork; Original-Tests der Skript-API |
| I | MCP-Server | `misc/qet-mcp` (Fork +973 Zeilen) | Fork-Werkzeuge auf die Original-Fassung umsetzen | `test_qet_mcp` beider Seiten |
| J | README, Beispiele | Schrank-Abschnitt des Originals, 4 STEP-Beispiele | übernehmen, Menünamen an den Fork angleichen | – |
| K | Kleine Abweichungen (je unter 60 Zeilen) | 30 Dateien | einzeln prüfen | bestehende Tests |

Reihenfolge: A–F zuerst (Python-Teile lassen sich ohne Vollbuild prüfen),
dann G, H, I, J, K. Danach ein vollständiger Regressionslauf (alle Tests)
gegen die Ausgangsmessung vor dem Merge.

## Vollständige Liste (Zeilen: Original / Fork / abweichend / Stand nach dem Merge)

Erzeugt aus den Dateien, die die 18 Fork-PRs im Original geändert haben.
Siehe `phase0-divergence-files.txt`.
