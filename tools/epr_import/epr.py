"""Projektdateien der Freeware „Elektroplanung“ (.epr, Sicherung .bak) lesen.

    python epr.py <projekt.epr>          Zusammenfassung (Anlagen, Blätter, Kennzeichen, Verbindungen)
    python epr.py <projekt.epr> --baum   Blockbaum mit Längen

Format (FORMATBESCHREIBUNG_EPR.md): Kennung „EP11“ (Version 6.1.x) bzw. „EP16“ (6.4.x), danach ein Baum aus
Blöcken 0x99 TAG LEN ~LEN NUTZDATEN PRÜFSUMME Kinder* 0x99 „END“. Die Nutzdaten sind Datensätze fester Länge
je Tag (Delphi-Records, Little Endian, Texte cp1252 nullterminiert). Objekte heißen über eine 8-Byte-Kennung
(Erstellzeitpunkt als TDateTime) und verweisen darüber aufeinander.

Herkunft: eigene Analyse an zwei Projekten von Elektroplanung 6.1.6, am Programm geprüft (Blattreihenfolge,
Kennzeichen, Anschlussnamen, Klemmen, Verweise); ergänzt um die Satzbeschreibung des OpenECraft-Projekts
(github.com/nilres/OpenECraft, docs „epr-format“ und crates/openecraft-core/src/epr, MIT/Apache-2.0, Clean-Room
nach Dateivergleichen an Version 6.4.2). Wo EP11 und EP16 voneinander abweichen (Satzlängen BLT 132/140,
KLM 88/80, Bauteil am Symbol @112 bzw. IDL, Blatttext Typ 6 + STR bzw. Typ 11 + STL), liest dieses Modul beide.
Nur lesend.
"""
import struct
import sys
from datetime import datetime, timedelta

MARKE = 0x99
KODIERUNG = "cp1252"
KENNUNGEN = (b"EP11", b"EP16")
TEIL_LAENGE = 0xFFFF            # Längenfeld eines mehrteiligen Blocks (Bilder > 65 534 Byte)

# Blattarten (BLT @88); nur Schaltpläne tragen eigene Objekte, die übrigen berechnet das Programm
BLATTART = {0: "Deckblatt", 1: "Inhaltsverzeichnis", 2: "Querverweise", 3: "Schaltplan", 4: "Klemmenplan",
            5: "Sicherungsübersicht", 6: "Stückliste"}
SCHALTPLAN = 3

# Objekte eines Blatts (OBJ @20)
OBJ_KLEMME, OBJ_SCHIENE, OBJ_VERWEIS, OBJ_KONTAKTSPIEGEL = 0, 1, 2, 5
# Enden einer Verbindung (VBG @0 / @20)
ENDE_FREI, ENDE_SYMBOL, ENDE_SCHIENE, ENDE_LEITUNG, ENDE_KLEMME, ENDE_VERWEIS = 0, 1, 2, 3, 5, 6

# Zeichenelemente (GRS/ZCN, je 80 Byte)
Z_LINIE, Z_BEZIER, Z_VIERECK, Z_DREIECK, Z_ELLIPSE, Z_TEXT, Z_ANSCHLUSS, Z_BEZUG, Z_TITEL, Z_WERT = \
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10
Z_BLATTTEXT, Z_BILD, Z_TABELLE = 11, 12, 13
SATZ = 80


class FormatFehler(Exception):
    pass


# ---------------------------------------------------------------- Blockebene

def pruefsumme(daten):
    """Summe aller Bytes als vorzeichenbehaftete Bytes (Delphi ShortInt), auf 32 Bit abgeschnitten."""
    return sum(b - 256 if b > 127 else b for b in daten) & 0xFFFFFFFF


class Block:
    __slots__ = ("tag", "daten", "kinder", "lage")

    def __init__(self, tag, daten=b"", lage=0):
        self.tag, self.daten, self.kinder, self.lage = tag, daten, [], lage

    def alle(self, tag):
        return [k for k in self.kinder if k.tag == tag]

    def eins(self, tag):
        for k in self.kinder:
            if k.tag == tag:
                return k
        return None

    def text(self, tag):
        """Text eines Kindblocks (TIT, WRT, FKT …; ohne Null am Ende, cp1252)."""
        k = self.eins(tag)
        return k.daten.split(b"\0", 1)[0].decode(KODIERUNG) if k is not None else ""


