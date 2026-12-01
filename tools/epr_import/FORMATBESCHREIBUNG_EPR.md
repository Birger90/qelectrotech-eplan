# Projektdateien von „Elektroplanung“ (.epr)

„Elektroplanung“ ist ein deutsches Freeware-Programm für Stromlaufpläne. Ein Projekt liegt in einer Datei `.epr`
(Sicherung `.bak`, gleiches Format). Diese Beschreibung ist die Grundlage von `epr.py` (Leser) und
`epr_nach_qet.py` (Import nach QElectroTech).

## Herkunft

- **Eigene Analyse** an zwei Projekten, die mit Elektroplanung 6.1.6 gespeichert sind (Kennung `EP11`). Die
  Ergebnisse wurden im Programm selbst geprüft (Projekt geöffnet, nicht gespeichert): Blattreihenfolge,
  Kennzeichen, Anschlussnamen, Klemmen, Sammelschienen, Verweise und Verbindungen zweier Blätter stimmten überein.
- **OpenECraft** (github.com/nilres/OpenECraft, Dokument „epr-format“ und `crates/openecraft-core/src/epr`,
  MIT/Apache-2.0): eine Clean-Room-Beschreibung, gewonnen aus Dateivergleichen an Version 6.4.2 (Kennung `EP16`).
  Daraus stammen vor allem die Variantenregel der Symbolgrafik, die Bedeutung von Lage/Spiegelung am Symbol, die
  Enden-Arten der Verbindungen, die Blattarten und die mehrteiligen Blöcke. Jedes Feld, das der Import benutzt,
  wurde an den `EP11`-Dateien nachgeprüft; wo sich die Versionen unterscheiden, steht es unten.

Es wurde kein Programmcode von Elektroplanung untersucht.

## Container

```
Datei = Kennung(4) Block
Block = 0x99 TAG(3) LEN(u16) ~LEN(u16) NUTZDATEN[LEN] PRÜFSUMME(u32) Block* 0x99 "END"
```

- Kennung `EP11` (6.1.x) oder `EP16` (6.4.x). Little Endian.
- `~LEN` ist das bitweise Komplement der Länge (Selbstprüfung).
- Prüfsumme = Summe der Nutzbytes als vorzeichenbehaftete Bytes, auf 32 Bit abgeschnitten.
- Kinder folgen nach der Prüfsumme; `END` schließt den Block und hat keine Länge.
- Nutzdaten über 65 534 Byte (Bilder) werden geteilt: Längenfeld `0xFFFF`, vor den Nutzdaten 1 Byte Teilnummer
  (ab 1), 1 Byte Teilanzahl, 2 Byte Länge des letzten Teils; die weiteren Teile folgen direkt als Blöcke mit
  demselben Tag, der letzte mit seiner echten Länge; ein gemeinsames `END` (nach OpenECraft, an keiner echten
  Datei geprüft, die Testprojekte enthalten keine Bilder).
- Datensätze haben feste Länge je Tag; Texte sind cp1252, nullterminiert, hinter der Null steht Speichermüll.
  Längere Texte stehen in eigenen Kindblöcken (`TIT`, `WRT`, `FKT`, `STR`, `STL`).
- Objektkennungen sind 8 Byte (`TDateTime` = Erstellzeitpunkt). Blattkennungen sind nur innerhalb ihrer Anlage
  eindeutig.
- Koordinaten in 1/10 mm, x nach rechts, y nach unten, Ursprung oben links auf dem Papier.

## Baum

```
PRJ Projekt                      TIT Eigentümer, WRT Kunde, STR Projektschrift
├─ LTG Leitungsart               POT Potential        SIT Stift (ab Nr. 4; 0–3 eingebaut)
├─ FUS Schriftfeld ─ GRS, STR    BTL Bauteil (Artikel)
├─ SYM Symboldefinition ─ GRD ─ GRS Zeichensätze, STR Texte, SEI Varianten, OPT ─ STR, ALT ─ STR
├─ ANL Anlage
│  ├─ KLM Klemmleiste ─ KFO Klemme      SMS Sammelschiene ─ TIT Kürzel
│  └─ BLT Blatt
│     ├─ VSY platziertes Symbol ─ TIT, WRT, FKT, SPA ─ STR, IDL, OWR
│     ├─ OBJ Klemme / Sammelschiene / Verweis / Kontaktspiegel ─ TIT, STB
│     ├─ VBG Verbindung ─ VBP Punkt, BZD Beschriftung ─ STR
│     ├─ ZCN Zeichnung ─ STR (EP11) bzw. STL (EP16)
│     └─ PFB Pfadbeschreibung ─ STR
├─ BLD Bild ─ JPG
└─ ERS Platzhaltergruppe
```

