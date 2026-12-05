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
# Every API method its one permission (project.read) does not cover, and
# every protocol request that needs another permission: each must be
# refused with PermissionDenied (-32002) before anything is done.
methods = a.api.methods()
others = [m["name"] for m in methods if set(m["permission"].split("+")) - {"project.read"}]
refused, allowed = 0, []
for name in others:
    try:
        a.client.request("api.call", {"method": name, "args": []})
        allowed.append(name)
    except Exception as e:
        if getattr(e, "code", None) == -32002:
            refused += 1
        else:
            allowed.append("%s: %r" % (name, e))
protocol = {"transaction.begin": {"title": "x"}, "transaction.commit": {}, "transaction.rollback": {},
            "events.unsubscribe": {"events": ["folio.added"]}, "events.subscribe": {"events": ["folio.added"]}, "settings.get": {"key": "a"},
            "settings.set": {"key": "a", "value": 1}, "cad.info": {}, "cad.registerMesh": {}, "cad.meshInfo": {},
            "ui.notify": {"message": "x"}, "ui.status": {"text": "x"}, "ui.dialog": {}, "ui.chooseFile": {},
            "api.batch": {"calls": [{"method": "folioCount", "args": []}, {"method": "addText", "args": [0, "R", 1, 1]}]}}
    # the messages of an extension only where this build has it
if "cad" not in a.client.request("api.capabilities")["extensions"]:
    for m in [k for k in protocol if k.startswith("cad.")]:
        del protocol[m]
protocol_refused, protocol_allowed = 0, []
for method, params in protocol.items():
    try:
        a.client.request(method, params)
        protocol_allowed.append(method)
    except Exception as e:
        if getattr(e, "code", None) == -32002:
            protocol_refused += 1
        else:
            protocol_allowed.append("%s: %r" % (method, e))
json.dump({"reads": n, "errors": errors[:5], "denied": denied, "methods": len(methods),
           "not_read": len(others), "refused": refused, "allowed": allowed[:20],
           "protocol": len(protocol), "protocol_refused": protocol_refused,
           "protocol_allowed": protocol_allowed}, open(out, "w"))
a.client.close()
