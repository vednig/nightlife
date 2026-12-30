"""Files built to exhaust a reader (reports/round-1/security-ip.json, performance.json).

usage: python3 -I tests/corpus/hostile.py DIR
Small on disk, large in effect; made on demand and not committed. bridge/tests/limits.py runs them.
"""
import io
import pathlib
import sys
import zipfile

W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
CT = "http://schemas.openxmlformats.org/package/2006/content-types"
MAIN = "application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"
RELS = (
    '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" '
    'Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>'
    "</Relationships>"
)


SETTINGS = "application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml"


def document(body):
    return f'<w:document xmlns:w="{W}"><w:body>{body}</w:body></w:document>'


def package(body, extra=(), overrides="", main=None, part="word/document.xml"):
    types = (
        f'<Types xmlns="{CT}"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
        f'<Default Extension="xml" ContentType="application/xml"/><Override PartName="/{part}" ContentType="{MAIN}"/>'
        f"{overrides}</Types>"
    )
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in [
            ("[Content_Types].xml", types),
            ("_rels/.rels", RELS.replace("word/document.xml", part)),
            (part, main or document(body)),
            *extra,
        ]:
            info = zipfile.ZipInfo("x", (2024, 1, 1, 0, 0, 0))
            info.filename = name  # past ZipInfo's own cleaning of names
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    return out.getvalue()


