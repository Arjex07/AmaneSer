#include "SystemCore.h"

#include <esp_sntp.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_mac.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>
#include <math.h>
#include <string.h>
#include <time.h>

namespace {
bool isLeapYear(uint16_t year) {
  return year % 400 == 0 || (year % 4 == 0 && year % 100 != 0);
}

uint8_t calendarDays(uint16_t year, uint8_t month) {
  static const uint8_t days[] = {31, 28, 31, 30, 31, 30,
                                 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 0;
  if (month == 2 && isLeapYear(year)) return 29;
  return days[month - 1];
}

uint8_t weekDayFor(uint16_t year, uint8_t month, uint8_t day) {
  // Algoritmo de Sakamoto: 0=domingo, el mismo convenio usado por M5 RTC.
  static const uint8_t offsets[] = {0, 3, 2, 5, 0, 3,
                                    5, 1, 4, 6, 2, 4};
  uint16_t adjustedYear = year;
  if (month < 3) --adjustedYear;
  return static_cast<uint8_t>(
      (adjustedYear + adjustedYear / 4 - adjustedYear / 100 +
       adjustedYear / 400 + offsets[month - 1] + day) % 7);
}

enum class SynthWave : uint8_t { SINE, TRIANGLE };

struct SynthVoice {
  float frequency;
  float start;
  float duration;
  float volume;
  float attack;
  float release;
  SynthWave wave;
};

// Aviso por bateria baja. Dispara por debajo de LOW y se rearma por encima de
// CLEAR: sin esa separacion el valor, que se deriva del voltaje, cruzaria el
// umbral una y otra vez bajo carga.
constexpr int BATTERY_LOW = 10;
constexpr int BATTERY_CLEAR = 15;
constexpr uint32_t BATTERY_SAMPLE_MS = 2000;
// Techo de brillo en ahorro. Va como limite dentro de applyBrightness y no
// tocando baseBrightness, porque Prisma escribe ese valor al entrar y salir y
// desharia el ahorro sin querer.
constexpr uint8_t BATTERY_LOW_BRIGHTNESS = AmaneSerUI::BRIGHT_SAVING;

// Zona horaria de Chile continental, con su cambio estacional.
constexpr const char* AMANESER_TZ = "CLT4CLST,M9.1.6/24,M4.1.6/24";

// Margen entre apagar la pantalla y soltar la radio. Reducido a 8 segundos
// para evitar que el chip Wi-Fi consuma 100 mA de fondo innecesariamente.
constexpr uint32_t RADIO_SLEEP_DELAY_MS = 8000;

// Silencio antes de apagar la analogica de audio. Reabrirla cuesta unos 20 ms
// —delay(10) mas el bloque I2C del ES8311—, imperceptible en una campana o una
// alarma, y a cambio no se arrastra el consumo del amplificador todo el dia.
constexpr uint32_t AUDIO_IDLE_MS = 4000;

constexpr uint32_t MELODY_SAMPLE_RATE = 16000;
constexpr float MELODY_OUTPUT_GAIN = 4.0f;
}  // namespace

SystemCore::SystemCore()
    :
     mainCanvas(nullptr), launcherApp(nullptr), prismaApp(nullptr),
      currentApp(nullptr), isSleeping(false), ignoreNextReleaseA(false),
      ignoreNextReleaseB(false), ignoreNextReleasePWR(false),
      suppressWakeUntilButtonsReleased(false),
      wakeSuppressionUntil(0), lastFrameAt(0),
      transition(Transition::NONE), transitionStartedAt(0),
      pendingApp(nullptr), baseBrightness(AmaneSerUI::BRIGHT_BASE),
      batteryFiltered(-1.0f),
      batteryLevel(-1), batteryCharging(false), batteryChargeFull(false),
      batteryVoltageMv(0), vbusVoltageMv(0), usbDisconnectedAt(0),
      lowBatteryActive(false),
      dischargeAnchorLevel(-1), dischargeAnchorAt(0), minutesPerPoint(0),
      lowBatteryNotified(false), lowBatteryNoticeUntil(0),
      batLog{}, batLogCount(0), batLogStartSec(0), batLogLastSec(0), batLogWasOnUsb(true),
      wakeBtnHeldSince(0), wakeTouchDownAt(0), wakeFirstTapAt(0), wakeTouchWasDown(false),
      wakeFromTouchIrq(false), suppressSleepUntilButtonsReleased(false),
      suppressAppTouchUntilRelease(false), touchSuppressUntil(0),
      lastInteractionAt(0), smoothedFrameMicros(33000), autoSleepMs(30000),
      tileHash{}, forceFullPush(true), pushedBytes(0), peakPushedBytes(0),
      reportedPushedBytes(0), lastBatterySampleAt(0), frameBudgetLoggedAt(0),
      diagnosticsEchoed(false), reportedPeakMicros(0), reportedSlowFrames(0),
      peakAppMicros(0), peakLayerMicros(0), peakPushMicros(0),
      reportedAppMicros(0), reportedLayerMicros(0), reportedPushMicros(0),
      reportedFps(30), slowFrames(0), peakDrawMicros(0), nextRipple(0),
      alarmMelody(0), hapticStepCount(0), hapticStepIndex(0),
      hapticStepStartedAt(0), hapticActive(false), melodyPcm(nullptr),
      melodySampleCount(0), melodyNoteStartedAt(0), melodyActive(false),
      udpReady(false), lastPcProbeAt(0), lastPcSeenAt(0), pcName(""),
      pcAddress(), fugazUploadPort(4324), fugazUploadReady(false),
      driveReady(false), wifiServer(80),
      wifiState(WifiSetupState::CONNECTING), portalRoutesReady(false),
      portalSsid(""), pendingWifiSsid(""), pendingWifiPassword(""),
      connectedWifiSsid(""), wifiConnectStartedAt(0), wifiApplyAt(0),
      timeNetworkSynced(false), manualTimeOverride(false),
      audioIdleSince(0), wifiEverConnected(false), radioSuspended(false),
      bootTimeSyncActive(true), bleActive(false), bleReleasedAt(0),
      activeCpuMhz(240), imuI2cAddr(0), imuGyroEnabled(false),
      sleepStartedAt(0),
      rtcLostPower(false),
      lastRtcRefreshAt(0),
      pmicLedState(true),
      geoLat(-33.4372f), geoLon(-70.6506f), geoConfigured(false),
      englishMode(false), customEnvmonUrl("")  {
  for (auto &ripple : ripples) {
    ripple = {0, 0, 0, 0, false};
  }
}

SystemCore::~SystemCore() {
  M5.Speaker.stop();
  if (melodyPcm) heap_caps_free(melodyPcm);
  stopWifiPortal();
  udp.stop();
  preferences.end();
  if (mainCanvas)
    delete mainCanvas;
}

// Diagnostico de nitidez. El respaldo a 8 bits de begin() es silencioso salvo
// por una linea de log, y a 256 colores con paleta las transiciones bandean:
// eso se ve como relieve. Aqui queda dicho en claro que profundidad quedo.
void SystemCore::startTimeSync() {
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  // Reponer la zona DESPUES, siempre. configTime termina en setTimeZone(), que
  // hace setenv("TZ", "UTC0DST0") y borra la que se acaba de poner. El desfase
  // resultante es exactamente el de la zona: cuatro horas.
  setenv("TZ", AMANESER_TZ, 1);
  tzset();
}

void SystemCore::logDiagnostics() {
  Serial.printf("[AmaneSer] panel %dx%d prof=%d | lienzo %dx%d prof=%d %s\n",
                M5.Display.width(), M5.Display.height(),
                M5.Display.getColorDepth(),
                mainCanvas ? mainCanvas->width() : 0,
                mainCanvas ? mainCanvas->height() : 0,
                mainCanvas ? mainCanvas->getColorDepth() : 0,
                (mainCanvas && mainCanvas->getColorDepth() == 16)
                    ? "OK" : "<-- DEGRADADO");
  Serial.printf("[AmaneSer] offset de volcado %d,%d %s | psram libre %u KB\n",
                (M5.Display.width() - AmaneSerUI::WIDTH) / 2,
                (M5.Display.height() - AmaneSerUI::HEIGHT) / 2,
                ((M5.Display.width() - AmaneSerUI::WIDTH) / 2) % 2 ? "(impar)"
                                                                  : "(par)",
                static_cast<unsigned>(ESP.getFreePsram() / 1024));
}

// Cadencia de fotograma segun lo que ocurre en pantalla.
//
// Medido en el reloj: un fotograma completo cuesta 69 ms en Nexo y 103 en
// Flujo, de los cuales 32 son el volcado de los 424 KB al panel, fijos. A 30
// fps eso es un bus saturado permanentemente para repintar un reloj que cambia
// una vez por segundo.
//
// Asi que el ritmo rapido se reserva para cuando de verdad hay movimiento. En
// reposo se baja a 5 fps, que sigue refrescando el segundero con menos de 200 ms
// de retraso y libera el 85 % del trabajo.
namespace {
// Firma de una tesela. FNV-1a sobre palabras de 32 bits: dos pixeles por
// iteracion, y el ancho del lienzo (466) y el lado de la tesela (34) son pares,
// asi que el arranque de cada fila siempre cae alineado.
//
// Una colision daria una tesela sin refrescar. Con 32 bits, 196 teselas y 30
// fotogramas por segundo la probabilidad es de una cada varios meses de uso
// continuo, y el siguiente cambio en esa tesela la corrige.
uint32_t hashTileImpl(const uint16_t* buffer, int band, int col, int tile,
                      int width, int height) {
    const int y0 = band * tile;
    const int y1 = min((band + 1) * tile, height);
    const int w0 = (col * tile) / 2;
    const int w1 = min((col + 1) * tile, width) / 2;
    uint32_t value = 2166136261u;
    for (int y = y0; y < y1; ++y) {
        const uint32_t* row =
            reinterpret_cast<const uint32_t*>(buffer + y * width);
        for (int i = w0; i < w1; ++i) {
            value = (value ^ row[i]) * 16777619u;
        }
    }
    return value;
}
}  // namespace

uint32_t SystemCore::hashTile(const uint16_t* buffer, int band, int col) const {
    return hashTileImpl(buffer, band, col, TILE, AmaneSerUI::WIDTH,
                        AmaneSerUI::HEIGHT);
}

// Envia al panel solo las teselas que cambiaron.
//
// EL PROBLEMA. Medido en el reloj, volcar el lienzo entero cuesta 32 ms, la
// mitad del fotograma, identicos en Nexo, Alba y Flujo: son siempre los mismos
// 424 KB de PSRAM al panel. El bus ya va a 80 MHz QSPI con DMA. Con volcado
// completo ningun fotograma baja de ~35 ms, asi que los 30 fps no existen.
//
// LA DECISION. El cambio se detecta AQUI, comparando el lienzo consigo mismo,
// en vez de pedir a cada app que declare su region. Con once apps declarando
// rectangulos bastaria con que una se equivocara para dejar pixeles fantasma
// que ademas solo aparecerian en ciertos estados. Esto es correcto por
// construccion y no toca ninguna app.
//
// EL PRECIO. Hay que leer el lienzo entero para saber que cambio: una pasada de
// 424 KB de PSRAM, unos 5 ms. Se cambia una lectura barata por un envio caro.
// En una pantalla estatica se envian cero bytes; en el peor caso —si cambia
// todo— se paga la lectura de mas. Como casi ninguna pantalla cambia entera,
// sale a favor.
//
// El recorrido va por bandas de filas completas para que los accesos a PSRAM
// sean secuenciales: recorrer tesela a tesela saltaria por la memoria y perderia
// el streaming de la cache.
uint32_t SystemCore::pushCanvas() {
    const int offsetX = max(0, (M5.Display.width() - AmaneSerUI::WIDTH) / 2);
    const int offsetY = max(0, (M5.Display.height() - AmaneSerUI::HEIGHT) / 2);

    const uint16_t* buffer =
        static_cast<const uint16_t*>(mainCanvas->getBuffer());
    // Sin lienzo de 16 bits el recorrido por uint32 no vale: se vuelca entero.
    if (!buffer || mainCanvas->getColorDepth() != 16) {
        mainCanvas->pushSprite(offsetX, offsetY);
        return AmaneSerUI::WIDTH * AmaneSerUI::HEIGHT * 2;
    }

    if (forceFullPush) {
        forceFullPush = false;
        mainCanvas->pushSprite(offsetX, offsetY);
        // Las firmas quedan al dia para que el proximo fotograma compare bien.
        for (int band = 0; band < TILES_Y; ++band) {
            for (int col = 0; col < TILES_X; ++col) {
                tileHash[band * TILES_X + col] = hashTile(buffer, band, col);
            }
        }
        return AmaneSerUI::WIDTH * AmaneSerUI::HEIGHT * 2;
    }

    uint32_t sent = 0;
    for (int band = 0; band < TILES_Y; ++band) {
        const int y = band * TILE;
        const int height = min((band + 1) * TILE, AmaneSerUI::HEIGHT) - y;

        // Se envia cada TRAMO contiguo de teselas cambiadas por separado, no
        // del primer al ultimo cambio de la banda. En Flujo el cursor deja dos
        // zonas distintas —de donde se fue y a donde llego— y unirlas mandaba
        // todo el hueco intermedio sin que hubiera cambiado nada: medido, 23,5 %
        // del lienzo por fotograma.
        //
        // El limite es la ventana de direccionamiento del panel, que tiene
        // coste fijo por escritura. Con teselas de 34 px un tramo suelto ya son
        // 34x34 como minimo, asi que la ventana se amortiza.
        int runStart = -1;
        for (int col = 0; col <= TILES_X; ++col) {
            bool changed = false;
            if (col < TILES_X) {
                const uint32_t signature = hashTile(buffer, band, col);
                const int index = band * TILES_X + col;
                if (signature != tileHash[index]) {
                    tileHash[index] = signature;
                    changed = true;
                }
            }
            if (changed) {
                if (runStart < 0) runStart = col;
                continue;
            }
            if (runStart < 0) continue;

            const int x = runStart * TILE;
            const int width = min(col * TILE, AmaneSerUI::WIDTH) - x;
            M5.Display.setClipRect(offsetX + x, offsetY + y, width, height);
            mainCanvas->pushSprite(offsetX, offsetY);
            sent += static_cast<uint32_t>(width) * height * 2;
            runStart = -1;
        }
    }
    M5.Display.clearClipRect();
    return sent;
}

// Apaga la pantalla si nadie toca el reloj.
//
// Es la palanca mas grande que queda sobre la autonomia: el panel a brillo 180
// domina el consumo, y hasta ahora el reloj se quedaba encendido indefinidamente
// porque solo se dormia a mano con una pulsacion larga.
//
// No se apaga si la app en curso lo pide (Flujo pintando, Nadir nivelando,
// Orbita contando, Respirar en mitad de un ciclo) ni con el cargador puesto,
// donde tener la pantalla viva es justo lo que se quiere.
void SystemCore::updateAutoSleep() {
  if (autoSleepMs == 0 || isSleeping || batteryCharging || batteryChargeFull) return;
  if (transition != Transition::NONE) return;
  if (currentApp && currentApp->keepsAwake()) return;
  if (millis() - lastInteractionAt < autoSleepMs) return;
  sleepDevice(true);
}

void SystemCore::setAutoSleepSeconds(uint16_t seconds) {
  autoSleepMs = static_cast<uint32_t>(seconds) * 1000UL;
  preferences.putUShort("autosleep", seconds);
  lastInteractionAt = millis();
}

uint32_t SystemCore::frameInterval() const {
    // Ritmo rapido = lo que de verdad cuesta un fotograma, no 30 fps por
    // decreto.
    //
    // Pedir 33 ms cuando el fotograma cuesta 64 no da 30 fps: da 15 fps
    // IRREGULARES, porque cada pasada llega tarde por un margen distinto. Y el
    // ojo nota mucho mas la irregularidad que la tasa. Ajustandolo al coste
    // medido, Flujo pasa a 15 fps parejos, que se ven fluidos.
    //
    // El techo de 120 ms evita que un pico puntual congele la interfaz.
    const uint32_t measured = smoothedFrameMicros / 1000;
    const uint32_t FAST_MS = measured < 33 ? 33 : (measured > 120 ? 120 : measured);
    constexpr uint32_t IDLE_MS = 200;  //  5 fps
    // Ventana tras la ultima entrada: cubre el rebote del gesto y la respuesta
    // visual sin que el usuario perciba el cambio de ritmo.
    constexpr uint32_t INTERACTION_MS = 900;

    if (transition != Transition::NONE) return FAST_MS;
    if (millis() - lastInteractionAt < INTERACTION_MS) return FAST_MS;
    if (static_cast<int32_t>(lowBatteryNoticeUntil - millis()) > 0) return FAST_MS;
    for (const TouchRipple& ripple : ripples) {
        if (ripple.active) return FAST_MS;
    }
    if (currentApp && currentApp->isAnimating()) return FAST_MS;
    return IDLE_MS;
}

void SystemCore::drawFrameStats() {
#ifdef AMANESER_SHOW_FPS
    if (!mainCanvas) return;
    char stats[24];
    // Milisegundos con un decimal: 33.0 es el presupuesto, asi que la cifra se
    // compara de un vistazo sin traducir microsegundos.
    // Desglose en milisegundos enteros: A=app  C=capas  P=volcado al panel.
    // C es parte de A, no se suma aparte.
    snprintf(stats, sizeof(stats), "A%lu C%lu P%lu @%lu %lu%%",
             static_cast<unsigned long>(reportedAppMicros / 1000),
             static_cast<unsigned long>(reportedLayerMicros / 1000),
             static_cast<unsigned long>(reportedPushMicros / 1000),
             static_cast<unsigned long>(reportedFps),
             static_cast<unsigned long>(reportedPushedBytes /
                                        ((AmaneSerUI::WIDTH *
                                          AmaneSerUI::HEIGHT * 2) / 100)));
    char total[24];
    snprintf(total, sizeof(total), "%lu.%lu ms  %lu picos",
             static_cast<unsigned long>(reportedPeakMicros / 1000),
             static_cast<unsigned long>((reportedPeakMicros % 1000) / 100),
             static_cast<unsigned long>(reportedSlowFrames));
    const int y = AmaneSerUI::Y_BOTTOM + AmaneSerUI::R_MICRO;
    mainCanvas->fillSmoothRoundRect(AmaneSerUI::CX - 89, y - 21, 178, 47, 13,
                                    AmaneSerUI::color(AmaneSerUI::PaletteColor::Surface));
    AmaneSerUI::drawText(mainCanvas, total, AmaneSerUI::CX, y - 8,
                         AmaneSerUI::TextRole::Caption,
                         AmaneSerUI::color(reportedSlowFrames
                                               ? AmaneSerUI::PaletteColor::Danger
                                               : AmaneSerUI::PaletteColor::Highlight));
    AmaneSerUI::drawText(mainCanvas, stats, AmaneSerUI::CX, y + 8,
                         AmaneSerUI::TextRole::Caption,
                         AmaneSerUI::color(AmaneSerUI::PaletteColor::Accent));
#endif
}

void SystemCore::begin() {
  // Serial explicito. Con ARDUINO_USB_MODE=1 el core de Arduino NO llama a
  // Serial.begin() —su guarda es `&& !ARDUINO_USB_MODE`— y quedaba en manos de
  // M5Unified, que solo lo hace si cfg.serial_baudrate no es cero. Depender de
  // eso para el unico canal de diagnostico del proyecto es fragil.
  Serial.begin(115200);

  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = true;
  cfg.internal_imu = true;
  cfg.internal_mic = true;
  cfg.pmic_button = true; // Habilita el botón inferior (Power / M5.BtnPWR)
  cfg.fallback_board = m5::board_t::board_M5StopWatch;
  M5.begin(cfg);
  // Apagar el LED verde fijo del PMIC M5PM1 al arrancar (controlado luego por
  // updateStatusLed() solo como indicador discreto en BLE/bateria baja).
  M5.Power.M5pm1.setLedEnLevel(false);
  pmicLedState = false;

  // Configuración de PMIC (M5PM1) y de los 3 botones físicos + toque:
  // - Botón Superior Izquierdo: GPIO 2 (BtnA)
  // - Botón Superior Derecho: GPIO 1 (BtnB)
  // - Botón Inferior: GPIO 12 (M5PM1 IRQ / Power Key)
  // - Pantalla Táctil: GPIO 13 (CST816S / Touch INT)
  M5.Power.M5pm1.setButtonIRQMaskBits(0x00);
  M5.Power.M5pm1.clearWakeSource();
  M5.Power.M5pm1.clearIRQStatus();
  pinMode(GPIO_NUM_1, INPUT_PULLUP);
  pinMode(GPIO_NUM_2, INPUT_PULLUP);
  pinMode(GPIO_NUM_12, INPUT_PULLUP);
  pinMode(GPIO_NUM_13, INPUT_PULLUP);

  Serial.printf("[AmaneSer] board=%d display=%dx%d psram=%u\n",
                static_cast<int>(M5.getBoard()), M5.Display.width(),
                M5.Display.height(), ESP.getPsramSize());
  Serial.printf("[AmaneSer] IMU enabled=%d type=%d\n",
                M5.Imu.isEnabled(), static_cast<int>(M5.Imu.getType()));
  trimImuPower();

  M5.Display.setRotation(0);
  M5.Display.setColorDepth(16);
  M5.Display.setBrightness(baseBrightness);
  M5.Display.fillScreen(TFT_BLACK);

  // El simulador y el área realmente visible usan 466x466. Mantener ese
  // viewport evita que todos los radios/tamaños terminen reescalados.
  mainCanvas = new M5Canvas(&M5.Display);
  mainCanvas->setPsram(true);
  mainCanvas->setColorDepth(16);
  if (mainCanvas->createSprite(AmaneSerUI::WIDTH, AmaneSerUI::HEIGHT) == nullptr) {
    Serial.println("[AmaneSer] ERROR: no se pudo crear el canvas RGB565");
    // Respaldo de menor consumo; conserva la aplicación visible aunque la
    // PSRAM no haya sido detectada correctamente.
    mainCanvas->setColorDepth(8);
    if (mainCanvas->createSprite(AmaneSerUI::WIDTH, AmaneSerUI::HEIGHT) == nullptr) {
      // Reiniciar, no quedarse colgado. Un lienzo que no se pudo reservar
      // puede deberse a un fallo transitorio de PSRAM, y un reloj que se
      // reinicia tiene alguna posibilidad de recuperarse; uno que se queda en
      // un bucle infinito, ninguna.
      Serial.println("[AmaneSer] ERROR FATAL: canvas no disponible, reiniciando");
      delay(3000);
      ESP.restart();
    }
  }
  mainCanvas->fillSprite(C_BLACK);

  logDiagnostics();

  // Zona chilena con cambio estacional. El RTC guarda hora LOCAL, asi que la
  // zona tiene que estar puesta antes de leerlo.
  setenv("TZ", AMANESER_TZ, 1);
  tzset();

  // Antes de leer nada: ¿mantuvo el RTC la alimentacion mientras estaba
  // apagado? Si la bandera esta puesta, la hora que devuelva no vale.
  rtcLostPower = M5.Rtc.getVoltLow();
  Serial.printf("[AmaneSer] RTC presente=%d perdio_alimentacion=%d\n",
                M5.Rtc.isEnabled(), rtcLostPower);
  applyRtcToSystemLocal();
  startTimeSync();

  preferences.begin("amaneser", false);
  const size_t savedBatLogBytes = preferences.getBytesLength("bat_log");
  if (savedBatLogBytes >= sizeof(BatteryLogSample) &&
      savedBatLogBytes <= sizeof(batLog) &&
      (savedBatLogBytes % sizeof(BatteryLogSample)) == 0) {
    preferences.getBytes("bat_log", batLog, savedBatLogBytes);
    batLogCount = static_cast<uint16_t>(savedBatLogBytes / sizeof(BatteryLogSample));
  }
  // El ajuste sobrevive al reinicio; 15 s es el valor optimizado de fabrica.
  autoSleepMs = preferences.getUShort("autosleep", 15) * 1000UL;
  baseBrightness = preferences.getUChar("brightness", AmaneSerUI::BRIGHT_BASE);
  applyBrightness();
  alarmMelody = preferences.getUChar("alarm_melody", 0);
  if (alarmMelody > 2) alarmMelody = 0;
  minutesPerPoint = preferences.getUShort("min_per_pt", 3);
  if (minutesPerPoint < 1 || minutesPerPoint > 30) minutesPerPoint = 3;
  geoLat = preferences.getFloat("geo_lat", -33.4372f);
  geoLon = preferences.getFloat("geo_lon", -70.6506f);
  geoConfigured = preferences.getBool("geo_set", false);
  englishMode = preferences.getBool("lang_en", false);
  if (!isfinite(geoLat) || geoLat < -90.0f || geoLat > 90.0f) geoLat = -33.4372f;
  if (!isfinite(geoLon) || geoLon < -180.0f || geoLon > 180.0f) geoLon = -70.6506f;
  customEnvmonUrl = preferences.getString("envmon_url", "");
  lastInteractionAt = millis();

  // Portal cautivo autocontenido: el teléfono sólo necesita conectarse a la
  // red que muestra el reloj y abrir 192.168.4.1.
  wifiServer.on("/", HTTP_GET, [this]() {
    char page[1700];
    snprintf(page, sizeof(page),
             "<!doctype html><html lang='es'><head><meta charset='utf-8'>"
             "<meta name='viewport' content='width=device-width,initial-scale=1'>"
             "<title>AmaneSer · Config</title><style>"
             "body{margin:0;background:#05060b;color:#fff;font-family:system-ui,sans-serif}"
             "main{max-width:34rem;margin:auto;padding:2.2rem 1.4rem}h1{color:#73c2fb;margin:0 0 .4rem}"
             "p{color:#aeb8c5;line-height:1.5;font-size:.95rem}label{display:block;margin-top:1rem;font-size:.9rem}"
             "input,button{box-sizing:border-box;width:100%%;padding:.85rem;margin-top:.35rem;"
             "border-radius:.9rem;border:1px solid #4b0082;background:#121624;color:#fff}"
             ".row{display:grid;grid-template-columns:1fr 1fr;gap:.8rem}"
             "button{margin-top:1.5rem;background:#ffd700;color:#000;border:0;font-weight:800}"
             "</style></head><body><main><h1>AmaneSer OS 2.0</h1>"
             "<p>Configura tu red Wi-Fi y la ubicacion para el respaldo meteorologico de Aire (Open-Meteo). "
             "Todo se guarda cifrado unicamente en el reloj.</p>"
             "<form method='post' action='/save'>"
             "<label>Nombre de red (SSID)<input name='ssid' maxlength='32' required></label>"
             "<label>Contrasena<input name='password' type='password' maxlength='64'></label>"
             "<div class='row'>"
             "<label>Latitud (Aire)<input name='lat' type='number' step='0.0001' value='%.4f'></label>"
             "<label>Longitud (Aire)<input name='lon' type='number' step='0.0001' value='%.4f'></label>"
             "</div>"
             "<label>URL KAL-MONITOR (opcional)<input name='envmon' maxlength='96' placeholder='http://192.168.1.162' value='%s'></label>"
             "<button type='submit'>Guardar y conectar</button></form></main></body></html>",
             geoLat, geoLon, customEnvmonUrl.c_str());
    wifiServer.send(200, "text/html; charset=utf-8", page);
  });
  wifiServer.on("/save", HTTP_POST, [this]() {
    pendingWifiSsid = wifiServer.arg("ssid");
    pendingWifiPassword = wifiServer.arg("password");
    pendingWifiSsid.trim();
    if (pendingWifiSsid.length() == 0) {
      wifiServer.send(400, "text/plain; charset=utf-8", "Falta el nombre de red");
      return;
    }
    if (!saveWifiCredentials(pendingWifiSsid, pendingWifiPassword)) {
      wifiServer.send(400, "text/plain; charset=utf-8",
                      "Nombre de red o contrasena demasiado largos "
                      "(maximo 32 y 63 caracteres)");
      pendingWifiSsid = "";
      pendingWifiPassword = "";
      return;
    }
    if (wifiServer.hasArg("lat") && wifiServer.hasArg("lon")) {
      const float newLat = wifiServer.arg("lat").toFloat();
      const float newLon = wifiServer.arg("lon").toFloat();
      if (isfinite(newLat) && isfinite(newLon) &&
          newLat >= -90.0f && newLat <= 90.0f &&
          newLon >= -180.0f && newLon <= 180.0f) {
        setGeoLocation(newLat, newLon);
      }
    }
    if (wifiServer.hasArg("envmon")) {
      String envUrl = wifiServer.arg("envmon");
      envUrl.trim();
      setEnvmonUrl(envUrl);
    }
    wifiServer.send(200, "text/html; charset=utf-8",
                    "<html><meta charset='utf-8'><body style='font-family:sans-serif'>"
                    "<h2>Datos guardados</h2><p>AmaneSer intentara conectarse ahora. "
                    "Ya puedes volver al reloj.</p></body></html>");
    wifiApplyAt = millis() + 1200;
  });
  wifiServer.onNotFound([this]() {
    wifiServer.sendHeader("Location", "http://192.168.4.1/", true);
    wifiServer.send(302, "text/plain", "");
  });
  portalRoutesReady = true;
  // Zero-Idle Radio: en el arranque solo intentamos conectar brevemente para
  // sincronizar NTP si hay credenciales guardadas; una vez sincronizado (o tras
  // 12 s), la radio se apaga hasta que una app (p. ej. Aire) la solicite.
  String savedSsid, savedPass;
  if (loadWifiCredentials(savedSsid, savedPass)) {
    bootTimeSyncActive = true;
    connectWifi(savedSsid, savedPass);
  } else {
    bootTimeSyncActive = false;
    wifiState = WifiSetupState::OFF;
    radioSuspended = true;
    WiFi.mode(WIFI_OFF);
  }
}

void SystemCore::setGlobalApps(AppBase *launcher, AppBase *prismaShortcut) {
  this->launcherApp = launcher;
  this->prismaApp = prismaShortcut;
}

void SystemCore::registerBackgroundApp(AppBase *app) {
  if (app) backgroundApps.push_back(app);
}

void SystemCore::commitApp(AppBase *newApp) {
  if (currentApp != nullptr) currentApp->onExit();
  currentApp = newApp;
  if (currentApp != nullptr) currentApp->onEnter();
  if (currentApp && currentApp->needsNetwork()) {
    ensureWifiForApp();
  } else if (!bleActive && wifiState != WifiSetupState::PORTAL && !bootTimeSyncActive) {
    releaseWifiIfIdle();
  }
}

void SystemCore::switchApp(AppBase *newApp) {
  if (newApp == currentApp)
    return; // Evitar recargar la misma app

  // El primer arranque no tiene de donde salir: entra directo.
  if (currentApp == nullptr) {
    commitApp(newApp);
    return;
  }

  // Dos fases: la pantalla actual se apaga y la nueva entra. La salida es mas
  // rapida que la entrada para que el cambio se sienta responsivo.
  pendingApp = newApp;
  transition = Transition::OUT;
  transitionStartedAt = millis();
}

void SystemCore::updateTransition() {
  if (transition == Transition::NONE) return;

  const uint32_t elapsed = millis() - transitionStartedAt;
  if (transition == Transition::OUT) {
    if (elapsed >= AmaneSerUI::MOTION_BASE) {
      commitApp(pendingApp);
      pendingApp = nullptr;
      transition = Transition::IN;
      transitionStartedAt = millis();
    }
  } else if (elapsed >= AmaneSerUI::MOTION_SLOW) {
    transition = Transition::NONE;
  }
  applyBrightness();
}

namespace {
// Curva OCV (Open-Circuit Voltage) para celda Li-Po 3.7V / 4.2V.
// Mapeo no lineal de 12 tramos que modela con precision la meseta real de descarga.
float calculateBatteryPercentFromMv(uint16_t mv) {
  struct OcvPoint { uint16_t mv; float pct; };
  static const OcvPoint ocvTable[] = {
      {4180, 100.0f},
      {4060, 90.0f},
      {3950, 80.0f},
      {3860, 70.0f},
      {3800, 60.0f},
      {3760, 50.0f},
      {3730, 40.0f},
      {3690, 30.0f},
      {3640, 20.0f},
      {3550, 10.0f},
      {3400, 3.0f},
      {3300, 0.0f}
  };
  constexpr size_t count = sizeof(ocvTable) / sizeof(ocvTable[0]);
  if (mv >= ocvTable[0].mv) return 100.0f;
  if (mv <= ocvTable[count - 1].mv) return 0.0f;

  for (size_t i = 0; i < count - 1; ++i) {
    if (mv <= ocvTable[i].mv && mv >= ocvTable[i + 1].mv) {
      const float spanMv = ocvTable[i].mv - ocvTable[i + 1].mv;
      const float spanPct = ocvTable[i].pct - ocvTable[i + 1].pct;
      const float diffMv = mv - ocvTable[i + 1].mv;
      return ocvTable[i + 1].pct + (diffMv / spanMv) * spanPct;
    }
  }
  return 0.0f;
}
}  // namespace

void SystemCore::updateBattery() {
  const uint32_t now = millis();
  if (lastBatterySampleAt != 0 && now - lastBatterySampleAt < BATTERY_SAMPLE_MS) {
    return;
  }
  lastBatterySampleAt = now;

  // 1. Lectura de registros del PMIC (M5PM1)
  uint16_t rawBatMv = 0;
  if (!M5.Power.M5pm1.getBatteryVoltage(&rawBatMv) || rawBatMv == 0) {
    int16_t fallback = M5.Power.getBatteryVoltage();
    if (fallback > 0) rawBatMv = fallback;
  }
  batteryVoltageMv = rawBatMv;

  vbusVoltageMv = M5.Power.M5pm1.getVBUSVoltage();
  const bool usbConnected = (vbusVoltageMv >= 4400 && vbusVoltageMv <= 6000);

  // En StopWatch: PM1 GPIO2 es CHG_STAT (LOW = cargando activamente)
  const bool hardwareCharging = (M5.Power.isCharging() == m5::Power_Class::is_charging);

  // 2. Estado de carga y terminación (Carga Completa)
  if (usbConnected) {
    if (hardwareCharging) {
      batteryCharging = true;
      batteryChargeFull = false;
    } else if (batteryVoltageMv >= 4140) {
      // Conectado a USB y ciclo terminado con tensión de flotación alta
      batteryCharging = false;
      batteryChargeFull = true;
    } else {
      batteryCharging = hardwareCharging;
      batteryChargeFull = false;
    }
  } else {
    if (batteryCharging || batteryChargeFull) {
      usbDisconnectedAt = now;
    }
    batteryCharging = false;
    batteryChargeFull = false;
  }

#ifdef AMANESER_FAKE_BATTERY
  const float sample = AMANESER_FAKE_BATTERY;
  batteryCharging = false;
  batteryChargeFull = false;
#else
  if (batteryVoltageMv < 2500) {
    batteryLevel = -1;
    return;
  }

  float sample = 0.0f;
  if (batteryChargeFull) {
    sample = 100.0f;
  } else if (batteryCharging) {
    sample = calculateBatteryPercentFromMv(batteryVoltageMv);
    if (batteryFiltered >= 0.0f && sample < batteryFiltered) {
      sample = batteryFiltered;
    }
  } else {
    sample = calculateBatteryPercentFromMv(batteryVoltageMv);
    // Amortiguación tras desconexión USB (primeros 5 minutos):
    // La celda se relaja químicamente de ~4.20V a ~4.12V. Evita caída en falso.
    if (usbDisconnectedAt != 0 && now - usbDisconnectedAt < 300000UL) {
      if (sample >= 88.0f && batteryFiltered >= 95.0f) {
        sample = max(sample, 95.0f);
      }
    }
  }
#endif

  sample = constrain(sample, 0.0f, 100.0f);
  batteryFiltered = batteryFiltered < 0.0f
                        ? sample
                        : AmaneSerUI::approach(batteryFiltered, sample, 0.18f);
  batteryLevel = static_cast<int8_t>(lroundf(batteryFiltered));

  // --- registrador offline de descarga real (solo desconectado) --------
  // Usa esp_timer_get_time() para mantener tiempo exacto incluso en light_sleep.
  const uint64_t nowSec = static_cast<uint64_t>(esp_timer_get_time() / 1000000ULL);
  const bool onUsbPower = (vbusVoltageMv >= 4000 || batteryCharging || batteryChargeFull);
  if (onUsbPower) {
    batLogWasOnUsb = true;
  } else {
    if (batLogWasOnUsb) {
      batLogCount = 0;
      batLogStartSec = nowSec;
      batLogLastSec = 0;
      batLogWasOnUsb = false;
      recordDischargeSample(nowSec);
    } else if (batLogCount == 0) {
      batLogStartSec = nowSec;
      batLogLastSec = 0;
      recordDischargeSample(nowSec);
    } else if (nowSec >= batLogLastSec + 180ULL) {
      recordDischargeSample(nowSec);
    }
  }

  // --- cronometro de descarga adaptativo ------------------------------
  if (batteryCharging || batteryChargeFull) {
    dischargeAnchorLevel = -1;
    dischargeAnchorAt = 0;
  } else if (dischargeAnchorLevel < 0 || batteryLevel > dischargeAnchorLevel) {
    dischargeAnchorLevel = batteryLevel;
    dischargeAnchorAt = now;
  } else {
    const int32_t dropped = dischargeAnchorLevel - batteryLevel;
    if (dropped >= 1 && dischargeAnchorAt != 0) {
      const uint32_t elapsedSec = (now - dischargeAnchorAt) / 1000UL;
      if (elapsedSec >= 60) {
        const uint32_t liveMinPerPt = (elapsedSec / 60UL) / static_cast<uint32_t>(dropped);
        if (liveMinPerPt >= 1 && liveMinPerPt <= 30) {
          minutesPerPoint = (minutesPerPoint > 0)
                                ? (minutesPerPoint * 3 + liveMinPerPt) / 4
                                : liveMinPerPt;
          preferences.putUShort("min_per_pt", static_cast<uint16_t>(minutesPerPoint));
          dischargeAnchorLevel = batteryLevel;
          dischargeAnchorAt = now;
        }
      }
    }
  }

  // Con cargador puesto o nivel suficiente se levanta el ahorro
  if (batteryCharging || batteryChargeFull || batteryLevel >= BATTERY_CLEAR) {
    lowBatteryNotified = false;
    if (lowBatteryActive) {
      lowBatteryActive = false;
      applyBrightness();
    }
    return;
  }

  if (batteryLevel <= BATTERY_LOW) {
    if (!lowBatteryActive) {
      lowBatteryActive = true;
      applyBrightness();
    }
    if (!lowBatteryNotified) {
      lowBatteryNotified = true;
      lowBatteryNoticeUntil = now + AmaneSerUI::MOTION_SLOW * 13;
      playHaptic(CRESCENDO);
    }
  }
}

void SystemCore::recordDischargeSample(uint64_t nowSec) {
  if (batLogCount >= BAT_LOG_MAX) return;
  uint8_t flags = 0;
  if (isSleeping) flags |= 0x01;
  if (radioSuspended) flags |= 0x02;
  if (bleActive) flags |= 0x04;
  if (getCpuFrequencyMhz() <= 80) flags |= 0x08;
  const uint32_t elapsed = (nowSec >= batLogStartSec)
                               ? static_cast<uint32_t>(nowSec - batLogStartSec)
                               : 0u;
  batLog[batLogCount++] = {
      elapsed,
      batteryVoltageMv,
      batteryLevel,
      flags};
  batLogLastSec = nowSec;
  preferences.putBytes("bat_log", batLog, batLogCount * sizeof(BatteryLogSample));
}

void SystemCore::dumpDischargeLog() {
  Serial.printf("[AmaneSer DUMP_BEGIN] count=%u\n", static_cast<unsigned>(batLogCount));
  Serial.println("elapsed_s,vbat_mv,level_pct,sleeping,wifi_off,ble_on,cpu_mhz");
  for (uint16_t i = 0; i < batLogCount; ++i) {
    const BatteryLogSample& s = batLog[i];
    Serial.printf("%lu,%u,%d,%u,%u,%u,%u\n",
                  static_cast<unsigned long>(s.elapsedSec),
                  static_cast<unsigned>(s.vbatMv),
                  static_cast<int>(s.levelPct),
                  (s.flags & 0x01) ? 1u : 0u,
                  (s.flags & 0x02) ? 1u : 0u,
                  (s.flags & 0x04) ? 1u : 0u,
                  (s.flags & 0x08) ? 80u : 240u);
  }
  Serial.println("[AmaneSer DUMP_END]");
}

void SystemCore::clearDischargeLog() {
  batLogCount = 0;
  batLogStartSec = 0;
  batLogLastSec = 0;
  preferences.remove("bat_log");
  Serial.println("[AmaneSer DUMP_CLEARED]");
}

int8_t SystemCore::getBatteryLevel() const { return batteryLevel; }

int32_t SystemCore::getBatteryMinutesLeft() const {
  if (batteryCharging || batteryChargeFull || batteryLevel < 0) return -1;
  const uint32_t rate = (minutesPerPoint > 0) ? minutesPerPoint : 3;
  return static_cast<int32_t>(batteryLevel) *
         static_cast<int32_t>(rate);
}
bool SystemCore::isBatteryCharging() const { return batteryCharging; }
bool SystemCore::isLowBattery() const { return lowBatteryActive; }

void SystemCore::drawLowBatteryNotice() {
  if (static_cast<int32_t>(lowBatteryNoticeUntil - millis()) <= 0) return;

  using AmaneSerUI::PaletteColor;
  constexpr int noticeW = AmaneSerUI::Y_PHI_MINOR;
  constexpr int noticeH = AmaneSerUI::R_DETAIL + AmaneSerUI::R_MICRO;
  constexpr int noticeX = (AmaneSerUI::WIDTH - noticeW) / 2;
  constexpr int noticeY = AmaneSerUI::CY - noticeH / 2;
  const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);

