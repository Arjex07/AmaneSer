#pragma once
#include <M5Unified.h>
#include <vector>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include "AppBase.h"
#include "AmaneSerUI.h"

// Paleta de Colores Oficial
#define C_BLACK   AmaneSerUI::color(AmaneSerUI::PaletteColor::Black)
#define C_INDIGO  AmaneSerUI::color(AmaneSerUI::PaletteColor::Indigo)
#define C_CELESTE AmaneSerUI::color(AmaneSerUI::PaletteColor::Celeste)
#define C_ORO     AmaneSerUI::color(AmaneSerUI::PaletteColor::Gold)
#define C_ROJO    AmaneSerUI::color(AmaneSerUI::PaletteColor::Red)
#define C_BLANCO  AmaneSerUI::color(AmaneSerUI::PaletteColor::White)

// LATIDO cierra una sesion de meditacion. No es DOBLE_PULSO con otro nombre:
// aquel son dos toques de 30 ms separados por 50, un repique corto y
// superficial. Este son dos pulsos profundos y espaciados, pensados para
// devolver la consciencia sin sobresaltar.
// CUENCO cierra una sesion de respiracion: una sola vibracion larga y grave que
// decae, como el golpe de un cuenco tibetano. No se parece a LATIDO, que son dos
// pulsos, ni a CRESCENDO, que crece: este empieza fuerte y se apaga.
enum HapticPattern {
    TICK_SUAVE, CONFIRMACION, DOBLE_PULSO, CRESCENDO, LATIDO, CUENCO
};
enum class WifiSetupState { OFF, CONNECTING, CONNECTED, PORTAL, FAILED };

class SystemCore {
private:
    M5Canvas* mainCanvas;
    
    // Punteros a las apps de jerarquía superior (Globales)
    AppBase* launcherApp; 
    AppBase* prismaApp;
    AppBase* currentApp;
    std::vector<AppBase*> backgroundApps;
    
    bool isSleeping;
    bool ignoreNextReleaseA; // Para evitar que soltar el botón tras dormir el reloj lance otra app
    bool ignoreNextReleaseB;
    bool ignoreNextReleasePWR; // Para el botón inferior (Power / Sleep toggle)
    bool suppressWakeUntilButtonsReleased; // Evita bucle dormir/despertar mientras el botón siga presionado
    uint32_t wakeSuppressionUntil; // Ventana de inmunidad tras despertar para no disparar acciones
    uint32_t lastFrameAt;

    // Transición entre apps. Antes el cambio era instantáneo y no había
    // ninguna señal de que se hubiera entrado en otra pantalla.
    enum class Transition : uint8_t { NONE, OUT, IN };
    Transition transition;
    uint32_t transitionStartedAt;
    AppBase* pendingApp;
    uint8_t baseBrightness;

    // Bateria. getBatteryLevel() se deriva solo del voltaje, que cae bajo carga
    // y se recupera al soltarla, asi que el valor crudo baila. La media
    // exponencial lo estabiliza y la histeresis evita que el aviso parpadee.
    float batteryFiltered;
    int8_t batteryLevel;      // -1 si la lectura no es valida
    bool batteryCharging;
    bool batteryChargeFull;
    uint16_t batteryVoltageMv;
    uint16_t vbusVoltageMv;
    uint32_t usbDisconnectedAt;
    bool lowBatteryActive;    // techo de brillo puesto
    // Autonomia medida, no calculada. Esta placa solo expone VOLTAJE: no hay
    // sensor de corriente ni medidor de carga, y la biblioteca tampoco conoce
    // la capacidad de la celda, asi que no existe forma de estimar las horas a
    // partir de datos. Se cronometra la descarga real.
    //
    // Se fija un ancla al empezar a descargar y se espera a que el nivel baje
    // varios puntos antes de dar una cifra: con uno solo el margen de error es
    // mayor que el resultado.
    int8_t dischargeAnchorLevel;   // -1 mientras no hay ancla
    uint32_t dischargeAnchorAt;
    uint32_t minutesPerPoint;      // 0 mientras no hay medida suficiente
    bool lowBatteryNotified;  // aviso ya dado en esta descarga
    uint32_t lowBatteryNoticeUntil;

    // --- registrador offline de descarga real (sin USB) -----------------
    struct BatteryLogSample {
        uint32_t elapsedSec;
        uint16_t vbatMv;
        int8_t levelPct;
        uint8_t flags;  // bit0: sleeping, bit1: wifi_off, bit2: ble_on, bit3: cpu<=80MHz
    };
    static constexpr uint16_t BAT_LOG_MAX = 240;  // 12 h @ 3 min/muestra (1920 B en NVS)
    BatteryLogSample batLog[BAT_LOG_MAX];
    uint16_t batLogCount;
    uint64_t batLogStartSec;
    uint64_t batLogLastSec;
    bool batLogWasOnUsb;

