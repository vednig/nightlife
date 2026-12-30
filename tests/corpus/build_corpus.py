#!/usr/bin/env python3
"""Build the synthetic G1 DOCX corpus. Standard library only; every byte below is original.

    python3 tests/corpus/build_corpus.py          # rewrite the corpus, goldens and manifest
    python3 tests/corpus/build_corpus.py --check  # fail if the committed files are out of date

For every readable file the script also writes tests/golden/docx/<name>.json with the paragraph
text a reader must produce. Those expectations are written by hand here, not taken from the core.
"""
import hashlib
import io
import json
import pathlib
import struct
import sys
import zipfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parent
DOCX = ROOT / "docx"
GOLDEN = ROOT.parent / "golden" / "docx"

W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
REL = "http://schemas.openxmlformats.org/package/2006/relationships"
CT = "http://schemas.openxmlformats.org/package/2006/content-types"
WML = "application/vnd.openxmlformats-officedocument.wordprocessingml."
DECL = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
SECT = ('<w:sectPr><w:pgSz w:w="12240" w:h="15840"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" '
        'w:left="1440" w:header="720" w:footer="720" w:gutter="0"/></w:sectPr>')
REV = 'w:author="Reviewer" w:date="2026-01-01T00:00:00Z"'


def document(body, root_attrs=""):
    return f'{DECL}<w:document xmlns:w="{W}" xmlns:r="{R}"{root_attrs}><w:body>{body}</w:body></w:document>'


def para(*runs, ppr=""):
    return f'<w:p>{ppr}{"".join(runs)}</w:p>'


def run(text, rpr=""):
    props = f"<w:rPr>{rpr}</w:rPr>" if rpr else ""
    return f'<w:r>{props}<w:t xml:space="preserve">{text}</w:t></w:r>'


def field_char(kind):
    return f'<w:r><w:fldChar w:fldCharType="{kind}"/></w:r>'


