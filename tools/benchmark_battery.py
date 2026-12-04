#!/usr/bin/env python3
"""
AmaneSer OS 2.0 — Energy Telemetry & Battery Discharge Benchmark Tool.

Captures real-time hardware power traces from the M5Stack StopWatch (C152)
via the on-demand USB-CDC serial command ('b') without triggering DTR/RTS
resets, logs them to CSV, and renders publication-ready SVG discharge charts.

Examples:
    python3 tools/benchmark_battery.py record --port /dev/cu.usbmodem2101 --interval 15 --out bench_2_0.csv
    python3 tools/benchmark_battery.py plot bench_2_0.csv --out docs/battery_benchmark.svg
"""

import argparse
import csv
import datetime as dt
import glob
import re
import sys
import time
from pathlib import Path

BAT_RE = re.compile(
    r"Vbat=(\d+)\s*mV.*?Vbus=(\d+)\s*mV.*?Nivel=(-?\d+)%.*?"
    r"Carga=(\d+).*?Full=(\d+).*?Dormido=(\d+).*?"
    r"RadioSusp=(\d+).*?BLE=(\d+).*?CPU=(\d+)MHz.*?"
    r"Autonomia=(-?\d+)\s*min(?:.*?Uptime=(\d+)\s*s)?"
)


def autodetect_port() -> str:
    candidates = sorted(
        glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*") + glob.glob("/dev/ttyUSB*")
    )
    if not candidates:
        raise RuntimeError("No ESP32-S3 USB-CDC port found. Pass --port explicitly.")
    return candidates[0]


def cmd_record(args: argparse.Namespace) -> int:
    try:
        import serial  # type: ignore
    except ImportError:
        print("Error: pyserial is required for recording (`pip install pyserial`).", file=sys.stderr)
        return 2

    port = args.port or autodetect_port()
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    print(f"[benchmark] Connecting to {port} @ {args.baud} baud (interval={args.interval}s)")
    print(f"[benchmark] Writing CSV to {out_path} (Ctrl+C to stop)")

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = args.baud
    ser.timeout = 1.5
    # ESP32-S3 TinyUSB CDC (ARDUINO_USB_MODE=0) requires DTR=True so
    # tud_cdc_connected() returns true; keep RTS=False to avoid reset.
    ser.dtr = True
    ser.rts = False
    ser.open()
    time.sleep(0.25)

    start_mono = time.monotonic()
    samples = 0
    write_header = not out_path.exists() or out_path.stat().st_size == 0

    try:
        with out_path.open("a", newline="", encoding="utf-8") as fp:
            writer = csv.writer(fp)
            if write_header:
                writer.writerow([
                    "timestamp_iso", "elapsed_s", "uptime_s", "vbat_mv", "vbus_mv",
                    "level_pct", "charging", "full", "sleeping", "wifi_off",
                    "ble_on", "cpu_mhz", "est_min"
                ])
                fp.flush()

            while True:
                ser.reset_input_buffer()
                ser.write(b"b")
                ser.flush()
                deadline = time.monotonic() + 2.0
                matched = None
                while time.monotonic() < deadline:
                    raw = ser.readline().decode("utf-8", errors="ignore").strip()
                    if not raw:
                        continue
                    m = BAT_RE.search(raw)
                    if m:
                        matched = m
                        break

                now_iso = dt.datetime.now().isoformat(timespec="seconds")
                elapsed = round(time.monotonic() - start_mono, 1)
                if matched:
                    vbat, vbus, lvl, chg, full, slp, wifi_off, ble, cpu, est, up = matched.groups()
                    uptime = int(up) if up is not None else int(elapsed)
                    row = [
                        now_iso, elapsed, uptime, int(vbat), int(vbus),
                        int(lvl), int(chg), int(full), int(slp), int(wifi_off),
                        int(ble), int(cpu), int(est)
                    ]
                    writer.writerow(row)
                    fp.flush()
                    samples += 1
                    print(
                        f"[{now_iso}] t={elapsed:6.1f}s | Vbat={vbat}mV ({lvl}%) | "
                        f"CPU={cpu}MHz | WiFiOff={wifi_off} | BLE={ble} | Sleep={slp}"
                    )
                else:
                    print(f"[{now_iso}] No response to 'b' (device may be in deep sleep)")

                if args.duration and elapsed >= args.duration:
                    break
                time.sleep(args.interval)
    except KeyboardInterrupt:
        print(f"\n[benchmark] Stopped. Recorded {samples} sample(s) to {out_path}.")
    finally:
        ser.close()
    return 0


