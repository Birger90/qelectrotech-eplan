# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""How a part is fixed, read from its geometry, for the cabinet layout.

The part is oriented as geometry.orient() leaves it: mounting side on
z = 0, x along the DIN rail, y across it, millimetres.

DIN rail (TS 35, EN 60715): seen from behind, a clip-on part has two hooks
that grip the rail's edges 35 mm apart and, between them, the surface that
rests on the rail's top. The lowest height of the back over every x, for
each y (rear_profile), shows both: low points at the hooks, a floor
between them. The floor's height above the lowest point is how far the
part reaches behind the rail's top: EPLAN's "Aufklipshöhe"
(snap_height_mm in QElectroTech), and the floor's middle is where the
rail's centre line lies (middle_offset_mm, from the part's centre).

Screws: cylindrical faces whose axis is the mounting direction, open at
the mounting side, of a diameter screws use (2.4 to 8.5 mm): Model.cylinders().

What the layout reads (PanelLayout): the element's informations
width_mm, height_mm, depth_mm, snap_height_mm, middle_offset_mm and its
<drillingpatterns> -- a "Hutschiene" variant (din_rail="1", no holes)
and/or a "Schraubbefestigung" variant with the holes, positions in mm from
the part's centre, y up (as bohrbilder.csv and the EDZ import write them).
middle_offset_mm: how far the rail's centre lies below the part's centre
(PanelLayout::railSnap), so -centre_y.
"""
import numpy as np

RAIL_WIDTH = 35.0          # TS 35
HOOK_ZONE = (15.0, 21.5)   # where the hooks lie, from the rail's centre, mm
SCREW_DIAMETERS = (2.4, 8.5)


def rear_profile(groups, res=0.25):
    """(y positions, lowest z over x) of the oriented triangles, sampled
    on a grid of points inside each triangle."""
    pts = []
    weights = [(a / 6.0, b / 6.0) for a in range(7) for b in range(7 - a)]
    for v, t in groups.values():
        if not len(t):
            continue
        tri = v[t]
        for a, b in weights:
            pts.append(tri[:, 0] * a + tri[:, 1] * b + tri[:, 2] * (1.0 - a - b))
    if not pts:
        return np.zeros(0), np.zeros(0)
    p = np.concatenate(pts)
    lo = p[:, 1].min()
    n = int((p[:, 1].max() - lo) / res) + 1
    idx = np.minimum(((p[:, 1] - lo) / res).astype(int), n - 1)
    zmin = np.full(n, np.inf)
    np.minimum.at(zmin, idx, p[:, 2])
    return lo + np.arange(n) * res, zmin


def din_rail(groups, res=0.25):
    """The TS 35 clip of an oriented part, or None.

    {"centre_y": rail centre (mm, part coordinates), "snap_height": floor
     above the lowest point, "hooks": [y, y], "floor_span": [y0, y1],
     "score": how clear it is (higher is clearer)}"""
    ys, z = rear_profile(groups, res)
    if len(ys) < 10:
        return None
    finite = np.isfinite(z)
    if finite.sum() < 10:
        return None
    zg = float(z[finite].min())
    best = None
    half = RAIL_WIDTH / 2
    for c in np.arange(ys[0] + 10, ys[-1] - 10 + 1e-9, res):
        inner = finite & (ys > c - half + 2.5) & (ys < c + half - 2.5)
        left = finite & (ys > c - HOOK_ZONE[1]) & (ys < c - HOOK_ZONE[0])
        right = finite & (ys > c + HOOK_ZONE[0]) & (ys < c + HOOK_ZONE[1])
        if inner.sum() < 20 or not left.any() or not right.any():
            continue
        floor = float(z[inner].min())
        hl, hr = float(z[left].min()), float(z[right].min())
        # the hooks reach behind the rail's top; nothing between them does
        depth = floor - max(hl, hr)
        if depth < 1.5 or floor - zg > 8.0:
            continue
        # where the floor is: the rail's top touches it somewhere on both halves
        touch = inner & (z < floor + 0.4)
        if not (touch & (ys < c)).any() or not (touch & (ys > c)).any():
            continue
        score = depth - abs(hl - hr) - 0.2 * abs(float(np.median(ys[touch])) - c)
        if best is None or score > best["score"] + 1e-9:
            yl = float(ys[left][np.argmin(z[left])])
            yr = float(ys[right][np.argmin(z[right])])
            best = {"centre_y": round(float(c), 3), "snap_height": round(floor - zg, 3),
                    "hooks": [round(yl, 3), round(yr, 3)],
                    "floor_span": [round(float(ys[touch].min()), 3), round(float(ys[touch].max()), 3)],
                    "score": round(score, 3)}
    if best is None:
        return None
    # The channel the rail sits in: from the floor outwards until the back
    # dips below the floor -- the hook lips that grip the rail's edges.
    floor = zg + best["snap_height"]
    i = int(np.argmin(np.abs(ys - (best["floor_span"][0] + best["floor_span"][1]) / 2)))
    a = b = i
    while a > 0 and (not finite[a - 1] or z[a - 1] >= floor - 0.3):
        a -= 1
    while b < len(ys) - 1 and (not finite[b + 1] or z[b + 1] >= floor - 0.3):
        b += 1
    y0, y1 = float(ys[a]), float(ys[b])
    best["channel"] = [round(y0, 3), round(y1, 3)]
    best["channel_width"] = round(y1 - y0, 3)
    best["centre_y"] = round((y0 + y1) / 2, 3)
    return best


ORIENTATIONS = [(rx, ry, rz) for rx in (0, 90, 180, 270) for ry in (0, 90, 180, 270) for rz in (0, 90)]


def suggest_orientation(groups, orient):
    """Try the axis-aligned orientations; the one where a TS 35 clip is
    found (rail along x), the clearest first. @p orient is geometry.orient.
    Returns [(score, (rx, ry, rz), rail), ...], empty when none has a clip."""
    seen, found = set(), []
    for rx, ry, rz in ORIENTATIONS:
        o, m = orient(groups, rx, ry, rz)
        key = tuple(np.round(m[:3, :3], 6).ravel())
        if key in seen:
            continue
        seen.add(key)
        r = din_rail(o)
        if r:
            found.append((r["score"], (rx, ry, rz), r))
    found.sort(key=lambda f: -f[0])
    return found


def screw_holes(cylinders, matrix, lo, hi):
    """Holes for screws through the mounting side, from Model.cylinders()
    moved by @p matrix (geometry.orient's): [{"x", "y", "d"}] from the
    part's centre, y up, one per position."""
    centre = (np.asarray(lo) + np.asarray(hi)) / 2
    out = {}
    rot = np.asarray(matrix)[:3, :3]
    move = np.asarray(matrix)[:3, 3]
    for c in cylinders:
        axis = rot @ np.asarray(c["axis"])
        if abs(axis[2]) < 0.995:
            continue
        d = 2 * c["radius"]
        if not SCREW_DIAMETERS[0] <= d <= SCREW_DIAMETERS[1]:
            continue
        ends = [rot @ np.asarray(p) + move for p in c["ends"]]
        zlo = min(e[2] for e in ends)
        if zlo > 1.0 + lo[2]:          # not open at the mounting side
            continue
        if not c.get("inner", True):   # a pin, not a hole
            continue
        x, y = float(ends[0][0] - centre[0]), float(ends[0][1] - centre[1])
        key = (round(x, 1), round(y, 1))
        if key not in out or out[key]["d"] < d:
            out[key] = {"x": round(x, 2), "y": round(y, 2), "d": round(d, 2)}
    return sorted(out.values(), key=lambda h: (h["y"], h["x"]))


def patterns_xml(rail, holes):
    """<drillingpatterns> as PanelPattern::toXml() writes it."""
    parts = []
    if rail:
        parts.append('        <pattern variant="Hutschiene" din_rail="1"/>')
    if holes:
        rows = "\n".join('            <hole type="1" d1="%s" x="%s" y="%s"/>' % (h["d"], h["x"], h["y"]) for h in holes)
        parts.append('        <pattern variant="Schraubbefestigung">\n%s\n        </pattern>' % rows)
    if not parts:
        return ""
    return "    <drillingpatterns>\n%s\n    </drillingpatterns>\n" % "\n".join(parts)