## Sätze

| Tag | Länge | Felder (Offset) |
|---|---|---|
| PRJ | 152 | Name @0 (100), erstellt @120, geändert @136 (TDateTime) |
| LTG | 44 | Name @0 (20), Querschnitt 1/100 mm² @20, Farbe 0x00BBGGRR @24, Adern @28, Nummer @36, Strichart @40 (0 voll, 1 Strich, 2 Strich-Punkt, 3 Punkt) |
| POT | 40 | Name @0, Nummer @32 |
| SIT | 40 | Name @0 (20), Breite 1/10 mm @20, Farbe @24, Strichart @28, Nummer @32 |
| BTL | 232 | Kennung @0, Bauteilordner @8 und Hersteller @16 (Int64, Nummern der Bibliothek `Gruppen.tfi`, Art 1 bzw. 2), Abmessungen @32 (3 × i32), Name @44, Typ @84, Artikelnummer @124, interne Nummer @164 (je 40), Symbol @208, EP11: geändert @224 (TDateTime; OpenECraft nennt für EP16 dort die Gruppe) |
| SYM | 116 | Name @0 (40), Titelvorlage @40 (40), Kennung @80, Gruppe @88 |
| GRD | 8 | Breite, Höhe |
| ANL | 204 | Name @0 (55), Kurzform @55 (11), erstellt von @66 (50), Zeichnungsnummer @116 (20), Kennung @136, Papier @152/@156 (Hochformat 2100 × 2970), Ränder @160–@172 (Hochformat oben, unten, links, rechts; Querformat 90° im Uhrzeigersinn gedreht, Anleitung 2.1), Strompfade @176, Höhe der Pfadleiste @180, Schrift Titel/Wert/Verbindung @184/@188/@192 („Pixel“), Pfade ab 0 @196, Schrift Pfadnummern @200 |
| BLT | EP11 132, EP16 140 | Name @0 (51), Ort @51 (21), Kennung @72, Anlage @80, Art @88 (Byte: 0 Deckblatt, 1 Inhaltsverzeichnis, 2 Querverweise, 3 Schaltplan, 4 Klemmenplan, 5 Sicherungsübersicht, 6 Stückliste), Unterindex @92 (Byte), Blattnummer @93 (u16), Höhe der Zeichenfläche @96, Strompfade @100 (−1 = wie Anlage), EP11: erstellt @104, geändert @112 (TDateTime, ganze Tage; 0 = nie; @104 ist bei allen Blättern der Testdateien der Tag der Blattkennung) |
| KLM | EP11 88, EP16 80 | EP11: Name @0 (40), Kennzeichen @40 (24), Nummer @64. EP16: Nummer @52, Kennzeichen im `TIT` |
| KFO | 20 | Objektkennung der Klemme @0, Blatt @8, Index @16 |
| SMS | 76 | Name @0 (32), Kennung @32, Potentialnummer @44; `TIT` = Kürzel. Eine Schiene gibt es einmal je Anlage; jedes Blatt hat eigene Abschnitte (OBJ Art 1) mit dieser Kennung (Anleitung 7.1) |
| FUS | 16 | Höhe in 1/10 mm @0; `GRS` Zeichensätze in 0 … 10 000 über Breite und Höhe, `STR` Texte. Im Projekt und optional je Anlage (Anleitung 9.1) |
| VSY | 160 | Name beim Platzieren @0 (40, kann veraltet sein – maßgeblich ist die Definition @104); Titellage @40/@44, Ausrichtung @50, aufrecht @51; Wertlage @52/@56, Ausrichtung @62, aufrecht @63; Lage @64/@68; @72 Bits 0–2 Drehung im Uhrzeigersinn (0, 1 = 90°, 2 = 180°, 4 = 270°), Bit 3 oben/unten gespiegelt, Bit 4 links/rechts gespiegelt (erst drehen, dann spiegeln); Maßstab @76 (f32); ohne Querverweis @80; Alternativtextsatz @84; Variante @88; Optionen @92 (Bits); Kennung @96; Symboldefinition @104; EP11: Bauteil @112 (EP16: `IDL`); Zähler für `%C` @152 (255 = keiner) |
| OWR | 24 | Hauptsymbol, dessen Blatt, dessen Anlage (Kontakt → Spule) |
| OBJ | 64 | Kennung @0, Textlage @8/@12 (relativ), Textausrichtung @18, Art @20, Lage @24/@28; Art 0 Klemme: Leistennummer @32, Klemmennummer @36; Art 1 Sammelschiene: SMS @32, Länge nach rechts @40; Art 2 Verweis: Zielanlage @32, Zielblatt @40, Gegenverweis @48 (EP11, am Programm bestätigt), Pfeilrichtung @56 (1/10 Grad); Art 5 Kontaktspiegel |
| VBG | 60 | Ende 1: Art @0, Kennung @8, Anschluss @16; Ende 2: Art @20, Kennung @24, Anschluss @32; Kennung @40; Leitungsart @52; Pfeile @56; Brücke @57. Art: 0 frei, 1 Symbolanschluss, 2 Sammelschiene, 3 andere Leitung (Abzweig, Anschluss −1), 5 Klemme, 6 Verweis |
| VBP | 8 | x, y |
| BZD | 44 | Lage @12/@16, senkrecht @11; Text im `STR` |

