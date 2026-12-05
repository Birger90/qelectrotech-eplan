"""Opens a transaction, writes, then loses its connection while the
process goes on living: QElectroTech must roll the transaction back."""
import json, os, time
from qet_addon import Addon
a = Addon()
OUT = os.environ["QET_ITEST_OUT"]
while not os.path.exists(os.path.join(OUT, "go-dropper")):
    time.sleep(0.1)
a.client.request("transaction.begin", {"title": "dropped"})
a.api.addText(0, "DROP-TX", 140.0, 220.0)
a.client.close()          # the connection goes, the process stays
json.dump({"closed": True}, open(os.path.join(OUT, "dropper.json"), "w"))
time.sleep(20)
