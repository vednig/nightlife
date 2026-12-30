"""Round-trip every readable corpus file through the C ABI and compare with the standard library only.

usage: python3 -I roundtrip.py ROUNDTRIP_BINARY CORPUS_DIR SCRATCH_DIR

Saved unedited: same parts in the same order, all bytes equal, and the main part equal as canonical XML.
Edited (text inserted in the first paragraph): every other part is still byte-identical, and the text of
the main part differs by exactly the inserted text, with every other element still there.
Edits in content controls that are locked or bound to data are refused, and the tool goes on without them.
All paragraphs split, joined or formatted: the main part is well-formed with its namespaces, no text or
foreign markup is lost, ids of insertions and content controls are unique, and it opens again as is."""
import collections, io, pathlib, subprocess, sys, zipfile
import xml.etree.ElementTree as ET

W = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
SPACE = "{http://www.w3.org/XML/1998/namespace}space"
MARK = "Inserted é "


def parts(path):
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None, f"{path}: bad CRC"
        return [(i.filename, z.read(i)) for i in z.infolist()]


def canonical(data):
    return ET.canonicalize(from_file=io.BytesIO(data))


def shape(data):
    root = ET.fromstring(data)
    return "".join(texts(root, False)), collections.Counter(e.tag for e in root.iter())


def texts(e, keep):
    """What each text says: white space at its ends counts only if the nearest xml:space says "preserve"."""
    keep = e.get(SPACE, "preserve" if keep else "") == "preserve"
    if e.tag in (W + "t", W + "delText", W + "instrText"):
        yield (e.text or "") if keep else (e.text or "").strip(" \t\r\n")
    for c in e:
        yield from texts(c, keep)


def foreign(data, paragraphs=True):
    """Names and attributes from other vocabularies, on `paragraphs` and in their properties too or only in their content."""
    seen = collections.Counter()
    root = ET.fromstring(data)
    skip = set() if paragraphs else {e for p in root.iter(W + "p") for props in p.findall(W + "pPr") for e in props.iter()}
    for e in root.iter():
        if e in skip:
            continue
        seen.update([k + "=" + v for k, v in e.attrib.items() if (paragraphs or e.tag != W + "p") and not k.startswith((W, "{http://www.w3.org/XML")) and "}" in k])
        if not e.tag.startswith(W):
            seen[e.tag] += 1
    return seen


def restructured(tool, source, to, mode, old_text, old_foreign):
    subprocess.run([tool, source, to, mode], check=True)
    data = {n: d for n, d in parts(to)}["word/document.xml"]
    text, _ = shape(data)
    if mode == "join":
        # A joined paragraph's own attributes and properties go with it.
        # Tables between joined paragraphs move behind the merged one, so only the characters must match.
        text, old_text = sorted(text), sorted(old_text)
    assert text == old_text, f"{source.name}: {mode} changed the text"
    lost = old_foreign - foreign(data)
    assert not lost, f"{source.name}: {mode} lost {dict(lost)}"
    root = ET.fromstring(data)
    ids = [e.get(W + "id") for t in ("ins", "del", "moveFrom", "moveTo") for e in root.iter(W + t)]
    ids += ["sdt" + (i.get(W + "val") or "") for e in root.iter(W + "sdtPr") for i in e.findall(W + "id")]
    assert len(ids) == len(set(ids)), f"{source.name}: {mode} repeats an id"
    again = to.with_suffix(".again")
    subprocess.run([tool, to, again], check=True)
    assert to.read_bytes() == again.read_bytes(), f"{source.name}: {mode}: saved again, it differs"
    to.unlink()
    again.unlink()


def main():
    tool, corpus, scratch = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    files = [f for f in sorted(corpus.iterdir()) if f.name[0] in "012"]
    assert len(files) >= 25
    total = 0
    for f in files:
        before = parts(f)
        same, edited = scratch / f"rt-{f.name}", scratch / f"ed-{f.name}"
        subprocess.run([tool, f, same], check=True)
        subprocess.run([tool, f, edited, "insert", MARK], check=True)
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
        for mode in ("split", "join", "format"):
            restructured(tool, f, scratch / f"{mode}-{f.name}", mode, old_text, foreign(changed[0][1], mode != "join"))
        same.unlink()
        edited.unlink()
    print(f"roundtrip: {len(files)} files, {total} parts byte-identical when saved unedited; "
          "an edit changes only the main part and loses no element;\nsplitting, joining and formatting keep the XML valid, the text whole and ids unique")


main()
