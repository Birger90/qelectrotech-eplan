"""Runs in the environment QElectroTech made for it, with its pinned package."""
import json, os, sys
from qet_addon import Addon
a = Addon()
@a.command("check")
def check(ctx):
    import segno
    json.dump({"prefix": sys.prefix, "base": sys.base_prefix, "segno": segno.__version__},
              open(os.path.join(os.environ["QET_ITEST_OUT"], "venv.json"), "w"))
raise SystemExit(a.run())