def files():
    text = "<w:p><w:r><w:t>a</w:t></w:r></w:p>"
    declarations = "".join(f' xmlns:p{i}="urn:{i}"' for i in range(4000))
    yield "sec01-declarations", package(f'<w:p{declarations}>' + '<w:r><w:br w:type="page"/></w:r>' * 100_000 + "</w:p>")
    few = "".join(f' xmlns:p{i}="urn:{i}"' for i in range(30))
    yield "sec01-few-declarations", package(f'<w:p{few}>' + '<w:r><w:br w:type="page"/></w:r>' * 100_000 + "</w:p>")
    yield "sec02-paragraphs-4m", package("<w:p/>" * 4_194_304)
    yield "sec02-paragraphs-10m", package("<w:p/>" * 10_485_760)
    yield "sec02-paragraphs-400k", package("<w:p/>" * 400_000)
    big = "<x>" + " " * 63_000_000 + "</x>"
    yield "sec02-big-parts", package(text, [(f"word/settings{i}.xml", big) for i in range(15)])
    yield "sec03-names", package("".join(f"<x{i}/>" for i in range(640_000)))
    yield "perf002-names-100k", package("<w:p>" + "".join(f"<w:x{i}/>" for i in range(100_000)) + "<w:r><w:t>a</w:t></w:r></w:p>")
    yield "perf002-names-200k", package("<w:p>" + "".join(f"<w:x{i}/>" for i in range(200_000)) + "<w:r><w:t>a</w:t></w:r></w:p>")
    yield "sec04-overrides", package(
        text, [(f"e/{i}.bin", b"") for i in range(16_000)],
        "".join(f'<Override PartName="/n/{i}" ContentType="x"/>' for i in range(20_000)),
    )
    yield "sec05-runs-200k", package("<w:p>" + "<w:r><w:t>abcdefgh</w:t></w:r>" * 200_000 + "</w:p>")
    yield "perf003-runs-40k", package("<w:p>" + '<w:r><w:t xml:space="preserve">ab </w:t></w:r>' * 40_000 + "</w:p>")
    yield "ba01-spaces-2m", package('<w:p><w:r><w:t xml:space="preserve">a' + " " * 2_000_000 + "</w:t></w:r></w:p>")
    yield "deep-nesting", package("<w:p>" + "<w:ins>" * 200_000 + "</w:ins>" * 200_000 + "</w:p>")
    for i, name in enumerate(["../../evil", "/abs/evil2", "word\\..\\..\\evil3", "word/Document.xml", "word/./document.xml",
                              "word//document.xml", "word/a%2fb.xml", "word/evil.",
                              "word/.. /x", "word/x\n.xml", "C:/evil", "word/" + "n" * 300]):
        yield f"sec06-name-{i}", package(text, [(name, "x")])
    # reports/round-2/security-ip-core.json
    for name, size, children in [("sec11-prefix-100k", 100_000, "<x/>" * 100_000), ("sec11-prefix-10k", 10_000, "<x/>" * 20_000),
                                 ("sec11-prefix-tabs", 3000, None)]:
        q = "q" * size
        inner = children or f"<{q}:t>" + "\t" * 1_000_000 + f"</{q}:t>"
        yield name, package("", main=f'<{q}:document xmlns:{q}="{W}"><{q}:body><{q}:p><{q}:r>{inner}</{q}:r></{q}:p></{q}:body></{q}:document>')
    for name, size, piece, count in [("sec12-comments-20k", 200_000, "<!---->", 20_000), ("sec12-comments-10k", 100_000, "<!---->", 10_000),
                                     ("sec12-instructions-10k", 100_000, "<?x?>", 10_000)]:
        yield name, package(f'<w:p><w:r><w:rPr><w:rStyle w:val="{"s" * size}"/></w:rPr>{piece * count}<w:t>a</w:t></w:r></w:p>')
    for name, size in [("sec04-type-8m", 8_000_000), ("sec04-type-60m", 60_000_000)]:
        yield name, package("<w:p/>", [(f"e/{i}.bin", b"") for i in range(19_990)], f'<Default Extension="bin" ContentType="{"q" * size}"/>')
    for name, part in [("sec13-long-name-settings", "word/" + "s" * 65_000 + ".xml"), ("sec13-settings", "word/settings.xml")]:
        yield name, package("<w:p/>", [(part, "<x>" + "<trackRevisions/>" * 3_900_000 + "</x>")], f'<Override PartName="/{part}" ContentType="{SETTINGS}"/>')
    for name, part in [("sec13-long-name-blocks", "word/" + "m" * 60_000 + ".xml"), ("sec13-blocks", "word/main.xml")]:
        yield name, package("<x/>" * 3_900_000 + "<w:p/>", part=part)
    styled = '<w:r><w:rPr><w:b/></w:rPr><w:t>' + "a" * 400 + "</w:t></w:r><w:r><w:t>" + "a" * 400 + "</w:t></w:r>"
    yield "sec14-insertion-long", package(f'<w:p><w:ins w:id="1">{styled * 20_000}</w:ins></w:p>')
    yield "sec14-insertion-many", package('<w:p><w:ins w:id="1">' + styled.replace("a" * 400, "aaaa") * 200_000 + "</w:ins></w:p>")
    # As much of it as one paragraph may hold.
    yield "sec14-insertion-fits", package('<w:p><w:ins w:id="1">' + styled.replace("a" * 400, "aaaa") * 5_000 + "</w:ins></w:p>")
    yield "sec15-empty-200k", package(text + "<w:p/>" * 200_000)
    yield "sec02-proof-4m", package("<w:p>" + "<w:proofErr/>" * 3_999_900 + "<w:r><w:t>a</w:t></w:r></w:p>")
    yield "sec02-tables-3900k", package("<w:tbl/>" * 3_900_000)
    yield "sec02-letters-500k", package(text * 500_000)
    yield "sec02-letters-200k", package(text * 200_000)
    yield "sec02-text-16m", package("<w:p><w:r><w:t>" + "a" * 16_777_216 + "</w:t></w:r></w:p>")
    yield "sec02-drawings-1m", package("<w:p>" + "<w:r><w:drawing/></w:r>" * 1_000_000 + "</w:p>")
    yield "sec02-anchors-2m", package("<w:p><w:r>" + "<w:sym/>" * 2_000_000 + "</w:r></w:p>")
    drawing = '<w:r><w:drawing><a n="0123456789012345678901234567890123456789"/></w:drawing></w:r>'
    yield "sec16-drawings-200k", package(f"<w:p>{drawing * 200_000}<w:r><w:t>a</w:t></w:r></w:p>")
    yield "sec16-drawings-fit", package(f"<w:p>{drawing * 8_000}<w:r><w:t>a</w:t></w:r></w:p>")
    yield "sec16-text-6m", package("<w:p><w:r><w:t>" + "a" * 6_000_000 + "</w:t></w:r></w:p>")
    yield "sec16-text-2m", package("<w:p><w:r><w:t>" + "a" * 2_000_000 + "</w:t></w:r></w:p>")
    word = "<w:r><w:t>abcdef</w:t></w:r>"
    yield "sec17-style-1m", package(f'<w:p><w:pPr><w:pStyle w:val="{"s" * 1_000_000}"/></w:pPr>{word}</w:p>')
    yield "sec17-alias-1m", package(
        f'<w:p><w:sdt><w:sdtPr><w:alias w:val="{"s" * 1_000_000}"/></w:sdtPr><w:sdtContent>{word}</w:sdtContent></w:sdt></w:p>')
    frame = len(document(text))
    yield "sec18-part-64m", package(text + "<!--" + "c" * (67_108_864 - frame - 7) + "-->")
    yield "sec18-nodes-4m", package("<w:p><w:r><w:t>ab</w:t></w:r>" + "<w:proofErr/>" * 3_999_970 + "</w:p>")
    yield "sec18-paragraphs-500k", package("<w:p/>" * 500_000)
    yield "sec18-paragraphs-300k", package("<w:p/>" * 300_000)
    # Longer when written than in memory.
    yield "sec18-ampersands-2m", package("<w:p><w:r><w:t>" + "&#38;" * 2_000_000 + "</w:t></w:r></w:p>")
    # reports/round-3/security-ip-core.json
    fat = '<w:r><w:rPr><w:rStyle w:val="' + "s" * 100_000 + '"/></w:rPr>' + "<w:sym/>" * 10 + "<w:t>abcd</w:t></w:r>"
    yield "sec21-fat-runs", package(f"<w:p>{fat * 245}</w:p>")
    yield "sec21-fat-paragraphs", package(f"<w:p>{fat}</w:p>" * 245)
    # The same without anything that saving has to repeat.
    lean = "".join(fat.replace("<w:sym/>", "").replace("sss", f"{i:03}", 1) for i in range(245))
    yield "sec21-fat-fits", package(f"<w:p>{lean}</w:p>")
    # reports/round-3/security-ip-core-targeted.json
    yield "sec28-beside-fat", package(f"<w:p><w:r><w:t>hello ordinary paragraph</w:t></w:r></w:p><w:p>{fat * 255}</w:p>")
    # reports/round-3/security-ip-core-targeted-2.json: a huge start tag of the root, and one just below the limit.
    line = "<w:p><w:r><w:t>hello</w:t></w:r></w:p>" * 3
    root = f'<w:document xmlns:w="{W}" xmlns:x="urn:x" x:a="'
    yield "sec32-root60", package("", main=f'{root}{"s" * 62_000_000}"><w:body>{line}</w:body></w:document>')
    yield "sec32-rootfat100", package("", main=f'{root}{"s" * 52_000_000}"><w:body>{line}<w:p>{fat * 100}</w:p></w:body></w:document>')
    yield "sec32-body60", package("", main=f'<w:document xmlns:w="{W}"><w:body a="{"s" * 62_000_000}">{line}</w:body></w:document>')
    yield "sec32-root-fits", package("", main=f'{root}{"s" * 261_000}"><w:body>{line}</w:body></w:document>')
    names = "".join(f' xmlns:q{i}="u"' for i in range(16_000))
    yield "sec32-names-fit", package("", main=f'<w:document xmlns:w="{W}"{names}><w:body>{line}</w:body></w:document>')
    yield "sec22-scopes", package("".join(
        "<w:p><w:hyperlink" + "".join(f' xmlns:p{k}="{i}"' for k in range(32)) + "></w:hyperlink></w:p>" for i in range(110_000)))
    wrong = ('<w:proofErr w:type="spellStart"/><w:r w:rsidR="00A1B2C3"><w:rPr><w:rFonts w:ascii="Calibri" w:hAnsi="Calibri"/></w:rPr>'
             '<w:t>wrod</w:t></w:r><w:proofErr w:type="spellEnd"/>')
    line = '<w:r><w:t xml:space="preserve"> and some ordinary sentence text that fills the line. </w:t></w:r>'
    yield "sec23-proof-5000", package(
        f'<w:p w:rsidR="00A1B2C3"><w:pPr><w:pStyle w:val="Normal"/></w:pPr>{line}{wrong}{line}{wrong}{line}</w:p>' * 5000)
    picture = '<w:r><w:drawing><x:inline xmlns:x="urn:x"><x:docPr descr="' + "alt text. " * 150 + '"/></x:inline></w:drawing></w:r>'
    yield "sec23-pictures-1800", package(f"<w:p>{picture}{line}</w:p>" * 1800)
    yield "sec24-text-7m", package("<w:p><w:r><w:t>" + "a" * 7_000_000 + "</w:t></w:r></w:p>")
    # reports/round-3/format-fidelity.json: what the corrections have to hold for each element.
    names = "".join(f' xmlns:p{i}="urn:{i}"' for i in range(32))
    odd = '<w:ins p1:a=""/>' * 2_500_000
    yield "ff18-ends-odd", package(f"<w:p><w:pPr><w:rPr{names}>{odd}</w:rPr></w:pPr></w:p>{text}")
    yield "ff18-ends-many", package(f'<w:p><w:pPr><w:rPr{names}>{"<w:ins/>" * 1_000_000}</w:rPr></w:pPr></w:p>{text}')
    end = "".join(f"<w:{kind} p1:a='' p31:b=''/>" for kind in ("ins", "del", "moveFrom", "moveTo"))
    yield "ff18-ends-each", package(f"<w:p><w:pPr><w:rPr{names}>{end}</w:rPr></w:pPr></w:p>" * 25_000)
    yield "ff16-runs", package("".join(f'<w:p><w:r xmlns:z="{i}"><w:rPr><z:a/></w:rPr><w:t>a</w:t></w:r></w:p>' for i in range(150_000)))
    for name, flag in [("ff14-locked", '<w:lock w:val="contentLocked"/>'), ("ff14-prompts", "<w:showingPlcHdr/>")]:
        control = f"<w:sdt><w:sdtPr>{flag}</w:sdtPr><w:sdtContent><w:r><w:t>b</w:t></w:r></w:sdtContent></w:sdt>"
        yield name, package(f"<w:p><w:r><w:t>a</w:t></w:r>{control * 40_000}</w:p>")
        start, end = control.split("<w:r><w:t>b</w:t></w:r>")
        inside = "<w:r><w:t>b</w:t><w:sym/></w:r>" * 20_000
        yield name + "-deep", package(f"<w:p><w:r><w:t>a</w:t></w:r>{start * 60}{inside}{end * 60}</w:p>")
    yield "ff13-spaces", package("", main=f'<w:document xmlns:w="{W}" xml:space="preserve"><w:body><w:p>'
                                 + '<w:r xml:space="default"><w:t> a </w:t></w:r><w:r><w:t> b </w:t></w:r>' * 40_000 + "</w:p></w:body></w:document>")
    yield "ff15-ascii", package("", main=f'<?xml version="1.0" encoding="us-ascii"?><w:document xmlns:w="{W}"><w:body><w:p><w:r><w:t>'
                                + "&#233;" * 1_500_000 + "</w:t></w:r></w:p></w:body></w:document>")
    # reports/round-3/format-fidelity-targeted.json: prefixes with two meanings. Their edits are checked with the whole document.
    torn = f'<w:p><w:r xmlns:a="urn:1"><w:t>a</w:t></w:r></w:p><w:p xmlns:a="{W}"/>'
    yield "ff19-large", package(torn + text * 100_000)
    yield "ff19-many", package(text + "".join(f'<w:p><w:r xmlns:a{i}="urn:1"/><w:r xmlns:a{i}="{W}"/></w:p>' for i in range(100_000)))
    yield "ff19-fits", package(text + "".join(f'<w:p><w:r xmlns:a{i}="urn:1"/><w:r xmlns:a{i}="{W}"/></w:p>' for i in range(5_000)))
    # Scanning costs that grow with the square of something.
    yield "nested-names", package("<w:p>" + "".join(f'<a xmlns:p{i}="u">' for i in range(20_000)) + "<w:x/>" + "</a>" * 20_000 + "<w:r><w:t>a</w:t></w:r></w:p>")
    # Joined with the paragraph before, every run may have to declare what the containers declared.
    chain = "".join(f'<w:ins xmlns:p{i}="urn:{i}">' for i in range(30))
    yield "joined-names", package(f'{text}<w:p xmlns:z="urn:z">{chain}{"<w:r><p1:x/><w:t>a</w:t></w:r>" * 4_000}{"</w:ins>" * 30}</w:p>')
    yield "root-names", package(text, main=f'<w:document xmlns:w="{W}"' + "".join(f' xmlns:q{i}="{W}"' for i in range(100_000)) + f"><w:body>{text}</w:body></w:document>")


if __name__ == "__main__":
    to = pathlib.Path(sys.argv[1])
    to.mkdir(parents=True, exist_ok=True)
    for name, data in files():
        (to / f"{name}.docx").write_bytes(data)