### Zeichensätze (GRS in Symbolen und Schriftfeld, ZCN auf Blättern; 80 Byte)

| Offset | Inhalt |
|---|---|
| 0–28 | vier Punkte (x, y) |
| 40 | gefüllt (Byte); bei Anschlüssen 1 = Anschluss mit Kreis (die Leitung endet 0,8 mm vor dem Punkt, an den Testdateien nachgemessen) |
| 52, 56 | Versatz je Variante |
| 60 | Typ (Byte) |
| 64 | Stift |
| 68 | Variante (u16); @70 Modus 0 nur diese, 1 ab dieser, 2 bis zu dieser |
| 72, 76 | Optionszustände, Komplement der Optionsmaske |

Ein Satz wird in Variante *v* mit Optionen *o* gezeichnet, wenn die Variante passt und `o & Maske == Zustände & Maske`,
und dabei um *v* × Versatz verschoben (OpenECraft; an allen Anschlüssen der Testdateien nachgeprüft).

| Typ | Inhalt |
|---|---|
| 1 | Linie Punkt 1 – Punkt 2 |
| 2 | Bézierkurve (Start, zwei Stützpunkte, Ende) |
| 3 | Viereck durch die vier Punkte |
| 4 | Dreieck durch die ersten drei Punkte |
| 5 | Ellipse im Rechteck Punkt 1 – Punkt 2 |
| 6 | Text im Rechteck: Ausrichtung @16 (0 links, 1 Mitte, 2 rechts), Winkel @20 (1/10 Grad), Textnummer im `STR` @28 (1-basiert), Drehen @32 (0 immer waagerecht, 1 aufrecht, 2 dreht mit), Zeilen @36. EP11: auch Blatttext (Text im `STR` des ZCN) |
| 7 | Anschluss an Punkt 1, Punkt 2 = inneres Ende des Anschlussstrichs; Nummer @16 (= Anschluss in VBG), Namensnummer im `STR` @20 |
| 8 | Bezugspunkt |
| 9, 10 | Vorgabelage von Kennzeichen bzw. Wert (Punkt 1 = Textmitte; die Lage im VSY liegt bei allen Testsymbolen 1,5 mm darüber) |
| 11 | EP16: Blatttext mit `STL` (Größe pt @16, Winkel Grad @20, Ausrichtung @24 …) |
| 12 | Bild (Nummer des BLD @16) |
| 13 | Tabelle (Spalten @16, Zeilen @20, Zellen im `STR`) |

## Texte und Kennzeichen

- Titelmakros (Anleitung 11.2): `%S` Seitenzahl, `%C` Zähler (VSY @152), `%O` Eigentümer (Klemmleiste),
  `%B` nächstes Zeichen nur, wenn davor etwas steht, `%R` Rackposition (leer: das Zeichen dahinter entfällt,
  am Programm geprüft), `%A` Anlage, `%P` Ort des Blatts.
- Klemmen: Titel `%O%B.%C` mit der Leiste aus `KFO` → `X1.3`.
- Kontakte mit `OWR` tragen das Kennzeichen ihres Hauptsymbols.
- Verweise zeigt das Programm mit dem, was am Gegenverweis angeschlossen ist (`1A9-5`; ohne Anschlussnamen nur
  das Gerät).
- In Symboltexten und Anschlussnamen: `%("Option";a;b)` → `a`, wenn die Option gesetzt ist, sonst `b`;
  `%<Name>` → Parameter des Symbols (SPA). Alternativtextsätze (ALT: Textnummer, Satz) ersetzen Texte.