  mainCanvas->fillRoundRect(noticeX, noticeY, noticeW, noticeH, noticeH / 2,
                            AmaneSerUI::color(AmaneSerUI::PaletteColor::Surface));
  mainCanvas->drawRoundRect(noticeX, noticeY, noticeW, noticeH, noticeH / 2,
                            danger);
  char text[24];
  snprintf(text, sizeof(text), "BATERIA %d%%", batteryLevel);
  AmaneSerUI::drawTextTracked(mainCanvas, text, AmaneSerUI::CX,
                              AmaneSerUI::CY, AmaneSerUI::TextRole::Label,
                              danger);
}

void SystemCore::applyBrightness() {
  if (isSleeping) {
    M5.Display.setBrightness(0);
    return;
  }

  float factor = 1.0f;
  if (transition != Transition::NONE) {
    const uint32_t span = transition == Transition::OUT
                              ? AmaneSerUI::MOTION_BASE
                              : AmaneSerUI::MOTION_SLOW;
    const float progress =
        constrain((millis() - transitionStartedAt) / static_cast<float>(span),
                  0.0f, 1.0f);
    // La pantalla nunca se apaga del todo: baja a un tercio y vuelve.
    factor = transition == Transition::OUT ? 1.0f - progress * 0.66f
                                           : 0.34f + progress * 0.66f;
  }
  // El ahorro es un techo, no un cambio de baseBrightness: Prisma escribe ese
  // valor al entrar y al salir, y lo deshariar.
  const uint8_t ceiling =
      lowBatteryActive ? min(baseBrightness, BATTERY_LOW_BRIGHTNESS)
                       : baseBrightness;
  M5.Display.setBrightness(
      static_cast<uint8_t>(constrain(ceiling * factor, 0.0f, 255.0f)));
}

