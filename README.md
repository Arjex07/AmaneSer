# AmaneSer OS 2.0 — Autonomous Golden-Ratio Smartwatch OS for M5Stack StopWatch

> **Zero-Idle Radio · Lock-Free FNV-1a Tile Renderer · Compile-Time Golden Ratio (`φ`) · 10 Autonomous Crown Apps**  
> Built for **M5Stack StopWatch (C152 · ESP32-S3 · 466×466 CO5300 AMOLED · 450 mAh Li-Po)** — zero PC-proxy dependencies.

🌐 **Interactive Portal & 1-Click Web Flasher:** [https://arjex07.github.io/AmaneSer/](https://arjex07.github.io/AmaneSer/) (**ESP Web Tools** · [Interactive Infographic](https://arjex07.github.io/AmaneSer/infografia.html?lang=en) · [Live `ES/EN` 466×466 Web Simulator](https://arjex07.github.io/AmaneSer/simulator.html?lang=en)).  
🇪🇸 **Documentación en Español:** Ver [`README.es.md`](README.es.md).  
👤 **Author:** **José Chávez Pérez** — [LinkedIn](https://www.linkedin.com/in/jose-chavez-perez/)

---

## The Story Behind AmaneSer OS 2.0

### 1. Reading the Name
**AmaneSer** carries two layers of meaning at once:
* ***Amanecer* (Dawn):** The exact moment the day begins—when light is still clean, calm, and nothing has demanded your attention yet.
* ***Ser* (To Be):** Staying present in what you are doing, instead of being fragmented across screens and notifications.

At the center of the watch sits **Nexo** (*Nexus*): the hub where all ten tools are arranged in a circle (`36°` each). No endless lists, no buried menus—everything lives a single gesture away, like points on a compass.

### 2. What Each App Means
The names do not describe buttons or technical categories; they name states of the day and simple physical laws:
* **ALBA** (*Dawn*): First light. Time measured without haste, accompanied by the arc of the sun and a falcon silhouette gliding across the sky on the hour.
* **RESPIRAR** (*Breathe*): Returning to the body's rhythm before stepping into the inertia of the day.
* **MEDITAR** (*Meditate*): Making space. A slow eclipse that quiets visual noise and lets silence run.
* **ÓRBITA** (*Orbit*): Holding trajectory. Entering a deep-work block (`25/5`) without drifting off axis.
* **ESTELA** (*Wake*): The trail you leave when speaking in front of others—advancing slides smoothly without breaking your train of thought.
* **FLUJO** (*Flow*): Letting go of rigidity. Water and color responding to the weight of your hand to think in motion.
* **RULETA** (*Wheel*): Handing low-stakes choices over to chance. Unblocking small decisions in two seconds.
* **NADIR**: In astronomy, the exact point directly beneath your feet—the true vertical. Here, finding the exact level plane of physical objects on a desk.
* **AIRE** (*Air*): Looking outward. Checking real environmental conditions before stepping outside, without staying tethered to the network.
* **SISTEMA** (*System*): The quiet workshop behind the dial—adjust the instrument once, then forget about it for the rest of the week.

### 3. A Day Told by the Watch
* **07:10 — ALBA:** The room is still dim. On the nightstand there is no phone lighting up with overnight messages—only the black circle of the watch. A short Fibonacci melody wakes you gently over warm dawn light and clean typography.
* **07:20 — RESPIRAR:** Before checking email or rushing out, you open *Respirar*. The halo expands and contracts in your hand: five slow *Calma* cycles followed by three *Equilibrio* cycles, guided by soft haptic pulses.
* **09:00 — ÓRBITA:** At your desk with coffee and work open, *Órbita* sits beside you. No alerts, no pop-ups—just a 25-minute focus block running at `80 MHz`. A quiet pulse tells you when it is time to stand up for five minutes.
* **11:30 — ESTELA:** Time to present to a team. You open *Estela* and the tiny green LED turns on—for the first time all morning, the watch powers up a radio. You advance slides with a thumb tap without looking at the laptop. With five minutes left, a discreet double haptic pulse warns you silently. When the talk ends, you exit the app and Bluetooth shuts completely off again.
* **14:30 — FLUJO & RULETA:** A short pause after lunch. You tilt the watch in *Flujo* and 420 particles of fluid slide with the weight of your wrist while you organize an idea. Moments later, faced with a minor choice not worth overthinking, you spin *Ruleta*: a soft tactile ratchet under your finger, `YES` or `NO`, and you move on.
* **16:15 — NADIR:** Mid-afternoon calls for something physical—hanging a frame, leveling a camera or a workbench. You set the watch down in *Nadir*, tap once to tare, nudge a millimeter, and a brief vibration confirms you are level within `0.75°`.
* **18:00 — AIRE:** Before heading out, you open *Aire*. For a couple of seconds the watch wakes Wi-Fi, queries your local sensor or city air quality, caches the reading in RTC memory, and cuts the radio right back off. You know the air and temperature outside without ever opening a feed.
* **20:30 — MEDITAR:** Back home, you set twenty minutes in *Meditar*. The screen barely breathes as a slow eclipse unfolds; a gentle heartbeat pulse brings you back when time is up.
* **22:45 — ALBA (Night Mode) & SISTEMA:** The watch returns to the nightstand. Brightness drops to minimum, the green LED stays dark, and the OS rests with zero idle radio traffic. All day long it accompanied what you chose to do—wake, focus, present, measure, pause, step outside—and never once demanded attention you did not give it first.

### 4. Craft Details That Anchor the Story
In AmaneSer OS 2.0, aesthetics are not decoration layered on top of code—they are how math and embedded engineering turn into tangible calm:
* **Golden Ratio (φ) as visual rest:** Every radial dimension follows the golden ratio (φ), enforced at compile time (`static_assert`) and automatically audited across **74 bilingual screens (`ES` + `EN`)** for effortless readability.
* **Interactive Sundial:** Digital clocks fragment the day into anxious, isolated minutes. The sundial in *Alba* restores the full arc of daylight—showing not just what time it is, but where you stand in the day.
* **Hourly Falcon Silhouette:** Instead of a mechanical beep, each turn of the hour—or a tap on the upper sky—glides a falcon silhouette across the golden light: a quiet, poetic cue to look up from the desk.
* **Fibonacci Melodies & Organic Haptics:** Sound and touch follow natural intervals rather than harsh alarms—Fibonacci wake melodies paired with recognizable tactile metaphors (a heartbeat closing meditation, a singing bowl ending breathwork, a mechanical ratchet on the decision wheel).
* **Pure AMOLED Black (`#000000`) & Silent LED:** On AMOLED, pure black means completely powered-off pixels—letting the UI float borderless on glass, saving battery, and preventing light pollution alongside a default-off status LED.

---

## Core Engineering Highlights

AmaneSer OS 2.0 is engineered from the ground up around deterministic hardware performance, mathematical typography, and extreme battery conservation on a compact 450 mAh wearable cell:

### 1. Zero-Idle Radio & Dynamic Clock Scaling (`SystemCore`)
* **Wi-Fi OFF by default (`0 mA`):** After a brief boot-time NTP sync (auto-capped at 12 s), the Wi-Fi modem shuts down completely (`WIFI_OFF`).
* **Strict On-Demand Radios & 2.4 GHz PHY Coexistence:** `AppEstela` initializes `NimBLE-Arduino` strictly in `onEnter()` and releases the entire BT stack (`NimBLEDevice::deinit(true)`) with an 80 ms PHY guard window in `onExit()`, guaranteeing clean Wi-Fi recovery when `AppAire` or `AppSistema` subsequently requests network access.
* **Dynamic `80 MHz ↔ 240 MHz` CPU Scaling:** Automatically downclocks the ESP32-S3 to `80 MHz` during stationary screens and long focus sessions (`Alba`, `Órbita`, `Meditar`), scaling back up to `240 MHz` only during active touch interaction, transitions, or fluid physics.
* **30-Second IMU Stillness Auto-Sleep (`AppFlujo`):** The BMI270 gyroscope (`0x0E`) powers up exclusively inside `AppFlujo`'s FLIP solver and automatically drops back to accelerometer-only (`0x04`) and allows screen sleep if left stationary on a desk for 30 s.
* **20-Minute RTC Cache (`AppAire`):** Environmental data is stamped against the external `RX8130CE` RTC and Wi-Fi is immediately powered down (`WIFI_OFF`) the instant the JSON burst completes.

![AmaneSer OS 2.0 Hardware Power Telemetry](docs/battery_benchmark.svg)
*Real **12-hour unplugged** hardware discharge telemetry captured offline in NVS from the M5Stack StopWatch (`240` samples via `tools/benchmark_battery.py dump`): **`78% → 51%` (`3.93 → 3.76 V`) in `12.0 h`** (~`44 h` projected full-charge autonomy on a `450 mAh` cell; **`~54 h` standby at `1.83%/h` / `~8.2 mA`**), **`WIFI_OFF` 100%**, **`BLE` OFF 100%**, **`80 MHz` CPU 99%**.*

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
* `node tools/check_layout.js` — Executes the simulator on an instrumented canvas using exact glyph advance tables parsed directly from `include/fonts/Jost_*.h`, verifying **74 screens (`37` scenes × `ES`/`EN`)** for glyph-vs-glyph, glyph-vs-shape, glyph-vs-stroke collisions, circular bezel containment, and zero fractional font shrinking.

---

## The 10-App Autonomous Crown (`Nexo`)

| Slot | Angle | App | Capabilities |
| :---: | :---: | :--- | :--- |
| **1** | `0°` | **`ALBA`** | Digital `Hero` clock, interactive Sundial, persistent touch alarm & Fibonacci audio melodies |
| **2** | `36°` | **`ORBITA`** | Autonomous Pomodoro timer (`25 / 5 / 20 min`) running at `80 MHz` |
| **3** | `72°` | **`MEDITAR`** | Standalone mindfulness eclipse (`5 / 20 / 40 min`, NVS persisted, `LATIDO` closure) |
| **4** | `108°` | **`RESPIRAR`** | 100% offline guided breathing (`Calma` 1:4:2 & `Equilibrio` 1:1:1, `CUENCO` closure) |
| **5** | `144°` | **`ESTELA`** | Native **NimBLE HID** presentation clicker (`KEY_RIGHT`/`KEY_LEFT`/`'b'`) + haptic **Talk Timer** (`10..60 min` + `+MM:SS` overtime) |
| **6** | `180°` | **`FLUJO`** | Real-time 420-particle **FLIP/PIC** circular fluid solver (6-axis IMU + touch splashes + 30 s stillness auto-sleep) & translucent wet-on-wet **Watercolor** mode (`BtnB`) |
| **7** | `216°` | **`RULETA`** | Configurable `2–12` division Decision Wheel (`SI/NO` ↔ `YES/NO` on 2), tangential touch spin physics & per-sector haptic ratchet |
| **8** | `252°` | **`NADIR`** | Calibratable 2-axis IMU precision bubble level (`±0.75°`) |
| **9** | `288°` | **`AIRE`** | Zero-dead-screen 3-tier cascade (**1. `SENSOR`** `KAL-MONITOR V17` Cardputer + Bosch BME688 → **2. `WEB`** Open-Meteo HTTPS + IP geo → **3. `DEMO`** offline), proportional arcs, `TAP` detail view (`eCO₂`/`Mold`/`Gas Leak` or `PM2.5`/`PM10`), 20-min RTC + NVS cache & instant `WIFI_OFF` |
| **10** | `324°` | **`SISTEMA`** | Captive portal (`192.168.4.1` with AES-256-CBC Wi-Fi + Geo Lat/Lon), RTC Date/Time editor, Brightness (`89/144/233`), Auto-Sleep (`15/30/60 s`), Language (`ES/EN`), Night Mode, Melodies & PMIC telemetry |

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

**Core Libraries & Open APIs:** `M5Unified` & `M5GFX` (MIT), `NimBLE-Arduino` (Apache-2.0), `ArduinoJson` (MIT), `ESP Web Tools` (Apache-2.0), `Jost*` font (SIL OFL 1.1), and `Open-Meteo` free non-commercial weather & air-quality APIs.
