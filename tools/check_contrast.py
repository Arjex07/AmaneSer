#!/usr/bin/env python3
"""Verifica el contraste de los roles de color de AmaneSerUI.

Lee los valores directamente de src/AmaneSerUI.cpp para que la comprobacion no
pueda quedarse desincronizada del firmware. Falla si algun rol declarado como
portador de texto baja del minimo de 4.5:1 exigido por WCAG AA.
"""
import re
import sys
from pathlib import Path

SOURCE = Path(__file__).resolve().parent.parent / "src" / "AmaneSerUI.cpp"

# Roles que pueden llevar texto, por fondo. Danger no aparece sobre
# SurfaceRaised: ahi se queda en 4.1:1, asi que en las tarjetas el estado de
# error lo marcan el borde y la pista curva, no el color del texto.
TEXT_ROLES = {
    "Surface": ["OnSurface", "OnSurfaceDim", "Accent", "Highlight", "Danger",
                "Success"],
    "SurfaceRaised": ["OnSurface", "OnSurfaceDim", "Accent", "Highlight",
                      "Success"],
}
FORBIDDEN = {"SurfaceRaised": ["Danger"]}
# Roles estructurales: nunca llevan texto, no se les exige contraste de texto.
# Ember es la franja del amanecer del isotipo: forma, no texto.
STRUCTURAL = ["Surface", "SurfaceRaised", "Structure", "Ember"]
MINIMUM = 4.5


def parse_palette(text):
    palette = {}
    for role, r, g, b in re.findall(
            r"case PaletteColor::(\w+): return rgb\((\d+), (\d+), (\d+)\);",
            text):
        palette[role] = (int(r), int(g), int(b))
    return palette


def luminance(rgb):
    def channel(value):
        v = value / 255
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = rgb
    return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b)


def ratio(a, b):
    la, lb = luminance(a), luminance(b)
    lighter, darker = max(la, lb), min(la, lb)
    return (lighter + 0.05) / (darker + 0.05)


def main():
    palette = parse_palette(SOURCE.read_text())
    needed = set(TEXT_ROLES) | {r for v in TEXT_ROLES.values() for r in v}
    missing = [r for r in sorted(needed) if r not in palette]
    if missing:
        print(f"FALLO: roles no encontrados en {SOURCE.name}: {missing}")
        return 1

    failures = []
    print(f"{'rol':14} {'sobre':14} {'ratio':>8}")
    print("-" * 40)
    for background, roles in TEXT_ROLES.items():
        for role in roles:
            value = ratio(palette[role], palette[background])
            ok = value >= MINIMUM
            if not ok:
                failures.append((role, background, value))
            print(f"{role:14} {background:14} {value:7.2f}:1"
                  f"  {'OK' if ok else 'INSUFICIENTE'}")

    print()
    for background, roles in FORBIDDEN.items():
        for role in roles:
            value = ratio(palette[role], palette[background])
            print(f"{role:14} {background:14} {value:7.2f}:1"
                  f"  PROHIBIDO por regla")

    for role in STRUCTURAL:
        if role == "Surface":
            continue
        value = ratio(palette[role], palette["Surface"])
        print(f"{role:14} {'Surface':14} {value:7.2f}:1"
              f"  estructural, sin texto")

    if failures:
        print(f"\nFALLO: {len(failures)} par(es) por debajo de {MINIMUM}:1")
        for role, background, value in failures:
            print(f"  {role} sobre {background}: {value:.2f}:1")
        return 1

    checked = sum(len(v) for v in TEXT_ROLES.values())
    print(f"\nOK: los {checked} pares rol/fondo permitidos superan "
          f"{MINIMUM}:1.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