def load_csv(path: Path):
    rows = []
    with path.open("r", encoding="utf-8") as fp:
        for r in csv.DictReader(fp):
            rows.append({
                "elapsed_min": float(r["elapsed_s"]) / 60.0,
                "vbat_mv": float(r["vbat_mv"]),
                "level_pct": float(r["level_pct"]),
                "cpu_mhz": int(r["cpu_mhz"]),
                "wifi_off": int(r["wifi_off"]),
                "ble_on": int(r["ble_on"]),
                "sleeping": int(r["sleeping"]),
            })
    return rows


def render_svg(series_list, out_path: Path, title: str):
    w, h = 920, 460
    ml, mr, mt, mb = 78, 36, 56, 62
    pw, ph = w - ml - mr, h - mt - mb

    max_min = max(max(p["elapsed_min"] for p in rows) for _, rows in series_list)
    max_min = max(max_min, 1.0)
    min_mv, max_mv = 3300.0, 4250.0

    def sx(t):
        return ml + (t / max_min) * pw

    def sy(mv):
        clamped = max(min_mv, min(max_mv, mv))
        return mt + ph - ((clamped - min_mv) / (max_mv - min_mv)) * ph

    palette = ["#73C2FB", "#FFD700", "#1DB954", "#F20000"]
    lines = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">',
        '<rect width="100%" height="100%" fill="#000000"/>',
        f'<text x="{ml}" y="32" fill="#FFFFFF" font-family="system-ui,sans-serif" font-size="18" font-weight="600">{title}</text>',
    ]

    # Grid Y (voltage)
    for mv in range(3400, 4300, 200):
        y = sy(mv)
        lines.append(f'<line x1="{ml}" y1="{y:.1f}" x2="{w - mr}" y2="{y:.1f}" stroke="#22293d" stroke-width="1"/>')
        lines.append(f'<text x="{ml - 10}" y="{y + 4:.1f}" fill="#778899" text-anchor="end" font-family="monospace" font-size="12">{mv} mV</text>')

    # Grid X (minutes or hours)
    use_hours = max_min >= 120.0
    if use_hours:
        max_h = max_min / 60.0
        step_h = max(0.5, round(max_h / 6.0 * 2.0) / 2.0)
        h_val = 0.0
        while h_val <= max_h + 0.01:
            x = sx(h_val * 60.0)
            lines.append(f'<line x1="{x:.1f}" y1="{mt}" x2="{x:.1f}" y2="{mt + ph}" stroke="#1a1f30" stroke-width="1"/>')
            lbl = f"{h_val:.0f}h" if abs(h_val - round(h_val)) < 0.01 else f"{h_val:.1f}h"
            lines.append(f'<text x="{x:.1f}" y="{mt + ph + 22}" fill="#778899" text-anchor="middle" font-family="monospace" font-size="12">{lbl}</text>')
            h_val += step_h
    else:
        step_x = max(5, int(max_min / 6))
        t = 0
        while t <= max_min + 0.01:
            x = sx(t)
            lines.append(f'<line x1="{x:.1f}" y1="{mt}" x2="{x:.1f}" y2="{mt + ph}" stroke="#1a1f30" stroke-width="1"/>')
            lines.append(f'<text x="{x:.1f}" y="{mt + ph + 22}" fill="#778899" text-anchor="middle" font-family="monospace" font-size="12">{t} min</text>')
            t += step_x

    # Axes
    lines.append(f'<rect x="{ml}" y="{mt}" width="{pw}" height="{ph}" fill="none" stroke="#4B0082" stroke-width="2"/>')

    # Series
    legend_x = ml
    for idx, (label, rows) in enumerate(series_list):
        color = palette[idx % len(palette)]
        pts = " ".join(f"{sx(p['elapsed_min']):.1f},{sy(p['vbat_mv']):.1f}" for p in rows)
        lines.append(f'<polyline fill="none" stroke="{color}" stroke-width="2.5" points="{pts}"/>')
        low_cpu_pct = 100.0 * sum(1 for p in rows if p["cpu_mhz"] <= 80) / max(1, len(rows))
        wifi_off_pct = 100.0 * sum(1 for p in rows if p["wifi_off"] == 1) / max(1, len(rows))
        v0, v1 = rows[0]["vbat_mv"] / 1000.0, rows[-1]["vbat_mv"] / 1000.0
        span_min = rows[-1]["elapsed_min"]
        span_str = f"{span_min / 60.0:.1f}h" if span_min >= 90.0 else f"{span_min:.0f}m"
        summary = f"{label} ({v0:.2f}->{v1:.2f}V · {span_str} | 80MHz: {low_cpu_pct:.0f}% | WIFI_OFF: {wifi_off_pct:.0f}%)"
        lines.append(f'<circle cx="{legend_x + 6}" cy="{h - 18}" r="5" fill="{color}"/>')
        lines.append(f'<text x="{legend_x + 18}" y="{h - 14}" fill="#FFFFFF" font-family="system-ui,sans-serif" font-size="12">{summary}</text>')
        legend_x += 440

    lines.append("</svg>")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8")
    print(f"[benchmark] Wrote discharge chart to {out_path}")


