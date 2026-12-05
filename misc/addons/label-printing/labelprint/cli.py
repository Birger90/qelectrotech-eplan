# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The command line of the label printing, as the fork had it built in up to 1.74.2
built in (--export-marking, --thm-prn, --thm-status, --thm-send,
--thm-printers, --thm-load, --thm-transport). The project is read through
QElectroTech's own read-only query on its command line:

    qelectrotech --query "<SELECT>" project.qet --json

Usage: python -m labelprint.cli <command> ...   (from the add-on folder)
       --qet PATH     the QElectroTech program (else QET_BINARY, else
                      "qelectrotech" on the PATH)
       --data DIR     the add-on's data folder (settings.json)
Exit codes as before: 0 done, 1 failed, 2 wrong use, 3 printer not ready,
4 nothing sent (--thm-send without --yes).
"""
import json
import os
import shutil
import subprocess
import sys

from . import legacy, marking, mprintpro
from .store import Store
from .thm import client as thmclient
from .thm import job as thmjob
from .thm import layouts as thmlayouts
from .thm import printers as thmprinters

_render = None


def _thmrender():
    global _render
    if _render is None:
        from PySide6.QtGui import QGuiApplication
        QGuiApplication.instance() or QGuiApplication(sys.argv[:1])
        from .thm import render
        _render = render
    return _render


class QueryApi:
    """api.query() by QElectroTech's command line, for one project."""

    def __init__(self, project, qet):
        self.project = project
        self.qet = qet
        self.error = ""

    def query(self, sql):
        self.error = ""
        p = subprocess.run([self.qet, "--query", sql, self.project, "--json"], capture_output=True, text=True,
                           encoding="utf-8")
        if p.returncode != 0:
            self.error = (p.stderr or "").strip() or "qelectrotech --query ended with %d" % p.returncode
            return []
        out = p.stdout.strip()
        start = out.find("[")
        try:
            rows = json.loads(out[start:]) if start >= 0 else []
        except ValueError as e:
            self.error = "cannot read the answer of qelectrotech --query: %s" % e
            return []
        for r in rows:
            r.pop("project", None)
        return rows

    def queryError(self):
        return self.error


def _qet(args):
    if args.get("qet"):
        return args["qet"]
    return os.environ.get("QET_BINARY") or shutil.which("qelectrotech") or "qelectrotech"


def _split(argv):
    """(positional, options): --name value pairs and flags."""
    flags = {"--short", "--one-end", "--mprint", "--open", "--print", "--full", "--no-merge", "--yes", "--picture",
             "--usual", "--rotate", "--json"}
    pos, opt = [], {}
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in flags:
            opt[a] = opt.get(a, "") + "1"
        elif a.startswith("--"):
            value = argv[i + 1] if i + 1 < len(argv) else ""
            opt[a] = (opt[a] + "," + value) if a in opt and a == "--material" else value
            i += 1
        else:
            pos.append(a)
        i += 1
    return pos, opt


def _folios(text, o):
    r = text.split("-")
    try:
        o.folio_from = int(r[0])
        o.folio_to = int(r[1]) if len(r) > 1 else o.folio_from
    except ValueError:
        return False
    return o.folio_from >= 1 and o.folio_to >= o.folio_from


