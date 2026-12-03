"""Format supplied report sections without collecting or changing experiments.

Examples (run only after timing experiments finish):
  python tests/BuildTotalAimReport.py --sections sections.json --date YYYY-MM-DD \
      --output-stem "开发记录/自瞄总评/实施与验收报告"
  python tests/BuildTotalAimReport.py --history "开发记录/自瞄开发历史.txt" \
      --date YYYY-MM-DD

JSON may be a section list, or an object with title/subtitle/author/footer/sections.
Each section has title, optional paragraphs (a string or a list of strings),
optional table, and optional orientation (auto/portrait/landscape). A table is
either rows including a header, or {headers, rows, widths?, caption?, notes?}.
widths are positive relative column weights. Values are plain text, not markup.
Tables with seven or more columns use landscape pages unless explicitly set.

This script does not compute hit rates, append history, modify source TXT/JSON,
run experiments, or label visual inspection as passed. Default output includes
PDF, same-stem TXT, per-page PNGs, contact sheets, and a build manifest. History
mode writes a PDF and manifest only; the history TXT is read and hash-checked.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import html
import json
import math
from pathlib import Path
import re
import sys

# Reuse only presentation helpers. Importing the historical generator does not
# call its main(), inventory, experiments, or history-append functions.
from BuildAimResearchReport import fonts, render_pdf, sha_file


def escaped(value: str) -> str:
    return html.escape(value).replace("\n", "<br/>")


def strings(value, label: str) -> list[str]:
    if value is None:
        return []
    if isinstance(value, str):
        return [value]
    if not isinstance(value, list) or any(not isinstance(x, str) for x in value):
        raise ValueError(label + " must be a string or a string list")
    return value


def cell_text(value) -> str:
    if value is None:
        return "--"
    if isinstance(value, (str, int, bool)):
        return str(value)
    if isinstance(value, float) and math.isfinite(value):
        return str(value)
    raise ValueError("Table cells must be text, finite numbers, booleans or null")


def normalize_table(value, label: str):
    if value is None:
        return None
    caption, notes, weights = "", [], None
    if isinstance(value, dict):
        headers, rows = value.get("headers"), value.get("rows", [])
        if not isinstance(headers, list) or not isinstance(rows, list):
            raise ValueError(label + " needs headers and rows lists")
        rows = [headers] + rows
        caption = value.get("caption", "")
        if not isinstance(caption, str):
            raise ValueError(label + ".caption must be text")
        notes = strings(value.get("notes"), label + ".notes")
        weights = value.get("widths")
    elif isinstance(value, list):
        rows = value
    else:
        raise ValueError(label + " must be a row list or a table object")
    if not rows or not isinstance(rows[0], list) or not rows[0]:
        raise ValueError(label + " needs a non-empty header row")
    count = len(rows[0])
    if any(not isinstance(row, list) or len(row) != count for row in rows):
        raise ValueError(label + " has inconsistent column counts")
    if weights is not None:
        if not isinstance(weights, list) or len(weights) != count or any(
            isinstance(w, bool) or not isinstance(w, (int, float)) or
            not math.isfinite(w) or w <= 0 for w in weights
        ):
            raise ValueError(label + ".widths must be one positive weight per column")
    return {"rows": [[cell_text(c) for c in row] for row in rows],
            "weights": weights, "caption": caption, "notes": notes}


def load_sections(path: Path, title_override: str | None):
    def reject_constant(value):
        raise ValueError("Non-finite JSON number: " + value)
    data = json.loads(path.read_text(encoding="utf-8-sig"), parse_constant=reject_constant)
    metadata = data if isinstance(data, dict) else {}
    sections = metadata.get("sections") if isinstance(data, dict) else data
    if not isinstance(sections, list) or not sections:
        raise ValueError("sections.json must contain a non-empty sections list")
    normalized = []
    for number, section in enumerate(sections, 1):
        if not isinstance(section, dict) or not isinstance(section.get("title"), str) or not section["title"].strip():
            raise ValueError(f"Section {number} needs a non-empty title")
        orientation = section.get("orientation", "auto")
        if orientation not in {"auto", "portrait", "landscape"}:
            raise ValueError(f"Section {number}: invalid orientation")
        normalized.append({"title": section["title"],
                           "paragraphs": strings(section.get("paragraphs"), f"Section {number}.paragraphs"),
                           "table": normalize_table(section.get("table"), f"Section {number}.table"),
                           "orientation": orientation})
    result = {"title": title_override or metadata.get("title", "whugamaster 自瞄研究总评"),
              "subtitle": metadata.get("subtitle", ""),
              "executiveSummary": strings(metadata.get("executiveSummary"), "executiveSummary"),
              "author": metadata.get("author", "珞珈狐开发记录"),
              "footer": metadata.get("footer", "保留原始数据、失败结果与适用边界"),
              "sections": normalized}
    if any(not isinstance(result[key], str) for key in ("title", "subtitle", "author", "footer")):
        raise ValueError("Report metadata must be plain text")
    return result


def portrait_for(section):
    if section["orientation"] != "auto":
        return section["orientation"] == "portrait"
    return not section["table"] or len(section["table"]["rows"][0]) < 7


def history_sections(text: str):
    # Preserve every source line in order. Heading recognition changes styling
    # only, and does not rewrite/add entries to the historical source text.
    heading = re.compile(r"^(记录\s*\d+|第[一二三四五六七八九十百0-9]+[章节]|[一二三四五六七八九十]+[、．.])")
    items = []
    for line in text.splitlines():
        items.append({"text": line, "heading": bool(heading.match(line.strip()))})
    return items


def plain_report(report, date: str, pages):
    lines = [report["title"], "报告日期：" + date]
    if report["subtitle"]:
        lines.append(report["subtitle"])
    lines += ["", *report.get("executiveSummary", [])]
    lines += ["", "目录（页码对应同名 PDF）"]
    lines += [f"{i}. {s['title']}  第 {pages.get(str(i), '?')} 页"
              for i, s in enumerate(report["sections"], 1)]
    for i, section in enumerate(report["sections"], 1):
        lines += ["", f"{i}. {section['title']}", ""]
        for paragraph in section["paragraphs"]:
            lines += [paragraph, ""]
        table = section["table"]
        if table:
            if table["caption"]:
                lines.append(table["caption"])
            # Plain-text companion is TSV, keeping columns explicit. Embedded
            # newlines are retained as the visible two-character escape \n.
            for row in table["rows"]:
                lines.append("\t".join(c.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n") for c in row))
            lines += table["notes"] + [""]
    return "\n".join(lines).rstrip() + "\n"


def build_document(pdf: Path, report, date: str, *, toc=True, history=None):
    from reportlab.lib import colors
    from reportlab.lib.enums import TA_LEFT
    from reportlab.lib.pagesizes import A4, landscape
    from reportlab.lib.styles import ParagraphStyle
    from reportlab.pdfbase import pdfmetrics
    from reportlab.platypus import (BaseDocTemplate, Frame, LongTable, NextPageTemplate,
                                   PageBreak, PageTemplate, Paragraph, Spacer, TableStyle)
    from reportlab.platypus.tableofcontents import TableOfContents
    fonts()
    ink, muted, line_color = (colors.HexColor(x) for x in ("#182d42", "#617487", "#b8c7d5"))
    body = ParagraphStyle("TotalBody", fontName="AimCJK", fontSize=10, leading=16,
                          wordWrap="CJK", spaceAfter=7, alignment=TA_LEFT, splitLongWords=True)
    heading = ParagraphStyle("TotalHeading", parent=body, fontName="AimCJKHead", textColor=ink,
                             fontSize=13, leading=20, spaceBefore=10, spaceAfter=9, keepWithNext=True)
    title_style = ParagraphStyle("TotalTitle", parent=heading, fontSize=21, leading=31,
                                 spaceBefore=0, spaceAfter=14)
    small = ParagraphStyle("TotalSmall", parent=body, fontSize=8.4, leading=12.5, spaceAfter=5)
    header_cell = ParagraphStyle("TotalTableHead", parent=small, fontName="AimCJKHead", textColor=ink)
    margin, bottom, top = 43, 44, 45

    def short_text(text, width, font="AimCJK", size=7.5):
        if pdfmetrics.stringWidth(text, font, size) <= width:
            return text
        while text and pdfmetrics.stringWidth(text + "...", font, size) > width:
            text = text[:-1]
        return text + "..."

    class TotalDocument(BaseDocTemplate):
        def beforeDocument(self):
            self.chapter = ""
            self.section_pages = {}

        def afterFlowable(self, flowable):
            key = getattr(flowable, "section_key", None)
            if key is None:
                return
            name = flowable.getPlainText()
            self.chapter = name
            self.section_pages[key] = self.page
            bookmark = "section-" + key
            self.canv.bookmarkPage(bookmark)
            self.canv.addOutlineEntry(name, bookmark, 0, False)
            self.notify("TOCEntry", (0, name, self.page, bookmark))

    def page_end(canvas, doc):
        width, height = canvas._pagesize
        canvas.saveState()
        canvas.setStrokeColor(line_color)
        canvas.setLineWidth(.35)
        canvas.line(margin, height - 29, width - margin, height - 29)
        canvas.setFont("AimCJK", 7.5)
        canvas.setFillColor(muted)
        canvas.drawString(margin, height - 23, short_text(report["title"], width - 2 * margin - 110))
        canvas.drawRightString(width - margin, height - 23, date)
        canvas.drawString(margin, 25, short_text(doc.chapter or report["footer"], width - 2 * margin - 65))
        canvas.drawRightString(width - margin, 25, f"第 {doc.page} 页")
        canvas.restoreState()

    doc = TotalDocument(str(pdf), pagesize=A4, leftMargin=margin, rightMargin=margin,
                        topMargin=top, bottomMargin=bottom, title=report["title"],
                        author=report["author"], allowSplitting=True)
    for name, size in [("Portrait", A4), ("Landscape", landscape(A4))]:
        frame = Frame(margin, bottom, size[0] - 2 * margin, size[1] - top - bottom,
                      id=name + "Frame", leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0)
        doc.addPageTemplates(PageTemplate(id=name, frames=[frame], pagesize=size, onPageEnd=page_end))
    story = [Paragraph(escaped(report["title"]), title_style),
             Paragraph(escaped("报告日期：" + date), small)]
    if report["subtitle"]:
        story.append(Paragraph(escaped(report["subtitle"]), body))
    if report.get("executiveSummary"):
        story += [Spacer(1, 20), Paragraph("验收摘要", heading)]
        story.extend(Paragraph(escaped(p), body) for p in report["executiveSummary"])
    has_headings = history is None or any(item["heading"] for item in history)
    if toc and has_headings:
        if report.get("executiveSummary"):
            story.append(PageBreak())
        toc_heading = ParagraphStyle("TotalTOCHeading", parent=heading, keepWithNext=False)
        story += [Spacer(1, 13), Paragraph("目录", toc_heading)]
        contents = TableOfContents()
        contents.levelStyles = [ParagraphStyle("TotalTOC", parent=body, fontSize=9.5,
                                               leading=14, leftIndent=0, firstLineIndent=0, spaceBefore=1, spaceAfter=1)]
        story.append(contents)
    else:
        story.append(Spacer(1, 12))
    current_template = "Portrait"
    if history is not None:
        if toc and has_headings:
            story.append(PageBreak())
        number = 0
        for item in history:
            if not item["text"].strip():
                story.append(Spacer(1, 5))
                continue
            paragraph = Paragraph(escaped(item["text"]), heading if item["heading"] else body)
            if item["heading"]:
                number += 1
                paragraph.section_key = str(number)
            story.append(paragraph)
    else:
        for number, section in enumerate(report["sections"], 1):
            desired = "Portrait" if portrait_for(section) else "Landscape"
            if desired != current_template:
                story += [NextPageTemplate(desired), PageBreak()]
                current_template = desired
            elif number == 1 and toc and has_headings:
                story.append(PageBreak())
            section_heading = Paragraph(escaped(f"{number}. {section['title']}"), heading)
            section_heading.section_key = str(number)
            story.append(section_heading)
            story.extend(Paragraph(escaped(p), body) if p.strip() else Spacer(1, 5)
                         for p in section["paragraphs"])
            table = section["table"]
            if not table:
                continue
            if table["caption"]:
                story.append(Paragraph(escaped(table["caption"]), small))
            count = len(table["rows"][0])
            width = (A4 if desired == "Portrait" else landscape(A4))[0] - 2 * margin
            weights = table["weights"] or [1] * count
            columns = [width * w / sum(weights) for w in weights]
            if min(columns) < 28:
                raise ValueError(f"Section {number}: a table column is narrower than 28 points; use landscape, change widths, or split the table")
            rows = [[Paragraph(escaped(cell), header_cell if r == 0 else small)
                     for cell in row] for r, row in enumerate(table["rows"])]
            # Headers repeat on every page; long cells may split inside a row.
            # No font shrinking or content truncation is used to hide overflow.
            grid = LongTable(rows, colWidths=columns, repeatRows=1, hAlign="LEFT",
                             splitByRow=1, splitInRow=1)
            grid.setStyle(TableStyle([
                ("BACKGROUND", (0, 0), (-1, 0), colors.HexColor("#e7eef5")),
                ("ROWBACKGROUNDS", (0, 1), (-1, -1), [colors.white, colors.HexColor("#f6f8fa")]),
                ("VALIGN", (0, 0), (-1, -1), "TOP"),
                ("GRID", (0, 0), (-1, -1), .3, line_color),
                ("LEFTPADDING", (0, 0), (-1, -1), 5), ("RIGHTPADDING", (0, 0), (-1, -1), 5),
                ("TOPPADDING", (0, 0), (-1, -1), 5), ("BOTTOMPADDING", (0, 0), (-1, -1), 5),
            ]))
            story += [grid, Spacer(1, 7)]
            story.extend(Paragraph(escaped(note), small) for note in table["notes"])
    doc.multiBuild(story, maxPasses=8)
    return dict(doc.section_pages)


def write_atomic(path: Path, text: str):
    temporary = path.with_name(path.name + ".building")
    temporary.write_text(text, encoding="utf-8")
    temporary.replace(path)


def generated(pdf, report, date, preview_root, *, toc=True, history=None, no_render=False):
    pdf.parent.mkdir(parents=True, exist_ok=True)
    temporary = pdf.with_name(pdf.stem + ".building.pdf")
    pages = build_document(temporary, report, date, toc=toc, history=history)
    temporary.replace(pdf)
    if no_render:
        rendering = {"pdf": str(pdf), "allPagesRendered": False, "manualVisualReview": "pending",
                     "reason": "Explicit --no-render; visual acceptance remains unfinished"}
    else:
        # A new content-addressed directory avoids stale page PNGs from a prior
        # longer PDF being mistaken for pages of the regenerated document.
        preview = preview_root / pdf.stem / sha_file(pdf)[:16]
        rendering = render_pdf(pdf, preview)
    return pages, rendering


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sections", type=Path, help="Explicit authored sections.json; no experiment discovery")
    parser.add_argument("--date", required=True, help="Report date, YYYY-MM-DD; never inferred from folder names")
    parser.add_argument("--title", help="Override the sections report title")
    parser.add_argument("--output-stem", type=Path, help="Report path without extension; defaults to sections path stem")
    parser.add_argument("--history", action="append", type=Path, default=[], help="Regenerate a PDF from an existing TXT, without writing that TXT; repeatable")
    parser.add_argument("--history-output-dir", type=Path, help="Optional directory for history PDFs; default is beside each source TXT")
    parser.add_argument("--preview-dir", type=Path, help="Optional PNG/contact sheet root; default pdf-preview beside each PDF")
    parser.add_argument("--no-toc", action="store_true", help="Omit PDF table of contents; bookmarks and page numbering remain")
    parser.add_argument("--no-render", action="store_true", help="Explicitly defer PNG rendering; does not count as visual acceptance")
    parser.add_argument("--validate-only", action="store_true", help="Validate arguments/JSON only; no PDF, rendering or output writes")
    args = parser.parse_args(argv)
    datetime.strptime(args.date, "%Y-%m-%d")
    if not args.sections and not args.history:
        parser.error("Supply --sections and/or --history")
    if args.output_stem and not args.sections:
        parser.error("--output-stem requires --sections")
    source = args.sections.resolve() if args.sections else None
    report = load_sections(source, args.title) if source else None
    histories = [p.resolve() for p in args.history]
    if len(histories) != len(set(histories)):
        raise ValueError("Duplicate --history source")
    for path in histories:
        if not path.is_file() or path.suffix.lower() != ".txt":
            raise ValueError("History must be an existing TXT: " + str(path))
    protected = set(histories + ([source] if source else []))
    source_hashes = {str(p): sha_file(p) for p in protected}
    outputs = []
    if source:
        stem = args.output_stem.resolve() if args.output_stem else source.with_suffix("")
        if stem.suffix.lower() in {".pdf", ".txt", ".json"}:
            stem = stem.with_suffix("")
        outputs.append(("report", Path(str(stem) + ".pdf"), report, None, source))
    for path in histories:
        output = (args.history_output_dir.resolve() / path.name if args.history_output_dir else path).with_suffix(".pdf")
        historical = {"title": path.stem, "subtitle": "按既有历史 TXT 原文重新排版；未新增或改写历史记录。",
                      "author": "珞珈狐开发记录", "footer": "历史原文保留；本次只重新排版", "sections": []}
        outputs.append(("history", output, historical, history_sections(path.read_text(encoding="utf-8-sig")), path))
    destination_paths = []
    for kind, pdf, _, _, _ in outputs:
        destination_paths += [pdf, pdf.with_suffix(".manifest.json")]
        if kind == "report":
            destination_paths.append(pdf.with_suffix(".txt"))
    if len(destination_paths) != len(set(destination_paths)) or any(p in protected for p in destination_paths):
        raise ValueError("Output paths collide with each other or with protected source TXT/JSON")
    if args.validate_only:
        print(json.dumps({"validated": True, "reportDate": args.date, "sections": len(report["sections"]) if report else 0,
                          "outputs": [str(p) for p in destination_paths], "historySourcesUntouched": True}, ensure_ascii=False))
        return
    results = []
    for kind, pdf, contents, history, input_path in outputs:
        preview_root = args.preview_dir.resolve() if args.preview_dir else pdf.parent / "pdf-preview"
        pages, rendering = generated(pdf, contents, args.date, preview_root,
                                     toc=not args.no_toc, history=history, no_render=args.no_render)
        text_path = None
        if kind == "report":
            text_path = pdf.with_suffix(".txt")
            write_atomic(text_path, plain_report(contents, args.date, pages))
        # Check all protected inputs after each document, including concurrent
        # changes. This code has no source-history write path.
        for path, expected in source_hashes.items():
            if sha_file(Path(path)) != expected:
                raise RuntimeError("Source changed during formatting: " + path)
        manifest = {"schema": "whuga-total-aim-report-build-v1", "reportDate": args.date,
                    "builtAt": datetime.now(timezone.utc).isoformat(), "kind": kind,
                    "source": str(input_path), "sourceSha256": source_hashes[str(input_path)],
                    "pdf": str(pdf), "pdfSha256": sha_file(pdf),
                    "text": str(text_path) if text_path else None,
                    "textSha256": sha_file(text_path) if text_path else None,
                    "sectionPages": pages, "historyAction": "read-only; no append or rewrite",
                    "rendering": rendering, "manualVisualReview": "pending",
                    "generatorSha256": sha_file(Path(__file__)),
                    "presentationHelperSha256": sha_file(Path(__file__).with_name("BuildAimResearchReport.py")),
                    "meaning": "Formats authored content only. PNG generation/bounds checks do not replace human visual inspection or verify experiment claims."}
        manifest_path = pdf.with_suffix(".manifest.json")
        write_atomic(manifest_path, json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
        results.append({"pdf": str(pdf), "text": str(text_path) if text_path else None,
                        "manifest": str(manifest_path), "rendering": rendering})
    print(json.dumps({"documents": results, "protectedSourceHashes": source_hashes}, ensure_ascii=False))


if __name__ == "__main__":
    main()
