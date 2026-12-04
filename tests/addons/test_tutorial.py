"""The add-on of dev_doc/addons/tutorial.md, taken from the text itself and
run as QElectroTech runs it, against FakeQet: the documented code must work
as written."""
import json, os, pathlib, re, subprocess, sys, tempfile, unittest
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "misc/qet-addon-sdk"))
from qet_addon.testing import FakeQet  # noqa: E402


class Tutorial(unittest.TestCase):
    def test_code_in_the_tutorial_works(self):
        doc = (ROOT / "dev_doc/addons/tutorial.md").read_text()
        blocks = re.findall(r"```(json|python)\n(.*?)```", doc, re.S)
        with tempfile.TemporaryDirectory() as d:
            pathlib.Path(d, "qet-addon.json").write_text(blocks[0][1])
            pathlib.Path(d, "main.py").write_text(blocks[1][1])
            infos = {}

            def set_info(folio, uuid, key, value):
                infos[uuid] = (key, value)
                return True, (lambda: infos.pop(uuid))
            api = {"elementLabel": lambda f, u: "-K" + u, "setElementInfo": set_info}
            ui = {"ui.dialog": lambda p: {"accepted": True, "values": {"start": 5}}}
            with FakeQet(api=api, ui=ui) as qet:
                env = dict(os.environ, PYTHONPATH=str(ROOT / "misc/qet-addon-sdk"),
                           **qet.environment({"command": "number", "folio": 0, "selection": ["1", "2"]}))
                r = subprocess.run([sys.executable, os.path.join(d, "main.py")], env=env,
                                   capture_output=True, text=True, timeout=30)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertEqual(infos, {"1": ("comment", "5: -K1"), "2": ("comment", "6: -K2")})
                self.assertEqual(qet.committed, [2])
                self.assertEqual(qet.ui_requests[-1][1]["message"], "2 comments numbered.")


if __name__ == "__main__":
    unittest.main()
