"""Tests des Elektroplanung-Imports mit einer selbst gebauten .epr-Datei (keine echten Projekte).

    python -m unittest tools/epr_import/test_epr_import.py

Der Test baut mit einem kleinen Blockschreiber ein Projekt: zwei Symboldefinitionen (Spule mit A1/A2,
Schließer mit Optionsnamen), eine Anlage mit Klemmleiste, Sammelschiene, einem Deckblatt und zwei
Schaltplanblättern mit Spule, Kontakt (Querverweis), Klemme, Verweispaar, Abzweig und Leitungen. Geprüft werden
der Leser (Längen, Komplement, Prüfsumme, mehrteilige Blöcke, Felder, Makros) und die Umsetzung in
QElectroTech-Operationen. Mit QET_BINARY=<QElectroTech> läuft zusätzlich der ganze Import.
"""
import base64
import os
import struct
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

HIER = Path(__file__).resolve().parent
sys.path.insert(0, str(HIER))
import epr as E  # noqa: E402
import epr_nach_qet as Q  # noqa: E402


# ---------------------------------------------------------------- Blockschreiber

def block(tag, daten=b"", *kinder, pruefsumme=None, kompl=None):
    n = len(daten)
    s = E.pruefsumme(daten) if pruefsumme is None else pruefsumme
    k = (n ^ 0xFFFF) if kompl is None else kompl
    return (b"\x99" + tag.encode("ascii") + struct.pack("<HH", n, k) + daten + struct.pack("<I", s)
            + b"".join(kinder) + b"\x99END")


def feld(groesse, **werte):
    b = bytearray(groesse)
    for off, v in werte.items():
        o = int(off[1:])
        if isinstance(v, bytes):
            b[o:o + len(v)] = v
        elif isinstance(v, float):
            b[o:o + 8] = struct.pack("<d", v)
        else:
            b[o:o + 4] = struct.pack("<i", v)
    return bytes(b)


def txt(s, laenge):
    return s.encode("cp1252")[:laenge - 1]


def kid(n):
    """Objektkennung: TDateTime eines Tags im Jahr 2026 plus n Sekunden."""
    return struct.pack("<d", 46000.0 + n / 86400)


def zeichen(typ, punkte, **extra):
    b = bytearray(80)
    for i, (x, y) in enumerate(punkte):
        struct.pack_into("<ii", b, 8 * i, x, y)
    b[60] = typ
    struct.pack_into("<i", b, 72, 0)
    struct.pack_into("<i", b, 76, -1)                  # Maske 0: gilt immer
    b[70] = 1                                          # ab Variante 0
    for off, v in extra.items():
        o = int(off[1:])
        if off.startswith("b"):
            b[o] = v
        else:
            struct.pack_into("<i", b, o, v)
    return bytes(b)


def symbol(nr, name, vorlage, saetze, texte, optionen=()):
    grs = b"".join(saetze)
    kinder = [block("GRS", grs), block("STR", b"".join(t.encode("cp1252") + b"\0" for t in texte))]
    for bit, n in optionen:
        kinder.append(block("OPT", struct.pack("<ii", 0, bit), block("STR", n.encode("cp1252"))))
    return block("SYM", feld(116, o0=txt(name, 40), o40=txt(vorlage, 40), o80=kid(nr)),
                 block("GRD", struct.pack("<ii", 200, 150), *kinder))


SPULE, SCHLIESSER = 1, 2
ANLAGE, BLATT0, BLATT1, BLATT2 = 10, 11, 12, 13


def vsy(nr, symbol_nr, pos, titel, zaehler=255, lage=0, optionen=0, owr=None):
    b = feld(160, o0=txt("Spule" if symbol_nr == SPULE else "Schließer", 40), o40=-60, o44=-20,
             o52=-60, o56=10, o64=pos[0], o68=pos[1], o96=kid(nr), o104=kid(symbol_nr), o92=optionen)
    b = bytearray(b)
    b[72] = lage
    struct.pack_into("<f", b, 76, 1.0)
    b[152] = zaehler
    kinder = [block("TIT", titel.encode("cp1252"))]
    if owr:
        kinder.append(block("OWR", kid(owr[0]) + kid(owr[1]) + kid(ANLAGE)))
    return block("VSY", bytes(b), *kinder)


def obj(nr, art, pos, titel=b"", **extra):
    b = bytearray(feld(64, o0=kid(nr), o8=-10, o12=-20, o24=pos[0], o28=pos[1], **extra))
    b[20] = art
    return block("OBJ", bytes(b), *([block("TIT", titel)] if titel else []))


def vbg(nr, von, nach, punkte, ltg=1):
    b = bytearray(feld(60, o8=kid(von[1]), o16=von[2], o24=kid(nach[1]), o32=nach[2], o40=kid(nr), o52=ltg))
    b[0], b[20] = von[0], nach[0]
    return block("VBG", bytes(b), *[block("VBP", struct.pack("<ii", *p)) for p in punkte])


