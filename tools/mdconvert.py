"""
mdconvert.py — small, dependency-light Markdown -> DOCX (python-docx) and
Markdown -> PDF (reportlab) converter for the project's documents.

Supported Markdown subset: #/##/### headings, paragraphs, **bold**, *italic*,
`code`, bullet lists (*, -), numbered lists, pipe tables, fenced code blocks,
block quotes (>), images ![alt](path), and ```mermaid blocks (replaced by a
pre-rendered PNG when a mapping is supplied, otherwise shown as code).
"""
from __future__ import annotations

import re
from pathlib import Path

# ---------------------------------------------------------------- parsing
INLINE = re.compile(r"(\*\*[^*]+\*\*|`[^`]+`|\*[^*\s][^*]*\*|\[[^\]]+\]\([^)]+\))")


def parse(md: str):
    """Yield blocks: (kind, payload)."""
    lines = md.splitlines()
    i = 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("```"):
            lang = ln[3:].strip()
            j = i + 1
            buf = []
            while j < len(lines) and not lines[j].startswith("```"):
                buf.append(lines[j]); j += 1
            yield ("code", (lang, "\n".join(buf)))
            i = j + 1
            continue
        m = re.match(r"^(#{1,4})\s+(.*)", ln)
        if m:
            yield ("h", (len(m.group(1)), m.group(2).strip())); i += 1; continue
        if ln.strip().startswith("|") and i + 1 < len(lines) and re.match(r"^\s*\|?\s*:?-{2,}", lines[i + 1]):
            rows = []
            while i < len(lines) and lines[i].strip().startswith("|"):
                if not re.match(r"^\s*\|?\s*:?-{2,}", lines[i]):
                    cells = [c.strip() for c in lines[i].strip().strip("|").split("|")]
                    rows.append(cells)
                i += 1
            yield ("table", rows); continue
        m = re.match(r"^!\[([^\]]*)\]\(([^)]+)\)", ln.strip())
        if m:
            yield ("img", (m.group(1), m.group(2))); i += 1; continue
        if re.match(r"^\s*[*-]\s+", ln):
            items = []
            while i < len(lines) and (re.match(r"^\s*[*-]\s+", lines[i]) or (lines[i].startswith("  ") and lines[i].strip() and items)):
                if re.match(r"^\s*[*-]\s+", lines[i]):
                    items.append(re.sub(r"^\s*[*-]\s+", "", lines[i]))
                else:
                    items[-1] += " " + lines[i].strip()
                i += 1
            yield ("ul", items); continue
        if re.match(r"^\s*\d+[.)]\s+", ln):
            items = []
            while i < len(lines) and (re.match(r"^\s*\d+[.)]\s+", lines[i]) or (lines[i].startswith("   ") and lines[i].strip() and items)):
                if re.match(r"^\s*\d+[.)]\s+", lines[i]):
                    items.append(re.sub(r"^\s*\d+[.)]\s+", "", lines[i]))
                else:
                    items[-1] += " " + lines[i].strip()
                i += 1
            yield ("ol", items); continue
        if ln.startswith(">"):
            buf = []
            while i < len(lines) and lines[i].startswith(">"):
                buf.append(lines[i].lstrip("> ").rstrip()); i += 1
            yield ("quote", " ".join(buf)); continue
        if ln.strip() == "" or ln.strip() in ("---", "***"):
            if ln.strip() in ("---", "***"):
                yield ("hr", None)
            i += 1; continue
        buf = [ln.strip()]
        i += 1
        while i < len(lines) and lines[i].strip() and not re.match(r"^(#{1,4}\s|```|\s*[*-]\s+|\s*\d+[.)]\s+|>|!\[|\s*\|)", lines[i]):
            buf.append(lines[i].strip()); i += 1
        yield ("p", " ".join(buf))


def runs(text: str):
    """Split inline markdown into (text, bold, italic, code) runs."""
    out = []
    for part in INLINE.split(text):
        if not part:
            continue
        if part.startswith("**") and part.endswith("**"):
            out.append((part[2:-2], True, False, False))
        elif part.startswith("`") and part.endswith("`"):
            out.append((part[1:-1], False, False, True))
        elif part.startswith("[") and "](" in part:
            t, u = re.match(r"\[([^\]]+)\]\(([^)]+)\)", part).groups()
            out.append((f"{t} ({u})", False, False, False))
        elif part.startswith("*") and part.endswith("*") and len(part) > 2:
            out.append((part[1:-1], False, True, False))
        else:
            out.append((part, False, False, False))
    return out