def package(main_xml, parts=None, rels=(), overrides=(), defaults=(), main_type=WML + "document.main+xml", stored=(),
            package_rels=()):
    """`parts`: path -> bytes/str; `rels`: (id, type, target, external) of the main part; `package_rels`: (id, type, target)."""
    types = [f'<Types xmlns="{CT}">',
             '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>',
             '<Default Extension="xml" ContentType="application/xml"/>']
    types += [f'<Default Extension="{e}" ContentType="{t}"/>' for e, t in defaults]
    types.append(f'<Override PartName="/word/document.xml" ContentType="{main_type}"/>')
    types += [f'<Override PartName="/{p}" ContentType="{t}"/>' for p, t in overrides]
    types.append("</Types>")
    files = [("[Content_Types].xml", DECL + "".join(types)),
             ("_rels/.rels", f'{DECL}<Relationships xmlns="{REL}"><Relationship Id="rId1" Type="{R}/officeDocument" '
                             'Target="word/document.xml"/>' + "".join(f'<Relationship Id="{i}" Type="{t}" Target="{g}"/>' for i, t, g in package_rels)
              + "</Relationships>"),
             ("word/document.xml", main_xml)]
    if rels:
        items = "".join(f'<Relationship Id="{i}" Type="{t}" Target="{g}"' + (' TargetMode="External"' if x else "") + "/>"
                        for i, t, g, x in rels)
        files.append(("word/_rels/document.xml.rels", f'{DECL}<Relationships xmlns="{REL}">{items}</Relationships>'))
    files += list((parts or {}).items())
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for path, data in files:
            info = zipfile.ZipInfo(path, (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED if path in stored else zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, data.encode() if isinstance(data, str) else data)
    return out.getvalue()


def png(width=8, height=8):
    """A small solid-colour PNG."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"".join(b"\0" + b"\x4f\x46\xe5" * width for _ in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def table(rows):
    cells = "".join("<w:tr>" + "".join(f'<w:tc><w:tcPr><w:tcW w:w="2880" w:type="dxa"/></w:tcPr>{para(run(c))}</w:tc>'
                                       for c in row) + "</w:tr>" for row in rows)
    return ('<w:tbl><w:tblPr><w:tblW w:w="0" w:type="auto"/></w:tblPr><w:tblGrid><w:gridCol w:w="2880"/>'
            f'<w:gridCol w:w="2880"/></w:tblGrid>{cells}</w:tbl>')


def build():
    """name -> (bytes, description, expected paragraph texts or None, expected open status, constructs)"""
    files = {}

    def add(name, data, about, paragraphs, status="NL_OK", constructs=()):
        files[name] = (data, about, paragraphs, status, list(constructs))

    lines = ["The first paragraph of a plain document.",
             "A second one, a little longer, so that layout has to break it across more than one line when the page is "
             "narrow enough to need it.", "", "The end &amp; nothing else."]
    add("01-plain-text.docx", package(document("".join(para(run(x)) if x else "<w:p/>" for x in lines) + SECT)),
        "Plain paragraphs, one of them empty, with an escaped ampersand", [x.replace("&amp;", "&") for x in lines])

    add("02-formatted-runs.docx", package(document(
        para(run("Normal, "), run("bold", "<w:b/>"), run(", "), run("italic", "<w:i/>"), run(", "),
             run("underlined", '<w:u w:val="single"/>'), run(" and "),
             run("all three", '<w:b/><w:i/><w:color w:val="C00000"/><w:u w:val="double"/>'), run("."))
        + para(run("Explicitly not bold", '<w:b w:val="0"/>'),
               "<w:r><w:tab/><w:t>after a tab</w:t><w:br/><w:t>after a break</w:t></w:r>")
        + SECT)), "Bold, italic and underline mixed in one paragraph; tab and soft line break",
        ["Normal, bold, italic, underlined and all three.", "Explicitly not bold\tafter a tab\x0bafter a break"],
        constructs=["w:color"])

    add("03-table.docx", package(document(
        para(run("Before the table.")) + table([["North", "120"], ["South", "95"]]) + para(run("After the table.")) + SECT)),
        "A 2x2 table between two paragraphs", ["Before the table.", "After the table."], constructs=["w:tbl"])

    note = (f'{DECL}<w:footnotes xmlns:w="{W}"><w:footnote w:type="separator" w:id="-1"><w:p><w:r><w:separator/></w:r></w:p>'
            '</w:footnote><w:footnote w:id="1"><w:p><w:r><w:footnoteRef/></w:r><w:r><w:t xml:space="preserve"> The note itself.'
            "</w:t></w:r></w:p></w:footnote></w:footnotes>")
    add("04-footnotes.docx", package(document(
        para(run("A claim"), '<w:r><w:rPr><w:vertAlign w:val="superscript"/></w:rPr><w:footnoteReference w:id="1"/></w:r>',
             run(" that needs a source.")) + SECT),
        {"word/footnotes.xml": note}, [("rId1", R + "/footnotes", "footnotes.xml", False)],
        [("word/footnotes.xml", WML + "footnotes+xml")]),
        "A footnote reference in the middle of a sentence", ["A claim that needs a source."],
        constructs=["w:footnoteReference", "footnotes"])

    add("05-hyperlink-field.docx", package(document(
        para(run("Visit "),
             '<w:hyperlink r:id="rId1" w:history="1">' + run("the site", '<w:u w:val="single"/>') + "</w:hyperlink>",
             run(" for details."))
        + para(run("Page "), field_char("begin"), '<w:r><w:instrText xml:space="preserve"> PAGE </w:instrText></w:r>',
               field_char("separate"), run("1"), field_char("end"), run(" of the draft."))
        + para(run("Simple: "), '<w:fldSimple w:instr=" AUTHOR ">' + run("A. Writer") + "</w:fldSimple>") + SECT),
        rels=[("rId1", R + "/hyperlink", "https://example.com/", True)]),
        "An external hyperlink, a complex PAGE field and a simple AUTHOR field",
        ["Visit the site for details.", "Page 1 of the draft.", "Simple: A. Writer"],
        constructs=["w:hyperlink", "w:fldChar", "w:instrText", "w:fldSimple"])

    add("06-tracked-changes.docx", package(document(
        para(run("The "), f'<w:del w:id="1" {REV}><w:r><w:delText>old</w:delText></w:r></w:del>',
             f'<w:ins w:id="2" {REV}>' + run("new") + "</w:ins>", run(" wording.")) + SECT)),
        "One tracked deletion and one tracked insertion", ["The new wording."], constructs=["w:del", "w:ins"])

    dml = "http://schemas.openxmlformats.org/drawingml/2006"
    drawing = (f'<w:r><w:drawing><wp:inline xmlns:wp="{dml}/wordprocessingDrawing" distT="0" distB="0" distL="0" distR="0">'
               '<wp:extent cx="914400" cy="914400"/><wp:docPr id="1" name="Square"/>'
               f'<a:graphic xmlns:a="{dml}/main"><a:graphicData uri="{dml}/picture"><pic:pic xmlns:pic="{dml}/picture">'
               '<pic:nvPicPr><pic:cNvPr id="1" name="square.png"/><pic:cNvPicPr/></pic:nvPicPr>'
               '<pic:blipFill><a:blip r:embed="rId1"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>'
               '<pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="914400" cy="914400"/></a:xfrm>'
               '<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr>'
               "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>")
    add("07-image.docx", package(document(para(run("Picture: "), drawing, run(" and text after it.")) + SECT),
        {"word/media/image1.png": png()}, [("rId1", R + "/image", "media/image1.png", False)],
        defaults=[("png", "image/png")], stored=("word/media/image1.png",)),
        "An inline PNG (generated, solid colour) between two runs", ["Picture:  and text after it."],
        constructs=["w:drawing"])

    uni = ["中文、日本語、한국어", "مرحبا بالعالم", "Emoji: 🙂👩\u200d👩\u200d👧🇫🇷 done", "e\u0301 (combining) and \u00e9 (precomposed)"]
    add("08-unicode.docx", package(document("".join(para(run(x)) for x in uni) + SECT)),
        "CJK, Arabic, emoji with ZWJ and flags, combining marks", uni)

    add("09-empty.docx", package(document("<w:p/>" + SECT)), "One empty paragraph", [""])

    add("10-macros.docm", package(document(para(run("This file carries a macro part.")) + SECT),
        {"word/vbaProject.bin": b"NIGHTLIFE DUMMY VBA PART - NOT A REAL PROJECT\0" + bytes(range(256))},
        [("rId1", "http://schemas.microsoft.com/office/2006/relationships/vbaProject", "vbaProject.bin", False)],
        defaults=[("bin", "application/vnd.ms-office.vbaProject")],
        main_type="application/vnd.ms-word.document.macroEnabled.main+xml"),
        "Macro-enabled package with dummy bytes in place of a VBA project", ["This file carries a macro part."],
        constructs=["vbaProject.bin"])

    mid = ('<w:pPr><w:pStyle w:val="Heading1"/><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>'
           '<w:sectPr><w:headerReference w:type="default" r:id="rId1"/><w:type w:val="nextPage"/>'
           '<w:pgSz w:w="15840" w:h="12240" w:orient="landscape"/></w:sectPr></w:pPr>')
    alternate = ('<mc:AlternateContent><mc:Choice Requires="w14"><w:r><w:t>new</w:t></w:r></mc:Choice>'
                 "<mc:Fallback><w:r><w:t>old</w:t></w:r></mc:Fallback></mc:AlternateContent>")
    other = {
        "header1": ("header", f'<w:hdr xmlns:w="{W}">{para(run("Header text"))}</w:hdr>'),
        "comments": ("comments", f'<w:comments xmlns:w="{W}"><w:comment w:id="0" {REV} w:initials="R">{para(run("Really?"))}'
                                 "</w:comment></w:comments>"),
        "numbering": ("numbering", f'<w:numbering xmlns:w="{W}"><w:abstractNum w:abstractNumId="0"><w:lvl w:ilvl="0">'
                                   '<w:start w:val="1"/><w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/></w:lvl></w:abstractNum>'
                                   '<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num></w:numbering>'),
        "styles": ("styles", f'<w:styles xmlns:w="{W}"><w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/>'
                             '<w:rPr><w:b/><w:sz w:val="32"/></w:rPr></w:style></w:styles>'),
        "settings": ("settings", f'<w:settings xmlns:w="{W}"><w:trackRevisions/></w:settings>'),
    }
    parts = {f"word/{name}.xml": DECL + xml for name, (_, xml) in other.items()}
    parts["customXml/item1.xml"] = "<data><kept>yes</kept></data>"
    add("11-structure.docx", package(document(
        "<!-- a comment between blocks -->" + para(run("Heading that ends a section"), ppr=mid)
        + '<w:sdt><w:sdtPr><w:id w:val="7"/></w:sdtPr><w:sdtContent>' + para(run("Inside a block content control"))
        + "</w:sdtContent></w:sdt>"
        + para('<w:bookmarkStart w:id="0" w:name="here"/>', '<w:commentRangeStart w:id="0"/>', run("Commented"),
               '<w:commentRangeEnd w:id="0"/>', '<w:r><w:commentReference w:id="0"/></w:r>', '<w:bookmarkEnd w:id="0"/>',
               '<w:r><w:br w:type="page"/><w:t>next page</w:t></w:r>',
               "<w:r><w:t>non</w:t><w:noBreakHyphen/><w:t>breaking</w:t></w:r>", alternate)
        + SECT, ' xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" '
                'xmlns:w14="http://schemas.microsoft.com/office/word/2010/wordml" mc:Ignorable="w14"'),
        parts, [(f"rId{i}", f"{R}/{kind}", f"{name}.xml", False) for i, (name, (kind, _)) in enumerate(other.items(), 1)],
        [(f"word/{name}.xml", f"{WML}{kind}+xml") for name, (kind, _) in other.items()]),
        "Two sections, header, comments, numbering, styles, content control, bookmarks, page break, AlternateContent, custom XML",
        ["Heading that ends a section", "Commentednext pagenonbreaking"],
        constructs=["xml-comment", "w:sdt", "w:sectPr", "w:pStyle", "w:numPr", "w:commentReference",
                    "w:noBreakHyphen", "mc:AlternateContent", "header", "comments", "numbering", "styles", "w:trackRevisions"])

    bare = (para(run("Default namespace"), run(" and bold", "<w:b/>")) + SECT).replace("<w:", "<").replace("</w:", "</")
    add("12-default-namespace.docx",
        package(f'{DECL}<document xmlns="{W}" xmlns:q="{W}"><body>{bare.replace(" w:", " q:")}</body></document>'),
        "WordprocessingML bound to the default namespace, attributes through another prefix", ["Default namespace and bold"])

    # FF-001, FF-003: names declared on a paragraph and used on runs, '>' in attributes, odd white space.
    mc = "http://schemas.openxmlformats.org/markup-compatibility/2006"
    add("13-namespaces.docx", package(document(
        para(run("Plain first"))
        + '<w:p xmlns:z="urn:z"><w:r z:attr="1"><w:t>hello world</w:t></w:r></w:p>'
        + '<w:p xmlns:z="urn:z"><w:r><w:rPr\txmlns:z="urn:z"><w:color w:val="112233"/></w:rPr><w:t>styled</w:t></w:r>'
          '<w:r><w:rPr z:a="1>2"\n xmlns:z="urn:z"><w:i/></w:rPr><w:t xml:space="preserve"> quoted</w:t></w:r><z:thing z:k="1>0"/></w:p>'
        + f'<w:p xmlns:mc="{mc}" xmlns:y="urn:y" mc:Ignorable="y" y:mark="p"><w:r y:id="3"><w:t>ignorable</w:t></w:r></w:p>'
        + f'<w:p><w:r><w:rPr><w:b xmlns:v="{W}" v:val="0"/></w:rPr><w:t>second prefix</w:t></w:r></w:p>' + SECT)),
        "Namespaces declared on paragraphs and run properties, '>' inside attribute values, a second prefix for WordprocessingML",
        ["Plain first", "hello world", "styled quoted", "ignorable", "second prefix"], constructs=["z:thing", "w:color"])

    # FF-002, BA-02: no prefix that attributes could use.
    add("14-default-no-prefix.docx", package(
        f'{DECL}<document xmlns="{W}"><body><p><r><rPr><b/></rPr><t>BoldText</t></r></p>'
        "<p><r><t>Second paragraph.</t></r></p></body></document>"),
        "Default namespace and no prefixed alias for attributes", ["BoldText", "Second paragraph."])

    # FF-005: containers whose ids must stay unique when a paragraph is split inside them.
    add("15-container-ids.docx", package(document(
        para('<w:sdt><w:sdtPr><w:id w:val="10"/></w:sdtPr><w:sdtContent>' + run("inline sdt text") + "</w:sdtContent></w:sdt>")
        + para(f'<w:ins w:id="11" {REV}>' + run("tracked insertion here") + "</w:ins>", run(" and plain")) + SECT)),
        "Inline content control and tracked insertion with ids", ["inline sdt text", "tracked insertion here and plain"],
        constructs=["w:sdt", "w:ins"])

    # LR-004, LR-007.
    a4 = ('<w:sectPr><w:pgSz w:w="16838" w:h="11906" w:orient="landscape"/><w:pgMar w:top="720" w:right="720" w:bottom="720" '
          'w:left="720" w:header="720" w:footer="720" w:gutter="0"/><w:cols w:space="708"/><w:docGrid w:linePitch="360"/></w:sectPr>')
    add("16-page-breaks.docx", package(document(
        '<w:p><w:r><w:t>one</w:t><w:br w:type="page"/><w:t>two</w:t></w:r></w:p>'
        + para(run("three"), ppr="<w:pPr><w:pageBreakBefore/></w:pPr>") + a4)),
        "Manual page break inside a run, page break before a paragraph, A4 landscape with half-inch margins", ["onetwo", "three"])

    # LR-008.
    add("17-complex-script.docx", package(document(
        para(run("السلام عليكم")) + para(run("שלום")) + para(run("नमस्ते")) + SECT)),
        "Arabic, Hebrew and Devanagari", ["السلام عليكم", "שלום", "नमस्ते"], constructs=["complex-script-text"])

    # FF-007 to FF-010: one prefix with another meaning at the root, on paragraphs and on containers.
    end = '<w:sdt><w:sdtPr><w:id w:val="20"/></w:sdtPr><w:sdtContent>' + run("control") + '</w:sdtContent><w:sdtEndPr z:end="1"/></w:sdt>'
    add("18-scopes.docx", package(document(
        '<w:p><w:r z:in="root"><w:t>root</w:t></w:r><z:mark z:in="root"/></w:p>'
        '<w:p xmlns:z="urn:one" z:para="one"><w:pPr><w:rPr><z:kept z:in="one"/></w:rPr></w:pPr><w:r z:in="one"><w:rPr><z:kept z:in="one"/></w:rPr><w:t>one</w:t></w:r></w:p>'
        f'<w:p xmlns:z="urn:two" z:para="two"><w:hyperlink xmlns:z="urn:link" z:in="link"><w:r z:in="link"><w:t>link</w:t></w:r></w:hyperlink>{end}<w:r z:in="two"><w:t>two</w:t></w:r></w:p>'
        '<w:p xmlns="urn:plain"><mark/><w:r><w:t>default</w:t></w:r></w:p>'
        '<w:p><z:mark/><w:r><w:t>last</w:t></w:r></w:p>' + SECT, ' xmlns:z="urn:root"')),
        "One prefix bound to different namespaces at the root, on paragraphs and on a hyperlink",
        ["root", "one", "linkcontroltwo", "default", "last"], constructs=["z:mark", "w:hyperlink", "w:sdt", "mark"])

    mark = '<w:pPr><w:rPr xmlns:v="urn:v"><w:del w:id="1" w:author="A" v:a="1"/></w:rPr></w:pPr>'
    add("19-mark-names.docx", package(document(para(run("abc", "<w:b/>"), ppr=mark) + para(run("next")) + SECT)),
        "A paragraph mark that declares a name for its revision mark (SEC-31)", ["abc", "next"], constructs=["w:del"])

    # FF-013: xml:space is inherited. The nearest element that says something counts.
    def say(text, props=""):
        return f'<w:r>{props}<w:t>{text}</w:t></w:r>'

    amount = say("Total: ") + say("100", "<w:rPr><w:b/></w:rPr>") + say(" EUR")
    add("20-space-document.docx", package(document(
        f"<w:p>{amount}</w:p>" + f'<w:p><w:del w:id="1" {REV}><w:r><w:delText> gone </w:delText></w:r></w:del>{say(" stays ")}</w:p>'
        + f'<w:p xml:space="default">{amount}</w:p>' + SECT, ' xml:space="preserve"')),
        'xml:space="preserve" on the document element, and one paragraph that takes it back',
        ["Total: 100 EUR", " stays ", "Total:100EUR"], constructs=["w:del"])
    keep = ' xml:space="preserve"'
    runs = amount.replace("<w:r>", f"<w:r{keep}>")
    add("21-space-inherited.docx", package(document(
        f"<w:p{keep}>{amount}</w:p><w:p>{runs}</w:p>"
        f'<w:p><w:hyperlink w:anchor="top"{keep}>{amount}</w:hyperlink>{say(" outside ")}</w:p>'
        f'<w:p{keep}>{say("a ")}<w:r xml:space="default"><w:t> b </w:t></w:r><w:r><w:t xml:space="default"> c </w:t></w:r></w:p>'
        f"<w:p>{amount}</w:p>" + SECT).replace("<w:body>", '<w:body xml:space="default">')),
        "xml:space on paragraphs, runs and a hyperlink, and taken back on a run and a text",
        ["Total: 100 EUR", "Total: 100 EUR", "Total: 100 EURoutside", "a bc", "Total:100EUR"], constructs=["w:hyperlink"])

    # FF-014: content controls whose text belongs to something else, or is only a prompt.
    def control(number, props, content):
        return f'<w:sdt><w:sdtPr>{props}<w:id w:val="{number}"/></w:sdtPr><w:sdtContent>{content}</w:sdtContent></w:sdt>'

    dc, cp = "http://purl.org/dc/elements/1.1/", "http://schemas.openxmlformats.org/package/2006/metadata/core-properties"
    title = (f"<w:dataBinding w:prefixMappings=\"xmlns:ns0='{dc}' xmlns:ns1='{cp}'\" w:xpath=\"/ns1:coreProperties[1]/ns0:title[1]\" "
             'w:storeItemID="{6C3C8BC8-F283-45AE-878A-BAB7291924A1}"/><w:text/>')
    store = "{0A1B2C3D-1111-4222-8333-444455556666}"
    bound = f'<w:dataBinding w:prefixMappings="xmlns:o=\'urn:orders\'" w:xpath="/o:order[1]/o:customer[1]" w:storeItemID="{store}"/><w:text/>'
    add("22-content-controls.docx", package(document(
        para(run("Report: "), control(31, title, run("Old Title")), run("."))
        + para(run("Customer "), control(32, bound, run("Example Ltd")), run(" pays."))
        + para(control(33, '<w:lock w:val="sdtContentLocked"/>', run("Approved wording")), run(" and free text"))
        + para(run("Name: "), control(34, "<w:showingPlcHdr/><w:temporary/>", run("Click here to enter a name", "<w:i/>")))
        + para(control(35, '<w:lock w:val="sdtLocked"/>', run("The control stays, its text is free"))) + SECT),
        {"docProps/core.xml": f'{DECL}<cp:coreProperties xmlns:cp="{cp}" xmlns:dc="{dc}"><dc:title>Old Title</dc:title></cp:coreProperties>',
         "customXml/item1.xml": '<order xmlns="urn:orders"><customer>Example Ltd</customer></order>',
         "customXml/itemProps1.xml": f'{DECL}<ds:datastoreItem ds:itemID="{store}" xmlns:ds="http://schemas.openxmlformats.org/officeDocument/2006/customXml"/>',
         "customXml/_rels/item1.xml.rels": f'{DECL}<Relationships xmlns="{REL}"><Relationship Id="rId1" Type="{R}/customXmlProps" Target="itemProps1.xml"/></Relationships>'},
        [("rId1", R + "/customXml", "../customXml/item1.xml", False)],
        [("docProps/core.xml", "application/vnd.openxmlformats-package.core-properties+xml"),
         ("customXml/itemProps1.xml", "application/vnd.openxmlformats-officedocument.customXmlProperties+xml")],
        package_rels=[("rId2", "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties", "docProps/core.xml")]),
        "Content controls: bound to the title, bound to custom XML, locked, showing a prompt, and one whose text is free",
        ["Report: Old Title.", "Customer Example Ltd pays.", "Approved wording and free text", "Name: Click here to enter a name",
         "The control stays, its text is free"], constructs=["w:sdt", "w:sdt-read-only"])

    # FF-015: nothing but ASCII may be written to this part.
    add("23-ascii.docx", package(document(para(run("caf&#233; &#x6F22;")) + para(run("plain", "<w:b/>")) + SECT)
        .replace('encoding="UTF-8"', 'encoding="US-ASCII"')),
        "A main part that is declared as US-ASCII, with character references", ["caf\u00e9 \u6f22", "plain"])

    # FF-016: names that only a run declares, one of them with another meaning at the root.
    w14 = "http://schemas.microsoft.com/office/word/2010/wordml"
    add("24-run-names.docx", package(document(
        "".join(para(f'<w:r xmlns:{p}="{uri}"><w:rPr>{props}</w:rPr><w:t>{text}</w:t></w:r>') for p, uri, props, text in [
            ("z", "urn:run", "<z:kept/>", "redefined"), ("y", "urn:y", '<w:i/><y:kept y:a="1"/>', "foreign"),
            ("a", W, '<a:i/><a:sz a:val="30"/>', "second prefix"), ("w14", w14, '<w14:glow w14:rad="1"/>', "glow")])
        + '<w:p><w:r xmlns:z="urn:run" z:id="7"><w:t>attribute</w:t><z:after/></w:r><z:mark/></w:p>' + SECT, ' xmlns:z="urn:root"')),
        "Namespaces declared on runs and used in their properties, attributes and content",
        ["redefined", "foreign", "second prefix", "glow", "attribute"], constructs=["z:kept", "y:kept", "z:mark"])

    # FF-017, FF-018: who deleted, added or moved a line break, and what the format was before.
    ends = [f'<w:pPr><w:rPr><w:{kind} w:id="{i}" {REV}/>{more}</w:rPr>{was}</w:pPr>' for i, (kind, more, was) in enumerate([
        ("ins", "<w:i/>", ""), ("del", "", f'<w:pPrChange w:id="51" {REV}><w:pPr/></w:pPrChange>'),
        ("moveTo", f'<w:b/><w:rPrChange w:id="52" {REV}><w:rPr/></w:rPrChange>', "")], 41)]
    add("25-tracked-ends.docx", package(document(
        para(run("a")) + "".join(para(run(text), ppr=end) for text, end in zip(["added line", "deleted break", "moved here"], ends)) + para(run("c")) + SECT)),
        "Tracked changes of paragraph ends and of formats", ["a", "added line", "deleted break", "moved here", "c"],
        constructs=["w:ins", "w:del", "w:moveTo", "w:pPrChange", "w:rPrChange"])

    # The format has four kinds of tracked changes of a paragraph's end, and one of each.
    five = "".join(f'<w:{kind} w:id="{i}" {REV}/>' for i, kind in enumerate(["ins", "del", "moveFrom", "moveTo", "ins"], 61))
    add("26-crowded-end.docx", package(document(
        para(run("before")) + para(run("kept"), ppr=f"<w:pPr><w:rPr>{five}</w:rPr></w:pPr>") + para(run("after")) + SECT)),
        "A paragraph end with five tracked changes: kept as it is, and not editable", ["before", "after"], constructs=["w:p"])

    # FF-019: prefixes that mean WordprocessingML in one place and something else on a run.
    add("27-two-meanings.docx", package(document(
        para('<w:r xmlns:a="urn:1"><w:t>cd</w:t></w:r>') + f'<w:p><w:r xmlns:a="{W}"></w:r></w:p>'
        + para('<w:r xmlns:ns0="urn:1"><w:t>ef</w:t></w:r>') + f'<w:p xmlns:ns0="{W}"><ns0:r><ns0:t>kept</ns0:t></ns0:r></w:p>' + para(run("end")) + SECT)),
        "Prefixes that are bound to WordprocessingML in one paragraph and to another namespace in others", ["cd", "ef", "end"], constructs=["w:p"])
    # FF-020: the locked control ends with something without text, in a container of its own.
    picture = "<w:r><w:drawing/></w:r>"
    inner = f'<w:sdt><w:sdtPr><w:id w:val="72"/></w:sdtPr><w:sdtContent>{picture}</w:sdtContent></w:sdt>'
    add("28-locked-nested.docx", package(document(
        f'<w:p><w:sdt><w:sdtPr><w:id w:val="71"/><w:lock w:val="contentLocked"/></w:sdtPr><w:sdtContent>{run("Old")}{inner}</w:sdtContent></w:sdt></w:p>'
        + para(run("end")) + SECT)),
        "A locked content control whose content ends with a picture in another control", ["Old", "end"], constructs=["w:sdt-read-only", "w:drawing"])

    good = files["01-plain-text.docx"][0]
    at = good.index(b"word/document.xml") + len("word/document.xml") + 12
    broken = bytearray(good)
    broken[at] ^= 0xFF
    add("90-corrupt.docx", bytes(broken), "01 with one byte of document.xml's compressed data flipped", None, "NL_E_FORMAT")
    add("91-truncated.docx", good[: len(good) * 2 // 3], "01 cut off after two thirds", None, "NL_E_FORMAT")
    cfb = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1" + bytes(504)
    add("92-encrypted.docx", cfb + "EncryptedPackage".encode("utf-16-le") + bytes(480),
        "Compound-file header with an EncryptedPackage stream name (not a real encrypted document)", None, "NL_E_UNSUPPORTED")
    add("93-legacy.doc", cfb + "WordDocument".encode("utf-16-le") + bytes(488),
        "Compound-file header with a WordDocument stream name (not a real .doc)", None, "NL_E_UNSUPPORTED")
    add("94-not-a-zip.docx", b"This is a text file with the wrong extension.\n", "Plain text named .docx", None, "NL_E_FORMAT")
    add("95-ascii-bytes.docx", package(document(para(run("caf\u00e9")) + SECT).replace('encoding="UTF-8"', 'encoding="US-ASCII"')),
        "A main part that is declared as US-ASCII and has other bytes", None, "NL_E_FORMAT")
    return files


def refused_commit():
    """A document in which one edit is refused at commit by the core itself (docs/BRIDGE.md, "A commit can be refused").

    The bookmark has 65,536 attributes, the most that the core's XML reader takes, and uses a name that only its paragraph
    declares. Joined to the paragraph before, it would have to declare the name itself: one attribute too many.
    """
    many = "".join(f' a{i}=""' for i in range(65_536 - 3))
    full = f'<w:bookmarkStart w:id="1" w:name="full" z:a=""{many}/><w:bookmarkEnd w:id="1"/>'
    return package(document(
        para(run("Join the next line to this one."))
        + f'<w:p xmlns:z="urn:z">{full}{run("The core refuses that, and changes nothing.")}</w:p>'
        + para(run("Every other edit works.")) + SECT))


def outputs():
    out = {ROOT / "refused-commit.docx": refused_commit()}
    manifest = ["# Generated by tests/corpus/build_corpus.py. Do not edit.", "version: 1",
                "provenance: synthetic, written for this repository by build_corpus.py; no third-party content",
                "license: same as the repository", "files:"]
    for name, (data, about, paragraphs, status, constructs) in build().items():
        out[DOCX / name] = data
        manifest += [f"  - path: docx/{name}", f"    description: {json.dumps(about)}",
                     f"    sha256: {hashlib.sha256(data).hexdigest()}", f"    bytes: {len(data)}",
                     f"    open_status: {status}", f"    constructs: {json.dumps(constructs)}"]
        if paragraphs is not None:
            manifest.append(f"    golden: ../golden/docx/{name}.json")
            golden = {"paragraphs": paragraphs, "constructs": constructs}
            out[GOLDEN / f"{name}.json"] = (json.dumps(golden, ensure_ascii=False, indent=1) + "\n").encode()
    out[ROOT / "manifest.yaml"] = ("\n".join(manifest) + "\n").encode()
    return out


def main():
    files = outputs()
    if "--check" in sys.argv:
        stale = [str(p) for p, data in files.items() if not p.exists() or p.read_bytes() != data]
        print("stale: " + ", ".join(stale) if stale else "corpus up to date")
        return 1 if stale else 0
    for path, data in files.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    print(f"wrote {len(files)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
