#include "apps/AppAire.h"

#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include <math.h>

namespace {
constexpr uint32_t CACHE_TTL_SEC = 20 * 60;          // 20 min en RTC RX8130CE
constexpr uint32_t CACHE_TTL_MS = CACHE_TTL_SEC * 1000UL;
constexpr uint32_t WIFI_CONNECT_BUDGET_MS = 6500;    // 6.5 s antes de caer a DEMO
}  // namespace

AppAire::AppAire(SystemCore* sys)
    : system(sys), discoveryStartedAt(0), cachedAtMs(0), cachedRtcEpoch(0),
      temp(22.4f), hum(48.0f), pm25(9.2f), pm10(18.5f), iaq(42),
      dataLoaded(false), fetchInProgress(false), fetchRequested(false),
      networkBurstActive(false), wifiReleasePending(false),
      state(AireState::LIVE), source(DataSource::NONE) {}

bool AppAire::isCacheFresh() const {
    if (!dataLoaded || source == DataSource::NONE || source == DataSource::DEMO) {
        return false;
    }
    const time_t nowEpoch = time(nullptr);
    if (nowEpoch > 1700000000 && cachedRtcEpoch > 1700000000) {
        const long diff = static_cast<long>(nowEpoch - cachedRtcEpoch);
        return diff >= 0 && diff < static_cast<long>(CACHE_TTL_SEC);
    }
    return (millis() - cachedAtMs) < CACHE_TTL_MS;
}

void AppAire::markCacheNow() {
    cachedAtMs = millis();
    cachedRtcEpoch = time(nullptr);
}

void AppAire::populateDemoData() {
    uint8_t hour = 12, minute = 0;
    system->getClock(hour, minute);
    const float phase = ((hour + minute / 60.0f) - 6.0f) * (static_cast<float>(M_PI) / 12.0f);
    // Ciclo diurno realista: fresca en la manana, templada en la tarde
    temp = 20.5f + 4.8f * sinf(phase);
    hum = constrain(54.0f - 12.0f * sinf(phase), 28.0f, 82.0f);
    iaq = 38 + static_cast<int>(18.0f * (0.5f + 0.5f * sinf(phase + 0.7f)));
    pm25 = 7.5f + 4.2f * (0.5f + 0.5f * sinf(phase));
    pm10 = pm25 * 1.9f;
    source = DataSource::DEMO;
    dataLoaded = true;
    state = AireState::LIVE;
}

void AppAire::startLiveBurst(bool forceRefresh) {
    if (!forceRefresh && isCacheFresh()) {
        networkBurstActive = false;
        state = AireState::LIVE;
        return;
    }

    networkBurstActive = true;
    fetchRequested = true;
    discoveryStartedAt = millis();
    system->ensureWifiForApp();

    if (system->isWifiConnected()) {
        state = AireState::FETCHING;
    } else if (system->getWifiState() == WifiSetupState::CONNECTING) {
        state = AireState::DISCOVERING;
    } else {
        // Sin credenciales Wi-Fi configuradas -> Demo offline inmediato (0 mA)
        populateDemoData();
        networkBurstActive = false;
        fetchRequested = false;
        wifiReleasePending = true;
    }
}

void AppAire::onEnter() {
    gestures.reset();
    if (isCacheFresh()) {
        networkBurstActive = false;
        state = AireState::LIVE;
        return;
    }
    startLiveBurst(false);
}

void AppAire::fetchTask(void* context) {
    AppAire* app = static_cast<AppAire*>(context);
    app->runCascadeFetch();
    app->fetchInProgress = false;
    app->networkBurstActive = false;
    app->wifiReleasePending = true;
    vTaskDelete(nullptr);
}