def lesen_baum(daten):
    """-> (Wurzel, Kennung, Prüfsummenfehler). Längenfeld und Komplement müssen passen, sonst FormatFehler;
    Prüfsummenfehler werden gesammelt (die Datei bleibt lesbar). Mehrteilige Blöcke (Bilder über 65 534 Byte)
    werden zu einem Block zusammengesetzt: jeder Teil ist ein eigener Block mit gleichem Tag, zwischen Längenfeld
    und Nutzdaten stehen 4 Byte außerhalb der Länge und der Prüfsumme (Teilnummer ab 1, Teilanzahl, Länge des
    letzten Teils); alle Teile außer dem letzten haben das Längenfeld 0xFFFF (Komplement 0) und 65 535 Byte, der
    letzte seine echte Länge. Die Teile teilen sich ein END (an einer EP16-Datei geprüft)."""
    kennung = bytes(daten[:4])
    if kennung not in KENNUNGEN:
        raise FormatFehler(f"keine Elektroplanung-Projektdatei (Kennung {kennung!r})")
    wurzel = Block("ROOT")
    stapel, fehler, pos = [wurzel], [], 4
    n = len(daten)
    while pos < n:
        if daten[pos] != MARKE:
            raise FormatFehler(f"Blockmarke fehlt bei 0x{pos:x}")
        if pos + 4 > n:
            raise FormatFehler(f"Datei endet in einem Blockkopf bei 0x{pos:x}")
        tag = bytes(daten[pos + 1:pos + 4]).decode("latin1")
        lage = pos
        pos += 4
        if tag == "END":
            if len(stapel) == 1:
                raise FormatFehler(f"END ohne offenen Block bei 0x{lage:x}")
            stapel.pop()
            continue
        laenge, kopf, pos, nutz, summe_ok = _ein_teil(daten, pos, tag, lage, erster=True)
        if not summe_ok:
            fehler.append(f"Prüfsumme {tag} bei 0x{lage:x}")
        if kopf is not None:
            teil, anzahl, _ = kopf
            stuecke = [nutz]
            while teil < anzahl:
                if pos + 4 > n or daten[pos] != MARKE or bytes(daten[pos + 1:pos + 4]).decode("latin1") != tag:
                    raise FormatFehler(f"Folgeteil von {tag} fehlt bei 0x{pos:x}")
                l2 = pos
                _, kopf2, pos, nutz2, ok2 = _ein_teil(daten, pos + 4, tag, l2, erster=False)
                if not ok2:
                    fehler.append(f"Prüfsumme {tag} (Teil) bei 0x{l2:x}")
                if kopf2[0] != teil + 1 or kopf2[1] != anzahl:
                    raise FormatFehler(f"Teil {kopf2[0]}/{kopf2[1]} von {tag} bei 0x{l2:x} statt {teil + 1}/{anzahl}")
                teil += 1
                stuecke.append(nutz2)
            nutz = b"".join(stuecke)
        knoten = Block(tag, nutz, lage)
        stapel[-1].kinder.append(knoten)
        stapel.append(knoten)
    if len(stapel) != 1:
        raise FormatFehler("Datei endet mitten in einem Block (END fehlt)")
    return wurzel, kennung.decode("ascii"), fehler


def _ein_teil(daten, pos, tag, lage, erster):
    """Einen Block ab dem Längenfeld lesen -> (Länge, Teilkopf oder None, neue Lage, Nutzdaten, Prüfsumme ok).
    Teilkopf (Teilnummer, Teilanzahl, Länge des letzten Teils) bei Längenfeld 0xFFFF und bei jedem Folgeteil."""
    if pos + 4 > len(daten):
        raise FormatFehler(f"Längenfeld von {tag} bei 0x{lage:x} abgeschnitten")
    laenge, kompl = struct.unpack_from("<HH", daten, pos)
    if laenge ^ kompl != 0xFFFF:
        raise FormatFehler(f"Längenfeld von {tag} bei 0x{lage:x} defekt (Komplement passt nicht)")
    pos += 4
    kopf = None
    if laenge == TEIL_LAENGE or not erster:
        if pos + 4 > len(daten):
            raise FormatFehler(f"Teilkopf von {tag} bei 0x{lage:x} abgeschnitten")
        kopf = (daten[pos], daten[pos + 1], u16(daten, pos + 2))
        pos += 4
    if pos + laenge + 4 > len(daten):
        raise FormatFehler(f"Block {tag} bei 0x{lage:x} reicht über das Dateiende")
    nutz = bytes(daten[pos:pos + laenge])
    pos += laenge
    gespeichert, = struct.unpack_from("<I", daten, pos)
    return laenge, kopf, pos + 4, nutz, gespeichert == pruefsumme(nutz)


# ---------------------------------------------------------------- Feldhelfer

def cstr(b, off=0, laenge=None):
    roh = b[off:off + laenge] if laenge else b[off:]
    return roh.split(b"\0", 1)[0].decode(KODIERUNG)


def i32(b, off):
    return struct.unpack_from("<i", b, off)[0] if off + 4 <= len(b) else 0


def i64(b, off):
    return struct.unpack_from("<q", b, off)[0] if off + 8 <= len(b) else 0


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0] if off + 2 <= len(b) else 0


def u8(b, off):
    return b[off] if off < len(b) else 0


def kennung(b, off):
    """Objektkennung (8 Byte, TDateTime) als Schlüssel; None, wenn leer."""
    roh = b[off:off + 8]
    return roh.hex() if len(roh) == 8 and any(roh) else None


def zeitpunkt(b, off):
    """TDateTime (Tage seit 30.12.1899) -> ISO-Text; None, wenn kein plausibles Datum."""
    if off + 8 > len(b):
        return None
    d = struct.unpack_from("<d", b, off)[0]
    if not 30000 < d < 80000:
        return None
    return (datetime(1899, 12, 30) + timedelta(days=d)).isoformat(timespec="seconds")


def textliste(b):
    """STR-Block: nullgetrennte Texte, 1-basiert referenziert."""
    teile = b.decode(KODIERUNG).split("\0")
    if teile and teile[-1] == "":
        teile.pop()
    return teile


# ---------------------------------------------------------------- Zeichenelemente

