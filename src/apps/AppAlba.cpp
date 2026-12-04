#include "apps/AppAlba.h"
#include <math.h>
#include <time.h>

using AmaneSerUI::Gesture;
using AmaneSerUI::PaletteColor;
using AmaneSerUI::TextRole;

namespace {
constexpr uint32_t BIRD_DURATION_MS = 3600;
// Fila de controles de la alarma. Antes estas tres zonas eran invisibles: la
// unica pista de que la mitad izquierda sumaba una hora estaba en el texto
// curvo del borde. Ahora cada una tiene un objetivo dibujado.
// El chip central muestra la hora que activa, asi que la fila "ALARMA 07:30"
// que habia encima sobra.
//
// La fila va POR DEBAJO del horizonte de la firma.
//
// Antes ambos colgaban del mismo corte aureo (Y_PHI_MAJOR): la cima del arco
// caia en 288 y los chips en 301, trece pixeles, asi que la linea del amanecer
// atravesaba los tres circulos por dentro. Anclarlos al mismo punto los
// condenaba a chocar.
//
// La cima del arco es su punto mas alto y esta en el centro, que es donde
// tambien esta el chip central: por eso la holgura se mide contra Y_PHI_MAJOR y
// no contra el arco a la altura de cada chip, que cae mas abajo.
// Margen antes de aceptar un gesto de apagado, y tiempo que hay que sostenerlo.
constexpr uint32_t RING_GRACE_MS = 3000;
constexpr uint32_t GESTURE_HOLD_MS = 600;

constexpr int CONTROL_R = AmaneSerUI::R_DETAIL;                          // 34
// Altura de la banda sensible de la fila. El chip se dibuja con radio 34 pero se
// atiende hasta R_CONTROL: el area de impacto puede ser mayor que la forma, y
// aqui debe serlo.
constexpr int ROW_REACH = AmaneSerUI::R_CONTROL;                         // 55
constexpr int CONTROL_Y =
    AmaneSerUI::Y_PHI_MAJOR + CONTROL_R + AmaneSerUI::STROKE_HEAVY;      // 330
}  // namespace

AppAlba::AppAlba(SystemCore* sys)
    : system(sys), isAlarmRinging(false), ringingSince(0),
      gestureHeldSince(0), lastCheckedMinute(-1), lastTriggerDay(-1),
      snoozeActive(false), alarmEnabled(false),
      alarmHour(7), alarmMinute(30), configMode(false), displayMode(0),
      snoozeUntil(0), lastAlarmTrigger(0),
      lastBirdHour(-1), birdStartAt(0), birdChimeDone(false) {
    loadSettings();
}

void AppAlba::loadSettings() {
    Preferences prefs;
    if (prefs.begin("alba", true)) {
        alarmHour = prefs.getUChar("hour", 7);
        alarmMinute = prefs.getUChar("min", 30);
        alarmEnabled = prefs.getBool("enabled", false);
        prefs.end();
    }
    if (alarmHour < 0 || alarmHour > 23) alarmHour = 7;
    if (alarmMinute < 0 || alarmMinute > 59) alarmMinute = 30;
}

void AppAlba::saveSettings() {
    Preferences prefs;
    if (prefs.begin("alba", false)) {
        prefs.putUChar("hour", static_cast<uint8_t>(alarmHour));
        prefs.putUChar("min", static_cast<uint8_t>(alarmMinute));
        prefs.putBool("enabled", alarmEnabled);
        prefs.end();
    }
}

void AppAlba::onEnter() {
    // El estado de alarma continúa vivo en segundo plano si suena.
    gestures.reset();
}

void AppAlba::startRinging() {
    isAlarmRinging = true;
    ringingSince = millis();
    gestureHeldSince = 0;
    system->sleepDevice(false);
    system->switchApp(this);
    system->playMelody(system->getAlarmMelody() + 1);
}

void AppAlba::stopRinging(bool allowSnooze) {
    isAlarmRinging = false;
    gestureHeldSince = 0;
    system->stopMelody();

    if (allowSnooze && alarmEnabled) {
        snoozeActive = true;
        snoozeUntil = time(nullptr) + 5 * 60;
        system->playHaptic(DOBLE_PULSO);
    } else {
        snoozeActive = false;
        snoozeUntil = 0;
        system->playHaptic(CONFIRMACION);
    }
}

