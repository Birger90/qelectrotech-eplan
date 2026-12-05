# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Writing meshes the way QElectroTech's 3D view reads them.

Large geometry never goes through the JSON channel: an add-on writes a
binary glTF (.glb) or binary STL file and passes its path
(``addon.register_mesh(source, path)``). QElectroTech reads:

* binary glTF 2.0: TRIANGLES primitives, float POSITION, optional NORMAL,
  unsigned indices, node transforms, material baseColorFactor. Units are
  metres as glTF says, unless ``asset.extras.unit == "mm"``, which
  :func:`write_glb` sets (millimetres, as the cabinet layout works in).
* binary or text STL, in millimetres.

Pure Python (struct only), no dependency.
"""
import json
import struct


class Part:
    """Triangles of one colour: vertices [(x, y, z)], triangles [(i, j, k)]."""

    def __init__(self, vertices, triangles, color=(0.7, 0.7, 0.7, 1.0), normals=None, name=""):
        self.vertices = [tuple(map(float, v)) for v in vertices]
        self.triangles = [tuple(map(int, t)) for t in triangles]
        self.color = tuple(float(c) for c in color) + ((1.0,) if len(color) == 3 else ())
        self.normals = [tuple(map(float, n)) for n in normals] if normals else None
        self.name = name

    def bounds(self):
        xs, ys, zs = zip(*self.vertices)
        return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))


def write_glb(path, parts, unit="mm"):
    """Write ``parts`` (list of Part) as one binary glTF 2.0 file."""
    blob = bytearray()
    views, accessors, meshes, materials, nodes = [], [], [], [], []

    def add_view(data, target):
        while len(blob) % 4:
            blob.append(0)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), "target": target})
        blob.extend(data)
        return len(views) - 1

    for i, p in enumerate(parts):
        if not p.vertices or not p.triangles:
            continue
        pos = struct.pack(f"<{len(p.vertices) * 3}f", *[c for v in p.vertices for c in v])
        lo, hi = p.bounds()
        pv = add_view(pos, 34962)
        accessors.append({"bufferView": pv, "componentType": 5126, "count": len(p.vertices),
                          "type": "VEC3", "min": list(lo), "max": list(hi)})
        attrs = {"POSITION": len(accessors) - 1}
        if p.normals and len(p.normals) == len(p.vertices):
            nv = add_view(struct.pack(f"<{len(p.normals) * 3}f", *[c for n in p.normals for c in n]), 34962)
            accessors.append({"bufferView": nv, "componentType": 5126, "count": len(p.normals), "type": "VEC3"})
            attrs["NORMAL"] = len(accessors) - 1
        idx = [k for t in p.triangles for k in t]
        iv = add_view(struct.pack(f"<{len(idx)}I", *idx), 34963)
        accessors.append({"bufferView": iv, "componentType": 5125, "count": len(idx), "type": "SCALAR"})
        materials.append({"pbrMetallicRoughness": {"baseColorFactor": list(p.color),
                                                   "metallicFactor": 0.1, "roughnessFactor": 0.6}})
        meshes.append({"name": p.name or f"part{i}",
                       "primitives": [{"attributes": attrs, "indices": len(accessors) - 1,
                                       "material": len(materials) - 1, "mode": 4}]})
        nodes.append({"mesh": len(meshes) - 1, "name": p.name or f"part{i}"})

    gltf = {"asset": {"version": "2.0", "generator": "qet_addon.mesh", "extras": {"unit": unit}},
            "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes,
            "meshes": meshes, "materials": materials, "accessors": accessors,
            "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    js = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    js += b" " * ((4 - len(js) % 4) % 4)
    while len(blob) % 4:
        blob.append(0)
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(blob), 0x004E4942))
        f.write(bytes(blob))
    return path


def write_stl(path, parts):
    """Write all triangles of ``parts`` as one binary STL (millimetres)."""
    tris = []
    for p in parts:
        for a, b, c in p.triangles:
            tris.append((p.vertices[a], p.vertices[b], p.vertices[c]))
    with open(path, "wb") as f:
        f.write(b"qet_addon binary STL".ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for v0, v1, v2 in tris:
            ux, uy, uz = (v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2])
            wx, wy, wz = (v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2])
            n = (uy * wz - uz * wy, uz * wx - ux * wz, ux * wy - uy * wx)
            ln = (n[0] ** 2 + n[1] ** 2 + n[2] ** 2) ** 0.5 or 1.0
            f.write(struct.pack("<12fH", n[0] / ln, n[1] / ln, n[2] / ln, *v0, *v1, *v2, 0))
    return path


def read_glb(path):
    """Read a .glb written by write_glb (and simple others) back into parts (tests, checks)."""
    data = open(path, "rb").read()
    magic, version, _ = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF" or version != 2:
        raise ValueError("not a glTF 2.0 binary")
    at, js, blob = 12, None, b""
    while at + 8 <= len(data):
        ln, kind = struct.unpack_from("<II", data, at)
        chunk = data[at + 8: at + 8 + ln]
        if kind == 0x4E4F534A:
            js = json.loads(chunk)
        elif kind == 0x004E4942:
            blob = chunk
        at += 8 + ln
    parts = []
    for mesh in js["meshes"]:
        for prim in mesh["primitives"]:
            def acc(i):
                a = js["accessors"][i]
                v = js["bufferViews"][a["bufferView"]]
                n = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]
                fmt = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}[a["componentType"]]
                vals = struct.unpack_from(f"<{a['count'] * n}{fmt}", blob, v.get("byteOffset", 0) + a.get("byteOffset", 0))
                return [vals[i:i + n] for i in range(0, len(vals), n)] if n > 1 else list(vals)
            verts = acc(prim["attributes"]["POSITION"])
            idx = acc(prim["indices"])
            tris = [tuple(idx[i:i + 3]) for i in range(0, len(idx), 3)]
            col = js["materials"][prim["material"]]["pbrMetallicRoughness"]["baseColorFactor"] if "material" in prim else (0.7, 0.7, 0.7, 1)
            parts.append(Part(verts, tris, col, name=mesh.get("name", "")))
    return parts
