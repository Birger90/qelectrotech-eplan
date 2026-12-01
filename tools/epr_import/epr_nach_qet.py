"""Elektroplanung-Projekt (.epr) -> bearbeitbares QElectroTech-Projekt.

    python epr_nach_qet.py <projekt.epr> [ziel.qet] [--pdf] [--collection] [--datenbank=<Ordner>]

Auch über Datei > Importieren > Elektroplanung (.epr) (QET-Dialog; die FORTSCHRITT-Zeilen speisen den Balken).

Übersetzung (Format: FORMATBESCHREIBUNG_EPR.md, Leser: epr.py):
- je Schaltplanblatt (BLT Art 3) ein Folio mit Name, Nummer, Anlage (=) und Ort (+) im Schriftfeld; berechnete
  Blätter (Deckblatt, Inhalt, Querverweise, Klemmenplan, Stückliste …) entstehen in QET aus den Auswertungen und
  werden nur gemeldet. Rahmen: Strompfade der Anlage als Spalten, Maßstab 4 px je mm (Modul 2,5 mm = 10 px).
- jedes platzierte Symbol (VSY) wird ein Bauteil mit der Grafik seiner Definition (SYM/GRD/GRS: Linien,
  Bézierkurven, Vier-/Dreiecke, Ellipsen, Texte) in seiner Variante, mit seinen Optionen und Alternativtexten,
  gedreht/gespiegelt (VSY @72) und skaliert (VSY @76), und mit den Anschlüssen (Typ 7) samt Namen.
  Kennzeichen aus dem Titel mit aufgelösten Makros; Kontakte mit Querverweis (OWR) werden Slave ihres
  Hauptsymbols (Master), Wert (WRT) und Funktionstext (FKT) als Elementinformation, Artikel (BTL) dazu.
- Leitungen (VBG/VBP) als QET-Leiter auf dem gezeichneten Weg zwischen den Anschlüssen. Ein Abzweig (Ende auf einer
  anderen Leitung) und ein Anschluss an eine Sammelschiene laufen wie in QET üblich auf der anderen Leitung bis zu
  deren Anschluss weiter; QET zeichnet den Abzweigpunkt. Leitungsart (LTG) gibt Farbe, Querschnitt und Strichart,
  die Drahtbeschriftung (BZD) wird Blatttext und, wenn eindeutig, Leiternummer.
- Klemmen (OBJ Art 0) als QET-Klemmen in ihrer Klemmleiste (KLM, Reihenfolge KFO), Sammelschienen (Art 1) als
  Schiene mit Anschluss, Verweise (Art 2) als verknüpfte Folio-Verweise (Gegenverweis @48), Zeichnungen (ZCN) als
  Blattgrafik und -text, Bilder (BLD/JPG) als Blattbild.
Daneben <ziel>_Geraete.csv, <ziel>_Verbindungen.csv und <ziel>_offene_Fragen.txt (alles, was die Datei nicht
sicher hergibt). Die Bauteile leben nur im Projekt (planvorlagen/symbole.nur_im_projekt); mit --collection bleiben
sie in der Firmensammlung (Elektroplanung-Import/).
"""
import base64
import collections
import csv
import functools
import hashlib
import html
import math
import os
import re
import shutil
import struct
import sys
import tempfile
import uuid

HIER = os.path.dirname(os.path.abspath(__file__))
EPLAN = os.path.join(HIER, "..", "eplan_import")
sys.path.insert(0, HIER)
sys.path.insert(0, EPLAN)
sys.path.insert(0, os.path.join(EPLAN, "eplan_zw1"))

import epr as E                                                # noqa: E402
from planvorlagen import Plan                                  # noqa: E402
from planvorlagen import symbole as S                         # noqa: E402

ORDNER = "Elektroplanung-Import"            # erzeugte Bauteile (company://…), mit --collection dauerhaft
K = 0.4                                     # px je 1/10 mm: 4 px/mm (docs/mm-scale.md, 10-px-Raster = 2,5 mm)
RAND = 5.0                                  # Diagram::margin: Rahmen beginnt bei Szene (5, 5)
ZEILENKOPF = 20.0                           # Breite der (ausgeblendeten) Zeilenleiste, zählt im Rahmen mit
SPALTENKOPF = 20.0                          # Höhe der Spaltenleiste (QET, fest)
QET_RAND = 4.0                              # Innenrand eines QGraphicsTextItem (Kennzeichen, Blatttexte)
KREIS = 8                                   # Anschluss-/Klemmenkreis 0,8 mm: Leitungen enden auf ihm
PIXEL_MM = 25.4 / 96                        # Schriftgrößen der Anlage („Pixel“) -> mm, 96 dpi (Original-PDF)
# Ein eingepasster Text (Symbol- und Blatttext Typ 6) füllt sein Feld im Original zu 90–100 %, im Mittel 95 % der
# begrenzenden Richtung (Original-PDF eines EP16-Projekts: z. B. 25,4 von 26,6 mm Breite)
FUELLGRAD = 0.95
SCHRIFT_VORGABE = "Times New Roman"         # Anleitung 2.1: ohne Projektschrift Times New Roman
SCHRIFTFELD = "Elektroplanung_Import"
TITELBLOECKE = os.environ.get("QET_TITLEBLOCKS_DIR") or (
    os.path.join(os.environ.get("APPDATA") or os.path.join(os.path.expanduser("~"), "AppData", "Roaming"),
                 "QElectroTech", "QElectroTech", "titleblocks") if os.name == "nt"
    else os.path.join(os.path.expanduser("~"), "Library", "Application Support", "QElectroTech", "QElectroTech",
                      "titleblocks") if sys.platform == "darwin"
    else os.path.join(os.path.expanduser("~"), ".local", "share", "QElectroTech", "QElectroTech", "titleblocks"))
STRICH = {0: "normal", 1: "dashed", 2: "dashdotted", 3: "dotted"}       # eingebaute Stifte 0–3 (SIT)
BLATT_STRICH = {0: "SolidLine", 1: "DashLine", 2: "DashDotLine", 3: "DotLine"}
# Füllfarben, die ein QET-Bauteil kennt (CustomElementGraphicPart, HTML-Farbnamen); Zeichensätze mit eigener Füllfarbe
# (@40) bekommen die nächstliegende
QET_FUELLUNGEN = {
    "HTMLPinkPink": (255, 192, 203), "HTMLPinkLightPink": (255, 182, 193), "HTMLPinkHotPink": (255, 105, 180),
    "HTMLPinkDeepPink": (255, 20, 147), "HTMLPinkPaleVioletRed": (219, 112, 147), "HTMLPinkMediumVioletRed": (199,
    21, 133), "HTMLRedLightSalmon": (255, 160, 122), "HTMLRedSalmon": (250, 128, 114), "HTMLRedDarkSalmon": (233,
    150, 122), "HTMLRedLightCoral": (240, 128, 128), "HTMLRedIndianRed": (205, 92, 92), "HTMLRedCrimson": (220, 20,
    60), "HTMLRedFirebrick": (178, 34, 34), "HTMLRedDarkRed": (139, 0, 0), "HTMLRedRed": (255, 0, 0),
    "HTMLOrangeOrangeRed": (255, 69, 0), "HTMLOrangeTomato": (255, 99, 71), "HTMLOrangeCoral": (255, 127, 80),
    "HTMLOrangeDarkOrange": (255, 140, 0), "HTMLOrangeOrange": (255, 165, 0), "HTMLYellowYellow": (255, 255, 0),
    "HTMLYellowLightYellow": (255, 255, 224), "HTMLYellowLemonChiffon": (255, 250, 205),
    "HTMLYellowLightGoldenrodYellow": (250, 250, 210), "HTMLYellowPapayaWhip": (255, 239, 213),
    "HTMLYellowMoccasin": (255, 228, 181), "HTMLYellowPeachPuff": (255, 218, 185), "HTMLYellowPaleGoldenrod": (238,
    232, 170), "HTMLYellowKhaki": (240, 230, 140), "HTMLYellowDarkKhaki": (189, 183, 107), "HTMLYellowGold": (255,
    215, 0), "HTMLBrownCornsilk": (255, 248, 220), "HTMLBrownBlanchedAlmond": (255, 235, 205), "HTMLBrownBisque":
    (255, 228, 196), "HTMLBrownNavajoWhite": (255, 222, 173), "HTMLBrownWheat": (245, 222, 179),
    "HTMLBrownBurlywood": (222, 184, 135), "HTMLBrownTan": (210, 180, 140), "HTMLBrownRosyBrown": (188, 143, 143),
    "HTMLBrownSandyBrown": (244, 164, 96), "HTMLBrownGoldenrod": (218, 165, 32), "HTMLBrownDarkGoldenrod": (184,
    134, 11), "HTMLBrownPeru": (205, 133, 63), "HTMLBrownChocolate": (210, 105, 30), "HTMLBrownSaddleBrown": (139,
    69, 19), "HTMLBrownSienna": (160, 82, 45), "HTMLBrownBrown": (165, 42, 42), "HTMLBrownMaroon": (128, 0, 0),
    "HTMLGreenDarkOliveGreen": (85, 107, 47), "HTMLGreenOlive": (128, 128, 0), "HTMLGreenOliveDrab": (107, 142, 35),
    "HTMLGreenYellowGreen": (154, 205, 50), "HTMLGreenLimeGreen": (50, 205, 50), "HTMLGreenLime": (0, 255, 0),
    "HTMLGreenLawnGreen": (124, 252, 0), "HTMLGreenChartreuse": (127, 255, 0), "HTMLGreenGreenYellow": (173, 255,
    47), "HTMLGreenSpringGreen": (0, 255, 127), "HTMLGreenMediumSpringGreen": (0, 250, 154), "HTMLGreenLightGreen":
    (144, 238, 144), "HTMLGreenPaleGreen": (152, 251, 152), "HTMLGreenDarkSeaGreen": (143, 188, 143),
    "HTMLGreenMediumAquamarine": (102, 205, 170), "HTMLGreenMediumSeaGreen": (60, 179, 113), "HTMLGreenSeaGreen":
    (46, 139, 87), "HTMLGreenForestGreen": (34, 139, 34), "HTMLGreenGreen": (0, 128, 0), "HTMLGreenDarkGreen": (0,
    100, 0), "HTMLCyanAqua": (0, 255, 255), "HTMLCyanCyan": (0, 255, 255), "HTMLCyanLightCyan": (224, 255, 255),
    "HTMLCyanPaleTurquoise": (175, 238, 238), "HTMLCyanAquamarine": (127, 255, 212), "HTMLCyanTurquoise": (64, 224,
    208), "HTMLCyanMediumTurquoise": (72, 209, 204), "HTMLCyanDarkTurquoise": (0, 206, 209),
    "HTMLCyanLightSeaGreen": (32, 178, 170), "HTMLCyanCadetBlue": (95, 158, 160), "HTMLCyanDarkCyan": (0, 139, 139),
    "HTMLCyanTeal": (0, 128, 128), "HTMLBlueLightSteelBlue": (176, 196, 222), "HTMLBluePowderBlue": (176, 224, 230),
    "HTMLBlueLightBlue": (173, 216, 230), "HTMLBlueSkyBlue": (135, 206, 235), "HTMLBlueLightSkyBlue": (135, 206,
    250), "HTMLBlueDeepSkyBlue": (0, 191, 255), "HTMLBlueDodgerBlue": (30, 144, 255), "HTMLBlueCornflowerBlue":
    (100, 149, 237), "HTMLBlueSteelBlue": (70, 130, 180), "HTMLBlueRoyalBlue": (65, 105, 225), "HTMLBlueBlue": (0,
    0, 255), "HTMLBlueMediumBlue": (0, 0, 205), "HTMLBlueDarkBlue": (0, 0, 139), "HTMLBlueNavy": (0, 0, 128),
    "HTMLBlueMidnightBlue": (25, 25, 112), "HTMLPurpleLavender": (230, 230, 250), "HTMLPurpleThistle": (216, 191,
    216), "HTMLPurplePlum": (221, 160, 221), "HTMLPurpleViolet": (238, 130, 238), "HTMLPurpleOrchid": (218, 112,
    214), "HTMLPurpleFuchsia": (255, 0, 255), "HTMLPurpleMagenta": (255, 0, 255), "HTMLPurpleMediumOrchid": (186,
    85, 211), "HTMLPurpleMediumPurple": (147, 112, 219), "HTMLPurpleBlueViolet": (138, 43, 226),
    "HTMLPurpleDarkViolet": (148, 0, 211), "HTMLPurpleDarkOrchid": (153, 50, 204), "HTMLPurpleDarkMagenta": (139, 0,
    139), "HTMLPurplePurple": (128, 0, 128), "HTMLPurpleIndigo": (75, 0, 130), "HTMLPurpleDarkSlateBlue": (72, 61,
    139), "HTMLPurpleSlateBlue": (106, 90, 205), "HTMLPurpleMediumSlateBlue": (123, 104, 238), "HTMLWhiteWhite":
    (255, 255, 255), "HTMLWhiteSnow": (255, 250, 250), "HTMLWhiteHoneydew": (240, 255, 240), "HTMLWhiteMintCream":
    (245, 255, 250), "HTMLWhiteAzure": (240, 255, 255), "HTMLWhiteAliceBlue": (240, 248, 255),
    "HTMLWhiteGhostWhite": (248, 248, 255), "HTMLWhiteWhiteSmoke": (245, 245, 245), "HTMLWhiteSeashell": (255, 245,
    238), "HTMLWhiteBeige": (245, 245, 220), "HTMLWhiteOldLace": (253, 245, 230), "HTMLWhiteFloralWhite": (255, 250,
    240), "HTMLWhiteIvory": (255, 255, 240), "HTMLWhiteAntiqueWhite": (250, 235, 215), "HTMLWhiteLinen": (250, 240,
    230), "HTMLWhiteLavenderBlush": (255, 240, 245), "HTMLWhiteMistyRose": (255, 228, 225), "HTMLGrayGainsboro":
    (220, 220, 220), "HTMLGrayLightGray": (211, 211, 211), "HTMLGraySilver": (192, 192, 192), "HTMLGrayDarkGray":
    (169, 169, 169), "HTMLGrayGray": (128, 128, 128), "HTMLGrayDimGray": (105, 105, 105), "HTMLGrayLightSlateGray":
    (119, 136, 153), "HTMLGraySlateGray": (112, 128, 144), "HTMLGrayDarkSlateGray": (47, 79, 79), "HTMLGrayBlack":
    (0, 0, 0)}


def _fortschritt(prozent, schritt):
    print(f"FORTSCHRITT {int(prozent)} {schritt}", flush=True)


def _f(v):
    return f"{v:.2f}".rstrip("0").rstrip(".") if abs(v) >= 0.005 else "0"


# ---------------------------------------------------------------- Schrift

class Schrift:
    """Schriftart und Laufweiten (fontTools, wenn die Schriftdatei da ist; sonst 0,5 Geviert je Zeichen) für
    Ausrichtung und Einpassen in Textrechtecke."""

    DATEIEN = {"times new roman": "times.ttf", "arial": "arial.ttf", "tahoma": "tahoma.ttf",
               "courier new": "cour.ttf", "verdana": "verdana.ttf", "liberation sans": "LiberationSans-Regular.ttf"}

    def __init__(self, familie):
        self.familie = familie or SCHRIFT_VORGABE
        self.weiten, self.ober, self.unter = {}, 0.891, 0.216
        datei = self._datei()
        if datei:
            try:
                from fontTools.ttLib import TTFont
                f = TTFont(datei, lazy=True)
                upm, hm = f["head"].unitsPerEm, f["hmtx"]
                self.weiten = {cp: hm[g][0] / upm for cp, g in f.getBestCmap().items()}
                self.ober, self.unter = f["hhea"].ascent / upm, -f["hhea"].descent / upm
            except Exception:                        # fontTools fehlt oder Datei unlesbar: Näherung
                self.weiten = {}

    def _datei(self):
        name = self.DATEIEN.get(self.familie.lower(), self.familie.replace(" ", "") + ".ttf")
        for ordner in (os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts"),
                       os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "Windows", "Fonts"),
                       "/usr/share/fonts/truetype/msttcorefonts", "/Library/Fonts"):
            p = os.path.join(ordner, name)
            if os.path.isfile(p):
                return p
        return None

    def breite(self, text, em):
        if not self.weiten:
            return 0.5 * em * len(text)
        vorgabe = self.weiten.get(ord("n"), 0.5)
        return sum(self.weiten.get(ord(c), vorgabe) for c in text) * em

    @property
    def zelle(self):
        return self.ober + self.unter

    def font(self, em_px):
        """QFont-Text; QET rechnet 96 dpi: pt = px · 0,75."""
        pt = max(1.0, em_px * 0.75)
        return f"{self.familie},{_f(pt)},-1,5,50,0,0,0,0,0,Regular"


# ---------------------------------------------------------------- Bauteile (.elmt)

