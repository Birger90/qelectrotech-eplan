# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Decode the QR codes and Code 128 bar codes the add-on prints, with code
that has nothing to do with the one that made them, and compare.

1. make_pdfs.py (the add-on's Python, PySide6): the labels of a real
   project as PDF, one per page, texts.json;
2. pdftoppm (Poppler) renders each page at --dpi;
3. other people's decoders read them: zxing-cpp (QR and Code 128) when it
   is installed, and OpenCV's cv2.QRCodeDetector (QR only: OpenCV's bar
   code reader knows EAN and UPC, not Code 128).

check_codes.py <folder of stage 1> [--dpi 600]
Exit code 0 when every label decodes to its own text.
Needs: pdftoppm, and Python with zxing-cpp and/or opencv. None is a
dependency of the add-on; this is a check for its developers. A code that
no installed decoder can read counts as a failure ("no decoder").
"""
import argparse
import glob
import json
import os
import subprocess
import sys
import tempfile

try:
    import cv2
except ImportError:
    cv2 = None
try:
    import zxingcpp
except ImportError:
    zxingcpp = None


def pages(pdf, dpi, folder):
    prefix = os.path.join(folder, os.path.splitext(os.path.basename(pdf))[0])
    subprocess.run(["pdftoppm", "-r", str(dpi), "-gray", "-png", pdf, prefix], check=True)
    return sorted(glob.glob(prefix + "-*.png"), key=lambda p: int(p.rsplit("-", 1)[1][:-4]))


def opencv_qr(img):
    text, _points, _ = cv2.QRCodeDetector().detectAndDecode(img)
    return text or None


def zxing(fmt):
    def read(img):
        found = zxingcpp.read_barcodes(img, formats=fmt)
        return found[0].text if found else None
    return read


def decoders(code):
    out = []
    if zxingcpp is not None:
        out.append(("zxing-cpp " + zxingcpp.__version__ if hasattr(zxingcpp, "__version__") else "zxing-cpp",
                    zxing(zxingcpp.BarcodeFormat.QRCode if code == "qr" else zxingcpp.BarcodeFormat.Code128)))
    if cv2 is not None and code == "qr":
        out.append(("opencv " + cv2.__version__, opencv_qr))
    return out


def _png(path):
    """Without OpenCV: the page as a numpy array through Pillow."""
    import numpy
    from PIL import Image
    return numpy.asarray(Image.open(path).convert("L"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--dpi", type=int, default=600)
    a = ap.parse_args()
    texts = json.load(open(os.path.join(a.folder, "texts.json"), encoding="utf-8"))
    report, bad = {}, 0
    with tempfile.TemporaryDirectory() as tmp:
        for code in ("qr", "code128"):
            files = pages(os.path.join(a.folder, code + ".pdf"), a.dpi, tmp)
            if len(files) != len(texts):
                print(f"{code}: {len(files)} pages for {len(texts)} texts")
                bad += 1
                continue
            readers = decoders(code)
            if not readers:
                report[code] = "no decoder installed"
                bad += 1
                continue
            imgs = [cv2.imread(p, cv2.IMREAD_GRAYSCALE) if cv2 is not None else _png(p) for p in files]
            for name, read in readers:
                ok, wrong, unread = 0, [], []
                for text, img in zip(texts, imgs):
                    got = read(img)
                    if got is None:
                        unread.append(text)
                    elif got != text:
                        wrong.append((text, got))
                    else:
                        ok += 1
                report[f"{code} / {name}"] = {"labels": len(texts), "decoded_equal": ok,
                                              "decoded_other": wrong, "not_read": unread}
                bad += len(wrong) + len(unread)
    print(json.dumps({"dpi": a.dpi, **report}, ensure_ascii=False, indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