class Zeichen:
    """Ein 80-Byte-Zeichensatz (Symbolgrafik GRS, Schriftfeld GRS, Blattzeichnung ZCN)."""
    __slots__ = ("typ", "p", "gefuellt", "versatz", "stift", "variante", "modus", "zustaende", "maske", "roh")

    def __init__(self, b):
        self.roh = b
        self.typ = u8(b, 60)
        self.p = [(i32(b, 8 * k), i32(b, 8 * k + 4)) for k in range(4)]
        self.gefuellt = u8(b, 40)
        self.versatz = (i32(b, 52), i32(b, 56))
        self.stift = i32(b, 64)
        self.variante = u16(b, 68)
        self.modus = u8(b, 70)
        self.zustaende = i32(b, 72)
        self.maske = ~i32(b, 76) & 0xFFFFFFFF

    # Felder je Typ (FORMATBESCHREIBUNG_EPR.md, „Zeichenelemente“)
    @property
    def ausrichtung(self):           # Text/Titel/Wert: 0 links, 1 Mitte, 2 rechts
        return u8(self.roh, 16)

    @property
    def winkel(self):                # Text: 1/10 Grad
        return i32(self.roh, 20)

    @property
    def textnr(self):                # Text: Nummer im STR-Block (1-basiert)
        return i32(self.roh, 28)

    @property
    def drehen(self):                # Text: 0 immer waagerecht, 1 aufrecht, 2 dreht mit dem Symbol
        return u8(self.roh, 32)

    @property
    def zeilen(self):
        return i32(self.roh, 36)

    @property
    def pin(self):                   # Anschluss: Nummer (= Pin in VBG)
        return i32(self.roh, 16)

    @property
    def pin_name(self):              # Anschluss: Nummer des Namens im STR-Block (0 = keiner)
        return i32(self.roh, 20)

    @property
    def fuellfarbe(self):
        """Füllung (Typ 3/4/5): @40–@42 = Farbe R, G, B; 0 = ungefüllt, 1 (alte „gefüllt“-Kennung) = fast schwarz.
        Am Original-PDF eines EP16-Projekts belegt: 80 80 80 -> Grau 128/255, 01 00 00 -> RGB(1, 0, 0)."""
        rgb = (u8(self.roh, 40), u8(self.roh, 41), u8(self.roh, 42))
        return rgb if any(rgb) else None

    @property
    def rahmen(self):                # Bild (Typ 12): Rahmen um das Bildrechteck
        return u8(self.roh, 20)

    @property
    def proportional(self):          # Bild (Typ 12): Seitenverhältnis halten (Bit 0), sonst auf das Rechteck ziehen
        return bool(u8(self.roh, 21) & 1)

    def gilt(self, variante, optionen):
        """Wird der Satz in Variante/Optionen eines platzierten Symbols gezeichnet? (OpenECraft-Regel, an den
        Dateien geprüft: Modus 0 nur diese Variante, 1 ab dieser, 2 bis zu dieser; Optionen über Maske.)"""
        p = self.variante
        if self.modus == 0 and p != variante:
            return False
        if self.modus == 1 and not p <= variante:
            return False
        if self.modus == 2 and not p >= variante:
            return False
        return (optionen & self.maske) == (self.zustaende & self.maske)


def zeichen_liste(b):
    return [Zeichen(b[o:o + SATZ]) for o in range(0, len(b) - SATZ + 1, SATZ)]


# ---------------------------------------------------------------- Modell

class Symbol:
    """SYM: im Projekt verwendete Symboldefinition."""

    def __init__(self, blk):
        b = blk.daten
        self.name = cstr(b, 0, 40)
        self.titelvorlage = cstr(b, 40, 40)
        self.id = kennung(b, 80)
        self.gruppe = kennung(b, 88)
        grd = blk.eins("GRD")
        self.breite = i32(grd.daten, 0) if grd else 0
        self.hoehe = i32(grd.daten, 4) if grd else 0
        self.zeichen, self.texte, self.varianten, self.optionen, self.alternativen = [], [], [], [], {}
        if grd is None:
            return
        for g in grd.alle("GRS"):
            self.zeichen += zeichen_liste(g.daten)
        s = grd.eins("STR")
        self.texte = textliste(s.daten) if s else []
        sei = grd.eins("SEI")
        self.varianten = textliste(sei.daten) if sei else []
        for o in grd.alle("OPT"):
            self.optionen.append((i32(o.daten, 4), o.text("STR")))
        for a in grd.alle("ALT"):
            self.alternativen[(i32(a.daten, 0), i32(a.daten, 4))] = a.text("STR")

    def anschluesse(self):
        return [z for z in self.zeichen if z.typ == Z_ANSCHLUSS]

    def text(self, nr, alt_satz=0, eigen=None):
        """Text nr (1-basiert): eigener Text des platzierten Symbols (VSY/ALT), sonst aus dem Alternativsatz
        (SYM ALT: Textnummer, Satz), sonst der Text der Definition."""
        if eigen and nr in eigen:
            return eigen[nr]
        if alt_satz and (nr, alt_satz) in self.alternativen:
            return self.alternativen[(nr, alt_satz)]
        return self.texte[nr - 1] if 0 < nr <= len(self.texte) else ""

    def option_bit(self, name):
        for bit, n in self.optionen:
            if n.strip().strip('"').lower() == name.strip().strip('"').lower():
                return bit
        return None


