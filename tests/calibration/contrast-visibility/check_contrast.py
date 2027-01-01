#!/usr/bin/env python3
"""Check every theme/state contrast sample and focus-ring width in fixture JSON."""
import json
import sys


def lum(h):
    h = h.lstrip('#')
    if len(h) != 6:
        raise ValueError('expected #RRGGBB')
    rgb = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    rgb = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in rgb]
    return sum(c * w for c, w in zip(rgb, (0.2126, 0.7152, 0.0722)))


def main(path):
    with open(path, encoding='utf-8') as f:
        data = json.load(f)
    samples = data.get('theme_states', [data])
    ok = True
    for sample in samples:
        a, b = lum(sample['background']), lum(sample['focus'])
        ratio = (max(a, b) + 0.05) / (min(a, b) + 0.05)
        width = sample['focus_width_px']
        passed = ratio >= 3 and width >= 2
        ok = ok and passed
        label = f"{sample.get('theme', 'default')}/{sample.get('state', 'default')}"
        print(f"{label}: contrast={ratio:.2f}:1 focus_width={width}px required=3:1_and_2px result={'PASS' if passed else 'FAIL'}")
    return 0 if ok else 1


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1]))
