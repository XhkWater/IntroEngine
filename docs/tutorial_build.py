# -*- coding: utf-8 -*-
"""Build the Chinese Intro Engine tutorial DOCX.

The prose lives in tutorial_content.py. Convert the generated DOCX to PDF with
LibreOffice (document_convert), then run sync_tutorial_pages.py and build once
more so the printed contents page agrees with the final PDF.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

from docx import Document
from docx.enum.table import WD_CELL_VERTICAL_ALIGNMENT, WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_LINE_SPACING, WD_TAB_ALIGNMENT, WD_TAB_LEADER
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.enum.section import WD_SECTION
from docx.shared import Cm, Pt, RGBColor
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
FIG = DOCS / "tutorial-figures"
BUILD = ROOT / "build"
OUT = BUILD / "tutorial-zh.docx"
PAGE_MAP = BUILD / "tutorial-pages.json"
CONTENT_W = 16.6

sys.path.insert(0, str(DOCS))
from tutorial_content import BLOCKS  # noqa: E402

NAVY = "112B49"
BLUE = "1E5B8E"
TEAL = "0C7C86"
TEXT = "182737"
MUTED = "5B6C7D"
FONT_CN = "Microsoft YaHei"
FONT_MONO = "Consolas"


def font_path(name: str) -> str:
    return str(Path("C:/Windows/Fonts") / name)


def make_cover() -> Path:
    target = FIG / "cover.png"
    w, h = 1680, 2376
    top = (7, 19, 32)
    bottom = (13, 33, 54)
    img = Image.new("RGB", (w, h), top)
    px = img.load()
    for y in range(h):
        t = y / (h - 1)
        r = int(top[0] * (1 - t) + bottom[0] * t)
        g = int(top[1] * (1 - t) + bottom[1] * t)
        b = int(top[2] * (1 - t) + bottom[2] * t)
        for x in range(w):
            px[x, y] = (r, g, b)

    # Soft glows and a restrained blueprint grid.
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((980, -260, 1960, 720), fill=(12, 74, 89))
    gd.ellipse((-520, 1420, 520, 2460), fill=(24, 49, 97))
    glow = glow.filter(ImageFilter.GaussianBlur(190))
    img = Image.blend(img, Image.blend(img, glow, 0.55), 0.47)

    draw = ImageDraw.Draw(img, "RGBA")
    for x in range(84, w, 72):
        draw.line((x, 690, x, 915), fill=(130, 200, 220, 16), width=1)
    for y in range(700, 916, 44):
        draw.line((84, y, w - 84, y), fill=(130, 200, 220, 16), width=1)

    draw.rectangle((112, 154, 198, 164), fill=(63, 211, 201, 255))
    f_small = ImageFont.truetype(font_path("msyh.ttc"), 31)
    f_title = ImageFont.truetype(font_path("msyhbd.ttc"), 70)
    f_cn = ImageFont.truetype(font_path("msyhbd.ttc"), 104)
    f_sub = ImageFont.truetype(font_path("msyh.ttc"), 34)
    f_pill = ImageFont.truetype(font_path("msyhbd.ttc"), 31)
    f_tiny = ImageFont.truetype(font_path("msyh.ttc"), 27)
    white = (241, 248, 253)
    soft = (172, 200, 222)

    draw.text((112, 193), "中文完整教程", font=f_small, fill=(111, 217, 208))
    draw.text((106, 274), "Intro Engine", font=f_title, fill=white)
    draw.text((100, 382), "从 Release 到可运行场景", font=f_cn, fill=white)
    draw.text((112, 532), "场景 · 灯光 · 材质 · 网格 · 脚本 · 运行调试 · 打包分发", font=f_sub, fill=soft)

    # Version pills.
    pill_y = 624
    for text, x in (("v0.1.0", 112), ("Windows 10 / 11 x64", 278)):
        tw = int(draw.textlength(text, font=f_pill))
        draw.rounded_rectangle((x, pill_y, x + tw + 52, pill_y + 62), 31,
                               fill=(20, 58, 83, 220), outline=(62, 132, 155, 180), width=2)
        draw.text((x + 26, pill_y + 10), text, font=f_pill, fill=(194, 230, 242))

    # Framed screenshot.
    shot = Image.open(FIG / "lighting.png").convert("RGB")
    sw = 1420
    sh = int(shot.height * sw / shot.width)
    shot = shot.resize((sw, sh), Image.Resampling.LANCZOS)
    mask = Image.new("L", (sw, sh), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, sw - 1, sh - 1), 34, fill=255)
    x0, y0 = 102, 796
    shadow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle((x0 + 8, y0 + 26, x0 + sw + 8, y0 + sh + 26), 38,
                                              fill=(0, 0, 0, 170))
    shadow = shadow.filter(ImageFilter.GaussianBlur(28))
    img = Image.alpha_composite(img.convert("RGBA"), shadow).convert("RGB")
    img.paste(shot, (x0, y0), mask)
    draw = ImageDraw.Draw(img, "RGBA")
    draw.rounded_rectangle((x0, y0, x0 + sw - 1, y0 + sh - 1), 34,
                           outline=(66, 139, 160, 210), width=3)
    draw.rounded_rectangle((x0 + 24, y0 + 24, x0 + 284, y0 + 79), 27,
                           fill=(8, 25, 40, 200), outline=(75, 177, 187, 170), width=2)
    draw.text((x0 + 46, y0 + 32), "v0.1.0 · 场景灯光预览", font=f_tiny, fill=(192, 235, 240))

    cap_y = y0 + sh + 34
    draw.text((x0 + 4, cap_y), "图为重新构建后的 v0.1.0 预览：点光源照亮正方体，阴影参与视口明暗。",
              font=f_tiny, fill=(135, 163, 185))
    draw.line((112, 2110, w - 112, 2110), fill=(91, 127, 150, 100), width=2)
    draw.text((112, 2150), "GitHub  ·  XhkWater / IntroEngine", font=f_sub, fill=(176, 201, 219))
    right = "中文版  ·  2026 年 12 月"
    tw = int(draw.textlength(right, font=f_sub))
    draw.text((w - 112 - tw, 2150), right, font=f_sub, fill=(176, 201, 219))
    draw.text((112, 2222), "从 GitHub Releases 下载开始，一步一步完成第一个可以运行的场景。", font=f_tiny,
              fill=(121, 151, 173))

    img.save(target, optimize=True)
    return target


def set_cell_shading(cell, fill: str):
    tcPr = cell._tc.get_or_add_tcPr()
    shd = tcPr.find(qn("w:shd"))
    if shd is None:
        shd = OxmlElement("w:shd")
        tcPr.append(shd)
    shd.set(qn("w:fill"), fill)
    shd.set(qn("w:val"), "clear")


def set_cell_margins(cell, top=70, start=100, bottom=70, end=100):
    tcPr = cell._tc.get_or_add_tcPr()
    tcMar = tcPr.find(qn("w:tcMar"))
    if tcMar is None:
        tcMar = OxmlElement("w:tcMar")
        tcPr.append(tcMar)
    for tag, value in (("top", top), ("start", start), ("bottom", bottom), ("end", end)):
        node = tcMar.find(qn("w:" + tag))
        if node is None:
            node = OxmlElement("w:" + tag)
            tcMar.append(node)
        node.set(qn("w:w"), str(value))
        node.set(qn("w:type"), "dxa")


def set_row_cant_split(row):
    trPr = row._tr.get_or_add_trPr()
    if trPr.find(qn("w:cantSplit")) is None:
        trPr.append(OxmlElement("w:cantSplit"))


def set_table_borders(table, color="C6D5E1", top=8, bottom=8, inside=4):
    tblPr = table._tbl.tblPr
    borders = tblPr.find(qn("w:tblBorders"))
    if borders is None:
        borders = OxmlElement("w:tblBorders")
        tblPr.append(borders)
    for edge in ("top", "left", "bottom", "right", "insideH", "insideV"):
        el = borders.find(qn("w:" + edge))
        if el is None:
            el = OxmlElement("w:" + edge)
            borders.append(el)
        if edge == "top":
            el.set(qn("w:val"), "single"); el.set(qn("w:sz"), str(top)); el.set(qn("w:color"), color)
        elif edge == "bottom":
            el.set(qn("w:val"), "single"); el.set(qn("w:sz"), str(bottom)); el.set(qn("w:color"), color)
        elif edge == "insideH":
            el.set(qn("w:val"), "single"); el.set(qn("w:sz"), str(inside)); el.set(qn("w:color"), color)
        else:
            el.set(qn("w:val"), "nil"); el.set(qn("w:sz"), "0"); el.set(qn("w:color"), "auto")


def set_table_width(table, width_cm):
    tblPr = table._tbl.tblPr
    tblW = tblPr.find(qn("w:tblW"))
    if tblW is None:
        tblW = OxmlElement("w:tblW")
        tblPr.append(tblW)
    tblW.set(qn("w:w"), str(int(width_cm / 2.54 * 1440)))
    tblW.set(qn("w:type"), "dxa")


def set_repeat_header(row):
    trPr = row._tr.get_or_add_trPr()
    if trPr.find(qn("w:tblHeader")) is None:
        trPr.append(OxmlElement("w:tblHeader"))


def set_keep_with_next(p, flag=True):
    p.paragraph_format.keep_with_next = flag


def set_run_font(run, name=FONT_CN, size=10.5, bold=None, color=None, italic=None):
    run.font.name = name
    rPr = run._element.get_or_add_rPr()
    rFonts = rPr.rFonts
    if rFonts is None:
        rFonts = OxmlElement("w:rFonts")
        rPr.insert(0, rFonts)
    rFonts.set(qn("w:ascii"), name)
    rFonts.set(qn("w:hAnsi"), name)
    rFonts.set(qn("w:eastAsia"), FONT_CN if name == FONT_MONO else name)
    run.font.size = Pt(size)
    if bold is not None:
        run.bold = bold
    if italic is not None:
        run.italic = italic
    if color:
        run.font.color.rgb = RGBColor.from_string(color)


def shade_run(run, fill: str):
    rPr = run._element.get_or_add_rPr()
    shd = rPr.find(qn("w:shd"))
    if shd is None:
        shd = OxmlElement("w:shd")
        rPr.append(shd)
    shd.set(qn("w:fill"), fill)
    shd.set(qn("w:val"), "clear")


def add_hyperlink(paragraph, text, url, size=10.5):
    part = paragraph.part
    from docx.opc.constants import RELATIONSHIP_TYPE as RT
    r_id = part.relate_to(url, RT.HYPERLINK, is_external=True)
    hyper = OxmlElement("w:hyperlink")
    hyper.set(qn("r:id"), r_id)
    new_run = OxmlElement("w:r")
    rPr = OxmlElement("w:rPr")
    rFonts = OxmlElement("w:rFonts")
    for key in ("ascii", "hAnsi", "eastAsia", "cs"):
        rFonts.set(qn("w:" + key), FONT_CN)
    rPr.append(rFonts)
    color = OxmlElement("w:color"); color.set(qn("w:val"), "0B5D91"); rPr.append(color)
    sz = OxmlElement("w:sz"); sz.set(qn("w:val"), str(int(size * 2))); rPr.append(sz)
    u = OxmlElement("w:u"); u.set(qn("w:val"), "single"); rPr.append(u)
    new_run.append(rPr)
    t = OxmlElement("w:t"); t.text = text; new_run.append(t)
    hyper.append(new_run)
    paragraph._p.append(hyper)


INLINE_RE = re.compile(r"(\[[^\]]+\]\([^)]+\)|`[^`]+`|\*\*[^*]+\*\*)")


def add_inline(paragraph, text, size=10.5, color=TEXT, bold_all=False):
    pos = 0
    for m in INLINE_RE.finditer(text):
        if m.start() > pos:
            r = paragraph.add_run(text[pos:m.start()])
            set_run_font(r, size=size, color=color, bold=True if bold_all else None)
        token = m.group(0)
        if token.startswith("`"):
            r = paragraph.add_run(token[1:-1])
            set_run_font(r, name=FONT_MONO, size=size - 1.1, color="19426B")
            shade_run(r, "EDF3F9")
        elif token.startswith("**"):
            r = paragraph.add_run(token[2:-2])
            set_run_font(r, size=size, color=color, bold=True)
        else:
            lm = re.match(r"\[([^\]]+)\]\(([^)]+)\)", token)
            add_hyperlink(paragraph, lm.group(1), lm.group(2), size=size)
        pos = m.end()
    if pos < len(text):
        r = paragraph.add_run(text[pos:])
        set_run_font(r, size=size, color=color, bold=True if bold_all else None)


def add_body(doc, text, size=10.5, after=5, before=0, indent=0, first=-0, color=TEXT, keep=False, align=None):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.space_before = Pt(before)
    pf.space_after = Pt(after)
    pf.line_spacing = 1.29
    if indent:
        pf.left_indent = Cm(indent)
    if first:
        pf.first_line_indent = Cm(first)
    if keep:
        pf.keep_with_next = True
    if align is not None:
        p.alignment = align
    add_inline(p, text, size=size, color=color)
    return p


def add_bullets(doc, items, numbered=False, size=10.3, after=2.5):
    for i, text in enumerate(items, 1):
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.left_indent = Cm(0.6)
        pf.first_line_indent = Cm(-0.42)
        pf.space_before = Pt(0)
        pf.space_after = Pt(after)
        pf.line_spacing = 1.27
        prefix = f"{i}.  " if numbered else "•  "
        r = p.add_run(prefix)
        set_run_font(r, size=size, color=TEAL if not numbered else BLUE, bold=True)
        add_inline(p, text, size=size)


def bottom_border(p, color="A9C4DA", sz=10, space=4):
    pPr = p._p.get_or_add_pPr()
    pBdr = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), str(sz))
    bottom.set(qn("w:space"), str(space))
    bottom.set(qn("w:color"), color)
    pBdr.append(bottom)
    pPr.append(pBdr)


def add_front_title(doc, text, subtitle=None, new_page=True):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.page_break_before = new_page
    pf.space_before = Pt(10)
    pf.space_after = Pt(4)
    pf.keep_with_next = True
    r = p.add_run(text)
    set_run_font(r, size=25, bold=True, color=NAVY)
    bottom_border(p, "2E8A94", 14, 7)
    if subtitle:
        sp = doc.add_paragraph()
        sp.paragraph_format.space_after = Pt(12)
        sp.paragraph_format.keep_with_next = True
        sr = sp.add_run(subtitle)
        set_run_font(sr, size=11, color=TEAL, bold=True)


def add_h1(doc, text, new_page=True):
    p = doc.add_paragraph(style="Heading 1")
    pf = p.paragraph_format
    pf.page_break_before = new_page
    pf.space_before = Pt(0)
    pf.space_after = Pt(14)
    pf.keep_with_next = True
    r = p.add_run(text)
    set_run_font(r, name=FONT_CN, size=22, bold=True, color=NAVY)
    bottom_border(p, "2E8A94", 14, 7)
    return p


def add_h2(doc, text):
    p = doc.add_paragraph(style="Heading 2")
    pf = p.paragraph_format
    pf.space_before = Pt(11)
    pf.space_after = Pt(4)
    pf.keep_with_next = True
    r = p.add_run(text)
    set_run_font(r, name=FONT_CN, size=14, bold=True, color=BLUE)


def add_h3(doc, text):
    p = doc.add_paragraph(style="Heading 3")
    pf = p.paragraph_format
    pf.space_before = Pt(8)
    pf.space_after = Pt(3)
    pf.keep_with_next = True
    r = p.add_run(text)
    set_run_font(r, name=FONT_CN, size=11.2, bold=True, color=TEAL)


def add_figure(doc, filename, caption, width_cm=15.8):
    path = FIG / filename
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    pf = p.paragraph_format
    pf.space_before = Pt(5)
    pf.space_after = Pt(2)
    pf.keep_with_next = True
    run = p.add_run()
    run.add_picture(str(path), width=Cm(width_cm))
    cp = doc.add_paragraph()
    cp.alignment = WD_ALIGN_PARAGRAPH.CENTER
    cpf = cp.paragraph_format
    cpf.space_before = Pt(0)
    cpf.space_after = Pt(9)
    cpf.line_spacing = 1.15
    cr = cp.add_run(caption)
    set_run_font(cr, size=8.6, color=MUTED)


def add_code(doc, label, code):
    table = doc.add_table(rows=1, cols=1)
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    set_table_width(table, 16.4)
    table.columns[0].width = Cm(16.4)
    row = table.rows[0]
    set_row_cant_split(row)
    cell = row.cells[0]
    cell.width = Cm(16.4)
    set_cell_shading(cell, "0D1B2B")
    set_cell_margins(cell, 110, 150, 120, 130)
    tblPr = table._tbl.tblPr
    borders = OxmlElement("w:tblBorders")
    for edge in ("top", "bottom", "insideH", "insideV"):
        el = OxmlElement("w:" + edge); el.set(qn("w:val"), "nil"); borders.append(el)
    left = OxmlElement("w:left"); left.set(qn("w:val"), "single"); left.set(qn("w:sz"), "28")
    left.set(qn("w:space"), "0"); left.set(qn("w:color"), "37B8B4"); borders.append(left)
    right = OxmlElement("w:right"); right.set(qn("w:val"), "nil"); borders.append(right)
    borders_el = tblPr.find(qn("w:tblBorders"))
    if borders_el is not None:
        tblPr.remove(borders_el)
    tblPr.append(borders)

    first = cell.paragraphs[0]
    first.paragraph_format.space_before = Pt(0)
    first.paragraph_format.space_after = Pt(5)
    first.paragraph_format.line_spacing = 1.0
    lr = first.add_run(label)
    set_run_font(lr, name=FONT_MONO, size=7.8, color="80C9F5", bold=True)
    p = cell.add_paragraph()
    pf = p.paragraph_format
    pf.space_before = Pt(0)
    pf.space_after = Pt(0)
    pf.line_spacing_rule = WD_LINE_SPACING.EXACTLY
    pf.line_spacing = Pt(11.2)
    lines = code.rstrip("\n").split("\n")
    for i, line in enumerate(lines):
        r = p.add_run(line)
        set_run_font(r, name=FONT_MONO, size=8.5, color="DCE8F2")
        if i + 1 < len(lines):
            r.add_break()
    spacer = doc.add_paragraph()
    spacer.paragraph_format.space_before = Pt(0)
    spacer.paragraph_format.space_after = Pt(3)


NOTE_STYLE = {
    "提示": ("EEF6FC", "19618F", "提示"),
    "注意": ("FFF5E5", "9C5A06", "注意"),
    "核对": ("ECF7F0", "1B7049", "核对"),
    "小结": ("EEF1F8", "344D88", "本章小结"),
}


def add_note(doc, kind, items):
    fill, accent, label = NOTE_STYLE[kind]
    table = doc.add_table(rows=1, cols=1)
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    set_table_width(table, 16.4)
    table.columns[0].width = Cm(16.4)
    row = table.rows[0]
    set_row_cant_split(row)
    cell = row.cells[0]
    cell.width = Cm(16.4)
    set_cell_shading(cell, fill)
    set_cell_margins(cell, 100, 160, 100, 150)
    tblPr = table._tbl.tblPr
    old = tblPr.find(qn("w:tblBorders"))
    if old is not None:
        tblPr.remove(old)
    borders = OxmlElement("w:tblBorders")
    for edge in ("top", "bottom", "right", "insideH", "insideV"):
        el = OxmlElement("w:" + edge); el.set(qn("w:val"), "nil"); borders.append(el)
    left = OxmlElement("w:left"); left.set(qn("w:val"), "single"); left.set(qn("w:sz"), "28")
    left.set(qn("w:space"), "0"); left.set(qn("w:color"), accent); borders.append(left)
    tblPr.append(borders)

    p = cell.paragraphs[0]
    pf = p.paragraph_format
    pf.space_before = Pt(0); pf.space_after = Pt(0); pf.line_spacing = 1.27
    lr = p.add_run(label + ("　" if kind != "核对" else ""))
    set_run_font(lr, size=9.7, color=accent, bold=True)
    if items and kind != "核对":
        add_inline(p, items[0], size=9.6, color="203340")
    check_items = items if kind == "核对" else items[1:]
    for item in check_items:
        q = cell.add_paragraph()
        qpf = q.paragraph_format
        qpf.left_indent = Cm(0.35)
        qpf.first_line_indent = Cm(-0.35 if kind != "核对" else 0)
        qpf.space_before = Pt(2 if kind != "核对" else 3)
        qpf.space_after = Pt(0)
        qpf.line_spacing = 1.26
        if kind != "核对":
            br = q.add_run("•  ")
            set_run_font(br, size=9.3, color=accent, bold=True)
        add_inline(q, item, size=9.5, color="203340")
    spacer = doc.add_paragraph()
    spacer.paragraph_format.space_before = Pt(0)
    spacer.paragraph_format.space_after = Pt(4)


def add_table(doc, headers, rows, widths, font_size=8.9):
    table = doc.add_table(rows=1, cols=len(headers))
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    total = sum(widths)
    set_table_width(table, total)
    for i, w in enumerate(widths):
        table.columns[i].width = Cm(w)
    set_table_borders(table)
    header = table.rows[0]
    set_row_cant_split(header)
    set_repeat_header(header)
    for i, text in enumerate(headers):
        cell = header.cells[i]
        cell.width = Cm(widths[i])
        cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
        set_cell_shading(cell, "173B5E")
        set_cell_margins(cell, 70, 85, 70, 85)
        p = cell.paragraphs[0]
        p.paragraph_format.space_before = Pt(0)
        p.paragraph_format.space_after = Pt(0)
        p.paragraph_format.line_spacing = 1.16
        r = p.add_run(text)
        set_run_font(r, size=font_size + 0.1, bold=True, color="FFFFFF")
    for ridx, rowdata in enumerate(rows):
        row = table.add_row()
        set_row_cant_split(row)
        for i, text in enumerate(rowdata):
            cell = row.cells[i]
            cell.width = Cm(widths[i])
            cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
            if ridx % 2 == 1:
                set_cell_shading(cell, "F4F8FB")
            set_cell_margins(cell, 58, 85, 58, 85)
            p = cell.paragraphs[0]
            pf = p.paragraph_format
            pf.space_before = Pt(0); pf.space_after = Pt(0); pf.line_spacing = 1.17
            add_inline(p, str(text), size=font_size, color=TEXT)
    spacer = doc.add_paragraph()
    spacer.paragraph_format.space_before = Pt(0)
    spacer.paragraph_format.space_after = Pt(4)


def add_field(paragraph, instruction, size=8.3, color=MUTED):
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), instruction)
    r = OxmlElement("w:r")
    rPr = OxmlElement("w:rPr")
    rFonts = OxmlElement("w:rFonts")
    for key in ("ascii", "hAnsi", "eastAsia", "cs"):
        rFonts.set(qn("w:" + key), FONT_CN)
    rPr.append(rFonts)
    col = OxmlElement("w:color"); col.set(qn("w:val"), color); rPr.append(col)
    sz = OxmlElement("w:sz"); sz.set(qn("w:val"), str(int(size * 2))); rPr.append(sz)
    r.append(rPr)
    t = OxmlElement("w:t"); t.text = "1"; r.append(t)
    fld.append(r)
    paragraph._p.append(fld)


def add_toc(doc, page_map):
    add_front_title(doc, "目录", "把每一章当作一个可独立完成的练习，也可以按顺序一次走完。")
    titles = []
    for block in BLOCKS:
        if block[0] in ("front_title", "h1"):
            titles.append(block[1])
    for idx, title in enumerate(titles):
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.space_before = Pt(5 if not title.startswith("第") else 8)
        pf.space_after = Pt(0)
        pf.line_spacing = 1.18
        pf.tab_stops.add_tab_stop(Cm(CONTENT_W), WD_TAB_ALIGNMENT.RIGHT, WD_TAB_LEADER.DOTS)
        is_chapter = title.startswith("第") or title.startswith("附录")
        r = p.add_run(title)
        set_run_font(r, size=10.7 if is_chapter else 10.3, bold=is_chapter, color=NAVY if is_chapter else MUTED)
        r2 = p.add_run("\t" + str(page_map.get(title, "—")))
        set_run_font(r2, size=10.3 if is_chapter else 10.0, bold=is_chapter, color=NAVY if is_chapter else MUTED)
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(18)
    p.paragraph_format.line_spacing = 1.3
    add_inline(p, "阅读建议：先按第 2～7 章做出一个有光、有材质、可运行的项目；再进入第 8～10 章的网格、脚本和调试；第 12～13 章用于自动化验证与从源码构建；第 14 章可在遇到问题时按现象直接查阅。",
               size=9.4, color=MUTED)


def setup_styles(doc):
    normal = doc.styles["Normal"]
    normal.font.name = FONT_CN
    normal.font.size = Pt(10.5)
    normal.font.color.rgb = RGBColor.from_string(TEXT)
    normal._element.get_or_add_rPr().rFonts.set(qn("w:eastAsia"), FONT_CN)
    normal.paragraph_format.line_spacing = 1.29
    normal.paragraph_format.space_after = Pt(4)
    for name in ("Heading 1", "Heading 2", "Heading 3"):
        st = doc.styles[name]
        st.font.name = FONT_CN
        st._element.get_or_add_rPr().rFonts.set(qn("w:eastAsia"), FONT_CN)
        st.font.color.rgb = RGBColor.from_string(NAVY)
    # No built-in numbering or blue color; headings are rendered explicitly.
    for name in ("Heading 1", "Heading 2", "Heading 3"):
        st = doc.styles[name]
        st.font.bold = True
        st.font.italic = False


def add_header_footer(section):
    section.header.is_linked_to_previous = False
    section.footer.is_linked_to_previous = False
    hp = section.header.paragraphs[0]
    hp.paragraph_format.tab_stops.add_tab_stop(Cm(CONTENT_W), WD_TAB_ALIGNMENT.RIGHT)
    hp.paragraph_format.space_after = Pt(0)
    r = hp.add_run("Intro Engine 中文完整教程")
    set_run_font(r, size=8.1, color=MUTED)
    r = hp.add_run("\tv0.1.0 · 从 Release 下载到运行")
    set_run_font(r, size=8.1, color=MUTED)
    bottom_border(hp, "BBCEDD", 5, 3)
    fp = section.footer.paragraphs[0]
    fp.paragraph_format.tab_stops.add_tab_stop(Cm(CONTENT_W), WD_TAB_ALIGNMENT.RIGHT)
    fp.paragraph_format.space_before = Pt(0)
    r = fp.add_run("场景 · 材质 · 网格 · C++ 脚本 · 调试")
    set_run_font(r, size=8.1, color="738495")
    r = fp.add_run("\t第 ")
    set_run_font(r, size=8.3, color="738495")
    add_field(fp, "PAGE")
    r = fp.add_run(" 页 / 共 ")
    set_run_font(r, size=8.3, color="738495")
    add_field(fp, "NUMPAGES")
    r = fp.add_run(" 页")
    set_run_font(r, size=8.3, color="738495")


def build(page_map):
    doc = Document()
    setup_styles(doc)
    props = doc.core_properties
    props.title = "Intro Engine 中文完整教程（v0.1.0）"
    props.subject = "从 GitHub Release 下载到场景、材质、C++ 脚本与运行调试"
    props.author = "XhkWater"
    props.keywords = "Intro Engine, Vulkan, 中文教程, v0.1.0, C++"
    props.comments = "与 Intro Engine v0.1.0 对应；仅中文。"
    sec = doc.sections[0]
    sec.page_width = Cm(21.0); sec.page_height = Cm(29.7)
    sec.left_margin = Cm(0); sec.right_margin = Cm(0)
    sec.top_margin = Cm(0); sec.bottom_margin = Cm(0)
    sec.header_distance = Cm(0); sec.footer_distance = Cm(0)
    cover = make_cover()
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(0)
    p.paragraph_format.line_spacing = 1.0
    p.add_run().add_picture(str(cover), width=Cm(21.0), height=Cm(29.7))

    sec2 = doc.add_section(WD_SECTION.NEW_PAGE)
    sec2.page_width = Cm(21.0); sec2.page_height = Cm(29.7)
    sec2.left_margin = Cm(2.2); sec2.right_margin = Cm(2.2)
    sec2.top_margin = Cm(2.0); sec2.bottom_margin = Cm(1.75)
    sec2.header_distance = Cm(0.85); sec2.footer_distance = Cm(0.8)
    add_header_footer(sec2)

    first_block = True
    for block in BLOCKS:
        kind = block[0]
        if kind == "front_title":
            add_front_title(doc, block[1], block[2] if len(block) > 2 else None, new_page=not first_block)
        elif kind == "h1":
            add_h1(doc, block[1], new_page=not first_block)
        elif kind == "h2":
            add_h2(doc, block[1])
        elif kind == "h3":
            add_h3(doc, block[1])
        elif kind == "p":
            add_body(doc, block[1])
        elif kind == "lead":
            add_body(doc, block[1], size=10.8, after=7, color="29465C")
        elif kind == "bullets":
            add_bullets(doc, block[1])
        elif kind == "steps":
            add_bullets(doc, block[1], numbered=True)
        elif kind == "code":
            add_code(doc, block[1], block[2])
        elif kind == "figure":
            add_figure(doc, block[1], block[2], block[3] if len(block) > 3 else 15.8)
        elif kind == "note":
            add_note(doc, block[1], block[2])
        elif kind == "table":
            add_table(doc, block[1], block[2], block[3], block[4] if len(block) > 4 else 8.9)
        elif kind == "toc":
            add_toc(doc, page_map)
        else:
            raise ValueError(f"Unknown block: {kind}")
        first_block = False
    OUT.parent.mkdir(parents=True, exist_ok=True)
    doc.save(OUT)
    titles = [b[1] for b in BLOCKS if b[0] in ("front_title", "h1")]
    (BUILD / "tutorial-titles.json").write_text(json.dumps(titles, ensure_ascii=False, indent=2), encoding="utf-8")
    print(OUT)
    print(f"titles={len(titles)} page_map_entries={len(page_map)}")


def main():
    page_map = {}
    if PAGE_MAP.exists():
        page_map = json.loads(PAGE_MAP.read_text(encoding="utf-8"))
    build(page_map)


if __name__ == "__main__":
    main()