class Bauteil:
    """BTL: Artikel des Projekts. Bauteilordner @8 und Hersteller @16 sind Nummern (Int64) der Bibliothek
    (Gruppen.tfi, Art 1 bzw. 2, Anleitung 12.1 „Gruppe“, „Hersteller“); den Namen speichert das Projekt nicht.
    @224 ist ein Zeitpunkt (EP11; OpenECraft nennt für EP16 dort die Gruppe)."""

    def __init__(self, blk):
        b = blk.daten
        self.id = kennung(b, 0)
        self.ordner_id = i64(b, 8)
        self.hersteller_id = i64(b, 16)
        self.name = cstr(b, 44, 40)
        self.typ = cstr(b, 84, 40)
        self.artikel = cstr(b, 124, 40)
        self.intern = cstr(b, 164, 40)
        self.geaendert = zeitpunkt(b, 224)


class Platziert:
    """VSY: platziertes Symbol."""

    def __init__(self, blk):
        b = blk.daten
        self.name = cstr(b, 0, 40)                  # Name beim Platzieren (kann veraltet sein)
        self.titel_lage = (i32(b, 40), i32(b, 44))
        self.titel_ausr, self.titel_aufrecht = u8(b, 50), u8(b, 51)
        self.wert_lage = (i32(b, 52), i32(b, 56))
        self.wert_ausr, self.wert_aufrecht = u8(b, 62), u8(b, 63)
        self.pos = (i32(b, 64), i32(b, 68))
        self.lage = u8(b, 72)                        # Bits 0–2 Drehung, 3 oben/unten, 4 links/rechts gespiegelt
        self.massstab = struct.unpack_from("<f", b, 76)[0] if len(b) >= 80 else 1.0
        self.ohne_querverweis = u8(b, 80)
        self.alt_satz = i32(b, 84)
        self.variante = i32(b, 88)
        self.optionen = i32(b, 92) & 0xFFFFFFFF
        self.id = kennung(b, 96)
        self.symbol_id = kennung(b, 104)
        idl = blk.eins("IDL")
        self.bauteil_id = kennung(idl.daten, 0) if idl is not None else (kennung(b, 112) if zeitpunkt(b, 112) else None)
        self.zaehler = u8(b, 152)
        self.titel = blk.text("TIT")
        self.wert = blk.text("WRT")
        self.funktion = blk.text("FKT")
        # eigene Texte dieses Symbols (VSY/ALT, 8 Byte: Textnummer, 1; Kind STR), z. B. Anschlussnamen „1“, „2“ statt
        # „11“, „12“ der Definition (am Original-PDF eines EP16-Projekts geprüft)
        self.texte_eigen = {i32(k.daten, 0): k.text("STR") for k in blk.alle("ALT") if len(k.daten) >= 4}
        self.parameter = {}
        for s in blk.alle("SPA"):
            self.parameter[i32(s.daten, 0)] = s.text("STR")
        owr = blk.eins("OWR")
        self.haupt = None
        if owr is not None:
            ob = owr.daten
            self.haupt = (kennung(ob, 0), kennung(ob, 8), kennung(ob, 16))   # Symbol, Blatt, Anlage

    @property
    def drehung(self):
        """Drehung im Uhrzeigersinn in Grad (Bits 0–2: 0, 1 = 90°, 2 = 180°, 4 = 270°)."""
        return {0: 0, 1: 90, 2: 180, 4: 270}.get(self.lage & 7, 0)

    @property
    def spiegel_y(self):             # oben/unten gespiegelt
        return bool(self.lage & 8)

    @property
    def spiegel_x(self):             # links/rechts gespiegelt
        return bool(self.lage & 16)


class Objekt:
    """OBJ: Klemme, Sammelschienenabschnitt, Verweis, Kontaktspiegel."""

    def __init__(self, blk):
        b = blk.daten
        self.id = kennung(b, 0)
        self.text_lage = (i32(b, 8), i32(b, 12))
        self.text_ausr = u8(b, 18)                   # 0 links, 1 Mitte, 2 rechts (wie VSY @50)
        self.text_senkrecht = u8(b, 19) == 1         # Text um 90° gegen den Uhrzeigersinn gedreht (EP16 belegt)
        self.art = u8(b, 20)
        self.pos = (i32(b, 24), i32(b, 28))
        self.titel = blk.text("TIT")
        self.roh = b
        # Klemme: Nummer der Klemmleiste (KLM), Nummer der Klemme
        self.leiste_nr, self.klemme_nr = i32(b, 32), i32(b, 36)
        # Sammelschiene: SMS-Kennung und Länge nach rechts
        self.schiene_id, self.laenge = kennung(b, 32), i32(b, 40)
        # Verweis: Zielanlage, Zielblatt, Gegenverweis (EP11, am Programm bestätigt), Pfeilrichtung (1/10 Grad)
        self.ziel_anlage, self.ziel_blatt, self.gegen = kennung(b, 32), kennung(b, 40), kennung(b, 48)
        self.richtung = i32(b, 56)
        # Verweis: 1 = Pfeilspitze zeigt auf den Anschluss (kommend), 0 = vom Anschluss weg (gehend); bei Paaren
        # fast immer entgegengesetzt (am Original-PDF eines EP16-Projekts geprüft)
        self.kommend = u8(b, 60) == 1
        self.kontakte = [s.daten.split(b"\0", 1)[0].decode(KODIERUNG) for s in blk.alle("STB")]


