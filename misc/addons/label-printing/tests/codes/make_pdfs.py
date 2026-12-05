# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Stage 1 of check_codes.py (runs with the add-on's Python and PySide6):
labels of a real project as PDF, one label per page, with a QR code and
with a Code 128, plus the texts in texts.json.

make_pdfs.py <qelectrotech> <project.qet> <out folder>
make_pdfs.py --texts <texts.json> <out folder>   (no QElectroTech needed;
    industrial_texts.json: the labels of examples/industrial.qet)
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(HERE)))

from PySide6.QtGui import QGuiApplication  # noqa: E402

from labelprint import model, render  # noqa: E402
from labelprint.cli import QueryApi  # noqa: E402


def main(qet, project, out):
    app = QGuiApplication.instance() or QGuiApplication(["x"])  # noqa: F841
    os.makedirs(out, exist_ok=True)
    if qet == "--texts":
        with open(project, encoding="utf-8") as f:
            labels = [model.Label("device", t) for t in json.load(f)]
    else:
        labels = model.collect(QueryApi(project, qet))
    seen, unique = set(), []
    for lb in labels:
        if lb.text and lb.text not in seen:
            seen.add(lb.text)
            unique.append(lb)
    texts = [lb.text for lb in unique]
    for code in ("qr", "code128"):
        # one label per sheet: 50 x 20 mm, the code 14 mm (QR side or bar height)
        t = model.Template(name=code, width=50, height=20, code=code, code_size=14,
                           code_position="left", sheet_width=50, sheet_height=20,
                           margin_left=0, margin_top=0, gap_x=0, gap_y=0)
        render.write_pdf(os.path.join(out, code + ".pdf"), unique, t)
    with open(os.path.join(out, "texts.json"), "w", encoding="utf-8") as f:
        json.dump(texts, f, ensure_ascii=False, indent=0)
    print(len(texts), "labels")


if __name__ == "__main__":
    main(*sys.argv[1:4])
