#include "apps/AppRuleta.h"

#include <Preferences.h>
#include <esp_system.h>
#include <math.h>

using AmaneSerUI::Gesture;
using AmaneSerUI::PaletteColor;
using AmaneSerUI::TextRole;

namespace {
constexpr uint8_t MIN_DIVISIONS = 2;
constexpr uint8_t MAX_DIVISIONS = 12;
constexpr int WHEEL_RADIUS = AmaneSerUI::R_HERO;      // 144
constexpr int HUB_RADIUS = AmaneSerUI::R_CONTROL;     //  55
constexpr int LABEL_RADIUS = (WHEEL_RADIUS + HUB_RADIUS) / 2 + 2; // 101
constexpr int MINUS_X = AmaneSerUI::CX - AmaneSerUI::R_CROWN;     //  55
constexpr int PLUS_X = AmaneSerUI::CX + AmaneSerUI::R_CROWN;      // 411
constexpr int CHIP_Y = AmaneSerUI::CY;                            // 233
constexpr float FRICTION = 1.65f; // decaimiento exponencial natural
constexpr float STOP_OMEGA = 0.14f;

float normalizeTwoPi(float a) {
    const float twoPi = 2.0f * M_PI;
    a = fmodf(a, twoPi);
    if (a < 0.0f) a += twoPi;
    return a;
}
}  // namespace

AppRuleta::AppRuleta(SystemCore* sys)
    : system(sys), divisions(6), wheelAngle(0.0f), angularVelocity(0.0f),
      spinning(false), hasResult(false), winningIndex(0),
      lastSectorUnderPointer(-1), lastStepAt(0), draggingWheel(false),
      prevFingerAngle(0.0f), prevFingerAt(0), smoothedDragOmega(0.0f) {
    loadSettings();
}

void AppRuleta::loadSettings() {
    Preferences prefs;
    if (prefs.begin("ruleta", true)) {
        divisions = prefs.getUChar("div", 6);
        prefs.end();
    }
    if (divisions < MIN_DIVISIONS || divisions > MAX_DIVISIONS) divisions = 6;
}

void AppRuleta::saveSettings() {
    Preferences prefs;
    if (prefs.begin("ruleta", false)) {
        prefs.putUChar("div", divisions);
        prefs.end();
    }
}

void AppRuleta::changeDivisions(int delta) {
    const int span = MAX_DIVISIONS - MIN_DIVISIONS + 1;
    const int next = MIN_DIVISIONS +
                     ((static_cast<int>(divisions) - MIN_DIVISIONS + delta + span) % span);
    if (next == divisions) return;
    divisions = static_cast<uint8_t>(next);
    hasResult = false;
    wheelAngle = 0.0f;
    saveSettings();
    system->playHaptic(TICK_SUAVE);
}

int AppRuleta::sectorAtPointer() const {
    // El fiel fijo esta en -PI/2 (12 en punto). El sector i ocupa
    // [wheelAngle + i*step, wheelAngle + (i+1)*step) empezando desde -PI/2.
    const float step = (2.0f * M_PI) / static_cast<float>(divisions);
    const float rel = normalizeTwoPi(-wheelAngle);
    int idx = static_cast<int>(rel / step);
    if (idx < 0) idx = 0;
    if (idx >= divisions) idx = divisions - 1;
    return idx;
}

void AppRuleta::triggerRandomSpin() {
    const uint32_t rnd = esp_random();
    const float base = 11.5f + (rnd % 1000) * 0.011f; // 11.5 .. 22.5 rad/s
    const float dir = ((rnd >> 16) & 1) ? 1.0f : -1.0f;
    angularVelocity = base * dir;
    spinning = true;
    hasResult = false;
    lastStepAt = millis();
    lastSectorUnderPointer = sectorAtPointer();
    system->playHaptic(CONFIRMACION);
}

void AppRuleta::onEnter() {
    gestures.reset();
    draggingWheel = false;
    lastStepAt = millis();
}