def export_marking(argv, store, qet, out, err):
    usage = ("Usage: export-marking <project.qet> <output.csv> [--format phoenix|weidmueller|wago|neutral] "
             "[--kinds wires,terminals,devices,cables] [--folios N[-M]] [--plant P] [--location L] [--short] "
             "[--one-end] [--printer printjet|thm] [--material Klemme=N,Draht=N,...] "
             "[--mprint [--open] [--print] [--mprint-exe PATH]]\n")
    pos, opt = _split(argv)
    o = marking.Options()
    mp = mprintpro.load(store.get("mprintpro"))
    known = {"--printer", "--material", "--mprint", "--open", "--print", "--mprint-exe", "--format", "--kinds",
             "--folios", "--plant", "--location", "--short", "--one-end"}
    for k in opt:
        if k not in known:
            err.write("Unknown option %s\n%s" % (k, usage))
            return 2
    if "--printer" in opt:
        p = mprintpro.printer_from_key(opt["--printer"])
        if p is None:
            err.write("Unknown --printer; expected printjet or thm.\n")
            return 2
        mp.printer = p
        mp.materials = [""] * 5
        o.format = marking.WEIDMUELLER
    if "--material" in opt:
        o.format = marking.WEIDMUELLER
    if "--print" in opt:
        mp.print = True
    if "--mprint-exe" in opt:
        mp.exe = opt["--mprint-exe"]
    if "--format" in opt:
        f = marking.format_from_key(opt["--format"])
        if f is None:
            err.write("Unknown --format; expected phoenix, weidmueller, wago or neutral.\n")
            return 2
        o.format = f
    if "--kinds" in opt:
        k = marking.kinds_from_keys(opt["--kinds"])
        if k is None:
            err.write("Unknown --kinds; expected wires, terminals, devices, cables or all.\n")
            return 2
        o.kinds = k
    if "--folios" in opt and not _folios(opt["--folios"], o):
        err.write("--folios takes a folio number or a range such as 2-5.\n")
        return 2
    o.plant = opt.get("--plant", "")
    o.location = opt.get("--location", "")
    o.full_designation = "--short" not in opt
    o.both_ends = "--one-end" not in opt
    if len(pos) < 2:
        err.write(usage)
        return 2
    error = mprintpro.parse_materials(opt.get("--material", ""), mp)
    if error:
        err.write(error + "\n")
        return 2
    if not os.path.exists(pos[0]):
        err.write("Project not found: %s\n" % pos[0])
        return 2
    api = QueryApi(pos[0], qet)
    try:
        items = marking.collect(api, o)
    except marking.QueryError as e:
        err.write("Marking export failed: %s\n" % e)
        return 1
    if "--mprint" in opt or "--open" in opt:
        base = os.path.basename(pos[0]).rsplit(".", 1)[0]
        jobs, error = mprintpro.write_jobs(items, mp, pos[1], base)
        if not jobs:
            err.write((error or "No markers to export.") + "\n")
            return 1
        exe = mprintpro.find_exe(mp)

        def quoted(a):
            return '"%s"' % a if " " in a else a
        for job in jobs:
            command = [quoted(exe or "MPrintPRO.exe")] + [quoted(a) for a in mprintpro.arguments(job, mp.print)]
            out.write("%d marker(s) on %s %s -> %s\n  %s\n" % (job.markers, job.material,
                                                             job.material_name or "(own material)", job.file,
                                                             " ".join(command)))
        if "--open" in opt:
            error = mprintpro.open_jobs(jobs, mp)
            if error:
                err.write(error + "\n")
                return 1
        return 0
    if o.format == marking.WEIDMUELLER:
        o.materials = mprintpro.materials_by_key(mp)
    data, n = marking.write(items, o.format, o.materials)
    try:
        with open(pos[1] + ".part", "wb") as f:
            f.write(data)
        os.replace(pos[1] + ".part", pos[1])
    except OSError as e:
        err.write("Marking export failed: %s\n" % e)
        return 1
    out.write("Exported %d marker(s) (%s) -> %s\n" % (n, o.format, pos[1]))
    return 0


_PROFILE_OPTIONS = ("--width", "--height", "--gap", "--sensor", "--columns", "--pitch", "--margin", "--text-size",
                    "--font", "--baseline", "--speed", "--heat")
_THM_KNOWN = set(_PROFILE_OPTIONS) | {"--kinds", "--folios", "--plant", "--location", "--full", "--short",
                                      "--one-end", "--copies", "--no-merge", "--yes", "--picture", "--printer",
                                      "--material", "--layouts", "--family", "--usual", "--roller", "--rotate"}


def _thm_options(argv, err):
    pos, opt = _split(argv)
    for k in opt:
        if k not in _THM_KNOWN:
            err.write("Unknown option %s\n" % k)
            return None
    o = {"pos": pos, "opt": opt, "marking": marking.Options(kinds=marking.WIRE), "copies": 1}
    m = o["marking"]
    if "--kinds" in opt:
        k = marking.kinds_from_keys(opt["--kinds"])
        if k is None:
            err.write("Unknown --kinds; expected wires, terminals, devices, cables or all.\n")
            return None
        m.kinds = k
    if "--folios" in opt and not _folios(opt["--folios"], m):
        err.write("--folios takes a folio number or a range such as 2-5.\n")
        return None
    m.plant = opt.get("--plant", "")
    m.location = opt.get("--location", "")
    if "--full" in opt:
        m.full_designation = True
    if "--short" in opt:
        m.full_designation = False
    if "--one-end" in opt:
        m.both_ends = False
    if "--copies" in opt:
        try:
            o["copies"] = int(opt["--copies"])
        except ValueError:
            o["copies"] = 0
        if o["copies"] < 1:
            err.write("--copies takes a number of 1 or more.\n")
            return None
    if "--family" in opt and thmjob.family_from_key(opt["--family"]) is None:
        err.write("Unknown --family; expected mmp or multimark.\n")
        return None
    return o


