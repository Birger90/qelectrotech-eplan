"""Reads in a loop while the main test add-on writes: concurrent sessions."""
import json, os, time
from qet_addon import Addon
a = Addon()
while not os.path.exists(os.path.join(os.environ["QET_ITEST_OUT"], "go-reader")):
    time.sleep(0.1)
out = os.path.join(os.environ["QET_ITEST_OUT"], "reader.json")
n, errors = 0, []
end = time.monotonic() + float(os.environ.get("QET_ITEST_READ_SECONDS", "8"))
while time.monotonic() < end:
    try:
        a.api.folioCount(); a.api.texts(0); n += 1
    except Exception as e:
        errors.append(repr(e))
denied = None
try:
    a.api.addText(0, "READER-MUST-NOT-WRITE", 5.0, 5.0)
except Exception as e:
    denied = getattr(e, "code", repr(e))
json.dump({"reads": n, "errors": errors[:5], "denied": denied}, open(out, "w"))
a.client.close()