void SystemCore::loop() {
  M5.update(); // 1. Leer sensores y botones

  if (Serial.available()) {
    const char c = Serial.read();
    if (c == 'b' || c == 'B' || c == 's' || c == 'S' || c == '?') {
      Serial.printf("[AmaneSer BAT] Vbat=%u mV (%.2fV) | Vbus=%u mV | Nivel=%d%% | Carga=%d | Full=%d | Dormido=%d | RadioSusp=%d | BLE=%d | CPU=%uMHz | Autonomia=%ld min | Uptime=%lu s\n",
                    batteryVoltageMv, batteryVoltageMv / 1000.0f, vbusVoltageMv,
                    batteryLevel, batteryCharging ? 1 : 0, batteryChargeFull ? 1 : 0,
                    isSleeping ? 1 : 0, radioSuspended ? 1 : 0, bleActive ? 1 : 0,
                    getCpuFrequencyMhz(), static_cast<long>(getBatteryMinutesLeft()),
                    static_cast<unsigned long>(millis() / 1000UL));
    } else if (c == 'd' || c == 'D') {
      dumpDischargeLog();
    } else if (c == 'c' || c == 'C') {
      clearDischargeLog();
    } else if (c == 'w' || c == 'W') {
      if (isSleeping) sleepDevice(false);
    }
  }

  // Refresco horario del RTC externo aunque la radio Wi-Fi este apagada
  const time_t systemNow = time(nullptr);
  if (systemNow > 1700000000 && millis() - lastRtcRefreshAt > 3600000UL) {
    lastRtcRefreshAt = millis();
    struct tm localNow;
    if (localtime_r(&systemNow, &localNow)) {
      M5.Rtc.setDateTime(m5::rtc_datetime_t(localNow));
    }
  }

  updateTransition();
  updateBattery();
  updateStatusLed();
  updateHaptic();
  updateMelody();
  updateConnectivity();

  if (!isSleeping) {
    const auto touch = M5.Touch.getDetail();
    if (touch.isPressed() || M5.BtnA.isPressed() || M5.BtnB.isPressed() || M5.BtnPWR.isPressed() ||
        touch.wasReleased() || M5.BtnA.wasReleased() || M5.BtnB.wasReleased() || M5.BtnPWR.wasReleased()) {
      lastInteractionAt = millis();
    }
    if (touch.wasPressed()) {
      TouchRipple &ripple = ripples[nextRipple];
      ripple = {touch.x, touch.y, 5, 16, true};
      nextRipple = (nextRipple + 1) % 4;
    }
  }
  updateAutoSleep();

  // 2. Control de Energía y Botones Globales
  const bool wakingUp = (millis() < wakeSuppressionUntil);
  if (wakingUp) {
    ignoreNextReleaseA = true;
    ignoreNextReleaseB = true;
    ignoreNextReleasePWR = true;
  }

  if (isSleeping) {
    // 1. Mantener solo logica en segundo plano (alarmas, temporizadores) sin
    // leer M5.Touch dentro de la app activa mientras la pantalla esta apagada.
    if (currentApp) {
      currentApp->backgroundUpdate();
      if (!isSleeping) return;
    }
    for (AppBase *app : backgroundApps) {
      if (app && app != currentApp) {
        app->backgroundUpdate();
        if (!isSleeping) return;
      }
    }

    // Garantizar que la radio se apague en reposo si la app activa no requiere enlace vivo y no estamos en portal
    if (!radioSuspended && wifiState != WifiSetupState::PORTAL &&
        !(currentApp && currentApp->needsNetwork())) {
      suspendRadio();
    }

    // 2. Esperar a que se suelten todos los botones y el dedo de la pantalla
    // tras entrar en reposo, evitando rebotes o falsos primeros toques.
    if (suppressWakeUntilButtonsReleased) {
      const bool anyInputHeld = M5.BtnA.isPressed() || M5.BtnB.isPressed() ||
                                M5.BtnPWR.isPressed() || M5.Touch.getDetail().isPressed() ||
                                (digitalRead(GPIO_NUM_1) == LOW) ||
                                (digitalRead(GPIO_NUM_2) == LOW) || (digitalRead(GPIO_NUM_12) == LOW);
      if (anyInputHeld) {
        ignoreNextReleaseA = true;
        ignoreNextReleaseB = true;
        ignoreNextReleasePWR = true;
        delay(20);
        return;
      }
      suppressWakeUntilButtonsReleased = false;
      ignoreNextReleaseA = false;
      ignoreNextReleaseB = false;
      ignoreNextReleasePWR = false;
      wakeBtnHeldSince = 0;
      wakeFirstTapAt = 0;
      wakeTouchWasDown = false;
      wakeFromTouchIrq = false;
      M5.Power.M5pm1.clearWakeSource();
      M5.Power.M5pm1.clearIRQStatus();
    }

    // 3. Despertar protegido contra bolsillo (sin encender el AMOLED por roces):
    // - Boton Opcion A: mantener BtnA (GPIO 2) o BtnPWR (GPIO 12) >= 350 ms (BtnB no despierta)
    // - Pantalla tactil: DOBLE TOQUE rapido (< 280 ms cada toque, separados < 480 ms)
    const uint32_t nowMs = millis();
    const bool wakeBtnDown = M5.BtnPWR.isPressed() || M5.BtnA.isPressed() ||
                             (digitalRead(GPIO_NUM_12) == LOW) ||
                             (digitalRead(GPIO_NUM_2) == LOW);
    bool shouldWake = false;

    if (wakeBtnDown) {
      if (wakeBtnHeldSince == 0) {
        wakeBtnHeldSince = nowMs;
      } else if (nowMs - wakeBtnHeldSince >= 350UL) {
        shouldWake = true;
      }
    } else {
      wakeBtnHeldSince = 0;
    }

    const auto touch = M5.Touch.getDetail();
    const bool touchDown = touch.isPressed();
    if (wakeFromTouchIrq) {
      wakeFromTouchIrq = false;
      if (touchDown) {
        if (!wakeTouchWasDown) {
          wakeTouchWasDown = true;
          wakeTouchDownAt = nowMs;
        }
      } else {
        // Pulso tactil ultrarrapido que ya termino al salir de light_sleep:
        // contabilizarlo como toque valido para no perder el primer toque.
        if (wakeFirstTapAt != 0 && (nowMs - wakeFirstTapAt) >= 30UL &&
            (nowMs - wakeFirstTapAt) <= 480UL) {
          shouldWake = true;
          wakeFirstTapAt = 0;
        } else {
          wakeFirstTapAt = nowMs;
        }
      }
    } else if (touchDown) {
      if (!wakeTouchWasDown) {
        wakeTouchWasDown = true;
        wakeTouchDownAt = nowMs;
      }
    } else if (wakeTouchWasDown) {
      wakeTouchWasDown = false;
      const uint32_t pressDur = nowMs - wakeTouchDownAt;
      // Solo toques breves (<= 280 ms): presion sostenida de tela en el bolsillo se ignora
      if (pressDur <= 280UL) {
        if (wakeFirstTapAt != 0 && (nowMs - wakeFirstTapAt) >= 30UL &&
            (nowMs - wakeFirstTapAt) <= 480UL) {
          shouldWake = true;
          wakeFirstTapAt = 0;
        } else {
          wakeFirstTapAt = nowMs;
        }
      } else {
        wakeFirstTapAt = 0;
      }
    }
    if (wakeFirstTapAt != 0 && (nowMs - wakeFirstTapAt) > 480UL) {
      wakeFirstTapAt = 0;
    }

    if (shouldWake) {
      wakeBtnHeldSince = 0;
      wakeFirstTapAt = 0;
      wakeTouchWasDown = false;
      wakeFromTouchIrq = false;
      M5.Power.M5pm1.clearWakeSource();
      M5.Power.M5pm1.clearIRQStatus();
      sleepDevice(false);
      playHaptic(TICK_SUAVE);
      return;
    }

    // 4. Reposo de Ultra Bajo Consumo (Light Sleep de Hardware):
    // Esperamos a que termine cualquier vibracion (!hapticActive) o melodia
    // (!melodyActive) y a que no haya enlace BLE activo (!bleActive).
    // Si el usuario apago manualmente la pantalla con un temporizador en marcha
    // (p. ej. Orbita), igualmente permitimos light_sleep ajustando el timer al
    // segundo exacto de finalizacion para ahorrar ~20 mA en el bolsillo.
    const bool pendingWakeGesture =
        (wakeBtnHeldSince != 0) || wakeTouchWasDown || (wakeFirstTapAt != 0);
    const bool usbConnected = (vbusVoltageMv >= 4400 && vbusVoltageMv <= 6000);
    if (!pendingWakeGesture && !hapticActive && !melodyActive && !bleActive &&
        !usbConnected && radioSuspended) {
      pinMode(GPIO_NUM_2, INPUT_PULLUP);
      pinMode(GPIO_NUM_12, INPUT_PULLUP);
      pinMode(GPIO_NUM_13, INPUT_PULLUP);

      if (digitalRead(GPIO_NUM_2) != LOW &&
          digitalRead(GPIO_NUM_12) != LOW && digitalRead(GPIO_NUM_13) != LOW) {
        uint32_t sleepSec = 30;
        if (currentApp) {
          const uint32_t w = currentApp->nextBackgroundWakeSec();
          if (w > 0 && w < sleepSec) sleepSec = w;
        }
        for (AppBase *app : backgroundApps) {
          if (app) {
            const uint32_t w = app->nextBackgroundWakeSec();
            if (w > 0 && w < sleepSec) sleepSec = w;
          }
        }
        if (sleepSec < 1) sleepSec = 1;

        gpio_wakeup_enable(GPIO_NUM_2, GPIO_INTR_LOW_LEVEL);   // Botón Superior Izquierdo (BtnA)
        gpio_wakeup_enable(GPIO_NUM_12, GPIO_INTR_LOW_LEVEL);  // Botón Inferior (Power / PMIC IRQ)
        gpio_wakeup_enable(GPIO_NUM_13, GPIO_INTR_LOW_LEVEL);  // Pantalla Táctil (doble toque)
        esp_sleep_enable_gpio_wakeup();
        esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepSec) * 1000000ULL);
        esp_light_sleep_start();
        const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
        const bool btnWake = (digitalRead(GPIO_NUM_2) == LOW) || (digitalRead(GPIO_NUM_12) == LOW);
        if (cause == ESP_SLEEP_WAKEUP_GPIO && !btnWake) {
          wakeFromTouchIrq = true;
        }
        gpio_wakeup_disable(GPIO_NUM_2);
        gpio_wakeup_disable(GPIO_NUM_12);
        gpio_wakeup_disable(GPIO_NUM_13);
        M5.Power.M5pm1.clearWakeSource();
        M5.Power.M5pm1.clearIRQStatus();
      } else {
        delay(15);
      }
    } else {
      delay(pendingWakeGesture ? 10 : 20);
    }
    return; // Detiene el dibujado y actualización de apps
  }

  // Proteccion post-despertar: no permitir volver a apagar la pantalla hasta
  // que el usuario haya soltado completamente el boton con el que desperto.
  if (suppressSleepUntilButtonsReleased) {
    const bool anyWakeBtnStillHeld =
        M5.BtnA.isPressed() || M5.BtnPWR.isPressed() ||
        (digitalRead(GPIO_NUM_2) == LOW) || (digitalRead(GPIO_NUM_12) == LOW);
    if (anyWakeBtnStillHeld) {
      ignoreNextReleaseA = true;
      ignoreNextReleasePWR = true;
      wakeSuppressionUntil = millis() + 250;
    } else {
      suppressSleepUntilButtonsReleased = false;
      wakeSuppressionUntil = millis() + 200;
    }
  }

  // Proteccion post-despertar tactil: no filtrar el segundo toque a la app
  // activa hasta que el dedo se levante por completo (+ ventana corta).
  if (suppressAppTouchUntilRelease) {
    if (!M5.Touch.getDetail().isPressed() &&
        static_cast<int32_t>(millis() - touchSuppressUntil) >= 0) {
      suppressAppTouchUntilRelease = false;
    }
  }

  const bool blockSleepButtons = wakingUp || suppressSleepUntilButtonsReleased;

  // BOTÓN INFERIOR (Power Key): Alternador dedicado de pantalla On/Off
  // Un clic apaga la pantalla de inmediato SIN salir de la aplicación actual.
  if (M5.BtnPWR.wasClicked() || M5.BtnPWR.wasPressed() || (digitalRead(GPIO_NUM_12) == LOW && !blockSleepButtons && !ignoreNextReleasePWR)) {
    if (blockSleepButtons || ignoreNextReleasePWR) {
      ignoreNextReleasePWR = false;
    } else {
      M5.Power.M5pm1.clearWakeSource();
      M5.Power.M5pm1.clearIRQStatus();
      sleepDevice(true);
      playHaptic(TICK_SUAVE);
      ignoreNextReleasePWR = true;
      return;
    }
  }
  if (M5.BtnPWR.wasReleased() || digitalRead(GPIO_NUM_12) == HIGH) {
    if (ignoreNextReleasePWR || blockSleepButtons) {
      ignoreNextReleasePWR = false;
    }
  }

  // Apagar pantalla también manteniendo pulsado Botón Superior Izquierdo (BtnA) por 800 ms
  if (M5.BtnA.pressedFor(800) && !ignoreNextReleaseA && !blockSleepButtons) {
    sleepDevice(true);
    playHaptic(DOBLE_PULSO);
    ignoreNextReleaseA = true;
    return;
  }

  // 3. Contrato de Botones Físicos Superiores (Interceptación Global)
  if (M5.BtnA.wasReleased()) {
    if (ignoreNextReleaseA || blockSleepButtons) {
      ignoreNextReleaseA = false;
    } else if (launcherApp && currentApp != launcherApp) {
      // Si estamos dentro de una app, clic corto en Botón Superior Izquierdo = "Volver a Casa"
      switchApp(launcherApp);
      playHaptic(TICK_SUAVE);
    } else if (currentApp == launcherApp) {
      // Si ya estamos en la pantalla principal del reloj, apaga la pantalla
      sleepDevice(true);
      playHaptic(TICK_SUAVE);
      ignoreNextReleaseA = true;
    }
  }

  if (M5.BtnB.pressedFor(1500) && !ignoreNextReleaseB && !wakingUp) {
    if (prismaApp && currentApp != prismaApp) {
      // "Tarjeta Digital de Emergencia"
      switchApp(prismaApp);
      playHaptic(CONFIRMACION);
      ignoreNextReleaseB = true;
    }
  }
  if (M5.BtnB.wasReleased()) {
    if (ignoreNextReleaseB || wakingUp) {
      ignoreNextReleaseB = false;
    } else if (currentApp) {
      currentApp->onButtonB();
    }
  }

  for (AppBase *app : backgroundApps) {
    if (app && app != currentApp) app->backgroundUpdate();
  }

  // 4. Lógica Aislada de la Aplicación Activa
  if (currentApp != nullptr) {
    if (!suppressAppTouchUntilRelease) {
      currentApp->update();
    } else {
      currentApp->backgroundUpdate();
    }
    const uint32_t now = millis();
    // El presupuesto ya no es fijo: se captura el que rige ESTE fotograma para
    // poder juzgarlo con la misma vara con la que se decidio dibujarlo.
    const uint32_t budgetMs = frameInterval();

    // Escalado dinamico de CPU (80 MHz <-> 240 MHz) con pantalla encendida:
    // durante sesiones estacionarias (Orbita, Meditar, Alba, Nexo quieto) sin
    // radio activa ni animacion intensa, bajar a 80 MHz recorta ~45 mA.
    const uint8_t targetMhz =
        (budgetMs >= 200 && radioSuspended && !bleActive && !melodyActive)
            ? 80
            : 240;
    if (activeCpuMhz != targetMhz) {
      setCpuFrequencyMhz(targetMhz);
      activeCpuMhz = targetMhz;
    }

    if (now - lastFrameAt >= budgetMs) {
      lastFrameAt = now;

      // Presupuesto de fotograma. Confirma que la cache del anillo de chrome
      // cumple y avisa si alguna pantalla se pasa de los 33 ms.
      const uint32_t drawStartedAt = micros();
      currentApp->draw(mainCanvas);
      drawTouchRipples();
      drawLowBatteryNotice();
      drawFrameStats();
      const uint32_t appMicros = micros() - drawStartedAt;
      const uint32_t layerMicros = AmaneSerUI::takeLayerMicros();

      const uint32_t pushStartedAt = micros();
      pushedBytes = pushCanvas();
      const uint32_t pushMicros = micros() - pushStartedAt;

      if (appMicros > peakAppMicros) peakAppMicros = appMicros;
      if (layerMicros > peakLayerMicros) peakLayerMicros = layerMicros;
      if (pushMicros > peakPushMicros) peakPushMicros = pushMicros;
      if (pushedBytes > peakPushedBytes) peakPushedBytes = pushedBytes;
      const uint32_t drawMicros = appMicros + pushMicros;
      // Media exponencial del coste real, la que fija el ritmo rapido.
      smoothedFrameMicros += (static_cast<int32_t>(drawMicros) -
                              static_cast<int32_t>(smoothedFrameMicros)) / 8;
      if (drawMicros > peakDrawMicros) peakDrawMicros = drawMicros;
      // "Lentos" solo cuenta los PICOS, no todo lo que pase del objetivo.
      //
      // Desde que el ritmo se ajusta al coste medido, el objetivo ES la media,
      // asi que por construccion la mitad de los fotogramas la superan: el
      // contador marcaba 186 sobre un dispositivo que iba perfectamente parejo.
      // Un contador que se dispara cuando todo va bien no informa de nada.
      //
      // Un pico es un fotograma que tarda la mitad mas que el objetivo: eso si
      // rompe la cadencia y se ve como tiron.
      if (drawMicros > budgetMs * 1500) ++slowFrames;
      // Cada 2 s durante el primer medio minuto y cada 10 s despues. Con un
      // unico intervalo de 10 s no habia forma de distinguir "aun no toca" de
      // "el puerto no esta recibiendo".
      const uint32_t logEvery = now < 30000 ? 2000 : 10000;
      if (now - frameBudgetLoggedAt >= logEvery) {
        frameBudgetLoggedAt = now;
        reportedPeakMicros = peakDrawMicros;
        reportedSlowFrames = slowFrames;
        reportedAppMicros = peakAppMicros;
        reportedLayerMicros = peakLayerMicros;
        reportedPushMicros = peakPushMicros;
        reportedFps = 1000 / budgetMs;
        reportedPushedBytes = peakPushedBytes;
        peakPushedBytes = 0;
        peakAppMicros = peakLayerMicros = peakPushMicros = 0;
        if (!diagnosticsEchoed) {
          diagnosticsEchoed = true;
          logDiagnostics();
        }
        Serial.printf("[AmaneSer] draw pico=%lu us lentos=%lu\n",
                      static_cast<unsigned long>(peakDrawMicros),
                      static_cast<unsigned long>(slowFrames));
        peakDrawMicros = 0;
        slowFrames = 0;
      }
    }
  }
}