def _printer_for(printers, o, needed, err):
    opt = o["opt"]
    if opt.get("--printer"):
        i = thmprinters.index_of(printers, opt["--printer"])
        if i < 0:
            err.write('No THM printer with the ID "%s" is set up (see thm-printers).\n' % opt["--printer"])
        return i
    if not opt.get("--material"):
        if needed:
            err.write("Name the printer with --printer <ID> or the article loaded with --material <number>.\n")
        return -1
    outcome, matches, message = thmprinters.choose(printers, opt["--material"])
    if outcome == thmprinters.UNIQUE:
        return matches[0]
    err.write(message + "\n")
    if outcome == thmprinters.SEVERAL:
        for i in matches:
            err.write("  --printer %s  (%s)\n" % (printers[i].id, printers[i].name))
    return -1


def _apply_profile(opt, p, err):
    for k in _PROFILE_OPTIONS + ("--rotate",):
        if k not in opt:
            continue
        v = opt[k]
        try:
            if k == "--sensor":
                s = thmjob.sensor_from_key(v)
                if s is None:
                    raise ValueError
                p.sensor = s
            elif k == "--rotate":
                p.rotate = True
            elif k == "--columns":
                p.columns = int(v)
            elif k == "--font":
                p.font = int(v)
            elif k == "--speed":
                p.speed = int(v)
                p.set_heat = True
            elif k == "--heat":
                p.heat = int(v)
                p.set_heat = True
            else:
                f = float(v)
                if k == "--width":
                    p.width = f
                elif k == "--height":
                    p.height = f
                elif k == "--gap":
                    p.gap = f
                elif k == "--pitch":
                    p.column_pitch = f
                elif k == "--margin":
                    p.margin_left = p.margin_right = f
                elif k == "--text-size":
                    p.text_size = f
                elif k == "--baseline":
                    p.baseline = f
        except ValueError:
            err.write("Bad value for %s: %s\n" % (k, v))
            return False
    return True


def _layouts(o, store, err):
    path = o["opt"].get("--layouts") or thmprinters.layouts_file(store.get("thm_print"))
    if not path:
        return []
    variants, error = thmlayouts.read(path)
    if error:
        err.write(error + "\n")
    return variants


def _family_printer(printer, o):
    p = thmprinters.from_dict(thmprinters.to_dict(printer)) if printer else thmprinters.Printer()
    family = thmjob.family_from_key(o["opt"].get("--family", "")) if o["opt"].get("--family") else None
    if family:
        p.model = "THM MultiMark" if family == thmjob.MULTIMARK else "THM MMP"
    return p


def _labels(path, o, qet, err):
    if not os.path.exists(path):
        err.write("Project not found: %s\n" % path)
        return None
    try:
        items = marking.collect(QueryApi(path, qet), o["marking"])
    except marking.QueryError as e:
        err.write("%s\n" % e)
        return None
    return thmjob.to_labels(items, o["copies"], "--no-merge" not in o["opt"])


def _build(labels, profile, picture):
    return _thmrender().build(labels, profile) if picture else thmjob.build(labels, profile)


