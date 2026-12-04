#!/usr/bin/env python3
"""Verifica que el simulador y el firmware comparten el mismo sistema de diseño.

Lee las constantes de include/AmaneSerUI.h y las del bloque JS de
amaneser_simulator.html, y falla si alguna se ha desincronizado. Es lo que evita
que las dos representaciones del producto vuelvan a divergir en silencio.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "include" / "AmaneSerUI.h"
SIM = ROOT / "amaneser_simulator.html"
CPP = ROOT / "src" / "AmaneSerUI.cpp"

# Geometría, movimiento y gestos: mismo nombre a ambos lados.
NUMERIC = [
    "R_MICRO", "R_TOUCH", "R_DETAIL", "R_CONTROL", "R_ACTION", "R_HERO",
    "R_SCREEN", "R_SAFE", "R_CHROME", "R_CROWN",
    "R_BAND_OUTER", "R_BAND_INNER", "R_BAND_GAUGE",
    "STROKE_FINE", "STROKE_REGULAR", "STROKE_STRONG", "STROKE_HEAVY",
    "Y_PHI_MINOR", "Y_PHI_MAJOR", "Y_TOP", "Y_UPPER", "Y_LOWER", "Y_BOTTOM",
    "COL_LEFT", "COL_CENTER", "COL_RIGHT", "EDGE_LEFT", "EDGE_RIGHT",
    "MOTION_FAST", "MOTION_BASE", "MOTION_SLOW",
    "TAP_TOLERANCE", "SWIPE_THRESHOLD",
    "ARC_FULL", "ARC_MAJOR", "ARC_MINOR", "ARC_TITLE", "ARC_MARK", "ARC_TICK",
    "BRAND_SUN_RADIUS", "BRAND_HORIZON_HALF",
    "IMU_SCREEN_X", "IMU_SCREEN_Y",
    "TEXT_HERO", "TEXT_DISPLAY", "TEXT_NUMERIC", "TEXT_TITLE", "TEXT_LABEL",
    "TEXT_CAPTION",
]

# El simulador nombra los roles tipográficos, no las constantes TEXT_*.
TEXT_ROLE_FOR = {
    "TEXT_HERO": "Hero", "TEXT_DISPLAY": "Display", "TEXT_NUMERIC": "Numeric",
    "TEXT_TITLE": "Title", "TEXT_LABEL": "Label", "TEXT_CAPTION": "Caption",
}

ROLES = ["Surface", "SurfaceRaised", "Structure", "OnSurface", "OnSurfaceDim",
         "Accent", "Highlight", "Danger", "Success", "Ember"]


def resolve(pairs, seed):
    """Evalúa expresiones hasta punto fijo.

    Una constante puede referirse a otra declarada más adelante o en la misma
    sentencia, así que una sola pasada en orden de aparición no basta.
    """
    env = dict(seed)
    for _ in range(len(pairs) + 2):
        progress = False
        for name, expr in pairs:
            if name in env:
                continue
            try:
                env[name] = int(eval(expr, {"__builtins__": {}}, env))
                progress = True
            except Exception:
                pass
        if not progress:
            break
    return env


def collect(text, pattern):
    """Extrae pares (nombre, expresión), incluidas las sentencias múltiples."""
    pairs = []
    for chunk in re.findall(pattern, text):
        for part in chunk.split(","):
            if "=" not in part:
                continue
            name, expr = part.split("=", 1)
            name = name.strip()
            expr = re.sub(r"//.*", "", expr).strip()
            if re.fullmatch(r"\w+", name) and re.fullmatch(r"[\w\s+\-*/().]+", expr):
                pairs.append((name, expr))
    return pairs


def firmware_values():
    text = HEADER.read_text()
    pairs = collect(text, r"constexpr (?:int|uint16_t) ([^;]+);")
    return resolve(pairs, {"CX": 233, "CY": 233, "WIDTH": 466, "HEIGHT": 466})


def firmware_palette():
    return {role: (int(r), int(g), int(b)) for role, r, g, b in re.findall(
        r"case PaletteColor::(\w+): return rgb\((\d+), (\d+), (\d+)\);",
        CPP.read_text())}


def simulator_values():
    js = re.findall(r"<script>(.*?)</script>", SIM.read_text(), re.S)[-1]
    pairs = collect(js, r"(?:const|let) ([^;\n]+);")
    env = resolve(pairs, {"CX": 233, "CY": 233, "W": 466, "H": 466})
    # Roles tipográficos: TEXT.<Rol> = { size: N, ... }
    for role, size in re.findall(r"(\w+):\s*\{\s*size:\s*(\d+)", js):
        env[f"TEXT_ROLE_{role}"] = int(size)
    return env


def simulator_palette():
    js = re.findall(r"<script>(.*?)</script>", SIM.read_text(), re.S)[-1]
    block = js[js.index("const ROLE = {"):]
    block = block[:block.index("};")]
    out = {}
    for role, hexv in re.findall(r"(\w+):\s*'#([0-9A-Fa-f]{6})'", block):
        out[role] = tuple(int(hexv[i:i + 2], 16) for i in (0, 2, 4))
    return out


def main():
    fw, sim = firmware_values(), simulator_values()
    fwp, simp = firmware_palette(), simulator_palette()
    problems = []

    print(f"{'constante':18} {'firmware':>9} {'simulador':>10}")
    print("-" * 42)
    for name in NUMERIC:
        want = fw.get(name)
        got = sim.get(name)
        if got is None and name in TEXT_ROLE_FOR:
            got = sim.get(f"TEXT_ROLE_{TEXT_ROLE_FOR[name]}")
        mark = "OK"
        if want is None:
            mark = "no leída del firmware"
        elif got is None:
            mark = "FALTA en el simulador"
            problems.append(name)
        elif want != got:
            mark = "DESINCRONIZADA"
            problems.append(name)
        print(f"{name:18} {str(want):>9} {str(got):>10}  {mark}")

    print()
    print(f"{'rol de color':18} {'firmware':>9} {'simulador':>10}")
    print("-" * 42)
    for role in ROLES:
        want, got = fwp.get(role), simp.get(role)
        mark = "OK"
        if want != got:
            mark = "DESINCRONIZADO"
            problems.append(role)
        fmt = lambda v: "#%02X%02X%02X" % v if v else "-"
        print(f"{role:18} {fmt(want):>9} {fmt(got):>10}  {mark}")

    if problems:
        print(f"\nFALLO: {len(problems)} desincronizada(s): "
              f"{', '.join(problems)}")
        return 1
    print(f"\nOK: {len(NUMERIC)} constantes y {len(ROLES)} roles de color "
          f"coinciden entre firmware y simulador.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