# ---------------------------------------------------------------- DOCX
def to_docx(md: str, out: Path, base: Path, mermaid_png: dict | None = None, title: str | None = None):
    from docx import Document
    from docx.enum.text import WD_ALIGN_PARAGRAPH
    from docx.shared import Inches, Pt, RGBColor
    doc = Document()
    st = doc.styles["Normal"]; st.font.name = "Calibri"; st.font.size = Pt(10.5)
    for s in doc.sections:
        s.left_margin = s.right_margin = Inches(0.9); s.top_margin = s.bottom_margin = Inches(0.8)
    if title:
        doc.core_properties.title = title
    mer = list((mermaid_png or {}).get("_order", []))

    def add_runs(par, text):
        for t, b, it, code in runs(text):
            r = par.add_run(t)
            r.bold, r.italic = b, it
            if code:
                r.font.name = "Consolas"; r.font.size = Pt(9); r.font.color.rgb = RGBColor(0x8B, 0x1A, 0x1A)

    for kind, pl in parse(md):
        if kind == "h":
            lvl, t = pl
            h = doc.add_heading(level=min(lvl, 3) if lvl > 1 else 0 if title is None and lvl == 1 else 1)
            add_runs(h, t)
        elif kind == "p":
            add_runs(doc.add_paragraph(), pl)
        elif kind == "quote":
            p = doc.add_paragraph(style="Intense Quote"); add_runs(p, pl)
        elif kind in ("ul", "ol"):
            for it in pl:
                add_runs(doc.add_paragraph(style="List Bullet" if kind == "ul" else "List Number"), it)
        elif kind == "table":
            rows = pl
            ncol = max(len(r) for r in rows)
            t = doc.add_table(rows=len(rows), cols=ncol)
            t.style = "Light Grid Accent 1"
            for r_i, r in enumerate(rows):
                for c_i in range(ncol):
                    cell = t.cell(r_i, c_i)
                    cell.text = ""
                    add_runs(cell.paragraphs[0], r[c_i] if c_i < len(r) else "")
                    for par in cell.paragraphs:
                        for run in par.runs:
                            run.font.size = Pt(8.5)
                            if r_i == 0:
                                run.bold = True
            doc.add_paragraph()
        elif kind == "img":
            alt, p = pl
            f = (base / p).resolve()
            if f.exists():
                doc.add_picture(str(f), width=Inches(6.3))
                cap = doc.add_paragraph(alt); cap.alignment = WD_ALIGN_PARAGRAPH.CENTER
                for r in cap.runs:
                    r.italic = True; r.font.size = Pt(9)
            else:
                doc.add_paragraph(f"[missing figure: {p}]")
        elif kind == "code":
            lang, code = pl
            if lang == "mermaid" and mer:
                f = mer.pop(0)
                if f and Path(f).exists():
                    doc.add_picture(str(f), width=Inches(6.0)); continue
            p = doc.add_paragraph()
            r = p.add_run(code); r.font.name = "Consolas"; r.font.size = Pt(8)
        elif kind == "hr":
            doc.add_paragraph("_" * 40)
    doc.save(str(out))


# ---------------------------------------------------------------- PDF
def _esc(t: str) -> str:
    return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def _rl_inline(text: str) -> str:
    out = []
    for t, b, it, code in runs(text):
        s = _esc(t)
        if code:
            s = f'<font face="Courier" color="#8B1A1A">{s}</font>'
        if b:
            s = f"<b>{s}</b>"
        if it:
            s = f"<i>{s}</i>"
        out.append(s)
    return "".join(out)