void AppRuleta::update() {
    const uint32_t now = millis();
    const auto touch = M5.Touch.getDetail();
    const Gesture gesture = gestures.update();

    // 1. Repeticion al mantener pulsados los botones '-' o '+'
    if (!spinning && gesture.kind == Gesture::Kind::HOLD) {
        if (AmaneSerUI::hitCircle(gesture.x, gesture.y, MINUS_X, CHIP_Y,
                                  AmaneSerUI::R_DETAIL)) {
            changeDivisions(-1);
            return;
        }
        if (AmaneSerUI::hitCircle(gesture.x, gesture.y, PLUS_X, CHIP_Y,
                                  AmaneSerUI::R_DETAIL)) {
            changeDivisions(1);
            return;
        }
    }

    // 2. Arrastre tangencial en vivo sobre la rueda
    if (touch.isPressed()) {
        const float dx = touch.x - AmaneSerUI::CX;
        const float dy = touch.y - AmaneSerUI::CY;
        const float r = hypotf(dx, dy);

        if (r >= AmaneSerUI::R_TOUCH && r <= WHEEL_RADIUS + AmaneSerUI::R_MICRO) {
            const float angle = atan2f(dy, dx);
            if (!draggingWheel) {
                draggingWheel = true;
                spinning = false;
                angularVelocity = 0.0f;
                smoothedDragOmega = 0.0f;
                prevFingerAngle = angle;
                prevFingerAt = now;
                lastSectorUnderPointer = sectorAtPointer();
            } else {
                float dTheta = angle - prevFingerAngle;
                while (dTheta > M_PI) dTheta -= 2.0f * M_PI;
                while (dTheta < -M_PI) dTheta += 2.0f * M_PI;
                const uint32_t dtMs = now - prevFingerAt;
                if (dtMs > 0) {
                    wheelAngle = normalizeTwoPi(wheelAngle + dTheta);
                    const float instOmega = dTheta / (dtMs * 0.001f);
                    smoothedDragOmega = smoothedDragOmega * 0.55f + instOmega * 0.45f;
                    prevFingerAngle = angle;
                    prevFingerAt = now;

                    const int curSector = sectorAtPointer();
                    if (curSector != lastSectorUnderPointer) {
                        lastSectorUnderPointer = curSector;
                        system->playHaptic(TICK_SUAVE);
                    }
                }
            }
        }
    } else if (draggingWheel) {
        draggingWheel = false;
        if (fabsf(smoothedDragOmega) > 1.8f) {
            angularVelocity = constrain(smoothedDragOmega * 1.45f, -26.0f, 26.0f);
            spinning = true;
            hasResult = false;
            lastStepAt = now;
        }
    }

    // 3. Toques puntuales ('-', '+', o centro para giro aleatorio)
    if (gesture.kind == Gesture::Kind::TAP) {
        if (!spinning &&
            AmaneSerUI::hitCircle(gesture.x, gesture.y, MINUS_X, CHIP_Y,
                                  AmaneSerUI::R_DETAIL)) {
            changeDivisions(-1);
            return;
        }
        if (!spinning &&
            AmaneSerUI::hitCircle(gesture.x, gesture.y, PLUS_X, CHIP_Y,
                                  AmaneSerUI::R_DETAIL)) {
            changeDivisions(1);
            return;
        }
        if (AmaneSerUI::hitCircle(gesture.x, gesture.y, AmaneSerUI::CX,
                                  AmaneSerUI::CY, HUB_RADIUS)) {
            triggerRandomSpin();
            return;
        }
    }

    // 4. Integracion inercial con friccion y escape haptico por sector
    if (spinning) {
        const float dt = constrain((now - lastStepAt) / 1000.0f, 0.002f, 0.050f);
        lastStepAt = now;

        wheelAngle = normalizeTwoPi(wheelAngle + angularVelocity * dt);
        angularVelocity *= expf(-FRICTION * dt);

        const int curSector = sectorAtPointer();
        if (curSector != lastSectorUnderPointer) {
            lastSectorUnderPointer = curSector;
            system->playHaptic(TICK_SUAVE);
        }

        if (fabsf(angularVelocity) <= STOP_OMEGA) {
            angularVelocity = 0.0f;
            spinning = false;
            winningIndex = curSector;
            hasResult = true;
            system->playHaptic(CONFIRMACION);
        }
    } else {
        lastStepAt = now;
    }
}

