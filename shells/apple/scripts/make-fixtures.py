#!/usr/bin/env python3
"""Writes the DOCX fixtures the Apple tests open. Synthetic content, no third-party material."""
import pathlib, zipfile

OUT = pathlib.Path(__file__).resolve().parent.parent / "UITests" / "Fixtures"
W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
TYPES = HEAD + ('<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
    '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
    '<Default Extension="xml" ContentType="application/xml"/>'
    '<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>')
RELS = HEAD + ('<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
    '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>')

def run(text, props=""):
    return f'<w:r>{f"<w:rPr>{props}</w:rPr>" if props else ""}<w:t xml:space="preserve">{text}</w:t></w:r>'

def para(*runs): return f'<w:p>{"".join(runs)}</w:p>'

def write(name, body):
    OUT.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(OUT / name, "w", zipfile.ZIP_DEFLATED) as z:
        for path, data in (("[Content_Types].xml", TYPES), ("_rels/.rels", RELS),
                           ("word/document.xml", f'{HEAD}<w:document xmlns:w="{W}"><w:body>{body}<w:sectPr/></w:body></w:document>')):
            z.writestr(zipfile.ZipInfo(path, (2026, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)

LONG = ("The observatory opens at dusk on the first Friday of each month. Visitors climb the spiral stair to the dome, "
        "where a volunteer points the telescope at whatever the season offers. Dress warmly, because the dome is not heated.")
write("sample.docx",
      para(run("Night sky evenings")) + para(run(LONG)) +
      para(run("Bring "), run("warm clothes", "<w:b/>"), run(", a "), run("red torch", "<w:i/>"), run(" and a "), run("notebook", '<w:u w:val="single"/>'), run(".")) +
      para() + para(run("Café, naïve, 5 €")))
write("table.docx",
      para(run("Opening hours")) +
      f'<w:tbl><w:tr><w:tc>{para(run("Friday"))}</w:tc><w:tc>{para(run("20:00"))}</w:tc></w:tr></w:tbl>' + para(run("After the table.")))
(OUT / "corrupt.docx").write_bytes(b"PK\x03\x04 this is not a package")
# About 100 pages of body text, for timing.
write("long.docx", "".join(para(run(f"{n}. {LONG}")) for n in range(1100)))
# One paragraph of 3.3 MiB, over the size the core still edits.
write("huge-paragraph.docx", para(run("word " * 700_000)) + para(run("After it.")))
