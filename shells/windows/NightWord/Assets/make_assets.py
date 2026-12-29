#!/usr/bin/env python3
"""Create original indigo NightWord monogram PNG assets using only stdlib."""
import struct,zlib
from pathlib import Path

def png(path,size):
    rows=[]
    for y in range(size):
        row=bytearray([0])
        for x in range(size):
            # rounded indigo square with a geometric white N, authored as pixel math
            edge=min(x,y,size-1-x,size-1-y)
            inside=edge>=size*.08 or (x-size*.5)**2+(y-size*.5)**2 < (size*.5)**2
            rgb=(50,44,131) if inside else (0,0,0)
            nx=x/size; ny=y/size
            n=(.30<nx<.40 and .25<ny<.75) or (.60<nx<.70 and .25<ny<.75) or (.38<=nx<=.62 and abs(ny-(.25+(nx-.38)))<.055)
            if n and inside: rgb=(255,255,255)
            row.extend((*rgb,255))
        rows.append(bytes(row))
    def chunk(tag,data):return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data)&0xffffffff)
    raw=b''.join(rows)
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',size,size,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
for name,size in [('Logo.png',150),('SmallLogo.png',44),('StoreLogo.png',50),('WideLogo.png',310)]:png(Path(__file__).parent/name,size)