def thm_prn(argv, store, qet, out, err):
    o = _thm_options(argv, err)
    if o is None:
        return 2
    opt = o["opt"]
    if len(o["pos"]) < 2:
        err.write("Usage: thm-prn <project.qet> <output.prn> [--printer ID | --material NO] [--kinds ...] "
                  "[--folios N[-M]] [--plant P] [--location L] [--full|--short] [--one-end] [--copies N] "
                  "[--no-merge] [--layouts FILE] [--family mmp|multimark] [--picture] [--width MM --height MM "
                  "--gap MM --sensor l1|e|l0|l2 --columns N --pitch MM --margin MM --text-size MM --font N "
                  "--baseline MM --speed MM_S --heat N --rotate]\n")
        return 2
    printers = thmprinters.load(store.get("thm_print"))
    layouts = _layouts(o, store, err)
    profile = thmjob.Profile()
    named = None
    if opt.get("--printer"):
        i = _printer_for(printers, o, True, err)
        if i < 0:
            return 2
        named = printers[i]
    article = opt.get("--material") or (named.material_no if named else "")
    if article and thmlayouts.best(layouts, article) >= 0:
        prof, source, error = thmlayouts.job_profile(layouts, article, _family_printer(named, o))
        if prof is None:
            err.write(error + "\n")
            return 1
        profile = prof
        out.write("Profile: %s\n" % source)
    elif named:
        profile = named.profile.copy()
    elif opt.get("--material"):
        i = _printer_for(printers, o, True, err)
        if i < 0:
            return 2
        profile = printers[i].profile.copy()
    if not _apply_profile(opt, profile, err):
        return 2
    labels = _labels(o["pos"][0], o, qet, err)
    if labels is None:
        return 1
    data, error = _build(labels, profile, "--picture" in opt)
    if not data:
        err.write(error + "\n")
        return 1
    try:
        with open(o["pos"][1] + ".part", "wb") as f:
            f.write(data)
        os.replace(o["pos"][1] + ".part", o["pos"][1])
    except OSError as e:
        err.write("Cannot write %s: %s\n" % (o["pos"][1], e))
        return 1
    out.write("%d label(s), %d text(s) -> %s\n" % (thmjob.label_count(labels), len(labels), o["pos"][1]))
    return 0


def thm_status(argv, store, out, err):
    pos, opt = _split(argv)
    if not pos:
        err.write("Usage: thm-status <printer ID | host[:port]> [--json]\n")
        return 2
    printers = thmprinters.load(store.get("thm_print"))
    index = thmprinters.index_of(printers, pos[0])
    host, port = pos[0], 9100
    if index >= 0:
        host, port = printers[index].host, printers[index].port
    elif host.count(":") == 1 and host.rfind(":") > 0:
        h, p = host.rsplit(":", 1)
        if not p.isdigit() or int(p) == 0:
            err.write("Bad port in %s\n" % pos[0])
            return 2
        host, port = h, int(p)
    c = thmclient.Client(host, port)
    version = c.run(thmclient.VERSION)
    if not version.ok:
        err.write(version.error + "\n")
        return 1
    status_reply = c.run(thmclient.STATUS)
    material_reply = c.run(thmclient.MATERIAL)
    status = thmjob.parse_status(status_reply.data)
    material = thmjob.parse_material(material_reply.data)
    fit = thmjob.material_fit(material, printers[index].profile) if index >= 0 else thmjob.UNKNOWN
    if "--json" in opt:
        o = {"host": host, "port": port}
        if index >= 0:
            o["printer"] = printers[index].id
        o.update({"version": thmjob.parse_version(version.data), "status_raw": status.raw.decode("latin-1"),
                  "status_valid": status.valid, "online": status.online, "error": status.error,
                  "error_text": thmjob.error_text(status.error), "pending": status.pending,
                  "interpreter_active": status.interpreter_active, "material_raw": material.raw.decode("latin-1"),
                  "synchronized": material.synchronized, "label_distance_mm": material.pitch,
                  "profile_fits": None if fit == thmjob.UNKNOWN else fit == thmjob.FITS})
        if not status_reply.ok:
            o["status_failure"] = status_reply.error
        if not material_reply.ok:
            o["material_failure"] = material_reply.error
        out.write(json.dumps(o, indent=4, ensure_ascii=False) + "\n")
    else:
        out.write("Printer: %s\n" % thmjob.parse_version(version.data))
        out.write("Status: %s\n" % (thmjob.status_text(status) if status_reply.ok else status_reply.error))
        out.write("Material: %s\n" % (thmjob.material_text(material) if material_reply.ok else material_reply.error))
        if fit == thmjob.DIFFERS:
            out.write("The label distance does not fit the profile of %s.\n" % printers[index].name)
    if not status_reply.ok:
        return 1
    return 0 if status.valid and status.online and not status.has_error() else 3


