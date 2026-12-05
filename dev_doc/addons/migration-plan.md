# Migrationsplan: schlanker Kern, Funktionen als Add-ons

Stand 05.12.2026. **Freigegeben mit den Änderungen aus Abschnitt 0**
(Freigabe 05.12.2026, 11:44). Wo Abschnitt 0 und spätere Abschnitte sich
widersprechen, gilt Abschnitt 0.
Grundlage: Quellcode des Forks (`feature/addons`, 505ac0500) gegen das
aktuelle Original (`qelectrotech-source-mirror` master f9501660b,
05.12.2026). Alles läuft nur im Fork, kein PR ans Original.

## 0. Entscheidungen der Freigabe

- **Architektur:** Das IPC-Add-on-System wird um native, ausführbare
  Programme erweitert (C++/Qt). Sie laufen als **eigene Prozesse** und
  nutzen **dieselbe JSON-RPC-API** wie Python-Add-ons. In den QET-Prozess
  geladene DLL-Plugins (Variante B) sind **nicht** die Standardarchitektur.
  Dazu ein C++-SDK mit CMake-Vorlage, API-Client, Ereignissen,
  Transaktionen und UI-Schnittstellen. Vorhandener C++-Code wird
  weiterverwendet, nicht unnötig in Python neu geschrieben. Je Modul wird
  untersucht, welche Abhängigkeiten zum Kern tatsächlich bestehen und
  welche sich sauber entkoppeln lassen.
- **Bleibt im Kern:** PDF-Export, PDF-Navigation, PDF-Import und
  PDF-Schaltplanrekonstruktion; Simulation mit Animationen (darf ein
  separates Build-Modul sein, ist aber in jedem Release des Forks
  enthalten); Fluid-Datenmodell; Funktionsvorlagen; Netzwerk- und
  SPS-Adressen; Projekt- und Revisionsverwaltung; Stücklisten, Klemmen,
  Kabel; grundlegende Projektprüfungen; 2D/3D-Schaltschrank;
  Klimaberechnung; alle sinnvoll nutzbaren Grundfunktionen des Originals.
  Damit entfallen in 3.3 die Zeilen #10 (Klima) und #13
  (PDF-Rekonstruktion) als Plugins.
- **Phase 0:** Fork an das aktuelle Original angleichen: Konflikte lösen,
  Klemmenliste des Originals übernehmen, Schaltschrank des Originals
  übernehmen, **ohne** Fork-Funktionen zu verlieren; Fork-Verbesserungen
  erfassen und erhalten; nichts durch einfaches Überschreiben verlieren;
  vollständige Regressionstests.
- **Phasen danach:** 1 sprachunabhängiges Add-on-System und C++-SDK ·
  2 Herstellerportale, Kabelkataloge, externe Schnittstellen (Data Portal,
  TIA/CODESYS) · 3 Einkauf/ERP, Sicherheitsberechnung, spezialisierte
  Berechnungen · 4 Claude-Assistent, Konfigurator, spezialisierte Importer
  · 5 Aufräumen (Bibliotheken, Build, Doppeltes, Veraltetes).
- **Jede Migration:** Funktionsgleichheit nachweisen, Einstellungen
  übernehmen, Bedienung erhalten, fehlende Paritätstests zuerst, alter Code
  erst nach grünen Tests weg, eigene Plugin-Releases, Installation/Update/
  Rollback geprüft, Umstieg für Anwender automatisch. Der Fork bleibt
  vollständig nutzbar; Ziel ist Modularität, nicht weniger Funktionen.
- Alles nur im Fork, kein PR ans Original.

## 1. Ausgangslage (gemessen, nicht geschätzt)

| | Anzahl |
|---|---|
| Quelldateien nur im Fork (`sources/`) | 156 (≈ 53 000 Zeilen) |
| Original-Dateien, die der Fork ändert | 191 |
| Python-Werkzeuge nur oder stärker im Fork (`tools/`, `misc/`) | ≈ 90 000 Zeilen (inkl. Daten) |
| Skript-API: Funktionen im Original / im Fork | 187 / 243 (56 nur im Fork) |
| Kommandozeile: Optionen nur im Fork | 22 |
| Dateien, die beim Zusammenführen mit dem Original kollidieren | 30 |

