# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Orientation, 2D projection and preview images, with numpy only.

Coordinate system of QElectroTech's cabinet layout (Panel3DBody): mm,
x to the right, y up, z out of the mounting surface. A device model is
oriented so that its mounting side lies on z = 0 and the device stands in
+z, its outline centred on x = y = 0. That is what ``orient`` does, from
the rotations the user picks; the matrix is kept, the STEP file is not
changed.
"""
import struct
import zlib

import numpy as np


def rotation(rx=0, ry=0, rz=0):
    """4x4 matrix of rotations in degrees about x, then y, then z."""
    def r(axis, deg):
        a = np.radians(deg)
        c, s = np.cos(a), np.sin(a)
        m = np.eye(4)
        i, j = {"x": (1, 2), "y": (2, 0), "z": (0, 1)}[axis]
        m[i, i], m[i, j], m[j, i], m[j, j] = c, -s, s, c
        return np.round(m, 12)
    return r("z", rz) @ r("y", ry) @ r("x", rx)


def transform(points, m):
    p = np.hstack([points, np.ones((len(points), 1))])
    return (p @ m.T)[:, :3]


def orient(groups, rx=0, ry=0, rz=0):
    """Rotate, then move: mounting side on z = 0, centred in x and y.

    Returns (oriented groups, the 4x4 matrix applied to the model)."""
    rot = rotation(rx, ry, rz)
    allpts = np.vstack([transform(v, rot) for v, _ in groups.values()])
    lo, hi = allpts.min(axis=0), allpts.max(axis=0)
    move = np.eye(4)
    move[:3, 3] = [-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2]]
    m = move @ rot
    return {k: (transform(v, m), t) for k, (v, t) in groups.items()}, m


def bounds(groups):
    allpts = np.vstack([v for v, _ in groups.values()])
    return allpts.min(axis=0), allpts.max(axis=0)


def triangle_count(groups):
    return int(sum(len(t) for _, t in groups.values()))


# ---------------------------------------------------------------- projection
def _rasterize(groups, res, drop_axis=2):
    """Occupancy grid of the triangles projected along ``drop_axis``."""
    keep = [a for a in range(3) if a != drop_axis]
    lo, hi = bounds(groups)
    x0, y0 = lo[keep[0]] - res, lo[keep[1]] - res
    w = int(np.ceil((hi[keep[0]] - lo[keep[0]]) / res)) + 3
    h = int(np.ceil((hi[keep[1]] - lo[keep[1]]) / res)) + 3
    grid = np.zeros((h, w), dtype=bool)
    ys, xs = np.mgrid[0:h, 0:w]
    cx = x0 + (xs + 0.5) * res
    cy = y0 + (ys + 0.5) * res
    for v, t in groups.values():
        p = v[:, keep]
        for a, b, c in t:
            pa, pb, pc = p[a], p[b], p[c]
            mnx, mxx = min(pa[0], pb[0], pc[0]), max(pa[0], pb[0], pc[0])
            mny, mxy = min(pa[1], pb[1], pc[1]), max(pa[1], pb[1], pc[1])
            i0, i1 = int((mnx - x0) / res), int((mxx - x0) / res) + 1
            j0, j1 = int((mny - y0) / res), int((mxy - y0) / res) + 1
            if i1 <= i0 or j1 <= j0:
                continue
            sx = cx[j0:j1, i0:i1]
            sy = cy[j0:j1, i0:i1]
            d = (pb[1] - pc[1]) * (pa[0] - pc[0]) + (pc[0] - pb[0]) * (pa[1] - pc[1])
            if abs(d) < 1e-12:
                continue
            l1 = ((pb[1] - pc[1]) * (sx - pc[0]) + (pc[0] - pb[0]) * (sy - pc[1])) / d
            l2 = ((pc[1] - pa[1]) * (sx - pc[0]) + (pa[0] - pc[0]) * (sy - pc[1])) / d
            inside = (l1 >= -1e-9) & (l2 >= -1e-9) & (l1 + l2 <= 1 + 1e-9)
            grid[j0:j1, i0:i1] |= inside
    return grid, (x0, y0)


def _trace(grid):
    """Outer and inner boundaries of the filled cells, as closed polylines in cell corners."""
    h, w = grid.shape
    edges = {}
    def add(a, b):
        edges.setdefault(a, []).append(b)
    for j in range(h):
        for i in range(w):
            if not grid[j, i]:
                continue
            if j == 0 or not grid[j - 1, i]:
                add((i, j), (i + 1, j))
            if i == w - 1 or not grid[j, i + 1]:
                add((i + 1, j), (i + 1, j + 1))
            if j == h - 1 or not grid[j + 1, i]:
                add((i + 1, j + 1), (i, j + 1))
            if i == 0 or not grid[j, i - 1]:
                add((i, j + 1), (i, j))
    loops = []
    while edges:
        start = next(iter(edges))
        loop = [start]
        cur = start
        while True:
            nxt = edges[cur].pop()
            if not edges[cur]:
                del edges[cur]
            if nxt == start:
                break
            loop.append(nxt)
            cur = nxt
            if cur not in edges:
                break
        loops.append(loop)
    return loops


def _simplify(points, eps):
    """Douglas-Peucker on a closed loop."""
    pts = np.asarray(points, dtype=float)
    if len(pts) < 4:
        return pts
    def dp(a):
        if len(a) < 3:
            return a
        s, e = a[0], a[-1]
        d = e - s
        n = np.hypot(*d)
        dist = np.abs(d[0] * (a - s)[:, 1] - d[1] * (a - s)[:, 0]) / n if n > 0 else np.hypot(*(a - s).T)
        i = int(np.argmax(dist))
        if dist[i] > eps:
            return np.vstack([dp(a[:i + 1])[:-1], dp(a[i:])])
        return np.vstack([s, e])
    far = int(np.argmax(np.hypot(*(pts - pts[0]).T)))
    return np.vstack([dp(pts[:far + 1])[:-1], dp(np.vstack([pts[far:], pts[:1]]))[:-1]])


def outline(groups, res=0.25, tolerance=0.2, view="top"):
    """The outline of the oriented model seen from the front (view "top": along -z,
    what the mounting plate sees) or from a side, as closed polylines in mm.
    Accuracy: ``res`` (cell size) plus ``tolerance`` (simplification)."""
    axis = {"top": 2, "front": 1, "side": 0}[view]
    grid, (x0, y0) = _rasterize(groups, res, axis)
    loops = []
    for loop in _trace(grid):
        mm = [(x0 + i * res, y0 + j * res) for i, j in loop]
        s = _simplify(mm, tolerance)
        if len(s) >= 3:
            loops.append([tuple(map(float, p)) for p in s])
    return loops


# ------------------------------------------------------------------- preview
def preview_png(groups, size=360, view=(30.0, -35.0)):
    """A shaded picture of the model (painter's algorithm), as PNG bytes."""
    el, az = np.radians(view[0]), np.radians(view[1])
    rot = rotation(0, 0, np.degrees(az))[:3, :3]
    rot = rotation(-90 + np.degrees(el), 0, 0)[:3, :3] @ rot
    tris, cols, depth = [], [], []
    light = np.array([0.3, 0.4, 0.85])
    light /= np.linalg.norm(light)
    for rgba, (v, t) in groups.items():
        p = v @ rot.T
        a, b, c = p[t[:, 0]], p[t[:, 1]], p[t[:, 2]]
        n = np.cross(b - a, c - a)
        ln = np.linalg.norm(n, axis=1)
        ok = ln > 1e-12
        n[ok] /= ln[ok, None]
        shade = 0.35 + 0.65 * np.abs(n @ light)
        base = np.array(rgba[:3])
        for k in np.nonzero(ok)[0]:
            tris.append((a[k, :2], b[k, :2], c[k, :2]))
            cols.append(np.clip(base * shade[k], 0, 1))
            depth.append(a[k, 2] + b[k, 2] + c[k, 2])
    if not tris:
        return _png(np.full((size, size, 3), 255, np.uint8))
    allp = np.array([q for tr in tris for q in tr])
    lo, hi = allp.min(axis=0), allp.max(axis=0)
    scale = (size - 20) / max(1e-9, (hi - lo).max())
    img = np.full((size, size, 3), 255, np.uint8)
    zbuf = np.full((size, size), -np.inf)
    off = (size - (hi - lo) * scale) / 2
    for (pa, pb, pc), col, dz in zip(tris, cols, depth):
        P = [((q - lo) * scale + off) for q in (pa, pb, pc)]
        P = [(x, size - 1 - y) for x, y in P]
        xs = [q[0] for q in P]
        ys = [q[1] for q in P]
        i0, i1 = max(0, int(min(xs))), min(size - 1, int(max(xs)) + 1)
        j0, j1 = max(0, int(min(ys))), min(size - 1, int(max(ys)) + 1)
        if i1 < i0 or j1 < j0:
            continue
        yy, xx = np.mgrid[j0:j1 + 1, i0:i1 + 1] + 0.5
        (x1, y1), (x2, y2), (x3, y3) = P
        d = (y2 - y3) * (x1 - x3) + (x3 - x2) * (y1 - y3)
        if abs(d) < 1e-9:
            continue
        l1 = ((y2 - y3) * (xx - x3) + (x3 - x2) * (yy - y3)) / d
        l2 = ((y3 - y1) * (xx - x3) + (x1 - x3) * (yy - y3)) / d
        inside = (l1 >= 0) & (l2 >= 0) & (l1 + l2 <= 1)
        zz = np.where(inside, dz, -np.inf)
        sub = zbuf[j0:j1 + 1, i0:i1 + 1]
        win = zz > sub
        sub[win] = zz[win]
        img[j0:j1 + 1, i0:i1 + 1][win] = (col * 255).astype(np.uint8)
    return _png(img)


def outline_png(loops, size=360):
    """The 2D outline as a picture (PNG bytes), for the dialog."""
    img = np.full((size, size, 3), 255, np.uint8)
    if not loops:
        return _png(img)
    allp = np.array([p for lp in loops for p in lp])
    lo, hi = allp.min(axis=0), allp.max(axis=0)
    scale = (size - 20) / max(1e-9, (hi - lo).max())
    off = (size - (hi - lo) * scale) / 2
    for lp in loops:
        pts = [((np.array(p) - lo) * scale + off) for p in lp]
        for a, b in zip(pts, pts[1:] + pts[:1]):
            n = int(max(abs(b - a)) + 1)
            for t in np.linspace(0, 1, n + 1):
                x, y = a + (b - a) * t
                img[size - 1 - int(y), min(size - 1, int(x))] = (20, 40, 80)
    return _png(img)


def _png(rgb):
    h, w, _ = rgb.shape
    raw = b"".join(b"\x00" + rgb[j].tobytes() for j in range(h))
    def chunk(kind, data):
        c = kind + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
