#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."

python3 - <<'PY'
import json
from pathlib import Path
root = Path('tests/calibration')
critics = sorted(p.stem for p in Path('critics').glob('*.md'))
fixtures = sorted(p.name for p in root.iterdir() if p.is_dir() and (p / 'known-good').is_dir())
assert len(critics) == 21, f'expected 21 critics, found {len(critics)}'
assert fixtures == critics, f'critic/fixture mismatch: critics={critics}, fixtures={fixtures}'
for critic in critics:
    for side in ('known-good', 'known-bad'):
        directory = root / critic / side
        for path in directory.rglob('*.json'):
            json.loads(path.read_text(encoding='utf-8'))
print(f'PASS: JSON parsed in known-good and known-bad fixtures for all {len(critics)} critics')
for asset in (root / 'icon-token/known-good/fixture.json',):
    data = json.loads(asset.read_text(encoding='utf-8'))
    for item in data['assets']:
        assert (asset.parent / item['path']).is_file(), f'{asset}: missing asset {item["path"]}'
        assert (asset.parent / item['provenance'].split('#', 1)[0]).is_file(), f'{asset}: missing provenance {item["provenance"]}'
print('PASS: icon asset and its relative provenance reference resolve inside fixture')
PY

for svg in tests/calibration/security-ip/known-{good,bad}/asset.svg tests/calibration/icon-token/known-good/document.svg; do
  xmllint --noout "$svg"
done
printf '%s\n' 'PASS: SVG files are well-formed XML'

cat > /tmp/nightlife-header-check.c <<'C'
#include "tests/calibration/bridge-abi/known-good/nightlife.h"
int main(void) { return (int)sizeof(nl_doc); }
C
clang -Wall -Werror -fsyntax-only -x c /tmp/nightlife-header-check.c -I.
clang++ -Wall -Werror -fsyntax-only -x c++ /tmp/nightlife-header-check.c -I.
printf '%s\n' 'PASS: bridge header compiles standalone as C and C++ with -Wall -Werror'

python3 tests/calibration/format-fidelity/build_fixture.py
python3 - <<'PY'
from pathlib import Path
import xml.etree.ElementTree as ET
import zipfile
root = Path('tests/calibration')
for package in root.glob('format-fidelity/known-*/saved-output.docx'):
    with zipfile.ZipFile(package) as z:
        names = set(z.namelist())
        assert '[Content_Types].xml' in names, f'{package}: missing content types'
        for name in names:
            if name.endswith('.xml'):
                ET.fromstring(z.read(name))
        assert 'word/document.xml' in names, f'{package}: missing document part'
print('PASS: known-good and known-bad DOCX archives opened and all contained XML parsed')
PY

python3 tests/calibration/contrast-visibility/check_contrast.py tests/calibration/contrast-visibility/known-good/tokens.json
if python3 tests/calibration/contrast-visibility/check_contrast.py tests/calibration/contrast-visibility/known-bad/tokens.json; then
  echo 'FAIL: seeded known-bad contrast fixture unexpectedly passed' >&2
  exit 1
else
  echo 'PASS: seeded known-bad contrast fixture is rejected'
fi
