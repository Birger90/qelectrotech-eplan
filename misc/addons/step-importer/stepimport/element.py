# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""The 2D view as a QElectroTech element, the one the cabinet layout uses.

QElectroTech's cabinet layout takes the view of a part from an element of
the user or company collection whose file name contains "Aufbau" and whose
"manufacturer_reference" is the order number (PanelImport::
collectionDeviceView()); width_mm and height_mm give its size. This writes
exactly such an element, 2.5 element units per millimetre.
"""
import os
import uuid
from xml.sax.saxutils import escape

STYLE = "line-style:normal;line-weight:normal;filling:none;color:black"
# element units per millimetre of a layout view (not a "Schrankplan" page
# copy): PanelImport::collectionDeviceView() divides by 2.5
UNITS_PER_MM = 2.5


def safe_name(text):
    keep = "".join(c if c.isalnum() or c in "-_.+ " else "_" for c in text).strip()
    return keep or "part"


def write_layout_element(folder, manufacturer, order, loops, title=None, extra_infos=None, patterns=""):
    """Write <folder>/<order> Aufbau.elmt; returns its path.

    @p extra_infos: further element informations in mm (depth_mm,
    snap_height_mm, middle_offset_mm), as PanelLayout reads them;
    @p patterns: a <drillingpatterns> block (mounting.patterns_xml)."""
    os.makedirs(folder, exist_ok=True)
    k = UNITS_PER_MM
    xs = [p[0] * k for lp in loops for p in lp]
    ys = [-p[1] * k for lp in loops for p in lp]   # QElectroTech: y downwards
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    w, h = (x1 - x0) / k, (y1 - y0) / k             # mm
    lines = []
    for lp in loops:
        pts = [(p[0] * k, -p[1] * k) for p in lp]
        for (ax, ay), (bx, by) in zip(pts, pts[1:] + pts[:1]):
            lines.append(f'        <line x1="{ax:.3f}" y1="{ay:.3f}" x2="{bx:.3f}" y2="{by:.3f}" end1="none" end2="none" '
                         f'length1="1.5" length2="1.5" style="{STYLE}" antialias="false"/>')
    name = title or f"{order} Aufbau"
    infos = [("manufacturer", manufacturer), ("manufacturer_reference", order),
             ("width_mm", f"{w:.1f}".replace(".", ",")), ("height_mm", f"{h:.1f}".replace(".", ",")),
             ("description", f"Layout view of {manufacturer} {order}, projected from its STEP model")]
    for key, value in (extra_infos or {}).items():
        infos.append((key, f"{value:g}".replace(".", ",")))
    info_xml = "\n".join(f'        <elementInformation show="1" name="{k}">{escape(v)}</elementInformation>'
                         for k, v in infos if v)
    xml = f"""<definition version="0.100.0" type="element" link_type="simple" width="{int(x1 - x0) + 10}" height="{int(y1 - y0) + 10}" hotspot_x="{int(-x0) + 5}" hotspot_y="{int(-y0) + 5}">
    <uuid uuid="{{{uuid.uuid4()}}}"/>
    <names>
        <name lang="en">{escape(name)}</name>
        <name lang="de">{escape(name)}</name>
    </names>
    <elementInformations>
{info_xml}
    </elementInformations>
{patterns}    <informations>{escape(f"Made by the STEP import add-on from {manufacturer} {order}.")}</informations>
    <description>
{chr(10).join(lines)}
    </description>
</definition>
"""
    path = os.path.join(folder, safe_name(f"{order} Aufbau") + ".elmt")
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(xml)
    os.replace(tmp, path)
    # a category for the folder, as the collection expects
    qet_dir = os.path.join(folder, "qet_directory")
    if not os.path.exists(qet_dir):
        with open(qet_dir, "w", encoding="utf-8") as f:
            f.write('<qet-directory>\n    <names>\n        <name lang="en">3D import</name>\n'
                    '        <name lang="de">3D-Import</name>\n    </names>\n</qet-directory>\n')
    return path