void AppAlba::backgroundUpdate() {
    struct tm timeinfo;
    const time_t now = time(nullptr);
    const bool timeValid = now > 1700000000 && localtime_r(&now, &timeinfo);

    if (snoozeActive) {
        if (!alarmEnabled) {
            snoozeActive = false;
            snoozeUntil = 0;
        } else if (now >= snoozeUntil) {
            snoozeActive = false;
            startRinging();
        }
    }

    // Se dispara al CRUZAR la hora, como máximo una vez por día de calendario.
    if (timeValid) {
        constexpr int MINUTES_PER_DAY = 24 * 60;
        const int nowMinute = timeinfo.tm_hour * 60 + timeinfo.tm_min;
        const int alarmMinuteOfDay = alarmHour * 60 + alarmMinute;

        if (lastCheckedMinute < 0) {
            // Primer ciclo tras arrancar: inicializar sin disparar alarma retroactiva
            lastCheckedMinute = static_cast<int16_t>(nowMinute);
            if (nowMinute == alarmMinuteOfDay) {
                lastTriggerDay = timeinfo.tm_yday;
            }
        } else {
            if (alarmEnabled && !isAlarmRinging && !snoozeActive) {
                // Solo una vez por día (a menos que se cambie la hora de la alarma)
                if (lastTriggerDay != timeinfo.tm_yday) {
                    const int sinceAlarm =
                        (nowMinute - alarmMinuteOfDay + MINUTES_PER_DAY) % MINUTES_PER_DAY;
                    const int sinceLastCheck =
                        (nowMinute - lastCheckedMinute + MINUTES_PER_DAY) % MINUTES_PER_DAY;
                    if (sinceAlarm <= 2 && sinceAlarm <= sinceLastCheck) {
                        lastTriggerDay = timeinfo.tm_yday;
                        lastAlarmTrigger = now;
                        startRinging();
                    }
                }
            }
            lastCheckedMinute = static_cast<int16_t>(nowMinute);
        }
    }

    // --- control durante el timbre de alarma --------------------------------
    if (isAlarmRinging) {
        const uint32_t elapsed = millis() - ringingSince;

        // La melodía suena en bucle mientras la alarma continúe activa
        if (elapsed > RING_GRACE_MS && !system->isMelodyPlaying()) {
            system->playMelody(system->getAlarmMelody() + 1);
        }

        // Apagado físico por volteo boca abajo (pantalla contra la mesa)
        float ax, ay, az;
        if (elapsed >= RING_GRACE_MS && M5.Imu.getAccelData(&ax, &ay, &az)) {
            const bool faceDown = az < -0.7f;
            if (faceDown) {
                if (gestureHeldSince == 0) gestureHeldSince = millis();
                if (millis() - gestureHeldSince >= GESTURE_HOLD_MS) {
                    stopRinging(false);
                }
            } else {
                gestureHeldSince = 0;
            }
        }
    }
}

void AppAlba::update() {
    backgroundUpdate();

    // Si la alarma está sonando, tocar la pantalla la apaga de inmediato
    if (isAlarmRinging) {
        if (M5.Touch.getDetail().isPressed()) {
            gestures.reset();
            stopRinging(false);
            return;
        }
    }

    const Gesture gesture = gestures.update();

    if (gesture.kind == Gesture::Kind::HOLD && !isAlarmRinging &&
        displayMode == 0) {
        adjustAlarm(gesture.x, gesture.y, true);
        return;
    }
    if (gesture.kind != Gesture::Kind::TAP) return;

    if (isAlarmRinging) {
        stopRinging(false);
        return;
    }

    // El centro alterna entre digital y reloj de sol en los dos modos.
    if (AmaneSerUI::hitCircle(gesture.x, gesture.y, AmaneSerUI::CX,
                              AmaneSerUI::CY, AmaneSerUI::R_CONTROL)) {
        displayMode = (displayMode + 1) % 2;
        system->playHaptic(DOBLE_PULSO);
        return;
    }

    if (displayMode != 0) return;

    // Tocar el cielo superior lanza el vuelo del halcon bajo demanda
    if (gesture.y <= AmaneSerUI::Y_UPPER - AmaneSerUI::R_MICRO) {
        birdStartAt = millis();
        birdChimeDone = false;
        return;
    }

    adjustAlarm(gesture.x, gesture.y, false);
}

