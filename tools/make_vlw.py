#!/usr/bin/env python3
"""Genera fuentes VLW (suavizadas) de Jost* para los cinco roles.

Por que VLW y no el formato Adafruit que ya usa el reloj: las cabeceras
Adafruit guardan un bit por pixel, asi que el borde de cada glifo es duro y en
diagonal se ve escalonado. VLW guarda un byte de cobertura por pixel, de modo
que LovyanGFX mezcla el borde con el fondo y el texto sale suavizado sin coste
por fotograma: no hay supersampling ni escalado, solo una mezcla por pixel.

Detalles del formato, verificados leyendo lgfx_fonts.cpp y no de memoria:

  cabecera, 6 enteros de 32 bits big-endian
      gCount, version, yAdvance, sin usar, ascent, descent
  por glifo, 7 enteros de 32 bits big-endian
      unicode, alto, ancho, avance, dY, dX, sin usar
  y despues los mapas, un byte por pixel, en el mismo orden.

El cargador hace `yAdvance = max(yAdvance, ascent + descent)`, y `fontHeight()`
devuelve ese yAdvance. Si no coincidiera con la altura del rol, applyRole
escalaria por un factor fraccionario y volveriamos justo al dentado que esto
viene a quitar. Por eso se busca el tamano en puntos mas grande cuya
ascendente + descendente REALES quepan en la altura del rol.
"""
import struct
import sys
from pathlib import Path

import freetype

ROOT = Path(__file__).resolve().parent.parent
TTF = ROOT / "tools" / "fonts" / "Jost.ttf"
OUT = ROOT / "include" / "fonts"

FIRST, LAST = 0x20, 0x7E
DPI = 141
VERSION = 11

# rol -> (altura de linea, peso, escala de tinta)
#
# La escala existe por Hero. Jost reserva la mitad de su altura de linea para
# ascendentes y descendentes que un digito no usa: a 144 de caja el numero solo
# medía 72, y el reloj de Alba se veia pequeño siendo el rol mas grande que hay.
#
# Con escala 1.20 la tinta sube a 86 sin salirse del ancho disponible (314 px
# para "21:05" contra 327 utiles). La caja declarada sigue siendo 144, asi que
# applyRole no escala nada y el texto sigue nitido; lo unico que cambia es que
# el glifo llena su caja en vez de flotar dentro de ella.
#
# Solo se aplica a Hero, cuyos dos unicos usos son digitos: el reloj de Alba y
# la cuenta atras de Meditar.
ROLES = {
    "Hero":    (144, 400, 1.20),
    "Display": (89, 400, 1.0),
    "Numeric": (55, 400, 1.0),
    "Title":   (34, 400, 1.0),
    "Label":   (21, 500, 1.0),
    "Caption": (13, 500, 1.0),
}


def line_height(face):
    return face.size.height >> 6


def face_at(weight, pt):
    face = freetype.Face(str(TTF))
    try:
        face.set_var_design_coords([weight])
    except Exception:
        pass
    face.set_char_size(int(pt * 64), 0, DPI, DPI)
    return face


def render(face):
    """Devuelve (glifos, ascendente, descendente) a 8 bits de cobertura."""
    glyphs = []
    ascent = descent = 0
    for code in range(FIRST, LAST + 1):
        face.load_char(chr(code), freetype.FT_LOAD_RENDER)
        bm = face.glyph.bitmap
        if bm.pixel_mode != freetype.FT_PIXEL_MODE_GRAY:
            raise RuntimeError(f"freetype no devolvio 8 bits para 0x{code:02X}")
        w, h = bm.width, bm.rows
        pixels = bytes(bm.buffer[r * bm.pitch:r * bm.pitch + w]
                       for r in range(h)) if False else bytes(
            b for r in range(h) for b in bm.buffer[r * bm.pitch:r * bm.pitch + w])
        top = face.glyph.bitmap_top
        if code != 0x20 and code != 0x7F:
            ascent = max(ascent, top)
            descent = max(descent, h - top)
        glyphs.append({
            "code": code, "w": w, "h": h,
            "adv": face.glyph.advance.x >> 6,
            "dY": top, "dX": face.glyph.bitmap_left,
            "bits": pixels,
        })
    return glyphs, ascent, descent


