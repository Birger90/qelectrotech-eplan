"""A second add-on that writes: refused (Busy) while the main test add-on
holds a transaction on the project, accepted once it is committed."""
import json, os, time
from qet_addon import Addon
a = Addon()
OUT = os.environ["QET_ITEST_OUT"]


def attempt(flag, text, result):
    while not os.path.exists(os.path.join(OUT, flag)):
        time.sleep(0.1)
    try:
        r = {"ok": True, "index": a.api.addText(0, text, 120.0, 200.0)}
    except Exception as e:
        r = {"ok": False, "code": getattr(e, "code", None), "message": str(e)}
    json.dump(r, open(os.path.join(OUT, result), "w"))


attempt("go-writer", "WRITER-1", "writer-1.json")
attempt("go-writer-2", "WRITER-2", "writer-2.json")
a.client.close()
