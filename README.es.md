# AmaneSer OS 2.0 — M5Stack StopWatch (ESP32-S3)

> **Radio *Zero-Idle* · Renderizador Diferencial FNV-1a · Proporción Áurea en `static_assert` · 10 Apps Autónomas**  
> Sistema operativo autónomo para el **M5Stack StopWatch (C152 · 466×466 AMOLED · 450 mAh)** sin dependencia de proxy en PC.

🌐 **Portal Interactivo y Web Flasher 1-Clic:** Abre [`docs/index.html`](docs/index.html) (listo para GitHub Pages con **ESP Web Tools** y el simulador en vivo).  
🇬🇧 **English Contest README:** See [`README.md`](README.md).

---

## Compilar, Verificar y Cargar

```bash
# 1. Suite automatizada de contraste WCAG, paridad C++/HTML y traslapes geométricos
python3 tools/check_contrast.py
python3 tools/check_parity.py
node tools/check_layout.js

# 2. Compilar y cargar con PlatformIO
pio run
pio run -t upload

# 3. Empaquetar binarios para GitHub Pages + ESP Web Tools
python3 tools/build_release.py

# 4. Capturar telemetría real de descarga por USB-CDC ('b') y graficar
python3 tools/benchmark_battery.py record --interval 15 --out bench.csv
python3 tools/benchmark_battery.py plot bench.csv --out docs/battery_benchmark.svg
```

---

## Arquitectura Energética (*Zero-Idle Radio*)

1. **Wi-Fi apagado por defecto (`WIFI_OFF`):** Solo conecta brevemente al arrancar para sincronizar NTP (tope 12 s) y se apaga hasta que una app lo solicite.
2. **Escalado dinámico de CPU (`80 MHz ↔ 240 MHz`):** En reposo visual y sesiones largas (`Alba`, `Órbita`, `Meditar`) la CPU baja a `80 MHz`, subiendo a `240 MHz` al tocar o simular fluidos.
3. **Coexistencia limpia `NimBLE` ↔ `Wi-Fi`:** `AppEstela` levanta `NimBLE` solo en `onEnter()` y lo libera por completo en `onExit()` (`NimBLEDevice::deinit(true)` + ventana de guarda de 80 ms), reinicializando limpiamente el PHY Wi-Fi cuando `AppAire` o `AppSistema` lo necesitan.
4. **Auto-reposo por quietud en `AppFlujo`:** Activa el giroscopio BMI270 (`0x0E`) únicamente dentro de `FluidBox`; si el reloj permanece 30 s inmóvil sobre el escritorio, apaga el giroscopio (`0x04`) y permite dormir la pantalla.
5. **Cascada autónoma y caché RTC de 20 min en `AppAire`:** Prioridad 1 `SENSOR` (`KAL-MONITOR`, timeout 2.5 s) → Prioridad 2 `WEB` (**Open-Meteo** HTTPS gratuito con autodetección única de ubicación por IP y fallback configurable en el portal cautivo `192.168.4.1`) → Prioridad 3 `DEMO` offline realista. Tras recibir el JSON, guarda la marca temporal en el RTC `RX8130CE` y apaga el Wi-Fi al instante (`WIFI_OFF`).

---

## Corona de 10 Aplicaciones (`Nexo`)

| Puesto | App | Controles y Funciones |
| :---: | :--- | :--- |
| **1** | **`ALBA`** | Reloj digital `Hero`, reloj de sol (tocar centro), alarma táctil (`+1H`, `ON/OFF`, `+5M`) y 3 melodías Fibonacci |
| **2** | **`ORBITA`** | Pomodoro autónomo (`25 / 5 / 20 min`). Tocar pausa/inicia; **Botón B** reinicia |
| **3** | **`MEDITAR`** | App independiente (`5 / 20 / 40 min`, persistido en NVS) con eclipse a `80 MHz` y cierre háptico `LATIDO` |
| **4** | **`RESPIRAR`** | App 100 % offline con 8 ritmos (`Calma` 1:4:2 y `Equilibrio` 1:1:1, NVS) y cierre `CUENCO` |
| **5** | **`ESTELA`** | Clicker **BLE HID nativo** (`AmaneSer Estela`) + **Talk Timer** (`10..60 min`, avisos hápticos a 5 min / 1 min / `00:00` y overtime `+MM:SS`). **Botón B** o derecha avanza; abajo alterna pantalla negra (`'b'`) |
| **6** | **`FLUJO`** | Simulador hidrodinámico **FLIP/PIC** en vasija circular (`R_HERO = 144 px`) con IMU 6 ejes y salpicaduras táctiles. **Botón B** alterna con modo Acuarela |
| **7** | **`RULETA`** | Ruleta de decisiones (`2..12` divisiones, `SI/NO` en 2) con giro táctil tangencial, trinquete háptico por sector y giro aleatorio con **Botón B** |
| **8** | **`NADIR`** | Nivel de burbuja IMU calibrable (tocar o **Botón B** fija el plano cero) |
| **9** | **`AIRE`** | Monitor ambiental en cascada (`SENSOR` / `WEB` / `DEMO`) con caché RTC de 20 min. Tocar o **Botón B** fuerza refresco |
| **10** | **`SISTEMA`** | Portal cautivo (`192.168.4.1`: Wi-Fi cifrado AES-256-CBC + Lat/Lon + URL `KAL-MONITOR`), Fecha/Hora, Brillo (`SUAVE/NORMAL/ALTO`), Auto-apagado (`15/30/60 s`), Modo Noche, Melodía y Batería |

Las antiguas apps dependientes de PC (`AppOnda` y `AppFugaz`) se conservan archivadas tras `#ifdef AMANESER_ENABLE_PC_APPS`.

---

## Créditos y Licencias de Terceros

* **[3110/M5WatchClicker](https://github.com/3110/M5WatchClicker)** *(MIT)* — Inspiración conceptual para la integración de clicker BLE HID + *Talk Timer* en `AppEstela` (reescritura propia sobre `NimBLE-Arduino` con ciclo de vida bajo demanda y coexistencia Wi-Fi).
* **[omiya-bonsai/STOPWATCH-FluidBox](https://github.com/omiya-bonsai/STOPWATCH-FluidBox)** — Inspiración física FLIP/PIC para `AppFlujo` (reescritura propia confinada al círculo `R_HERO = 144 px`, con detector de quietud de 30 s, giroscopio bajo demanda y modo dual Acuarela).
* **Bibliotecas y APIs:** `M5Unified` / `M5GFX`, `NimBLE-Arduino`, `ArduinoJson`, `QRCode`, `ESP Web Tools`, tipografía `Jost*` (SIL OFL 1.1) y `Open-Meteo`.
