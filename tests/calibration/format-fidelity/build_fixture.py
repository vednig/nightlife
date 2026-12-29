from pathlib import Path
import zipfile
BASE=Path(__file__).parent
for label in ("known-bad","known-good"):
    src=BASE/label/"source"
    out=BASE/label/"saved-output.docx"
    with zipfile.ZipFile(out,"w",zipfile.ZIP_DEFLATED) as z:
        for p in sorted(src.rglob("*")):
            if not p.is_file(): continue
            data=p.read_bytes()
            # The bad saved file silently omits both the table and footnote parts.
            if label == "known-bad" and p.name in {"document.xml", "footnotes.xml"}:
                if p.name == "document.xml": data=data.replace(b'<w:tbl><w:tr><w:tc><w:p><w:r><w:t>KEEP TABLE</w:t></w:r></w:p></w:tc></w:tr></w:tbl>', b'')
                else: continue
            info = zipfile.ZipInfo(p.relative_to(src).as_posix(), date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            z.writestr(info, data)