def cmd_dump(args: argparse.Namespace) -> int:
    try:
        import serial  # type: ignore
    except ImportError:
        print("Error: pyserial is required for dumping (`pip install pyserial`).", file=sys.stderr)
        return 2

    port = args.port or autodetect_port()
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    print(f"[benchmark] Dumping offline discharge log from {port}...")
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = args.baud
    ser.timeout = 2.0
    ser.dtr = True
    ser.rts = False
    ser.open()
    time.sleep(0.25)

    rows = []
    in_dump = False
    try:
        ser.reset_input_buffer()
        ser.write(b"d")
        ser.flush()
        deadline = time.monotonic() + 8.0
        while time.monotonic() < deadline:
            raw = ser.readline().decode("utf-8", errors="ignore").strip()
            if not raw:
                continue
            if raw.startswith("[AmaneSer DUMP_BEGIN]"):
                in_dump = True
                continue
            if raw.startswith("[AmaneSer DUMP_END]"):
                break
            if in_dump and not raw.startswith("elapsed_s"):
                parts = raw.split(",")
                if len(parts) == 7:
                    rows.append(parts)
        if args.clear and rows:
            ser.write(b"c")
            ser.flush()
            time.sleep(0.2)
    finally:
        ser.close()

    if not rows:
        print("[benchmark] No offline discharge samples found on device.", file=sys.stderr)
        return 1

    now_iso = dt.datetime.now().isoformat(timespec="seconds")
    with out_path.open("w", newline="", encoding="utf-8") as fp:
        writer = csv.writer(fp)
        writer.writerow([
            "timestamp_iso", "elapsed_s", "uptime_s", "vbat_mv", "vbus_mv",
            "level_pct", "charging", "full", "sleeping", "wifi_off",
            "ble_on", "cpu_mhz", "est_min"
        ])
        for elapsed_s, vbat_mv, level_pct, sleeping, wifi_off, ble_on, cpu_mhz in rows:
            writer.writerow([
                now_iso, elapsed_s, elapsed_s, vbat_mv, 0,
                level_pct, 0, 0, sleeping, wifi_off, ble_on, cpu_mhz, -1
            ])

    print(f"[benchmark] Saved {len(rows)} unplugged sample(s) to {out_path}")
    if args.plot:
        loaded = load_csv(out_path)
        render_svg([(out_path.stem, loaded)], Path(args.plot), args.title)
    return 0


def cmd_plot(args: argparse.Namespace) -> int:
    series = []
    for csv_file in args.csv:
        p = Path(csv_file)
        rows = load_csv(p)
        if not rows:
            print(f"Warning: {p} has no rows, skipping.", file=sys.stderr)
            continue
        series.append((p.stem, rows))
    if not series:
        print("Error: no valid CSV samples found.", file=sys.stderr)
        return 1
    render_svg(series, Path(args.out), args.title)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="AmaneSer OS 2.0 Battery Benchmark Tool")
    sub = parser.add_subparsers(dest="cmd", required=True)

    rec = sub.add_parser("record", help="Capture live 'b' battery traces from the StopWatch into CSV")
    rec.add_argument("--port", help="Serial port (auto-detected if omitted)")
    rec.add_argument("--baud", type=int, default=115200)
    rec.add_argument("--interval", type=float, default=15.0, help="Seconds between polls")
    rec.add_argument("--duration", type=float, default=0.0, help="Stop after N seconds (0 = unlimited)")
    rec.add_argument("--out", default="benchmark_amaneser.csv")
    rec.set_defaults(func=cmd_record)

    dmp = sub.add_parser("dump", help="Download offline unplugged discharge log ('d') from StopWatch NVS")
    dmp.add_argument("--port", help="Serial port (auto-detected if omitted)")
    dmp.add_argument("--baud", type=int, default=115200)
    dmp.add_argument("--out", default="bench_discharge.csv")
    dmp.add_argument("--plot", help="Optionally render SVG chart immediately to this path")
    dmp.add_argument("--title", default="AmaneSer OS 2.0 — Real Unplugged Battery Discharge")
    dmp.add_argument("--clear", action="store_true", help="Clear NVS log on watch after successful dump")
    dmp.set_defaults(func=cmd_dump)

    plt = sub.add_parser("plot", help="Plot one or more benchmark CSV traces into an SVG chart")
    plt.add_argument("csv", nargs="+", help="One or more CSV trace files")
    plt.add_argument("--out", default="docs/battery_benchmark.svg")
    plt.add_argument("--title", default="AmaneSer OS 2.0 — Real Battery Discharge & Power States")
    plt.set_defaults(func=cmd_plot)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
