"""Round-trip every readable corpus file through the C ABI and compare with the standard library only.

usage: python3 -I roundtrip.py ROUNDTRIP_BINARY CORPUS_DIR SCRATCH_DIR

Saved unedited: same parts in the same order, all bytes equal, and the main part equal as canonical XML.
Edited (text inserted in the first paragraph): every other part is still byte-identical, and the text of
the main part differs by exactly the inserted text, with every other element still there."""
import collections, io, pathlib, subprocess, sys, zipfile
import xml.etree.ElementTree as ET

W = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
MARK = "Inserted é "


def parts(path):
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None, f"{path}: bad CRC"
        return [(i.filename, z.read(i)) for i in z.infolist()]


def canonical(data):
    return ET.canonicalize(from_file=io.BytesIO(data))


def shape(data):
    root = ET.fromstring(data)
    text = "".join(e.text or "" for e in root.iter() if e.tag in (W + "t", W + "delText", W + "instrText"))
    return text, collections.Counter(e.tag for e in root.iter())


def main():
    tool, corpus, scratch = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    files = [f for f in sorted(corpus.iterdir()) if f.name[0] in "01"]
    assert len(files) >= 8
    total = 0
    for f in files:
        before = parts(f)
        same, edited = scratch / f"rt-{f.name}", scratch / f"ed-{f.name}"
        subprocess.run([tool, f, same], check=True)
        subprocess.run([tool, f, edited, MARK], check=True)
        after, ed = parts(same), parts(edited)
        assert [n for n, _ in before] == [n for n, _ in after] == [n for n, _ in ed], f"{f.name}: parts differ"
        changed = [n for (n, a), (_, b) in zip(before, after) if a != b]
        assert not changed, f"{f.name}: saved unedited, but changed: {changed}"
        for (n, a), (_, b) in zip(before, after):
            if n.endswith((".xml", ".rels")):
                assert canonical(a) == canonical(b), f"{f.name}: {n}"
        changed = [(n, a, b) for (n, a), (_, b) in zip(before, ed) if a != b]
        assert len(changed) == 1, f"{f.name}: an edit changed {[c[0] for c in changed]}"
        (old_text, old), (new_text, new) = shape(changed[0][1]), shape(changed[0][2])
        assert new_text.replace(MARK, "", 1) == old_text and MARK in new_text, f"{f.name}: text"
        lost = old - new
        assert not lost, f"{f.name}: the edit lost {dict(lost)}"
        total += len(before)
        same.unlink()
        edited.unlink()
    print(f"roundtrip: {len(files)} files, {total} parts byte-identical when saved unedited; "
          "an edit changes only the main part and loses no element")


main()