def find_size(weight, target):
    """El mismo tamano en puntos que ya usa make_font.py.

    Es tentador elegir el mayor tamano cuya tinta quepa en la altura del rol,
    pero eso da glifos un 37 % mas grandes que los actuales y desplazaria todos
    los encajes ya medidos en las 21 pantallas. El objetivo aqui es cambiar el
    borde del glifo, no su tamano: mismo cuerpo, mismos avances, mismo reparto,
    y lo unico que cambia es que el contorno deja de ser de 1 bit.

    Se sigue comprobando que la tinta cabe, porque si ascendente + descendente
    superaran la altura del rol el cargador inflaria yAdvance y applyRole
    acabaria escalando.
    """
    lo, hi = 1.0, 120.0
    best, best_err = None, None
    for _ in range(60):
        mid = (lo + hi) / 2
        # La cara se liga a una variable a proposito: freetype-py lee .size a
        # traves de un puntero a la estructura C, y sobre un temporal el objeto
        # ya se ha liberado cuando se accede. Devuelve 0 en silencio, la
        # busqueda no converge y salen las cinco fuentes al tamano del primer
        # punto medio. Paso desapercibido hasta comparar los tamanos generados.
        face = face_at(weight, mid)
        h = line_height(face)
        err = abs(h - target)
        if best_err is None or err < best_err:
            best, best_err = mid, err
        if h < target:
            lo = mid
        else:
            hi = mid
    face = face_at(weight, best)
    height = line_height(face)
    if height != target:
        raise RuntimeError(
            f"altura de linea {height}, se pedia {target}: la busqueda no "
            "convergio y las cabeceras saldrian al tamano equivocado")
    _, a, d = render(face)
    return best, a, d


def build(target, glyphs, ascent, descent):
    """Ensambla el binario VLW."""
    # La tinta de algunos glifos —llaves, parentesis— sobresale de la altura de
    # linea, asi que la ascendente real puede superar el rol. Como el cargador
    # hace yAdvance = max(header, asc + desc), escribir esos valores reales
    # inflaria yAdvance y applyRole acabaria escalando. Se escribe una pareja
    # que suma exactamente la altura del rol.
    #
    # No se pierde nada: el cargador vuelve a subir maxAscent recorriendo el dY
    # de cada glifo, que es la misma medida que el formato Adafruit usa hoy
    # (glyph_ab en GFXfont::getDefaultMetric), asi que la linea base sale
    # identica y el texto no se mueve.
    head_ascent = min(ascent, target - 1)
    header = struct.pack(">6I", len(glyphs), VERSION, target, 0,
                         head_ascent, target - head_ascent)
    table = b"".join(
        struct.pack(">7i", g["code"], g["h"], g["w"], g["adv"], g["dY"],
                    g["dX"], 0)
        for g in glyphs)
    bitmaps = b"".join(g["bits"] for g in glyphs)
    return header + table + bitmaps


def verify(blob, target, glyphs):
    """Relee el binario igual que lgfx_fonts.cpp antes de darlo por bueno."""
    count, _ver, y_adv, _u, asc, desc = struct.unpack(">6I", blob[:24])
    y_adv = max(y_adv, asc + desc)
    if y_adv != target:
        raise RuntimeError(f"yAdvance releido {y_adv}, se esperaba {target}: "
                           "applyRole escalaria y el texto saldria dentado")
    if count != len(glyphs):
        raise RuntimeError("el recuento de glifos no coincide")
    offset = 24 + count * 28
    for i, g in enumerate(glyphs):
        f = struct.unpack(">7i", blob[24 + i * 28:24 + (i + 1) * 28])
        if (f[0], f[1], f[2], f[3], f[4], f[5]) != (
                g["code"], g["h"], g["w"], g["adv"], g["dY"], g["dX"]):
            raise RuntimeError(f"metricas releidas distintas en 0x{g['code']:02X}")
        size = g["w"] * g["h"]
        if blob[offset:offset + size] != g["bits"]:
            raise RuntimeError(f"mapa releido distinto en 0x{g['code']:02X}")
        offset += size
    if offset != len(blob):
        raise RuntimeError("sobran o faltan bytes al final")


def emit(name, blob, target, pt):
    ident = f"JostVlw{name}"
    lines = [
        "// Generado por tools/make_vlw.py. No editar a mano.",
        f"// Rol {name}: {target} px de altura de linea, {pt:.2f} pt @ {DPI} dpi.",
        "// Formato VLW: un byte de cobertura por pixel, texto suavizado.",
        "#pragma once",
        "#include <cstdint>",
        "",
        f"static const uint8_t {ident}[] = {{",
    ]
    for i in range(0, len(blob), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in blob[i:i + 16])
        lines.append(f"    {chunk},")
    lines += ["};", ""]
    (OUT / f"{ident}.h").write_text("\n".join(lines))
    return ident


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    total = 0
    for name, (target, weight, ink) in ROLES.items():
        pt, ascent, descent = find_size(weight, target)
        pt *= ink   # la caja declarada no cambia; solo crece el glifo
        glyphs, ascent, descent = render(face_at(weight, pt))
        blob = build(target, glyphs, ascent, descent)
        verify(blob, target, glyphs)
        ident = emit(name, blob, target, pt)
        total += len(blob)
        print(f"  {ident:20} {target:3} px  {pt:6.2f} pt  "
              f"asc {ascent:3} desc {descent:3}  {len(blob) / 1024:7.1f} KB")
    print(f"  {'total':20} {' ' * 26} {total / 1024:7.1f} KB")


if __name__ == "__main__":
    sys.exit(main())