void SystemCore::drawTouchRipples() {
  for (auto &ripple : ripples) {
    if (!ripple.active) continue;
    const uint8_t brightness = static_cast<uint8_t>(ripple.life * 12);
    const uint16_t rippleColor = AmaneSerUI::dim(C_CELESTE, brightness);
    AmaneSerUI::drawThickCircle(mainCanvas, ripple.x, ripple.y,
                                ripple.radius, 2, rippleColor);
    ripple.radius += 2;
    if (--ripple.life == 0) ripple.active = false;
  }
}

void SystemCore::playHaptic(HapticPattern pattern) { executeHaptic(pattern); }

void SystemCore::playHapticPulses(uint8_t count) {
  if (count > 5) count = 5;
  hapticStepCount = 0;
  hapticStepIndex = 0;
  for (uint8_t i = 0; i < count; ++i) {
    // 130 ms de silencio entre pulsos: suficiente para contarlos sin mirar,
    // sin que la secuencia se haga larga.
    if (i > 0) hapticSteps[hapticStepCount++] = {0, 130};
    hapticSteps[hapticStepCount++] = {110, 40};
  }
  hapticActive = hapticStepCount > 0;
  hapticStepStartedAt = millis();
  M5.Power.setVibration(hapticActive ? hapticSteps[0].level : 0);
}