bool AppAire::tryFetchKalMonitor() {
    const String baseUrl = system->getEnvmonUrl();
    if (baseUrl.length() == 0) return false;

    String endpoint = baseUrl;
    if (endpoint.endsWith("/")) endpoint.remove(endpoint.length() - 1);
    endpoint += "/api/live";

    HTTPClient http;
    http.setConnectTimeout(1000);
    http.setTimeout(1500);
    if (!http.begin(endpoint)) return false;

    const int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    const String payload = http.getString();
    http.end();

    JsonDocument doc;
    if (deserializeJson(doc, payload) || doc["temp"].isNull() ||
        doc["hum"].isNull() || doc["iaq"].isNull()) {
        return false;
    }

    const float newTemp = doc["temp"].is<const char*>()
                              ? atof(doc["temp"].as<const char*>())
                              : doc["temp"].as<float>();
    const float newHum = doc["hum"].is<const char*>()
                             ? atof(doc["hum"].as<const char*>())
                             : doc["hum"].as<float>();
    const int newIaq = doc["iaq"].is<const char*>()
                           ? atoi(doc["iaq"].as<const char*>())
                           : doc["iaq"].as<int>();

    if (!isfinite(newTemp) || !isfinite(newHum) || newTemp < -50.0f ||
        newTemp > 100.0f || newHum < 0.0f || newHum > 100.0f ||
        newIaq < 0 || newIaq > 1000) {
        return false;
    }

    temp = newTemp;
    hum = newHum;
    iaq = newIaq;
    pm25 = doc["pm2_5"] | 0.0f;
    pm10 = doc["pm10"] | 0.0f;
    source = DataSource::SENSOR;
    dataLoaded = true;
    markCacheNow();
    state = AireState::LIVE;
    return true;
}

bool AppAire::tryFetchOpenMeteo() {
    // Si el usuario no fijo coordenadas manualmente en el portal cautivo,
    // autodetectar una sola vez por IP (gratuita, sin API key) y persistir en NVS.
    if (!system->isGeoConfigured()) {
        HTTPClient geoHttp;
        geoHttp.setConnectTimeout(2000);
        geoHttp.setTimeout(2500);
        if (geoHttp.begin("http://ip-api.com/json/?fields=status,lat,lon")) {
            if (geoHttp.GET() == HTTP_CODE_OK) {
                JsonDocument geoDoc;
                if (!deserializeJson(geoDoc, geoHttp.getString()) &&
                    strcmp(geoDoc["status"] | "", "success") == 0 &&
                    !geoDoc["lat"].isNull() && !geoDoc["lon"].isNull()) {
                    const float detLat = geoDoc["lat"].as<float>();
                    const float detLon = geoDoc["lon"].as<float>();
                    if (isfinite(detLat) && isfinite(detLon) &&
                        detLat >= -90.0f && detLat <= 90.0f &&
                        detLon >= -180.0f && detLon <= 180.0f) {
                        system->setGeoLocation(detLat, detLon);
                        Serial.printf("[Aire] Ubicacion IP autodetectada: %.4f, %.4f\n",
                                      detLat, detLon);
                    }
                }
            }
            geoHttp.end();
        }
    }

    const float lat = system->getGeoLat();
    const float lon = system->getGeoLon();

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(4000);

    bool gotWeather = false;
    bool gotAir = false;
    float newTemp = temp;
    float newHum = hum;
    int newIaq = iaq;
    float newPm25 = pm25;
    float newPm10 = pm10;

    char weatherUrl[192];
    snprintf(weatherUrl, sizeof(weatherUrl),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m",
             lat, lon);
    {
        HTTPClient http;
        http.setConnectTimeout(2500);
        http.setTimeout(3500);
        if (http.begin(client, weatherUrl)) {
            if (http.GET() == HTTP_CODE_OK) {
                JsonDocument doc;
                if (!deserializeJson(doc, http.getString())) {
                    JsonObject cur = doc["current"];
                    if (!cur["temperature_2m"].isNull() &&
                        !cur["relative_humidity_2m"].isNull()) {
                        newTemp = cur["temperature_2m"].as<float>();
                        newHum = cur["relative_humidity_2m"].as<float>();
                        if (isfinite(newTemp) && isfinite(newHum)) {
                            gotWeather = true;
                        }
                    }
                }
            }
            http.end();
        }
    }

    char airUrl[192];
    snprintf(airUrl, sizeof(airUrl),
             "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f"
             "&current=us_aqi,pm2_5,pm10",
             lat, lon);
    {
        HTTPClient http;
        http.setConnectTimeout(2500);
        http.setTimeout(3500);
        if (http.begin(client, airUrl)) {
            if (http.GET() == HTTP_CODE_OK) {
                JsonDocument doc;
                if (!deserializeJson(doc, http.getString())) {
                    JsonObject cur = doc["current"];
                    if (!cur["us_aqi"].isNull()) {
                        newIaq = cur["us_aqi"].as<int>();
                        newPm25 = cur["pm2_5"] | 0.0f;
                        newPm10 = cur["pm10"] | 0.0f;
                        gotAir = true;
                    }
                }
            }
            http.end();
        }
    }

    if (!gotWeather && !gotAir) return false;

    temp = newTemp;
    hum = newHum;
    iaq = constrain(newIaq, 0, 500);
    pm25 = newPm25;
    pm10 = newPm10;
    source = DataSource::WEB;
    dataLoaded = true;
    markCacheNow();
    state = AireState::LIVE;
    return true;
}