def to_pdf(md: str, out: Path, base: Path, mermaid_png: dict | None = None, title: str | None = None):
    from reportlab.lib import colors
    from reportlab.lib.pagesizes import A4
    from reportlab.lib.styles import ParagraphStyle, getSampleStyleSheet
    from reportlab.lib.units import cm
    from reportlab.platypus import (Image, ListFlowable, ListItem, Paragraph, Preformatted, SimpleDocTemplate,
                                    Spacer, Table, TableStyle)
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    font, bold = "Helvetica", "Helvetica-Bold"
    for cand in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",):
        if Path(cand).exists():
            pdfmetrics.registerFont(TTFont("DejaVu", cand))
            bcand = cand.replace("DejaVuSans.ttf", "DejaVuSans-Bold.ttf")
            if Path(bcand).exists():
                pdfmetrics.registerFont(TTFont("DejaVu-Bold", bcand))
                from reportlab.pdfbase.pdfmetrics import registerFontFamily
                registerFontFamily("DejaVu", normal="DejaVu", bold="DejaVu-Bold", italic="DejaVu", boldItalic="DejaVu-Bold")
                font, bold = "DejaVu", "DejaVu-Bold"
    ss = getSampleStyleSheet()
    body = ParagraphStyle("b", parent=ss["BodyText"], fontName=font, fontSize=9.5, leading=12.5, spaceAfter=4)
    hs = {1: ParagraphStyle("h1", parent=ss["Heading1"], fontName=bold, fontSize=16, spaceBefore=8, spaceAfter=6),
          2: ParagraphStyle("h2", parent=ss["Heading2"], fontName=bold, fontSize=13, spaceBefore=8, spaceAfter=4),
          3: ParagraphStyle("h3", parent=ss["Heading3"], fontName=bold, fontSize=11, spaceBefore=6, spaceAfter=3),
          4: ParagraphStyle("h4", parent=ss["Heading4"], fontName=bold, fontSize=10)}
    cell = ParagraphStyle("c", parent=body, fontSize=7.5, leading=9.2, spaceAfter=0)
    quote = ParagraphStyle("q", parent=body, leftIndent=12, textColor=colors.HexColor("#444444"), backColor=colors.HexColor("#f2f2f2"))
    codest = ParagraphStyle("code", parent=body, fontName="Courier", fontSize=7.2, leading=8.6, backColor=colors.HexColor("#f6f6f6"))
    flow = []
    mer = list((mermaid_png or {}).get("_order", []))
    W = A4[0] - 3.6 * cm
    for kind, pl in parse(md):
        if kind == "h":
            flow.append(Paragraph(_rl_inline(pl[1]), hs[min(pl[0], 4)]))
        elif kind == "p":
            flow.append(Paragraph(_rl_inline(pl), body))
        elif kind == "quote":
            flow.append(Paragraph(_rl_inline(pl), quote))
        elif kind in ("ul", "ol"):
            flow.append(ListFlowable([ListItem(Paragraph(_rl_inline(t), body), leftIndent=12) for t in pl],
                                     bulletType="bullet" if kind == "ul" else "1", leftIndent=12, bulletFontSize=7))
        elif kind == "table":
            ncol = max(len(r) for r in pl)
            data = [[Paragraph(_rl_inline(r[c] if c < len(r) else ""), cell) for c in range(ncol)] for r in pl]
            t = Table(data, colWidths=[W / ncol] * ncol, repeatRows=1)
            t.setStyle(TableStyle([("GRID", (0, 0), (-1, -1), 0.3, colors.HexColor("#bbbbbb")),
                                   ("BACKGROUND", (0, 0), (-1, 0), colors.HexColor("#dde7f3")),
                                   ("VALIGN", (0, 0), (-1, -1), "TOP")]))
            flow += [t, Spacer(1, 6)]
        elif kind == "img":
            f = (base / pl[1]).resolve()
            if f.exists():
                from PIL import Image as PI  # pillow ships with matplotlib
                w, h = PI.open(f).size
                iw = min(W, 16 * cm); ih = iw * h / w
                if ih > 20 * cm:
                    ih = 20 * cm; iw = ih * w / h
                flow += [Image(str(f), width=iw, height=ih), Paragraph(f"<i>{_esc(pl[0])}</i>", body)]
        elif kind == "code":
            lang, code = pl
            if lang == "mermaid" and mer:
                f = mer.pop(0)
                if f and Path(f).exists():
                    from PIL import Image as PI
                    w, h = PI.open(f).size
                    iw = min(W, 15 * cm); ih = iw * h / w
                    flow.append(Image(str(f), width=iw, height=ih)); continue
            flow.append(Preformatted(code, codest))
        elif kind == "hr":
            flow.append(Spacer(1, 8))

    def footer(c, d):
        c.saveState(); c.setFont(font, 7); c.setFillColor(colors.grey)
        c.drawString(1.8 * cm, 1.0 * cm, (title or out.stem)[:110]); c.drawRightString(A4[0] - 1.8 * cm, 1.0 * cm, f"page {d.page}")
        c.restoreState()
    SimpleDocTemplate(str(out), pagesize=A4, leftMargin=1.8 * cm, rightMargin=1.8 * cm, topMargin=1.6 * cm,
                      bottomMargin=1.6 * cm, title=title or out.stem).build(flow, onFirstPage=footer, onLaterPages=footer)
