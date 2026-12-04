#!/usr/bin/env python3
"""Convierte una TTF en cabeceras de fuente para LovyanGFX.

Genera el formato Adafruit GFXfont —mapa de bits empaquetado por bits, tabla de
glifos y first/last/yAdvance— que es el mismo que usan las fuentes incluidas en
M5GFX (ver FreeSans12pt7b.h). No hay conversor en el sistema, así que este script
es el que produce las cabeceras de Jost*.

En lugar de fijar un tamaño en puntos a ojo, busca el que da la altura de línea
pedida: los cinco roles tipográficos del sistema son alturas de línea concretas
(89, 55, 34, 21, 13) y así cada uno usa su tamaño nativo, sin escalado.

    tools/.venv/bin/python tools/make_font.py
"""
import sys
from pathlib import Path

import freetype

ROOT = Path(__file__).resolve().parent.parent
TTF = ROOT / "tools" / "fonts" / "Jost.ttf"
OUT = ROOT / "include" / "fonts"

FIRST, LAST = 0x20, 0x7E
DPI = 141

# rol -> (altura de línea buscada, peso del eje wght)
ROLES = {
    "Hero":    (144, 400),
    "Display": (89, 400),
    "Numeric": (55, 400),
    "Title":   (34, 400),
    "Label":   (21, 500),
    "Caption": (13, 500),
}


def face_at(weight, pt):
    face = freetype.Face(str(TTF))
    try:
        face.set_var_design_coords([weight])
    except Exception:
        pass  # fuente estática: se usa tal cual
    face.set_char_size(int(pt * 64), 0, DPI, DPI)
    return face


def line_height(face):
    return face.size.height >> 6


def find_size(weight, target):
    """Busca el tamaño en puntos cuya altura de línea sea la pedida."""
    best, best_err = None, None
    lo, hi = 1.0, 120.0
    for _ in range(60):
        mid = (lo + hi) / 2
        h = line_height(face_at(weight, mid))
        err = abs(h - target)
        if best_err is None or err < best_err:
            best, best_err = mid, err
        if h < target:
            lo = mid
        else:
            hi = mid
    return best, line_height(face_at(weight, best))


def convert(name, weight, target):
    pt, height = find_size(weight, target)
    face = face_at(weight, pt)

    bitmaps, glyphs, expected = [], [], {}
    for code in range(FIRST, LAST + 1):
        face.load_char(chr(code),
                       freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO)
        bm = face.glyph.bitmap
        if bm.pixel_mode != freetype.FT_PIXEL_MODE_MONO:
            raise RuntimeError(f"freetype no devolvio 1 bit para 0x{code:02X}")
        w, h = bm.width, bm.rows

        # bitmapOffset va en BYTES y cada glifo arranca en frontera de byte:
        # LovyanGFX hace &bitmap[bitmapOffset] y empieza a leer con mask 0x80.
        # Emitirlo en bits y encadenar los glifos sin alinear hacia que cada uno
        # se leyera del sitio equivocado, con el desplazamiento equivocado y,
        # en las fuentes grandes, muy por detras del final del array.
        offset = len(bitmaps)
        bits = []
        for y in range(h):
            row = bm.buffer[y * bm.pitch:(y + 1) * bm.pitch]
            for x in range(w):
                bits.append((row[x >> 3] >> (7 - (x & 7))) & 1)
        expected[code] = (w, h, bits[:])
        for i in range(0, len(bits), 8):
            chunk = bits[i:i + 8]
            byte = 0
            for b in chunk:
                byte = (byte << 1) | b
            bitmaps.append(byte << (8 - len(chunk)))

        glyphs.append((offset, w, h,
                       face.glyph.advance.x >> 6,
                       face.glyph.bitmap_left,
                       -face.glyph.bitmap_top, code))

    # Releer lo escrito exactamente como lo hara el firmware y compararlo con lo
    # que dio freetype. Sin esta comprobacion el error anterior llego al reloj.
    for offset, w, h, _adv, _xo, _yo, code in glyphs:
        want_w, want_h, want_bits = expected[code]
        got = []
        for i in range(want_w * want_h):
            byte = bitmaps[offset + (i >> 3)]
            got.append((byte >> (7 - (i & 7))) & 1)
        if (w, h) != (want_w, want_h) or got != want_bits:
            raise RuntimeError(f"el glifo 0x{code:02X} no se relee igual")

    ident = f"Jost_{name}"
    lines = [
        "// Generado por tools/make_font.py a partir de Jost* (SIL OFL).",
        f"// Rol {name}: {height} px de altura de linea, peso {weight}, {pt:.2f} pt @ {DPI} dpi.",
        "// Jost* es la revival libre de Futura. Licencia en tools/fonts/OFL.txt.",
        "#pragma once",
        "#include <M5Unified.h>",
        "",
        f"const uint8_t {ident}Bitmaps[] PROGMEM = {{",
    ]
    for i in range(0, len(bitmaps), 12):
        lines.append("  " + ", ".join(f"0x{b:02X}" for b in bitmaps[i:i + 12]) + ",")
    lines += ["};", "",
              f"const lgfx::v1::GFXglyph {ident}Glyphs[] PROGMEM = {{"]
    for off, w, h, adv, xo, yo, code in glyphs:
        ch = chr(code) if code != 0x27 else "'"
        lines.append(f"  {{ {off:6}, {w:3}, {h:3}, {adv:3}, {xo:4}, {yo:4} }},"
                     f"  // 0x{code:02X} '{ch}'")
    lines += ["};", "",
              f"const lgfx::v1::GFXfont {ident} PROGMEM = {{",
              f"  (uint8_t *){ident}Bitmaps,",
              f"  (lgfx::v1::GFXglyph *){ident}Glyphs,",
              f"  0x{FIRST:02X}, 0x{LAST:02X}, {height} }};", ""]

    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / f"{ident}.h").write_text("\n".join(lines))
    return ident, height, pt, len(bitmaps)


def main():
    if not TTF.exists():
        print(f"falta {TTF}")
        return 1
    total = 0
    print(f"{'rol':10} {'altura':>7} {'pedida':>7} {'pt':>7} {'bytes':>8}")
    print("-" * 44)
    for name, (target, weight) in ROLES.items():
        ident, height, pt, size = convert(name, weight, target)
        total += size
        mark = "OK" if height == target else f"!= {target}"
        print(f"{name:10} {height:7} {target:7} {pt:7.2f} {size:8}  {mark}")
    print(f"\ntotal: {total/1024:.1f} KB de mapa de bits en include/fonts/")
    return 0


if __name__ == "__main__":
    sys.exit(main())