def blatt(nr, nummer, art, name, *kinder):
    b = bytearray(feld(132, o0=txt(name, 51), o72=kid(nr), o80=kid(ANLAGE), o96=1830, o100=-1,
                       o104=46000.0 + nummer, o112=46010.0 + nummer))
    b[88], b[92] = art, 0
    struct.pack_into("<H", b, 93, nummer)
    return block("BLT", bytes(b), *kinder)


def fus():
    """Schriftfeld 15 mm hoch: senkrechte Linie bei 50 %, links waagerecht geteilt; links oben „Erstellt:“ und
    %Erstellt, links unten %Name, rechts %Projekt."""
    saetze = [zeichen(1, [(5000, 0), (5000, 10000)]), zeichen(1, [(0, 5000), (5000, 5000)]),
              zeichen(6, [(0, 0), (1500, 5000)], b16=2, o28=1, o36=1),
              zeichen(6, [(1500, 0), (5000, 5000)], b16=1, o28=2, o36=1),
              zeichen(6, [(0, 5000), (5000, 10000)], b16=0, o28=3, o36=1),
              zeichen(6, [(5000, 0), (10000, 10000)], b16=1, o28=4, o36=1)]
    return block("FUS", feld(16, o0=150), block("GRS", b"".join(saetze)),
                 block("STR", b"Erstellt:\0%Erstellt\0%Name\0%Projekt\0"))


def gruppen_tfi():
    """Gruppen.tfi mit Bauteilordner 30 („Relais“) und Hersteller 44 („Muster“)."""
    kopf = bytearray(0x20)
    struct.pack_into("<i", kopf, 0, 0x20)
    struct.pack_into("<i", kopf, 0x18, 2)
    saetze = b""
    for nr, art, name in ((30, 1, "Relais"), (44, 2, "Muster")):
        r = bytearray(74)
        struct.pack_into("<i", r, 0, 74)
        r[5:5 + len(name)] = name.encode("cp1252")
        r[46] = art
        struct.pack_into("<q", r, 66, nr)
        saetze += bytes(r)
    return bytes(kopf) + saetze


def projekt(schiene_auf_blatt2=False):
    spule = symbol(SPULE, "Relais", "%SK%R.%C", [
        zeichen(3, [(-60, -30), (60, -30), (60, 40), (-60, 40)]),
        zeichen(7, [(0, -60), (0, -30)], o16=2, o20=1),
        zeichen(7, [(0, 70), (0, 40)], o16=3, o20=2),
        zeichen(9, [(-145, -4)], b16=2, o28=3),
        zeichen(6, [(-32, -67), (-5, -41)], b16=2, o28=1, b32=1),
    ], ["A1", "A2", "%SK%R.%C"])
    schliesser = symbol(SCHLIESSER, "Schließer", "%SS%R.%C", [
        zeichen(1, [(-15, -35), (0, 20)]),
        zeichen(7, [(0, -68), (0, -31)], o16=2, o20=1),
        zeichen(7, [(0, 60), (0, 19)], o16=3, o20=2),
        zeichen(1, [(-30, 0), (-20, 0)], o72=1, o76=-2),          # nur mit Option 1 („Rastend“)
    ], ['%("Rastend";23;13)', "14"], optionen=[(1, "Rastend")])
    leiste = block("KLM", feld(88, o0=txt("Klemme 1", 40), o40=txt("X1", 24), o64=7),
                   block("KFO", feld(20, o0=kid(30), o8=kid(BLATT1), o16=1)))
    schiene = block("SMS", feld(76, o0=txt("L1", 32), o32=kid(40), o44=3), block("TIT", b"L1"))
    b1 = blatt(BLATT1, 1, 3, "Steuerung",
               vsy(20, SPULE, (500, 800), "%SK%R.%C", zaehler=1),
               vsy(21, SCHLIESSER, (900, 800), "", owr=(20, BLATT1), optionen=1),
               obj(30, 0, (500, 1200), b"%O%B.%C", o32=7, o36=1),
               obj(31, 1, (100, 400), o32=kid(40), o40=2000),
               obj(32, 2, (1500, 1000), b"%O", o32=kid(ANLAGE), o40=kid(BLATT2), o48=kid(33), o56=0),
               # Spule A2 -> Klemme (Ende auf dem Kreis 0,8 mm über der Klemme)
               vbg(50, (1, 20, 3), (5, 30, 0), [(500, 870), (500, 1192)]),
               # Spule A1 -> Sammelschiene (Ende 1 mm unter der Schiene)
               vbg(51, (1, 20, 2), (2, 31, 0), [(500, 740), (500, 410)]),
               # Kontakt 13 -> Verweis
               vbg(52, (1, 21, 2), (6, 32, 0), [(900, 732), (900, 600), (1500, 600), (1500, 1000)]),
               # Abzweig: Kontakt 14 -> auf Leitung 52
               vbg(53, (1, 21, 3), (3, 52, -1), [(900, 860), (1200, 860), (1200, 600)]),
               block("ZCN", zeichen(6, [(100, 1700), (600, 1750)]), block("STR", b"Hinweis")))
    b2 = blatt(BLATT2, 2, 3, "Weiter",
               obj(33, 2, (300, 1000), b"%O", o32=kid(ANLAGE), o40=kid(BLATT1), o48=kid(32), o56=1800),
               vsy(22, SPULE, (700, 1000), "%SK%R.%C", zaehler=1, lage=1),
               vbg(54, (6, 33, 0), (1, 22, 2), [(300, 1000), (760, 1000)]),
               *([obj(34, 1, (100, 300), o32=kid(40), o40=2000)] if schiene_auf_blatt2 else []))
    anlage = block("ANL", feld(204, o0=txt("Anlage 1", 55), o55=txt("A1", 11), o66=txt("Prüfer", 50),
                                o136=kid(ANLAGE), o152=2100, o156=2970, o160=50, o164=50, o168=200, o172=50,
                                o176=8, o180=50, o184=10, o188=8, o192=6, o200=10),
                   leiste, schiene, blatt(BLATT0, 0, 0, "Deckblatt"), b1, b2)
    ltg = block("LTG", feld(44, o0=txt("Leitung 1", 20), o20=150, o24=0x0000FF, o28=1, o36=1))
    btl = block("BTL", feld(232, o0=kid(60), o8=30, o16=44, o44=txt("Relais 24 V", 40), o84=txt("R24", 40),
                            o124=txt("4711", 40), o164=txt("I-1", 40)))
    prj = block("PRJ", feld(152, o0=txt("Testprojekt", 100), o120=46000.0, o136=46001.0),
                ltg, fus(), btl, spule, schliesser, anlage)
    return b"EP11" + prj