    // Despertar seguro contra bolsillo: doble toque tactil + boton A/PWR 350 ms
    uint32_t wakeBtnHeldSince;
    uint32_t wakeTouchDownAt;
    uint32_t wakeFirstTapAt;
    bool wakeTouchWasDown;
    bool wakeFromTouchIrq;
    bool suppressSleepUntilButtonsReleased;
    bool suppressAppTouchUntilRelease;
    uint32_t touchSuppressUntil;

    void recordDischargeSample(uint64_t nowSec);
    void dumpDischargeLog();
    void clearDischargeLog();
    // Ultima entrada del usuario (toque o boton). Mientras esta reciente la
    // interfaz se dibuja a ritmo rapido aunque la app no anime nada.
    uint32_t lastInteractionAt;
    // Coste real de un fotograma, suavizado. El ritmo rapido se ajusta a el en
    // vez de pedir 30 fps que el hardware no da.
    uint32_t smoothedFrameMicros;
    // Apagado automatico por inactividad. La pantalla es, con diferencia, lo
    // que mas consume: un reloj que se queda encendido hasta que alguien lo
    // apaga a mano no llega al final del dia.
    uint32_t autoSleepMs;

    // --- volcado por regiones -------------------------------------------
    // El lienzo se divide en teselas y solo se envian al panel las que han
    // cambiado. Ver pushCanvas() para el porque y el coste.
    static constexpr int TILE = 34;                       // R_DETAIL
    static constexpr int TILES_X = (466 + TILE - 1) / TILE;   // 14
    static constexpr int TILES_Y = (466 + TILE - 1) / TILE;   // 14
    uint32_t tileHash[TILES_X * TILES_Y];
    // Fuerza un volcado completo: arranque, despertar, o cualquier momento en
    // que el panel pueda no coincidir con lo que el lienzo cree haber enviado.
    bool forceFullPush;
    uint32_t pushedBytes;   // del ultimo fotograma, para el medidor
    uint32_t peakPushedBytes;
    uint32_t reportedPushedBytes;
    uint32_t lastBatterySampleAt;

    // Presupuesto de fotograma: 33 ms a 30 fps.
    uint32_t frameBudgetLoggedAt;
    // El USB-Serial/JTAG reenumera al reiniciar, asi que el monitor engancha
    // uno o dos segundos DESPUES del arranque y las lineas de diagnostico se
    // pierden siempre. Se repiten una vez con el primer informe de fotograma.
    bool diagnosticsEchoed;
    // Ultimo informe cerrado, para poder mostrarlo en pantalla de forma
    // estable en vez de un valor que parpadea cada fotograma.
    uint32_t reportedPeakMicros;
    uint32_t reportedSlowFrames;
    // Desglose del fotograma: dibujo de la app, volcado de capas cacheadas
    // (subconjunto del anterior) y volcado final al panel.
    uint32_t peakAppMicros;
    uint32_t peakLayerMicros;
    uint32_t peakPushMicros;
    uint32_t reportedAppMicros;
    uint32_t reportedLayerMicros;
    uint32_t reportedPushMicros;
    uint32_t reportedFps;   // ritmo vigente al cerrar la ventana
    uint32_t slowFrames;
    uint32_t peakDrawMicros;

    struct TouchRipple {
        int x;
        int y;
        uint8_t radius;
        uint8_t life;
        bool active;
    } ripples[4];
    uint8_t nextRipple;
    uint8_t alarmMelody;

    struct HapticStep {
        uint8_t level;
        uint16_t duration;
    } hapticSteps[10];
    uint8_t hapticStepCount;
    uint8_t hapticStepIndex;
    uint32_t hapticStepStartedAt;
    bool hapticActive;

    int16_t* melodyPcm;
    size_t melodySampleCount;
    uint32_t melodyNoteStartedAt;
    bool melodyActive;

    WiFiUDP udp;
    const char* udpAddress = "255.255.255.255"; // Broadcast
    const int udpPort = 4321;
    const int deviceUdpPort = 4322;
    bool udpReady;
    uint32_t lastPcProbeAt;
    uint32_t lastPcSeenAt;
    String pcName;
    IPAddress pcAddress;
    uint16_t fugazUploadPort;
    bool fugazUploadReady;
    bool driveReady;

    Preferences preferences;
    DNSServer dnsServer;
    WebServer wifiServer;
    WifiSetupState wifiState;
    bool portalRoutesReady;
    String portalSsid;
    String pendingWifiSsid;
    String pendingWifiPassword;
    String connectedWifiSsid;
    uint32_t wifiConnectStartedAt;
    uint32_t wifiApplyAt;
    bool timeNetworkSynced;
    bool manualTimeOverride;

