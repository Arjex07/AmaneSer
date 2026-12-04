#include "apps/AppAire.h"

#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <math.h>
#include <string.h>

namespace {
constexpr uint32_t CACHE_TTL_SEC = 20 * 60;          // 20 min en RTC RX8130CE
constexpr uint32_t CACHE_TTL_MS = CACHE_TTL_SEC * 1000UL;
constexpr uint32_t WIFI_CONNECT_BUDGET_MS = 6500;    // 6.5 s antes de caer a DEMO

void copyUpperSafe(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    if (!src || !src[0]) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    for (; src[i] != '\0' && i + 1 < dstSize; ++i) {
        char c = src[i];
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        dst[i] = c;
    }
    dst[i] = '\0';
}

uint8_t parseMoldRisk(JsonVariantConst v) {
    if (v.isNull()) return 0;
    if (v.is<bool>()) return v.as<bool>() ? 2 : 0;
    if (v.is<int>()) {
        const int n = v.as<int>();
        return n >= 2 ? 2 : (n == 1 ? 1 : 0);
    }
    if (v.is<const char*>()) {
        String s(v.as<const char*>());
        s.toUpperCase();
        if (s.indexOf("ALT") >= 0 || s.indexOf("HIGH") >= 0 ||
            s.indexOf("CRIT") >= 0 || s.indexOf("RIESGO") >= 0) {
            return 2;
        }
        if (s.indexOf("MED") >= 0 || s.indexOf("MOD") >= 0) {
            return 1;
        }
    }
    return 0;
}

bool parseGasLeak(JsonVariantConst v) {
    if (v.isNull()) return false;
    if (v.is<bool>()) return v.as<bool>();
    if (v.is<int>()) return v.as<int>() != 0;
    if (v.is<const char*>()) {
        String s(v.as<const char*>());
        s.toUpperCase();
        return s.indexOf("ALERT") >= 0 || s.indexOf("FUGA") >= 0 ||
               s.indexOf("LEAK") >= 0 || s.indexOf("TRUE") >= 0 ||
               s.indexOf("SI") >= 0 || s.indexOf("YES") >= 0 || s == "1";
    }
    return false;
}

void drawGaugeArc(M5Canvas* canvas, int cx, int cy, int radius, float ratio,
                  uint16_t tint) {
    const float clamped = constrain(ratio, 0.04f, 1.0f);
    const int rOuter = radius + AmaneSerUI::STROKE_STRONG / 2;
    const int rInner = radius - (AmaneSerUI::STROKE_STRONG - AmaneSerUI::STROKE_STRONG / 2);
    canvas->fillSmoothCircle(cx, cy, radius, AmaneSerUI::dim(tint, 24));
    canvas->fillArc(cx, cy, rOuter, rInner, 0, 360, AmaneSerUI::dim(tint, 64));
    canvas->fillArc(cx, cy, rOuter, rInner, -90.0f, -90.0f + 360.0f * clamped,
                    tint);
}
}  // namespace

AppAire::AppAire(SystemCore* sys)
    : system(sys), discoveryStartedAt(0), cachedAtMs(0), cachedRtcEpoch(0),
      temp(22.4f), hum(48.0f), pm25(9.2f), pm10(18.5f), iaq(42), eco2(540),
      moldRisk(0), gasLeak(false), detailView(false), nvsLoaded(false),
      dataLoaded(false), fetchInProgress(false), fetchRequested(false),
      networkBurstActive(false), wifiReleasePending(false),
      gasAlertHapticPending(false), state(AireState::LIVE),
      source(DataSource::NONE) {
    locationName[0] = '\0';
}

void AppAire::loadCacheFromNvs() {
    if (nvsLoaded) return;
    nvsLoaded = true;
    Preferences prefs;
    if (!prefs.begin("amaneser_aire", true)) return;
    const uint8_t savedSrc = prefs.getUChar("src", 0);
    if (savedSrc == static_cast<uint8_t>(DataSource::SENSOR) ||
        savedSrc == static_cast<uint8_t>(DataSource::WEB)) {
        temp = prefs.getFloat("temp", temp);
        hum = prefs.getFloat("hum", hum);
        pm25 = prefs.getFloat("pm25", pm25);
        pm10 = prefs.getFloat("pm10", pm10);
        iaq = prefs.getInt("iaq", iaq);
        eco2 = prefs.getInt("eco2", eco2);
        moldRisk = prefs.getUChar("moho", 0);
        gasLeak = prefs.getBool("fuga", false);
        cachedRtcEpoch = static_cast<time_t>(prefs.getLong64("epoch", 0));
        String loc = prefs.getString("loc", "");
        copyUpperSafe(locationName, sizeof(locationName), loc.c_str());
        source = static_cast<DataSource>(savedSrc);
        dataLoaded = true;
        cachedAtMs = millis();
    }
    prefs.end();
}