def thm_send(argv, store, qet, out, err):
    o = _thm_options(argv, err)
    if o is None:
        return 2
    opt = o["opt"]
    if not o["pos"]:
        err.write("Usage: thm-send <project.qet | job.prn> (--printer ID | --material NO) [the options of thm-prn] "
                  "[--yes]\n")
        return 2
    printers = thmprinters.load(store.get("thm_print"))
    index = _printer_for(printers, o, True, err)
    if index < 0:
        return 2
    printer = thmprinters.from_dict(thmprinters.to_dict(printers[index]))
    if opt.get("--material") and thmprinters.normalized_material(opt["--material"]) != \
            thmprinters.normalized_material(printer.material_no):
        err.write('"%s" is loaded with %s, not %s. Confirm the change first: thm-load %s %s\n' % (
            printer.name, printer.material_no, opt["--material"], printer.id, opt["--material"]))
        return 2
    error = thmprinters.validate(printer, False)
    if error:
        err.write(error + "\n")
        return 2
    source_file = o["pos"][0]
    is_prn = source_file.lower().endswith(".prn")
    if not is_prn:
        prof, source, error = thmlayouts.job_profile(_layouts(o, store, err), printer.material_no,
                                                     _family_printer(printer, o))
        if prof is None:
            err.write(error + "\n")
            return 2
        printer.profile = prof
        out.write("Profile: %s\n" % source)
    if not _apply_profile(opt, printer.profile, err):
        return 2
    if is_prn:
        try:
            with open(source_file, "rb") as f:
                data = f.read()
        except OSError as e:
            err.write("Cannot open %s: %s\n" % (source_file, e))
            return 1
        quantity = "file %s, %d bytes" % (os.path.basename(source_file), len(data))
    else:
        labels = _labels(source_file, o, qet, err)
        if labels is None:
            return 1
        data, error = _build(labels, printer.profile, "--picture" in opt)
        if not data:
            err.write(error + "\n")
            return 1
        quantity = "%d label(s), %d text(s)" % (thmjob.label_count(labels), len(labels))
    lpd = printer.transport == thmclient.LPD
    out.write("Target: %s (%s:%s)\n" % (printer.name, printer.host, "515, LPD" if lpd else printer.port))
    out.write("Article: %s\n" % (printer.material_no if not printer.material_name
                                 else printer.material_no + " – " + printer.material_name))
    out.write("Quantity: %s\n" % quantity)
    if "--yes" not in opt:
        out.write("Nothing sent. Add --yes to print.\n")
        return 4
    c = thmclient.Client(printer.host, printer.port)
    c.set_job_transport(printer.transport, printer.lpd_queue)
    status_reply = c.run(thmclient.STATUS)
    if not status_reply.ok:
        if not lpd:
            err.write(status_reply.error + "\n")
            return 1
        out.write("No status by RawIP (%s); sending by LPD all the same.\n" % status_reply.error)
    else:
        status = thmjob.parse_status(status_reply.data)
        if not status.valid or not status.online or status.has_error():
            err.write("Not sent: %s\n" % thmjob.status_text(status))
            return 3
    sent = c.run(thmclient.JOB, data)
    if not sent.ok:
        err.write(sent.error + "\n")
        return 1
    out.write(("Sent to %s by LPD; the printer confirmed the job.\n" if lpd else "Sent to %s.\n") % printer.name)
    return 0


def thm_printers(argv, store, out, err):
    _, opt = _split(argv)
    printers = thmprinters.load(store.get("thm_print"))
    if "--json" in opt:
        rows = []
        for p in printers:
            rows.append({"id": p.id, "name": p.name, "model": p.model, "host": p.host, "port": p.port,
                         "transport": thmclient.transport_key(p.transport), "lpd_queue": p.lpd_queue,
                         "material_no": p.material_no, "material_name": p.material_name, "loaded_at": p.loaded_at,
                         "usual_material_no": p.usual_material_no, "usual_material_name": p.usual_material_name,
                         "roller": p.roller, "family": thmjob.family_key(p.family()), "width": p.profile.width,
                         "height": p.profile.height, "gap": p.profile.gap,
                         "sensor": thmjob.sensor_key(p.profile.sensor), "columns": p.profile.columns})
        out.write(json.dumps(rows, indent=4, ensure_ascii=False) + "\n")
        return 0
    if not printers:
        out.write("No THM printer is set up.\n")
    for p in printers:
        line = "%s\t%s\t%s:%s\t%s\t%s x %s mm" % (p.id, p.name, p.host,
                                                 "515 (LPD)" if p.transport == thmclient.LPD else p.port,
                                                 p.material_no, thmjob.number(p.profile.width),
                                                 thmjob.number(p.profile.height))
        if thmprinters.changed_from_usual(p):
            line += "\tusually %s" % p.usual_material_no
        out.write(line + "\n")
    return 0