class Zeichner:
    """Sammelt die Teile eines QET-Bauteils in px relativ zum Einfügepunkt."""

    def __init__(self, schrift):
        self.schrift, self.teile, self.dyn = schrift, [], []
        self.xs, self.ys = [0.0], [0.0]
        self.anschluesse = []
        self.textrechtecke = []                     # feste Texte (links, oben, rechts, unten), lokal

    def _p(self, x, y):
        self.xs.append(x)
        self.ys.append(y)

    @staticmethod
    def stil(strich="normal", gefuellt=False, staerke="thin"):
        """gefuellt: False, True (schwarz) oder ein QET-Füllname (qet_fuellung)."""
        fuellung = gefuellt if isinstance(gefuellt, str) else ("black" if gefuellt else "none")
        return f"line-style:{strich};line-weight:{staerke};filling:{fuellung};color:black"

    def linie(self, a, b, strich="normal", staerke="thin"):
        self._p(*a)
        self._p(*b)
        self.teile.append(f'<line x1="{_f(a[0])}" y1="{_f(a[1])}" x2="{_f(b[0])}" y2="{_f(b[1])}" length1="1.5" '
                          f'length2="1.5" end1="none" end2="none" style="{self.stil(strich, staerke=staerke)}" '
                          f'antialias="true"/>')

    def polygon(self, pts, geschlossen, gefuellt=False, strich="normal"):
        for p in pts:
            self._p(*p)
        attr = " ".join(f'x{i + 1}="{_f(x)}" y{i + 1}="{_f(y)}"' for i, (x, y) in enumerate(pts))
        self.teile.append(f'<polygon {attr} closed="{"true" if geschlossen else "false"}" antialias="true" '
                          f'style="{self.stil(strich, gefuellt if geschlossen else False)}"/>')

    def ellipse(self, x0, y0, x1, y1, gefuellt=False, strich="normal"):
        x0, x1 = sorted((x0, x1))
        y0, y1 = sorted((y0, y1))
        self._p(x0, y0)
        self._p(x1, y1)
        self.teile.append(f'<ellipse x="{_f(x0)}" y="{_f(y0)}" width="{_f(x1 - x0)}" height="{_f(y1 - y0)}" '
                          f'style="{self.stil(strich, gefuellt)}" antialias="true"/>')

    def text(self, t, x, y, drehung, spalte, em):
        """Fester Text, (x, y) = Grundlinie links bzw. Mitte/rechts (anchor="alignment")."""
        ausr = ('', ' Halignment="AlignHCenter" anchor="alignment"', ' Halignment="AlignRight" anchor="alignment"')
        w = self.schrift.breite(t, em)
        self._p(x - w * (0, 0.5, 1)[spalte], y - em)
        self._p(x + w * (1, 0.5, 0)[spalte], y + em * 0.3)
        a = math.radians(drehung % 360)              # QET dreht im Uhrzeigersinn um den Grundlinienpunkt
        c_, s_ = math.cos(a), math.sin(a)
        l0 = -w * (0, 0.5, 1)[spalte]
        ecken = [(cx * c_ - cy * s_ + x, cx * s_ + cy * c_ + y)
                 for cx in (l0, l0 + w) for cy in (-self.schrift.ober * em, self.schrift.unter * em)]
        self.textrechtecke.append((min(e[0] for e in ecken), min(e[1] for e in ecken),
                                   max(e[0] for e in ecken), max(e[1] for e in ecken)))
        self.teile.append(f'<text text="{html.escape(t, quote=True)}" x="{_f(x)}" y="{_f(y)}" '
                          f'rotation="{_f(drehung % 360)}"{ausr[spalte]} font="{self.schrift.font(em)}" '
                          f'color="#000000"/>')

    def anschluss(self, name, x, y, richtung, kennung):
        u = uuid.uuid5(uuid.NAMESPACE_URL, kennung)
        self._p(x, y)
        self.anschluesse.append(f'<terminal uuid="{{{u}}}" name="{html.escape(name, quote=True)}" x="{_f(x)}" '
                                f'y="{_f(y)}" orientation="{richtung}" type="Generic"/>')
        return "{" + str(u) + "}"

    def info_text(self, info, x, y, spalte, em, kennung, komposit=None):
        """Elementinformation als Text (dynamic_text); Lage = linke obere Ecke des Textfelds. komposit: statt der
        Information ein zusammengesetzter Text („%{label}“ …); QET hängt dann keinen Kontaktspiegel an."""
        u = uuid.uuid5(uuid.NAMESPACE_URL, kennung + "/" + info)
        halign = ("AlignLeft", "AlignHCenter", "AlignRight")[spalte]
        quelle = (f'text_from="CompositeText" uuid="{{{u}}}" font="{self.schrift.font(em)}"><text></text>'
                  f'<composite_text>{html.escape(komposit)}</composite_text>' if komposit is not None else
                  f'text_from="ElementInfo" uuid="{{{u}}}" font="{self.schrift.font(em)}"><text></text>'
                  f'<info_name>{info}</info_name>')
        self.dyn.append(f'<dynamic_text x="{_f(x)}" y="{_f(y)}" z="3" text_width="-1" Halignment="{halign}" '
                        f'Valignment="AlignTop" frame="false" rotation="0" keep_visual_rotation="false" '
                        + quelle + '</dynamic_text>')
        return len(self.dyn) - 1

    def xml(self, name, link_type="simple", art=None, beschreibung="Aus Elektroplanung übernommen"):
        x0 = math.floor(min(self.xs) / 10) * 10 - 10
        x1 = math.ceil(max(self.xs) / 10) * 10 + 10
        y0 = math.floor(min(self.ys) / 10) * 10 - 10
        y1 = math.ceil(max(self.ys) / 10) * 10 + 10
        u = uuid.uuid5(uuid.NAMESPACE_URL, "epr/" + name + "/" + "".join(self.teile + self.anschluesse))
        kind = ""
        if art:
            kind = "    <kindInformations>" + "".join(
                f'<kindInformation name="{k}">{html.escape(v)}</kindInformation>' for k, v in art) + \
                "</kindInformations>\n"
        n = html.escape(name)
        return (f'<definition version="0.100.0" type="element" link_type="{link_type}" width="{x1 - x0}" '
                f'height="{y1 - y0}" hotspot_x="{-x0}" hotspot_y="{-y0}">\n'
                f'    <uuid uuid="{{{u}}}"/>\n    <names>\n        <name lang="de">{n}</name>\n'
                f'        <name lang="en">{n}</name>\n    </names>\n{kind}'
                f'    <informations>{html.escape(beschreibung)}</informations>\n    <description>\n        '
                + "\n        ".join(self.teile + self.anschluesse + self.dyn) + "\n    </description>\n</definition>\n")


class Bauteil:
    """Ein geschriebenes Bauteil: Pfad, Anschlüsse {Schlüssel: (uuid, x, y, Richtung)}, Index der Infotexte."""

    def __init__(self, pfad, anschluesse, infotexte, textrechtecke=()):
        self.pfad, self.anschluesse, self.infotexte = pfad, anschluesse, infotexte
        self.textrechtecke = list(textrechtecke)


def _dateiname(t):
    return re.sub(r"[^A-Za-z0-9ÄÖÜäöüß_+-]+", "_", t).strip("_")[:40] or "Symbol"


def _richtung(dx, dy, vorgabe="s"):
    if dx == 0 and dy == 0:
        return vorgabe
    if abs(dx) >= abs(dy):
        return "e" if dx > 0 else "w"
    return "s" if dy > 0 else "n"


RICHTUNG_SCHRITT = {"n": (0, -1), "e": (1, 0), "s": (0, 1), "w": (-1, 0)}


# ---------------------------------------------------------------- Blattlage

class Rahmen:
    """Blatt (1/10 mm, y nach unten, Ursprung Papierecke oben links) -> QET-Szene. Die Ränder der Anlage gelten fürs
    Hochformat; im Querformat ist das Blatt 90° im Uhrzeigersinn gedreht (Anleitung 2.1: Rand „Links“ = oben).
    Der Rahmen links/oben liegt auf dem Beginn der ersten Spalte bzw. der Spaltenleiste von QET."""

    def __init__(self, anlage, blatt):
        pw, ph = anlage.papier if all(anlage.papier) else (2100, 2970)
        oben, unten, links, rechts = anlage.raender
        kurz, lang = sorted((pw, ph))
        self.hoch = blatt.hoehe > kurz
        if self.hoch:
            self.b, self.h = kurz, lang
            self.l, self.o, self.r, self.u = links, oben, rechts, unten
        else:
            self.b, self.h = lang, kurz
            self.l, self.o, self.r, self.u = unten, links, oben, rechts
        self.pfade = blatt.pfade if blatt.pfade >= 0 else anlage.pfade
        self.spalten_breite = (self.b - self.l - self.r) * K / max(1, self.pfade)
        innen = (self.h - self.o - self.u) * K - SPALTENKOPF
        self.zeilen = max(1, round(innen / 180))
        self.zeilen_hoehe = innen / self.zeilen

    def auf_papier(self, p):
        return 0 <= p[0] <= self.b and 0 <= p[1] <= self.h

    def x(self, x):
        return round(RAND + ZEILENKOPF + (x - self.l) * K, 2)

    def y(self, y):
        return round(RAND + (y - self.o) * K, 2)

    def p(self, pt):
        return self.x(pt[0]), self.y(pt[1])

    def ops(self, folio):
        o = [{"op": "set_folio_border", "folio": folio, "property": "display-rows", "value": "false"},
             {"op": "set_folio_border", "folio": folio, "property": "rows", "value": str(self.zeilen)},
             {"op": "set_folio_border", "folio": folio, "property": "row-height", "value": _f(self.zeilen_hoehe)}]
        if self.pfade > 0:
            o += [{"op": "set_folio_border", "folio": folio, "property": "columns", "value": str(self.pfade)},
                  {"op": "set_folio_border", "folio": folio, "property": "column-width",
                   "value": _f(self.spalten_breite)},
                  {"op": "set_folio_border", "folio": folio, "property": "display-columns", "value": "true"}]
        else:
            o += [{"op": "set_folio_border", "folio": folio, "property": "columns", "value": "1"},
                  {"op": "set_folio_border", "folio": folio, "property": "column-width",
                   "value": _f((self.b - self.l - self.r) * K)},
                  {"op": "set_folio_border", "folio": folio, "property": "display-columns", "value": "false"}]
        return o


# ---------------------------------------------------------------- Blattgrafik (Szene)

def _shape(typ, pts, strich="SolidLine", geschlossen=False, gefuellt=False, farbe="#000000", breite=1.0, z=1.0):
    """gefuellt: False, True (in der Linienfarbe) oder eine Füllfarbe „#rrggbb“."""
    pen = f'<pen style="{strich}" color="{farbe}" widthF="{_f(breite)}"/>'
    fuell = gefuellt if isinstance(gefuellt, str) else farbe
    brush = f'<brush style="{"SolidPattern" if gefuellt else "NoBrush"}" color="{fuell}"/>'
    if typ == "Polygon":
        punkte = "".join(f'<point x="{_f(x)}" y="{_f(y)}"/>' for x, y in pts)
        return (f'<shape uuid="{{{uuid.uuid4()}}}" type="Polygon" is_movable="0" closed="{int(geschlossen)}" '
                f'z="{z:.4f}">{pen}{brush}<points>{punkte}</points></shape>')
    (x1, y1), (x2, y2) = pts
    return (f'<shape uuid="{{{uuid.uuid4()}}}" type="{typ}" is_movable="0" closed="0" x1="{_f(x1)}" '
            f'y1="{_f(y1)}" x2="{_f(x2)}" y2="{_f(y2)}" z="{z:.4f}">{pen}{brush}</shape>')


def _hex(rgb):
    """(r, g, b) -> „#rrggbb“; None -> False (ungefüllt)."""
    return "#%02x%02x%02x" % rgb if rgb else False


def qet_fuellung(rgb):
    """Füllfarbe (r, g, b) eines Zeichensatzes -> nächstliegende Füllung eines QET-Bauteils; None -> False."""
    if not rgb:
        return False
    if max(rgb) <= 8:                            # 1 = „gefüllt“ der älteren Dateien: schwarz
        return "black"
    return min(QET_FUELLUNGEN, key=lambda n: sum((a - b) ** 2 for a, b in zip(QET_FUELLUNGEN[n], rgb)))


def _input(t, x, y, font, drehung=0.0):
    inhalt = html.escape(t).replace("\n", "<br/>")
    return (f'<input uuid="{{{uuid.uuid4()}}}" x="{_f(x)}" y="{_f(y)}" rotation="{_f(drehung % 360)}" '
            f'font="{font}" text="{html.escape(inhalt, quote=True)}"/>')


def _bezier(p, n=12):
    a, b, c, d = p
    return [tuple((1 - t) ** 3 * a[i] + 3 * (1 - t) ** 2 * t * b[i] + 3 * (1 - t) * t * t * c[i] + t ** 3 * d[i]
                  for i in (0, 1)) for t in (k / n for k in range(n + 1))]


def _jpeg_ziehen(jpg, breite, verhaeltnis):
    """JPEG auf Breite × Breite·verhaeltnis neu rechnen -> (JPEG, (w, h)); None ohne Pillow oder bei Fehler."""
    try:
        import io
        from PIL import Image
        bild = Image.open(io.BytesIO(jpg))
        bild.load()
        neu = (max(1, int(breite)), max(1, round(breite * verhaeltnis)))
        aus = io.BytesIO()
        bild.convert("RGB").resize(neu, Image.LANCZOS).save(aus, "JPEG", quality=92)
        return aus.getvalue(), neu
    except Exception:
        return None


def _jpeg_groesse(daten):
    """Breite, Höhe eines JPEG (SOF-Marke); None, wenn keine gefunden."""
    i = 2
    while i + 9 < len(daten):
        if daten[i] != 0xFF:
            i += 1
            continue
        m = daten[i + 1]
        if m in (0xC0, 0xC1, 0xC2, 0xC3):
            h, w = struct.unpack(">HH", daten[i + 5:i + 9])
            return w, h
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        i += 2 + struct.unpack(">H", daten[i + 2:i + 4])[0]
    return None


# ---------------------------------------------------------------- Umsetzung

