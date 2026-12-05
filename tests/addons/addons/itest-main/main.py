"""The main integration test add-on: drives the real QElectroTech through the
add-on API and writes what it saw to $QET_ITEST_OUT/main.json."""
import json
import os
import socket
import threading
import time
import traceback

from qet_addon import Addon, QetError, errors
from qet_addon import mesh

OUT = os.environ["QET_ITEST_OUT"]
a = Addon()
results = {}
events = []
lock = threading.Lock()


def check(name, ok, detail=""):
    results[name] = [bool(ok), str(detail)[:500]]


def wait(pred, seconds=10.0):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        a.serve_for(0.1)
        if pred():
            return True
    return pred()


@a.on("project.changed", "element.changed", "element.removed", "element.added", "settings.changed",
      "conductor.changed", "project.opened")
def on_event(ev):
    with lock:
        events.append(ev)


@a.command("ping")
def ping(ctx):
    return "pong"


def texts(api=None, folio=0):
    return [t.split("'")[1] for t in (api or a.api).texts(folio)]


def raw(lines, read=1):
    s = socket.socket(socket.AF_UNIX)
    s.connect(os.environ["QET_ADDON_SOCKET"])
    f = s.makefile("rb")
    for ln in lines:
        s.sendall(ln + b"\n")
    out = []
    s.settimeout(5)
    try:
        for _ in range(read):
            line = f.readline()
            if not line:
                break
            out.append(json.loads(line))
    except Exception as e:
        out.append({"exception": repr(e)})
    s.close()
    return out


