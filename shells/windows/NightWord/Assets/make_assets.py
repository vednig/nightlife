#!/usr/bin/env python3
"""Draws NightWord's icon, a white N on an indigo rounded square, and writes it as PNG. Standard library only."""
import struct
import zlib
from pathlib import Path

INDIGO, WHITE = (50, 44, 131), (255, 255, 255)
SAMPLES = 4  # per axis and pixel, for smooth edges


def in_square(x, y, radius=0.2):
    """Rounded square over 0..1 with a small margin around it."""
    x, y = abs(x - 0.5) / 0.96, abs(y - 0.5) / 0.96
    if x > 0.5 or y > 0.5:
        return False
    corner = 0.5 - radius
    return x <= corner or y <= corner or (x - corner) ** 2 + (y - corner) ** 2 <= radius**2


def in_letter(x, y):
    if not 0.27 <= y <= 0.73 or not 0.29 <= x <= 0.71:
        return False
    # Two stems and the diagonal between their outer corners.
    left = 0.29 + (y - 0.27) / 0.46 * 0.30
    return x <= 0.40 or x >= 0.60 or left <= x <= left + 0.12


def png(name, width, height):
    size = min(width, height)
    left, top = (width - size) / 2, (height - size) / 2
    rows = bytearray()
    for py in range(height):
        rows.append(0)
        for px in range(width):
            square = letter = 0
            for i in range(SAMPLES * SAMPLES):
                x = (px - left + (i % SAMPLES + 0.5) / SAMPLES) / size
                y = (py - top + (i // SAMPLES + 0.5) / SAMPLES) / size
                if in_square(x, y):
                    square += 1
                    letter += in_letter(x, y)
            mix = letter / square if square else 0
            rows.extend(round(a + (b - a) * mix) if square else 0 for a, b in zip(INDIGO, WHITE))
            rows.append(round(255 * square / SAMPLES**2))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    Path(__file__).with_name(name).write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b"")
    )


png("Logo.png", 150, 150)
png("SmallLogo.png", 44, 44)
png("StoreLogo.png", 50, 50)
png("WideLogo.png", 310, 150)