def thm_load(argv, store, out, err):
    o = _thm_options(argv, err)
    if o is None:
        return 2
    if len(o["pos"]) < 2:
        err.write("Usage: thm-load <printer ID> <article> [--usual] [--roller TEXT] [--layouts FILE]\n")
        return 2
    st = store.get("thm_print")
    printers = thmprinters.load(st)
    index = thmprinters.index_of(printers, o["pos"][0])
    if index < 0:
        err.write('No THM printer with the ID "%s" is set up (see thm-printers).\n' % o["pos"][0])
        return 2
    article = o["pos"][1].strip()
    layouts = _layouts(o, store, err)
    v = thmlayouts.best(layouts, article)
    name = layouts[v].name if v >= 0 else ""
    p = printers[index]
    thmprinters.confirm_loading(p, article, name, usual="--usual" in o["opt"])
    if o["opt"].get("--roller"):
        p.roller = o["opt"]["--roller"]
    thmprinters.save(st, printers)
    store.put("thm_print", st)
    out.write("%s is now loaded with %s.\n" % (p.name, article if not name else article + " – " + name))
    if v >= 0:
        if layouts[v].ribbon:
            out.write("Ribbon: %s\n" % layouts[v].ribbon)
        if layouts[v].refusal:
            out.write("Cannot be printed yet: %s\n" % layouts[v].refusal)
    if p.roller:
        out.write("Roller: %s\n" % p.roller)
    if thmprinters.changed_from_usual(p):
        out.write("Usual article: %s\n" % p.usual_material_no)
    return 0


def thm_transport(argv, store, out, err):
    pos, opt = _split(argv)
    key = pos[1].strip().lower() if len(pos) > 1 else ""
    if len(pos) < 2 or key not in ("rawip", "lpd"):
        err.write("Usage: thm-transport <printer ID> rawip|lpd [--queue NAME]\n")
        return 2
    st = store.get("thm_print")
    printers = thmprinters.load(st)
    index = thmprinters.index_of(printers, pos[0])
    if index < 0:
        err.write('No THM printer with the ID "%s" is set up (see thm-printers).\n' % pos[0])
        return 2
    p = printers[index]
    p.transport = thmclient.transport_from_key(key)
    if opt.get("--queue", "").strip():
        p.lpd_queue = opt["--queue"].strip()
    thmprinters.save(st, printers)
    store.put("thm_print", st)
    out.write(("%s now gets its jobs by LPD (port 515, queue %s).\n" % (p.name, p.lpd_queue))
              if p.transport == thmclient.LPD else ("%s now gets its jobs by RawIP on port %d.\n" % (p.name, p.port)))
    return 0


COMMANDS = {"export-marking", "thm-prn", "thm-status", "thm-send", "thm-printers", "thm-load", "thm-transport"}


def main(argv=None, out=None, err=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    out = out or sys.stdout
    err = err or sys.stderr
    common = {}
    for name in ("--qet", "--data"):
        if name in argv:
            i = argv.index(name)
            common[name[2:]] = argv[i + 1] if i + 1 < len(argv) else ""
            del argv[i:i + 2]
    if not argv or argv[0].lstrip("-") not in COMMANDS:
        err.write(__doc__)
        err.write("Commands: %s\n" % ", ".join(sorted(COMMANDS)))
        return 2
    command = argv.pop(0).lstrip("-")
    store = Store(common.get("data") or None)
    note = legacy.take_over(store)
    if note:
        err.write(note + "\n")
    qet = _qet(common)
    if command == "export-marking":
        return export_marking(argv, store, qet, out, err)
    if command == "thm-prn":
        return thm_prn(argv, store, qet, out, err)
    if command == "thm-status":
        return thm_status(argv, store, out, err)
    if command == "thm-send":
        return thm_send(argv, store, qet, out, err)
    if command == "thm-printers":
        return thm_printers(argv, store, out, err)
    if command == "thm-load":
        return thm_load(argv, store, out, err)
    return thm_transport(argv, store, out, err)


if __name__ == "__main__":
    raise SystemExit(main())
