#include "apps/AppOrbita.h"

#include <esp_timer.h>
#include <math.h>

AppOrbita::AppOrbita(SystemCore* sys)
    : system(sys), isRunning(false), totalSeconds(25 * 60),
      remainingSeconds(25 * 60), lastTickUs(0), lastUpdateAt(0),
      pomodoroCount(0), orbitaState(0) {}

void AppOrbita::onEnter() {
    gestures.reset();
    lastUpdateAt = millis();
    if (!isRunning) {
        lastTickUs = static_cast<uint64_t>(esp_timer_get_time());
    }
}

void AppOrbita::update() {
    const uint32_t nowMs = millis();
    // Si venimos de reposo o de una pausa larga sin update(), limpiar gestos
    // residuales para evitar un TAP fantasma que pause/inicie al despertar.
    if (nowMs - lastUpdateAt > 400UL) {
        gestures.reset();
    }
    lastUpdateAt = nowMs;

    const AmaneSerUI::Gesture gesture = gestures.update();

    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
        isRunning = !isRunning;
        lastTickUs = static_cast<uint64_t>(esp_timer_get_time());
        system->playHaptic(TICK_SUAVE);
    }

    backgroundUpdate();
}

void AppOrbita::backgroundUpdate() {
    if (!isRunning) return;

    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    if (nowUs < lastTickUs) {
        lastTickUs = nowUs;
        return;
    }
    const uint64_t elapsedSec = (nowUs - lastTickUs) / 1000000ULL;
    if (elapsedSec == 0) return;

    remainingSeconds -= static_cast<long>(elapsedSec);
    lastTickUs += elapsedSec * 1000000ULL;

    if (remainingSeconds <= 0) {
        uint8_t melody = 2;
        HapticPattern haptic = CRESCENDO;
        if (orbitaState == 0) {
            pomodoroCount++;
            if (pomodoroCount >= 4) {
                orbitaState = 2;
                totalSeconds = 20 * 60;
                pomodoroCount = 0;
            } else {
                orbitaState = 1;
                totalSeconds = 5 * 60;
            }
            melody = 2;
            haptic = CRESCENDO;
        } else {
            orbitaState = 0;
            totalSeconds = 25 * 60;
            melody = 3;
            haptic = DOBLE_PULSO;
        }

        remainingSeconds = totalSeconds;
        isRunning = false;

        // Despertar pantalla y volver a Orbita (igual que Alba al sonar alarma)
        system->sleepDevice(false);
        system->switchApp(this);
        system->playMelody(melody);
        system->playHaptic(haptic);
    }
}

void AppOrbita::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    constexpr int ringOuter = AmaneSerUI::R_HERO + AmaneSerUI::R_MICRO;
    constexpr int ringInner = AmaneSerUI::R_HERO - AmaneSerUI::R_MICRO;
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, ringOuter, ringInner,
                    0, 360, AmaneSerUI::color(PaletteColor::Structure));

    const float progress = max(0.0f, min(1.0f,
        static_cast<float>(remainingSeconds) / static_cast<float>(totalSeconds)));
    const float endAngle = -90.0f + 360.0f * progress;

    uint16_t progressColor = AmaneSerUI::color(PaletteColor::Accent);
    int outerRadius = ringOuter;
    int innerRadius = ringInner;
    if (orbitaState == 1) {
        const float breath = (sinf(millis() / 300.0f) + 1.0f) / 2.0f;
        progressColor = AmaneSerUI::dim(
            AmaneSerUI::color(PaletteColor::Accent), 110 + breath * 145);
        innerRadius -= breath * AmaneSerUI::STROKE_REGULAR;
    } else if (orbitaState == 2) {
        const float breath = (sinf(millis() / 1000.0f) + 1.0f) / 2.0f;
        progressColor = AmaneSerUI::dim(
            AmaneSerUI::color(PaletteColor::Highlight), 90 + breath * 165);
        innerRadius -= breath * AmaneSerUI::STROKE_STRONG;
    }
    if (progress > 0.0f) {
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, outerRadius,
                        innerRadius, -90, endAngle, progressColor);
    }

    constexpr int trackRadius = AmaneSerUI::R_HERO;
    if (orbitaState == 0) {
        const float rad = endAngle * M_PI / 180.0f;
        const int sunX = AmaneSerUI::CX + cosf(rad) * trackRadius;
        const int sunY = AmaneSerUI::CY + sinf(rad) * trackRadius;
        canvas->fillSmoothCircle(sunX, sunY, AmaneSerUI::R_MICRO,
                                 AmaneSerUI::color(PaletteColor::Highlight));
        canvas->fillSmoothCircle(sunX, sunY, AmaneSerUI::STROKE_REGULAR,
                                 AmaneSerUI::color(PaletteColor::OnSurface));
    } else if (orbitaState == 2) {
        for (int i = 0; i < 4; ++i) {
            const float rad = millis() / 2000.0f + i * M_PI_2;
            canvas->fillSmoothCircle(
                AmaneSerUI::CX + cosf(rad) * trackRadius,
                AmaneSerUI::CY + sinf(rad) * trackRadius,
                AmaneSerUI::STROKE_STRONG + 1,
                AmaneSerUI::color(PaletteColor::Highlight));
        }
    }

    char timeStr[10];
    snprintf(timeStr, sizeof(timeStr), "%02ld:%02ld",
             remainingSeconds / 60, remainingSeconds % 60);
    AmaneSerUI::drawText(canvas, timeStr, AmaneSerUI::CX, AmaneSerUI::CY,
                         TextRole::Numeric,
                         AmaneSerUI::color(PaletteColor::OnSurface));

    char phase[32];
    if (orbitaState == 0) {
        snprintf(phase, sizeof(phase), "%s  %d/4",
                 system->tr("TRABAJO", "FOCUS"), pomodoroCount + 1);
    } else {
        snprintf(phase, sizeof(phase), "%s",
                 orbitaState == 1 ? system->tr("DESCANSO CORTO", "SHORT BREAK")
                                  : system->tr("DESCANSO LARGO", "LONG BREAK"));
    }
    AmaneSerUI::drawTextTracked(canvas, phase, AmaneSerUI::CX,
                                AmaneSerUI::CY + AmaneSerUI::R_CONTROL,
                                TextRole::Label,
                                AmaneSerUI::color(PaletteColor::OnSurfaceDim));

    AmaneSerUI::drawAppFrame(
        canvas, "ORBITA",
        isRunning ? system->tr("TOCA: PAUSAR", "TAP: PAUSE")
                  : system->tr("TOCA: INICIAR", "TAP: START"),
        AmaneSerUI::color(isRunning ? PaletteColor::Highlight
                                    : PaletteColor::Accent));
}

void AppOrbita::onExit() {
    gestures.reset();
}

void AppOrbita::onButtonB() {
    remainingSeconds = totalSeconds;
    isRunning = false;
    lastTickUs = static_cast<uint64_t>(esp_timer_get_time());
    system->playHaptic(DOBLE_PULSO);
}