class Verbindung:
    """VBG: Leitung zwischen zwei Enden mit Stützpunkten (VBP)."""

    def __init__(self, blk):
        b = blk.daten
        self.von = (u8(b, 0), kennung(b, 8), i32(b, 16))
        self.nach = (u8(b, 20), kennung(b, 24), i32(b, 32))
        self.id = kennung(b, 40)
        self.leitungsart = i32(b, 52)
        self.pfeile = u8(b, 56)
        self.bruecke = u8(b, 57)
        self.punkte = [struct.unpack_from("<ii", p.daten, 0) for p in blk.alle("VBP") if len(p.daten) >= 8]
        self.beschriftung = []
        for z in blk.alle("BZD"):
            zb = z.daten
            # Lage @12/@16 (dazu der Punkt auf der Leitung @20/@24), Versatz des gezeichneten Texts dazu @0/@4
            # (verschobene Beschriftung; am Original-PDF eines EP16-Projekts bestätigt)
            self.beschriftung.append({"text": z.text("STR"), "pos": (i32(zb, 12), i32(zb, 16)),
                                      "versatz": (i32(zb, 0), i32(zb, 4)), "senkrecht": u8(zb, 11)})


class Zeichnung:
    """ZCN: Zeichenobjekt eines Blatts (Linie, Viereck, Ellipse, Text …) mit Text (STR, EP16: STL)."""

    def __init__(self, blk):
        self.z = zeichen_liste(blk.daten)[0] if len(blk.daten) >= SATZ else None
        stl = blk.eins("STL")
        self.text = (stl or blk.eins("STR")).daten.decode(KODIERUNG).rstrip("\0") if (stl or blk.eins("STR")) \
            else ""
        self.zellen = textliste(blk.eins("STR").daten) if blk.eins("STR") is not None else []


class Blatt:
    def __init__(self, blk, anlage):
        b = blk.daten
        self.anlage = anlage
        self.name = cstr(b, 0, 51)
        self.ort = cstr(b, 51, 21)
        self.id = kennung(b, 72)
        self.anlage_id = kennung(b, 80)
        self.art = u8(b, 88)
        self.unterindex = u8(b, 92)
        self.nummer = u16(b, 93)
        self.hoehe = i32(b, 96)
        self.pfade = i32(b, 100)
        # Erstellt @104, letzte Änderung (TDateTime, ganze Tage; 0 = nie geändert; Anleitung 11.2: %Erstellt,
        # %Geändert): EP11 (132 Byte) @112, EP16 (140 Byte) @120 – dort ist @112 eine Kopie von @104 (am
        # Original-PDF eines EP16-Projekts geprüft: %Geändert = @120)
        self.erstellt = zeitpunkt(b, 104)
        self.geaendert = zeitpunkt(b, 120) if len(b) >= 140 else zeitpunkt(b, 112)
        self.symbole = [Platziert(k) for k in blk.alle("VSY")]
        self.objekte = [Objekt(k) for k in blk.alle("OBJ")]
        self.verbindungen = [Verbindung(k) for k in blk.alle("VBG")]
        self.zeichnungen = [Zeichnung(k) for k in blk.alle("ZCN")]
        self.pfadtexte = {i32(k.daten, 0): k.text("STR") for k in blk.alle("PFB")}

    @property
    def schaltplan(self):
        return self.art == SCHALTPLAN

    @property
    def nummer_text(self):
        return f"{self.nummer}.{self.unterindex}" if self.unterindex else str(self.nummer)


class Schriftfeld:
    """FUS: Schriftfeld (16 Byte, Höhe in 1/10 mm @0) mit Zeichensätzen (GRS) in 0 … 10 000 über Breite und Höhe
    des Felds und ihren Texten (STR). Es ist so breit wie der Blattrahmen und liegt unten (OpenECraft; Anleitung
    9.2: Lagen und Größen „in Prozentangaben“)."""

    def __init__(self, blk):
        self.hoehe = i32(blk.daten, 0)
        self.zeichen = []
        for g in blk.alle("GRS"):
            self.zeichen += zeichen_liste(g.daten)
        s = blk.eins("STR")
        self.texte = textliste(s.daten) if s is not None else []

    def text(self, nr):
        return self.texte[nr - 1] if 0 < nr <= len(self.texte) else ""


class Klemmleiste:
    def __init__(self, blk, ep11):
        b = blk.daten
        if ep11 and len(b) >= 88:          # EP11 (88 Byte): Name @0, Kennzeichen @40, Nummer @64
            self.name, self.kennzeichen, self.nummer = cstr(b, 0, 40), cstr(b, 40, 24), i32(b, 64)
        else:                              # EP16 (80 Byte): Nummer @52, Kennzeichen im TIT
            self.name, self.kennzeichen, self.nummer = cstr(b, 0, 40), "", i32(b, 52)
        self.kennzeichen = blk.text("TIT") or self.kennzeichen or self.name
        self.klemmen = [(kennung(k.daten, 0), kennung(k.daten, 8), i32(k.daten, 16)) for k in blk.alle("KFO")]