void SystemCore::executeHaptic(HapticPattern pattern) {
  hapticStepCount = 0;
  hapticStepIndex = 0;
  auto addStep = [this](uint8_t level, uint16_t duration) {
    if (hapticStepCount < 10) {
      hapticSteps[hapticStepCount++] = {level, duration};
    }
  };

  switch (pattern) {
  case TICK_SUAVE:
    addStep(80, 15);
    break;
  case CONFIRMACION:
    addStep(150, 40);
    break;
  case DOBLE_PULSO:
    addStep(120, 30);
    addStep(0, 50);
    addStep(120, 30);
    break;
  case LATIDO:
    // Mas hondo y mas lento que DOBLE_PULSO: 200 frente a 120, y 400 ms de
    // silencio entre los dos en vez de 50. La separacion es lo que lo hace
    // reconocible con los ojos cerrados y lo que evita el sobresalto.
    addStep(200, 90);
    addStep(0, 400);
    addStep(200, 90);
    break;
  case CUENCO:
    // Un golpe que decae. Un segundo largo: es el ancla que devuelve la
    // consciencia cuando la pantalla ya se ha apagado.
    addStep(220, 120);
    addStep(180, 140);
    addStep(140, 160);
    addStep(100, 180);
    addStep(60, 200);
    addStep(30, 220);
    break;
  case CRESCENDO:
    // Patron perceptible incluso dentro del bolsillo (~780 ms, picos a 240)
    addStep(120, 70);
    addStep(0, 60);
    addStep(180, 100);
    addStep(0, 70);
    addStep(240, 160);
    addStep(0, 100);
    addStep(240, 220);
    break;
  }

  hapticActive = hapticStepCount > 0;
  hapticStepStartedAt = millis();
  M5.Power.setVibration(hapticActive ? hapticSteps[0].level : 0);
}