void AppAlba::adjustAlarm(int x, int y, bool repeating) {
    if (abs(y - CONTROL_Y) > ROW_REACH) return;

    const int columns[3] = {AmaneSerUI::COL_LEFT, AmaneSerUI::CX,
                            AmaneSerUI::COL_RIGHT};
    int nearest = 0;
    for (int i = 1; i < 3; ++i) {
        if (abs(x - columns[i]) < abs(x - columns[nearest])) nearest = i;
    }

    if (nearest == 0) {
        alarmHour = (alarmHour + 1) % 24;
        lastTriggerDay = -1; // Permite que suene hoy a la nueva hora
        saveSettings();
        system->playHaptic(TICK_SUAVE);
    } else if (nearest == 2) {
        alarmMinute = (alarmMinute + 5) % 60;
        lastTriggerDay = -1; // Permite que suene hoy a la nueva hora
        saveSettings();
        system->playHaptic(TICK_SUAVE);
    } else if (!repeating) {
        alarmEnabled = !alarmEnabled;
        if (!alarmEnabled) {
            stopRinging(false);
        }
        saveSettings();
        system->playHaptic(alarmEnabled ? CONFIRMACION : DOBLE_PULSO);
    }
}

void AppAlba::drawDawnLight(M5Canvas* canvas) {
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    constexpr float R = static_cast<float>(AmaneSerUI::BRAND_HORIZON_RADIUS);
    constexpr float DAWN_HALF = static_cast<float>(AmaneSerUI::R_HERO);
    constexpr int SEGMENTS = 24;
    auto horizonOffset = [&](float dx) -> float {
        return R - sqrtf(R * R - dx * dx);
    };

    // 4 tiras finas de resplandor calido subiendo sobre el horizonte del alba
    struct GlowStrip { int lift; uint8_t alpha; float halfScale; float width; };
    static const GlowStrip strips[4] = {
        {13, 18,  0.62f, 3.0f},
        {9,  36,  0.76f, 2.8f},
        {5,  64,  0.88f, 2.5f},
        {2,  115, 0.96f, 2.2f}
    };
    for (const GlowStrip& s : strips) {
        const float half = DAWN_HALF * s.halfScale;
        const uint16_t tone = AmaneSerUI::dim(highlight, s.alpha);
        float px = AmaneSerUI::CX - half;
        float py = AmaneSerUI::Y_PHI_MAJOR + horizonOffset(-half) - s.lift;
        for (int i = 1; i <= SEGMENTS; ++i) {
            const float dx = -half + (2.0f * half * i) / SEGMENTS;
            const float nx = AmaneSerUI::CX + dx;
            const float ny = AmaneSerUI::Y_PHI_MAJOR + horizonOffset(dx) - s.lift;
            canvas->drawWideLine(px, py, nx, ny, s.width, tone);
            px = nx; py = ny;
        }
    }

    // Filo principal dorado sobre la linea del alba, afinado en los extremos
    float px = AmaneSerUI::CX - DAWN_HALF;
    float py = AmaneSerUI::Y_PHI_MAJOR + horizonOffset(-DAWN_HALF);
    for (int i = 1; i <= SEGMENTS; ++i) {
        const float dx = -DAWN_HALF + (2.0f * DAWN_HALF * i) / SEGMENTS;
        const float nx = AmaneSerUI::CX + dx;
        const float ny = AmaneSerUI::Y_PHI_MAJOR + horizonOffset(dx);
        const float taper = max(0.0f, 1.0f - fabsf(dx) / DAWN_HALF);
        const uint8_t alpha = static_cast<uint8_t>(64 + 191 * taper);
        canvas->drawWideLine(px, py, nx, ny,
                             1.0f + taper * (AmaneSerUI::STROKE_REGULAR - 0.5f),
                             AmaneSerUI::dim(highlight, alpha));
        px = nx; py = ny;
    }
}

