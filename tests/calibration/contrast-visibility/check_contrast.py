#!/usr/bin/env python3
"""Compute WCAG 2.x contrast and focus-ring threshold from a fixture JSON."""
import json, sys

def lum(h):
    h=h.lstrip('#')
    if len(h)!=6: raise ValueError('expected #RRGGBB')
    rgb=[int(h[i:i+2],16)/255 for i in (0,2,4)]
    rgb=[c/12.92 if c<=0.04045 else ((c+0.055)/1.055)**2.4 for c in rgb]
    return sum(c*w for c,w in zip(rgb,(0.2126,0.7152,0.0722)))

def main(path):
    d=json.load(open(path)); a,b=lum(d['background']),lum(d['focus']); ratio=(max(a,b)+0.05)/(min(a,b)+0.05)
    ok=ratio>=3 and d['focus_width_px']>=2
    print(f"contrast={ratio:.2f}:1 focus_width={d['focus_width_px']}px required=3:1_and_2px result={'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1
if __name__=='__main__': raise SystemExit(main(sys.argv[1]))