void SystemCore::updateHaptic() {
  if (!hapticActive) return;
  const uint32_t now = millis();
  if (now - hapticStepStartedAt < hapticSteps[hapticStepIndex].duration) return;

  ++hapticStepIndex;
  if (hapticStepIndex >= hapticStepCount) {
    hapticActive = false;
    M5.Power.setVibration(0);
    return;
  }
  hapticStepStartedAt = now;
  M5.Power.setVibration(hapticSteps[hapticStepIndex].level);
}

void SystemCore::sleepDevice(bool sleep) {
  // Sin esto, cada llamada repetiria la escritura I2C al PMIC y forzaria un
  // volcado completo. AppAlba llama a sleepDevice(false) al sonar la alarma
  // este dormido o no.
  if (sleep == isSleeping) return;
  isSleeping = sleep;

  if (sleep) {
    // Apagar giroscopio por si la app activa (p. ej. Flujo) lo tenia encendido
    setImuGyroEnabled(false);

    // El audio se suelta de inmediato: M5.Speaker.end() apaga automáticamente
    // el amplificador PA (AW8737A en GPIO 21) y el codec ES8311 mediante el callback de M5Unified.
    if (M5.Speaker.isRunning() && !M5.Mic.isRunning()) M5.Speaker.end();
    audioIdleSince = 0;

    // Suspender la radio inmediatamente al apagar pantalla si la app no pide red
    // y no estamos en medio del portal cautivo de configuración.
    if (!radioSuspended && wifiState != WifiSetupState::PORTAL &&
        !(currentApp && currentApp->needsNetwork())) {
      suspendRadio();
    } else if (activeCpuMhz != 80 && !bleActive) {
      setCpuFrequencyMhz(80);
      activeCpuMhz = 80;
    }

    sleepStartedAt = millis();
    suppressWakeUntilButtonsReleased = true;
    wakeBtnHeldSince = 0;
    wakeFirstTapAt = 0;
    wakeTouchWasDown = false;

    // 1. Apagado profundo del panel AMOLED CO5300 (comando 0x10 Sleep in)
    M5.Display.setBrightness(0);
    M5.Display.sleep();
    M5.Display.waitDisplay();
  } else {
    // Subir la CPU a 240 MHz para repintar la pantalla fluida, pero NO encender
    // el Wi-Fi a menos que la app activa realmente lo necesite (Zero-Idle Radio).
    if (activeCpuMhz != 240) {
      setCpuFrequencyMhz(240);
      activeCpuMhz = 240;
    }
    if ((currentApp && currentApp->needsNetwork()) ||
        wifiState == WifiSetupState::PORTAL) {
      ensureWifiForApp();
    }
    suppressWakeUntilButtonsReleased = false;

    // Despertar el panel AMOLED CO5300 (comando 0x11 Sleep out)
    M5.Display.wakeup();
    lastInteractionAt = millis();
    forceFullPush = true;
    applyBrightness();

    // Ventana de protección tras despertar: bloquea botones hasta soltarlos
    // y bloquea el tactil hasta levantar el dedo del doble toque.
    suppressSleepUntilButtonsReleased = true;
    suppressAppTouchUntilRelease = true;
    touchSuppressUntil = millis() + 200;
    wakeSuppressionUntil = millis() + 350;
    ignoreNextReleaseA = true;
    ignoreNextReleaseB = true;
    ignoreNextReleasePWR = true;
  }
}

M5Canvas *SystemCore::getCanvas() { return mainCanvas; }

void SystemCore::sendUdpCommand(const char *cmd) {
  if (WiFi.status() == WL_CONNECTED) {
    if (!udpReady) {
      udpReady = udp.begin(deviceUdpPort);
    }
    udp.beginPacket(udpAddress, udpPort);
    udp.print(cmd);
    udp.endPacket();
  }
}

void SystemCore::stopMelody() {
  if (melodyActive || melodyPcm) {
    M5.Speaker.stop();
    const uint32_t deadline = millis() + 150U;
    while (M5.Speaker.isPlaying() &&
           static_cast<int32_t>(millis() - deadline) < 0) {
      delay(1);
    }
    if (melodyPcm) {
      heap_caps_free(melodyPcm);
      melodyPcm = nullptr;
      melodySampleCount = 0;
    }
    melodyActive = false;
  }
}

