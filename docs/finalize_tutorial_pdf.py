# -*- coding: utf-8 -*-
"""Replace the rendered cover page with a full-bleed A4 cover and add bookmarks.

Usage: python docs/finalize_tutorial_pdf.py build/rendered.pdf tutorial.pdf
"""
from __future__ import annotations

import io
import json
import sys
from pathlib import Path

from PIL import Image
from pypdf import PdfReader, PdfWriter, Transformation
from pypdf.generic import RectangleObject

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
COVER = ROOT / "docs" / "tutorial-figures" / "cover.png"
PAGE_MAP = BUILD / "tutorial-pages.json"


def main() -> None:
    source = Path(sys.argv[1] if len(sys.argv) > 1 else BUILD / "rendered.pdf")
    target = Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "tutorial.pdf")
    base = PdfReader(str(source))
    writer = PdfWriter()
    page_size = base.pages[1].mediabox
    width = float(page_size.width)
    height = float(page_size.height)

    cover_img = Image.open(COVER).convert("RGB")
    buf = io.BytesIO()
    # Store the cover image in a one-page PDF without resampling it.
    cover_img.save(buf, "PDF", resolution=72.0)
    buf.seek(0)
    cp = PdfReader(buf).pages[0]
    cp.add_transformation(Transformation().scale(width / float(cp.mediabox.width),
                                                 height / float(cp.mediabox.height)))
    a4 = RectangleObject([0, 0, width, height])
    cp.mediabox = a4
    cp.cropbox = a4
    cp.trimbox = a4
    cp.bleedbox = a4
    cp.artbox = a4
    writer.add_page(cp)
    for i in range(1, len(base.pages)):
        writer.add_page(base.pages[i])
    # Keep a clean, predictable bookmark for every chapter.
    page_map = json.loads(PAGE_MAP.read_text(encoding="utf-8"))
    for title, page_number in page_map.items():
        writer.add_outline_item(title, page_number - 1)

    writer.add_metadata({
        "/Title": "Intro Engine 中文完整教程（v0.1.0）",
        "/Author": "XhkWater",
        "/Subject": "从 GitHub Release 下载到场景、材质、C++ 脚本与运行调试",
        "/Keywords": "Intro Engine, Vulkan, 中文教程, v0.1.0, C++, Release",
        "/Creator": "Intro Engine tutorial build",
        "/Producer": "python-docx + LibreOffice + pypdf",
    })
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("wb") as fh:
        writer.write(fh)
    print(f"{target} pages={len(writer.pages)} bytes={target.stat().st_size}")


if __name__ == "__main__":
    main()