void AppAire::runCascadeFetch() {
    // Prioridad 1: Sensor local KAL-MONITOR (2.5 s max)
    if (tryFetchKalMonitor()) {
        Serial.println("[Aire] Fuente activa: SENSOR (KAL-MONITOR)");
        return;
    }
    // Prioridad 2: Respaldo meteorologico HTTPS Open-Meteo sin clave API
    if (tryFetchOpenMeteo()) {
        Serial.println("[Aire] Fuente activa: WEB (Open-Meteo)");
        return;
    }
    // Prioridad 3: Modo Demo offline realista (cero pantallas muertas)
    populateDemoData();
    Serial.println("[Aire] Fuente activa: DEMO (offline)");
}

void AppAire::update() {
    if (wifiReleasePending && !fetchInProgress) {
        wifiReleasePending = false;
        system->releaseWifiIfIdle();
    }

    const AmaneSerUI::Gesture gesture = gestures.update();
    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP && !fetchInProgress) {
        startLiveBurst(true);
        system->playHaptic(TICK_SUAVE);
        return;
    }

    if (!networkBurstActive || fetchInProgress) return;

    if (!system->isWifiConnected()) {
        if (system->getWifiState() == WifiSetupState::CONNECTING &&
            millis() - discoveryStartedAt < WIFI_CONNECT_BUDGET_MS) {
            state = AireState::DISCOVERING;
            return;
        }
        // Tiempo agotado o sin red: caer limpio a Modo Demo y apagar Wi-Fi
        populateDemoData();
        networkBurstActive = false;
        fetchRequested = false;
        system->releaseWifiIfIdle();
        return;
    }

    if (fetchRequested) {
        fetchRequested = false;
        fetchInProgress = true;
        state = AireState::FETCHING;
        if (xTaskCreate(fetchTask, "aire_fetch", 8192, this, 2, nullptr) != pdPASS) {
            fetchInProgress = false;
            populateDemoData();
            networkBurstActive = false;
            system->releaseWifiIfIdle();
        }
    }
}