void SystemCore::playMelody(int type) {
  if (type < 1 || type > 3) return;

  // Si el reloj estaba con la pantalla apagada (ej. terminó alarma o temporizador), despertar la pantalla
  if (isSleeping) {
    sleepDevice(false);
  }

  // playRaw conserva el puntero durante toda la reproducción. Detener primero
  // la melodía anterior permite reemplazar su buffer de PSRAM con seguridad.
  stopMelody();

  SynthVoice voices[12];
  uint8_t voiceCount = 0;
  float melodyDuration = 0.0f;
  auto addVoice = [&](float frequency, SynthWave wave, float duration,
                      float start, float volume, float attack,
                      float release) {
    if (voiceCount >= 12) return;
    voices[voiceCount++] = {frequency, start, duration, volume,
                            attack, release, wave};
    melodyDuration = max(melodyDuration, start + duration);
  };

  if (type == 1) {
    // AVES: los mismos números Fibonacci y la misma aleatoriedad del simulador.
    static const uint16_t fib[] = {144, 233, 377, 610};
    float cursor = 0.0f;
    for (int i = 0; i < 6; ++i) {
      const float fibDuration = fib[esp_random() % 4] / 1000.0f;
      const float frequency = 600.0f + fib[esp_random() % 4];
      addVoice(frequency, SynthWave::SINE, fibDuration + 0.4f,
               cursor, 0.05f, 0.2f, 0.4f);
      cursor += fibDuration + 0.5f;
    }
  } else if (type == 2) {
    // DESPIERTA: acorde ambiental superpuesto 432/540/648/864 Hz.
    static const float ratios[] = {1.0f, 1.25f, 1.5f, 2.0f};
    float cursor = 0.0f;
    for (float ratio : ratios) {
      addVoice(432.0f * ratio, SynthWave::SINE, 2.25f,
               cursor, 0.04f, 0.5f, 1.0f);
      cursor += 0.75f;
    }
    addVoice(432.0f * 2.5f, SynthWave::SINE, 3.0f,
             cursor, 0.02f, 1.0f, 1.5f);
  } else {
    // ANIMA: seis pulsos Fibonacci, cada uno con su quinta justa sincopada.
    static const uint16_t fibDurationMs[] = {377, 610, 987};
    float cursor = 0.0f;
    for (int i = 0; i < 6; ++i) {
      const float duration = fibDurationMs[i % 3] / 1000.0f;
      addVoice(340.0f, SynthWave::TRIANGLE, duration * 1.2f,
               cursor, 0.06f, 0.1f, duration * 0.8f);
      addVoice(510.0f, SynthWave::TRIANGLE, duration * 0.8f,
               cursor + duration * 0.5f, 0.04f, 0.1f,
               duration * 0.5f);
      cursor += duration * 1.1f;
    }
  }

  melodySampleCount =
      static_cast<size_t>(ceilf(melodyDuration * MELODY_SAMPLE_RATE)) + 1;
  melodyPcm = static_cast<int16_t*>(heap_caps_calloc(
      melodySampleCount, sizeof(int16_t),
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!melodyPcm) {
    Serial.println("[AmaneSer] Sin PSRAM para sintetizar la melodia");
    melodySampleCount = 0;
    return;
  }

  for (uint8_t voiceIndex = 0; voiceIndex < voiceCount; ++voiceIndex) {
    const SynthVoice& voice = voices[voiceIndex];
    const size_t startSample =
        static_cast<size_t>(voice.start * MELODY_SAMPLE_RATE);
    const size_t voiceSamples =
        static_cast<size_t>(voice.duration * MELODY_SAMPLE_RATE);
    const float attack = min(voice.attack, voice.duration * 0.5f);
    const float release = min(voice.release, voice.duration * 0.5f);
    const float phaseStep = voice.frequency / MELODY_SAMPLE_RATE;
    float phase = 0.0f;

    for (size_t sample = 0;
         sample < voiceSamples && startSample + sample < melodySampleCount;
         ++sample) {
      const float elapsed = sample / static_cast<float>(MELODY_SAMPLE_RATE);
      float envelope = 1.0f;
      if (attack > 0.0f && elapsed < attack) envelope = elapsed / attack;
      const float remaining = voice.duration - elapsed;
      if (release > 0.0f && remaining < release) {
        envelope = min(envelope, max(0.0f, remaining / release));
      }

      const float wave = voice.wave == SynthWave::SINE
                             ? sinf(phase * 2.0f * M_PI)
                             : 1.0f - 4.0f * fabsf(phase - 0.5f);
      const int32_t contribution = static_cast<int32_t>(
          wave * envelope * voice.volume * MELODY_OUTPUT_GAIN * 32767.0f);
      const size_t target = startSample + sample;
      const int32_t mixed = constrain(
          static_cast<int32_t>(melodyPcm[target]) + contribution,
          static_cast<int32_t>(-32767), static_cast<int32_t>(32767));
      melodyPcm[target] = static_cast<int16_t>(mixed);

      phase += phaseStep;
      if (phase >= 1.0f) phase -= floorf(phase);
    }
  }

  M5.Speaker.begin();
  M5.Speaker.setVolume(112);
  melodyNoteStartedAt = millis();
  melodyActive = M5.Speaker.playRaw(
      melodyPcm, melodySampleCount, MELODY_SAMPLE_RATE,
      false, 1, 0, true);
  if (!melodyActive) {
    heap_caps_free(melodyPcm);
    melodyPcm = nullptr;
    melodySampleCount = 0;
  } else {
    const char* names[] = {"AVES", "DESPIERTA", "ANIMA"};
    Serial.printf("[AmaneSer] Melodia %s: %u voces, %.2f s\n",
                  names[type - 1], voiceCount, melodyDuration);
  }
}

void SystemCore::updateMelody() {
  if (melodyActive) {
    // Dar tiempo al task de audio para adoptar el buffer antes de consultar el
    // estado. Después se puede liberar la síntesis al terminar la reproducción.
    if (millis() - melodyNoteStartedAt < 50 || M5.Speaker.isPlaying()) return;
    melodyActive = false;
    if (melodyPcm) {
      heap_caps_free(melodyPcm);
      melodyPcm = nullptr;
      melodySampleCount = 0;
    }
  }
  releaseIdleAudio();
}

// M5Unified enciende el ES8311 y el amplificador en la retrollamada de
// Speaker.begin() —alimentacion de audio en IOE G3, PA en IOE G10— y solo los
// apaga en end(). stop() no los toca. Cada melodia llamaba a begin(), asi que
// desde el primer sonido del dia la analogica se quedaba viva, tambien mientras
// el reloj dormia.
//
// No se cierra con el microfono en marcha: la retrollamada de apagado baja G3,
// que es la alimentacion del codec que Fugaz necesita para grabar.
void SystemCore::releaseIdleAudio() {
  if (!M5.Speaker.isRunning()) {
    audioIdleSince = 0;
    return;
  }
  if (melodyActive || M5.Speaker.isPlaying() || M5.Mic.isRunning()) {
    audioIdleSince = 0;
    return;
  }
  const uint32_t now = millis();
  if (audioIdleSince == 0) {
    audioIdleSince = now;
    return;
  }
  if (now - audioIdleSince < AUDIO_IDLE_MS) return;
  audioIdleSince = 0;
  M5.Speaker.end();
}

// El BMI270 arranca con giroscopio y sensor de temperatura encendidos
// —M5Unified escribe PWR_CTRL = 0x0E— y ademas con el ahorro interno
// deshabilitado. En AmaneSer no se lee el giroscopio en ninguna parte: solo el
// acelerometro, para Flujo, Nadir y el volteo de Alba. En el BMI270 el
// giroscopio es con diferencia el bloque caro del chip.
//
// La escritura es de un solo registro y sin lectura-modificacion-escritura, al
// contrario que el episodio del LED en PWR_CFG del PMIC. Aun asi solo se
// escribe si el registro dice EXACTAMENTE lo que dejo M5Unified: si algo no
// cuadra, no se toca nada.
void SystemCore::trimImuPower() {
  constexpr uint8_t PWR_CTRL = 0x7D;
  constexpr uint8_t AS_LEFT_BY_M5UNIFIED = 0x0E;  // TEMP | GYR | ACC
  constexpr uint8_t ACCEL_ONLY = 0x04;            // solo ACC
  for (uint8_t addr : {0x69, 0x68}) {
    const uint8_t val = M5.In_I2C.readRegister8(addr, PWR_CTRL, 400000);
    if (val != AS_LEFT_BY_M5UNIFIED && val != ACCEL_ONLY)
      continue;
    imuI2cAddr = addr;
    imuGyroEnabled = false;
    if (M5.In_I2C.writeRegister8(addr, PWR_CTRL, ACCEL_ONLY, 400000)) {
      Serial.printf("[AmaneSer] BMI270 en 0x%02X: giroscopio apagado\n", addr);
    }
    return;
  }
  Serial.println("[AmaneSer] BMI270 no encontrado en el estado esperado; se deja igual");
}

void SystemCore::setImuGyroEnabled(bool enabled) {
  if (imuI2cAddr == 0 || enabled == imuGyroEnabled) return;
  constexpr uint8_t PWR_CTRL = 0x7D;
  const uint8_t target = enabled ? 0x0E : 0x04;
  if (M5.In_I2C.writeRegister8(imuI2cAddr, PWR_CTRL, target, 400000)) {
    imuGyroEnabled = enabled;
  }
}

void SystemCore::connectWifi(const String& ssid, const String& password) {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  connectedWifiSsid = ssid;
  if (ssid.length() > 0) {
    WiFi.begin(ssid.c_str(), password.c_str());
  } else {
    // Migra de forma transparente las credenciales que el ESP32 ya tuviera
    // guardadas por una versión anterior del firmware.
    WiFi.begin();
  }
  wifiState = WifiSetupState::CONNECTING;
  wifiConnectStartedAt = millis();
  timeNetworkSynced = false;
}

void SystemCore::connectSavedWifi() {
  String ssid;
  String password;
  loadWifiCredentials(ssid, password);
#if defined(AMANESER_WIFI_SSID) && defined(AMANESER_WIFI_PASSWORD)
  if (ssid.length() == 0) {
    ssid = AMANESER_WIFI_SSID;
    password = AMANESER_WIFI_PASSWORD;
  }
#endif
  connectWifi(ssid, password);
}

void SystemCore::startWifiSetup() {
  if (bleActive) return;
  if (bleReleasedAt != 0) {
    const uint32_t elapsed = millis() - bleReleasedAt;
    if (elapsed < 90) delay(90 - elapsed);
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    delay(35);
    bleReleasedAt = 0;
  }
  if (activeCpuMhz != 240) {
    setCpuFrequencyMhz(240);
    activeCpuMhz = 240;
  }
  radioSuspended = false;
  bootTimeSyncActive = false;
  stopWifiPortal();
  WiFi.mode(WIFI_AP_STA);

  char apName[32];
  const uint32_t suffix = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFU);
  snprintf(apName, sizeof(apName), "AmaneSer-%04lX",
           static_cast<unsigned long>(suffix));
  portalSsid = apName;

  if (!WiFi.softAP(portalSsid.c_str())) {
    wifiState = WifiSetupState::FAILED;
    return;
  }
  dnsServer.start(53, "*", WiFi.softAPIP());
  if (portalRoutesReady) wifiServer.begin();
  wifiState = WifiSetupState::PORTAL;
  wifiApplyAt = 0;
  Serial.printf("[AmaneSer] portal Wi-Fi: %s en %s\n",
                portalSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

void SystemCore::stopWifiPortal() {
  dnsServer.stop();
  wifiServer.stop();
  WiFi.softAPdisconnect(true);
}

void SystemCore::suspendRadio() {
  if (radioSuspended) return;
  radioSuspended = true;
  bootTimeSyncActive = false;

  if (udpReady) {
    udp.stop();
    udpReady = false;
  }
  lastPcSeenAt = 0;
  pcAddress = IPAddress();
  fugazUploadReady = false;
  driveReady = false;

  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);

  if (isSleeping && !bleActive && activeCpuMhz != 80) {
    Serial.flush();
    setCpuFrequencyMhz(80);
    activeCpuMhz = 80;
  }
}

void SystemCore::resumeRadio() {
  ensureWifiForApp();
}

void SystemCore::ensureWifiForApp() {
  if (bleActive) return;
  if (activeCpuMhz != 240) {
    setCpuFrequencyMhz(240);
    activeCpuMhz = 240;
  }

  // Salvaguarda de coexistencia ESP32-S3: tras NimBLEDevice::deinit(true),
  // esperar a que el controlador BT suelte el PHY de 2.4 GHz y reinicializar
  // limpio el modo WIFI_STA antes de asociar.
  const bool afterBle = (bleReleasedAt != 0);
  if (afterBle) {
    const uint32_t elapsed = millis() - bleReleasedAt;
    if (elapsed < 90) delay(90 - elapsed);
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    delay(35);
    bleReleasedAt = 0;
  }

  if (!afterBle && !radioSuspended &&
      (wifiState == WifiSetupState::CONNECTED ||
       wifiState == WifiSetupState::CONNECTING)) {
    return;
  }

  radioSuspended = false;
  connectSavedWifi();
}

void SystemCore::releaseWifiIfIdle() {
  if (wifiState == WifiSetupState::PORTAL) return;
  if (currentApp && currentApp->needsNetwork()) return;
  if (!radioSuspended || WiFi.getMode() != WIFI_OFF) {
    radioSuspended = false; // forzar ejecucion limpia de suspendRadio()
    suspendRadio();
  }
}

void SystemCore::releaseWifiForBle() {
  stopWifiPortal();
  bootTimeSyncActive = false;
  if (udpReady) {
    udp.stop();
    udpReady = false;
  }
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  radioSuspended = true;
  bleActive = true;
  if (activeCpuMhz != 240) {
    setCpuFrequencyMhz(240);
    activeCpuMhz = 240;
  }
  delay(40);
}

void SystemCore::notifyBleReleased() {
  bleActive = false;
  bleReleasedAt = millis();
  if (bleReleasedAt == 0) bleReleasedAt = 1;
}

void SystemCore::updateConnectivity() {
  // Con la radio apagada o BLE activo no se toca el Wi-Fi.
  if (radioSuspended || bleActive) return;
  const uint32_t now = millis();

  if (wifiState == WifiSetupState::PORTAL) {
    dnsServer.processNextRequest();
    wifiServer.handleClient();
    if (wifiApplyAt != 0 && static_cast<int32_t>(now - wifiApplyAt) >= 0) {
      wifiApplyAt = 0;
      stopWifiPortal();
      bootTimeSyncActive = true;
      connectWifi(pendingWifiSsid, pendingWifiPassword);
      pendingWifiSsid = "";
      pendingWifiPassword = "";
    }
  }

  const bool connected = WiFi.status() == WL_CONNECTED;
  if (wifiState != WifiSetupState::OFF &&
      wifiState != WifiSetupState::PORTAL) {
    if (connected) {
      if (wifiState != WifiSetupState::CONNECTED) {
        wifiState = WifiSetupState::CONNECTED;
        wifiEverConnected = true;
        connectedWifiSsid = WiFi.SSID();
        startTimeSync();
        Serial.printf("[AmaneSer] Wi-Fi conectado: %s, %s\n",
                      connectedWifiSsid.c_str(), WiFi.localIP().toString().c_str());
      }
    } else if (wifiState == WifiSetupState::CONNECTED) {
      wifiState = WifiSetupState::CONNECTING;
      wifiConnectStartedAt = now;
      lastPcSeenAt = 0;
      pcAddress = IPAddress();
      fugazUploadPort = 4324;
      fugazUploadReady = false;
      driveReady = false;
      WiFi.reconnect();
    } else if (wifiState == WifiSetupState::CONNECTING) {
      const uint32_t connectLimitMs = bootTimeSyncActive ? 12000UL : 15000UL;
      if (now - wifiConnectStartedAt > connectLimitMs) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
        wifiState = WifiSetupState::FAILED;
        radioSuspended = true;
        bootTimeSyncActive = false;
      }
    }
  }

  if (connected) {
#ifdef AMANESER_ENABLE_PC_APPS
    updatePcBridge();
#endif
    updateNetworkTime();
    // Si solo encendimos Wi-Fi al arrancar para sincronizar NTP, apagarlo en
    // cuanto obtuvimos hora (o pasados 12 s) salvo que la app actual lo pida.
    if (bootTimeSyncActive &&
        (timeNetworkSynced || manualTimeOverride ||
         now - wifiConnectStartedAt > 12000UL)) {
      bootTimeSyncActive = false;
      if (!(currentApp && currentApp->needsNetwork())) {
        suspendRadio();
      }
    }
  } else if (udpReady) {
    udp.stop();
    udpReady = false;
  }
}

void SystemCore::updatePcBridge() {
  if (!udpReady) {
    udpReady = udp.begin(deviceUdpPort);
  }
  if (!udpReady) return;

  const uint32_t now = millis();
  if (now - lastPcProbeAt >= 5000) {
    lastPcProbeAt = now;
    udp.beginPacket(udpAddress, udpPort);
    udp.print("AMANESER_DISCOVER|");
    udp.print(WiFi.localIP().toString());
    udp.endPacket();
  }
  int packetSize = udp.parsePacket();
  while (packetSize > 0) {
    char packet[160];
    const int count = udp.read(packet, sizeof(packet) - 1);
    packet[max(0, count)] = '\0';
    const String message(packet);
    if (message.startsWith("AMANESER_PC_READY|")) {
      // El anuncio no lleva autenticacion: cualquiera en la red puede
      // enviarlo y pasar a ser "el PC". Y lo que se le entrega no es poca
      // cosa —Fugaz le sube las grabaciones de voz—, asi que un equipo
      // cualquiera de la LAN no deberia quedarse con ellas por el mero
      // hecho de anunciarse.
      //
      // Mientras haya un PC vivo solo se atiende a ESA direccion; otra que
      // anuncie se ignora y queda registrada. No es autenticacion —quien
      // gane la primera carrera sigue ganando— pero cierra el caso de que
      // aparezca un segundo anunciante y se lleve la sesion en curso.
      const IPAddress sender = udp.remoteIP();
      if (isPcConnected() && sender != pcAddress) {
        Serial.printf("[AmaneSer] anuncio de PC ignorado: %s no es %s\n",
                      sender.toString().c_str(),
                      pcAddress.toString().c_str());
        packetSize = udp.parsePacket();
        continue;
      }
      const int nameStart = strlen("AMANESER_PC_READY|");
      const int nameEnd = message.indexOf('|', nameStart);
      pcName = nameEnd >= 0 ? message.substring(nameStart, nameEnd)
                            : message.substring(nameStart);
      pcAddress = sender;
      driveReady = message.indexOf("DRIVE=1") >= 0;
      const int portMarker = message.indexOf("FUGAZ_HTTP=");
      fugazUploadReady = false;
      if (portMarker >= 0) {
        const int port = message.substring(portMarker + 11).toInt();
        if (port > 0 && port <= 65535) {
          fugazUploadPort = static_cast<uint16_t>(port);
          fugazUploadReady = true;
        }
      }
      lastPcSeenAt = now;
    }
    packetSize = udp.parsePacket();
  }
}

void SystemCore::updateNetworkTime() {
  // Refresco periodico del RTC. Antes solo se le escribia una vez por arranque,
  // al sincronizar con Internet: si el reloj pasaba dias encendido, el RTC se
  // quedaba con la hora de aquel momento y arrastraba su propia deriva. Una vez
  // por hora basta y no desgasta nada.
  const time_t systemNow = time(nullptr);
  if (systemNow > 1700000000 && millis() - lastRtcRefreshAt > 3600000UL) {
    lastRtcRefreshAt = millis();
    struct tm localNow;
    if (localtime_r(&systemNow, &localNow)) {
      M5.Rtc.setDateTime(m5::rtc_datetime_t(localNow));
    }
  }

  if (timeNetworkSynced || manualTimeOverride) return;
  if (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) return;

  time_t now;
  time(&now);
  struct tm localTime;
  if (localtime_r(&now, &localTime) == nullptr) return;
  M5.Rtc.setDateTime(m5::rtc_datetime_t(localTime));
  timeNetworkSynced = true;
  manualTimeOverride = false;
  Serial.println("[AmaneSer] RTC sincronizado por Internet");
}

