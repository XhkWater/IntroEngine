# -*- coding: utf-8 -*-
"""Read a rendered tutorial PDF and write the chapter-start page map.

Usage: python docs/sync_tutorial_pages.py build/tutorial-draft.pdf
Then rebuild with docs/tutorial_build.py and convert again.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

from pypdf import PdfReader

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"


def norm(text: str) -> str:
    return re.sub(r"\s+", "", text or "")


def main() -> None:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    pdf = Path(sys.argv[1] if len(sys.argv) > 1 else BUILD / "tutorial-draft.pdf")
    titles = json.loads((BUILD / "tutorial-titles.json").read_text(encoding="utf-8"))
    reader = PdfReader(str(pdf))
    pages = [norm(page.extract_text() or "") for page in reader.pages]
    page_map: dict[str, int] = {}
    cursor = 1  # skip cover
    for title in titles:
        needle = norm(title)
        if title == "写在前面":
            cursor = 1
        elif title == titles[0] or "toc_index" not in locals():
            # Locate the contents page after the preface. The first "目录"
            # heading is the contents page, not a sentence inside the preface.
            toc_index = next((i for i in range(max(cursor, 1), len(pages))
                              if pages[i].find("目录") != -1 and ("写在前面......" in pages[i] or
                                                                  "第1章" in pages[i])), None)
            if toc_index is None:
                raise SystemExit("Could not locate the contents page")
            cursor = toc_index + 1
        hit = next((i for i in range(cursor, len(pages)) if needle in pages[i]), None)
        if hit is None:
            raise SystemExit(f"Heading not found after contents: {title}")
        page_map[title] = hit + 1
        cursor = hit + 1
    out = BUILD / "tutorial-pages.json"
    out.write_text(json.dumps(page_map, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"pages={len(pages)} -> {out}")
    for title in titles:
        print(f"{page_map[title]:>3}  {title}")


if __name__ == "__main__":
    main()