void AppAlba::drawFalcon(M5Canvas* canvas) {
    if (birdStartAt == 0) return;
    const uint32_t elapsed = millis() - birdStartAt;
    if (elapsed >= BIRD_DURATION_MS) {
        birdStartAt = 0;
        return;
    }

    const float t = elapsed / static_cast<float>(BIRD_DURATION_MS);
    if (t >= 0.48f && !birdChimeDone) {
        birdChimeDone = true;
        system->playHaptic(TICK_SUAVE);
    }

    const float bx = (AmaneSerUI::CX - AmaneSerUI::R_CROWN) +
                     (AmaneSerUI::R_CROWN * 2.0f) * t;
    const float by = (AmaneSerUI::Y_TOP + AmaneSerUI::R_MICRO) -
                     sinf(t * static_cast<float>(M_PI)) * AmaneSerUI::R_MICRO +
                     sinf(t * static_cast<float>(M_PI) * 3.0f) * 3.0f;
    const float fade = sinf(t * static_cast<float>(M_PI));
    const float glideEnv = (t > 0.36f && t < 0.70f) ? 0.18f : 1.0f;
    const float flap = sinf(elapsed * 0.017f) * glideEnv;
    const float rot = -0.07f + cosf(t * static_cast<float>(M_PI)) * 0.09f;
    const float cs = cosf(rot), sn = sinf(rot);

    auto tx = [&](float lx, float ly) -> int {
        return static_cast<int>(lroundf(bx + lx * cs - ly * sn));
    };
    auto ty = [&](float lx, float ly) -> int {
        return static_cast<int>(lroundf(by + lx * sn + ly * cs));
    };
    auto tri = [&](float x0, float y0, float x1, float y1, float x2, float y2,
                   uint16_t col) {
        canvas->fillTriangle(tx(x0, y0), ty(x0, y0), tx(x1, y1), ty(x1, y1),
                             tx(x2, y2), ty(x2, y2), col);
    };

    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t mainCol = AmaneSerUI::dim(
        highlight, static_cast<uint8_t>(constrain(fade * 1.4f, 0.0f, 1.0f) * 255));
    const uint16_t backCol = AmaneSerUI::dim(
        highlight, static_cast<uint8_t>(constrain(fade * 0.85f, 0.0f, 1.0f) * 255));

    // Ala trasera (lejana, atenuada para profundidad)
    const float backTipX = -11.0f - flap * 3.0f;
    const float backTipY = -14.0f - flap * 9.0f;
    tri(5.0f, -2.5f, backTipX, backTipY, -5.0f, -1.5f, backCol);

    // Cuerpo aerodinamico fusiforme + cola larga en abanico
    tri(15.0f, 0.0f, 3.0f, -3.5f, 3.0f, 3.5f, mainCol);
    tri(3.0f, -3.5f, -10.0f, -1.6f, 3.0f, 3.5f, mainCol);
    tri(3.0f, 3.5f, -10.0f, -1.6f, -10.0f, 1.8f, mainCol);
    tri(-10.0f, -1.6f, -21.0f, -4.2f, -18.5f, 0.0f, mainCol);
    tri(-10.0f, 1.8f, -18.5f, 0.0f, -21.0f, 4.2f, mainCol);
    tri(-10.0f, -1.6f, -18.5f, 0.0f, -10.0f, 1.8f, mainCol);

    // Ala delantera en guadana (larga, puntiaguda y barrida atras)
    const float frontTipX = -14.0f - flap * 2.5f;
    const float frontTipY = -12.0f + flap * 14.0f;
    const float elbowX = 1.5f;
    const float elbowY = -4.5f + flap * 5.0f;
    tri(6.5f, -1.0f, elbowX, elbowY, -6.0f, 1.5f, mainCol);
    tri(elbowX, elbowY, frontTipX, frontTipY, -6.0f, 1.5f, mainCol);
}

