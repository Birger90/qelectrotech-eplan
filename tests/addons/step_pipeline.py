"""Run the STEP import add-on's pipeline for the integration test.

  step_pipeline.py <cad.info JSON file> <out JSON>
Makes the test model (misc/addons/step-importer/tests/make_test_step.py),
imports it as manufacturer ITEST, order DEV-18, writes the report."""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
ADDON = ROOT / "misc/addons/step-importer"
sys.path[:0] = [str(ADDON), str(ADDON / "tests"), str(ROOT / "misc/qet-addon-sdk")]
import make_test_step  # noqa: E402
from stepimport import importer  # noqa: E402
from stepimport.cad import Model  # noqa: E402

info = json.load(open(sys.argv[1]))
src = make_test_step.make(str(pathlib.Path(sys.argv[2]).with_name("device.stp")))
report, _ = importer.run(Model(src), importer.Options("ITEST", "DEV-18"), info)
report["source"] = src
json.dump(report, open(sys.argv[2], "w"))
