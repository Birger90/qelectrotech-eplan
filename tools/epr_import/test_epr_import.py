"""Tests des Elektroplanung-Imports mit einer selbst gebauten .epr-Datei (keine echten Projekte).

    python -m unittest tools/epr_import/test_epr_import.py

Der Test baut mit einem kleinen Blockschreiber ein Projekt: zwei Symboldefinitionen (Spule mit A1/A2,
Schließer mit Optionsnamen), eine Anlage mit Klemmleiste, Sammelschiene, einem Deckblatt und zwei
Schaltplanblättern mit Spule, Kontakt (Querverweis), Klemme, Verweispaar, Abzweig und Leitungen. Geprüft werden
der Leser (Längen, Komplement, Prüfsumme, mehrteilige Blöcke, Felder, Makros) und die Umsetzung in
QElectroTech-Operationen. Mit QET_BINARY=<QElectroTech> läuft zusätzlich der ganze Import.
"""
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
    b = bytearray(feld(132, o0=txt(name, 51), o72=kid(nr), o80=kid(ANLAGE), o96=1830, o100=-1))
    b[88], b[92] = art, 0
    struct.pack_into("<H", b, 93, nummer)
    return block("BLT", bytes(b), *kinder)


def projekt():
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
               vbg(54, (6, 33, 0), (1, 22, 2), [(300, 1000), (760, 1000)]))
    anlage = block("ANL", feld(204, o0=txt("Anlage 1", 55), o55=txt("A1", 11), o66=txt("Prüfer", 50),
                                o136=kid(ANLAGE), o152=2100, o156=2970, o160=50, o164=50, o168=200, o172=50,
                                o176=8, o180=50, o184=10, o188=8, o192=6, o200=10),
                   leiste, schiene, blatt(BLATT0, 0, 0, "Deckblatt"), b1, b2)
    ltg = block("LTG", feld(44, o0=txt("Leitung 1", 20), o20=150, o24=0x0000FF, o28=1, o36=1))
    btl = block("BTL", feld(232, o0=kid(60), o44=txt("Relais 24 V", 40), o84=txt("R24", 40),
                            o124=txt("4711", 40), o164=txt("I-1", 40)))
    prj = block("PRJ", feld(152, o0=txt("Testprojekt", 100), o120=46000.0, o136=46001.0),
                ltg, btl, spule, schliesser, anlage)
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

    def test_mehrteiliger_block(self):
        teil1 = bytes([1, 2]) + struct.pack("<H", 3) + bytes(range(256)) * 255 + bytes(251)
        self.assertEqual(len(teil1), 0xFFFF)
        kopf = b"\x99JPG" + struct.pack("<HH", 0xFFFF, 0) + teil1 + struct.pack("<I", E.pruefsumme(teil1))
        rest = b"abc"
        kopf2 = b"\x99JPG" + struct.pack("<HH", 3, 3 ^ 0xFFFF) + rest + struct.pack("<I", E.pruefsumme(rest))
        d = b"EP16" + b"\x99BLD" + struct.pack("<HH", 28, 28 ^ 0xFFFF) + bytes(28) + struct.pack("<I", 0) \
            + kopf + kopf2 + b"\x99END" + b"\x99END"
        w, kennung, fehler = E.lesen_baum(d)
        jpg = w.eins("BLD").eins("JPG")
        self.assertEqual(kennung, "EP16")
        self.assertEqual(len(jpg.daten), 0xFFFF - 4 + 3)
        self.assertTrue(jpg.daten.endswith(b"abc"))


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