void AppAlba::drawDigital(M5Canvas* canvas, const struct tm* now,
                          bool validTime) {
    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);
    const uint16_t dimText = AmaneSerUI::color(PaletteColor::OnSurfaceDim);

    if (validTime) {
        if (now->tm_min == 0 && now->tm_sec < 10 && now->tm_hour != lastBirdHour) {
            lastBirdHour = static_cast<int8_t>(now->tm_hour);
            birdStartAt = millis();
            birdChimeDone = false;
        } else if (now->tm_min != 0) {
            lastBirdHour = static_cast<int8_t>(now->tm_hour);
        }
    }

    drawDawnLight(canvas);

    char timeStr[8] = "--:--";
    if (validTime) {
        snprintf(timeStr, sizeof(timeStr), "%02d:%02d", now->tm_hour,
                 now->tm_min);
    }
    // Reloj subido (CY - R_DETAIL = 199) y ampliado +9% para abrir cielo limpio
    // sobre la linea dorada del alba.
    constexpr int CLOCK_INK_OFFSET = 16;
    AmaneSerUI::drawTextScaled(
        canvas, timeStr, AmaneSerUI::CX,
        AmaneSerUI::CY - AmaneSerUI::R_DETAIL + CLOCK_INK_OFFSET,
        TextRole::Hero, 1.09f, onSurface);

    drawFalcon(canvas);

    // Tres objetivos visibles de 68 px: +1 hora, la alarma misma y +5 minutos.
    char alarmStr[8];
    snprintf(alarmStr, sizeof(alarmStr), "%02d:%02d", alarmHour, alarmMinute);
    auto chip = [&](int x, const char* label, uint16_t tint, bool solid) {
        if (solid) {
            canvas->fillSmoothCircle(x, CONTROL_Y, CONTROL_R, tint);
        } else {
            // STROKE_STRONG, no REGULAR: fillSmoothCircle suaviza las dos
            // caras del anillo, asi que de 3 px solo 2 salen a color pleno y
            // el boton se lee como un halo blando en vez de un borde. Con 5
            // quedan 4 solidos y el contorno se define.
            AmaneSerUI::drawSmoothRing(canvas, x, CONTROL_Y, CONTROL_R,
                                       AmaneSerUI::STROKE_STRONG, tint,
                                       AmaneSerUI::dim(tint, 45));
        }
        AmaneSerUI::drawText(canvas, label, x, CONTROL_Y, TextRole::Label,
                             solid ? AmaneSerUI::color(PaletteColor::Surface)
                                   : tint,
                             CONTROL_R * 2 - AmaneSerUI::R_MICRO);
    };
    chip(AmaneSerUI::COL_LEFT, "+1H", accent, false);
    chip(AmaneSerUI::COL_RIGHT, "+5M", accent, false);
    chip(AmaneSerUI::CX, alarmStr, alarmEnabled ? accent : dimText,
         alarmEnabled);

    AmaneSerUI::drawAppFrame(
        canvas, "ALBA",
        isAlarmRinging ? system->tr("TOCA PARA APAGAR", "TAP TO STOP")
                       : system->tr("CENTRO: RELOJ DE SOL", "CENTER: SUNDIAL"),
        AmaneSerUI::color(isAlarmRinging ? PaletteColor::Danger
                                         : PaletteColor::OnSurfaceDim));
}