    // Reposo profundo. Con la pantalla apagada el mayor consumo que queda es la
    // radio asociada y la CPU a 240 MHz; ninguna de las dos hace falta mientras
    // el reloj duerme, pero apagarlas al instante rompe un vistazo rapido, asi
    // que se espera un minuto antes de soltar la red.
    // El portal se abre solo la primera vez que unas credenciales no funcionan.
    // Si la red ya ha funcionado alguna vez, un corte es un corte: se reintenta
    // en silencio en vez de levantar un punto de acceso abierto de madrugada.
    // El codec ES8311 y el amplificador clase D se encienden con
    // M5.Speaker.begin() y SOLO se apagan con end(): stop() los deja
    // alimentados. Como cada melodia llamaba a begin() y nadie cerraba, el
    // reloj quedaba con la analogica de audio viva desde el primer sonido.
    uint32_t audioIdleSince;
    bool wifiEverConnected;
    bool radioSuspended;
    bool bootTimeSyncActive;
    bool bleActive;
    uint32_t bleReleasedAt;
    uint8_t activeCpuMhz;
    uint8_t imuI2cAddr;
    bool imuGyroEnabled;
    uint32_t sleepStartedAt;
    // Se captura UNA vez en begin(), antes de tocar nada.
    bool rtcLostPower;
    uint32_t lastRtcRefreshAt;
    // Control del LED verde del PMIC M5PM1 (apagado por defecto, indicador en eventos)
    bool pmicLedState;
    // Ubicacion para respaldo Open-Meteo (AppAire) y URL opcional de KAL-MONITOR
    float geoLat;
    float geoLon;
    bool geoConfigured;
    bool englishMode;
    String customEnvmonUrl;

    void executeHaptic(HapticPattern pattern);
    void applyBrightness();
    void updateBattery();
    void drawLowBatteryNotice();
    void updateTransition();
    void commitApp(AppBase* newApp);
    void updateHaptic();
    void updateMelody();
    void drawTouchRipples();
    void connectSavedWifi();
    void connectWifi(const String& ssid, const String& password);
    void stopWifiPortal();
    void updateConnectivity();
    void releaseIdleAudio();
    void trimImuPower();
    void suspendRadio();
    void resumeRadio();
    void updatePcBridge();
    void updateNetworkTime();
    void applyRtcToSystemLocal();
    void updateStatusLed();

    // --- credenciales de Wi-Fi -------------------------------------------
    // NO es cifrado en sentido de seguridad: la clave vive en el propio
    // firmware, asi que quien pueda leer el flash puede tambien desensamblarlo y
    // sacarla. Lo que hace es subir el liston de "volcar el flash y buscar
    // cadenas" —que es un minuto— a "desensamblar el binario y reconstruir la
    // derivacion", que ya requiere intencion y oficio.
    //
    // El cifrado de verdad pedia clave en eFuse o cifrado de flash, y las dos
    // cosas queman fusibles de una sola escritura. Esto no toca ninguno.
    //
    // La clave se deriva de un secreto de compilacion MAS la MAC del chip, de
    // modo que el volcado de un reloj no se descifra en otro ni con una
    // herramienta generica.
    void deriveCredentialKey(uint8_t key[32]) const;
    bool saveWifiCredentials(const String& ssid, const String& password);
    bool loadWifiCredentials(String& ssid, String& password);
    // Arranca el NTP y vuelve a poner la zona horaria.
    //
    // configTime() no solo configura el SNTP: termina llamando a setTimeZone(),
    // que hace setenv("TZ", "UTC0DST0"). Es decir, BORRA la zona que se acaba de
    // poner. Toda llamada a configTime tiene que ir seguida de reponerla, o el
    // reloj pasa a mostrar UTC.
    void startTimeSync();

public:
    SystemCore();
    ~SystemCore();

    void begin();
    // Estado del panel, del lienzo y de la PSRAM. Se emite al arrancar y otra
    // vez a los diez segundos, cuando el monitor ya esta escuchando.
    void logDiagnostics();
    // Presupuesto de fotograma sobre la app activa. Solo con
    // -DAMANESER_SHOW_FPS: el puerto serie de esta placa no entrega nada, asi
    // que la pantalla es el unico canal de medida fiable.
    void drawFrameStats();
    // Milisegundos entre fotogramas segun lo que este pasando en pantalla.
    uint32_t frameInterval() const;
    // Duerme el reloj si nadie lo toca y la app activa lo permite.
    void updateAutoSleep();
    // Envia al panel solo lo que cambio. Devuelve los bytes enviados.
    uint32_t pushCanvas();
    uint32_t hashTile(const uint16_t* buffer, int band, int col) const; 
    
