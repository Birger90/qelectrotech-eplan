"""Tests des sPlan-Imports: Gerätekästen, die er schreibt (planvorlagen.symbolbau, geraetekasten), und wohin: ohne
--collection nur ins Projekt (symbole.nur_im_projekt), mit --collection in die Firmensammlung.

    python -m unittest -v test_splan_import          (im Ordner tools/splan_import)

Die Sammlung ist ein temporärer Ordner (QET_COMPANY_ELEMENTS_DIR), nichts landet in der echten Firmensammlung.
"""
import contextlib
import io
import os
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

_SAMMLUNG = tempfile.TemporaryDirectory(prefix="splan-test-")
os.environ["QET_COMPANY_ELEMENTS_DIR"] = _SAMMLUNG.name
HIER = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HIER)
sys.path.insert(0, os.path.join(HIER, "..", "eplan_import"))

from planvorlagen import symbolbau  # noqa: E402
import geraetekasten  # noqa: E402


def _datei(ziel):
    return os.path.join(_SAMMLUNG.name, *ziel[len("company://"):].split("/"))


def _text(pfad):
    with open(pfad, encoding="utf-8") as f:
        return f.read()


class Geraetekasten(unittest.TestCase):
    """sPlan-Text in den Attributen eines geschriebenen Bauteils: ein " bleibt in seinem Attribut, und eine kaputte
    Datei eines früheren Laufs wird neu geschrieben (Review des Upstream-PR)."""

    def test_anfuehrungszeichen_im_anschlussnamen(self):
        ziel = symbolbau.kasten2("Test/kasten_quote.elmt", 'Kasten "A"', [('1"', 'ein "x"')], [("2", "")],
                                 beschreibung='ein "zitiertes" Teil')
        wurzel = ET.parse(_datei(ziel)).getroot()
        self.assertIn('1"', [t.get("name") for t in wurzel.iter("terminal")])

    def test_geraet_mit_anfuehrungszeichen(self):
        ziel = geraetekasten.geraet("Test/geraet_quote.elmt", 'Typ "B"', 100, oben=[('A"', 20)], unten=[("B", 40)],
                                    beschreibung='mit "Zeichen"')
        wurzel = ET.parse(_datei(ziel)).getroot()
        self.assertIn('A"', [t.get("name") for t in wurzel.iter("terminal")])

    def test_kaputte_datei_wird_ersetzt(self):
        rel = "Test/kasten_kaputt.elmt"
        pfad = os.path.join(_SAMMLUNG.name, *rel.split("/"))
        os.makedirs(os.path.dirname(pfad), exist_ok=True)
        with open(pfad, "w", encoding="utf-8") as f:
            f.write('<definition><terminal name="1""/></definition>')
        symbolbau.kasten2(rel, "Kasten", [("1", "")], [])
        ET.parse(pfad)          # wieder lesbar

    def test_lesbare_datei_bleibt(self):
        rel = "Test/kasten_bleibt.elmt"
        ziel = symbolbau.kasten2(rel, "Kasten", [("1", "")], [])
        vorher = _text(_datei(ziel))
        symbolbau.kasten2(rel, "Anderer", [("9", "")], [])
        self.assertEqual(_text(_datei(ziel)), vorher)


class ElementZiel(unittest.TestCase):
    """Wohin die Bauteile des Imports gehen: ohne --collection in einen Ordner des Laufs, den QElectroTech in das
    Projekt einbettet und der danach gelöscht wird; mit --collection in die Firmensammlung."""

    def test_kasten_nur_im_projekt(self):
        from planvorlagen import symbole as S
        firma = S.COMPANY
        with tempfile.TemporaryDirectory() as d:
            with S.nur_im_projekt(d) as lauf:
                self.assertEqual(os.environ["QET_COMPANY_ELEMENTS_DIR"], lauf)
                ziel = symbolbau.kasten2("sPlan-Import/nur_projekt.elmt", "Kasten", [("1", "")], [("2", "")])
                self.assertTrue(os.path.isfile(S.datei(ziel)))
                self.assertTrue(S.datei(ziel).startswith(lauf))
            self.assertFalse(os.path.exists(lauf))                      # der Ordner des Laufs ist weg
            self.assertEqual(os.listdir(d), [])
        self.assertEqual(S.COMPANY, firma)
        self.assertEqual(os.environ["QET_COMPANY_ELEMENTS_DIR"], _SAMMLUNG.name)
        self.assertFalse(os.path.exists(_datei("company://sPlan-Import/nur_projekt.elmt")))   # Firmensammlung unberührt

    def test_makro_der_firmensammlung_kommt_mit(self):
        """Ein Herstellermakro der Firmensammlung, das eine Zuordnung nennt, wird in den Ordner des Laufs kopiert,
        damit das Projekt es ebenfalls einbettet."""
        from planvorlagen import symbole as S
        rel = "Siemens/SPS/cpu/cpu_DI_1.elmt"
        os.makedirs(os.path.dirname(_datei("company://" + rel)), exist_ok=True)
        with open(_datei("company://" + rel), "w", encoding="utf-8") as f:
            f.write("<definition/>")
        with tempfile.TemporaryDirectory() as d:
            with S.nur_im_projekt(d) as lauf:
                gefunden = S.datei("company://" + rel)
                self.assertTrue(gefunden.startswith(lauf))
                self.assertTrue(os.path.isfile(gefunden))
            self.assertFalse(os.path.exists(lauf))
        self.assertTrue(os.path.isfile(_datei("company://" + rel)))      # das Original bleibt

    def _lauf(self, *optionen):
        """haupt() mit einem Ersatz für die eigentliche Umsetzung: (Sammlung, die sie sah; Inhalt des Zielordners
        danach)."""
        import splan_nach_qet as Q
        gesehen = {}

        def umsetzen(quelle, ziel, pdf, vergleich, makros, nur_vorlage):
            gesehen["sammlung"] = Q.S.COMPANY
            gesehen["env"] = os.environ["QET_COMPANY_ELEMENTS_DIR"]
            return ziel
        alt = Q._umsetzen
        Q._umsetzen = umsetzen
        try:
            with tempfile.TemporaryDirectory() as d:
                ziel = os.path.join(d, "QET", "plan.qet")
                with contextlib.redirect_stdout(io.StringIO()):
                    Q.haupt([os.path.join(d, "plan.spl8"), ziel, *optionen])
                rest = os.listdir(os.path.dirname(ziel))
        finally:
            Q._umsetzen = alt
        return gesehen, rest

    def test_ohne_collection_nur_im_projekt(self):
        gesehen, rest = self._lauf()
        self.assertNotEqual(os.path.normcase(gesehen["sammlung"]), os.path.normcase(_SAMMLUNG.name))
        self.assertEqual(gesehen["env"], gesehen["sammlung"])
        self.assertEqual(rest, [])                                       # der Ordner des Laufs ist weg

    def test_collection_schreibt_in_die_firmensammlung(self):
        gesehen, _ = self._lauf("--collection")
        self.assertEqual(os.path.normcase(gesehen["sammlung"]), os.path.normcase(_SAMMLUNG.name))


def tearDownModule():
    _SAMMLUNG.cleanup()


if __name__ == "__main__":
    unittest.main()