void AppAire::saveCacheToNvs() const {
    if (source != DataSource::SENSOR && source != DataSource::WEB) return;
    Preferences prefs;
    if (!prefs.begin("amaneser_aire", false)) return;
    prefs.putUChar("src", static_cast<uint8_t>(source));
    prefs.putFloat("temp", temp);
    prefs.putFloat("hum", hum);
    prefs.putFloat("pm25", pm25);
    prefs.putFloat("pm10", pm10);
    prefs.putInt("iaq", iaq);
    prefs.putInt("eco2", eco2);
    prefs.putUChar("moho", moldRisk);
    prefs.putBool("fuga", gasLeak);
    prefs.putLong64("epoch", static_cast<int64_t>(cachedRtcEpoch));
    prefs.putString("loc", locationName);
    prefs.end();
}

bool AppAire::isCacheFresh() const {
    if (!dataLoaded || source == DataSource::NONE || source == DataSource::DEMO) {
        return false;
    }
    const time_t nowEpoch = time(nullptr);
    if (nowEpoch > 1700000000 && cachedRtcEpoch > 1700000000) {
        const long diff = static_cast<long>(nowEpoch - cachedRtcEpoch);
        return diff >= 0 && diff < static_cast<long>(CACHE_TTL_SEC);
    }
    return cachedAtMs > 0 && (millis() - cachedAtMs) < CACHE_TTL_MS;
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
    eco2 = 480 + static_cast<int>(140.0f * (0.5f + 0.5f * sinf(phase)));
    moldRisk = 0;
    gasLeak = false;
    copyUpperSafe(locationName, sizeof(locationName), "DEMO");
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
        // Sin credenciales Wi-Fi: conservar ultimo dato real en NVS si existe,
        // o caer a Demo offline inmediato (0 mA).
        if (!dataLoaded) {
            populateDemoData();
        } else {
            state = AireState::LIVE;
        }
        networkBurstActive = false;
        fetchRequested = false;
        wifiReleasePending = true;
    }
}

void AppAire::onEnter() {
    gestures.reset();
    detailView = false;
    loadCacheFromNvs();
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
    const int newEco2 = doc["eco2"].isNull()
                            ? eco2
                            : (doc["eco2"].is<const char*>()
                                   ? atoi(doc["eco2"].as<const char*>())
                                   : doc["eco2"].as<int>());

    if (!isfinite(newTemp) || !isfinite(newHum) || newTemp < -50.0f ||
        newTemp > 100.0f || newHum < 0.0f || newHum > 100.0f ||
        newIaq < 0 || newIaq > 1000) {
        return false;
    }

    temp = newTemp;
    hum = newHum;
    iaq = newIaq;
    eco2 = constrain(newEco2, 400, 9999);
    moldRisk = parseMoldRisk(doc["moho"]);
    const bool newLeak = parseGasLeak(doc["fuga"]);
    if (newLeak && !gasLeak) {
        gasAlertHapticPending = true;
    }
    gasLeak = newLeak;
    pm25 = doc["pm2_5"] | 0.0f;
    pm10 = doc["pm10"] | 0.0f;
    const char* loc = doc["loc"] | "KAL-MONITOR";
    copyUpperSafe(locationName, sizeof(locationName), loc);
    source = DataSource::SENSOR;
    dataLoaded = true;
    markCacheNow();
    saveCacheToNvs();
    state = AireState::LIVE;
    return true;
}

