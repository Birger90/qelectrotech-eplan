"""Tests des sPlan-Imports: Gerätekästen, die er in die Firmensammlung schreibt (planvorlagen.symbolbau, geraetekasten).

    python -m unittest -v test_splan_import          (im Ordner tools/splan_import)

Die Sammlung ist ein temporärer Ordner (QET_COMPANY_ELEMENTS_DIR), nichts landet in der echten Firmensammlung.
"""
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


def tearDownModule():
    _SAMMLUNG.cleanup()


if __name__ == "__main__":
    unittest.main()