// Secreto de compilacion. Cambiarlo invalida las credenciales guardadas, que se
// vuelven a pedir por el portal: molesto, no grave.
static const char AMANESER_CRED_SALT[] =
    "AmaneSer/credenciales/v1 - no es cifrado fuerte, es un liston mas alto";

void SystemCore::deriveCredentialKey(uint8_t key[32]) const {
  uint8_t mac[6] = {0};
  esp_efuse_mac_get_default(mac);
  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx,
                        reinterpret_cast<const unsigned char*>(AMANESER_CRED_SALT),
                        sizeof(AMANESER_CRED_SALT) - 1);
  mbedtls_sha256_update(&ctx, mac, sizeof(mac));
  mbedtls_sha256_finish(&ctx, key);
  mbedtls_sha256_free(&ctx);
}

namespace {
// Formato del blob: 16 bytes de vector inicial y despues el texto cifrado en
// AES-256-CBC. El primer byte del claro es la longitud del SSID, y a
// continuacion van SSID y contrasena; el resto se rellena con ceros hasta el
// bloque, para que la longitud del blob no delate la de la contrasena.
constexpr size_t CRED_IV = 16;
constexpr size_t CRED_BODY = 160;   // 1 + 32 de SSID + 63 de clave, sobra sitio
constexpr size_t CRED_BLOB = CRED_IV + CRED_BODY;
static_assert(CRED_BODY % 16 == 0, "CBC exige multiplo de bloque");
}  // namespace

bool SystemCore::saveWifiCredentials(const String& ssid,
                                     const String& password) {
  if (ssid.length() > 32 || password.length() > 63) return false;

  uint8_t body[CRED_BODY] = {0};
  body[0] = static_cast<uint8_t>(ssid.length());
  memcpy(body + 1, ssid.c_str(), ssid.length());
  memcpy(body + 1 + ssid.length(), password.c_str(), password.length());

  uint8_t blob[CRED_BLOB];
  esp_fill_random(blob, CRED_IV);          // vector inicial nuevo en cada guardado
  uint8_t iv[CRED_IV];
  memcpy(iv, blob, CRED_IV);               // mbedtls machaca el iv que recibe

  uint8_t key[32];
  deriveCredentialKey(key);
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  bool ok = mbedtls_aes_setkey_enc(&aes, key, 256) == 0 &&
            mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, CRED_BODY, iv, body,
                                  blob + CRED_IV) == 0;
  mbedtls_aes_free(&aes);
  memset(key, 0, sizeof(key));
  memset(body, 0, sizeof(body));
  if (!ok) return false;

  preferences.putBytes("wifi_blob", blob, sizeof(blob));
  // Y fuera las de antes: dejarlas seria guardar la contrasena dos veces, una
  // de ellas en claro.
  preferences.remove("wifi_ssid");
  preferences.remove("wifi_pass");
  return true;
}

bool SystemCore::loadWifiCredentials(String& ssid, String& password) {
  uint8_t blob[CRED_BLOB];
  if (preferences.getBytes("wifi_blob", blob, sizeof(blob)) == sizeof(blob)) {
    uint8_t key[32];
    deriveCredentialKey(key);
    uint8_t iv[CRED_IV];
    memcpy(iv, blob, CRED_IV);
    uint8_t body[CRED_BODY] = {0};
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    const bool ok = mbedtls_aes_setkey_dec(&aes, key, 256) == 0 &&
                    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, CRED_BODY,
                                          iv, blob + CRED_IV, body) == 0;
    mbedtls_aes_free(&aes);
    memset(key, 0, sizeof(key));
    if (ok && body[0] <= 32) {
      const uint8_t len = body[0];
      ssid = String(reinterpret_cast<char*>(body + 1)).substring(0, len);
      body[1 + len + 63] = 0;   // el cuerpo va relleno de ceros: hay terminador
      password = String(reinterpret_cast<char*>(body + 1 + len));
      memset(body, 0, sizeof(body));
      return ssid.length() > 0;
    }
    memset(body, 0, sizeof(body));
    return false;
  }

  // Sin blob: puede ser un reloj que venia de la version anterior. Se leen las
  // claves en claro, se reescriben cifradas y se borran. Sin esto, actualizar el
  // firmware dejaria al reloj sin red y obligaria a repetir el portal.
  ssid = preferences.getString("wifi_ssid", "");
  password = preferences.getString("wifi_pass", "");
  if (ssid.length() > 0) {
    Serial.println("[AmaneSer] credenciales heredadas: se guardan cifradas");
    saveWifiCredentials(ssid, password);
  }
  return ssid.length() > 0;
}

void SystemCore::applyRtcToSystemLocal() {
  m5::rtc_datetime_t rtcValue;
  if (!M5.Rtc.getDateTime(&rtcValue)) return;
  struct tm localTime = rtcValue.get_tm();
  localTime.tm_isdst = -1;
  const time_t epoch = mktime(&localTime);
  if (epoch <= 0) return;
  struct timeval value = {epoch, 0};
  settimeofday(&value, nullptr);
}

void SystemCore::setWifiEnabled(bool enabled) {
  if (enabled) {
    if (wifiState == WifiSetupState::OFF ||
        wifiState == WifiSetupState::FAILED) {
      connectSavedWifi();
    }
  } else {
    stopWifiPortal();
    udp.stop();
    udpReady = false;
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_OFF);
    wifiState = WifiSetupState::OFF;
    lastPcSeenAt = 0;
    pcAddress = IPAddress();
    fugazUploadPort = 4324;
    fugazUploadReady = false;
    driveReady = false;
  }
}

bool SystemCore::isWifiEnabled() const {
  return wifiState != WifiSetupState::OFF;
}

bool SystemCore::isWifiConnected() const {
  return WiFi.status() == WL_CONNECTED;
}

WifiSetupState SystemCore::getWifiState() const { return wifiState; }

String SystemCore::getWifiName() const {
  return connectedWifiSsid.length() > 0 ? connectedWifiSsid : String("SIN RED");
}

String SystemCore::getWifiIp() const {
  return isWifiConnected() ? WiFi.localIP().toString() : String("--");
}

String SystemCore::getWifiPortalName() const { return portalSsid; }

bool SystemCore::getDateTime(uint16_t& year, uint8_t& month, uint8_t& day,
                             uint8_t& hour, uint8_t& minute) const {
  m5::rtc_datetime_t value;
  if (!M5.Rtc.getDateTime(&value)) return false;

  if (value.date.year < 2000 || value.date.year > 2099 ||
      value.date.month < 1 || value.date.month > 12 ||
      value.date.date < 1 ||
      value.date.date > calendarDays(value.date.year, value.date.month) ||
      value.time.hours < 0 || value.time.hours > 23 ||
      value.time.minutes < 0 || value.time.minutes > 59) {
    return false;
  }

  year = static_cast<uint16_t>(value.date.year);
  month = static_cast<uint8_t>(value.date.month);
  day = static_cast<uint8_t>(value.date.date);
  hour = static_cast<uint8_t>(value.time.hours);
  minute = static_cast<uint8_t>(value.time.minutes);
  return true;
}

bool SystemCore::setDateTime(uint16_t year, uint8_t month, uint8_t day,
                             uint8_t hour, uint8_t minute) {
  if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1 ||
      day > calendarDays(year, month) || hour > 23 || minute > 59) {
    return false;
  }

  const m5::rtc_date_t date(year, month, day,
                            weekDayFor(year, month, day));
  const m5::rtc_time_t clock(hour, minute, 0);
  M5.Rtc.setDateTime(m5::rtc_datetime_t(date, clock));
  applyRtcToSystemLocal();

  // El ajuste manual debe permanecer visible aunque SNTP ya estuviera listo.
  // Una sincronización explícita de red vuelve a habilitar el modo automático.
  manualTimeOverride = true;
  timeNetworkSynced = false;
  Serial.printf("[AmaneSer] fecha/hora manual: %04u-%02u-%02u %02u:%02u\n",
                year, month, day, hour, minute);
  return true;
}

bool SystemCore::getClock(uint8_t& hour, uint8_t& minute) const {
  m5::rtc_time_t value;
  if (!M5.Rtc.getTime(&value)) return false;
  if (value.hours < 0 || value.hours > 23 ||
      value.minutes < 0 || value.minutes > 59) return false;
  hour = static_cast<uint8_t>(value.hours);
  minute = static_cast<uint8_t>(value.minutes);
  return true;
}

void SystemCore::setClock(uint8_t hour, uint8_t minute) {
  hour %= 24;
  minute %= 60;
  uint16_t year = 0;
  uint8_t month = 0, day = 0, currentHour = 0, currentMinute = 0;
  if (getDateTime(year, month, day, currentHour, currentMinute)) {
    setDateTime(year, month, day, hour, minute);
    return;
  }

  M5.Rtc.setTime(m5::rtc_time_t(hour, minute, 0));
  applyRtcToSystemLocal();
  manualTimeOverride = true;
  timeNetworkSynced = false;
}

void SystemCore::requestTimeSync() {
  if (!isWifiConnected()) return;
  manualTimeOverride = false;
  timeNetworkSynced = false;
  startTimeSync();
}

bool SystemCore::isTimeNetworkSynced() const { return timeNetworkSynced; }

bool SystemCore::isPcConnected() const {
  return lastPcSeenAt != 0 && millis() - lastPcSeenAt < 15000;
}

String SystemCore::getPcName() const {
  return isPcConnected() && pcName.length() > 0 ? pcName : String("SIN ENLACE");
}

IPAddress SystemCore::getPcAddress() const {
  return isPcConnected() ? pcAddress : IPAddress();
}

uint16_t SystemCore::getFugazUploadPort() const { return fugazUploadPort; }

bool SystemCore::isFugazUploadReady() const {
  return isPcConnected() && fugazUploadReady;
}

bool SystemCore::isDriveConnected() const {
  return isPcConnected() && driveReady;
}

bool SystemCore::isEnvmonConnected() const {
  // AIRE tiene siempre un destino fijo; LIVE sólo se muestra después de que
  // AppAire valide una respuesta HTTP y su JSON.
  return isWifiConnected();
}

String SystemCore::getEnvmonUrl() const {
  if (customEnvmonUrl.length() > 0) return customEnvmonUrl;
#if defined(AMANESER_ENVMON_URL)
  return String(AMANESER_ENVMON_URL);
#else
  if (!isWifiConnected()) return String("");
  return WiFi.SSID() == "KAL-ENVMON-OFFLINE"
             ? String("http://192.168.4.1")
             : String("http://192.168.1.162");
#endif
}

void SystemCore::setEnvmonUrl(const String& url) {
  customEnvmonUrl = url;
  if (url.length() > 0) {
    preferences.putString("envmon_url", url);
  } else {
    preferences.remove("envmon_url");
  }
}

void SystemCore::setGeoLocation(float lat, float lon) {
  geoLat = constrain(lat, -90.0f, 90.0f);
  geoLon = constrain(lon, -180.0f, 180.0f);
  geoConfigured = true;
  preferences.putFloat("geo_lat", geoLat);
  preferences.putFloat("geo_lon", geoLon);
  preferences.putBool("geo_set", true);
}

void SystemCore::setMonochrome(bool enabled) {
  AmaneSerUI::setMonochrome(enabled);
}

bool SystemCore::isMonochrome() const { return AmaneSerUI::isMonochrome(); }

void SystemCore::setEnglish(bool enabled) {
  englishMode = enabled;
  preferences.putBool("lang_en", enabled);
}

void SystemCore::updateStatusLed() {
  // El LED verde del StopWatch cuelga del pin digital LED_EN del PMIC M5PM1
  // (solo ON/OFF, sin PWM). Lo mantenemos APAGADO por defecto y lo usamos como
  // indicador discreto: encendido en enlace BLE activo (Estela) o parpadeo lento
  // (150 ms cada 3 s) cuando la bateria baja del umbral critico y esta despierto.
  bool wantOn = false;
  if (!isSleeping) {
    if (bleActive) {
      wantOn = true;
    } else if (lowBatteryActive && !batteryCharging) {
      wantOn = (millis() % 3000UL) < 150UL;
    }
  }
  if (wantOn != pmicLedState) {
    pmicLedState = wantOn;
    M5.Power.M5pm1.setLedEnLevel(wantOn);
  }
}

void SystemCore::setBrightness(uint8_t brightness) {
  baseBrightness = brightness;
  applyBrightness();
}

void SystemCore::setUserBrightness(uint8_t brightness) {
  baseBrightness = brightness;
  preferences.putUChar("brightness", brightness);
  applyBrightness();
}

void SystemCore::notifyActivity() {
  lastInteractionAt = millis();
}

void SystemCore::setAlarmMelody(uint8_t melody) {
  alarmMelody = melody > 2 ? 2 : melody;
  preferences.putUChar("alarm_melody", alarmMelody);
}

uint8_t SystemCore::getAlarmMelody() const { return alarmMelody; }