bool AppAire::tryFetchOpenMeteo() {
    // Si el usuario no fijo coordenadas manualmente en el portal cautivo,
    // autodetectar una sola vez por IP (gratuita, sin API key) y persistir en NVS.
    if (!system->isGeoConfigured() || locationName[0] == '\0' ||
        strcmp(locationName, "DEMO") == 0) {
        HTTPClient geoHttp;
        geoHttp.setConnectTimeout(2000);
        geoHttp.setTimeout(2500);
        if (geoHttp.begin("http://ip-api.com/json/?fields=status,lat,lon,city")) {
            if (geoHttp.GET() == HTTP_CODE_OK) {
                JsonDocument geoDoc;
                if (!deserializeJson(geoDoc, geoHttp.getString()) &&
                    strcmp(geoDoc["status"] | "", "success") == 0) {
                    if (!system->isGeoConfigured() &&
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
                    const char* city = geoDoc["city"] | "";
                    if (city[0] != '\0') {
                        copyUpperSafe(locationName, sizeof(locationName), city);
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
    gasLeak = false;
    moldRisk = 0;
    if (locationName[0] == '\0' || strcmp(locationName, "DEMO") == 0) {
        copyUpperSafe(locationName, sizeof(locationName), "OPEN-METEO");
    }
    source = DataSource::WEB;
    dataLoaded = true;
    markCacheNow();
    saveCacheToNvs();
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
    // Prioridad 3: Si ya tenemos un dato real previo en NVS, conservarlo;
    // si no, poblar Modo Demo offline realista (cero pantallas muertas).
    if (dataLoaded && (source == DataSource::SENSOR || source == DataSource::WEB)) {
        state = AireState::LIVE;
        Serial.println("[Aire] Red no disponible: manteniendo ultimo dato NVS");
        return;
    }
    populateDemoData();
    Serial.println("[Aire] Fuente activa: DEMO (offline)");
}

void AppAire::update() {
    if (wifiReleasePending && !fetchInProgress) {
        wifiReleasePending = false;
        system->releaseWifiIfIdle();
    }
    if (gasAlertHapticPending) {
        gasAlertHapticPending = false;
        system->playHaptic(DOBLE_PULSO);
    }

    const AmaneSerUI::Gesture gesture = gestures.update();
    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP && !fetchInProgress &&
        state == AireState::LIVE) {
        detailView = !detailView;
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
        // Tiempo agotado o sin red: conservar dato NVS o caer a Modo Demo y apagar Wi-Fi
        if (!dataLoaded) {
            populateDemoData();
        } else {
            state = AireState::LIVE;
        }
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
            if (!dataLoaded) populateDemoData();
            else state = AireState::LIVE;
            networkBurstActive = false;
            system->releaseWifiIfIdle();
        }
    }
}

void AppAire::drawMainView(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t success = AmaneSerUI::color(PaletteColor::Success);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);
    const uint16_t dimText = AmaneSerUI::color(PaletteColor::OnSurfaceDim);

    const uint16_t iaqColor = gasLeak   ? danger
                            : iaq > 150 ? danger
                            : iaq > 100 ? highlight
                            : iaq > 50  ? accent
                                        : success;
    const char* iaqStatus = gasLeak   ? system->tr("FUGA", "LEAK")
                          : iaq > 150 ? system->tr("MALO", "POOR")
                          : iaq > 100 ? system->tr("MEDIO", "MOD")
                          : iaq > 50  ? system->tr("OK", "FAIR")
                                      : system->tr("BUENO", "GOOD");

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
        float ratio;
        const char* unit;
    };
    const Gauge gauges[2] = {
        {AmaneSerUI::COL_LEFT, "TEMP", highlight, temp, temp / 40.0f, "C"},
        {AmaneSerUI::COL_RIGHT, "HUM", accent, hum, hum / 100.0f, "%"},
    };
    for (const Gauge& gauge : gauges) {
        AmaneSerUI::drawTextTracked(canvas, gauge.label, gauge.x,
                                    AmaneSerUI::Y_TOP, TextRole::Label,
                                    gauge.tint);
        drawGaugeArc(canvas, gauge.x, CLIMATE_Y, CLIMATE_R, gauge.ratio,
                     gauge.tint);
        char value[16];
        snprintf(value, sizeof(value), "%.1f", gauge.value);
        AmaneSerUI::drawText(canvas, value, gauge.x, CLIMATE_Y,
                             TextRole::Title, onSurface);
        AmaneSerUI::drawText(canvas, gauge.unit, gauge.x,
                             CLIMATE_Y + AmaneSerUI::R_DETAIL,
                             TextRole::Caption, gauge.tint);
    }

    const float pulse = gasLeak ? ((sinf(millis() / 220.0f) + 1.0f) / 2.0f) : 0.0f;
    canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                             AmaneSerUI::R_CONTROL,
                             AmaneSerUI::dim(iaqColor, gasLeak ? 48 : 24));
    AmaneSerUI::drawThickCircle(
        canvas, AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
        AmaneSerUI::R_CONTROL + pulse * AmaneSerUI::STROKE_STRONG,
        AmaneSerUI::STROKE_STRONG,
        gasLeak ? AmaneSerUI::dim(iaqColor, 140 + pulse * 115) : iaqColor);

    char index[16];
    snprintf(index, sizeof(index), "%d", iaq);
    AmaneSerUI::drawText(canvas, "IAQ", AmaneSerUI::CX,
                         AmaneSerUI::Y_LOWER - AmaneSerUI::R_DETAIL,
                         TextRole::Caption, iaqColor);
    AmaneSerUI::drawText(canvas, index, AmaneSerUI::CX, AmaneSerUI::Y_LOWER - 2,
                         TextRole::Title, onSurface);
    AmaneSerUI::drawText(canvas, iaqStatus, AmaneSerUI::CX,
                         AmaneSerUI::Y_LOWER + AmaneSerUI::R_DETAIL - 2,
                         TextRole::Caption, iaqColor);

    const char* hint = system->tr("TOCAR: DETALLE  |  B: REFRESCAR",
                                  "TAP: DETAIL  |  B: REFRESH");
    AmaneSerUI::drawAppFrame(canvas, "AIRE", hint, badgeColor);
}

void AppAire::drawDetailView(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t success = AmaneSerUI::color(PaletteColor::Success);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);
    const uint16_t dimText = AmaneSerUI::color(PaletteColor::OnSurfaceDim);

    const uint16_t badgeColor = source == DataSource::SENSOR ? success
                              : source == DataSource::WEB    ? accent
                                                             : dimText;
    const char* topBadge = source == DataSource::SENSOR ? "SENSOR"
                         : source == DataSource::WEB    ? "WEB"
                                                        : "DEMO";
    AmaneSerUI::drawText(canvas, topBadge, AmaneSerUI::CX, AmaneSerUI::Y_TOP,
                         TextRole::Caption, badgeColor);

    constexpr int METRIC_Y = AmaneSerUI::Y_PHI_MINOR;
    constexpr int METRIC_R = AmaneSerUI::R_CONTROL;

    if (source == DataSource::SENSOR) {
        // Izquierda: eCO2 (ppm)
        const uint16_t eco2Tint = eco2 > 1400 ? danger
                                : eco2 > 900  ? highlight
                                              : accent;
        AmaneSerUI::drawTextTracked(canvas, "eCO2", AmaneSerUI::COL_LEFT,
                                    AmaneSerUI::Y_TOP, TextRole::Label, eco2Tint);
        drawGaugeArc(canvas, AmaneSerUI::COL_LEFT, METRIC_Y, METRIC_R,
                     (eco2 - 400.0f) / 1600.0f, eco2Tint);
        char eco2Str[16];
        snprintf(eco2Str, sizeof(eco2Str), "%d", eco2);
        AmaneSerUI::drawText(canvas, eco2Str, AmaneSerUI::COL_LEFT, METRIC_Y,
                             TextRole::Title, onSurface);
        AmaneSerUI::drawText(canvas, "PPM", AmaneSerUI::COL_LEFT,
                             METRIC_Y + AmaneSerUI::R_DETAIL, TextRole::Caption,
                             eco2Tint);

        // Derecha: MOHO (o FUGA si alarma activa)
        const uint16_t rightTint = gasLeak       ? danger
                                 : moldRisk >= 2 ? danger
                                 : moldRisk == 1 ? highlight
                                                 : success;
        const char* rightLbl = gasLeak ? system->tr("FUGA", "LEAK")
                                       : system->tr("MOHO", "MOLD");
        const char* rightVal = gasLeak       ? system->tr("SI", "YES")
                             : moldRisk >= 2 ? system->tr("ALTO", "HIGH")
                             : moldRisk == 1 ? system->tr("MED", "MED")
                                             : system->tr("BAJO", "LOW");
        AmaneSerUI::drawTextTracked(canvas, rightLbl, AmaneSerUI::COL_RIGHT,
                                    AmaneSerUI::Y_TOP, TextRole::Label, rightTint);
        drawGaugeArc(canvas, AmaneSerUI::COL_RIGHT, METRIC_Y, METRIC_R,
                     gasLeak ? 1.0f : (moldRisk >= 2 ? 1.0f : (moldRisk == 1 ? 0.6f : 0.25f)),
                     rightTint);
        AmaneSerUI::drawText(canvas, rightVal, AmaneSerUI::COL_RIGHT, METRIC_Y,
                             TextRole::Label, onSurface);
        AmaneSerUI::drawText(canvas, "BME688", AmaneSerUI::COL_RIGHT,
                             METRIC_Y + AmaneSerUI::R_DETAIL, TextRole::Caption,
                             rightTint);
    } else {
        // WEB / DEMO: PM2.5 y PM10
        const uint16_t pm25Tint = pm25 > 35.0f ? danger
                                : pm25 > 12.0f ? highlight
                                               : success;
        const uint16_t pm10Tint = pm10 > 100.0f ? danger
                                : pm10 > 45.0f  ? highlight
                                                : accent;
        AmaneSerUI::drawTextTracked(canvas, "PM2.5", AmaneSerUI::COL_LEFT,
                                    AmaneSerUI::Y_TOP, TextRole::Label, pm25Tint);
        drawGaugeArc(canvas, AmaneSerUI::COL_LEFT, METRIC_Y, METRIC_R,
                     pm25 / 75.0f, pm25Tint);
        char pm25Str[16];
        snprintf(pm25Str, sizeof(pm25Str), "%.1f", pm25);
        AmaneSerUI::drawText(canvas, pm25Str, AmaneSerUI::COL_LEFT, METRIC_Y,
                             TextRole::Title, onSurface);
        AmaneSerUI::drawText(canvas, "UG/M3", AmaneSerUI::COL_LEFT,
                             METRIC_Y + AmaneSerUI::R_DETAIL, TextRole::Caption,
                             pm25Tint);

        AmaneSerUI::drawTextTracked(canvas, "PM10", AmaneSerUI::COL_RIGHT,
                                    AmaneSerUI::Y_TOP, TextRole::Label, pm10Tint);
        drawGaugeArc(canvas, AmaneSerUI::COL_RIGHT, METRIC_Y, METRIC_R,
                     pm10 / 150.0f, pm10Tint);
        char pm10Str[16];
        snprintf(pm10Str, sizeof(pm10Str), "%.1f", pm10);
        AmaneSerUI::drawText(canvas, pm10Str, AmaneSerUI::COL_RIGHT, METRIC_Y,
                             TextRole::Title, onSurface);
        AmaneSerUI::drawText(canvas, "UG/M3", AmaneSerUI::COL_RIGHT,
                             METRIC_Y + AmaneSerUI::R_DETAIL, TextRole::Caption,
                             pm10Tint);
    }

    // Zona inferior: ubicacion / alerta y antiguedad de la medicion
    const char* locLine = gasLeak
                              ? system->tr("ALERTA FUGA GAS", "GAS LEAK ALERT")
                              : (locationName[0] ? locationName : "AIRE");
    AmaneSerUI::drawText(canvas, locLine, AmaneSerUI::CX,
                         AmaneSerUI::Y_LOWER - AmaneSerUI::R_MICRO,
                         TextRole::Label, gasLeak ? danger : onSurface,
                         AmaneSerUI::R_HERO * 2);

    char ageBuf[28];
    if (source == DataSource::DEMO) {
        snprintf(ageBuf, sizeof(ageBuf), "%s",
                 system->tr("SIMULACION OFFLINE", "OFFLINE SIMULATION"));
    } else {
        long ageMin = 0;
        const time_t nowEpoch = time(nullptr);
        if (nowEpoch > 1700000000 && cachedRtcEpoch > 1700000000 &&
            nowEpoch >= cachedRtcEpoch) {
            ageMin = static_cast<long>((nowEpoch - cachedRtcEpoch) / 60);
        } else {
            ageMin = static_cast<long>((millis() - cachedAtMs) / 60000UL);
        }
        if (ageMin <= 0) {
            snprintf(ageBuf, sizeof(ageBuf), "%s",
                     system->tr("ACTUALIZADO AHORA", "UPDATED NOW"));
        } else {
            snprintf(ageBuf, sizeof(ageBuf),
                     system->tr("HACE %ld MIN", "%ld MIN AGO"), ageMin);
        }
    }
    AmaneSerUI::drawText(canvas, ageBuf, AmaneSerUI::CX,
                         AmaneSerUI::Y_LOWER + AmaneSerUI::R_TOUCH,
                         TextRole::Caption, dimText);

    const char* hint = system->tr("TOCAR: PRINCIPAL  |  B: REFRESCAR",
                                  "TAP: MAIN  |  B: REFRESH");
    AmaneSerUI::drawAppFrame(canvas, "AIRE", hint, badgeColor);
}

void AppAire::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Currents);

    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);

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

    if (detailView) {
        drawDetailView(canvas);
    } else {
        drawMainView(canvas);
    }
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
