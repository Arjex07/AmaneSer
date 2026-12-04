# AmaneSer OS 2.0 — Autonomous Golden-Ratio Smartwatch OS for M5Stack StopWatch

> **Zero-Idle Radio · Lock-Free FNV-1a Tile Renderer · Compile-Time Golden Ratio (`φ`) · 10 Autonomous Crown Apps**  
> Built for **M5Stack StopWatch (C152 · ESP32-S3 · 466×466 CO5300 AMOLED · 450 mAh Li-Po)** — zero PC-proxy dependencies.

🌐 **Interactive Portal & 1-Click Web Flasher:** Open [`docs/index.html`](docs/index.html) (GitHub Pages ready with **ESP Web Tools** + Live 466×466 Web Simulator).  
🇪🇸 **Documentación en Español:** Ver [`README.es.md`](README.es.md).

---

## Core Engineering Highlights

AmaneSer OS 2.0 is engineered from the ground up around deterministic hardware performance, mathematical typography, and extreme battery conservation on a compact 450 mAh wearable cell:

### 1. Zero-Idle Radio & Dynamic Clock Scaling (`SystemCore`)
* **Wi-Fi OFF by default (`0 mA`):** After a brief boot-time NTP sync (auto-capped at 12 s), the Wi-Fi modem shuts down completely (`WIFI_OFF`).
* **Strict On-Demand Radios & 2.4 GHz PHY Coexistence:** `AppEstela` initializes `NimBLE-Arduino` strictly in `onEnter()` and releases the entire BT stack (`NimBLEDevice::deinit(true)`) with an 80 ms PHY guard window in `onExit()`, guaranteeing clean Wi-Fi recovery when `AppAire` or `AppSistema` subsequently requests network access.
* **Dynamic `80 MHz ↔ 240 MHz` CPU Scaling:** Automatically downclocks the ESP32-S3 to `80 MHz` during stationary screens and long focus sessions (`Alba`, `Órbita`, `Meditar`), scaling back up to `240 MHz` only during active touch interaction, transitions, or fluid physics.
* **30-Second IMU Stillness Auto-Sleep (`AppFlujo`):** The BMI270 gyroscope (`0x0E`) powers up exclusively inside `AppFlujo`'s FLIP solver and automatically drops back to accelerometer-only (`0x04`) and allows screen sleep if left stationary on a desk for 30 s.
* **20-Minute RTC Cache (`AppAire`):** Environmental data is stamped against the external `RX8130CE` RTC and Wi-Fi is immediately powered down (`WIFI_OFF`) the instant the JSON burst completes.

### 2. Lock-Free FNV-1a Tile Differential Renderer (`SystemCore::pushCanvas`)
* Pushing a full 466×466 RGB565 sprite (`424 KB` in PSRAM) over 80 MHz QSPI DMA takes `~32 ms`, capping full-frame updates below 30 fps.
* AmaneSer hashes the framebuffer in `34 × 34 px` (`R_DETAIL`) tiles using **32-bit FNV-1a** across aligned `uint32_t` pixel pairs (`~5 ms` sequential PSRAM scan) and flushes **only contiguous dirty tile runs** via `M5.Display.setClipRect()`.
* **Result:** Static frames transfer **0 bytes** over QSPI, while localized animations (cursors, ticks, progress rings) cut display bus traffic by 75–95% with zero per-app dirty-rect bookkeeping bugs.

### 3. Compile-Time Golden Ratio & Fibonacci Design System (`include/AmaneSerUI.h`)
* Every radius (`13, 21, 34, 55, 89, 144, 233 px`), stroke width (`2, 3, 5, 8 px`), angular budget (`ARC_TICK = 32.5°`, `ARC_MARK = 52.5°`, `ARC_TITLE = 85.0°`), and native **Jost** font role (`13, 21, 34, 55, 89, 144 px`) is mathematically locked via C++ `static_assert` invariants.
* Fractional bitmap scaling is banned by architecture (`fitToChord()` steps down through native pre-rendered font roles instead of nearest-neighbor stretching).

### 4. Automated UI/UX Verification Suite (`tools/`)
Every firmware and simulator change is gated by three automated static/geometric verifiers:
* `python3 tools/check_contrast.py` — Validates all 11 permitted role/surface pairs exceed **WCAG AA 4.5:1** (`21.00:1` to `4.78:1`), forbidding low-contrast structural roles (`Structure`, `Ember`) from ever carrying text.
* `python3 tools/check_parity.py` — Verifies 100% parity across all **49 numeric constants** and **10 semantic color roles** between C++ (`include/AmaneSerUI.h`) and the Web Simulator (`amaneser_simulator.html`).
* `node tools/check_layout.js` — Executes the simulator on an instrumented canvas using exact glyph advance tables parsed directly from `include/fonts/Jost_*.h`, verifying **34 screens** for glyph-vs-glyph, glyph-vs-shape, glyph-vs-stroke collisions, circular bezel containment, and zero fractional font shrinking.

---

## The 10-App Autonomous Crown (`Nexo`)