## Verbindungen

- Leitungen verbinden über Kennungen, nicht über Lagen. Liegt ein Ende auf einem Anschluss mit Kreis oder einer
  Klemme, steht der Endpunkt auf dem Kreis (0,8 mm).
- Kennungen von Sammelschienen und Leitungen können auf gelöschte Objekte zeigen (in einem Testprojekt liegen
  alte Schienen außerhalb des Papiers); das Ende liegt dann auf der sichtbaren Schiene bzw. Leitung.
- Ein Ende auf einer Sammelschiene liegt nicht immer genau auf ihr (bis 6 mm daneben); das Programm verbindet über
  die Kennung.

## Schriftfeld (FUS)

- Linien (Typ 1) und Texte (Typ 6) in 0 … 10 000 über die Breite des Blattrahmens und die Höhe des Felds; das Feld
  liegt unten im Rahmen (OpenECraft, Anleitung 9.2 „Prozentangaben“). Ein Text füllt sein Rechteck, mehrzeilige
  Texte (@36 Zeilen) teilen es. Typ 12 = Platz des Logos (Bild mit dem Namen „Logo“).
- Textmakros (Anleitung 11.2): `%Projekt`, `%Name`, `%Seite`, `%Anlage`, `%Ort`, `%Von`, `%ZNR`, `%Datum` (heute),
  `%Erstellt`/`%Geändert` (des Blatts: BLT @104/@112), `%Anzahl`, `%Max`, `%Prev`, `%Next` (Blätter der Anlage),
  `%Owner`, `%Kunde` (PRJ `TIT`/`WRT`), `%Status`.
- Der Import baut daraus eine QET-Schriftfeldvorlage: jede Fläche zwischen den Linien wird eine Zelle (QET zeichnet
  um jede Zelle einen Rahmen), „Beschriftung:“ links neben einem Makro wird Feldbeschriftung.

## Kontaktzustand

Ein eigenes Feld „Öffner/Schließer“ gibt es nicht. Das Programm macht einen Kontakt über eine Option des Symbols
zum Öffner, die Grafik und Anschlussnamen umschaltet (Anleitung 5.2.1: `%("Öffner";11;13)`). Der Import liest den
Zustand deshalb aus den Namen der gezeichneten Anschlüsse (Funktionsziffer nach EN 60947-1: 1-2/5-6 Öffner,
3-4/7-8 Schließer, 1-2-4 Wechsler); ohne eindeutige Ziffern aus dem Symbolnamen.

## Bibliothek (Gruppen.tfi)

MiniSQL-Tabelle im Ordner `Datenbank` des Programms (Anleitung 11.3): Kopf mit seiner Länge @0 und der Satzanzahl
@0x18, Sätze zu 74 Byte: Name @5 (41), Art @46 (0 Symbolordner, 1 Bauteilordner, 2 Hersteller, 3/4 Wurzeln),
Elternordner @57, Nummer @66 (Int64). Die Herstellernamen der Artikel (BTL @16) stehen nur hier, nicht im Projekt.

## Offen

- Einheit der Schriftgrößen der Anlage (ANL @184 ff.): die Datei speichert nur Zahlen (z. B. 10/8/6), keine Höhe in
  1/10 mm; die Anleitung 2.1 sagt „Pixel“, OpenECraft (EP16) „pt“. Der Import nimmt 96 dpi an (10 = 2,65 mm). Das
  passt zu den Symbolen der Testdateien, deren Kennzeichen- und Wertvorgabe (Typ 9/10) 2,4 mm auseinander liegen
  = halbe Summe der Schrifthöhen 2,65 und 2,12 mm bei 96 dpi (bei Punkt wären es 3,2 mm); ein Beweis ist es nicht.
- Feste Schriftgröße der Symbol- und Blatttexte: das Programm passt den Text in sein Rechteck ein (Anleitung 8.1),
  der Import ebenso.
- Pfeilform der Verweise und Schienenpfeile – nicht in der Datei; die Bedeutung der SMS-Bytes @48/@50 (vermutlich
  „Querverweise“, „mit Pfeilen“, „Durchschleifung“) ist nicht geprüft.
- Projektstatus (`%Status`) – kein Feld gefunden.
- Projektbibliothek `.tfi` (MiniSQL) wird nicht gelesen; der Import braucht sie nicht, weil jedes Projekt die
  benutzten Symbole selbst enthält.