class Blockebene(unittest.TestCase):
    def test_baum_laengen_und_pruefsumme(self):
        w, kennung, fehler = E.lesen_baum(projekt())
        self.assertEqual(kennung, "EP11")
        self.assertEqual(fehler, [])
        prj = w.eins("PRJ")
        self.assertEqual(len(prj.alle("SYM")), 2)
        self.assertEqual(len(prj.eins("ANL").alle("BLT")), 3)

    def test_falsche_pruefsumme_wird_gemeldet(self):
        d = b"EP11" + block("PRJ", feld(152), pruefsumme=12345)
        _, _, fehler = E.lesen_baum(d)
        self.assertEqual(len(fehler), 1)

    def test_falsches_komplement_bricht_ab(self):
        with self.assertRaises(E.FormatFehler):
            E.lesen_baum(b"EP11" + block("PRJ", feld(152), kompl=0))

    def test_fremde_kennung(self):
        with self.assertRaises(E.FormatFehler):
            E.lesen_baum(b"XX11" + block("PRJ", feld(152)))

    def test_fehlendes_end(self):
        with self.assertRaises(E.FormatFehler):
            E.lesen_baum(b"EP11" + block("PRJ", feld(152))[:-4])

    @staticmethod
    def teile(tag, daten):
        """Mehrteiliger Block wie in einer echten EP16-Datei: je Teil Längenfeld (0xFFFF/Komplement 0, der letzte
        seine Länge), 4 Byte Teilkopf außerhalb von Länge und Prüfsumme (Teil, Anzahl, Länge des letzten Teils),
        Nutzdaten, Prüfsumme nur über die Nutzdaten; ein END für alle."""
        stuecke = [daten[i:i + 0xFFFF] for i in range(0, len(daten), 0xFFFF)]
        aus = b""
        for k, st in enumerate(stuecke, 1):
            n = len(st) if k == len(stuecke) else 0xFFFF
            aus += (b"\x99" + tag.encode() + struct.pack("<HH", n, n ^ 0xFFFF)
                    + bytes([k, len(stuecke)]) + struct.pack("<H", len(stuecke[-1])) + st
                    + struct.pack("<I", E.pruefsumme(st)))
        return aus

    def test_mehrteiliger_block(self):
        daten = bytes(range(256)) * 600 + b"abc"                     # 153 603 Byte -> 3 Teile
        d = b"EP16" + block("BLD", bytes(28), ) [:-4] + self.teile("JPG", daten) + b"\x99END" + b"\x99END"
        w, kennung, fehler = E.lesen_baum(d)
        jpg = w.eins("BLD").eins("JPG")
        self.assertEqual(kennung, "EP16")
        self.assertEqual(fehler, [])
        self.assertEqual(jpg.daten, daten)

    def test_mehrteiliger_block_falscher_teil(self):
        d = bytearray(b"EP16" + self.teile("JPG", bytes(70000)) + b"\x99END")
        d[4 + 4 + 4 + 4 + 0xFFFF + 4 + 8] = 3                         # zweiter Teilkopf: Teil 3 statt 2
        with self.assertRaises(E.FormatFehler):
            E.lesen_baum(bytes(d))