class Sammelschiene:
    def __init__(self, blk):
        b = blk.daten
        self.name = cstr(b, 0, 32)
        self.id = kennung(b, 32)
        self.potential = i32(b, 44)
        self.kuerzel = blk.text("TIT") or self.name


class Anlage:
    def __init__(self, blk, ep11):
        b = blk.daten
        self.name = cstr(b, 0, 55)
        self.kurz = cstr(b, 55, 11)
        self.von = cstr(b, 66, 50)
        self.znr = cstr(b, 116, 20)
        self.id = kennung(b, 136)
        # Papier: Breite/Höhe des Hochformats (2100 × 2970); im Querformat gedreht (Anleitung 2.1)
        self.papier = (i32(b, 152), i32(b, 156))
        # Ränder im Hochformat oben, unten, links, rechts (im Querformat 90° im Uhrzeigersinn gedreht)
        self.raender = tuple(i32(b, o) for o in (160, 164, 168, 172))
        self.pfade = i32(b, 176)
        self.pfadhoehe = i32(b, 180)
        self.schrift_titel, self.schrift_wert, self.schrift_verbindung = i32(b, 184), i32(b, 188), i32(b, 192)
        self.pfad_ab_null = bool(i32(b, 196))
        self.schrift_pfad = i32(b, 200)
        self.klemmleisten = [Klemmleiste(k, ep11) for k in blk.alle("KLM")]
        self.sammelschienen = [Sammelschiene(k) for k in blk.alle("SMS")]
        self.blaetter = sorted((Blatt(k, self) for k in blk.alle("BLT")), key=lambda s: (s.nummer, s.unterindex))
        fus = blk.eins("FUS")
        self.schriftfeld = Schriftfeld(fus) if fus is not None else None    # eigenes der Anlage (Anleitung 9.1)

    @property
    def kuerzel(self):
        return self.kurz or self.name


class Projekt:
    def __init__(self, wurzel, kennung_, fehler):
        self.kennung, self.pruefsummenfehler = kennung_, fehler
        self.gruppen, self.gruppen_datei = {}, None          # Bibliothek (laden(), gruppen_lesen())
        ep11 = kennung_ == "EP11"
        prj = wurzel.eins("PRJ")
        if prj is None:
            raise FormatFehler("kein Projektblock (PRJ)")
        b = prj.daten
        self.name = cstr(b, 0, 100)
        self.erstellt, self.geaendert = zeitpunkt(b, 120), zeitpunkt(b, 136)
        self.eigentuemer, self.kunde, self.schrift = prj.text("TIT"), prj.text("WRT"), prj.text("STR")
        self.leitungsarten = {}
        for k in prj.alle("LTG"):
            lb = k.daten
            self.leitungsarten[i32(lb, 36)] = {
                "name": cstr(lb, 0, 20), "querschnitt": i32(lb, 20), "farbe": i32(lb, 24) & 0xFFFFFF,
                "adern": i32(lb, 28), "stil": i32(lb, 40)}
        self.potentiale = {i32(k.daten, 32): cstr(k.daten, 0, 28) for k in prj.alle("POT")}
        self.stifte = {i32(k.daten, 32): {"name": cstr(k.daten, 0, 20), "breite": i32(k.daten, 20),
                                          "farbe": i32(k.daten, 24) & 0xFFFFFF, "stil": i32(k.daten, 28)}
                       for k in prj.alle("SIT")}
        self.bauteile = {x.id: x for x in (Bauteil(k) for k in prj.alle("BTL")) if x.id}
        self.symbole = {x.id: x for x in (Symbol(k) for k in prj.alle("SYM")) if x.id}
        self.bilder = {}
        for k in prj.alle("BLD"):
            jpg = k.eins("JPG")
            self.bilder[i32(k.daten, 20)] = {"name": cstr(k.daten, 0, 20), "jpg": jpg.daten if jpg else b""}
        fus = prj.eins("FUS")
        self.schriftfeld = Schriftfeld(fus) if fus is not None else None
        self.anlagen = [Anlage(k, ep11) for k in prj.alle("ANL")]

    def blaetter(self):
        for a in self.anlagen:
            for s in a.blaetter:
                yield a, s


def laden(pfad, datenbank=None):
    """Projekt lesen; mit der Bibliothek (Gruppen.tfi: datenbank, sonst EPR_DATENBANK, sonst der Ordner
    „Datenbank“ neben dem Projekt wie beim Programm, Anleitung 11.3) werden Hersteller und Bauteilordner der
    Artikel benannt."""
    with open(pfad, "rb") as f:
        daten = f.read()
    p = Projekt(*lesen_baum(daten))
    p.gruppen_datei = gruppen_suchen(pfad, datenbank)
    p.gruppen = gruppen_lesen(p.gruppen_datei) if p.gruppen_datei else {}
    return p


# ---------------------------------------------------------------- Bibliothek (Gruppen.tfi)

GRUPPE_SATZ = 74
GRUPPE_SYMBOLORDNER, GRUPPE_BAUTEILORDNER, GRUPPE_HERSTELLER = 0, 1, 2


