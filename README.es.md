# AmaneSer OS 2.0 — M5Stack StopWatch (ESP32-S3)

> **Radio *Zero-Idle* · Renderizador Diferencial FNV-1a · Proporción Áurea en `static_assert` · 10 Apps Autónomas**  
> Sistema operativo autónomo para el **M5Stack StopWatch (C152 · 466×466 AMOLED · 450 mAh)** sin dependencia de proxy en PC.

🌐 **Portal Interactivo y Web Flasher 1-Clic:** [https://arjex07.github.io/AmaneSer/](https://arjex07.github.io/AmaneSer/) (**ESP Web Tools** · [Infografía Interactiva](https://arjex07.github.io/AmaneSer/infografia.html) · [Simulador en vivo `ES/EN`](https://arjex07.github.io/AmaneSer/simulator.html)).  
🇬🇧 **English Contest README:** Ver [`README.md`](README.md).  
👤 **Autor:** **José Chávez Pérez** — [LinkedIn](https://www.linkedin.com/in/jose-chavez-perez/)

---

## La narrativa de AmaneSer OS 2.0

### 1. Cómo se lee el nombre
**AmaneSer** se lee en dos capas a la vez:
* **Amanecer:** el momento exacto en que empieza el día, cuando todavía hay calma, luz limpia y nada te ha reclamado atención todavía.
* **Ser:** estar presente en lo que haces, en lugar de estar fragmentado entre pantallas y notificaciones.

En el centro del reloj está **Nexo**: el punto de unión donde las diez herramientas se ordenan en círculo (`36°` cada una). No hay listas infinitas ni menús profundos; todo vive a un gesto de distancia, como los puntos de una brújula.

### 2. Qué significa cada aplicación
Los nombres no describen botones ni categorías técnicas; nombran estados del día y leyes físicas simples:
* **ALBA:** La primera luz. El tiempo medido sin apuro, acompañado por el paso del sol y un halcón que cruza cada hora en punto.
* **RESPIRAR:** Volver al ritmo del cuerpo antes de entrar en la inercia del día.
* **MEDITAR:** Hacer espacio. Un eclipse que baja el ruido visual y deja correr el silencio.
* **ÓRBITA:** Mantenerse en trayectoria. Entrar en un bloque de trabajo profundo (`25/5`) sin salirte del eje.
* **ESTELA:** La huella que dejas cuando hablas o expones frente a otros. Te permite avanzar sin mirar atrás ni interrumpir el hilo.
* **FLUJO:** Soltar la rigidez. Agua y color que responden al peso de tu mano para pensar en movimiento.
* **RULETA:** Delegar al azar lo que no merece demasiado análisis. Destrabar decisiones pequeñas en dos segundos.
* **NADIR:** En astronomía, el punto exacto bajo tus pies, la vertical perfecta. Aquí es encontrar el plano justo de las cosas físicas sobre la mesa.
* **AIRE:** Mirar hacia afuera. Saber cómo está el entorno real antes de salir, sin quedarte pegado a la red.
* **SISTEMA:** El taller silencioso detrás de la carátula. Donde ajustas el instrumento una vez para olvidarte de él el resto de la semana.

### 3. Un día normal contado por el reloj
* **07:10 — ALBA:** La habitación todavía está en penumbra. En el velador no hay un teléfono iluminándose con mensajes de la madrugada; solo el círculo negro del reloj. Una melodía corta te despierta sin sobresalto. La pantalla muestra la luz cálida del amanecer y la hora limpia, sin números de más.
* **07:20 — RESPIRAR:** Antes de revisar correos o salir corriendo, abres *Respirar*. El halo se expande y se recoge en tu mano. Cinco ciclos lentos de calma y tres de equilibrio, guiados por pulsos suaves en la palma. En pocos minutos el cuerpo ya está despierto y presente.
* **09:00 — ÓRBITA:** Ya en el escritorio, con café y el trabajo abierto, pones *Órbita* a un costado. No hay alertas ni ventanas emergentes: solo un bloque de veinticinco minutos en trayectoria. Cuando el ciclo termina, un pulso discreto te avisa que es momento de levantarte cinco minutos.
* **11:30 — ESTELA:** Toca presentar un proyecto frente a un equipo. Abres *Estela* y el pequeño LED verde se enciende: por primera vez en la mañana, el reloj activa una radio. Avanzas las diapositivas con un toque del pulgar sin mirar el computador. Cuando quedan cinco minutos, un doble pulso en la palma te avisa sin que nadie en la sala lo note. Al terminar la charla, sales de la aplicación y el Bluetooth vuelve a apagarse por completo.
* **14:30 — FLUJO y RULETA:** Después de almuerzo hay una pausa corta antes de retomar la tarde. Inclinas el reloj en *Flujo* y el líquido se mueve con el peso de tu muñeca mientras ordenas una idea en silencio. Minutos después, frente a una decisión menor que no vale la pena sobrepensar, giras *Ruleta*: un trinquete suave en los dedos, `SÍ` o `NO`, y sigues adelante.
* **16:15 — NADIR:** A media tarde toca ajustar algo concreto en el taller o en el escritorio: colgar un marco, nivelar una cámara o una superficie. Apoyas el reloj en *Nadir*. Un toque para tarar el plano, mueves un milímetro y una vibración breve te confirma que estás dentro de menos de `0.75°`.
* **18:00 — AIRE:** Antes de salir a caminar o volver a casa, abres *Aire*. En un par de segundos el reloj despierta el Wi-Fi, consulta tu sensor local o el cielo de la ciudad, guarda el dato en memoria y vuelve a cortar la conexión. Sabes cómo está la calidad del aire y la temperatura afuera, sin haber entrado a ninguna red social para averiguarlo.
* **20:30 — MEDITAR:** De vuelta en casa, antes de cerrar la jornada, dejas veinte minutos en *Meditar*. La pantalla apenas respira con un eclipse lento. Cuando termina el tiempo, un latido suave te trae de regreso.
* **22:45 — ALBA (Modo Noche) y SISTEMA:** El reloj vuelve al velador. La pantalla baja al mínimo, el LED verde permanece apagado para no invadir la oscuridad y el sistema descansa sin buscar señal ni gastar energía en vano. Durante todo el día te acompañó en lo que hiciste —despertar, enfocar, exponer, medir, pausar, salir— y nunca te pidió atención que no le hayas dado tú primero.

### 4. Los detalles que sostienen la historia
En AmaneSer OS 2.0, los detalles estéticos no son decoración pegada encima del código; son la forma en que el reloj convierte matemáticas e ingeniería en calma tangible:
* **La proporción áurea (φ) como descanso visual:** Toda la geometría radial del sistema sigue la proporción áurea (φ), verificada en tiempo de compilación (`static_assert`) y auditada automáticamente en **74 pantallas bilingües (`ES` + `EN`)**. El ojo humano reconoce esas proporciones como algo natural —las mismas de la relojería clásica o la naturaleza— y por eso la pantalla se lee sin esfuerzo ni fatiga visual.
* **El reloj de sol interactivo:** Los relojes digitales suelen fragmentar el día en minutos ansiosos y aislados. El reloj de sol en *Alba* te devuelve la noción del arco completo de la jornada: no solo ves qué hora es, sino cuánta luz queda y en qué tramo del día estás parado.
* **El halcón en la hora en punto:** En lugar de un pitido mecánico o una alerta intrusiva, cada cambio de hora —o cuando tocas el cielo superior— cruza la silueta de un halcón sobre la luz dorada. Es un gesto mínimo y poético: un recordatorio silencioso para levantar la vista del escritorio, tomar perspectiva y notar el paso del tiempo.
* **Melodías Fibonacci y háptica orgánica:** El sonido y el tacto siguen ritmos naturales, nunca alarmas estridentes. Las melodías construidas sobre relaciones de Fibonacci acompañan el despertar con un ascenso amable, mientras que los patrones hápticos imitan sensaciones físicas reconocibles: un latido al cerrar una meditación, un cuenco al terminar de respirar, o el trinquete mecánico de la ruleta bajo los dedos.
* **El negro puro AMOLED (`#000000`) y el silencio del LED:** En una pantalla AMOLED, el negro puro no es un color pintado: son píxeles completamente apagados. Eso hace que la interfaz flote sobre el cristal sin bordes artificiales, ahorra batería y evita la contaminación luminosa. Acompañado por el LED verde apagado por defecto, el reloj respeta el espacio físico donde está —especialmente de noche.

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

![Telemetría Energética Real de AmaneSer OS 2.0](docs/battery_benchmark.svg)
*Telemetría real de **12 horas desconectado** capturada offline en NVS desde el M5Stack StopWatch (`240` muestras vía `tools/benchmark_battery.py dump`): **`78 % → 51 %` (`3.93 → 3.76 V`) en `12.0 h`** (~`44 h` de autonomía proyectada en `450 mAh`; **`~54 h` en espera a `1.83 %/h` / `~8.2 mA`**), **`WIFI_OFF` 100 %**, **`BLE` apagado 100 %** y **CPU `80 MHz` 99 %**.*

---

## Corona de 10 Aplicaciones (`Nexo`)

| Puesto | App | Controles y Funciones |
| :---: | :--- | :--- |
| **1** | **`ALBA`** | Reloj digital `Hero`, reloj de sol (tocar centro), alarma táctil (`+1H`, `ON/OFF`, `+5M`) y 3 melodías Fibonacci |
| **2** | **`ORBITA`** | Pomodoro autónomo (`25 / 5 / 20 min`). Tocar pausa/inicia; **Botón B** reinicia |
| **3** | **`MEDITAR`** | App independiente (`5 / 20 / 40 min`, persistido en NVS) con eclipse a `80 MHz` y cierre háptico `LATIDO` |
| **4** | **`RESPIRAR`** | App 100 % offline con 8 ritmos (`Calma` 1:4:2 y `Equilibrio` 1:1:1, NVS) y cierre `CUENCO` |
| **5** | **`ESTELA`** | Clicker **BLE HID nativo** (`AmaneSer Estela`) + **Talk Timer** (`10..60 min`, avisos hápticos a 5 min / 1 min / `00:00` y overtime `+MM:SS`). **Botón B** o derecha avanza; abajo alterna pantalla negra (`'b'`) |
| **6** | **`FLUJO`** | Simulador hidrodinámico **FLIP/PIC** en vasija circular (`R_HERO = 144 px`) con IMU 6 ejes y salpicaduras táctiles. **Botón B** alterna con **Acuarela real** translúcida (*wet-on-wet*) |
| **7** | **`RULETA`** | Ruleta de decisiones (`2..12` divisiones, `SÍ/NO` ↔ `YES/NO` en 2) con giro táctil tangencial, trinquete háptico por sector y giro aleatorio con **Botón B** |
| **8** | **`NADIR`** | Nivel de burbuja IMU calibrable en `±0.75°` (tocar o **Botón B** fija el plano cero) |
| **9** | **`AIRE`** | Monitor ambiental en cascada (`KAL-MONITOR V17` Cardputer + Bosch BME688 → Open-Meteo HTTPS → `DEMO`), arcos proporcionales, doble vista con toque (`eCO₂`/Moho/Fuga o `PM2.5`/`PM10`) y caché RTC + NVS de 20 min. **Botón B** fuerza refresco |
| **10** | **`SISTEMA`** | Portal cautivo (`192.168.4.1`: Wi-Fi cifrado AES-256-CBC + Lat/Lon + URL `KAL-MONITOR`), Fecha/Hora, Brillo (`SUAVE/NORMAL/ALTO`), Auto-apagado (`15/30/60 s`), Idioma (`ES/EN`), Modo Noche, Melodía y Batería |

Las antiguas apps dependientes de PC (`AppOnda` y `AppFugaz`) se conservan archivadas tras `#ifdef AMANESER_ENABLE_PC_APPS`.

---

## Créditos y Licencias de Terceros

* **[3110/M5WatchClicker](https://github.com/3110/M5WatchClicker)** *(MIT)* — Inspiración conceptual para la integración de clicker BLE HID + *Talk Timer* en `AppEstela` (reescritura propia sobre `NimBLE-Arduino` con ciclo de vida bajo demanda y coexistencia Wi-Fi).
* **[omiya-bonsai/STOPWATCH-FluidBox](https://github.com/omiya-bonsai/STOPWATCH-FluidBox)** — Inspiración física FLIP/PIC para `AppFlujo` (reescritura propia confinada al círculo `R_HERO = 144 px`, con detector de quietud de 30 s, giroscopio bajo demanda y modo dual Acuarela).
* **Bibliotecas y APIs:** `M5Unified` / `M5GFX`, `NimBLE-Arduino`, `ArduinoJson`, `ESP Web Tools`, tipografía `Jost*` (SIL OFL 1.1) y `Open-Meteo`.