class Modell(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.p = E.Projekt(*E.lesen_baum(projekt()))
        cls.a = cls.p.anlagen[0]
        cls.kz = E.Kennzeichen(cls.p, cls.a)

    def test_felder(self):
        self.assertEqual(self.p.name, "Testprojekt")
        self.assertEqual(self.p.leitungsarten[1]["querschnitt"], 150)
        self.assertEqual(self.a.kuerzel, "A1")
        self.assertEqual([s.nummer for s in self.a.blaetter], [0, 1, 2])
        self.assertEqual([s.schaltplan for s in self.a.blaetter], [False, True, True])
        self.assertEqual(self.a.klemmleisten[0].kennzeichen, "X1")
        self.assertEqual(self.a.klemmleisten[0].nummer, 7)

    def test_kennzeichen(self):
        b1 = self.a.blaetter[1]
        spule, kontakt = b1.symbole
        self.assertEqual(self.kz.wert[spule.id], "1K1")
        self.assertEqual(self.kz.wert[kontakt.id], "1K1")             # Querverweis: Kennzeichen der Spule
        klemme = b1.objekte[0]
        self.assertEqual(self.kz.wert[klemme.id], "X1.1")
        self.assertEqual(self.kz.wert[b1.objekte[1].id], "L1")

    def test_anschlussnamen_mit_option(self):
        b1 = self.a.blaetter[1]
        spule, kontakt = b1.symbole
        self.assertEqual(self.kz.anschlussname(spule, 2), "A1")
        self.assertEqual(self.kz.anschlussname(kontakt, 2), "23")    # Option „Rastend“ gesetzt
        self.assertEqual(self.kz.ende(1, spule.id, 3), "1K1:A2")

    def test_makros(self):
        self.assertEqual(E.makros("%SK%R.%C", seite=7, zaehler=2), "7K2")
        self.assertEqual(E.makros("%O%B.%C", zaehler=3, eigentuemer="X1"), "X1.3")
        self.assertEqual(E.makros("%O%B.%C", zaehler=3, eigentuemer=""), "3")
        self.assertEqual(E.makros("-X2.%C+%P", zaehler=7, ort="W2"), "-X2.7+W2")

    def test_variantenregel(self):
        z = E.Zeichen(zeichen(1, [(0, 0), (1, 1)], o72=0, o76=-17, o68=2, b70=0))
        self.assertTrue(z.gilt(2, 0))
        self.assertFalse(z.gilt(2, 16))                               # Option 16 gesetzt: Satz entfällt
        self.assertFalse(z.gilt(1, 0))                                # Modus 0: nur Variante 2


class Umsetzung(unittest.TestCase):
    def test_operationen(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            u = Q.Umsetzung(p, tmp)
            plan = Q.Plan("Test", tmp, "Elektroplanung_Import")
            je_blatt, spaet = Q.aufbauen(p, plan, u)
            ops = [o for b in plan.blaetter for o in b.ops]
            self.assertEqual(len(plan.blaetter), 2)                    # Deckblatt nicht als Grafik
            self.assertEqual(u.stat["blatt_berechnet"], 1)
            titel = [o["title"] for o in ops if o["op"] == "set_folio_title"]
            self.assertEqual(titel, ["Steuerung", "Weiter"])
            labels = [o["label"] for o in ops if o["op"] == "set_label" and o["label"]]
            self.assertIn("1K1", labels)
            self.assertIn("2K1", labels)
            self.assertIn("X1.1", labels)
            leiter = [o for o in ops if o["op"] == "add_conductor"]
            self.assertEqual(len(leiter), 5)
            self.assertEqual(u.stat["ende_offen"], 0)
            links = [o for o in spaet if o["op"] == "link_elements"]
            self.assertEqual(len(links), 2)                            # Verweispaar + Kontakt -> Spule
            self.assertEqual([o["op"] for o in spaet if "strip" in o["op"]], ["add_terminal_strip", "add_to_strip"])
            self.assertEqual(next(o for o in spaet if o["op"] == "add_terminal_strip")["name"], "X1")
            # Abzweig läuft auf Leitung 52 bis zum Verweis weiter (QET verbindet nur an Anschlüssen)
            self.assertTrue(any(o["op"] == "set_conductor_path" for o in ops))
            # Leitungsart: Querschnitt 1,5 mm², rot
            props = {(o["property"], o["value"]) for o in ops if o["op"] == "set_conductor"}
            self.assertIn(("conductor_section", "1.5"), props)
            self.assertIn(("color", "#ff0000"), props)
            # Spule als Master, Kontakt als Slave; Anschlussnamen in der Bauteildatei
            pfade = {o["path"] for o in ops if o["op"] == "add_element"}
            arten = {}                     # Name -> {(Art, Anschlussnamen)}; die Spule gibt es zweimal
            for pf in pfade:
                r = ET.parse(Q.S.datei(pf)).getroot()
                arten.setdefault(r.find("names/name").text, set()).add(
                    (r.get("link_type"), tuple(sorted(t.get("name") for t in r.iter("terminal")))))
            self.assertEqual(arten["Relais"], {("master", ("A1", "A2")), ("simple", ("A1", "A2"))})
            self.assertEqual(arten["Schließer"], {("slave", ("14", "23"))})
            self.assertEqual({a for a, _ in arten["Klemme (Elektroplanung)"]}, {"terminal"})
            self.assertTrue(je_blatt[0][1])                            # Blatttext „Hinweis“

    def test_gedrehtes_symbol(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        v = p.anlagen[0].blaetter[2].symbole[0]
        self.assertEqual(v.drehung, 90)
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            u = Q.Umsetzung(p, tmp)
            bt = u.symbol_bauteil(p.anlagen[0], v, p.symbole[v.symbol_id], None)
            u1, x, y, r = bt.anschluesse[2]                            # A1 bei (0, -60) -> 90° rechts: (60, 0)
            self.assertEqual((round(x / Q.K), round(y / Q.K), r), (60, 0, "e"))

    def test_weg_anpassen(self):
        w = Q._anpassen([(0, 0), (0, 10), (20, 10)], (1, 0), (20, 11))
        self.assertEqual(w, [(1, 0), (1, 11), (20, 11)])

    def test_textzelle(self):
        self.assertEqual(Q.textzelle("=A1"), "'=A1")
        self.assertEqual(Q.textzelle("X1.1"), "X1.1")


class OffenePunkte(unittest.TestCase):
    """Schienen über Blätter, Hersteller, Schriftgröße, Schriftfeld, Kontaktzustand."""

    def test_schiene_ueber_blaetter_als_verweiskette(self):
        p = E.Projekt(*E.lesen_baum(projekt(schiene_auf_blatt2=True)))
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            u = Q.Umsetzung(p, tmp)
            plan = Q.Plan("Test", tmp, "Elektroplanung_Import")
            _, spaet = Q.aufbauen(p, plan, u)
            ops = [o for b in plan.blaetter for o in b.ops]
            self.assertEqual(u.stat["schienen_verknuepft"], 1)
            self.assertEqual(len([o for o in ops if o["op"] == "add_conductor"]), 5 + 2)
            links = [o for o in spaet if o["op"] == "link_elements"]
            self.assertEqual(len(links), 3)                            # Verweispaar, Schiene, Kontakt
            self.assertEqual(sum(1 for o in links if (o["folio"], o["to_folio"]) == (0, 1)), 2)
            arten = {ET.parse(Q.S.datei(o["path"])).getroot().get("link_type") for o in ops
                     if o["op"] == "add_element"}
            self.assertTrue({"next_report", "previous_report"} <= arten)
        p1 = E.Projekt(*E.lesen_baum(projekt()))                       # Schiene nur auf einem Blatt
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            self.assertEqual(Q.schienen_ketten(p1, Q.Umsetzung(p1, tmp))[0], [])

    def test_hersteller_aus_bibliothek(self):
        with tempfile.TemporaryDirectory() as tmp:
            quelle = os.path.join(tmp, "test.epr")
            with open(quelle, "wb") as f:
                f.write(projekt())
            p = E.laden(quelle)                                        # ohne Bibliothek nur die Nummern
            btl = p.bauteile[E.kennung(kid(60), 0)]
            self.assertEqual((btl.ordner_id, btl.hersteller_id), (30, 44))
            self.assertEqual(E.hersteller(p, btl), "")
            os.makedirs(os.path.join(tmp, "Datenbank"))
            with open(os.path.join(tmp, "Datenbank", "Gruppen.tfi"), "wb") as f:
                f.write(gruppen_tfi())
            p = E.laden(quelle)                                        # Ordner „Datenbank“ neben dem Projekt
            self.assertEqual(E.hersteller(p, btl), "Muster")
            self.assertEqual(E.bauteilordner(p, btl), "Relais")
            with open(os.path.join(tmp, "kaputt.tfi"), "wb") as f:
                f.write(gruppen_tfi()[:-3])
            self.assertEqual(E.gruppen_lesen(os.path.join(tmp, "kaputt.tfi")), {})

    def test_schriftgroesse_pixel_96_dpi(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        u = Q.Umsetzung(p, ".")
        # 10 „Pixel“ (Anleitung 2.1) = 10/96 Zoll = 2,646 mm = 10,58 px bei 4 px/mm
        self.assertAlmostEqual(u._em(10), 10 * 25.4 / 96 * 4, places=6)

    def test_schriftfeld_aus_fus(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        self.assertEqual(p.schriftfeld.hoehe, 150)
        u = Q.Umsetzung(p, ".")
        a = p.anlagen[0]
        s = a.blaetter[1]
        name = u.schriftfeld_fuer(a, Q.Rahmen(a, s))
        grid = ET.fromstring(u.vorlagen[name]).find("grid")
        self.assertEqual(grid.get("rows"), "30;30;")                  # 15 mm = 60 px, halbiert
        breite = (2970 - 50 - 50) * Q.K                                # Querformat
        self.assertEqual(grid.get("cols"), f"{round(Q.ZEILENKOPF + breite / 2)};r100%;")
        felder = {(f.get("row"), f.get("col")): f for f in grid.iter("field")}
        self.assertEqual(set(felder), {("0", "0"), ("1", "0"), ("0", "1")})
        oben = felder[("0", "0")]
        self.assertEqual(oben.get("displaylabel"), "true")
        self.assertEqual(oben.find("label/translation").text, "Erstellt")
        self.assertEqual(oben.find("value/translation").text, "%{epr_erstellt}")
        self.assertEqual(felder[("0", "1")].get("rowspan"), "1")
        self.assertEqual(felder[("0", "1")].find("value/translation").text, "%{epr_projekt}")
        self.assertEqual(felder[("1", "0")].find("value/translation").text, "%{title}")
        werte = Q.schriftfeld_variablen(p, a, s)
        iso = E.zeitpunkt(struct.pack("<d", 46001.0), 0)
        self.assertEqual(werte["epr_erstellt"], f"{iso[8:10]}.{iso[5:7]}.{iso[0:4]}")
        self.assertEqual((werte["epr_vor"], werte["epr_nach"], werte["epr_anzahl"]), ("0", "2", "3"))
        self.assertEqual(werte["epr_projekt"], "Testprojekt")
        # ohne Blatt davor/danach schreibt das Programm „---“
        self.assertEqual(Q.schriftfeld_variablen(p, a, a.blaetter[2])["epr_nach"], "---")
        self.assertEqual(Q.schriftfeld_variablen(p, a, a.blaetter[0])["epr_vor"], "---")
        # ein im ganzen Projekt leeres Makro (%Projekt ohne Projektnamen) entfällt aus der Vorlage
        xml, _ = Q.schriftfeld_aus_fus(p.schriftfeld, 1000, Q.ZEILENKOPF, u.schrift, leer=["Projekt"])
        self.assertNotIn("epr_projekt", xml)
        self.assertIn("%{title}", xml)
        qet = ('<project><diagram order="2" title="x"><properties><property show="1" name="epr_znr"/>'
               '</properties></diagram></project>')
        aus = Q.folio_eigenschaften(qet, {1: {"epr_znr": "Z-1"}})
        self.assertEqual(aus.count('name="epr_znr"'), 1)
        self.assertIn('<property show="1" name="epr_znr">Z-1</property>', aus)

    def test_kontaktzustand_aus_anschlussnamen(self):
        self.assertEqual(Q.kontakt_zustand(["11", "12"], "Kontakt"), ("NC", "anschluss"))
        self.assertEqual(Q.kontakt_zustand(["13", "14"], "Öffner"), ("NO", "anschluss"))
        self.assertEqual(Q.kontakt_zustand(["21", "22"], "Kontakt"), ("NC", "anschluss"))
        self.assertEqual(Q.kontakt_zustand(["12", "11", "14"], "Kontakt"), ("SW", "anschluss"))
        self.assertEqual(Q.kontakt_zustand(["1", "2"], "Öffner"), ("NC", "name"))      # Hauptkontakt
        self.assertEqual(Q.kontakt_zustand(["11", "14"], "Kontakt"), ("NO", "name"))   # nicht eindeutig
        # die Option schaltet die Anschlussnamen um (Anleitung 5.2.1): Schließer mit „Rastend“ -> 23/14
        p = E.Projekt(*E.lesen_baum(projekt()))
        kz = E.Kennzeichen(p, p.anlagen[0])
        kontakt = p.anlagen[0].blaetter[1].symbole[1]
        self.assertEqual(sorted(kz.gezeichnete_anschluesse(kontakt)), ["14", "23"])


class EP16(unittest.TestCase):
    """Befunde an einem EP16-Projekt mit Original-PDF (synthetisch nachgebildet, keine Kundendaten)."""

    def test_blatt_geaendert_ep16_bei_120(self):
        b = bytearray(feld(140, o104=46000.0, o112=46000.0, o120=46100.0))
        b[88] = 3
        s = E.Blatt(E.Block("BLT", bytes(b)), None)
        self.assertEqual(s.erstellt[:10], E.zeitpunkt(struct.pack("<d", 46000.0), 0)[:10])
        self.assertEqual(s.geaendert, E.zeitpunkt(struct.pack("<d", 46100.0), 0))
        b11 = bytearray(feld(132, o104=46000.0, o112=46050.0))                     # EP11: @112
        self.assertEqual(E.Blatt(E.Block("BLT", bytes(b11)), None).geaendert,
                         E.zeitpunkt(struct.pack("<d", 46050.0), 0))

    def test_eigene_texte_am_symbol(self):
        """VSY/ALT (Textnummer, 1) mit STR ersetzt einen Text der Definition nur an diesem Symbol."""
        alt = block("ALT", struct.pack("<ii", 1, 1), block("STR", b"1"))
        w, _, _ = E.lesen_baum(b"EP16" + vsy(70, SCHLIESSER, (0, 0), "", owr=None)[:-4] + alt + b"\x99END")
        v = E.Platziert(w.eins("VSY"))
        self.assertEqual(v.texte_eigen, {1: "1"})
        p = E.Projekt(*E.lesen_baum(projekt()))
        d = p.symbole[E.kennung(kid(SCHLIESSER), 0)]
        self.assertEqual(d.text(1, 0, v.texte_eigen), "1")
        self.assertEqual(d.text(2, 0, v.texte_eigen), "14")

    def test_drahtbeschriftung_versatz(self):
        bzd = block("BZD", feld(44, o0=-72, o4=79, o12=1077, o16=1109, o20=1067, o24=1109),
                    block("STR", b"(or)"))
        c = E.Verbindung(E.lesen_baum(b"EP16" + block("VBG", bytes(60), bzd))[0].eins("VBG"))
        self.assertEqual(c.beschriftung[0]["pos"], (1077, 1109))
        self.assertEqual(c.beschriftung[0]["versatz"], (-72, 79))

    def test_verweis_felder(self):
        b = bytearray(feld(64, o56=900))
        b[20], b[19], b[60] = 2, 1, 1
        o = E.Objekt(E.Block("OBJ", bytes(b)))
        self.assertTrue(o.kommend)
        self.assertTrue(o.text_senkrecht)
        self.assertEqual(o.richtung, 900)

    def test_bildfelder(self):
        z = E.Zeichen(zeichen(12, [(0, 0), (100, 50)], o16=7, b20=1, b21=2))
        self.assertTrue(z.rahmen)
        self.assertFalse(z.proportional)
        self.assertTrue(E.Zeichen(zeichen(12, [(0, 0), (1, 1)], b21=1)).proportional)

    def test_verweistext(self):
        self.assertEqual(Q.verweis_zeilen("%O", "X9-25", "12/4"), ("X9-25", "12/4"))
        self.assertEqual(Q.verweis_zeilen("%O (Motor)", "X9-24", "12/4"), ("X9-24", "12/4 (Motor)"))
        self.assertEqual(Q.verweis_zeilen("Schaltschrank", "", ""), ("Schaltschrank", ""))
        self.assertEqual(Q.verweis_zeilen("", "K1-A1", "3/2"), ("K1-A1", "3/2"))
        p = E.Projekt(*E.lesen_baum(projekt()))
        a = p.anlagen[0]
        kz = E.Kennzeichen(p, a)
        self.assertEqual(Q.klemme_text(kz, a.blaetter[1].objekte[0].id), "X1-1")   # Kennzeichen X1.1

    def test_querverweis_ganzzahlige_pfadbreite(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        a = p.anlagen[0]
        s = a.blaetter[1]
        # Querformat 2970 − 50 − 50 = 2870, 8 Pfade: 2870 // 8 = 358 (nicht 358,75)
        for x, pfad in ((2556, 8), (2550, 7), (452, 2), (1479, 4)):
            o = E.Objekt(E.Block("OBJ", feld(64, o24=x, o28=500)))
            self.assertEqual(Q.verweis_querverweis((None, o, s, 0, 0, a)), f"1/{pfad}", x)

    def test_verweispfeil_kommend(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            u = Q.Umsetzung(p, tmp)
            for innen, spitze in ((True, (0, 0)), (False, (0, -12))):
                bt = u.verweis_bauteil(900, not innen, innen)
                r = ET.parse(Q.S.datei(bt.pfad)).getroot()
                poly = r.find("description/polygon")
                pts = [(float(poly.get(f"x{i}")), float(poly.get(f"y{i}"))) for i in (1, 2, 3)]
                self.assertEqual(pts[1], spitze)                       # Spitze am Anschluss bzw. 3 mm davor
                self.assertIsNone(r.find("description/line"))

    def test_blatttext_gedreht_um_ecke(self):
        """Typ 6, 90°: das Rechteck ist das ungedrehte Feld, der Text läuft ab der linken oberen Ecke nach oben."""
        p = E.Projekt(*E.lesen_baum(projekt()))
        a = p.anlagen[0]
        u = Q.Umsetzung(p, ".")
        u.belegung = []
        rahmen = Q.Rahmen(a, a.blaetter[1])
        aus = u.text_im_rechteck_blatt("Antrieb A", (1715, 610), (1836, 667), 0, 90, rahmen)
        el = ET.fromstring(aus[0])
        x0, y0 = rahmen.p((1715, 610))
        self.assertEqual(el.get("rotation"), "270")
        self.assertGreaterEqual(float(el.get("x")) + Q.QET_RAND, x0 - 0.01)       # rechts der Ecke
        self.assertLessEqual(float(el.get("x")), x0 + (667 - 610) * Q.K)
        self.assertAlmostEqual(float(el.get("y")) - Q.QET_RAND, y0, delta=0.01)    # beginnt an der Ecke
        # ohne Deckel durch die Titelschrift: ein hohes Feld gibt größere Schrift als 10 „Pixel“
        gross = ET.fromstring(u.text_im_rechteck_blatt("X1", (0, 0), (300, 100), 0, 0, rahmen)[0])
        pt = float(gross.get("font").split(",")[1])
        self.assertGreater(pt, u._em(a.schrift_titel) * 0.75)

    def test_bild_gezogen_und_proportional(self):
        try:
            import io
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow fehlt")
        buf = io.BytesIO()
        Image.new("RGB", (40, 20), "white").save(buf, "JPEG")
        jpg = buf.getvalue()
        p = E.Projekt(*E.lesen_baum(projekt()))
        u = Q.Umsetzung(p, ".")
        gezogen = ET.fromstring(u.bild_xml(jpg, (0, 0), (100, 100), False, 1.5))
        bild = Image.open(io.BytesIO(base64.b64decode(gezogen.text)))
        self.assertEqual(bild.size, (40, 40))                         # auf das quadratische Rechteck gezogen
        self.assertEqual(gezogen.get("z"), "1.5000")
        prop = ET.fromstring(u.bild_xml(jpg, (0, 0), (100, 100), True))
        self.assertAlmostEqual(float(prop.get("size")), 2.5)          # 40 × 20 in 100 × 100: Breite füllt


class Restpunkte(unittest.TestCase):
    """Füllfarbe, Querverweise über QET-Formeln, kein Kontaktspiegel an der Spule (1.72.3)."""

    def test_fuellfarbe(self):
        grau = E.Zeichen(zeichen(3, [(0, 0), (1, 0), (1, 1), (0, 1)], b40=0x80, b41=0x80, b42=0x80))
        self.assertEqual(grau.fuellfarbe, (128, 128, 128))
        self.assertEqual(E.Zeichen(zeichen(5, [(0, 0), (1, 1)], b40=1)).fuellfarbe, (1, 0, 0))
        self.assertIsNone(E.Zeichen(zeichen(3, [(0, 0), (1, 1)])).fuellfarbe)
        self.assertEqual(Q.qet_fuellung((128, 128, 128)), "HTMLGrayGray")
        self.assertEqual(Q.qet_fuellung((1, 0, 0)), "black")
        self.assertIn(Q.qet_fuellung((255, 255, 164)), Q.QET_FUELLUNGEN)
        self.assertFalse(Q.qet_fuellung(None))
        self.assertEqual(Q._hex((128, 128, 128)), "#808080")
        sh = ET.fromstring(Q._shape("Polygon", [(0, 0), (1, 0), (1, 1)], "SolidLine", True, "#808080"))
        self.assertEqual(sh.find("brush").get("color"), "#808080")
        self.assertEqual(sh.find("pen").get("color"), "#000000")

    def test_querverweis_formeln(self):
        self.assertEqual(Q.XREF_FORMEL, "%=F/%c")
        self.assertEqual(Q.VERWEIS_FORMEL, "%F/%c")
        self.assertEqual(Q.verweis_rest("%O (Motor)"), " (Motor)")
        self.assertEqual(Q.verweis_rest("%O"), "")
        self.assertEqual(Q.verweis_rest("Hinweis"), "")

    def test_spule_ohne_kontaktspiegel_und_verweis_mit_querverweis(self):
        p = E.Projekt(*E.lesen_baum(projekt()))
        a = p.anlagen[0]
        spule = a.blaetter[1].symbole[0]
        with tempfile.TemporaryDirectory() as tmp, Q.S.nur_im_projekt(tmp):
            u = Q.Umsetzung(p, tmp)
            bt = u.symbol_bauteil(a, spule, p.symbole[spule.symbol_id], "master")
            dyn = ET.parse(Q.S.datei(bt.pfad)).getroot().findall("description/dynamic_text")
            self.assertEqual(dyn[0].get("text_from"), "CompositeText")      # kein Kontaktspiegel in QET
            self.assertEqual(dyn[0].findtext("composite_text"), "%{label}")
            bt = u.symbol_bauteil(a, spule, p.symbole[spule.symbol_id], None)
            dyn = ET.parse(Q.S.datei(bt.pfad)).getroot().findall("description/dynamic_text")
            self.assertEqual(dyn[0].findtext("info_name"), "label")
            vb = u.verweis_bauteil(900, True, False, (" (Motor)", 7.0))
            dyn = ET.parse(Q.S.datei(vb.pfad)).getroot().findall("description/dynamic_text")
            self.assertEqual(dyn[0].findtext("composite_text"), "%{label} (Motor)")
            plan = Q.Plan("Test", tmp, "Elektroplanung_Import")
            Q.aufbauen(p, plan, u)
            lagen = [o for o in plan.lagen if o["op"] == "set_element_text" and o["index"] == 0
                     and o["property"] == "y"]
            self.assertTrue(lagen)                                    # Querverweistexte der beiden Verweise

    def test_fuellgrad(self):
        self.assertAlmostEqual(Q.FUELLGRAD, 0.95)


@unittest.skipUnless(os.environ.get("QET_BINARY") and os.path.isfile(os.environ["QET_BINARY"]),
                     "QET_BINARY nicht gesetzt: kein ganzer Import")
class GanzerImport(unittest.TestCase):
    def test_import(self):
        with tempfile.TemporaryDirectory() as tmp:
            quelle = os.path.join(tmp, "test.epr")
            with open(quelle, "wb") as f:
                f.write(projekt())
            ziel = os.path.join(tmp, "QET", "test.qet")
            Q.umsetzen(quelle, ziel)
            with open(ziel, encoding="utf-8") as f:
                s = f.read()
            self.assertEqual(s.count("<diagram "), 2)
            self.assertEqual(s.count("<conductor "), 5)
            self.assertIn("<terminal_strip_data", s)
            for endung in ("_Geraete.csv", "_Verbindungen.csv", "_offene_Fragen.txt"):
                self.assertTrue(os.path.isfile(ziel[:-4] + endung))


if __name__ == "__main__":
    unittest.main()
