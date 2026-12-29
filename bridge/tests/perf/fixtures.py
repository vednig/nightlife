"""Seeded DOCX files of about 11, 101 and 202 core pages for the timing harness, and two extreme ones: a
paragraph of 1 MB, and 100,000 paragraphs of one letter.

usage: python3 -I fixtures.py DIR
Text with revision ids, proofing marks and language tags as Word writes them, a tenth of the runs bold
and a tenth italic, a 4 x 6 table every 40 paragraphs, one picture per ten pages. Made up here; not
committed, because they are large and the seed makes them again byte for byte.
"""
import io
import pathlib
import random
import struct
import sys
import zipfile
import zlib

W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
WML = "application/vnd.openxmlformats-officedocument.wordprocessingml."
WORDS = ("the a report plan of for in and with result budget review quarter market team office document change value "
         "between customer analysis draft schedule increase under section figure note summary because during growth "
         "answer process several important measure department following average").split()
DATE = (2026, 1, 1, 0, 0, 0)


def png(rng):
    rows = b"".join(b"\0" + bytes(rng.randrange(256) for _ in range(128 * 3)) for _ in range(128))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 128, 128, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def document(paragraphs, seed):
    rng = random.Random(seed)
    body, pictures = [], []
    for i in range(paragraphs):
        runs, left = [], rng.randint(40, 95)
        while left > 0:
            n = min(left, rng.randint(3, 14))
            left -= n
            look = rng.random()
            props = "<w:b/>" if look < 0.1 else "<w:i/>" if look < 0.2 else ""
            text = " ".join(rng.choice(WORDS) for _ in range(n)) + ("." if left == 0 else " ")
            runs.append(f'<w:r w:rsidRPr="00{rng.randrange(1 << 24):06X}"><w:rPr>{props}<w:lang w:val="en-US"/></w:rPr>'
                        f'<w:t xml:space="preserve">{text}</w:t></w:r>')
            if rng.random() < 0.1:
                runs.append('<w:proofErr w:type="spellStart"/>')
        if i % 100 == 50:
            pictures.append(png(rng))
            runs.append(f'<w:r><w:drawing><picture r:embed="rId{len(pictures) + 1}"/></w:drawing></w:r>')
        body.append(f'<w:p w:rsidR="00A{rng.randrange(1 << 20):05X}">{"".join(runs)}</w:p>')
        if i % 40 == 39:
            row = "<w:tr>" + "".join(f"<w:tc><w:p><w:r><w:t>{rng.choice(WORDS)}</w:t></w:r></w:p></w:tc>" for _ in range(6)) + "</w:tr>"
            body.append(f"<w:tbl>{row * 4}</w:tbl>")
    return package("".join(body), pictures)


def package(body, pictures=()):
    rel = f'<Relationship Id="rId1" Type="{R}/styles" Target="styles.xml"/>' + "".join(
        f'<Relationship Id="rId{i + 2}" Type="{R}/image" Target="media/image{i}.png"/>' for i in range(len(pictures)))
    relationships = '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
    parts = [
        ("[Content_Types].xml", '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
         '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
         '<Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/>'
         f'<Override PartName="/word/document.xml" ContentType="{WML}document.main+xml"/>'
         f'<Override PartName="/word/styles.xml" ContentType="{WML}styles+xml"/></Types>'),
        ("_rels/.rels", f'{relationships}<Relationship Id="rId1" Type="{R}/officeDocument" Target="word/document.xml"/></Relationships>'),
        ("word/document.xml", f'<w:document xmlns:w="{W}" xmlns:r="{R}"><w:body>{body}<w:sectPr><w:pgSz w:w="12240" w:h="15840"/>'
         '<w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr></w:body></w:document>'),
        ("word/_rels/document.xml.rels", f"{relationships}{rel}</Relationships>"),
        ("word/styles.xml", f'<w:styles xmlns:w="{W}"/>'),
    ] + [(f"word/media/image{i}.png", d) for i, d in enumerate(pictures)]
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in parts:
            info = zipfile.ZipInfo(name, DATE)
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    return out.getvalue()


if __name__ == "__main__":
    to = pathlib.Path(sys.argv[1])
    to.mkdir(parents=True, exist_ok=True)
    for pages, paragraphs in ((11, 98), (101, 912), (202, 1826)):
        (to / f"perf-{pages:03}p.docx").write_bytes(document(paragraphs, 20260101 + pages))
    rng = random.Random(7)
    words = " ".join(rng.choice(WORDS) for _ in range(160_000))[:1_024_000]
    (to / "perf-long.docx").write_bytes(package(f'<w:p><w:r><w:t xml:space="preserve">{words}</w:t></w:r></w:p>'))
    (to / "perf-many.docx").write_bytes(package("<w:p><w:r><w:t>a</w:t></w:r></w:p>" * 100_000))
