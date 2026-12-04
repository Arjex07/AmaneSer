#!/usr/bin/env python3
"""Dibuja texto leyendo las cabeceras de fuente igual que hace el firmware.

Existe porque el error anterior —bitmapOffset emitido en bits en vez de bytes—
pasó las cuatro comprobaciones del proyecto y solo se vio al cargarlo en el
reloj. Esto rasteriza desde el .h, no desde la TTF ni desde memoria, así que
falla aquí lo que fallaría allí.

    python3 tools/preview_font.py            # -> tools/fonts/preview.png
"""
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FONTS = ROOT / "include" / "fonts"
OUT = ROOT / "tools" / "fonts" / "preview.png"

SAMPLE = "AmaneSer 12:34 Nexo"


def load(path):
    t = path.read_text()
    arr = t[t.index("Bitmaps[]"):t.index("Glyphs[]")]
    data = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", arr)]
    gl = t[t.index("Glyphs[]"):t.index("GFXfont")]
    rows = re.findall(r"\{\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),"
                      r"\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\s*\}", gl)
    first = int(re.search(r"0x([0-9A-Fa-f]{2}), 0x[0-9A-Fa-f]{2}, (\d+)",
                          t[t.index("GFXfont"):]).group(1), 16)
    yadv = int(re.search(r"0x[0-9A-Fa-f]{2}, 0x[0-9A-Fa-f]{2}, (\d+)",
                         t[t.index("GFXfont"):]).group(1))
    glyphs = {first + i: tuple(map(int, r)) for i, r in enumerate(rows)}
    return data, glyphs, yadv


def draw(px, width, data, glyphs, text, ox, oy):
    """Recorre los bits igual que LovyanGFX: &bitmap[offset], máscara 0x80."""
    cursor = ox
    for ch in text:
        g = glyphs.get(ord(ch))
        if not g:
            continue
        off, w, h, adv, xo, yo = g
        end = off + (w * h + 7) // 8
        if end > len(data):
            raise RuntimeError(f"'{ch}' se sale del array ({end} > {len(data)})")
        for i in range(w * h):
            if (data[off + (i >> 3)] >> (7 - (i & 7))) & 1:
                x, y = cursor + xo + (i % w), oy + yo + (i // w)
                if 0 <= x < width:
                    px[y][x] = 255
        cursor += adv
    return cursor


def png(path, px, w, h):
    raw = b"".join(b"\x00" + bytes(row) for row in px)
    def chunk(tag, body):
        c = tag + body
        return struct.pack(">I", len(body)) + c + struct.pack(">I", zlib.crc32(c))
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b""))


def main():
    roles = ["Display", "Numeric", "Title", "Label", "Caption"]
    loaded = []
    for r in roles:
        p = FONTS / f"Jost_{r}.h"
        if not p.exists():
            print(f"falta {p}")
            return 1
        loaded.append((r, *load(p)))

    W = 466
    H = sum(y + 12 for _, _, _, y in loaded) + 20
    px = [[0] * W for _ in range(H)]

    y = 10
    print(f"{'rol':10} {'altura':>7} {'ancho del texto':>16}")
    print("-" * 36)
    for role, data, glyphs, yadv in loaded:
        end = draw(px, W, data, glyphs, SAMPLE, 8, y + yadv - yadv // 5)
        print(f"{role:10} {yadv:7} {end - 8:16}")
        y += yadv + 12

    png(OUT, px, W, H)
    print(f"\n-> {OUT.relative_to(ROOT)}  ({W}x{H})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