def gruppen_suchen(projekt, datenbank=None):
    """Pfad der Gruppen.tfi oder None. datenbank/EPR_DATENBANK darf der Ordner oder die Datei sein."""
    import os
    kand = [datenbank, os.environ.get("EPR_DATENBANK"),
            os.path.join(os.path.dirname(os.path.abspath(projekt)), "Datenbank")]
    for k in kand:
        if not k:
            continue
        datei = os.path.join(k, "Gruppen.tfi") if os.path.isdir(k) else k
        if os.path.isfile(datei):
            return datei
    return None


def gruppen_lesen(pfad):
    """Gruppen.tfi (MiniSQL-Tabelle der Bibliothek, eigene Analyse, am Programm geprüft): Kopf mit seiner Länge
    @0 und der Satzanzahl @0x18, danach Sätze zu 74 Byte: Name @5 (41, nullterminiert), Art @46 (0 Symbolordner,
    1 Bauteilordner, 2 Hersteller, 3/4 Wurzeln), Elternordner @57 und Nummer @66 (Int64).
    -> {Nummer: (Art, Name, Elternnummer)}; {} bei fremdem Aufbau."""
    try:
        with open(pfad, "rb") as f:
            d = f.read()
    except OSError:
        return {}
    if len(d) < 0x1C:
        return {}
    kopf, anzahl = i32(d, 0), i32(d, 0x18)
    if kopf < 0x1C or anzahl < 0 or kopf + anzahl * GRUPPE_SATZ != len(d):
        return {}
    aus = {}
    for k in range(anzahl):
        r = d[kopf + k * GRUPPE_SATZ:kopf + (k + 1) * GRUPPE_SATZ]
        aus[i64(r, 66)] = (r[46], cstr(r, 5, 41), i64(r, 57))
    return aus


def hersteller(projekt, bauteil):
    """Herstellername eines Artikels aus der Bibliothek; '' ohne Bibliothek oder ohne Eintrag."""
    g = getattr(projekt, "gruppen", {}).get(bauteil.hersteller_id)
    return g[1] if g and g[0] == GRUPPE_HERSTELLER else ""


def bauteilordner(projekt, bauteil):
    """Ordnerpfad eines Artikels in der Bibliothek („Ordner/Unterordner“); '' ohne Eintrag."""
    gruppen, teile, n = getattr(projekt, "gruppen", {}), [], bauteil.ordner_id
    while n in gruppen and gruppen[n][0] == GRUPPE_BAUTEILORDNER and len(teile) < 20:
        teile.insert(0, gruppen[n][1])
        n = gruppen[n][2]
    return "/".join(teile)


# ---------------------------------------------------------------- Texte und Kennzeichen

def makros(t, seite="", zaehler=None, eigentuemer="", anlage="", ort="", rack=""):
    """Titelmakros (Anleitung 11.2): %S Seitenzahl, %C Zähler, %O Eigentümer (Klemmleiste, Anlage beim Verweis),
    %B nächstes Zeichen nur, wenn davor schon etwas steht, %R Rackposition (leer: das Zeichen danach entfällt,
    am Programm geprüft), %A Anlagenkürzel, %P Ort des Blatts. Unbekannte Makros bleiben stehen."""
    aus, i = "", 0
    while i < len(t):
        c = t[i]
        if c == "%" and i + 1 < len(t):
            m = t[i + 1]
            i += 2
            if m == "S":
                aus += str(seite)
            elif m == "C":
                aus += "" if zaehler in (None, 255) else str(zaehler)
            elif m in "Oo":
                aus += eigentuemer
            elif m == "B":
                if aus and i < len(t):
                    aus += t[i]
                i += 1
            elif m == "R":
                if rack:
                    aus += rack
                elif i < len(t) and t[i] != "%":
                    i += 1
            elif m == "A":
                aus += anlage
            elif m == "P":
                aus += ort
            elif m == "%":
                aus += "%"
            else:
                aus += "%" + m
        else:
            aus += c
            i += 1
    return aus


def text_makros(t, symbol, optionen, parameter=None):
    """Texte und Anschlussnamen eines Symbols: %("Option";a;b) -> a bei gesetzter Option, sonst b;
    %<Name> -> Parameter des platzierten Symbols (SPA, nach Nummer; ohne Wert leer)."""
    aus, i = "", 0
    while i < len(t):
        if t.startswith("%(", i):
            ende = t.find(")", i)
            if ende < 0:
                break
            teile = t[i + 2:ende].split(";")
            if len(teile) == 3:
                bit = symbol.option_bit(teile[0]) if symbol is not None else None
                aus += teile[1] if bit is not None and optionen & bit else teile[2]
            else:
                aus += t[i:ende + 1]
            i = ende + 1
        elif t.startswith("%<", i):
            ende = t.find(">", i)
            if ende < 0:
                break
            name = t[i + 2:ende]
            wert = ""
            if parameter and name.strip().isdigit():
                wert = parameter.get(int(name), "")
            aus += wert
            i = ende + 1
        else:
            aus += t[i]
            i += 1
    return aus