def main():
    a.client.request("events.subscribe", {"events": ["project.changed", "element.changed", "element.removed",
                                                     "element.added", "settings.changed", "project.opened"]})
    check("hello.permissions", "project.write" in a.client.permissions, a.client.permissions)
    check("api.version", a.client.request("api.version")["api"] == "1.2")
    methods = a.api.methods()
    check("api.methods", len(methods) > 200 and all("permission" in m for m in methods), len(methods))

    ok = wait(lambda: a.current_project() is not None, 30)
    check("project.current", ok)
    projects = a.projects()
    check("project.list", len(projects) == 1 and projects[0]["current"], projects)
    p1 = projects[0]["id"]
    open(os.path.join(OUT, "go-reader"), "w").close()

    # read
    folios = a.api.folioCount()
    check("read.folioCount", folios > 0, folios)
    folio = next((i for i in range(folios) if a.api.elementCount(i) > 0), None)
    check("read.folio_with_elements", folio is not None, folio)

    # one write call = one undo step, project.changed event
    before = texts()
    n_events = len(events)
    idx = a.api.addText(0, "ITEST-1", 100.0, 100.0)
    check("write.addText", idx >= 0 and "ITEST-1" in texts(), idx)
    check("event.project.changed", wait(lambda: any(e["name"] == "project.changed" and e.get("self")
                                                    for e in events[n_events:]), 5), events[n_events:][:3])
    a.api.undo()
    check("undo.single", texts() == before, texts())

    # transaction: two calls, one undo step
    with a.transaction("two texts"):
        a.api.addText(0, "ITEST-A", 100.0, 120.0)
        a.api.addText(0, "ITEST-B", 100.0, 140.0)
    after = texts()
    check("transaction.commit", "ITEST-A" in after and "ITEST-B" in after, after)
    a.api.undo()
    check("transaction.one_undo_step", "ITEST-A" not in texts() and "ITEST-B" not in texts(), texts())
    a.api.redo()
    check("transaction.redo", "ITEST-A" in texts() and "ITEST-B" in texts(), texts())
    a.api.undo()

    # the MCP live channel may run now: a script of its own starts a new
    # undo step, which drops what could be redone (QUndoStack), so not
    # during the undo/redo checks above
    open(os.path.join(OUT, "go-mcp"), "w").close()

    # rollback leaves nothing, not even a redo step
    try:
        with a.transaction("will fail"):
            a.api.addText(0, "ITEST-ROLLBACK", 100.0, 160.0)
            raise RuntimeError("stop")
    except RuntimeError:
        pass
    check("transaction.rollback", "ITEST-ROLLBACK" not in texts() and not a.api.canRedo(), texts())

    # nested begin refused, commit without begin refused
    a.client.request("transaction.begin", {"title": "x"})
    try:
        a.client.request("transaction.begin", {"title": "y"})
        check("transaction.nested_refused", False)
    except QetError as e:
        check("transaction.nested_refused", e.code == errors.INVALID_REQUEST, e)
    a.client.request("transaction.rollback")
    try:
        a.client.request("transaction.commit")
        check("transaction.commit_without_begin", False)
    except QetError as e:
        check("transaction.commit_without_begin", e.code == errors.NO_TRANSACTION, e)

    # atomic batch: one failing call undoes all
    try:
        a.api.batch([("addText", 0, "ITEST-BATCH", 1.0, 1.0), ("addText", 0, "bad")])
        check("batch.atomic", False, "no error")
    except QetError as e:
        check("batch.atomic", e.code == errors.INVALID_PARAMS and "ITEST-BATCH" not in texts(), e)
    r = a.api.batch([("addText", 0, "ITEST-B1", 1.0, 1.0), ("addText", 0, "ITEST-B2", 1.0, 2.0)], title="batch ok")
    check("batch.ok", len(r) == 2 and "ITEST-B2" in texts(), r)
    a.api.undo()
    check("batch.one_undo_step", "ITEST-B1" not in texts(), texts())

    # several writers on one project: while this add-on holds a transaction,
    # a second add-on and the MCP live channel are told to wait (Busy), and
    # nothing of theirs ends up in this undo step
    def out_json(name):
        path = os.path.join(OUT, name)
        return json.load(open(path)) if os.path.exists(path) else None
    a.client.request("transaction.begin", {"title": "held"})
    a.api.addText(0, "ITEST-HELD", 100.0, 180.0)
    open(os.path.join(OUT, "go-writer"), "w").close()
    wait(lambda: out_json("writer-1.json") is not None, 20)
    w1 = out_json("writer-1.json")
    check("concurrent.second_addon_waits", w1 is not None and not w1["ok"] and w1["code"] == errors.BUSY, w1)
    open(os.path.join(OUT, "go-mcp-tx"), "w").close()
    wait(lambda: out_json("mcp-tx.json") is not None, 30)
    m1 = out_json("mcp-tx.json")
    check("concurrent.mcp_waits", m1 is not None and not m1.get("ok") and "busy" in json.dumps(m1), m1)
    a.client.request("transaction.commit")
    after = texts()
    check("concurrent.own_step_clean", "ITEST-HELD" in after and "WRITER-1" not in after and "MCP-TX" not in after, after)
    a.api.undo()
    check("concurrent.one_undo_step", "ITEST-HELD" not in texts(), texts())
    open(os.path.join(OUT, "go-writer-2"), "w").close()
    wait(lambda: out_json("writer-2.json") is not None, 20)
    w2 = out_json("writer-2.json")
    check("concurrent.second_addon_after_commit", w2 is not None and w2["ok"] and "WRITER-2" in texts(), w2)
    a.api.undo()

    # a transaction whose connection is lost (the process lives on): rolled back
    open(os.path.join(OUT, "go-dropper"), "w").close()
    wait(lambda: out_json("dropper.json") is not None, 20)
    wait(lambda: False, 2)
    check("connection_lost.transaction_rolled_back", out_json("dropper.json") is not None and "DROP-TX" not in texts()
          and not a.api.canRedo(), texts())
    check("connection_lost.qet_goes_on", a.api.folioCount() > 0)

    # bad requests
    for name, call, code in (("error.unknown_method", lambda: a.api.noSuchMethod(), errors.METHOD_NOT_FOUND),
                             ("error.bad_type", lambda: a.api.folioTitle("0"), errors.INVALID_PARAMS),
                             ("error.bad_count", lambda: a.api.folioTitle(), errors.INVALID_PARAMS),
                             ("error.no_method", lambda: a.client.request("nothing.here"), errors.METHOD_NOT_FOUND)):
        try:
            call()
            check(name, False, "no error")
        except QetError as e:
            check(name, e.code == code, e)
    out = raw([b"{not json", b'{"jsonrpc":"2.0","id":1,"method":"api.version"}'], read=2)
    check("raw.parse_error_then_unauthenticated", out and out[0].get("error", {}).get("code") == errors.PARSE_ERROR
          and out[1].get("error", {}).get("code") == errors.UNAUTHENTICATED, out)
    out = raw([b'{"jsonrpc":"2.0","id":1,"method":"session.hello","params":{"token":"nope","protocol":[1]}}'])
    check("raw.bad_token", out and out[0].get("error", {}).get("code") == errors.UNAUTHENTICATED, out)
    out = raw([json.dumps({"jsonrpc": "2.0", "id": 1, "method": "session.hello",
                           "params": {"token": os.environ["QET_ADDON_TOKEN"], "protocol": [99]}}).encode()])
    check("raw.protocol_version", out and out[0].get("error", {}).get("code") == errors.UNSUPPORTED, out)
    out = raw([json.dumps({"jsonrpc": "2.0", "id": 1, "method": "session.hello",
                           "params": {"token": os.environ["QET_ADDON_TOKEN"], "protocol": [1], "api": "2.0"}}).encode()])
    check("raw.api_version", out and out[0].get("error", {}).get("code") == errors.UNSUPPORTED, out)

    # element events
    if folio is not None:
        uuid = a.api.elementUuids(folio)[0]
        old = a.api.elementLabel(folio, uuid)
        n_events = len(events)
        a.api.setElementInfo(folio, uuid, "comment", "ITEST comment")
        check("event.element.changed", wait(lambda: any(e["name"] == "element.changed" and e["data"]["uuid"] == uuid
                                                        for e in events[n_events:]), 5), events[n_events:][-3:])
        a.api.undo()
        n_events = len(events)
        a.api.deleteElement(folio, uuid)
        check("event.element.removed", wait(lambda: any(e["name"] == "element.removed" and e["data"]["uuid"] == uuid
                                                        for e in events[n_events:]), 5))
        a.api.undo()
        check("event.element.added", wait(lambda: any(e["name"] == "element.added" and e["data"]["uuid"] == uuid
                                                      for e in events[n_events:]), 5))
        check("undo.restores_element", a.api.elementLabel(folio, uuid) == old)

    # UI
    check("ui.notify", a.notify("integration test running") is True)
    check("ui.status", a.status("itest: running", "state") is True)
    check("ui.dock", a.dock("panel", {"note": "hello"}) == {"note": "hello"})
    try:
        a.dock("nope", {})
        check("ui.dock_unknown", False)
    except QetError as e:
        check("ui.dock_unknown", e.code == errors.CALL_FAILED, e)
    check("ui.progress", a.progress(5, 10, "itest") is True and a.progress(0, done=True) is True)

    # settings
    n_events = len(events)
    a.set_setting("answer", {"value": 42})
    check("settings.roundtrip", a.setting("answer") == {"value": 42})
    check("event.settings.changed", wait(lambda: any(e["name"] == "settings.changed" for e in events[n_events:]), 5))

    # CAD: a mesh made for a model file is what the viewer reads for it
    info = a.cad_info()
    check("cad.info", "glb" in info["meshFormats"], info)
    exch = info["exchange"]
    os.makedirs(exch, exist_ok=True)
    src = os.path.join(exch, "dummy.stp")
    open(src, "w").write("ISO-10303-21; not a real model, the registered mesh is used\n")
    glb = mesh.write_glb(os.path.join(exch, "dummy.glb"),
                         [mesh.Part([(0, 0, 0), (45, 0, 0), (0, 90, 0), (0, 0, 70)],
                                    [(0, 1, 2), (0, 1, 3), (0, 2, 3), (1, 2, 3)], (0.2, 0.4, 0.8, 1))])
    r = a.register_mesh(src, glb)
    check("cad.registerMesh", r["triangles"] == 4, r)
    mi = a.mesh_info(src)
    check("cad.meshInfo_uses_registered_mesh", mi["triangles"] == 4 and mi["colors"]
          and abs(mi["max"][1] - 90) < 1e-3, mi)

    # the STEP import add-on's pipeline (Open CASCADE in the add-on) and
    # QElectroTech's own readers: STEP (OCCT in QElectroTech), the glTF
    # mesh, and the layout element in the user collection
    ocp = os.environ.get("QET_ITEST_OCP_PYTHON")
    if ocp:
        import subprocess
        info_file = os.path.join(OUT, "cad-info.json")
        json.dump(info, open(info_file, "w"))
        rep_file = os.path.join(OUT, "step-report.json")
        r = subprocess.run([ocp, os.path.join(os.environ["QET_ITEST_ROOT"], "tests/addons/step_pipeline.py"),
                            info_file, rep_file], capture_output=True, text=True, timeout=300)
        check("step.pipeline", r.returncode == 0, r.stderr[-400:])
        if r.returncode == 0:
            rep = json.load(open(rep_file))
            own = a.api.json("stepInfo", rep["source"])
            size = [h - l for h, l in zip(own["max"], own["min"])]
            check("step.qet_reads_source", own["ok"] and all(abs(x - y) < 0.2 for x, y in zip(size, [18, 90, 66])), own)
            reg = a.register_mesh(rep["model"], rep["mesh"])
            mi = a.mesh_info(rep["model"])
            check("step.qet_shows_simplified_mesh", mi["triangles"] == reg["triangles"] == rep["triangles"]
                  and mi["colors"] and abs(mi["min"][2]) < 1e-3 and abs(mi["max"][1] - 45) < 0.01, mi)
            a.reload_collection()
            view = a.api.json("panelDeviceView", "DEV-18", "ITEST")
            check("step.layout_view_found", view["ok"] and abs(view["width"] - 18) < 0.6
                  and abs(view["height"] - 90) < 0.6, view)

    # concurrency: the reader add-on read while we wrote
    check("concurrent.reader", wait(lambda: os.path.exists(os.path.join(OUT, "reader.json")), 30))
    if os.path.exists(os.path.join(OUT, "reader.json")):
        rd = json.load(open(os.path.join(OUT, "reader.json")))
        check("concurrent.reader_reads", rd["reads"] > 5 and not rd["errors"], rd)
        check("permission.denied_for_reader", rd["denied"] == errors.PERMISSION_DENIED, rd)
        check("permission.every_method_beyond_read_refused",
              rd.get("not_read", 0) > 100 and rd.get("refused") == rd.get("not_read") and not rd.get("allowed"),
              {k: rd.get(k) for k in ("methods", "not_read", "refused", "allowed")})
        check("permission.every_protocol_request_beyond_read_refused",
              rd.get("protocol_refused") == rd.get("protocol") and not rd.get("protocol_allowed"),
              {k: rd.get(k) for k in ("protocol", "protocol_refused", "protocol_allowed")})

    # crashing add-on: its open transaction rolled back, restarted at most 3 times a minute
    open(os.path.join(OUT, "go-crasher"), "w").close()
    time.sleep(9)
    starts = open(os.path.join(OUT, "crasher-starts.txt")).read().count("start") \
        if os.path.exists(os.path.join(OUT, "crasher-starts.txt")) else 0
    check("crash.restarted_then_stopped", starts == 4, starts)
    check("crash.transaction_rolled_back", "CRASH-TX" not in texts(), texts())

    # a second project
    second = os.environ.get("QET_ITEST_SECOND")
    if second:
        a.open_project(second)
        ok = wait(lambda: len(a.projects()) == 2, 30)
        check("project.second_open", ok, a.projects())
        other = [p for p in a.projects() if p["id"] != p1]
        if other:
            p2 = other[0]["id"]
            api1, api2 = a.project(p1), a.project(p2)
            check("project.addressed_by_id", api1.folioCount() == folios, api1.folioCount())
            with a.transaction("second project", project=p2):
                api2.addText(0, "ITEST-P2", 10.0, 10.0)
            check("project.write_other", "ITEST-P2" in texts(api2) and "ITEST-P2" not in texts(api1))
            check("event.project.opened", any(e["name"] == "project.opened" for e in events))

    check("done", True)


try:
    main()
except Exception:
    results["exception"] = [False, traceback.format_exc()]
with open(os.path.join(OUT, "main.json"), "w") as f:
    json.dump(results, f, indent=1)
a.serve_for(600)