void AppRuleta::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    const uint16_t surface = AmaneSerUI::color(PaletteColor::Surface);
    const uint16_t raised = AmaneSerUI::color(PaletteColor::SurfaceRaised);
    const uint16_t structure = AmaneSerUI::color(PaletteColor::Structure);
    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);

    // 1. Plato circular base y aro exterior
    canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY, WHEEL_RADIUS, raised);
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                WHEEL_RADIUS, AmaneSerUI::STROKE_STRONG, structure);

    const float stepRad = (2.0f * M_PI) / static_cast<float>(divisions);
    const float stepDeg = 360.0f / static_cast<float>(divisions);
    const int activeSector = sectorAtPointer();

    // Resalte perimetral del sector bajo la aguja (o ganador al detenerse)
    const float winStartDeg = -90.0f + (wheelAngle * 180.0f / M_PI) +
                              activeSector * stepDeg;
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, WHEEL_RADIUS,
                    WHEEL_RADIUS - AmaneSerUI::STROKE_HEAVY,
                    winStartDeg, winStartDeg + stepDeg,
                    hasResult && !spinning ? highlight : AmaneSerUI::dim(accent, 160));

    // 2. Divisorias radiales en Structure y etiquetas de sector centradas
    for (uint8_t i = 0; i < divisions; ++i) {
        const float edgeAngle = -M_PI_2 + wheelAngle + i * stepRad;
        const int x0 = AmaneSerUI::CX + static_cast<int>(cosf(edgeAngle) * HUB_RADIUS);
        const int y0 = AmaneSerUI::CY + static_cast<int>(sinf(edgeAngle) * HUB_RADIUS);
        const int x1 = AmaneSerUI::CX + static_cast<int>(cosf(edgeAngle) * WHEEL_RADIUS);
        const int y1 = AmaneSerUI::CY + static_cast<int>(sinf(edgeAngle) * WHEEL_RADIUS);
        canvas->drawWideLine(x0, y0, x1, y1, AmaneSerUI::STROKE_REGULAR, structure);

        const float midAngle = edgeAngle + stepRad * 0.5f;
        const int lx = AmaneSerUI::CX + static_cast<int>(cosf(midAngle) * LABEL_RADIUS);
        const int ly = AmaneSerUI::CY + static_cast<int>(sinf(midAngle) * LABEL_RADIUS);

        char sectorTxt[8];
        if (divisions == 2) {
            snprintf(sectorTxt, sizeof(sectorTxt), "%s",
                     i == 0 ? system->tr("SI", "YES") : "NO");
        } else {
            snprintf(sectorTxt, sizeof(sectorTxt), "%u", static_cast<unsigned>(i + 1));
        }
        const bool isWinner = (i == activeSector);
        AmaneSerUI::drawText(canvas, sectorTxt, lx, ly, TextRole::Label,
                             isWinner ? highlight : onSurface);
    }

    // 3. Nucleo central limpio con el resultado ganador (o contador de opciones)
    AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                               HUB_RADIUS, AmaneSerUI::STROKE_STRONG,
                               hasResult && !spinning ? highlight : accent,
                               surface);

    char centerTxt[8];
    if (hasResult && !spinning) {
        if (divisions == 2) {
            snprintf(centerTxt, sizeof(centerTxt), "%s",
                     winningIndex == 0 ? system->tr("SI", "YES") : "NO");
        } else {
            snprintf(centerTxt, sizeof(centerTxt), "%d", winningIndex + 1);
        }
        AmaneSerUI::drawText(canvas, centerTxt, AmaneSerUI::CX, AmaneSerUI::CY,
                             divisions == 2 ? TextRole::Title : TextRole::Numeric,
                             highlight, HUB_RADIUS * 2 - AmaneSerUI::R_TOUCH);
    } else {
        snprintf(centerTxt, sizeof(centerTxt), "%u",
                 static_cast<unsigned>(divisions));
        AmaneSerUI::drawText(canvas, centerTxt, AmaneSerUI::CX, AmaneSerUI::CY,
                             TextRole::Title, onSurface);
    }

    // 4. Fiel fijo dorado a las 12 en punto
    const int tipY = AmaneSerUI::CY - WHEEL_RADIUS + AmaneSerUI::STROKE_STRONG;
    const int baseY = AmaneSerUI::CY - WHEEL_RADIUS - AmaneSerUI::R_MICRO;
    canvas->fillTriangle(AmaneSerUI::CX, tipY,
                         AmaneSerUI::CX - AmaneSerUI::STROKE_HEAVY, baseY,
                         AmaneSerUI::CX + AmaneSerUI::STROKE_HEAVY, baseY,
                         highlight);

    // 5. Controles laterales '-' y '+' para ajustar divisiones cuando esta quieta
    if (!spinning) {
        AmaneSerUI::drawSmoothRing(canvas, MINUS_X, CHIP_Y,
                                   AmaneSerUI::R_TOUCH,
                                   AmaneSerUI::STROKE_REGULAR, accent, surface);
        AmaneSerUI::drawText(canvas, "-", MINUS_X, CHIP_Y, TextRole::Label, accent);

        AmaneSerUI::drawSmoothRing(canvas, PLUS_X, CHIP_Y,
                                   AmaneSerUI::R_TOUCH,
                                   AmaneSerUI::STROKE_REGULAR, accent, surface);
        AmaneSerUI::drawText(canvas, "+", PLUS_X, CHIP_Y, TextRole::Label, accent);
    }

    char hint[32];
    if (spinning) {
        snprintf(hint, sizeof(hint), "%s", system->tr("GIRANDO...", "SPINNING..."));
    } else if (divisions == 2) {
        snprintf(hint, sizeof(hint), "%s",
                 system->tr("SI / NO  |  DESLIZA O B", "YES / NO  |  SPIN OR B"));
    } else {
        snprintf(hint, sizeof(hint),
                 system->tr("%u OPCIONES  |  GIRA O B", "%u OPTIONS  |  SPIN OR B"),
                 static_cast<unsigned>(divisions));
    }
    AmaneSerUI::drawAppFrame(canvas, "RULETA", hint,
                             hasResult && !spinning ? highlight : accent);
}

void AppRuleta::onExit() {
    gestures.reset();
    draggingWheel = false;
    spinning = false;
    angularVelocity = 0.0f;
}

void AppRuleta::onButtonB() {
    triggerRandomSpin();
}
