# Elektroplanung-Projekt (.epr) – Import nach QET

Freeware „Elektroplanung“ (Version 6.1 `EP11`, 6.4 `EP16`). Format vollständig in
`tools/epr_import/FORMATBESCHREIBUNG_EPR.md`; Leser `epr.py`, Umsetzung `epr_nach_qet.py`.

## Aufruf

- QET: Datei > *Elektroplanung-Projekt importieren (.epr)…* (Hinweis bestätigen, Datei wählen).
- Kommandozeile: `python tools/epr_import/epr_nach_qet.py <projekt.epr> [ziel.qet] [--pdf] [--collection]
  [--datenbank=<Ordner mit Gruppen.tfi>]` (braucht `QET_BINARY`/`QET_EXE` und `qet_mcp.py`; Ziel ohne Angabe `<Ordner>/QET/<Name>.qet`).
- MCP: `qet_epr_import` (project, output, pdf, collection; `QET_ENABLE_SCRIPTING=1`).
- `python tools/epr_import/epr.py <projekt.epr>` zeigt Blätter und Kennzeichen ohne QET.

## Was der Import macht

| Elektroplanung | QET |
|---|---|
| Schaltplanblatt (BLT Art 3) | Folio; Name, Nummer, Anlage (=), Ort (+); Strompfade = Spalten |
| FUS Schriftfeld (Projekt oder Anlage) | Schriftfeldvorlage `Elektroplanung_<Prüfsumme>`: Flächen der Linien = Zellen, Makros = QET-Variablen bzw. Folio-Eigenschaften `epr_*` (ohne FUS: `Elektroplanung_Import`) |
| andere Blattarten (Deckblatt, Inhalt, Klemmenplan, Stückliste …) | nicht gezeichnet → QET-Auswertungen |
| VSY + SYM-Grafik | eingebettetes Bauteil je Symbol/Variante/Optionen/Lage; Anschlüsse mit Namen |
| Titel mit `%S %C %O %B %R %A %P` | Kennzeichen (label) |
| Kontakt mit OWR | Slave der Spule (Master), Zustand aus den gezeichneten Anschlussnamen (11/12 NC, 13/14 NO, 11/12/14 SW), sonst Symbolname |
| VBG/VBP | Leiter mit Ecken; Abzweig/Schienenabgang läuft auf der anderen Leitung bis zum Anschluss |
| OBJ 0 Klemme + KLM/KFO | Klemme (link_type terminal) in QET-Klemmleiste, Reihenfolge KFO |
| OBJ 1 Sammelschiene | Bauteil „Sammelschiene“ mit Anschluss am Anfang; gleiche SMS auf mehreren Blättern → Kette verknüpfter Folienverweise |
| BTL Artikel | designation/model/Artikelnummern; Hersteller (@16) und Ordner (@8) über Gruppen.tfi der Bibliothek |
| OBJ 2 Verweis (Gegenverweis @48) | verknüpfte Folio-Verweise; Text = Gerät-Anschluss am Gegenverweis |
| ZCN | Blattlinien, -texte, Tabellen, Bilder |

Maßstab 4 px/mm (docs/mm-scale.md). Ergebnisse prüfen mit `qet_plan_check`/`qet_layout_check`; offene Punkte
stehen in `<ziel>_offene_Fragen.txt`.

## Fallstricke (an echten Projekten gesehen)

- Kennungen von Sammelschienen zeigen manchmal auf gelöschte Schienen außerhalb des Papiers → sichtbare Schiene
  gleichen Namens nehmen.
- Abgänge enden bis 6 mm neben der Schiene → senkrecht verlängern.
- Anschluss mit Kreis (GRS @40 = 1) und Klemmen: Leitung endet 0,8 mm vor dem Punkt.
- Symbolmaßstab VSY @76 (z. B. 0,79) gilt auch für die Anschlusslagen.
- Klemmen ohne KFO-Eintrag (gelöschte Leiste) bleiben ohne Klemmleiste.
- Schriftgrößen der Anlage (ANL @184 ff.) haben keine Einheit in der Datei („Pixel“, Anleitung 2.1) → 96 dpi.
- QET zeichnet um jede Schriftfeldzelle einen Rahmen → Zellen = Flächen zwischen den FUS-Linien, nie Zusatzzellen.
- setConductorProperty lehnt Anschlüsse mit mehreren Leitern ab → Eigenschaften je Netz über einen Anschluss mit
  genau einem Leiter setzen.
