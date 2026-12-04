#!/usr/bin/env python3
"""
AmaneSer OS 2.0 — GitHub Pages & ESP Web Tools Release Packager.

Copies freshly compiled PlatformIO ESP32-S3 binaries into docs/firmware/,
syncs amaneser_simulator.html into docs/simulator.html, and writes an
ESP Web Tools compliant docs/manifest.json with SHA-256 verification.

Usage:
    python3 tools/build_release.py [--env m5stack-stopwatch] [--version 2.0.0]
"""

import argparse
import hashlib
import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
FW_OUT = DOCS / "firmware"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fp:
        for chunk in iter(lambda: fp.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def find_boot_app0() -> Path:
    home = Path.home()
    candidates = [
        home / ".platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin",
        ROOT / ".pio/build/m5stack-stopwatch/boot_app0.bin",
    ]
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(
        "boot_app0.bin not found in ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="Package AmaneSer OS 2.0 release for GitHub Pages + ESP Web Tools")
    parser.add_argument("--env", default="m5stack-stopwatch", help="PlatformIO build environment name")
    parser.add_argument("--version", default="2.0.0", help="Semantic firmware version for manifest.json")
    args = parser.parse_args()

    build_dir = ROOT / ".pio" / "build" / args.env
    required = {
        "bootloader.bin": (build_dir / "bootloader.bin", 0x0000),
        "partitions.bin": (build_dir / "partitions.bin", 0x8000),
        "boot_app0.bin": (find_boot_app0(), 0xE000),
        "firmware.bin": (build_dir / "firmware.bin", 0x10000),
    }

    missing = [str(src) for src, _ in required.values() if not src.exists()]
    if missing:
        print("Error: Missing compiled binaries. Run `pio run` first:", file=sys.stderr)
        for m in missing:
            print(f"  - {m}", file=sys.stderr)
        return 1

    FW_OUT.mkdir(parents=True, exist_ok=True)
    parts = []
    checksums = {}
    for name, (src, offset) in required.items():
        dst = FW_OUT / name
        shutil.copy2(src, dst)
        digest = sha256_file(dst)
        checksums[name] = {"offset": hex(offset), "bytes": dst.stat().st_size, "sha256": digest}
        parts.append({"path": f"firmware/{name}", "offset": offset})
        print(f"[release] Copied {name:16s} ({dst.stat().st_size:8d} B) @ 0x{offset:05X}  sha256={digest[:12]}...")

    manifest = {
        "name": "AmaneSer OS",
        "version": args.version,
        "home_assistant_domain": "amaneser_os",
        "new_install_prompt_erase": False,
        "builds": [
            {
                "chipFamily": "ESP32-S3",
                "parts": parts,
            }
        ],
    }
    manifest_path = DOCS / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (FW_OUT / "checksums.json").write_text(json.dumps(checksums, indent=2) + "\n", encoding="utf-8")
    print(f"[release] Wrote {manifest_path}")

    sim_src = ROOT / "amaneser_simulator.html"
    sim_dst = DOCS / "simulator.html"
    sim_html = sim_src.read_text(encoding="utf-8").replace('href="docs/logo.svg"', 'href="logo.svg"')
    sim_dst.write_text(sim_html, encoding="utf-8")
    print(f"[release] Synced {sim_dst}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
