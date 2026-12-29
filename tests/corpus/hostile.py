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


def package(body, extra=(), overrides=""):
    types = (
        f'<Types xmlns="{CT}"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
        f'<Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="{MAIN}"/>'
        f"{overrides}</Types>"
    )
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in [
            ("[Content_Types].xml", types),
            ("_rels/.rels", RELS),
            ("word/document.xml", f'<w:document xmlns:w="{W}"><w:body>{body}</w:body></w:document>'),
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
                              "word//document.xml", "word/a%2fb.xml", "word/evil."]):
        yield f"sec06-name-{i}", package(text, [(name, "x")])


if __name__ == "__main__":
    to = pathlib.Path(sys.argv[1])
    to.mkdir(parents=True, exist_ok=True)
    for name, data in files():
        (to / f"{name}.docx").write_bytes(data)
