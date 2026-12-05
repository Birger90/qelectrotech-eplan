# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Reading STEP with Open CASCADE (OCP): shapes, colours, triangles.

The STEP file itself is never changed: it is read, and what QElectroTech's
3D view shows is a simplified mesh made from it (stepimport.mesh_from).
"""
import hashlib

import numpy as np
from OCP.BRep import BRep_Tool
from OCP.BRepBndLib import BRepBndLib
from OCP.BRepMesh import BRepMesh_IncrementalMesh
from OCP.Bnd import Bnd_Box
from OCP.IFSelect import IFSelect_RetDone
from OCP.Quantity import Quantity_Color, Quantity_TOC_RGB
from OCP.STEPCAFControl import STEPCAFControl_Reader
from OCP.TCollection import TCollection_ExtendedString
from OCP.TDF import TDF_Label
try:  # OCP 7.x
    from OCP.TDF import TDF_LabelSequence
except ImportError:  # OCP 8: NCollection sequences moved to OCP.collections
    from OCP.collections import Sequence_TDF_Label as TDF_LabelSequence
from OCP.TDocStd import TDocStd_Document
from OCP.TopAbs import TopAbs_FACE, TopAbs_FORWARD, TopAbs_REVERSED
from OCP.TopExp import TopExp_Explorer
from OCP.TopLoc import TopLoc_Location
from OCP.TopoDS import TopoDS
from OCP.XCAFDoc import XCAFDoc_ColorSurf, XCAFDoc_ColorGen, XCAFDoc_ColorTool, XCAFDoc_DocumentTool, XCAFDoc_ShapeTool

DEFAULT_COLOR = (0.62, 0.64, 0.68, 1.0)


def face_key(face):
    """The same key for a face wherever it is placed (an assembly places a
    part's faces with its own location) and however it is oriented."""
    return hash(face.Located(TopLoc_Location()).Oriented(TopAbs_FORWARD))


class Model:
    """A STEP file read: its shape, the colour of each face, facts about it."""

    def __init__(self, path):
        self.path = str(path)
        with open(self.path, "rb") as f:
            data = f.read()
        self.sha256 = hashlib.sha256(data).hexdigest()
        self.header = self._header(data[:4000].decode("latin-1", "replace"))
        doc = TDocStd_Document(TCollection_ExtendedString("XmlOcaf"))
        reader = STEPCAFControl_Reader()
        reader.SetColorMode(True)
        reader.SetNameMode(True)
        if reader.ReadFile(self.path) != IFSelect_RetDone:
            raise ValueError(f"not a readable STEP file: {self.path}")
        if not reader.Transfer(doc):
            raise ValueError(f"the STEP file holds no shape: {self.path}")
        self._shapes = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
        self._colors = XCAFDoc_DocumentTool.ColorTool_s(doc.Main())
        labels = TDF_LabelSequence()
        self._shapes.GetFreeShapes(labels)
        if labels.Length() == 0:
            raise ValueError(f"the STEP file holds no shape: {self.path}")
        from OCP.TopoDS import TopoDS_Compound
        from OCP.BRep import BRep_Builder
        builder = BRep_Builder()
        comp = TopoDS_Compound()
        builder.MakeCompound(comp)
        for i in range(1, labels.Length() + 1):
            builder.Add(comp, self._shapes.GetShape_s(labels.Value(i)))
        self.shape = comp
        self._face_colors = self._color_map(labels)
        box = Bnd_Box()
        BRepBndLib.Add_s(self.shape, box)
        mn, mx = box.CornerMin(), box.CornerMax()   # Get() changed its return type in OCCT 8
        x0, y0, z0, x1, y1, z1 = mn.X(), mn.Y(), mn.Z(), mx.X(), mx.Y(), mx.Z()
        self.bounds = (np.array([x0, y0, z0]), np.array([x1, y1, z1]))

    @staticmethod
    def _header(text):
        """Name and originating system from the STEP header, if written."""
        import re
        out = {}
            # ST-Developer (CADENAS, 3Dfindit) writes /* name */ comments into the header
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        m = re.search(r"FILE_NAME\s*\(\s*'([^']*)'", text)
        if m:
            out["name"] = m.group(1)
        m = re.search(r"FILE_NAME\s*\((?:[^;]*?,){5}\s*'([^']*)'", text, re.S)
        if m:
            out["system"] = m.group(1)
        return out

    def _label_color(self, label):
        color = Quantity_Color()
        for kind in (XCAFDoc_ColorSurf, XCAFDoc_ColorGen):
            if XCAFDoc_ColorTool.GetColor_s(label, kind, color):
                return (round(color.Red(), 3), round(color.Green(), 3), round(color.Blue(), 3), 1.0)
        return None

    def _color_map(self, roots):
        """Face colour by face_key(): the colour of the shape it
        belongs to, overridden by a colour set on the face itself; for an
        assembly, the colour of each part (a part used twice has one)."""
        out = {}

        def faces_of(shape, rgba, override):
            exp = TopExp_Explorer(shape, TopAbs_FACE)
            while exp.More():
                key = face_key(exp.Current())
                if override or key not in out:
                    out[key] = rgba
                exp.Next()

        def walk(label, inherited):
            rgba = self._label_color(label) or inherited
            if XCAFDoc_ShapeTool.IsAssembly_s(label):
                comps = TDF_LabelSequence()
                XCAFDoc_ShapeTool.GetComponents_s(label, comps, False)
                for i in range(1, comps.Length() + 1):
                    comp = comps.Value(i)
                    ref = TDF_Label()
                    own = self._label_color(comp)
                    if XCAFDoc_ShapeTool.GetReferredShape_s(comp, ref):
                        walk(ref, own or rgba)
                return
            if rgba:
                faces_of(XCAFDoc_ShapeTool.GetShape_s(label), rgba, False)
            subs = TDF_LabelSequence()
            XCAFDoc_ShapeTool.GetSubShapes_s(label, subs)
            for i in range(1, subs.Length() + 1):
                sub = subs.Value(i)
                c = self._label_color(sub)
                if c:
                    faces_of(XCAFDoc_ShapeTool.GetShape_s(sub), c, True)

        for i in range(1, roots.Length() + 1):
            walk(roots.Value(i), None)
        return out

    def size(self):
        lo, hi = self.bounds
        return hi - lo

    def cylinders(self):
        """Cylindrical faces: [{"axis": (x,y,z), "radius", "ends": [p0, p1],
        "inner": True for a hole (surface faces the axis)}], model
        coordinates. Ends are the axis points at the face's lowest and
        highest parameter along the axis."""
        from OCP.BRepAdaptor import BRepAdaptor_Surface
        from OCP.BRepTools import BRepTools
        from OCP.GeomAbs import GeomAbs_Cylinder
        out = []
        exp = TopExp_Explorer(self.shape, TopAbs_FACE)
        to_face = TopoDS.Face_s if hasattr(TopoDS, "Face_s") else TopoDS.Face
        while exp.More():
            face = to_face(exp.Current())
            exp.Next()
            s = BRepAdaptor_Surface(face, True)
            if s.GetType() != GeomAbs_Cylinder:
                continue
            cyl = s.Cylinder()
            ax = cyl.Axis()
            d, o = ax.Direction(), ax.Location()
            axis = np.array([d.X(), d.Y(), d.Z()])
            origin = np.array([o.X(), o.Y(), o.Z()])
            u0, u1, v0, v1 = BRepTools.UVBounds_s(face)
            ends = [origin + axis * v0, origin + axis * v1]
            # does the face's outward normal point to the axis?
            u, v = (u0 + u1) / 2, (v0 + v1) / 2
            p = s.Value(u, v)
            pt = np.array([p.X(), p.Y(), p.Z()])
            from OCP.gp import gp_Pnt, gp_Vec
            d1u, d1v = gp_Vec(), gp_Vec()
            s.D1(u, v, gp_Pnt(), d1u, d1v)
            n = np.cross([d1u.X(), d1u.Y(), d1u.Z()], [d1v.X(), d1v.Y(), d1v.Z()])
            if face.Orientation() == TopAbs_REVERSED:
                n = -n
            foot = origin + axis * np.dot(pt - origin, axis)
            inner = bool(np.dot(n, foot - pt) > 0)
            out.append({"axis": tuple(axis), "radius": cyl.Radius(), "ends": ends,
                        "inner": inner, "angle": abs(u1 - u0)})
        return out

    def triangulate(self, quality="coarse"):
        """Triangles per colour: {rgba: (vertices Nx3, triangles Mx3)}.

        coarse: chord tolerance 1/200 of the diagonal (at least 0.1 mm),
        angle 0.8 rad -- a simplified mesh for the cabinet view; fine: 1/1000.
        """
        diag = float(np.linalg.norm(self.size()))
        tol = max(0.1, diag / (200.0 if quality == "coarse" else 1000.0))
        BRepMesh_IncrementalMesh(self.shape, tol, False, 0.8 if quality == "coarse" else 0.3, True)
        groups = {}
        exp = TopExp_Explorer(self.shape, TopAbs_FACE)
        while exp.More():
            face = (TopoDS.Face_s if hasattr(TopoDS, "Face_s") else TopoDS.Face)(exp.Current())
            loc = TopLoc_Location()
            tri = BRep_Tool.Triangulation_s(face, loc)
            if tri is not None:
                trsf = loc.Transformation()
                rgba = self._face_colors.get(face_key(face))
                rgba = rgba or DEFAULT_COLOR
                n = tri.NbNodes()
                pts = np.empty((n, 3))
                for i in range(1, n + 1):
                    p = tri.Node(i).Transformed(trsf)
                    pts[i - 1] = (p.X(), p.Y(), p.Z())
                m = tri.NbTriangles()
                tris = np.empty((m, 3), dtype=np.int64)
                rev = face.Orientation() == TopAbs_REVERSED
                for i in range(1, m + 1):
                    a, b, c = tri.Triangle(i).Get()
                    tris[i - 1] = (a - 1, c - 1, b - 1) if rev else (a - 1, b - 1, c - 1)
                v, t = groups.setdefault(rgba, ([], []))
                base = sum(len(x) for x in v)
                v.append(pts)
                t.append(tris + base)
            exp.Next()
        return {k: (np.vstack(v), np.vstack(t)) for k, (v, t) in groups.items() if v}