    // Inyecta las apps que el sistema NECESITA conocer globalmente
    void setGlobalApps(AppBase* launcher, AppBase* prismaShortcut);
    void registerBackgroundApp(AppBase* app);

    void loop();  
    void switchApp(AppBase* newApp); 
    void playHaptic(HapticPattern pattern);
    // Tren de N pulsos contables. No se puede conseguir llamando N veces a
    // playHaptic: executeHaptic reinicia la secuencia en cada llamada, asi que
    // un bucle reproduce solo el ultimo. Maximo cinco, que es lo que cabe en la
    // tabla de pasos (2N-1 = 9 de 10).
    void playHapticPulses(uint8_t count); 
    void sleepDevice(bool sleep); 
    void sendUdpCommand(const char* cmd);
    void playMelody(int type);
    void stopMelody();
    // Cierto mientras suena una melodia. Alba la reengancha para que la
    // alarma insista en vez de sonar una sola vez.
    bool isMelodyPlaying() const { return melodyActive; }
    void setWifiEnabled(bool enabled);
    bool isWifiEnabled() const;
    bool isWifiConnected() const;
    WifiSetupState getWifiState() const;
    void startWifiSetup();
    String getWifiName() const;
    String getWifiIp() const;
    String getWifiPortalName() const;
    bool getDateTime(uint16_t& year, uint8_t& month, uint8_t& day,
                     uint8_t& hour, uint8_t& minute) const;
    bool setDateTime(uint16_t year, uint8_t month, uint8_t day,
                     uint8_t hour, uint8_t minute);
    bool getClock(uint8_t& hour, uint8_t& minute) const;
    void setClock(uint8_t hour, uint8_t minute);
    void requestTimeSync();
    bool isTimeNetworkSynced() const;
    // Cierto si el RTC perdio la alimentacion desde la ultima vez que se le
    // escribio la hora: es la respuesta a "por que se reinicia la hora al
    // apagarse". Se lee del registro 0x1D del RX8130, que begin() NO borra
    // —limpia el 0x1E, que es otro—, asi que la bandera sobrevive al arranque.
    bool didRtcLosePower() const { return rtcLostPower; }
    bool isPcConnected() const;
    String getPcName() const;
    IPAddress getPcAddress() const;
    uint16_t getFugazUploadPort() const;
    bool isFugazUploadReady() const;
    bool isDriveConnected() const;
    bool isEnvmonConnected() const;
    String getEnvmonUrl() const;
    void setEnvmonUrl(const String& url);
    float getGeoLat() const { return geoLat; }
    float getGeoLon() const { return geoLon; }
    bool isGeoConfigured() const { return geoConfigured; }
    void setGeoLocation(float lat, float lon);
    void setMonochrome(bool enabled);
    bool isMonochrome() const;
    void setEnglish(bool enabled);
    bool isEnglish() const { return englishMode; }
    const char* tr(const char* es, const char* en) const {
        return englishMode ? en : es;
    }
    void setBrightness(uint8_t brightness);
    void setUserBrightness(uint8_t brightness);
    uint8_t getBrightness() const { return baseBrightness; }
    // Segundos de inactividad antes de apagar la pantalla; 0 lo desactiva.
    void setAutoSleepSeconds(uint16_t seconds);
    uint16_t getAutoSleepSeconds() const { return autoSleepMs / 1000; }
    // Coordinacion de radios bajo demanda (Wi-Fi vs. NimBLE) e IMU 6 ejes.
    void ensureWifiForApp();
    void releaseWifiIfIdle();
    void releaseWifiForBle();
    void notifyBleReleased();
    bool isBleActive() const { return bleActive; }
    void setImuGyroEnabled(bool enabled);
    bool isImuGyroEnabled() const { return imuGyroEnabled; }
    void notifyActivity();
    // -1 cuando la lectura no es valida: no es lo mismo que 0 %.
    int8_t getBatteryLevel() const;
    // Minutos de autonomia restante, o -1 si aun no hay medida fiable.
    int32_t getBatteryMinutesLeft() const;
    bool isBatteryCharging() const;
    bool isBatteryFull() const { return batteryChargeFull; }
    uint16_t getBatteryVoltageMv() const { return batteryVoltageMv; }
    uint16_t getVbusVoltageMv() const { return vbusVoltageMv; }
    bool isLowBattery() const;
    void setAlarmMelody(uint8_t melody);
    uint8_t getAlarmMelody() const;
    
    M5Canvas* getCanvas();
};