**Wichtig:** Das Original hat in den letzten Tagen viel vom Fork übernommen
(in eigener, geprüfter Fassung): Schaltschrankaufbau mit 3D, Klimabilanz,
Kanalfüllung, Drahtliste (#2075/#2076/#2077/#2089), Bauteil-Import aus
EPLAN-Makros, AASX und Makropaketen (#2027/#2028), DWG-Lesen (#2026),
Import von EPLAN-.epdz, FluidSIM, WSCAD und sPlan, Projektsperre,
Skript-API mit Live-Kanal, MCP-Server, `qet-assistant.json`. Dazu hat das
Original eine Klemmenliste als Tabelle (#2067), die dem Fork **fehlt**.
Für diese Bereiche heißt die Aufgabe nicht „auslagern“, sondern **die
Fork-Fassung durch die Original-Fassung ersetzen** und nur echte Zusätze
behalten.

## 2. Entscheidung vorab nötig: wie C++-Code ein Add-on wird

Das heutige Add-on-System startet **Python-Programme in eigenen Prozessen**
(JSON-RPC). Fast alle auszulagernden Funktionen sind aber C++ und arbeiten
direkt auf den Objekten des Programms (`QETProject`, `Element`,
`Conductor`). „Bestehenden Code wiederverwenden“ geht daher nicht ohne
eine dieser Varianten:

| Variante | Was | Für | Gegen |
|---|---|---|---|
| **A** Python-Portierung | Funktion in Python neu, Daten nur über die API (wie beim Etikettendruck) | sicher getrennt, ein Paket für alle Systeme, Rechte greifen | Code wird neu geschrieben (Fehlerrisiko, Aufwand); nur mit Paritätstests vertretbar |
| **B** Native Add-ons (neu) | derselbe C++-Code als Qt-Plugin (`.dll`/`.so`/`.dylib`), im Programm geladen; Manifest, Registry, Installer wie heute, `"runtime": "native"` | Code bleibt fast unverändert, gleiche Geschwindigkeit, gleiche Bedienung | muss je QET-Version, Qt-Version und System gebaut werden (CI baut mit); ein Absturz trifft das Programm; Rechte schützen nicht (läuft im Prozess) |
| **C** Optionales Build-Modul | bleibt im Quellcode, per CMake-Schalter weglassbar | kein Umbau | nicht unabhängig installierbar – nur für Ausnahmen |

**Vorschlag:** B für die großen, eng verzahnten C++-Funktionen, A für alles,
was schon Python ist oder klein ist, C nur für die Simulation (Abschnitt 5).
Für B braucht das Add-on-System: Laden per `QPluginLoader`, eine stabile
C++-Schnittstelle je QET-Version (`QetAddonInterface`: Menüs, Docks,
Prüfregeln, Bauteilquellen, Exportformate, Einstellungsseiten), Prüfung
der Build-Kennung (QET-Version + Qt + Compiler) vor dem Laden und
CI-Jobs, die jedes native Add-on für Windows, Linux und macOS bauen.

## 3. Migrationsmatrix

Klassen: **K** Kern · **P** Plugin · **H** Hybrid · **O** bereits im Original.
Aufwand: Schätzung nach Codeumfang (S < 1 000 Zeilen, M < 3 000, L < 8 000,
XL darüber).

### 3.1 Grundfunktionen (bleiben fest im Programm)

| Funktion | Code im Fork | Original? | Klasse | Was zu tun ist |
|---|---|---|---|---|
| Schaltplaneditor, Symbole, Projekte | viele Korrekturen in 191 Original-Dateien | ja | O + K | bleibt; Fork-Korrekturen gegen die 30 Konflikte prüfen und später einzeln angleichen |
| PDF-Export und PDF-Navigation (Dreifachsprung, Sprungmarkierung, Verweise als Links) | `pdf_links.cpp` (+515), Tests `tst_pdfjumpmark`, `tst_pdflinkorder` | Export ja, Navigation nein | K | bleibt (PDF-PR ans Original weiter zurückgestellt) |
| Stücklisten inkl. Leiter mit Länge/Artikel | `conductorproperties`, BOM-Erweiterung, `tst_conductorpurchasefields`, `tst_groupedbom` | BOM ja | K | bleibt |
| Fluid-Stückliste, Fluiddaten an Symbolen, Fluid-Prüfung, Reiter „Fluidtechnik“ | `fluid/` (1 277), `ui/fluid*`, 4 Tests | nein | K | bleibt (Datenmodell, das Stücklisten, Prüfung und Simulation brauchen) |
| Klemmenverwaltung inkl. „Klemmenleiste zeichnen“, Klemmenkatalog | `TerminalStrip/` +3 091 | Klemmenleisten ja | K | bleibt; **Klemmenliste des Originals (#2067) nachziehen** |
| Revisionen (abschließen, Wolken, vergleichen) | `revision/` 1 724, `tst_revisionlist` | nur Revisionsliste | K | bleibt |
| Projektprüfung: Prüfpanel, Ein-Klick-Korrekturen, Grundregeln | `projectcheck`, `checkfixes` | Grundprüfung ja | K | bleibt; wird Andockstelle für Prüfregeln aus Plugins (3.3) |
| Schaltschrankeditor | `panel/` (Fork-Fassung) | ja, seit gestern | O + H | auf die Original-Fassung umstellen (`panelbuilder`, `panel3d`, `panelcheck` des Originals übernehmen); Fork-Zusätze siehe 3.3 |
| Funktionsvorlagen (Makros mit Wertesätzen) | `functiontemplates/` ohne Konfigurator ≈ 3 400 | nein | K | bleibt (braucht auch der Makropaket-Import für SPS-Karten) |
| SPS-Grundlagen: Adressformate je Station, Kanaltabelle | `plc/plcaddressing` 541 | Kanaltabelle ja | K | bleibt |
| Drahtnummern nach Muster, Stern- und Paarquerverweis | `autoNum/wirenumberpattern`, `undocommand/*`, `tst_starandpairxref` | nein | K | bleibt |
| Netzwerkadressen (IP, PROFINET-Namen) | `network/` 701 | nein | K | bleibt (klein, gehört zu den Gerätedaten); kann später Plugin werden |
| Schriftfeld-Variablen, Wasserzeichen, Projektsperre, Konfliktkopien | diverse | Sperre ja | O + K | bleibt |
| Skript-API, Live-Kanal, `qet-assistant.json` | `scripting/` | ja | O | bleibt; Fork-Funktionen der API wandern mit ihren Plugins (3.3) |
| Add-on-System (Manager, Registry, Installer) | `addons/` 5 959 | nein | K | bleibt; wird für Variante B erweitert |
| Import EPLAN .epdz, FluidSIM, WSCAD, sPlan, Bauteil-Import, DWG | `import/*`, `tools/*` | ja | O | Original-Fassung behalten, Fork-Abweichungen angleichen |
| MCP-Server | `misc/qet-mcp` (+1 764) | ja | O | Fork-Zusätze per Upstream-Fassung angleichen; Werkzeuge der ausgelagerten Funktionen wandern in deren Plugins |

### 3.2 Simulation

Siehe Abschnitt 5. **Vorschlag: K als optionales Build-Modul (Variante C),
nicht auslagern.**

### 3.3 Auszulagernde Funktionen

| # | Funktion | Code heute (Zeilen) | Tests heute | Einstieg heute | Einstellungen | Klasse | Weg | API / Kern-Andockstelle nötig | Aufwand |
|---|---|---|---|---|---|---|---|---|---|
| 1 | **Claude-Assistent** | `assistant/` 2 089 + `misc/qet-assistent/bruecke.py` 1 388 | `tst_aiassistantsetup`, `tst_claudebutton` (Probe), `test_bruecke.py` | Knopf „Claude“ in der Hauptleiste, Dock | `assistant/*`; Build-Schalter `QET_CLAUDE_KONTO` | H | A (Brücke ist schon Python; Dock neu in PySide6 oder als Add-on-Dock) | Kern behält Live-Kanal + `qet-assistant.json` (Original); neu: Werkzeugleisten-Knopf (vorhanden), Dock mit eigenem Inhalt (vorhanden: `ui.dock`, für Chat zu schmal → Add-on-eigenes Fenster) | M |
| 2 | **Herstellerportale** (Siemens, Rittal, 3Dfindit, SEW, WAGO, Keyence, Beckhoff, RS) | `import/portals/` 2 019 + `tools/herstellerportale` | keine eigenen Qt-Tests | „Herstellerportale…“, `--fetch-parts`, `--portal-*`, `fetchPart(s)`, `portal*` | `eplanimport/*`, Zugangsdaten im System-Schlüsselbund (Windows Credential Manager, macOS Keychain) | P | B (oder A mit `keyring`) | Bauteilquelle für den Import (neu: „part provider“), Schlüsselbund lesen (Plugin selbst), `files.write`, `network` | M |
| 3 | **EPLAN Data Portal** | `import/eplandxf/dataportal*` 1 355 | `tst_dataportalclient` | Teile-Import „Aus dem EPLAN Data Portal…“, Schrank „Data Portal…“, `importPartFromDataPortal` | `eplanimport/*`, Token | H | B | dieselbe Bauteilquelle wie #2; Kern-Import (`eplanpartimporter`, Original) bleibt; genutzt auch von Einkauf (#7), Schrank-Artikeldialog, Klemmenartikeln → diese fragen künftig die Bauteilquelle statt die Klasse direkt | M |
| 4 | **Hersteller-Kabelkataloge** | Lesen in `cabletypelist.cpp` (+139), `cableoverviewdialog` 246, `tools/kabelkatalog` 152 | `tst_cabletypelist` | Kabelliste „Typ wählen…“ | Ordner `cable-catalogs` | H | Lesen der CSV-Kataloge bleibt im Kern (allgemein, klein); Kataloge + Generator als Daten-Plugin (A) | Plugin legt CSVs in den Katalogordner (`files.write`) | S |
| 5 | **TIA-Portal-Schnittstelle** (Variablentabelle xlsx/SimaticML, Vergleich, Übernahme; KOP/FUP → ST) | `plc/tiaplctags` 1 025, `plc/simaticml` 470, `ui/tiatagsdialog` | über CLI-Tests (keine Qt-Unit-Tests gefunden) | „PLC tags and TIA Portal…“, `--export-tia-tags`, `--compare-tia-tags`, `--simaticml-to-st`, 4 Skriptfunktionen | `tia_tags/*` | P | B | `plcIOs`/`setPlcIO` (vorhanden), ein Rückgängig-Schritt (vorhanden), ST an die Simulation: Datei, die „PLC program…“ lädt (keine neue API) | M |
| 6 | **CODESYS-Schnittstelle** (GVL, PLCopen XML) | im selben Code wie #5 | wie #5 | dasselbe Fenster | wie #5 | P | mit #5 ein Plugin „SPS-Austausch“ | wie #5 | – |
| 7 | **Einkauf und ERP** (Einkaufsliste xlsx/CSV, ERP-CSV, Preisliste, Handelsdaten) | `purchase/` 1 751 | keine eigenen Qt-Tests | „Export purchase list…“, `--export-purchase`, `--fetch-commercial`, 4 Skriptfunktionen | `purchase/*`, Datei `einkauf/preisliste.csv`, Cache | P | B (oder A, Daten reichen über `query`) | `query` (vorhanden), Artikeldaten über Bauteilquelle (#3); Leiterfelder bleiben Kern | M |
| 8 | **Sicherheitsberechnung** ISO 13849 | `safety/` 379 (+ MIT-Lizenz KoperCad) | keine | nur Skript `safetyFunction` | keine | P | A (reine Rechnung, gut portierbar) | keine neue; Paritätstest gegen die C++-Fassung | S |
| 9 | **Erweiterte elektrotechnische Berechnungen** (In ≤ Iz, Spannungsfall, Ik, Zs, FI-Kette, Steuerstromkreis-Logik) | `plancheck/` 3 192, `tools/plancheck` | `tools/plancheck/pruefen_logik.py`, `tst_projectcheck` (Rahmen) | Teil von „Projekt prüfen“, `--check-project` | keine | H | B | **neu: Prüfregeln aus Add-ons ins Prüfpanel** (Befund mit Schwere, Blatt, Element, Meldungsnummer, Korrektur) | L |
| 10 | **Klimaberechnung** | `panel/panelclimate` (Fork-Fassung) | im Schrank-Test | „Climate calculation…“ | – | **O** | – | Original-Fassung (#2076) übernehmen, Fork-Abweichungen (+287/−256) verwerfen oder einzeln begründen | S |
| 11 | **Spezialisierte CAD-Konvertierung** | E3D lesen `panel/panele3d`, STEP-Import-Add-on (schon Plugin), `tools/dwg`, `tools/symbole` (PDF→Symbol, Nachzeichnen) | `test_fluid_nachruesten.py` | Schrank, Skripte | – | H | DWG-Lesen bleibt (Original); E3D + Symbolwerkzeuge → Plugin „CAD-Werkzeuge“ (A, Werkzeuge sind Python; E3D B) | Modell-/Netzaustausch (vorhanden: `cad.*`) | M |
| 12 | **Elektroplanung-Import (.epr)** | `tools/epr_import` 3 675, Menüeintrag + Dialogzeilen | `test_epr_import.py`, `tst_eprimportdialog` | „Import Elektroplanung project (.epr)…“ | Zustimmung zum Import | P | A (ist schon Python) | „Datei > Importieren mit Add-on“ (vorhanden), `project.write`/neues Projekt öffnen (prüfen) | S |
| 13 | **PDF-Schaltplanrekonstruktion** | `tools/pdf_import` 289, `tools/symbole/pdf_blatt.py`, `pdf_symbol.py` | keine automatischen | nur Kommandozeile | – | P | A (nur Paketieren + Menü) | Import-Andockstelle (vorhanden) | S |
| 14 | **Produktkonfigurator** (Plan aus Tabelle/Produktnummer, Regeln) | `functiontemplates/configgenerator*` ≈ 1 900, `tools/konfigurator` | `test_konfigurator.py` | „Generate plan from configuration…“, `--generate-from-config`, `--check-product-rules`, `--decode-product` | `configurator/*` | P | B (nutzt Funktionsvorlagen im Kern) | `insertTemplate`, `templateInfo` (in der Skript-API, in die Add-on-API aufnehmen), Revisions-Snapshot (`closeRevision`) | M |
| 15 | **Firmenspezifische Softwareverteilung** (SharePoint/OneDrive, Update-Prüfung, Fehlermeldung, Firmenteile) | `distribution/` 388 + `tools/verteilung` | keine | Start-Prüfung, Hilfe „Report a bug…“ | `distribution/*` | H | A | Kern behält Firmensammlung (Original); Update-Prüfung als Service-Add-on (startet mit dem Programm, gibt es schon; ein eigenes Startereignis gibt es nicht); neu: Hilfe-Menü als Andockstelle | S |
| 16 | Etikettendruck | – | – | – | – | P | **erledigt** (2.0.0, 90/90 bytegleich) | – | – |
| 17 | Elektroplanung-unabhängige Fork-Zusätze im Schrank: Gehäusesuche nach Maß, Artikel zuordnen mit Data-Portal-Zeichnung, EPLAN-Pro-Panel-Layout lesen | `panel/enclosuresize`, `articledialog`, `panelimport`, `eplanproject` 2 620 | `tst_enclosuresize`, `tst_panelreview` | Schrank-Menü | – | H | Gehäusesuche bleibt Kern; Data-Portal-Teile zu #3; EPLAN-Layout-Import zu einem Plugin „EPLAN-Austausch“ mit .zw1 | über #3 | M |
| 18 | EPLAN-Projekt .zw1 (Menüeintrag) | Menü + `tools/eplan_import/eplan_zw1` (Werkzeug liegt auch im Original) | `tst_eplanprojectimport` | „Import EPLAN project (.zw1)…“ | – | P | A | Import-Andockstelle | S |

### 3.4 Was im Kern bei jeder Auslagerung entfällt

| Plugin | Entfällt im Kern |
|---|---|
| Claude-Assistent | `sources/assistant/`, Schalter `QET_CLAUDE_KONTO`, Installation von `bruecke.py` |
| Herstellerportale | `sources/import/portals/`, Abhängigkeiten `wincred`/`-framework Security`/`CoreFoundation`, 5 CLI-Optionen, 5 Skriptfunktionen |
| Data Portal | `dataportalclient/dialog`, direkte Aufrufe in 7 Kern-Dateien |
| TIA/CODESYS | `plc/tiaplctags`, `plc/simaticml`, `ui/tiatagsdialog`, 3 CLI-Optionen, 4 Skriptfunktionen |
| Einkauf | `sources/purchase/`, 2 CLI-Optionen, 4 Skriptfunktionen |
| Sicherheit | `sources/safety/` |
| El. Berechnungen | `sources/plancheck/` (Regeln), `tools/plancheck` |
| Konfigurator | `configgenerator*`, 3 CLI-Optionen |
| Verteilung | `sources/distribution/`, Einträge in `main.cpp`, `qetmainwindow.cpp` |
| Elektroplanung, PDF, CAD-Werkzeuge | Menüeinträge, Installation von `tools/epr_import` usw. |

## 4. Ablauf je Plugin (Pflicht, in dieser Reihenfolge)

1. Funktionsumfang festhalten: Menüeinträge, CLI, Skriptfunktionen,
   Einstellungen, Dateien, Tests (Tabelle 3.3 ist der Anfang).
2. **Goldene Dateien** mit dem heutigen Programm erzeugen (wie beim
   Etikettendruck: echte Beispielprojekte, Bytevergleich oder definierter
   Strukturvergleich).
3. Fehlende API ergänzen (mit Test, API-Version, Rechtetabelle).
4. Plugin bauen, bestehenden Code übernehmen (B) bzw. portieren (A).
5. Einstellungen übernehmen: einmalig aus der INI-Datei/Registry und aus
   dem Schlüsselbund, wie beim Etikettendruck.
6. Menüs an derselben Stelle mit demselben Text; gleiche Kommandozeile
   über das Plugin.
7. Paritätstest grün auf Linux und Windows (CI).
8. Erst dann den Kern-Code entfernen, im selben Commit Build-Dateien,
   Bibliotheken, Übersetzungen, Doku.
9. Plugin reproduzierbar paketieren, in die Registry aufnehmen.
10. Geführte Installation (Abschnitt 6) prüfen.

Keine Phase, in der Kern und Plugin dieselbe Funktion dauerhaft parallel
pflegen: zwischen Schritt 4 und 8 nur auf einem Zweig.

## 5. Simulation – gesondert untersucht

| | Befund |
|---|---|
| Umfang | `sources/simulation/` 12 627 Zeilen C++ (Modell 4 339, Referenz 3 555, GRAFCET, ST-Interpreter, Analogkreis, Dock, Überlagerung), `tools/simulation` (Referenzläufe, Formeln) |
| Kopplung | nur 2 Kern-Dateien binden sie ein (`qetdiagrameditor.cpp`, `cli_export.cpp`); sie zeichnet aber live in die Szene (Leitungen färben, Kolben bewegen, Bedienen per Klick) |
| Tests | `--simulate-reference` (analytisch, OpenModelica, Projekte Ende-zu-Ende), `tst_fluidsimimport*`, Skill `qet-simulation` |
| Original | keine Simulation |

Bewertung der Varianten:

- **A (Python, eigener Prozess):** jeder Zeitschritt müsste Zustände über
  JSON-RPC in die Szene schicken; die Live-Darstellung mit bewegten Symbolen
  würde langsamer und ruckeliger, die Engine müsste neu geschrieben werden.
  **Abgelehnt** (Leistung, Stabilität, Bedienung).
- **B (native Add-on):** technisch möglich, aber die Simulation greift auf
  viele innere Klassen zu (Szene, Symbole, Leiter); die stabile
  Schnittstelle dafür wäre groß und bei jedem Kern-Release neu zu bauen.
  Nutzen gering.
- **C (optionales Build-Modul):** bleibt im Kern, CMake-Schalter
  `QET_WITH_SIMULATION` (Standard an); Kern ohne Simulation baut weiter.
  **Vorschlag.**

Daneben: TIA-KOP/FUP → ST wandert mit #5 ins Plugin (liefert eine
`.st`-Datei), die Referenzdaten bleiben als Testdaten im Repo.

## 6. Bestehende Anwender

- Beim ersten Start nach dem Umbau prüft der Kern, welche ausgelagerten
  Funktionen benutzt wurden (vorhandene Einstellungsgruppen wie
  `purchase/`, `tia_tags/`, `assistant/`, Portal-Zugangsdaten,
  Preisliste), und bietet genau diese Plugins zur Installation an (ein
  Dialog, Liste mit Häkchen, „Später“). Ohne Internet: aus den Paketen,
  die das Windows-Paket mitbringt (Ordner `addons-offline`).
- Projekte bleiben unverändert lesbar: alle Daten liegen in
  Elementinformationen, die der Kern ohnehin speichert.
- Kommandozeile: entfallene Optionen geben einen Hinweis auf das Plugin
  und dessen Befehl aus (Exit-Code 2), statt „unbekannte Option“.
- Firmenverteilung: die Plugins können über die Firmen-Registry
  (SharePoint-Ordner als lokale Quelle, geht schon) vorinstalliert werden.

## 7. Reihenfolge (Vorschlag)

| Phase | Inhalt | Warum zuerst |
|---|---|---|
| 0 | Original angleichen: Schaltschrank/Klima auf Upstream-Fassung, Klemmenliste #2067 übernehmen, 30 Konflikte lösen | sonst wird gegen eine veraltete Basis ausgelagert |
| 1 | Variante B ins Add-on-System (native Plugins, Build-Kennung, CI-Bau) + Andockstellen „Bauteilquelle“ und „Prüfregeln“ | Voraussetzung für die meisten Plugins |
| 2 | Kleine, reine Python-Fälle: Elektroplanung, PDF-Rekonstruktion, .zw1, Sicherheit, Kabelkataloge, Verteilung | wenig Risiko, testet die geführte Installation |
| 3 | Herstellerportale + Data Portal (eine Bauteilquelle), dann Einkauf | Einkauf hängt am Data Portal |
| 4 | TIA/CODESYS, Konfigurator | |
| 5 | El. Berechnungen (Prüfregeln), Claude-Assistent, CAD-Werkzeuge | brauchen die größten neuen Andockstellen |
| 6 | Aufräumen: CMake, Bibliotheken, Übersetzungen, Doku; Registry veröffentlichen (nach Freigabe) | |

## 8. Nicht sicher / offen

- Für #5, #7 und #15 habe ich keine eigenen Qt-Unit-Tests gefunden; die
  Paritätstests müssen dort erst gebaut werden (Schritt 2).
- Ob `ui.dock` für den Claude-Chat reicht, ist nicht geprüft; vermutlich
  braucht der Assistent ein eigenes Fenster.
- Ob die Python-Bibliothek `keyring` die vorhandenen Portal-Zugangsdaten
  unter denselben Namen liest, ist nicht geprüft (für Variante A bei #2).
- Variante B ist nicht gebaut; Aufwand und Stabilität sind Schätzung.
- Aufwandsklassen sind aus Zeilenzahlen geschätzt, nicht gemessen.

## 9. Zur Freigabe

1. Variante B (native Add-ons) einführen – ja/nein?
2. Simulation als Build-Modul im Kern (C) statt Plugin – ja/nein?
3. Klassifizierung K für Funktionsvorlagen, Netzwerkadressen,
   Fluid-Datenmodell – einverstanden?
4. Phase 0 (Angleichen an das Original) vor allem anderen – ja/nein?
5. Reihenfolge der Phasen 2–5 – so oder anders?