void AppAire::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Currents);

    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t success = AmaneSerUI::color(PaletteColor::Success);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);
    const uint16_t dimText = AmaneSerUI::color(PaletteColor::OnSurfaceDim);

    if (state == AireState::DISCOVERING || state == AireState::FETCHING) {
        const int angle = (millis() / 4) % 360;
        canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                                 AmaneSerUI::R_ACTION - AmaneSerUI::R_MICRO,
                                 AmaneSerUI::dim(accent, 22));
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_ACTION,
                        AmaneSerUI::R_ACTION - AmaneSerUI::R_MICRO, angle,
                        angle + 222, accent);
        AmaneSerUI::drawText(
            canvas,
            state == AireState::DISCOVERING
                ? system->tr("CONECTANDO", "CONNECTING")
                : system->tr("LEYENDO", "READING"),
            AmaneSerUI::CX, AmaneSerUI::CY, TextRole::Title,
            accent, AmaneSerUI::R_ACTION * 2 - AmaneSerUI::R_TOUCH);
        AmaneSerUI::drawAppFrame(
            canvas, "AIRE",
            state == AireState::DISCOVERING
                ? system->tr("BUSCANDO WI-FI", "FINDING WI-FI")
                : "SENSOR / OPEN-METEO",
            accent);
        return;
    }

    const float breath = (sinf(millis() / 400.0f) + 1.0f) / 2.0f;
    const uint16_t iaqColor = iaq > 150 ? danger : (iaq > 100 ? highlight : accent);

    // Distintivo discreto de origen en el eje central superior (entre TEMP y HUM)
    const char* badge = source == DataSource::SENSOR ? "SENSOR"
                      : source == DataSource::WEB    ? "WEB"
                                                     : "DEMO";
    const uint16_t badgeColor = source == DataSource::SENSOR ? success
                              : source == DataSource::WEB    ? accent
                                                             : dimText;
    AmaneSerUI::drawText(canvas, badge, AmaneSerUI::CX, AmaneSerUI::Y_TOP,
                         TextRole::Caption, badgeColor);

    constexpr int CLIMATE_Y = AmaneSerUI::Y_PHI_MINOR;
    constexpr int CLIMATE_R = AmaneSerUI::R_CONTROL;
    struct Gauge {
        int x;
        const char* label;
        uint16_t tint;
        float value;
        const char* unit;
    };
    const Gauge gauges[2] = {
        {AmaneSerUI::COL_LEFT, "TEMP", highlight, temp, "C"},
        {AmaneSerUI::COL_RIGHT, "HUM", accent, hum, "%"},
    };
    for (const Gauge& gauge : gauges) {
        AmaneSerUI::drawTextTracked(canvas, gauge.label, gauge.x,
                                    AmaneSerUI::Y_TOP, TextRole::Label,
                                    gauge.tint);
        AmaneSerUI::drawSmoothRing(canvas, gauge.x, CLIMATE_Y, CLIMATE_R,
                                   AmaneSerUI::STROKE_STRONG, gauge.tint,
                                   AmaneSerUI::dim(gauge.tint, 28));
        char value[16];
        snprintf(value, sizeof(value), "%.1f", gauge.value);
        AmaneSerUI::drawText(canvas, value, gauge.x, CLIMATE_Y,
                             TextRole::Title, onSurface);
        AmaneSerUI::drawText(canvas, gauge.unit, gauge.x,
                             CLIMATE_Y + AmaneSerUI::R_DETAIL,
                             TextRole::Caption, gauge.tint);
    }

    canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                             AmaneSerUI::R_CONTROL,
                             AmaneSerUI::dim(iaqColor, 24));
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                                AmaneSerUI::R_CONTROL + breath *
                                    AmaneSerUI::STROKE_STRONG,
                                AmaneSerUI::STROKE_STRONG,
                                AmaneSerUI::dim(iaqColor, 100 + breath * 155));
    char index[16];
    snprintf(index, sizeof(index), "%d", iaq);
    AmaneSerUI::drawText(canvas, index, AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                         TextRole::Numeric, onSurface);
    AmaneSerUI::drawText(canvas, "IAQ", AmaneSerUI::CX,
                         AmaneSerUI::Y_LOWER - AmaneSerUI::R_DETAIL,
                         TextRole::Caption, iaqColor);

    const char* hint = source == DataSource::SENSOR
                           ? system->tr("SENSOR  |  B: REFRESCAR", "SENSOR  |  B: REFRESH")
                     : source == DataSource::WEB
                           ? system->tr("OPEN-METEO  |  B: REFRESCAR", "OPEN-METEO  |  B: REFRESH")
                           : system->tr("MODO DEMO  |  B: CONECTAR", "DEMO MODE  |  B: CONNECT");
    AmaneSerUI::drawAppFrame(canvas, "AIRE", hint, badgeColor);
}

void AppAire::onExit() {
    gestures.reset();
    networkBurstActive = false;
    fetchRequested = false;
    if (!fetchInProgress) {
        system->releaseWifiIfIdle();
    }
}

void AppAire::onButtonB() {
    if (fetchInProgress) return;
    startLiveBurst(true);
    system->playHaptic(TICK_SUAVE);
}
