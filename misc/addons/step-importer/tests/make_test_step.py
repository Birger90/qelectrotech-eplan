# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""A test STEP file made with Open CASCADE: a DIN rail device stand-in.

Grey housing 18 x 90 x 60 mm (x, y, z) with a blue front plate (2 mm) and an
orange terminal cylinder (6 mm): 18 x 90 x 66 mm in all, written with colours (STEP AP214, XCAF). NOT a
manufacturer model: it only gives known dimensions and colours to check
the import against. Real manufacturer files are tested with
tests/check_real_step.py on the user's own models.
"""
import sys

from OCP.BRepAlgoAPI import BRepAlgoAPI_Cut
from OCP.BRepPrimAPI import BRepPrimAPI_MakeBox, BRepPrimAPI_MakeCylinder
from OCP.gp import gp_Ax2, gp_Dir, gp_Pnt
from OCP.IFSelect import IFSelect_RetDone
from OCP.Quantity import Quantity_Color, Quantity_TOC_RGB
from OCP.STEPCAFControl import STEPCAFControl_Writer
from OCP.STEPControl import STEPControl_AsIs
from OCP.TCollection import TCollection_ExtendedString
from OCP.TDocStd import TDocStd_Document
from OCP.XCAFDoc import XCAFDoc_ColorSurf, XCAFDoc_DocumentTool


def make(path):
    doc = TDocStd_Document(TCollection_ExtendedString("XmlOcaf"))
    shapes = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
    colors = XCAFDoc_DocumentTool.ColorTool_s(doc.Main())
    housing = BRepPrimAPI_MakeBox(gp_Pnt(100, 200, 300), 18.0, 90.0, 60.0).Shape()
    # the DIN rail slot: 35 mm wide, 7.5 mm deep, across the back
    slot = BRepPrimAPI_MakeBox(gp_Pnt(99, 200 + 27.5, 299), 20.0, 35.0, 8.5).Shape()
    housing = BRepAlgoAPI_Cut(housing, slot).Shape()
    front = BRepPrimAPI_MakeBox(gp_Pnt(101, 210, 360), 16.0, 70.0, 2.0).Shape()
    pin = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(109, 280, 360), gp_Dir(0, 0, 1)), 2.5, 6.0).Shape()
    for shape, rgb in ((housing, (0.55, 0.57, 0.6)), (front, (0.1, 0.3, 0.8)), (pin, (1.0, 0.5, 0.0))):
        label = shapes.AddShape(shape, False)
        colors.SetColor(label, Quantity_Color(*rgb, Quantity_TOC_RGB), XCAFDoc_ColorSurf)
    w = STEPCAFControl_Writer()
    w.SetColorMode(True)
    if not w.Transfer(doc, STEPControl_AsIs) or w.Write(path) != IFSelect_RetDone:
        raise RuntimeError("STEP not written")
    return path


if __name__ == "__main__":
    print(make(sys.argv[1]))
