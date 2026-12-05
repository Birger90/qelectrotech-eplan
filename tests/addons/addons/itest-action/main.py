"""Started by QElectroTech for one command (triggered by its shortcut in the test)."""
import json, os
from qet_addon import Addon
a = Addon()
@a.command("count")
def count(ctx):
    json.dump({"folios": a.api.folioCount(), "context": ctx},
              open(os.path.join(os.environ["QET_ITEST_OUT"], "action.json"), "w"))
raise SystemExit(a.run())