| Slot | Angle | App | Capabilities |
| :---: | :---: | :--- | :--- |
| **1** | `0°` | **`ALBA`** | Digital `Hero` clock, interactive Sundial, persistent touch alarm & Fibonacci audio melodies |
| **2** | `36°` | **`ORBITA`** | Autonomous Pomodoro timer (`25 / 5 / 20 min`) running at `80 MHz` |
| **3** | `72°` | **`MEDITAR`** | Standalone mindfulness eclipse (`5 / 20 / 40 min`, NVS persisted, `LATIDO` closure) |
| **4** | `108°` | **`RESPIRAR`** | 100% offline guided breathing (`Calma` 1:4:2 & `Equilibrio` 1:1:1, `CUENCO` closure) |
| **5** | `144°` | **`ESTELA`** | Native **NimBLE HID** presentation clicker (`KEY_RIGHT`/`KEY_LEFT`/`'b'`) + haptic **Talk Timer** (`10..60 min` + `+MM:SS` overtime) |
| **6** | `180°` | **`FLUJO`** | Real-time 420-particle **FLIP/PIC** circular fluid solver (6-axis IMU + touch splashes + 30 s stillness auto-sleep) & Watercolor mode (`BtnB`) |
| **7** | `216°` | **`RULETA`** | Configurable `2–12` division Decision Wheel (`SI/NO` on 2), tangential touch spin physics & per-sector haptic ratchet |
| **8** | `252°` | **`NADIR`** | Calibratable 2-axis IMU precision bubble level |
| **9** | `288°` | **`AIRE`** | Zero-dead-screen environmental cascade: **1. `SENSOR`** (`KAL-MONITOR`, 2.5 s) → **2. `WEB`** (Open-Meteo HTTPS + one-time IP geolocation) → **3. `DEMO`** offline, with 20-min RTC cache & instant `WIFI_OFF` |
| **10** | `324°` | **`SISTEMA`** | Captive portal (`192.168.4.1` with AES-256-CBC Wi-Fi + Geo Lat/Lon), RTC Date/Time editor, Brightness (`89/144/233`), Auto-Sleep (`15/30/60 s`), Night Mode, Melodies & PMIC telemetry |

---

## Build, Flash, Benchmark & Release

```bash
# 1. Run automated design, contrast & layout suite
python3 tools/check_contrast.py
python3 tools/check_parity.py
node tools/check_layout.js

# 2. Compile & flash via PlatformIO
pio run
pio run -t upload

# 3. Package ESP Web Tools release for GitHub Pages (docs/)
python3 tools/build_release.py

# 4. Record real battery discharge & power states via USB-CDC ('b')
python3 tools/benchmark_battery.py record --interval 15 --out bench.csv
python3 tools/benchmark_battery.py plot bench.csv --out docs/battery_benchmark.svg
```

Legacy PC-dependent apps (`AppOnda`, `AppFugaz`) remain archived behind `-DAMANESER_ENABLE_PC_APPS` and are excluded from standard builds.

---

## Third-Party Credits & Licenses

AmaneSer OS 2.0 was independently architected and written from scratch around `SystemCore`, `AppBase`, and `AmaneSerUI.h`, while drawing conceptual inspiration from two outstanding M5Stack StopWatch community projects:

1. **[3110/M5WatchClicker](https://github.com/3110/M5WatchClicker)** *(MIT License)*  
   * *Inspiration:* Concept of combining a BLE HID presentation remote with a haptic speaker talk timer and overtime counter on M5Stack hardware.
   * *Original Rewrite in AmaneSer OS:* [`AppEstela`](src/apps/AppEstela.cpp) was written from scratch on `NimBLE-Arduino` (`1.4.x`) with strict on-demand `init()`/`deinit(true)` lifecycle, 2.4 GHz Wi-Fi PHY coexistence guards in `SystemCore`, NVS preset persistence, perimeter Talk Timer band, and `Signature::Wake` golden-ratio rendering.
2. **[omiya-bonsai/STOPWATCH-FluidBox](https://github.com/omiya-bonsai/STOPWATCH-FluidBox)**  
   * *Inspiration:* Real-time particle-grid FLIP/PIC fluid simulation driven by the M5Stack StopWatch 6-axis BMI270 IMU and touch interaction.
   * *Original Rewrite in AmaneSer OS:* [`AppFlujo`](src/apps/AppFlujo.cpp) implements a custom `AppBase`-integrated 420-particle / `32×32` MAC-grid FLIP solver confined strictly to the circular `R_HERO = 144 px` vessel, with on-demand BMI270 gyro control (`0x0E` ↔ `0x04`), a 30-second IMU stillness auto-sleep detector, AmaneSer semantic material palettes (`AGUA`, `ORO`, `MAGMA`), and dual-mode switching with the existing Watercolor canvas.

**Core Libraries & Open APIs:** `M5Unified` & `M5GFX` (MIT), `NimBLE-Arduino` (Apache-2.0), `ArduinoJson` (MIT), `QRCode` (MIT), `ESP Web Tools` (Apache-2.0), `Jost*` font (SIL OFL 1.1), and `Open-Meteo` free non-commercial weather & air-quality APIs.