class Kennzeichen:
    """Kennzeichen aller Objekte einer Anlage wie im Programm: Symbole aus ihrem Titel (Makros), Kontakte mit
    Querverweis (OWR) mit dem Kennzeichen ihres Hauptsymbols, Klemmen „Leiste.Nummer“ über KFO, Sammelschienen
    über ihr Kürzel, Verweise nach dem Anschluss am Gegenverweis (am Programm bestätigt)."""

    def __init__(self, projekt, anlage):
        self.projekt, self.anlage = projekt, anlage
        self.wert, self.seite = {}, {}
        leiste_je_nr = {k.nummer: k for k in anlage.klemmleisten}
        klemme = {}
        for k in anlage.klemmleisten:
            for oid, _, idx in k.klemmen:
                klemme[oid] = (k, idx)
        schiene = {s.id: s for s in anlage.sammelschienen}
        self.symbol_je_id = {}
        for s in anlage.blaetter:
            for v in s.symbole:
                self.symbol_je_id[v.id] = (s, v)
                self.wert[v.id] = makros(v.titel, seite=s.nummer_text, zaehler=v.zaehler, anlage=anlage.kuerzel,
                                         ort=s.ort)
                self.seite[v.id] = s
            for o in s.objekte:
                self.seite[o.id] = s
                if o.art == OBJ_KLEMME:
                    k, idx = klemme.get(o.id, (leiste_je_nr.get(o.leiste_nr), o.klemme_nr))
                    self.wert[o.id] = makros(o.titel or "%O%B.%C", seite=s.nummer_text, zaehler=idx,
                                             eigentuemer=k.kennzeichen if k else "", anlage=anlage.kuerzel, ort=s.ort)
                elif o.art == OBJ_SCHIENE:
                    sm = schiene.get(o.schiene_id)
                    self.wert[o.id] = sm.kuerzel if sm else ""
                elif o.art == OBJ_VERWEIS:
                    self.wert[o.id] = makros(o.titel, eigentuemer=anlage.kuerzel, anlage=anlage.kuerzel)
            for c in s.verbindungen:
                self.seite.setdefault(c.id, s)
        for s in anlage.blaetter:
            for v in s.symbole:
                if v.haupt and v.haupt[0] in self.wert:
                    self.wert[v.id] = self.wert[v.haupt[0]]
        self.klemme = klemme
        self.leiste_je_nr = leiste_je_nr

    def symbol(self, v):
        return self.projekt.symbole.get(v.symbol_id)

    def anschlussname(self, v, pin):
        """Anschlussname eines Pins (Typ-7-Satz mit dieser Nummer, Name über STR mit Alternativsatz und
        Optionsmakro); '' ohne Namen, None, wenn es den Pin nicht gibt."""
        d = self.symbol(v)
        if d is None:
            return None
        kand = [z for z in d.anschluesse() if z.pin == pin]
        z = next((z for z in kand if z.gilt(v.variante, v.optionen)), kand[0] if kand else None)
        if z is None:
            return None
        if not z.pin_name:
            return ""
        return text_makros(d.text(z.pin_name, v.alt_satz, v.texte_eigen), d, v.optionen, v.parameter)

    def gezeichnete_anschluesse(self, v):
        """Namen der Anschlüsse, die das Symbol in seiner Variante mit seinen Optionen zeigt."""
        d = self.symbol(v)
        if d is None:
            return []
        aus, gesehen = [], set()
        for z in d.anschluesse():
            if z.pin in gesehen or not z.gilt(v.variante, v.optionen):
                continue
            gesehen.add(z.pin)
            aus.append(text_makros(d.text(z.pin_name, v.alt_satz, v.texte_eigen), d, v.optionen, v.parameter)
                       if z.pin_name else "")
        return aus

    def ende(self, art, oid, pin):
        """Lesbares Verbindungsende: „1K1:A1“, „X1.3“, „Abzweig“ …"""
        k = self.wert.get(oid, "")
        if art == ENDE_SYMBOL:
            sv = self.symbol_je_id.get(oid)
            if sv is None:
                return f"?:{pin}"
            n = self.anschlussname(sv[1], pin)
            return f"{k or '?'}:{n if n else '#' + str(pin)}"
        if art == ENDE_LEITUNG:
            return "Abzweig"
        return k or "?"


# ---------------------------------------------------------------- Ausgabe

def baum_drucken(blk, tiefe=0):
    for k in blk.kinder:
        print("  " * tiefe + f"{k.tag} ({len(k.daten)} B)")
        baum_drucken(k, tiefe + 1)


def zusammenfassung(p):
    print(f"Kennung {p.kennung}, Prüfsummenfehler {len(p.pruefsummenfehler)}")
    print(f"Symbole {len(p.symbole)}, Bauteile {len(p.bauteile)}, Leitungsarten {len(p.leitungsarten)}")
    for a in p.anlagen:
        kz = Kennzeichen(p, a)
        print(f"\nAnlage {a.name} ({len(a.blaetter)} Blätter, {len(a.klemmleisten)} Klemmleisten)")
        for s in a.blaetter:
            print(f"  [{s.nummer_text}] {s.name} – {BLATTART.get(s.art, s.art)}: {len(s.symbole)} Symbole, "
                  f"{len(s.objekte)} Objekte, {len(s.verbindungen)} Verbindungen")
            print("     " + ", ".join(kz.wert.get(v.id, "?") or "?" for v in s.symbole))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    if "--baum" in sys.argv:
        with open(sys.argv[1], "rb") as f_:
            w, _, _ = lesen_baum(f_.read())
        baum_drucken(w)
    else:
        zusammenfassung(laden(sys.argv[1]))