class Umsetzung:
    def __init__(self, projekt, arbeit):
        self.p, self.arbeit = projekt, arbeit
        self.schrift = Schrift(projekt.schrift)
        self.cache, self.stat, self.fragen = {}, collections.Counter(), []
        self.geraete, self.verbindungen = [], []
        self.belegung, self.belegung_je_folio = [], {}
        self.vorlagen, self.vorlage_je_folio, self.foliovars, self._vorlage_je_fus = {}, {}, {}, {}

    def schriftfeld_fuer(self, a, rahmen):
        """Name der QET-Schriftfeldvorlage aus dem FUS der Anlage, sonst des Projekts (Anleitung 9.1); None ohne FUS.
        Je Rahmenbreite eine Vorlage (die Spalten sind in px)."""
        fus = a.schriftfeld or self.p.schriftfeld
        if fus is None:
            return None
        breite = round((rahmen.b - rahmen.l - rahmen.r) * K, 2)
        schluessel = (id(fus), breite)
        if schluessel not in self._vorlage_je_fus:
            logo = next(((f"{b['name'].strip()}.jpg", b["jpg"]) for b in self.p.bilder.values()
                         if b["name"].strip().lower() == "logo" and b["jpg"]), None)
            leer = [m for m, w in (("Projekt", self.p.name), ("Owner", self.p.eigentuemer),
                                   ("Kunde", self.p.kunde)) if not w.strip()]
            xml, zerlegt = schriftfeld_aus_fus(fus, breite, ZEILENKOPF, self.schrift, logo, leer)
            if zerlegt:
                self.stat["schriftfeld_zerlegt"] += zerlegt
                self.frage(f"Schriftfeld: {zerlegt} Flächen sind keine Rechtecke und wurden in Rechtecke zerlegt "
                           "(QET zeichnet dort zusätzliche Linien).")
            name = "Elektroplanung_" + hashlib.sha1(xml.encode("utf-8")).hexdigest()[:8]
            self.vorlagen[name] = xml.replace("{NAME}", name)
            self._vorlage_je_fus[schluessel] = name
            self.stat["schriftfelder"] += 1
        return self._vorlage_je_fus[schluessel]

    def frei(self, r):
        """Text an seiner gespeicherten Lage r belegen und r zurückgeben. Das Programm verschiebt keine Texte, auch
        wenn sie sich überdecken (Original-PDF eines EP16-Projekts; frühere Ausweichlagen brachten Texte weg von ihrer
        Klemme bzw. ihrem Symbol); Überdeckungen werden nur gezählt."""
        if any(_ueberlappt(r, b) for b in self.belegung):
            self.stat["text_ueberlappt"] += 1
        self.belegung.append(r)
        return r

    def frage(self, t):
        if t not in self.fragen:
            self.fragen.append(t)

    # --- Bauteildateien ---------------------------------------------------------------------------
    def _schreiben(self, xml, name):
        sig = hashlib.sha1(re.sub(r'uuid="\{[^}]*\}"', "", xml).encode("utf-8")).hexdigest()[:10]
        rel = f"{ORDNER}/{_dateiname(name)}_{sig}.elmt"
        ziel = os.path.join(S.COMPANY, *rel.split("/"))
        if not os.path.exists(ziel):
            os.makedirs(os.path.dirname(ziel), exist_ok=True)
            with open(ziel, "w", encoding="utf-8") as f:
                f.write(xml)
            self.stat["bauteile_neu"] += 1
        return S.U + rel

    def _em(self, px_anlage):
        return max(1, px_anlage) * PIXEL_MM * 10 * K           # „Pixel“ der Anlage -> Szenen-px (Geviert)

    def symbol_bauteil(self, anlage, v, d, rolle):
        schluessel = ("sym", v.symbol_id, v.variante, v.optionen, v.alt_satz, tuple(sorted(v.texte_eigen.items())),
                      v.lage, round(v.massstab, 4), rolle, anlage.schrift_titel, anlage.schrift_wert)
        if schluessel in self.cache:
            return self.cache[schluessel]
        m = v.massstab if v.massstab and 0.05 < v.massstab < 50 else 1.0

        def tf(pt):
            x, y = pt[0] * m, pt[1] * m
            for _ in range(v.drehung // 90):
                x, y = -y, x
            if v.spiegel_y:
                y = -y
            if v.spiegel_x:
                x = -x
            return x * K, y * K

        z_ = Zeichner(self.schrift)
        anschluesse = {}
        gilt = [z for z in d.zeichen if z.gilt(v.variante, v.optionen)]
        for z in gilt:
            dx, dy = v.variante * z.versatz[0], v.variante * z.versatz[1]
            pts = [(x + dx, y + dy) for x, y in z.p]
            strich = STRICH.get(z.stift, "normal")
            if z.typ == E.Z_LINIE:
                z_.linie(tf(pts[0]), tf(pts[1]), strich)
            elif z.typ == E.Z_BEZIER:
                z_.polygon([tf(q) for q in _bezier(pts)], False, strich=strich)
            elif z.typ == E.Z_VIERECK:
                z_.polygon([tf(q) for q in pts], True, qet_fuellung(z.fuellfarbe), strich)
            elif z.typ == E.Z_DREIECK:
                z_.polygon([tf(q) for q in pts[:3]], True, qet_fuellung(z.fuellfarbe), strich)
            elif z.typ == E.Z_ELLIPSE:
                if pts[0][0] == pts[1][0] or pts[0][1] == pts[1][1]:
                    # Ellipse ohne Breite oder Höhe (z. B. RCD mit Rechteck 0 × 25): zeichnete QET als Strich;
                    # eine Windows-Ellipse in einem leeren Rechteck ist unsichtbar
                    self.stat["ellipse_ohne_flaeche"] += 1
                    continue
                a, b = tf(pts[0]), tf(pts[1])
                z_.ellipse(a[0], a[1], b[0], b[1], qet_fuellung(z.fuellfarbe), strich)
            elif z.typ == E.Z_TEXT:
                t = E.text_makros(d.text(z.textnr, v.alt_satz, v.texte_eigen), d, v.optionen, v.parameter)
                if t.strip() and not re.fullmatch(r"(%[A-Z]|[^%])*%[SCOBRAP].*", t):
                    # das Rechteck ist das ungedrehte Textfeld; ein gedrehter Text dreht mit ihm um dessen linke obere
                    # Ecke (wie Blatttexte, am Original-PDF geprüft)
                    bw, bh = abs(pts[1][0] - pts[0][0]), abs(pts[1][1] - pts[0][1])
                    wa = math.radians(round(z.winkel / 900) * 90)
                    ecke = (min(pts[0][0], pts[1][0]), min(pts[0][1], pts[1][1]))
                    mitte = tf((ecke[0] + bw / 2 * math.cos(wa) + bh / 2 * math.sin(wa),
                                ecke[1] - bw / 2 * math.sin(wa) + bh / 2 * math.cos(wa)))
                    self._text_im_rechteck(z_, t, mitte, abs(pts[1][0] - pts[0][0]) * m * K,
                                           abs(pts[1][1] - pts[0][1]) * m * K, z, v)
            elif z.typ == E.Z_ANSCHLUSS:
                p0, p1 = tf(pts[0]), tf(pts[1])
                if p0 != p1:
                    z_.linie(p0, p1)
                r = _richtung(p0[0] - p1[0], p0[1] - p1[1])
                lage = p0
                if z.roh[40] == 1:                     # Anschluss mit Kreis: die Leitung endet auf dem Kreis
                    rk = KREIS * K
                    z_.ellipse(p0[0] - rk, p0[1] - rk, p0[0] + rk, p0[1] + rk)
                    sx, sy = RICHTUNG_SCHRITT[r]
                    lage = (p0[0] + sx * rk, p0[1] + sy * rk)
                name = E.text_makros(d.text(z.pin_name, v.alt_satz, v.texte_eigen), d, v.optionen, v.parameter) \
                    if z.pin_name else ""
                if z.pin in anschluesse:
                    continue
                u = z_.anschluss(name or "", lage[0], lage[1], r, f"epr/{v.symbol_id}/{schluessel}/{z.pin}")
                anschluesse[z.pin] = (u, lage[0], lage[1], r)
        # Kennzeichen- und Wertlage aus der Definition (Typ 9/10); die Lage je Symbol setzt der Aufrufer
        em_t, em_w = self._em(anlage.schrift_titel), self._em(anlage.schrift_wert)
        t9 = next((z for z in gilt if z.typ == E.Z_TITEL), None)
        t10 = next((z for z in gilt if z.typ == E.Z_WERT), None)
        p9 = t9.p[0] if t9 else (0, -40)
        p10 = t10.p[0] if t10 else (0, -10)
        # Spule ohne Kontaktspiegel (OBJ Art 5, in keiner Testdatei vorhanden): das Programm zeigt an ihr keine
        # Kontakte (Original-PDF) -> Kennzeichen als Komposittext, an dem QET keinen Kontaktspiegel anhängt
        il = z_.info_text("label", p9[0] * K - QET_RAND, (p9[1] - 15) * K - QET_RAND, 0, em_t, str(schluessel),
                          "%{label}" if rolle == "master" else None)
        iw = None
        if not (rolle and rolle.startswith("slave")):   # ein Kontakt zeigt keinen Wert (QET: sonst den der Spule)
            iw = z_.info_text("description", p10[0] * K - QET_RAND, (p10[1] - 15) * K - QET_RAND, 0, em_w,
                              str(schluessel))
        link, art = "simple", None
        if rolle == "master":
            link, art = "master", [("type", "coil")]
        elif rolle and rolle.startswith("slave"):
            link, art = "slave", [("type", "simple"), ("state", rolle.split(":")[1]), ("number", "1")]
        name = d.name + (f" ({d.varianten[v.variante]})" if 0 < v.variante < len(d.varianten) else "")
        pfad = self._schreiben(z_.xml(name, link, art), name)
        b = Bauteil(pfad, anschluesse, {"label": il, **({"description": iw} if iw is not None else {})},
                    z_.textrechtecke)
        self.cache[schluessel] = b
        return b

    def _text_im_rechteck(self, z_, t, mitte, breite, hoehe, z, v):
        """Text eines Symbols im Rechteck der Definition (Breite × Höhe, Szenen-px) um die gedrehte Mitte: so groß,
        wie das Rechteck in Höhe (je Zeile) und Breite zulässt (OpenECraft-Regel des Schriftfelds, hier auch für
        Symboltexte angenommen; die Datei speichert keine Schriftgröße)."""
        w_def = z.winkel / 10.0
        r = v.drehung
        if z.drehen == 2:
            winkel = w_def - r
        elif z.drehen == 1:
            winkel = (w_def - r) % 360
            if 90 < winkel <= 270:
                winkel -= 180
        else:
            winkel = w_def
        winkel = round(winkel / 90) * 90 % 360
        zeilen = t.replace("\r\n", "\n").split("\n")
        zelle = hoehe / max(1, len(zeilen))
        em = FUELLGRAD * zelle / self.schrift.zelle
        breitest = max(self.schrift.breite(zl, 1.0) for zl in zeilen) or 1
        if breite > 0:
            em = min(em, FUELLGRAD * breite / breitest)
        if em <= 0.3:
            return
        spalte = min(2, z.ausrichtung)
        cx, cy = mitte
        a = math.radians(winkel)
        ux, uy = math.cos(a), -math.sin(a)            # Leserichtung (Szene, y nach unten)
        nx, ny = math.sin(a), math.cos(a)             # „nach unten“ im Textsystem
        versatz = (-breite / 2, 0, breite / 2)[spalte]
        for k, zl in enumerate(zeilen):
            if not zl.strip():
                continue
            unten = -hoehe / 2 + zelle * k + (zelle - em * self.schrift.zelle) / 2 + em * self.schrift.ober
            x = cx + ux * versatz + nx * unten
            y = cy + uy * versatz + ny * unten
            z_.text(zl, x, y, -winkel, spalte, em)

    def klemme_bauteil(self, em, seiten):
        """Klemme: Kreis 0,8 mm; je Seite, an der eine Leitung endet, ein Anschluss auf dem Kreis (ohne Leitung:
        oben und unten)."""
        seiten = tuple(r for r in RICHTUNG_SCHRITT if r in (seiten or {"n", "s"}))
        schluessel = ("klemme", round(em, 2), seiten)
        if schluessel not in self.cache:
            z_ = Zeichner(self.schrift)
            rk = KREIS * K
            z_.ellipse(-rk, -rk, rk, rk)
            an = {}
            for r in seiten:
                sx, sy = RICHTUNG_SCHRITT[r]
                an[r] = (z_.anschluss("", sx * rk, sy * rk, r, f"epr/klemme/{r}"), sx * rk, sy * rk, r)
            il = z_.info_text("label", 0, -rk - 2 * em, 0, em, "epr/klemme")
            xml = z_.xml("Klemme (Elektroplanung)", "terminal", [("type", "generic"), ("function", "generic")])
            self.cache[schluessel] = Bauteil(self._schreiben(xml, "Klemme"), an, {"label": il})
        return self.cache[schluessel]

    def verweis_bauteil(self, richtung, gehend, spitze_innen=None, querverweis=None):
        """Verweis: gefülltes Dreieck (3 mm lang, 2 mm breit) in Richtung @56 (1/10 Grad, 0 rechts, 900 oben, 1800
        links, 2700 unten) ab dem Anschluss; die Spitze zeigt vom Anschluss weg, bei OBJ @60 = 1 auf ihn (kommend).
        Die Pfeilform speichert die Datei nicht, das Programm zeichnet sie so (am Original-PDF eines EP16-Projekts
        gesehen). gehend = QET-Rolle (next_report/previous_report) für die Verknüpfung."""
        r = round((richtung or 0) / 900) % 4
        innen = (not gehend) if spitze_innen is None else bool(spitze_innen)
        schluessel = ("verweis", r, gehend, innen, querverweis)
        if schluessel not in self.cache:
            z_ = Zeichner(self.schrift)
            a = math.radians(r * 90)
            ux, uy = math.cos(a), -math.sin(a)
            nx, ny = -uy, ux
            L, B = PFEIL_LAENGE * K, PFEIL_BREITE * K
            weit = (ux * L, uy * L)
            spitze, basis = ((0, 0), weit) if innen else (weit, (0, 0))
            z_.polygon([(basis[0] + nx * B, basis[1] + ny * B), spitze, (basis[0] - nx * B, basis[1] - ny * B)],
                       True, True)
            rt = {0: "w", 1: "s", 2: "e", 3: "n"}[r]
            u = z_.anschluss("", 0, 0, rt, f"epr/verweis/{r}/{gehend}/{innen}")
            if querverweis is not None:
                # Querverweis „Blatt/Pfad“ des verknüpften Verweises (QET-Verweisformel %F/%c, folgt beim
                # Verschieben) und der Rest des Titels; die Lage setzt der Aufrufer
                z_.info_text("label", 0, 0, 0, querverweis[1], f"epr/verweis/{querverweis[0]}",
                             "%{label}" + querverweis[0])
            xml = z_.xml(f"Verweis {'gehend' if gehend else 'kommend'} {r * 90}°{' Spitze innen' if innen else ''}",
                         "next_report" if gehend else "previous_report")
            self.cache[schluessel] = Bauteil(self._schreiben(xml, "Verweis"), {0: (u, 0, 0, rt)}, {})
        return self.cache[schluessel]

    def schiene_bauteil(self, laenge):
        schluessel = ("schiene", laenge)
        if schluessel not in self.cache:
            z_ = Zeichner(self.schrift)
            z_.linie((0, 0), (laenge * K, 0), staerke="normal")
            u = z_.anschluss("", 0, 0, "w", f"epr/schiene/{laenge}")
            xml = z_.xml("Sammelschiene (Elektroplanung)")
            self.cache[schluessel] = Bauteil(self._schreiben(xml, "Sammelschiene"), {0: (u, 0, 0, "w")}, {})
        return self.cache[schluessel]

    def ende_bauteil(self):
        if ("ende",) not in self.cache:
            z_ = Zeichner(self.schrift)
            z_.ellipse(-2, -2, 2, 2, True)
            an = {r: (z_.anschluss("", 0, 0, r, f"epr/ende/{r}"), 0, 0, r) for r in RICHTUNG_SCHRITT}
            self.cache[("ende",)] = Bauteil(self._schreiben(z_.xml("Leitungsende (Elektroplanung)"), "Ende"), an, {})
        return self.cache[("ende",)]

    # --- Texte auf dem Blatt ----------------------------------------------------------------------
    def blatt_text(self, t, x, y, em, spalte=0, winkel=0):
        """Text mit Anker (x, y) = obere Kante links/Mitte/rechts (Szene), winkel in Grad gegen den Uhrzeigersinn."""
        aus = []
        zeilen = t.replace("\r\n", "\n").split("\n")
        a = math.radians(winkel)
        c, s_ = math.cos(-a), math.sin(-a)
        for k, zl in enumerate(zeilen):
            if not zl.strip():
                continue
            lx = -self.schrift.breite(zl, em) * (0, 0.5, 1)[spalte] - QET_RAND
            ly = k * em * self.schrift.zelle - QET_RAND
            aus.append(_input(zl, x + lx * c - ly * s_, y + lx * s_ + ly * c, self.schrift.font(em), -winkel))
        return aus

    def text_im_rechteck_blatt(self, t, a, b, ausr, winkel, rahmen):
        """Blatttext (ZCN Typ 6, Tabellenzelle) im Rechteck a–b (1/10 mm). Das Rechteck ist das ungedrehte Textfeld;
        ein gedrehter Text (Winkel gegen den Uhrzeigersinn) dreht mit ihm um dessen linke obere Ecke. Der Text steht
        darin senkrecht mittig, waagerecht nach der Ausrichtung, so groß, wie das Feld in Höhe und Breite zulässt
        (10 % Rand; die Datei speichert keine Größe). Am Original-PDF eines EP16-Projekts geprüft: Lage, Drehung um
        die Ecke und Größe (bis über die Titelschrift der Anlage hinaus)."""
        (x0, y0), (x1, y1) = rahmen.p(a), rahmen.p(b)
        x0, x1 = sorted((x0, x1))
        y0, y1 = sorted((y0, y1))
        winkel = round(winkel / 90) * 90 % 360
        lang, quer = x1 - x0, y1 - y0
        zeilen = t.replace("\r\n", "\n").split("\n")
        zelle = quer / max(1, len(zeilen))
        em = FUELLGRAD * zelle / self.schrift.zelle
        breitest = max(self.schrift.breite(zl, 1.0) for zl in zeilen) or 1
        if lang > 0:
            em = min(em, FUELLGRAD * lang / breitest)
        if em <= 0.5:
            return []
        spalte = min(2, ausr)
        ar = math.radians(winkel)
        ux, uy = math.cos(ar), -math.sin(ar)          # Leserichtung (Szene, y nach unten)
        nx, ny = math.sin(ar), math.cos(ar)           # „nach unten“ im Textsystem
        versatz = (0, lang / 2, lang)[spalte]
        oben = (quer - em * self.schrift.zelle * len(zeilen)) / 2
        ax, ay = x0 + ux * versatz + nx * oben, y0 + uy * versatz + ny * oben
        if winkel == 0:
            w = max(self.schrift.breite(zl, em) for zl in zeilen)
            r = (ax - w * (0, 0.5, 1)[spalte], ay, ax - w * (0, 0.5, 1)[spalte] + w,
                 ay + em * self.schrift.zelle * len(zeilen))
            self.belegung.append(r)                   # bleibt, wo das Programm ihn zeichnet (auch bei Berührung)
        else:
            ecken = [(x0 + ux * p + nx * q_, y0 + uy * p + ny * q_) for p in (0, lang) for q_ in (0, quer)]
            self.belegung.append((min(e[0] for e in ecken), min(e[1] for e in ecken),
                                  max(e[0] for e in ecken), max(e[1] for e in ecken)))
        return self.blatt_text("\n".join(zeilen), ax, ay, em, spalte, winkel)

    def zeichnung(self, zc, rahmen, shapes, inputs, bilder, nr=0):
        """Zeichenobjekt nr des Blatts: Grafik und Bilder liegen in der Reihenfolge der Datei übereinander (ein Bild
        verdeckt, was davor gezeichnet ist, wie im Original), alle unter Bauteilen (z 10) und Leitern (z 11)."""
        z = zc.z
        if z is None:
            return
        zz = 1 + min(nr, 8000) / 1000
        pts = [rahmen.p(q) for q in z.p]
        stift = self.p.stifte.get(z.stift, {})
        strich = BLATT_STRICH.get(z.stift, BLATT_STRICH.get(stift.get("stil", 0), "SolidLine"))
        farbe = "#%02x%02x%02x" % ((stift.get("farbe", 0) & 0xFF), (stift.get("farbe", 0) >> 8) & 0xFF,
                                   (stift.get("farbe", 0) >> 16) & 0xFF)
        breite = max(1.0, stift.get("breite", 0) * K) if stift else 1.0
        if z.typ == E.Z_LINIE:
            shapes.append(_shape("Line", pts[:2], strich, farbe=farbe, breite=breite, z=zz))
        elif z.typ == E.Z_BEZIER:
            shapes.append(_shape("Polygon", [rahmen.p(q) for q in _bezier(z.p)], strich, farbe=farbe, breite=breite,
                                 z=zz))
        elif z.typ in (E.Z_VIERECK, E.Z_DREIECK):
            n = 4 if z.typ == E.Z_VIERECK else 3
            shapes.append(_shape("Polygon", pts[:n], strich, True, _hex(z.fuellfarbe), farbe, breite, z=zz))
        elif z.typ == E.Z_ELLIPSE:
            if z.p[0][0] == z.p[1][0] or z.p[0][1] == z.p[1][1]:
                self.stat["ellipse_ohne_flaeche"] += 1
                return
            shapes.append(_shape("Ellipse", [(min(pts[0][0], pts[1][0]), min(pts[0][1], pts[1][1])),
                                             (max(pts[0][0], pts[1][0]), max(pts[0][1], pts[1][1]))],
                                 strich, gefuellt=_hex(z.fuellfarbe), farbe=farbe, breite=breite, z=zz))
        elif z.typ == E.Z_TEXT:                          # EP11: Blatttext Typ 6 mit STR
            if zc.text.strip():
                inputs += self.text_im_rechteck_blatt(zc.text, z.p[0], z.p[1], z.ausrichtung, z.winkel / 10, rahmen)
        elif z.typ == E.Z_BLATTTEXT:                     # EP16: Typ 11 mit STL, Größe in pt @16
            if zc.text.strip():
                pt = i if (i := E.i32(z.roh, 16)) > 0 else 10
                em = pt / 72 * 25.4 * 10 * K
                spalte = min(2, E.u8(z.roh, 24))
                x = (pts[0][0], (pts[0][0] + pts[1][0]) / 2, pts[1][0])[spalte]
                inputs += self.blatt_text(zc.text, x, min(pts[0][1], pts[1][1]), em, spalte, E.i32(z.roh, 20))
        elif z.typ == E.Z_BILD:
            bild = self.p.bilder.get(E.i32(z.roh, 16))
            if bild and bild["jpg"]:
                bx = self.bild_xml(bild["jpg"], pts[0], pts[1], z.proportional, zz)
                if bx:
                    bilder.append(bx)
                    self.stat["bilder"] += 1
                if z.rahmen:                             # @20: Rahmen um das Bildrechteck (Original: dünn schwarz)
                    (bx0, by0), (bx1, by1) = pts[0], pts[1]
                    shapes.append(_shape("Polygon", [(bx0, by0), (bx1, by0), (bx1, by1), (bx0, by1)], "SolidLine",
                                         True, z=zz + 0.0005))
            else:
                self.frage(f"Bild Nr. {E.i32(z.roh, 16)} einer Zeichnung fehlt im Projekt (BLD).")
        elif z.typ == E.Z_TABELLE:
            sp, ze = max(1, E.i32(z.roh, 16)), max(1, E.i32(z.roh, 20))
            (x0, y0), (x1, y1) = pts[0], pts[1]
            x0, x1 = sorted((x0, x1))
            y0, y1 = sorted((y0, y1))
            for k in range(sp + 1):
                xx = x0 + (x1 - x0) * k / sp
                shapes.append(_shape("Line", [(xx, y0), (xx, y1)]))
            for k in range(ze + 1):
                yy = y0 + (y1 - y0) * k / ze
                shapes.append(_shape("Line", [(x0, yy), (x1, yy)]))
            for n, t in enumerate(zc.zellen[:sp * ze]):
                if t.strip():
                    zr, zs = divmod(n, sp)
                    a = (z.p[0][0] + (z.p[1][0] - z.p[0][0]) * zs / sp, z.p[0][1] + (z.p[1][1] - z.p[0][1]) * zr / ze)
                    b = (z.p[0][0] + (z.p[1][0] - z.p[0][0]) * (zs + 1) / sp,
                         z.p[0][1] + (z.p[1][1] - z.p[0][1]) * (zr + 1) / ze)
                    inputs += self.text_im_rechteck_blatt(t, a, b, 0, 0, rahmen)
        else:
            self.stat[f"zeichnung_typ_{z.typ}"] += 1
            self.frage(f"Zeichenobjekt Typ {z.typ} auf einem Blatt ist nicht entschlüsselt und fehlt.")

    def bild_xml(self, jpg, a, b, proportional=True, z=0.0):
        """Bild im Rechteck a–b (Szene): proportional (ZCN @21 Bit 0) mittig eingepasst, sonst auf das Rechteck
        gezogen (QET skaliert Bilder nur gleichmäßig: das JPEG wird dafür neu gerechnet, ohne Pillow eingepasst)."""
        g = _jpeg_groesse(jpg)
        if not g:
            return None
        w, h = g
        links, rechts = sorted((a[0], b[0]))
        oben, unten = sorted((a[1], b[1]))
        if not proportional and rechts > links and unten > oben:
            gezogen = _jpeg_ziehen(jpg, w, (unten - oben) / (rechts - links))
            if gezogen:
                jpg, (w, h) = gezogen
            else:
                self.stat["bild_nicht_gezogen"] += 1
                self.frage("Bilder, die das Programm auf ihr Rechteck zieht, sind nur eingepasst (Pillow fehlt).")
        skala = min((rechts - links) / w, (unten - oben) / h)
        x = (links + rechts) / 2 - w / 2
        y = (oben + unten) / 2 - h / 2
        return (f'<image uuid="{{{uuid.uuid4()}}}" x="{_f(x)}" y="{_f(y)}" z="{z:.4f}" rotation="0" '
                f'size="{skala:.6f}" is_movable="false">{base64.b64encode(jpg).decode()}</image>')


# ---------------------------------------------------------------- Leitungswege

def _sauber(punkte):
    """Doppelte und auf einer Geraden liegende Zwischenpunkte entfernen."""
    aus = []
    for p in punkte:
        if aus and abs(aus[-1][0] - p[0]) < 1e-6 and abs(aus[-1][1] - p[1]) < 1e-6:
            continue
        aus.append(p)
    k = 1
    while k < len(aus) - 1:
        a, b, c = aus[k - 1], aus[k], aus[k + 1]
        if (abs(a[0] - b[0]) < 1e-6 and abs(b[0] - c[0]) < 1e-6) or (abs(a[1] - b[1]) < 1e-6
                                                                      and abs(b[1] - c[1]) < 1e-6):
            aus.pop(k)
            continue
        k += 1
    return aus


def _anpassen(weg, anfang, ende):
    """Weg (Szene) zwischen zwei Anschlüssen: Endpunkte auf die Anschlüsse, die Nachbarecke so mitziehen, dass
    der erste/letzte Abschnitt waagerecht bzw. senkrecht bleibt (Anschlusskreis 0,8 mm, Rundung)."""
    w = [list(p) for p in weg]
    if len(w) < 2:
        return [anfang, ende]
    for i, ziel, nb in ((0, anfang, 1), (len(w) - 1, ende, len(w) - 2)):
        alt = w[i]
        if len(w) > 2:
            n = w[nb]
            if abs(alt[0] - n[0]) < 0.5:          # senkrechter Abschnitt
                n[0] = ziel[0]
            elif abs(alt[1] - n[1]) < 0.5:        # waagerechter Abschnitt
                n[1] = ziel[1]
        w[i] = list(ziel)
    return _sauber([tuple(p) for p in w])


def _laenge(pts):
    return sum(math.dist(pts[i], pts[i + 1]) for i in range(len(pts) - 1))


def _auf_strecke(p, a, b, tol=1.5):
    """Liegt p auf der Strecke a–b? -> Parameter 0..1 oder None."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    l2 = dx * dx + dy * dy
    if l2 == 0:
        return 0.0 if math.dist(p, a) <= tol else None
    t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / l2
    if t < -1e-6 or t > 1 + 1e-6:
        return None
    q = (a[0] + t * dx, a[1] + t * dy)
    return t if math.dist(p, q) <= tol else None


# ---------------------------------------------------------------- Projekt umsetzen

def textzelle(wert):
    s = "" if wert is None else str(wert)
    return "'" + s if s[:1] in ("=", "+", "-", "@", "\t", "\r", "\n") else s


def schriftfeld_vorlage():
    """Schriftfeld des Imports: Projekt, Blattname, Anlage (=), Ort (+), Blatt x/y, erstellt von."""
    os.makedirs(TITELBLOECKE, exist_ok=True)
    felder = [(0, 0, "%{projecttitle}", "Projekt", 1), (0, 1, "%title", "Blatt", 1),
              (0, 2, "=%plant", "Anlage", 1), (1, 2, "+%locmach", "Ort", 1),
              (0, 3, "%folio / %{folio-total}", "Blatt", 1), (1, 3, "%author", "Erstellt von", 1),
              (1, 0, "Elektroplanung-Import", "", 0), (1, 1, "", "", 0)]
    xml = [f'<titleblocktemplate name="{SCHRIFTFELD}">',
           "<information>Schriftfeld der importierten Elektroplanung-Projekte (epr_nach_qet.py)</information>",
           "<logos/>", '<grid rows="30;30;" cols="t25%;t40%;t17%;r100%;">']
    for zeile, spalte, wert, beschr, zeigen in felder:
        xml.append(f'<field row="{zeile}" col="{spalte}" name="f{zeile}{spalte}" '
                   f'displaylabel="{"true" if zeigen and beschr else "false"}" align="left" valign="center" '
                   f'fontsize="9" hadjust="true"><value><translation lang="de">{html.escape(wert)}</translation>'
                   f'<translation lang="en">{html.escape(wert)}</translation></value>'
                   f'<label><translation lang="de">{html.escape(beschr)}</translation></label></field>')
    xml += ["</grid>", "</titleblocktemplate>", ""]
    with open(os.path.join(TITELBLOECKE, SCHRIFTFELD + ".titleblock"), "w", encoding="utf-8") as f:
        f.write("\n".join(xml))
    return SCHRIFTFELD


def schlie_ser_zustand(name):
    """Zustand aus dem Symbolnamen (Rückfall): Öffner NC, Wechsler SW, sonst NO."""
    n = name.lower()
    if "ffner" in n or "oeffner" in n:
        return "NC"
    if "wechsler" in n:
        return "SW"
    return "NO"


def kontakt_zustand(anschlussnamen, symbolname):
    """Zustand eines Kontakts für QET -> (NO/NC/SW, Herkunft). Die Datei hat kein Feld „Öffner/Schließer“; das
    Programm macht einen Kontakt zum Öffner über eine Option des Symbols, die die Grafik und die Anschlussnamen
    umschaltet (Anleitung 5.2.1: %("Öffner";11;13), %("Öffner";12;14)). Maßgeblich sind deshalb die Namen der
    gezeichneten Anschlüsse (Variante und Optionen aufgelöst), gelesen nach der Funktionsziffer der
    Hilfsstromkontakte (EN 60947-1 Anhang L / IEC 60445: Einer 1-2 und 5-6 Öffner, 3-4 und 7-8 Schließer,
    1-2-4 Wechsler); einstellige Namen sind Hauptkontakte und zählen nicht. Ohne eindeutige Ziffern: Symbolname."""
    ziffern = {int(n.strip()[-1]) for n in anschlussnamen if re.fullmatch(r"\d{2,3}", (n or "").strip())}
    if {1, 2, 4} <= ziffern and not ziffern & {3, 5, 6, 7, 8}:
        return "SW", "anschluss"
    oeffner, schliesser = ziffern & {1, 2, 5, 6}, ziffern & {3, 4, 7, 8}
    if oeffner and not schliesser:
        return "NC", "anschluss"
    if schliesser and not oeffner:
        return "NO", "anschluss"
    return schlie_ser_zustand(symbolname), "name"


# Textmakros des Schriftfelds (Anleitung 11.2) -> QET-Variablen; epr_* setzt der Import je Folio (Folio-Eigenschaften)
FUS_MAKROS = {"Projekt": "%{epr_projekt}", "Name": "%{title}", "Seite": "%{folio}", "Anlage": "%{plant}",
              "Ort": "%{locmach}", "Von": "%{author}", "Datum": "%{printdate}", "Erstellt": "%{epr_erstellt}",
              "Geändert": "%{epr_geaendert}", "Anzahl": "%{epr_anzahl}", "Max": "%{epr_max}", "Prev": "%{epr_vor}",
              "Next": "%{epr_nach}", "ZNR": "%{epr_znr}", "Owner": "%{epr_eigentuemer}", "Kunde": "%{epr_kunde}",
              "Status": "%{epr_status}"}
FUS_MAKRO_RE = re.compile("%(" + "|".join(sorted(map(re.escape, FUS_MAKROS), key=len, reverse=True)) + ")")
FUS_VOLL = 10000                              # Schriftfeldkoordinaten 0 … 10 000 über Breite bzw. Höhe
FUS_TOL = 20                                  # Linienenden bis 0,2 % auseinander gelten als ein Punkt


def fus_wert(t):
    """Schriftfeldtext -> QET-Wert (Zeilen mit \\n, leere Zeilen am Ende weg, Makros als Variablen)."""
    t = t.replace("\r\n", "\n").rstrip("\n")
    return FUS_MAKRO_RE.sub(lambda m: FUS_MAKROS[m.group(1)], t)


def _haeufung(werte, tol=FUS_TOL):
    """Sortierte Werte, nahe beieinander (≤ tol) zu einem zusammengefasst; 0 und FUS_VOLL bleiben genau."""
    aus = []
    for w in sorted(set(werte) | {0, FUS_VOLL}):
        if aus and w - aus[-1] <= tol:
            if w in (0, FUS_VOLL):
                aus[-1] = w
            continue
        aus.append(w)
    return aus


def _naechster(liste, w):
    return min(liste, key=lambda q: abs(q - w))


def schriftfeld_aus_fus(fus, breite_innen, kopf, schrift, logo=None, leer=()):
    """FUS (Linien, Texte Typ 6, Logo Typ 12) -> QET-Schriftfeldvorlage (XML mit „{NAME}“ statt des Namens) und
    Zahl der Flächen, die zerlegt werden mussten. Die Linien des Felds teilen es in Flächen; jede Fläche wird eine
    Zelle (QET zeichnet um jede Zelle einen Rahmen, so entstehen genau die Linien des Felds), über mehrere
    Rasterspalten und -zeilen gespannt. Texte einer Fläche: „Beschriftung:“ links neben einem Makro wird
    Feldbeschriftung, sonst Zeilen untereinander. Schriftgröße wie im Programm so groß, wie das Textrechteck
    zulässt (OpenECraft; Anleitung 8.1), die Breite passt QET an (hadjust). Spalten in px: die erste schließt die
    (ausgeblendete) Zeilenleiste ein, damit die Linien über denselben Stellen des Blatts liegen wie im Programm.
    logo = (Name, JPEG) des Bilds „Logo“ (Anleitung 9.2) oder None. leer = Makros, die im ganzen Projekt leer
    sind (z. B. „Projekt“ ohne Projektnamen): ihre Texte entfallen, damit ein Nachbartext derselben Fläche so groß
    wird wie im Programm (dort zeichnet ein leerer Text nichts; Original-PDF: Blattname groß allein)."""
    hoehe = max(1, fus.hoehe) * K
    senk, waag = [], []                       # (x, y0, y1) / (y, x0, x1) in 0 … 10 000
    for z in fus.zeichen:
        if z.typ == E.Z_LINIE:
            kanten = [(z.p[0], z.p[1])]
        elif z.typ == E.Z_VIERECK:
            kanten = [(z.p[i], z.p[(i + 1) % 4]) for i in range(4)]
        elif z.typ == E.Z_DREIECK:
            kanten = [(z.p[i], z.p[(i + 1) % 3]) for i in range(3)]
        else:
            continue
        for (x0, y0), (x1, y1) in kanten:
            if abs(x0 - x1) <= FUS_TOL:
                senk.append(((x0 + x1) / 2, min(y0, y1), max(y0, y1)))
            elif abs(y0 - y1) <= FUS_TOL:
                waag.append(((y0 + y1) / 2, min(x0, x1), max(x0, x1)))
    xs = _haeufung([q[0] for q in senk] + [w for q in waag for w in q[1:]])
    ys = _haeufung([q[0] for q in waag] + [w for q in senk for w in q[1:]])

    def px_x(w):
        return 0 if w <= 0 else int(round(kopf + w / FUS_VOLL * breite_innen))

    def px_y(w):
        return int(round(w / FUS_VOLL * hoehe))

    # was auf dieselbe px-Lage fällt, wird eine Rasterlinie
    xs = [w for i, w in enumerate(xs) if i == 0 or px_x(w) != px_x(xs[i - 1])]
    ys = [w for i, w in enumerate(ys) if i == 0 or px_y(w) != px_y(ys[i - 1])]
    nx, ny = len(xs) - 1, len(ys) - 1

    def trennt_senk(i, j):                     # Linie bei xs[i] zwischen ys[j] und ys[j + 1]?
        return any(_naechster(xs, x) == xs[i] and y0 <= ys[j] + FUS_TOL and y1 >= ys[j + 1] - FUS_TOL
                   for x, y0, y1 in senk)

    def trennt_waag(i, j):                     # Linie bei ys[j] zwischen xs[i] und xs[i + 1]?
        return any(_naechster(ys, y) == ys[j] and x0 <= xs[i] + FUS_TOL and x1 >= xs[i + 1] - FUS_TOL
                   for y, x0, x1 in waag)

    netz = _Vereinigung()
    for i in range(nx):
        for j in range(ny):
            netz.finde((i, j))
            if i + 1 < nx and not trennt_senk(i + 1, j):
                netz.vereine((i, j), (i + 1, j))
            if j + 1 < ny and not trennt_waag(i, j + 1):
                netz.vereine((i, j), (i, j + 1))
    flaechen = collections.defaultdict(list)
    for i in range(nx):
        for j in range(ny):
            flaechen[netz.finde((i, j))].append((i, j))
    zellen, zerlegt = [], 0                    # (i0, j0, i1, j1) einschließlich
    for teile in flaechen.values():
        i0, i1 = min(t[0] for t in teile), max(t[0] for t in teile)
        j0, j1 = min(t[1] for t in teile), max(t[1] for t in teile)
        if len(teile) == (i1 - i0 + 1) * (j1 - j0 + 1):
            zellen.append((i0, j0, i1, j1))
            continue
        zerlegt += 1                           # keine Rechteckfläche: zeilenweise in Rechtecke zerlegen
        menge = set(teile)
        for j in range(j0, j1 + 1):
            i = i0
            while i <= i1:
                if (i, j) in menge:
                    k = i
                    while k + 1 <= i1 and (k + 1, j) in menge:
                        k += 1
                    zellen.append((i, j, k, j))
                    i = k + 1
                else:
                    i += 1

    def zelle_bei(x, y):
        for c in zellen:
            if xs[c[0]] <= x <= xs[c[2] + 1] and ys[c[1]] <= y <= ys[c[3] + 1]:
                return c
        return None

    texte, logos = collections.defaultdict(list), set()
    for z in fus.zeichen:
        (x0, y0), (x1, y1) = z.p[0], z.p[1]
        c = zelle_bei((x0 + x1) / 2, (y0 + y1) / 2)
        if c is None:
            continue
        t_ = fus.text(z.textnr).strip()
        if z.typ == E.Z_TEXT and t_ and t_ not in {"%" + m for m in leer}:
            texte[c].append(z)
        elif z.typ == E.Z_BILD:
            logos.add(c)

    def em_fuer(z, t):
        (x0, y0), (x1, y1) = z.p[0], z.p[1]
        h = abs(y1 - y0) / FUS_VOLL * hoehe
        w = abs(x1 - x0) / FUS_VOLL * breite_innen
        zeilen = t.split("\n")
        em = 0.9 * h / max(1, z.zeilen, len(zeilen)) / schrift.zelle
        if "%" not in t and w > 0:             # feste Texte auch in der Breite einpassen
            em = min(em, 0.9 * w / (max(schrift.breite(zl, 1.0) for zl in zeilen) or 1))
        return em

    felder = []
    for n, c in enumerate(sorted(zellen, key=lambda c: (c[1], c[0]))):
        i0, j0, i1, j1 = c
        lage = f'row="{j0}" col="{i0}"' + (f' rowspan="{j1 - j0}"' if j1 > j0 else "") + \
            (f' colspan="{i1 - i0}"' if i1 > i0 else "")
        if c in logos and logo and not texte.get(c):
            felder.append(f'<logo {lage} name="l{n}" resource="{html.escape(logo[0])}"/>')
            continue
        zs = sorted(texte.get(c, []), key=lambda z: ((z.p[0][1] + z.p[1][1]) / 2, min(z.p[0][0], z.p[1][0])))
        werte = [fus_wert(fus.text(z.textnr)) for z in zs]
        beschr, wert, haupt = "", "", None
        if len(zs) == 2 and "%" not in werte[0] and werte[0].rstrip().endswith(":") and "%" in werte[1]:
            beschr, wert, haupt = werte[0].rstrip()[:-1].strip(), werte[1], zs[1]
        elif zs:
            zeilen, letzte = [], None          # Texte mit überlappender Höhe in eine Zeile, sonst untereinander
            for z, t in sorted(zip(zs, werte), key=lambda zt: (min(zt[0].p[0][1], zt[0].p[1][1]),
                                                               min(zt[0].p[0][0], zt[0].p[1][0]))):
                ya, yb = sorted((z.p[0][1], z.p[1][1]))
                if letzte and ya < letzte[1] and yb > letzte[0]:
                    zeilen[-1] += " " + t
                else:
                    zeilen.append(t)
                    letzte = (ya, yb)
            wert, haupt = "\n".join(zeilen), zs[0]
        if zs:
            em = min(em_fuer(z, t) for z, t in zip(zs, werte))   # mit Beschriftung: beide gleich groß
            groesse = max(4, int(round(em * 0.75)))
            align = ("left", "center", "right")[min(2, haupt.ausrichtung)]
            valign = "top" if max(z.zeilen for z in zs) > len(wert.split("\n")) else "center"
        else:
            groesse, align, valign = 9, "left", "center"
        we, be = html.escape(wert), html.escape(beschr)
        felder.append(f'<field {lage} name="f{n}" displaylabel="{"true" if beschr else "false"}" align="{align}" '
                      f'valign="{valign}" fontsize="{groesse}" hadjust="true"><value><translation lang="de">{we}'
                      f'</translation><translation lang="en">{we}</translation></value><label><translation '
                      f'lang="de">{be}</translation><translation lang="en">{be}</translation></label></field>')
    lx = [px_x(w) for w in xs]
    breiten = [str(lx[i + 1] - lx[i]) for i in range(nx - 1)] + ["r100%"]
    ly = [px_y(w) for w in ys]
    zeilen_h = [str(ly[j + 1] - ly[j]) for j in range(ny)]
    logo_xml = (f'<logo name="{html.escape(logo[0])}" type="jpg" storage="base64">'
                f'{base64.b64encode(logo[1]).decode()}</logo>' if logo and logos else "")
    xml = ['<titleblocktemplate name="{NAME}">',
           "<information>Schriftfeld aus dem Elektroplanung-Projekt (FUS), epr_nach_qet.py</information>",
           f"<logos>{logo_xml}</logos>", f'<grid rows="{";".join(zeilen_h)};" cols="{";".join(breiten)};">']
    xml += felder + ["</grid>", "</titleblocktemplate>", ""]
    return "\n".join(xml), zerlegt


def _datum(iso):
    return f"{iso[8:10]}.{iso[5:7]}.{iso[0:4]}" if iso else ""


def schriftfeld_variablen(P, a, s):
    """Werte der Textmakros, die QET nicht selbst kennt, für ein Blatt (Folio-Eigenschaften epr_*): Erstellt und
    Geändert des Blatts (BLT @104, @112 bzw. EP16 @120, Anleitung 11.2), Anzahl und letzte Nummer der Blätter der
    Anlage, Nummer davor/danach (alle Blätter der Anlage wie im Programm, auch die berechneten), Zeichnungsnummer der
    Anlage,
    Eigentümer und Kunde des Projekts, Projektname (PRJ @0; leer bleibt leer wie im Programm). Ohne Blatt davor
    bzw. danach schreibt das Programm „---“ (Original-PDF). Den Projektstatus hat die Datei nicht erkennbar: leer."""
    i = next((k for k, x in enumerate(a.blaetter) if x is s), 0)
    vor = a.blaetter[i - 1].nummer_text if i > 0 else "---"
    nach = a.blaetter[i + 1].nummer_text if i + 1 < len(a.blaetter) else "---"
    return {"epr_projekt": P.name, "epr_erstellt": _datum(s.erstellt), "epr_geaendert": _datum(s.geaendert),
            "epr_anzahl": str(len(a.blaetter)), "epr_max": a.blaetter[-1].nummer_text if a.blaetter else "",
            "epr_vor": vor, "epr_nach": nach, "epr_znr": a.znr,
            "epr_eigentuemer": P.eigentuemer.replace("\r\n", "\n"), "epr_kunde": P.kunde.replace("\r\n", "\n"),
            "epr_status": ""}


def folio_eigenschaften(qet_text, je_folio):
    """Folio-Eigenschaften (Schriftfeldvariablen) in die gespeicherte .qet schreiben: <properties> als erstes Kind
    jedes <diagram> (Folio = order − 1); leere Einträge derselben Namen, die QET für unbekannte Variablen der
    Vorlage anlegt, entfallen."""
    namen = {k for w in je_folio.values() for k in w}
    for k in namen:
        qet_text = re.sub(r'\s*<property (?:show="[^"]*" )?name="' + re.escape(k) + r'"(?: show="[^"]*")?\s*'
                          r'(?:/>|>\s*</property>)', "", qet_text)
    qet_text = re.sub(r"<properties>\s*</properties>", "", qet_text)

    def ersetzen(m):
        folio = int(re.search(r'\border="(\d+)"', m.group(0)).group(1)) - 1
        werte = je_folio.get(folio)
        if not werte:
            return m.group(0)
        eig = "".join(f'<property show="1" name="{k}">{html.escape(v, quote=False)}</property>'
                      for k, v in werte.items())
        return m.group(0) + f"<properties>{eig}</properties>"
    return re.sub(r"<diagram [^>]*>", ersetzen, qet_text)


class Teil:
    """Ein gesetztes QET-Bauteil (Plan-Teil) mit seinem Bauteil und der Szenenlage."""

    def __init__(self, t, bauteil, x, y):
        self.t, self.b, self.x, self.y = t, bauteil, x, y

    def an(self, schluessel):
        u, ax, ay, r = self.b.anschluesse[schluessel]
        return u, (round(self.x + ax, 2), round(self.y + ay, 2)), r


def umsetzen(quelle, ziel_qet, pdf=False, collection=False, datenbank=None):
    """datenbank: Ordner der Programmbibliothek (Gruppen.tfi) für die Herstellernamen der Artikel; ohne Angabe
    EPR_DATENBANK bzw. der Ordner „Datenbank“ neben dem Projekt."""
    _fortschritt(2, "lesen")
    os.makedirs(os.path.dirname(os.path.abspath(ziel_qet)), exist_ok=True)
    if collection:
        return _umsetzen(quelle, ziel_qet, pdf, datenbank)
    with S.nur_im_projekt(os.path.dirname(os.path.abspath(ziel_qet))):
        return _umsetzen(quelle, ziel_qet, pdf, datenbank)


def aufbauen(P, plan, u):
    """Modell -> Plan-Operationen. Gibt (je_blatt-Grafik, Verknüpfungs-Operationen) zurück; zählt in u.stat."""
    stat = u.stat
    je_blatt, spaet = {}, []
    teil_je_id = {}                                  # (Anlage-Kennung, Objekt-Kennung) -> Teil
    leisten = {}                                     # (Anlage, Leiste) -> [(Index, folio, Teil)]
    verweise = {}                                    # (Anlage, OBJ-Kennung) -> (folio, Teil, Objekt, Blatt)
    ketten, schienen_pfeile = schienen_ketten(P, u)  # Sammelschienen über mehrere Blätter
    schiene_info = {}                                # (Anlage, OBJ-Kennung) -> (Blatt, Rahmen, Objekt, Teil)

    for a in P.anlagen:
        kz = E.Kennzeichen(P, a)
        haupt = {v.haupt[0] for s in a.blaetter for v in s.symbole if v.haupt}
        schiene = {sm.id: sm for sm in a.sammelschienen}
        for s in a.blaetter:
            if not s.schaltplan:
                stat["blatt_berechnet"] += 1
                u.frage(f"Blatt {s.nummer_text} „{s.name}“ ist ein {E.BLATTART.get(s.art, s.art)} – in QET aus "
                        "den Auswertungen (Bestellliste, Klemmenplan, Inhaltsverzeichnis) neu erzeugen.")
                continue
            _fortschritt(5 + 70 * len(plan.blaetter) / max(1, sum(len(x.blaetter) for x in P.anlagen)), "blatt")
            b = plan.blatt(s.name or f"Blatt {s.nummer_text}", a.kuerzel, s.ort, s.nummer_text)
            b.ops.append({"op": "set_folio", "folio": b.folio, "property": "author", "value": a.von})
            rahmen = Rahmen(a, s)
            b.ops += rahmen.ops(b.folio)
            vorlage = u.schriftfeld_fuer(a, rahmen)
            if vorlage:
                u.vorlage_je_folio[b.folio] = vorlage
                u.foliovars[b.folio] = schriftfeld_variablen(P, a, s)
            stat["blaetter"] += 1
            shapes, inputs, bilder = [], [], []
            em_t, em_w, em_v = u._em(a.schrift_titel), u._em(a.schrift_wert), u._em(a.schrift_verbindung)
            u.belegung = u.belegung_je_folio.setdefault(b.folio, [])
            for o in s.objekte:
                if o.art == E.OBJ_VERWEIS:
                    u.belegung.append(_pfeil_rechteck(o, *rahmen.p(o.pos)))
                for art_ in schienen_pfeile.get((a.id, o.id), ()):
                    x_, y_, r_, _ = _schienen_pfeil_lage(o, art_, rahmen)
                    u.belegung.append(_pfeil_rechteck_bei(x_, y_, r_))
            offen = []                               # (Teil, Bauteil, Text, Info, Rechteck)

            # Symbole
            for v in s.symbole:
                d = P.symbole.get(v.symbol_id)
                if d is None:
                    stat["symbol_ohne_definition"] += 1
                    u.frage(f"Blatt {s.nummer_text}: Symbol „{v.name}“ ohne Definition im Projekt – fehlt.")
                    continue
                rolle = None
                if v.id in haupt:
                    rolle = "master"
                elif v.haupt and v.haupt[0]:
                    zustand, herkunft = kontakt_zustand(kz.gezeichnete_anschluesse(v), d.name)
                    rolle = "slave:" + zustand
                    stat[f"kontakt_zustand_{herkunft}"] += 1
                bt = u.symbol_bauteil(a, v, d, rolle)
                x, y = rahmen.p(v.pos)
                label = kz.wert.get(v.id, "")
                infos = {}
                # Kontakt mit Hauptsymbol (OWR): das Programm zeigt seinen Wert nicht (er gehört zur Spule; am
                # Original-PDF geprüft), QET auch nicht
                wert_ = "" if rolle and rolle.startswith("slave") else v.wert
                if wert_:
                    infos["description"] = wert_
                if v.funktion:
                    infos["function"] = v.funktion
                btl = P.bauteile.get(v.bauteil_id) if v.bauteil_id else None
                hst = ""
                if btl:
                    infos.update({"designation": btl.name, "model": btl.typ, "manufacturer_reference": btl.artikel,
                                  "machine_manufacturer_reference": btl.intern})
                    hst = E.hersteller(P, btl)
                    if hst:
                        infos["manufacturer"] = hst
                        stat["artikel_hersteller"] += 1
                    elif btl.hersteller_id:
                        stat["artikel_hersteller_offen"] += 1
                    stat["artikel"] += 1
                elif v.bauteil_id:
                    u.frage(f"Blatt {s.nummer_text}: Bauteil {label or v.name} verweist auf einen Artikel, den das "
                            "Projekt nicht enthält.")
                t = b.setze(bt.pfad, x, y, label=label, infos=infos, label_xy=())
                for r_ in bt.textrechtecke:
                    u.belegung.append((x + r_[0], y + r_[1], x + r_[2], y + r_[3]))
                for text_, info_, lage_, ausr_, senk_, em_ in (
                        (label, "label", v.titel_lage, v.titel_ausr, v.titel_aufrecht, em_t),
                        (wert_, "description", v.wert_lage, v.wert_ausr, v.wert_aufrecht, em_w)):
                    if text_:
                        w_ = u.schrift.breite(text_, em_)
                        # Slave: QET schreibt seinen Querverweis (/Blatt/Spalte) unter das Kennzeichen
                        zeilen_ = 2 if info_ == "label" and rolle and rolle.startswith("slave") else 1
                        h_ = zeilen_ * em_ * u.schrift.zelle
                        ax_, ay_ = x + lage_[0] * K, y + lage_[1] * K
                        if zeilen_ == 2:
                            # Kontakt: Kennzeichen und Querverweis darunter bilden einen Block, der wie beim
                            # Verweistext eine Titelzeile unter der Lage endet (Original-PDF)
                            ay_ -= em_ * VERWEIS_KLEIN * u.schrift.zelle
                        if senk_ == 1:
                            # senkrecht (VSY @51/@63 = 1, am Original-PDF geprüft): von unten nach oben gelesen,
                            # die Lage ist die linke Kante, die Ausrichtung gilt in Leserichtung
                            unten_ = ay_ + w_ * (0, 0.5, 1)[min(2, ausr_)]
                            offen.append((t, bt, info_, (ax_, unten_ - w_, ax_ + h_, unten_), x, y, True))
                        else:
                            lx_ = ax_ - w_ * (0, 0.5, 1)[min(2, ausr_)]
                            offen.append((t, bt, info_, (lx_, ay_, lx_ + w_, ay_ + h_), x, y, False))
                teil_je_id[(a.id, v.id)] = Teil(t, bt, x, y)
                stat["symbole"] += 1
                stat["anschluesse"] += len(bt.anschluesse)
                u.geraete.append((label, d.name, v.wert, v.funktion, btl.artikel if btl else "",
                                  btl.name if btl else "", hst, f"{a.kuerzel}/{s.nummer_text}"))

            for t, bt, info_, r_, x, y, senk_ in offen:
                q = u.frei(r_)
                idx_ = _dyn_index_pfad(bt.pfad, info_)
                werte_ = (("x", q[0] - x - QET_RAND), ("y", q[1] - y - QET_RAND))
                if senk_:                          # um 270° gedreht: die Textlage ist dann die linke untere Ecke
                    werte_ = (("x", q[0] - x - QET_RAND), ("y", q[3] - y + QET_RAND), ("rotation", 270))
                for k_, w_ in werte_:
                    plan.lagen.append({"op": "set_element_text", "folio": b.folio, "element": t.ref,
                                       "index": idx_, "property": k_, "value": _f(w_)})

            # Seiten der Klemmen, an denen Leitungen enden
            obj_je_id = {o.id: o for o in s.objekte}
            klemmseiten = collections.defaultdict(set)
            for c in s.verbindungen:
                if not c.punkte:
                    continue
                for e_, pt_, nb_ in ((c.von, c.punkte[0], c.punkte[1] if len(c.punkte) > 1 else None),
                                     (c.nach, c.punkte[-1], c.punkte[-2] if len(c.punkte) > 1 else None)):
                    if e_[0] == E.ENDE_KLEMME and e_[1] in obj_je_id:
                        klemmseiten[e_[1]].add(_klemmen_seite(obj_je_id[e_[1]], pt_, nb_))

            # Objekte
            for o in s.objekte:
                x, y = rahmen.p(o.pos)
                if o.art == E.OBJ_KLEMME:
                    bt = u.klemme_bauteil(em_t, klemmseiten.get(o.id))
                    label = kz.wert.get(o.id, "")
                    leiste, idx = kz.klemme.get(o.id, (kz.leiste_je_nr.get(o.leiste_nr), o.klemme_nr))
                    infos = {"terminal_strip": leiste.kennzeichen} if leiste else {}
                    w = u.schrift.breite(label, em_t)
                    lx = x + o.text_lage[0] * K - w * (0, 0.5, 1)[min(2, o.text_ausr)]
                    ly = y + o.text_lage[1] * K
                    u.belegung.append((x - KREIS * K, y - KREIS * K, x + KREIS * K, y + KREIS * K))
                    q = u.frei((lx, ly, lx + w, ly + em_t * u.schrift.zelle)) if label else (lx, ly)
                    t = b.setze(bt.pfad, x, y, label=label, infos=infos,
                                label_xy=(round(q[0] - x - QET_RAND, 2), round(q[1] - y - QET_RAND, 2)))
                    teil_je_id[(a.id, o.id)] = Teil(t, bt, x, y)
                    if leiste:
                        leisten.setdefault((a.id, leiste.kennzeichen, a.kuerzel), []).append((idx or 0, b.folio, t))
                    else:
                        u.frage(f"Blatt {s.nummer_text}: Klemme {label} gehört zu keiner Klemmleiste der Anlage.")
                    stat["klemmen"] += 1
                elif o.art == E.OBJ_SCHIENE:
                    if not rahmen.auf_papier(o.pos):
                        stat["sammelschiene_ausserhalb"] += 1
                        u.frage(f"Blatt {s.nummer_text}: Sammelschiene außerhalb des Papiers ({o.pos[0] / 10:g} mm, "
                                f"{o.pos[1] / 10:g} mm) weggelassen; Abgänge laufen zur sichtbaren Schiene gleichen "
                                "Namens.")
                        continue
                    laenge = max(0, o.laenge)
                    bt = u.schiene_bauteil(laenge)
                    t = b.setze(bt.pfad, x, y, label="", label_xy=())
                    teil_je_id[(a.id, o.id)] = Teil(t, bt, x, y)
                    schiene_info[(a.id, o.id)] = (b, rahmen, o, teil_je_id[(a.id, o.id)])
                    sm = schiene.get(o.schiene_id)
                    name = sm.kuerzel if sm else ""
                    if name:
                        w = u.schrift.breite(name, em_t)
                        lx = x + o.text_lage[0] * K - w * (0, 0.5, 1)[min(2, o.text_ausr)]
                        ly = y + o.text_lage[1] * K
                        q = u.frei((lx, ly, lx + w, ly + em_t * u.schrift.zelle))
                        inputs += u.blatt_text(name, q[0], q[1], em_t)
                    if sm is None:
                        u.frage(f"Blatt {s.nummer_text}: Sammelschiene ohne Eintrag in der Anlage (SMS).")
                    stat["sammelschienen"] += 1
                elif o.art == E.OBJ_VERWEIS:
                    verweise[(a.id, o.id)] = (b, o, s, x, y, a)
                elif o.art == E.OBJ_KONTAKTSPIEGEL:
                    stat["kontaktspiegel"] += 1
                else:
                    stat[f"objekt_art_{o.art}"] += 1
                    u.frage(f"Blatt {s.nummer_text}: Objekt der Art {o.art} ist nicht entschlüsselt und fehlt.")

            # Zeichnungen
            for nr_, zc in enumerate(s.zeichnungen):
                u.zeichnung(zc, rahmen, shapes, inputs, bilder, nr_)
                stat["zeichnungen"] += 1
            je_blatt[b.folio] = [shapes, inputs, bilder, a, s, b, rahmen, kz]

    # Verweise: Paare über den Gegenverweis (@48); gehend ist der auf dem früheren Folio
    paare, gesehen = [], set()
    for (aid, oid), (b, o, s, x, y, a) in verweise.items():
        if (aid, oid) in gesehen:
            continue
        g = verweise.get((aid, o.gegen)) if o.gegen else None
        if g is not None and g[1].gegen == oid:
            gesehen |= {(aid, oid), (aid, o.gegen)}
            paare.append(((aid, oid), (aid, o.gegen)))
    gehend = {}
    for p_, q_ in paare:
        op_, oq_ = verweise[p_][1], verweise[q_][1]
        if op_.kommend != oq_.kommend:           # OBJ @60: der kommende ist der mit der Spitze zum Anschluss
            gehend[p_], gehend[q_] = not op_.kommend, not oq_.kommend
            continue
        fp, fq = verweise[p_][0].folio, verweise[q_][0].folio
        erst = p_ if (fp, verweise[p_][4]) <= (fq, verweise[q_][4]) else q_
        gehend[erst], gehend[q_ if erst == p_ else p_] = True, False
    em_klein = {a.id: u._em(a.schrift_titel) * VERWEIS_KLEIN for a in P.anlagen}
    for key, (b, o, s, x, y, a) in verweise.items():
        qv = (verweis_rest(o.titel), round(em_klein[a.id], 2)) if key in gehend else None
        bt = u.verweis_bauteil(o.richtung, gehend.get(key, not o.kommend), o.kommend, qv)
        t = b.setze(bt.pfad, x, y, label="", label_xy=())
        teil_je_id[key] = Teil(t, bt, x, y)
        if key not in gehend:
            stat["verweis_ohne_partner"] += 1
            if o.titel and "%O" not in o.titel and not o.gegen:
                stat["verweis_nur_text"] += 1          # Verweis als Hinweis („Schaltschrank“): Text ohne Ziel
            else:
                u.frage(f"Blatt {s.nummer_text}: Verweis bei ({o.pos[0] / 10:g} mm, {o.pos[1] / 10:g} mm) hat keinen "
                        "Gegenverweis – unverknüpft übernommen.")
        stat["verweise"] += 1

    # Leitungen je Blatt
    for folio, eintrag in je_blatt.items():
        shapes, inputs, bilder, a, s, b, rahmen, kz = eintrag
        _leitungen(P, u, a, s, b, rahmen, kz, teil_je_id, inputs)
        _fortschritt(75 + 10 * folio / max(1, len(je_blatt)), "verbindungen")

    # Verweistexte wie das Programm (am Original-PDF eines EP16-Projekts geprüft): Titel des Verweises (OBJ TIT), %O
    # darin = was am Gegenverweis hängt („Gerät-Anschluss“, Klemme „Leiste-Nummer“); darunter kleiner „Blatt/Pfad“
    # des Gegenverweises und der Rest des Titels hinter %O. Ohne Titel wie %O.
    angeschlossen = collections.defaultdict(list)
    for a in P.anlagen:
        kz = E.Kennzeichen(P, a)
        for s in a.blaetter:
            for c in s.verbindungen:
                for e1, e2 in ((c.von, c.nach), (c.nach, c.von)):
                    if e1[0] == E.ENDE_VERWEIS and e2[0] == E.ENDE_SYMBOL:
                        sv = kz.symbol_je_id.get(e2[1])
                        n = kz.anschlussname(sv[1], e2[2]) if sv else None
                        angeschlossen[(a.id, e1[1])].append(f"{kz.wert.get(e2[1], '')}-{n}" if n else
                                                            kz.wert.get(e2[1], ""))
                    elif e1[0] == E.ENDE_VERWEIS and e2[0] == E.ENDE_KLEMME:
                        angeschlossen[(a.id, e1[1])].append(klemme_text(kz, e2[1]))
    belegt = u.belegung_je_folio
    for key, (b, o, s, x, y, a) in sorted(verweise.items(), key=lambda kv: (kv[1][0].folio, kv[1][4], kv[1][3])):
        g = (key[0], o.gegen)
        ziel = [t for t in angeschlossen.get(g, []) if t]
        partner = verweise.get(g) if o.gegen else None
        zeile1, zeile2 = verweis_zeilen(o.titel, ziel[0] if ziel else "",
                                        verweis_querverweis(partner) if partner else "")
        if not zeile1.strip():
            u.stat["verweis_ohne_text"] += 1
            if not zeile2.strip():
                continue
        em = u._em(a.schrift_titel)
        em2 = em * VERWEIS_KLEIN
        w = max(u.schrift.breite(zeile1, em), u.schrift.breite(zeile2, em2))
        h1, h2 = em * u.schrift.zelle, (em2 * u.schrift.zelle if zeile2 else 0)
        lx, ly = x + o.text_lage[0] * K, y + o.text_lage[1] * K
        # Lage OBJ @8/@12: der Textblock (Titelzeile, darunter die Querverweiszeile) endet eine Titelzeilenhöhe
        # unter ihr, d. h. eine einzelne Zeile beginnt auf der Lage (am Original-PDF geprüft, ein- und zweizeilig);
        # waagerecht nach @18. Das Programm verschiebt nichts, auch wenn sich Texte berühren.
        oben = -h2
        if o.text_senkrecht:
            # um 90° gedreht (OBJ @19), von unten nach oben gelesen, Titelzeile links auf der Lage; die
            # Querverweiszeile steht klein in derselben Zeile dahinter (Original-PDF)
            w1 = u.schrift.breite(zeile1, em)
            w2 = u.schrift.breite(" " + zeile2, em2) if zeile2 else 0
            start = ly + (w1 + w2) * (0, 0.5, 1)[min(2, o.text_ausr)]
            belegt.setdefault(b.folio, []).append((lx, start - w1 - w2, lx + h1, start))
            je_blatt[b.folio][1].extend(u.blatt_text(zeile1, lx, start, em, 0, 90))
            if zeile2 and key in gehend:            # QET-Querverweis des Verweises, um 270° gedreht
                t_ = teil_je_id[key]
                for k_, w_ in (("x", lx + h1 - h2 - x - QET_RAND),
                               ("y", start - w1 - u.schrift.breite(" ", em2) - y + QET_RAND), ("rotation", 270)):
                    plan.lagen.append({"op": "set_element_text", "folio": b.folio, "element": t_.t.ref,
                                       "index": 0, "property": k_, "value": _f(w_)})
            elif zeile2:
                je_blatt[b.folio][1].extend(u.blatt_text(" " + zeile2, lx + h1 - h2, start - w1, em2, 0, 90))
            continue
        lx0 = lx - w * (0, 0.5, 1)[min(2, o.text_ausr)]
        wahl = (lx0, ly + oben, lx0 + w, ly + oben + h1 + h2)
        belegt.setdefault(b.folio, []).append(wahl)
        mitte = (wahl[0] + w * (0, 0.5, 1)[min(2, o.text_ausr)])
        spalte = min(2, o.text_ausr)
        je_blatt[b.folio][1].extend(u.blatt_text(zeile1, mitte, wahl[1], em, spalte))
        if zeile2 and key in gehend:
            # „Blatt/Pfad“ als Text des QET-Folioverweises (Formel %F/%c, folgt dem Gegenverweis); Lage wie im
            # Programm unter der Titelzeile
            t_ = teil_je_id[key]
            w2 = u.schrift.breite(zeile2, em2)
            for k_, w_ in (("x", mitte - w2 * (0, 0.5, 1)[spalte] - x - QET_RAND),
                           ("y", wahl[1] + h1 - y - QET_RAND)):
                plan.lagen.append({"op": "set_element_text", "folio": b.folio, "element": t_.t.ref,
                                   "index": 0, "property": k_, "value": _f(w_)})
        elif zeile2:
            je_blatt[b.folio][1].extend(u.blatt_text(zeile2, mitte, wahl[1] + h1, em2, spalte))
    if stat["verweis_ohne_text"]:
        u.frage(f"{stat['verweis_ohne_text']} Verweise ohne Text: am Gegenverweis hängt kein Symbolanschluss und "
                "keine Klemme (meist fehlt der Gegenverweis).")
    for p_, q_ in paare:
        tp, tq = teil_je_id[p_], teil_je_id[q_]
        if not gehend[p_]:
            tp, tq = tq, tp
        spaet.append({"op": "link_elements", "folio": tp.t.blatt.folio, "element": tp.t.ref,
                      "to_folio": tq.t.blatt.folio, "to": tq.t.ref})
        stat["verweise_verknuepft"] += 1

    # Sammelschienen gleicher Kennung auf mehreren Blättern (Anleitung 7.1: eine Sammelschiene wird nur einmal je
    # Anlage angelegt und auf jedem Blatt platziert) als Kette verknüpfter QET-Folienverweise: am Ende der Schiene
    # ein gehender, am Anfang der nächsten ein kommender Verweis, beide über einen Leiter an der Schiene
    for a, name, kette in ketten:
        for k in range(len(kette) - 1):
            ka, kb = (a.id, kette[k]), (a.id, kette[k + 1])
            if ka not in schiene_info or kb not in schiene_info:
                continue
            tp = _schienen_pfeil(u, schiene_info[ka], "aus")
            tq = _schienen_pfeil(u, schiene_info[kb], "ein")
            spaet.append({"op": "link_elements", "folio": tp.t.blatt.folio, "element": tp.t.ref,
                          "to_folio": tq.t.blatt.folio, "to": tq.t.ref})
            stat["schienen_verknuepft"] += 1

    # Master/Slave
    for a in P.anlagen:
        for s in a.blaetter:
            for v in s.symbole:
                if not v.haupt or not v.haupt[0]:
                    continue
                ts, tm = teil_je_id.get((a.id, v.id)), teil_je_id.get((a.id, v.haupt[0]))
                if ts is None or tm is None:
                    stat["querverweis_ohne_haupt"] += 1
                    u.frage(f"Blatt {s.nummer_text}: Kontakt „{v.name}“ verweist auf ein Hauptsymbol, das es "
                            "nicht (mehr) gibt.")
                    continue
                spaet.append({"op": "link_elements", "folio": ts.t.blatt.folio, "element": ts.t.ref,
                              "to_folio": tm.t.blatt.folio, "to": tm.t.ref})
                stat["kontakte_verknuepft"] += 1

    # Klemmleisten (QET-Klemmleiste je KLM, Klemmen in der Reihenfolge der Leiste)
    for n, ((aid, name, anl), klemmen) in enumerate(sorted(leisten.items(), key=lambda kv: kv[0][1])):
        ident = f"leiste{n}"
        spaet.append({"op": "add_terminal_strip", "installation": anl, "location": "", "name": name, "id": ident})
        for idx, folio, t in sorted(klemmen, key=lambda k: (k[0], k[1])):
            spaet.append({"op": "add_to_strip", "strip": "$" + ident, "folio": folio, "element": t.ref})
        stat["klemmleisten"] += 1
    return je_blatt, spaet


@functools.lru_cache(maxsize=None)
def _dyn_index_pfad(pfad, info):
    import xml.etree.ElementTree as ET
    root = ET.parse(S.datei(pfad)).getroot()
    dyn = list(root.iter("dynamic_text"))
    return next((i for i, t in enumerate(dyn) if (t.findtext("info_name") or "") == info), 0)


def _dyn_index(sym, info):
    return _dyn_index_pfad(sym.pfad, info)


def _leitungen(P, u, a, s, b, rahmen, kz, teil_je_id, inputs):
    """Verbindungen eines Blatts als QET-Leiter. Endet eine Leitung auf einer anderen (Art 3) oder auf einer
    Sammelschiene (Art 2), läuft der QET-Leiter auf deren Weg bis zu einem Anschluss weiter (QET verbindet Leiter
    nur an Anschlüssen; den Abzweigpunkt zeichnet es selbst)."""
    stat = u.stat
    leitung = {c.id: c for c in s.verbindungen}
    objekt = {o.id: o for o in s.objekte}
    paare = set()
    anzahl, netz, eigenschaften = collections.Counter(), _Vereinigung(), []

    def anker(art, oid, pin, punkt, nachbar, c, besucht):
        """-> (Teil, Anschlussschlüssel, Zusatzweg in 1/10 mm vom Endpunkt weg) oder None."""
        if art == E.ENDE_SYMBOL:
            t = teil_je_id.get((a.id, oid))
            if t is None or pin not in t.b.anschluesse:
                return None
            return t, pin, []
        if art == E.ENDE_KLEMME:
            t = teil_je_id.get((a.id, oid))
            if t is None:
                return None
            o = objekt.get(oid)
            r = _klemmen_seite(o, punkt, nachbar) if o else "s"
            if r not in t.b.anschluesse:
                r = next(iter(t.b.anschluesse))
                stat["klemme_seite_ersetzt"] += 1
            return t, r, []
        if art == E.ENDE_VERWEIS:
            t = teil_je_id.get((a.id, oid))
            return (t, 0, []) if t is not None else None
        if art == E.ENDE_SCHIENE:
            o = objekt.get(oid)
            t = teil_je_id.get((a.id, oid))
            if t is None or o is None or not _auf_schiene(punkt, o):
                # Kennung einer gelöschten/verschobenen Schiene: die sichtbare Schiene, auf der der Punkt liegt,
                # sonst die gleichen Namens, die über/unter dem Punkt durchläuft
                kand = [x for x in s.objekte if x.art == E.OBJ_SCHIENE and (a.id, x.id) in teil_je_id
                        and x.pos[0] - 2 <= punkt[0] <= x.pos[0] + x.laenge + 2]
                auf = [x for x in kand if _auf_schiene(punkt, x)]
                gleich = [x for x in kand if o is not None and x.schiene_id == o.schiene_id]
                if t is not None and o is not None and not auf:
                    pass                                   # Ende kurz vor der Schiene: senkrecht verlängern
                elif auf or gleich:
                    o = (auf or sorted(gleich, key=lambda x: abs(x.pos[1] - punkt[1])))[0]
                    t = teil_je_id[(a.id, o.id)]
                    stat["schiene_ueber_namen"] += 1
                else:
                    return None
            yb = o.pos[1]
            zusatz = [] if punkt[1] == yb else [(punkt[0], yb)]
            return t, 0, zusatz + [o.pos]
        if art == E.ENDE_LEITUNG:
            return abzweig(oid, punkt, c, besucht)
        return None

    def abzweig(oid, punkt, c, besucht):
        ziel = leitung.get(oid)
        kandidaten = [ziel] if ziel is not None else []
        if not kandidaten or _auf_weg(punkt, ziel.punkte) is None:
            kandidaten = [w for w in s.verbindungen if w is not c and _auf_weg(punkt, w.punkte)] or kandidaten
        for w in kandidaten:
            if w.id in besucht:
                continue
            seg = _auf_weg(punkt, w.punkte)
            if seg is None:
                continue
            i = seg
            zum_anfang = [punkt] + list(reversed(w.punkte[:i + 1]))
            zum_ende = [punkt] + list(w.punkte[i + 1:])
            wahl = []
            for weg, ende, nb in ((zum_anfang, w.von, w.punkte[1] if len(w.punkte) > 1 else None),
                                  (zum_ende, w.nach, w.punkte[-2] if len(w.punkte) > 1 else None)):
                r = anker(ende[0], ende[1], ende[2], weg[-1], nb, w, besucht | {w.id, c.id})
                if r is not None:
                    wahl.append((_laenge(weg + r[2]), r[0], r[1], weg[1:] + r[2]))
            if wahl:
                wahl.sort(key=lambda k: k[0])
                return wahl[0][1], wahl[0][2], wahl[0][3]
        return None

    for c in s.verbindungen:
        if not c.punkte:
            stat["leitung_ohne_punkte"] += 1
            continue
        p0, pn = c.punkte[0], c.punkte[-1]
        nb0 = c.punkte[1] if len(c.punkte) > 1 else None
        nbn = c.punkte[-2] if len(c.punkte) > 1 else None
        r1 = anker(c.von[0], c.von[1], c.von[2], p0, nb0, c, {c.id})
        r2 = anker(c.nach[0], c.nach[1], c.nach[2], pn, nbn, c, {c.id})
        if r1 is None or r2 is None:
            for r_, e_, p_ in ((r1, c.von, p0), (r2, c.nach, pn)):
                if r_ is None:
                    stat["ende_offen"] += 1
                    u.frage(f"Blatt {s.nummer_text}: Leitungsende bei ({p_[0] / 10:g} mm, {p_[1] / 10:g} mm) "
                            f"(Art {e_[0]}) findet keinen Anschluss – als offenes Ende gezeichnet.")
            bt = u.ende_bauteil()
            if r1 is None:
                x, y = rahmen.p(p0)
                t = b.setze(bt.pfad, x, y, label="", label_xy=())
                r1 = (Teil(t, bt, x, y), _richtung(*((nb0[0] - p0[0], nb0[1] - p0[1]) if nb0 else (0, 1))), [])
            if r2 is None:
                x, y = rahmen.p(pn)
                t = b.setze(bt.pfad, x, y, label="", label_xy=())
                r2 = (Teil(t, bt, x, y), _richtung(*((nbn[0] - pn[0], nbn[1] - pn[1]) if nbn else (0, -1))), [])
        (t1, k1, z1), (t2, k2, z2) = r1, r2
        u1, a1, _ = t1.an(k1)
        u2, a2, _ = t2.an(k2)
        weg = list(reversed(z1)) + list(c.punkte) + list(z2)
        if (t1 is t2 and k1 == k2) or (len(weg) <= 2 and a1 == a2):
            stat["leitung_in_sich"] += 1
            continue
        paar = frozenset(((t1.t.ref, u1), (t2.t.ref, u2)))
        if paar in paare:
            stat["leitung_doppelt"] += 1
            continue
        paare.add(paar)
        anzahl[(t1.t.ref, u1)] += 1
        anzahl[(t2.t.ref, u2)] += 1
        netz.vereine((t1.t.ref, u1), (t2.t.ref, u2))
        szene = _anpassen([rahmen.p(q) for q in weg], a1, a2)
        b.ops.append({"op": "add_conductor", "folio": b.folio, "from": t1.t.ref, "from_terminal": u1,
                      "to": t2.t.ref, "to_terminal": u2})
        ecken = szene[1:-1]
        if ecken:
            b.ops.append({"op": "set_conductor_path", "folio": b.folio, "from": t1.t.ref, "from_terminal": u1,
                          "to": t2.t.ref, "to_terminal": u2,
                          "corners": ";".join(f"{_f(x)},{_f(y)}" for x, y in ecken)})
        gerade = all(abs(szene[i][0] - szene[i + 1][0]) < 0.01 or abs(szene[i][1] - szene[i + 1][1]) < 0.01
                     for i in range(len(szene) - 1))
        stat["leitungen"] += 1
        stat["leitungen_gerade" if gerade else "leitungen_schraeg"] += 1
        la = P.leitungsarten.get(c.leitungsart)
        if la:
            farbe = la["farbe"]
            props = []
            if farbe:
                props.append(("color", "#%02x%02x%02x" % (farbe & 0xFF, (farbe >> 8) & 0xFF, (farbe >> 16) & 0xFF)))
            if la["querschnitt"]:
                props.append(("conductor_section", _f(la["querschnitt"] / 100)))
            if la["stil"] in (1, 2, 3):
                props.append(("style", {1: "dashed", 2: "dashdotted", 3: "dashed"}[la["stil"]]))
            if props:
                eigenschaften.append(((t1.t.ref, u1), props))
        elif c.leitungsart not in (0,):
            u.frage(f"Leitungsart Nr. {c.leitungsart} fehlt in der Projektliste (LTG).")
        for bz in c.beschriftung:
            if bz["text"].strip():
                # gezeichnet bei Lage + Versatz (BZD @0/@4); die Lage ist die linke untere Ecke des Texts
                x, y = rahmen.p((bz["pos"][0] + bz["versatz"][0], bz["pos"][1] + bz["versatz"][1]))
                em = u._em(a.schrift_verbindung)
                hoch = BZD_OBERKANTE * em
                winkel = 90 if bz["senkrecht"] else 0
                x, y = (x, y - BZD_SENKRECHT * em) if winkel else (x, y - hoch)
                inputs += u.blatt_text(bz["text"], x, y, em, 0, winkel)
                stat["drahtbeschriftung"] += 1
        u.verbindungen.append((kz.ende(*c.von), kz.ende(*c.nach),
                               la["name"] if la else "", _f(la["querschnitt"] / 100) if la else "",
                               "; ".join(bz["text"] for bz in c.beschriftung), f"{a.kuerzel}/{s.nummer_text}"))
    _eigenschaften_setzen(b, u, anzahl, netz, eigenschaften)


class _Vereinigung:
    def __init__(self):
        self.p = {}

    def finde(self, a):
        self.p.setdefault(a, a)
        while self.p[a] != a:
            self.p[a] = self.p[self.p[a]]
            a = self.p[a]
        return a

    def vereine(self, a, b):
        a, b = self.finde(a), self.finde(b)
        if a != b:
            self.p[b] = a


def _eigenschaften_setzen(b, u, anzahl, netz, eigenschaften):
    """Farbe, Querschnitt, Strichart gelten in QET für das ganze Potential und werden über einen Anschluss mit genau
    einem Leiter gesetzt (setConductorProperty lehnt mehrdeutige ab): je Netz des Blatts einmal."""
    einzeln = collections.defaultdict(list)
    for e, n in anzahl.items():
        if n == 1:
            einzeln[netz.finde(e)].append(e)
    erledigt = set()
    for e, props in eigenschaften:
        g = netz.finde(e)
        if not einzeln[g]:
            u.stat["eigenschaft_ohne_anschluss"] += 1
            continue
        ref, uu = einzeln[g][0]
        for k_, w_ in props:
            if (g, k_) in erledigt:
                continue
            erledigt.add((g, k_))
            b.ops.append({"op": "set_conductor", "folio": b.folio, "element": ref, "terminal": uu,
                          "property": k_, "value": w_})


# Drahtbeschriftung (BZD): Oberkante des Texts 1,45 Geviert über der gespeicherten Lage (am Original-PDF eines
# EP16-Projekts gemessen; die Lage ist die linke untere Ecke, das Programm lässt darunter etwas Luft)
BZD_OBERKANTE = 1.45
BZD_SENKRECHT = 0.57                         # senkrecht: Text rechts der Lage, Anfang 0,57 Geviert darüber (ebenso)


def _klemmen_seite(o, punkt, nachbar):
    """Seite (n/e/s/w), auf der eine Leitung die Klemme erreicht: Endpunkt auf dem Kreis, sonst der Nachbarpunkt."""
    dx, dy = punkt[0] - o.pos[0], punkt[1] - o.pos[1]
    if dx == 0 and dy == 0 and nachbar is not None:
        dx, dy = nachbar[0] - o.pos[0], nachbar[1] - o.pos[1]
    return _richtung(dx, dy)


PFEIL_LAENGE, PFEIL_BREITE = 30, 10          # Verweispfeil in 1/10 mm (Länge, halbe Breite), verweis_bauteil
ABSTAND = 1.0 * 10 * K                       # 1 mm Luft zwischen Pfeil und Text


def _pfeil_richtung(o):
    return [(1, 0), (0, -1), (-1, 0), (0, 1)][round((o.richtung or 0) / 900) % 4]


def _pfeil_rechteck(o, x, y):
    ux, uy = _pfeil_richtung(o)
    tx, ty = x + ux * PFEIL_LAENGE * K, y + uy * PFEIL_LAENGE * K
    b = PFEIL_BREITE * K
    return (min(x, tx) - abs(uy) * b, min(y, ty) - abs(ux) * b, max(x, tx) + abs(uy) * b, max(y, ty) + abs(ux) * b)


SCHIENE_ABSTAND = 25                         # kommender Schienenverweis 2,5 mm vor dem Anfang (1/10 mm)


def schienen_ketten(P, u):
    """Sammelschienen (SMS), die auf mehreren Schaltplanblättern einer Anlage sichtbar liegen -> (Ketten
    [(Anlage, Kürzel, [OBJ-Kennung je Blatt in Blattfolge])], {(Anlage, OBJ): {"ein", "aus"}}). Je Blatt zählt der
    oberste Abschnitt; weitere Abschnitte derselben Schiene auf einem Blatt werden gemeldet."""
    ketten, pfeile = [], {}
    for a in P.anlagen:
        je_sms = collections.defaultdict(list)
        namen = {sm.id: sm.kuerzel for sm in a.sammelschienen}
        for i, s in enumerate(a.blaetter):
            if not s.schaltplan:
                continue
            rahmen = Rahmen(a, s)
            auf = sorted((o for o in s.objekte if o.art == E.OBJ_SCHIENE and o.schiene_id
                          and rahmen.auf_papier(o.pos)), key=lambda o: (o.pos[1], o.pos[0]))
            gesehen = set()
            for o in auf:
                if o.schiene_id in gesehen:
                    u.frage(f"Blatt {s.nummer_text}: Sammelschiene {namen.get(o.schiene_id, '')} liegt mehrmals auf dem "
                            "Blatt; nur der oberste Abschnitt ist mit den anderen Blättern verknüpft.")
                    continue
                gesehen.add(o.schiene_id)
                je_sms[o.schiene_id].append((i, o.id))
        for sid, vork in je_sms.items():
            if len(vork) < 2:
                continue
            kette = [oid for _, oid in sorted(vork)]
            ketten.append((a, namen.get(sid, ""), kette))
            for k, oid in enumerate(kette):
                pf = pfeile.setdefault((a.id, oid), set())
                if k > 0:
                    pf.add("ein")
                if k < len(kette) - 1:
                    pf.add("aus")
    return ketten, pfeile


def _schienen_pfeil_lage(o, art, rahmen):
    """Lage (Szene), Pfeilrichtung (1/10 Grad) und gehend eines Schienenverweises: gehend am rechten Ende nach
    rechts, kommend 2,5 mm vor dem Anfang nach links (zwischen Pfeil und Schiene ein kurzer Leiter)."""
    if art == "aus":
        return (*rahmen.p((o.pos[0] + max(0, o.laenge), o.pos[1])), 0, True)
    return (*rahmen.p((o.pos[0] - SCHIENE_ABSTAND, o.pos[1])), 1800, False)


def _schienen_pfeil(u, info, art):
    b, rahmen, o, ts = info
    x, y, richtung, gehend = _schienen_pfeil_lage(o, art, rahmen)
    bt = u.verweis_bauteil(richtung, gehend)
    t = b.setze(bt.pfad, x, y, label="", label_xy=())
    tp = Teil(t, bt, x, y)
    u0, a0, _ = ts.an(0)
    u1, a1, _ = tp.an(0)
    b.ops.append({"op": "add_conductor", "folio": b.folio, "from": ts.t.ref, "from_terminal": u0,
                  "to": t.ref, "to_terminal": u1})
    b.ops.append({"op": "set_conductor_path", "folio": b.folio, "from": ts.t.ref, "from_terminal": u0,
                  "to": t.ref, "to_terminal": u1, "corners": f"{_f((a0[0] + a1[0]) / 2)},{_f(a0[1])}"})
    u.stat["schienen_verweise"] += 1
    return tp


def _pfeil_rechteck_bei(x, y, richtung):
    ux, uy = [(1, 0), (0, -1), (-1, 0), (0, 1)][round((richtung or 0) / 900) % 4]
    tx, ty = x + ux * PFEIL_LAENGE * K, y + uy * PFEIL_LAENGE * K
    b = PFEIL_BREITE * K
    return (min(x, tx) - abs(uy) * b, min(y, ty) - abs(ux) * b, max(x, tx) + abs(uy) * b, max(y, ty) + abs(ux) * b)


XREF_FORMEL = "%=F/%c"                      # Kontakt -> Spule; QET ab Fork 1.72.3 (%=F)
XREF_ABSTAND = -8                            # px: hebt QETs Kontaktquerverweis an das Kennzeichen (Original-PDF)
VERWEIS_FORMEL = "%F/%c"                     # Folioverweis -> Gegenverweis
VERWEIS_KLEIN = 2 / 3                        # Querverweiszeile unter dem Verweistext: 2/3 der Titelschrift (Original)


def klemme_text(kz, oid):
    """Klemme, wie das Programm sie in Verweistexten nennt: „Leiste-Nummer“ (X1-6; als Kennzeichen X1.6)."""
    k, idx = kz.klemme.get(oid, (None, None))
    if k is not None and idx is not None and k.kennzeichen:
        return f"{k.kennzeichen}-{idx}"
    return kz.wert.get(oid, "")


def verweis_zeilen(titel, angeschlossen, querverweis):
    """-> (erste Zeile, zweite Zeile) eines Verweistexts: %O im Titel = angeschlossen, der Rest hinter %O kommt mit
    dem Querverweis („Blatt/Pfad“) in die zweite Zeile; ein Titel ohne %O steht allein (zweite Zeile nur der
    Querverweis); ohne Titel wie „%O“."""
    t = titel if titel.strip() else "%O"
    if "%O" in t:
        vor, nach = t.split("%O", 1)
        zweite = (querverweis + nach.replace("%O", angeschlossen)).strip()
        return (vor + angeschlossen).strip(), zweite
    return t.strip(), querverweis


def verweis_rest(titel):
    """Was im Verweistitel hinter %O steht (kommt hinter den Querverweis: „%O (Motor)“ -> „ (Motor)“)."""
    return titel.split("%O", 1)[1].replace("%O", "") if "%O" in titel else ""


def verweis_querverweis(partner):
    """„Blatt/Pfad“ eines Verweises (Eintrag aus verweise: Blatt, Objekt, Blattmodell, x, y, Anlage): Blattnummer
    und Strompfad (Spalte) seiner Lage, gezählt ab 1 bzw. ab 0 (ANL @196). Das Programm rechnet mit ganzzahliger
    Pfadbreite in 1/10 mm (2870 // 8 = 358): am Original-PDF eines EP16-Projekts an Verweisen nahe einer Pfadgrenze
    bestätigt (x 2556 -> (2556 − 50) // 358 = 7 -> Pfad 8; mit 358,75 wäre es Pfad 7)."""
    _, o, s, _, _, a = partner
    rahmen = Rahmen(a, s)
    pfade = max(1, rahmen.pfade)
    breite = (rahmen.b - rahmen.l - rahmen.r) // pfade
    spalte = int((o.pos[0] - rahmen.l) // breite) if breite > 0 else 0
    spalte = max(0, min(pfade - 1, spalte)) + (0 if a.pfad_ab_null else 1)
    return f"{s.nummer_text}/{spalte}"


def _ueberlappt(a, b, luft=0.3):
    return a[0] < b[2] - luft and b[0] < a[2] - luft and a[1] < b[3] - luft and b[1] < a[3] - luft


def _auf_schiene(p, o):
    return abs(p[1] - o.pos[1]) <= 1.5 and o.pos[0] - 2 <= p[0] <= o.pos[0] + o.laenge + 2


def _auf_weg(p, punkte):
    """Index des Abschnitts von punkte, auf dem p liegt, oder None."""
    for i in range(len(punkte) - 1):
        if _auf_strecke(p, punkte[i], punkte[i + 1]) is not None:
            return i
    if len(punkte) == 1 and math.dist(p, punkte[0]) <= 1.5:
        return 0
    return None


# ---------------------------------------------------------------- Erzeugen

def _ersetzen(op, werte):
    neu = {}
    for k, v in op.items():
        if isinstance(v, str) and v.startswith("$") and v[1:] in werte:
            v = werte[v[1:]]
        neu[k] = v
    return neu


def _refs(op):
    return {v[1:] for k, v in op.items() if isinstance(v, str) and v.startswith("$") and k != "id"}


def ausfuehren(q, binary, leer, ops, ziel, versuche=40):
    """Operationen ausführen; eine abgelehnte Operation hält den Rest nicht auf: der Lauf geht mit dem gespeicherten
    Zwischenstand und den Ergebnissen der bisherigen Operationen ($-Namen) weiter."""
    werte, fehl, quelle, rest = {}, [], leer, list(ops)
    tmp = ziel + ".zwischen.qet"
    while rest and versuche > 0:
        versuche -= 1
        bekannt = set(werte)
        definiert = set()
        gefiltert = []
        for op in rest:
            if _refs(op) - bekannt - definiert:
                fehl.append((op, "Bezug auf ein nicht angelegtes Objekt"))
                continue
            if op.get("id"):
                definiert.add(op["id"])
            gefiltert.append(op)
        if not gefiltert:
            break
        try:
            r = q.tool_edit(binary, quelle, gefiltert, ziel, timeout=3000)
        except Exception as e:                      # Skript nicht erzeugbar (z. B. Wert ungültig)
            fehl.append(({}, f"Bearbeitung abgebrochen: {e}"))
            break
        recs = r.get("operations", [])
        for rec in recs:
            i = rec.get("index")
            if rec.get("succeeded") and i is not None and gefiltert[i].get("id"):
                werte[gefiltert[i]["id"]] = rec.get("result")
        schlecht = [rec for rec in recs if not rec.get("succeeded")]
        if not schlecht:
            if len(recs) < len(gefiltert) and not r.get("ok", True):
                fehl.append((gefiltert[len(recs)] if len(recs) < len(gefiltert) else {}, r.get("hint") or "Abbruch"))
            break
        k = schlecht[0]["index"]
        fehl.append((gefiltert[k], schlecht[0].get("note") or "abgelehnt"))
        rest = [_ersetzen(o, werte) for o in gefiltert[k + 1:]]
        shutil.copyfile(ziel, tmp)
        quelle = tmp
    if os.path.exists(tmp):
        os.remove(tmp)
    return fehl


def _umsetzen(quelle, ziel_qet, pdf, datenbank=None):
    os.environ.setdefault("QET_SCRIPT_TIMEOUT_MS", "900000")
    os.environ.setdefault("QET_COMPANY_ELEMENTS_DIR", S.COMPANY)
    P = E.laden(quelle, datenbank)
    ordner = os.path.dirname(os.path.abspath(ziel_qet))
    arbeit = tempfile.mkdtemp(prefix="_epr_import_", dir=ordner)
    try:
        return _umsetzen_in(P, quelle, ziel_qet, pdf, ordner, arbeit)
    finally:
        shutil.rmtree(arbeit, ignore_errors=True)


def _umsetzen_in(P, quelle, ziel_qet, pdf, ordner, arbeit):
    u = Umsetzung(P, arbeit)
    if P.pruefsummenfehler:
        u.frage(f"{len(P.pruefsummenfehler)} Blöcke mit falscher Prüfsumme (trotzdem gelesen): "
                + ", ".join(P.pruefsummenfehler[:5]))
    titel = P.name or os.path.splitext(os.path.basename(quelle))[0]
    plan = Plan(titel, ordner, SCHRIFTFELD, autor=(P.anlagen[0].von if P.anlagen else "") or "")
    je_blatt, spaet = aufbauen(P, plan, u)
    if not plan.blaetter:
        raise SystemExit("keine Schaltplanblätter im Projekt")
    _fortschritt(86, "schreiben")
    q, BIN = qet_werkzeuge()
    vorlagen = schriftfelder_schreiben(u, plan)
    ops = [{"op": "embed_title_block_template", "name": n} for n in vorlagen]
    for b in plan.blaetter:
        ops += b.ops
    ops += spaet + plan.lagen
    leer = os.path.join(arbeit, "_leer.qet")
    q.tool_project_new(BIN, leer, title=titel, folios=min(200, len(plan.blaetter)), author=plan.autor,
                       overwrite=True)
    if len(plan.blaetter) > 200:
        ops = ops[:1] + [{"op": "add_folio"}] * (len(plan.blaetter) - 200) + ops[1:]
    fehl = ausfuehren(q, BIN, leer, ops, ziel_qet)
    with open(ziel_qet, encoding="utf-8") as f:
        s = f.read()
    # Querverweise wie im Programm (Original-PDF): Kontakt „/Pfad“ auf dem Blatt der Spule, sonst „Blatt/Pfad“
    # (%=F: Blatt nur, wenn es ein anderes ist); Verweis „Blatt/Pfad“
    s = re.sub(r'(master_label|slave_label)="[^"]*"', lambda m: m.group(1) + '="' + XREF_FORMEL + '"', s)
    # Querverweis des Kontakts direkt unter dem Kennzeichen (QET: unter dessen Textfeld mit Innenrand)
    s = re.sub(r'slave_offset="[^"]*"', f'slave_offset="{XREF_ABSTAND}"', s)
    s = re.sub(r'<report label="[^"]*"', '<report label="' + VERWEIS_FORMEL + '"', s)
    s = folio_eigenschaften(s, u.foliovars)
    with open(ziel_qet, "w", encoding="utf-8") as f:
        f.write(s)
    import eplan_grafik as G
    G.in_projekt_einfuegen(ziel_qet, {f: (e[0], e[1], e[2]) for f, e in je_blatt.items()})
    _fortschritt(94, "listen")
    for op, grund in fehl:
        was = ", ".join(f"{k}={v}" for k, v in op.items() if k in ("op", "property", "value", "label", "name"))
        u.frage(f"QElectroTech hat eine Operation abgelehnt ({was}): {grund}")
    if u.stat["artikel_hersteller_offen"]:
        u.frage(f"{u.stat['artikel_hersteller_offen']} Artikel nennen einen Hersteller nur als Nummer der "
                "Programmbibliothek; ohne Gruppen.tfi bleibt der Name leer (--datenbank=<Ordner>).")
    listen(u, ziel_qet)
    bericht(u, ziel_qet, fehl)
    if pdf:
        _fortschritt(97, "pdf")
        print("pdf:", q.tool_export(BIN, ziel_qet, "pdf", os.path.splitext(ziel_qet)[0] + ".pdf").get("ok"))
    return ziel_qet


def schriftfelder_schreiben(u, plan):
    """Schriftfeldvorlagen aus der Datei in den QET-Vorlagenordner schreiben (von dort bettet QET sie ein) und je
    Folio die richtige setzen; Folios ohne FUS behalten das Import-Schriftfeld. -> benutzte Vorlagennamen."""
    os.makedirs(TITELBLOECKE, exist_ok=True)
    for name, xml in u.vorlagen.items():
        with open(os.path.join(TITELBLOECKE, name + ".titleblock"), "w", encoding="utf-8") as f:
            f.write(xml)
    benutzt = []
    for b in plan.blaetter:
        name = u.vorlage_je_folio.get(b.folio, SCHRIFTFELD)
        for op in b.ops:
            if op.get("op") == "set_folio" and op.get("property") == "template":
                op["value"] = name
        if name not in benutzt:
            benutzt.append(name)
    if SCHRIFTFELD in benutzt:
        schriftfeld_vorlage()
    if any("epr_status" in u.vorlagen[n] for n in benutzt if n in u.vorlagen):
        u.frage("Schriftfeld: den Projektstatus (%Status) enthält die Datei nicht erkennbar; das Feld bleibt leer.")
    return benutzt


def qet_werkzeuge():
    """qet_mcp (Bearbeiten, Export) und das QElectroTech-Programm. qet_mcp.py: QET_MCP, neben einer installierten
    QElectroTech (<daten>/mcp) oder im Quellbaum (misc/qet-mcp); Programm: QET_BINARY bzw. QET_EXE (setzt der
    Importdialog). Fehlt beides, wie die übrigen Fork-Importer über qet_direkt."""
    import importlib.util
    os.environ["QET_ENABLE_SCRIPTING"] = "1"
    kandidaten = [os.environ.get("QET_MCP", ""), os.path.join(HIER, "..", "mcp", "qet_mcp.py"),
                  os.path.join(HIER, "..", "..", "misc", "qet-mcp", "qet_mcp.py")]
    pfad = next((k for k in kandidaten if k and os.path.isfile(k)), None)
    binary = os.environ.get("QET_BINARY") or os.environ.get("QET_EXE")
    if pfad and binary:
        spec = importlib.util.spec_from_file_location("qet_mcp", pfad)
        q = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(q)
        return q, binary
    from qet_direkt import q, BIN
    return q, BIN


def listen(u, ziel_qet):
    basis = os.path.splitext(ziel_qet)[0]
    with open(basis + "_Geraete.csv", "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, delimiter=";")
        w.writerow(["Kennzeichen", "Symbol", "Wert", "Funktion", "Artikelnummer", "Artikel", "Hersteller", "Blatt"])
        for z in sorted(u.geraete, key=lambda z: (z[0] or "", z[-1])):
            w.writerow([textzelle(x) for x in z])
    with open(basis + "_Verbindungen.csv", "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, delimiter=";")
        w.writerow(["Quelle", "Ziel", "Leitungsart", "Querschnitt mm²", "Beschriftung", "Blatt"])
        for z in u.verbindungen:
            w.writerow([textzelle(x) for x in z])


def bericht(u, ziel_qet, fehl):
    st = u.stat
    zeile = (f"Blätter {st['blaetter']}, Symbole {st['symbole']} (Anschlüsse {st['anschluesse']}, Bauteile neu "
             f"{st['bauteile_neu']}), Leitungen {st['leitungen']} (gerade {st['leitungen_gerade']}, mit Knick/schräg "
             f"{st['leitungen_schraeg']}, offene Enden {st['ende_offen']}, doppelt {st['leitung_doppelt']}), "
             f"Klemmen {st['klemmen']} in {st['klemmleisten']} Leisten, Sammelschienen {st['sammelschienen']} "
             f"(über Blätter verknüpft {st['schienen_verknuepft']}), "
             f"Verweise {st['verweise']} (verknüpft {st['verweise_verknuepft']} Paare, ohne Partner "
             f"{st['verweis_ohne_partner']}), Kontakte verknüpft {st['kontakte_verknuepft']}, Zeichnungen "
             f"{st['zeichnungen']}, Artikel {st['artikel']} (mit Hersteller {st['artikel_hersteller']}), Kontaktzustand "
             f"aus Anschlussnamen {st['kontakt_zustand_anschluss']}/aus Symbolname {st['kontakt_zustand_name']}, "
             f"Schriftfelder aus der Datei {st['schriftfelder']}, abgelehnte Operationen {len(fehl)}")
    print(zeile)
    pfad = os.path.splitext(ziel_qet)[0] + "_offene_Fragen.txt"
    with open(pfad, "w", encoding="utf-8") as f:
        f.write("Offene Fragen zum Elektroplanung-Import\n" + "=" * 40 + "\n\n" + zeile + "\n\n")
        f.write("Was die Projektdatei nicht sicher hergibt (Annahmen des Imports):\n")
        for t in ALLGEMEINE_FRAGEN:
            f.write(f"- {t}\n")
        if u.fragen:
            f.write("\nIn diesem Projekt:\n")
            for t in u.fragen:
                f.write(f"- {t}\n")
    return zeile


ALLGEMEINE_FRAGEN = [
    "Schriftgrößen der Anlage (ANL @184 ff.) sind Pixel bei 96 dpi (10 = 7,5 pt = 2,65 mm; am Original-PDF eines "
    "EP16-Projekts bestätigt: Kennzeichen 7,44 pt, Wert 6 pt, Drahtbeschriftung 4,44 pt bei 10/8/6).",
    "Kennzeichen- und Wertlage am Symbol (VSY @40/@56) gelten als obere Textkante (alle Dateien: Lage = Vorgabe der "
    "Definition − 1,5 mm); senkrechte Texte (VSY @51/@63 = 1) laufen von unten nach oben.",
    "Symbol- und Blatttexte (Typ 6) füllen ihr Rechteck zu 95 % der begrenzenden Richtung (Original-PDF: 90–100 %, "
    "Mittel 95 %); Schriftart = Projektschrift, sonst Times New Roman. Die Laufweite rechnet der Import mit den "
    "Schriftmetriken (fontTools); ohne fontTools nur genähert.",
    "Texte bleiben an ihrer gespeicherten Lage, auch wenn sie sich überdecken (wie im Programm).",
    "Ankerpunkte, die nur das Programm kennt, sind am Original-PDF eines EP16-Projekts bestimmt: Drahtbeschriftung "
    "(Oberkante 1,45 Geviert über der Lage), Verweistext (Block endet eine Titelzeile unter der Lage), Querverweis "
    "„Blatt/Pfad“ in 2/3 Titelschrift, Pfeil 3 × 2 mm.",
    "Ellipsen ohne Breite oder Höhe (Rechteck 0 × n) werden nicht gezeichnet (QET zeigte sie als Strich).",
    "Kontaktzustand (Schließer/Öffner/Wechsler) hat kein eigenes Feld; er folgt aus den Namen der gezeichneten "
    "Anschlüsse (Funktionsziffern 1-2/5-6 Öffner, 3-4/7-8 Schließer, 1-2-4 Wechsler), sonst aus dem Symbolnamen.",
    "Das Schriftfeld (FUS) wird als QET-Vorlage nachgebaut; den Projektstatus (%Status: „Projekt wird bearbeitet“ "
    "bzw. „Projekt ist abgeschlossen“) hat die Datei nicht erkennbar, das Feld bleibt leer.",
    "Querverweise rechnet QET (Formeln %F/%c am Verweis, %=F/%c am Kontakt: „/Pfad“ auf dem eigenen Blatt); der Pfad "
    "kann an einer Pfadgrenze um eins abweichen, weil das Programm mit ganzzahliger Pfadbreite (1/10 mm) zählt.",
    "Sammelschienen derselben Kennung auf mehreren Blättern (eine Schiene je Anlage, Anleitung 7.1) sind über eine "
    "Kette verknüpfter Folienverweise verbunden: gehend am rechten Ende, kommend 2,5 mm vor dem Anfang; diese Pfeile "
    "stehen nicht in der Datei. Abgänge laufen auf der Schiene bis zu deren Anfang.",
    "Hersteller und Bauteilordner der Artikel sind Nummern der Programmbibliothek (Datenbank\\Gruppen.tfi); ohne "
    "Bibliothek (--datenbank=, EPR_DATENBANK oder Ordner „Datenbank“ neben dem Projekt) bleibt der Hersteller leer.",
    "Mehrteilige Blöcke (Bilder > 64 KB) sind an einer echten EP16-Datei geprüft (Teilkopf außerhalb von Länge und "
    "Prüfsumme).",
]


def standard_ziel(quelle):
    name = re.sub(r"[^A-Za-z0-9ÄÖÜäöüß_.+-]+", "_", os.path.splitext(os.path.basename(quelle))[0])
    return os.path.join(os.path.dirname(os.path.abspath(quelle)), "QET", name + ".qet")


def haupt(argv):
    args = [a for a in argv if not a.startswith("--")]
    if not args:
        print(__doc__)
        return None
    quelle = args[0]
    ziel = args[1] if len(args) > 1 else standard_ziel(quelle)
    db = next((a.split("=", 1)[1] for a in argv if a.startswith("--datenbank=")), None)
    erg = umsetzen(quelle, ziel, pdf="--pdf" in argv, collection="--collection" in argv, datenbank=db)
    _fortschritt(100, "fertig")
    print("fertig:", erg)
    return erg


if __name__ == "__main__":
    haupt(sys.argv[1:])