void AppAlba::drawSundial(M5Canvas* canvas, const struct tm* now,
                          bool validTime) {
    const uint16_t structure = AmaneSerUI::color(PaletteColor::Structure);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);

    canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                             AmaneSerUI::R_SAFE,
                             AmaneSerUI::dim(
                                 AmaneSerUI::color(PaletteColor::SurfaceRaised),
                                 170));
    // Sin anillo en R_SAFE: duplicaba el bisel fisico y apretaba el titulo
    // curvo, que corre justo por dentro. El plato empieza en R_HERO.
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                AmaneSerUI::R_HERO, AmaneSerUI::STROKE_REGULAR,
                                structure);
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                AmaneSerUI::R_ACTION,
                                AmaneSerUI::STROKE_REGULAR, structure);
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                AmaneSerUI::R_CONTROL,
                                AmaneSerUI::STROKE_REGULAR, structure);

    // Los numerales van un peldano por dentro de la corona: a R_CROWN
    // compartian radio con el anillo de chrome y XII chocaba con el titulo.
    constexpr int NUMERAL_RADIUS = AmaneSerUI::R_CROWN - AmaneSerUI::R_TOUCH;
    constexpr int MINUTE_RADIUS = AmaneSerUI::R_HERO - AmaneSerUI::R_TOUCH;
    const char* numerals[] = {"XII", "I", "II", "III", "IV", "V",
                              "VI", "VII", "VIII", "IX", "X", "XI"};
    for (int i = 0; i < 12; ++i) {
        const float angle = i * M_PI / 6.0f - M_PI_2;
        AmaneSerUI::drawText(
            canvas, numerals[i],
            AmaneSerUI::CX + cosf(angle) * NUMERAL_RADIUS,
            AmaneSerUI::CY + sinf(angle) * NUMERAL_RADIUS,
            TextRole::Label, AmaneSerUI::color(PaletteColor::OnSurfaceDim));
    }

    if (validTime) {
        const float hours = now->tm_hour + now->tm_min / 60.0f;
        const float hourAngle = fmodf(hours, 12.0f) * M_PI / 6.0f - M_PI_2;
        // La sombra llega al borde del plato, no al del cristal.
        constexpr int shadowRadius = NUMERAL_RADIUS - AmaneSerUI::R_TOUCH;
        const int shadowX = AmaneSerUI::CX + cosf(hourAngle) * shadowRadius;
        const int shadowY = AmaneSerUI::CY + sinf(hourAngle) * shadowRadius;
        canvas->fillTriangle(AmaneSerUI::CX,
                             AmaneSerUI::CY - AmaneSerUI::R_CONTROL, shadowX,
                             shadowY, AmaneSerUI::CX,
                             AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             AmaneSerUI::dim(
                                 AmaneSerUI::color(PaletteColor::Surface), 128));

        canvas->fillTriangle(AmaneSerUI::CX,
                             AmaneSerUI::CY - AmaneSerUI::R_CONTROL,
                             AmaneSerUI::CX + AmaneSerUI::R_MICRO,
                             AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             AmaneSerUI::CX,
                             AmaneSerUI::CY + AmaneSerUI::R_DETAIL, highlight);
        canvas->fillTriangle(AmaneSerUI::CX,
                             AmaneSerUI::CY - AmaneSerUI::R_CONTROL,
                             AmaneSerUI::CX - AmaneSerUI::R_MICRO,
                             AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             AmaneSerUI::CX,
                             AmaneSerUI::CY + AmaneSerUI::R_DETAIL,
                             AmaneSerUI::dim(
                                 AmaneSerUI::color(PaletteColor::Highlight),
                                 173));

        // El punto de minutos viaja entre los anillos R_HERO y R_ACTION:
        // antes recorria el radio 202 y cruzaba el anillo de chrome, y sobre
        // R_HERO pisaba los numerales.
        const float minuteAngle =
            (now->tm_min + now->tm_sec / 60.0f) * M_PI / 30.0f - M_PI_2;
        canvas->fillSmoothCircle(
            AmaneSerUI::CX + cosf(minuteAngle) * MINUTE_RADIUS,
            AmaneSerUI::CY + sinf(minuteAngle) * MINUTE_RADIUS,
            AmaneSerUI::STROKE_STRONG,
            AmaneSerUI::color(PaletteColor::Accent));
    }

    AmaneSerUI::drawAppFrame(canvas, "ALBA",
                             system->tr("CENTRO: RELOJ DIGITAL", "CENTER: DIGITAL"),
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
}

void AppAlba::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    // Parpadeo suave si la alarma esta sonando.
    if (isAlarmRinging && (millis() / 300) % 2 == 0) {
        canvas->fillSprite(AmaneSerUI::color(PaletteColor::Structure));
    }

    struct tm timeinfo;
    const time_t now = time(nullptr);
    const bool validTime = now > 1700000000 && localtime_r(&now, &timeinfo);

    // El amanecer de Alba: la linea del horizonte, baja y ancha.
    if (displayMode == 0) AmaneSerUI::drawSignature(canvas,
                                                    AmaneSerUI::Signature::Dawn);
    if (displayMode == 0) drawDigital(canvas, &timeinfo, validTime);
    else drawSundial(canvas, &timeinfo, validTime);
}

void AppAlba::onExit() {
    // Si la alarma estaba sonando y el usuario cambia de pantalla (ej. Botón A hacia Nexo),
    // apagar la alarma de inmediato para no dejar sonido zombi en segundo plano.
    if (isAlarmRinging) {
        stopRinging(false);
    }
    gestures.reset();
}

void AppAlba::onButtonB() {
    if (isAlarmRinging || snoozeActive) {
        stopRinging(false);
    } else {
        alarmEnabled = !alarmEnabled;
        if (!alarmEnabled) {
            stopRinging(false);
        }
        saveSettings();
        system->playHaptic(alarmEnabled ? CONFIRMACION : DOBLE_PULSO);
    }
}
