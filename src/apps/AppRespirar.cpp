#include "apps/AppRespirar.h"

#include <Preferences.h>
#include <math.h>

namespace {
struct BreathPreset {
    uint16_t inhale;
    uint16_t hold;
    uint16_t exhale;
    const char* family;
};
constexpr BreathPreset BREATH_PRESETS[] = {
    {1,  4,  2, "Calma"},       //  7 s
    {2,  8,  4, "Calma"},       // 14 s
    {3, 12,  6, "Calma"},       // 21 s
    {4, 16,  8, "Calma"},       // 28 s
    {5, 20, 10, "Calma"},       // 35 s
    {1,  1,  1, "Equilibrio"},  //  3 s
    {2,  2,  2, "Equilibrio"},  //  6 s
    {4,  4,  4, "Equilibrio"},  // 12 s
};
constexpr uint8_t BREATH_PRESET_COUNT =
    sizeof(BREATH_PRESETS) / sizeof(BREATH_PRESETS[0]);

constexpr int BREATH_MIN_RADIUS = AmaneSerUI::R_ACTION;      //  89
constexpr int BREATH_MAX_RADIUS = AmaneSerUI::R_HERO;        // 144
constexpr int BREATH_MIN_STROKE = AmaneSerUI::STROKE_HEAVY;  //   8
constexpr int BREATH_MAX_STROKE = AmaneSerUI::R_TOUCH;       //  21
static_assert(BREATH_MAX_RADIUS + BREATH_MAX_STROKE / 2 < AmaneSerUI::R_SAFE,
              "el anillo no puede invadir la curvatura del cristal");

// Ciclo completo: 1 respiracion de cada uno de los 8 tipos (5 Calma + 3 Equilibrio)
constexpr uint8_t SESSION_CYCLES = BREATH_PRESET_COUNT;
constexpr uint32_t CLOSING_MS = 1000;
constexpr uint32_t CARD_MS = 2200;
constexpr uint32_t LEVEL_MS = 2000;

float smoothstep(float t) {
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}
}  // namespace

AppRespirar::AppRespirar(SystemCore* sys)
    : system(sys), breathPhase(BreathPhase::INHALE), breathPhaseStartedAt(0),
      breathPreset(0), breathEnteredAt(0), breathCycles(0),
      breathLevelUntil(0), breathClosing(false), breathClosingAt(0),
      sessionDone(false) {
    loadSettings();
}

void AppRespirar::loadSettings() {
    Preferences prefs;
    if (prefs.begin("respirar", true)) {
        breathPreset = prefs.getUChar("preset", 0);
        prefs.end();
    }
    if (breathPreset >= BREATH_PRESET_COUNT) breathPreset = 0;
}

void AppRespirar::saveSettings() {
    Preferences prefs;
    if (prefs.begin("respirar", false)) {
        prefs.putUChar("preset", breathPreset);
        prefs.end();
    }
}

void AppRespirar::restartSession() {
    breathPhase = BreathPhase::INHALE;
    breathPreset = 0; // Inicia siempre en el primer tipo (Calma 1.4.2) para recorrer los 8
    breathEnteredAt = millis();
    breathPhaseStartedAt = breathEnteredAt;
    breathCycles = 0;
    breathLevelUntil = breathEnteredAt + CARD_MS + LEVEL_MS;
    breathClosing = false;
    sessionDone = false;
}

void AppRespirar::onEnter() {
    gestures.reset();
    restartSession();
}

void AppRespirar::nextPreset() {
    // Saltar manualmente al siguiente tipo dentro del ciclo completo
    breathPreset = (breathPreset + 1) % BREATH_PRESET_COUNT;
    breathCycles = breathPreset;
    saveSettings();
    system->playHaptic(TICK_SUAVE);
    breathLevelUntil = millis() + LEVEL_MS;
    breathPhase = BreathPhase::INHALE;
    breathPhaseStartedAt = millis();
    sessionDone = false;
    breathClosing = false;
}

void AppRespirar::update() {
    const AmaneSerUI::Gesture gesture = gestures.update();

    if (sessionDone) {
        if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
            restartSession();
            system->playHaptic(CONFIRMACION);
        }
        return;
    }

    if (breathClosing) {
        if (millis() - breathClosingAt >= CLOSING_MS) {
            breathClosing = false;
            sessionDone = true;
        }
        return;
    }

    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP &&
        gesture.x > AmaneSerUI::CX) {
        nextPreset();
        return;
    }

    if (millis() - breathEnteredAt < CARD_MS) {
        breathPhaseStartedAt = millis();
        return;
    }

    const BreathPreset& preset = BREATH_PRESETS[breathPreset];
    uint32_t duration = preset.inhale;
    if (breathPhase == BreathPhase::HOLD) duration = preset.hold;
    else if (breathPhase == BreathPhase::EXHALE) duration = preset.exhale;

    if (millis() - breathPhaseStartedAt >= duration * 1000UL) {
        breathPhaseStartedAt += duration * 1000UL;
        if (breathPhase == BreathPhase::EXHALE && breathCycles < 255) {
            ++breathCycles;
            if (breathCycles >= SESSION_CYCLES) {
                breathClosing = true;
                breathClosingAt = millis();
                system->playHaptic(CUENCO);
                return;
            }
            // Avanza automaticamente al siguiente tipo de respiracion (1 de cada tipo)
            breathPreset = breathCycles % BREATH_PRESET_COUNT;
            breathLevelUntil = millis() + LEVEL_MS;
            if (breathPreset == 5) {
                // Transicion de familia Calma -> Equilibrio
                system->playHapticPulses(2);
            } else {
                system->playHaptic(TICK_SUAVE);
            }
            breathPhase = BreathPhase::INHALE;
            return;
        }
        breathPhase = breathPhase == BreathPhase::INHALE  ? BreathPhase::HOLD
                      : breathPhase == BreathPhase::HOLD  ? BreathPhase::EXHALE
                                                          : BreathPhase::INHALE;
        system->playHaptic(TICK_SUAVE);
    }
}

void AppRespirar::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    if (breathClosing) return;

    if (sessionDone) {
        const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
        AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                   AmaneSerUI::R_ACTION,
                                   AmaneSerUI::STROKE_STRONG, accent,
                                   AmaneSerUI::dim(accent, 28));
        AmaneSerUI::drawText(canvas, system->tr("CALMA", "CALM"), AmaneSerUI::CX, AmaneSerUI::CY,
                             TextRole::Title,
                             AmaneSerUI::color(PaletteColor::OnSurface));
        AmaneSerUI::drawAppFrame(canvas, "RESPIRAR",
                                 system->tr("TOCA: REPETIR", "TAP: REPEAT"), accent);
        return;
    }

    auto familyName = [&](const BreathPreset& p) -> const char* {
        if (!system->isEnglish()) return p.family;
        return p.family[0] == 'C' ? "Calm" : "Balance";
    };

    if (millis() - breathEnteredAt < CARD_MS) {
        const BreathPreset& preset = BREATH_PRESETS[breathPreset];
        AmaneSerUI::drawText(canvas, "Respirar", AmaneSerUI::CX,
                             AmaneSerUI::Y_TOP + AmaneSerUI::R_TOUCH,
                             TextRole::Numeric,
                             AmaneSerUI::color(PaletteColor::Accent));
        AmaneSerUI::drawText(canvas,
                             system->tr("Sigue el anillo", "Follow the ring"),
                             AmaneSerUI::CX, AmaneSerUI::CY, TextRole::Title,
                             AmaneSerUI::color(PaletteColor::OnSurface));
        char info[28];
        snprintf(info, sizeof(info), "%s  (%u)",
                 system->tr("Ciclo completo", "Full cycle"),
                 static_cast<unsigned>(SESSION_CYCLES));
        AmaneSerUI::drawText(canvas, info, AmaneSerUI::CX,
                             AmaneSerUI::Y_LOWER, TextRole::Label,
                             AmaneSerUI::color(PaletteColor::Highlight));
        AmaneSerUI::drawText(canvas,
                             system->tr("Derecha o B: saltar", "Right or B: skip"),
                             AmaneSerUI::CX,
                             AmaneSerUI::Y_LOWER + AmaneSerUI::R_DETAIL,
                             TextRole::Label,
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
        return;
    }

    const BreathPreset& preset = BREATH_PRESETS[breathPreset];
    uint32_t duration = preset.inhale;
    if (breathPhase == BreathPhase::HOLD) duration = preset.hold;
    else if (breathPhase == BreathPhase::EXHALE) duration = preset.exhale;

    const float progress =
        duration == 0 ? 1.0f
                      : (millis() - breathPhaseStartedAt) / (duration * 1000.0f);
    const float eased = smoothstep(progress);

    const uint16_t celeste = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t dorado = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t rescoldo = AmaneSerUI::color(PaletteColor::Ember);

    float openness = 1.0f;
    uint16_t tint = dorado;
    switch (breathPhase) {
        case BreathPhase::INHALE:
            openness = eased;
            tint = AmaneSerUI::blend(AmaneSerUI::dim(celeste, 90), celeste, eased);
            break;
        case BreathPhase::HOLD:
            openness = 1.0f;
            tint = AmaneSerUI::blend(celeste, dorado, eased);
            break;
        case BreathPhase::EXHALE:
            openness = 1.0f - eased;
            tint = AmaneSerUI::blend(dorado, rescoldo, eased);
            break;
    }

    uint8_t trail = static_cast<uint8_t>(
        255 - (105 * breathCycles) / SESSION_CYCLES);
    if (breathCycles == SESSION_CYCLES - 1 &&
        breathPhase == BreathPhase::EXHALE) {
        trail = static_cast<uint8_t>(trail * (1.0f - eased));
    }
    tint = AmaneSerUI::dim(tint, trail);

    const int radius = BREATH_MIN_RADIUS +
                       static_cast<int>((BREATH_MAX_RADIUS - BREATH_MIN_RADIUS) *
                                        openness);
    const int thickness =
        BREATH_MIN_STROKE +
        static_cast<int>((BREATH_MAX_STROKE - BREATH_MIN_STROKE) * openness);

    const uint32_t cycleSeconds = preset.inhale + preset.hold + preset.exhale;
    uint32_t elapsedInCycle = 0;
    if (breathPhase == BreathPhase::HOLD) elapsedInCycle = preset.inhale;
    else if (breathPhase == BreathPhase::EXHALE)
        elapsedInCycle = preset.inhale + preset.hold;
    const float within =
        cycleSeconds == 0
            ? 0.0f
            : (elapsedInCycle + duration * min(progress, 1.0f)) / cycleSeconds;
    const float session =
        min(1.0f, (breathCycles + within) / static_cast<float>(SESSION_CYCLES));
    if (session > 0.0f && trail > 0) {
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                        AmaneSerUI::R_BAND_GAUGE, AmaneSerUI::R_BAND_INNER,
                        -90.0f, -90.0f + 360.0f * session,
                        AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Accent),
                                        90 * trail / 255));
    }

    canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                             radius - thickness / 2,
                             AmaneSerUI::dim(tint, 28));
    AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY, radius,
                               thickness, tint, AmaneSerUI::dim(tint, 28));

    const char* verb = breathPhase == BreathPhase::INHALE ? system->tr("INHALA", "INHALE")
                       : breathPhase == BreathPhase::HOLD ? system->tr("RETEN", "HOLD")
                                                          : system->tr("EXHALA", "EXHALE");
    AmaneSerUI::drawText(canvas, verb, AmaneSerUI::CX,
                         AmaneSerUI::CY - AmaneSerUI::R_MICRO, TextRole::Title,
                         tint);

    if (static_cast<int32_t>(breathLevelUntil - millis()) > 0) {
        AmaneSerUI::drawText(canvas, familyName(preset), AmaneSerUI::CX,
                             AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             TextRole::Label,
                             AmaneSerUI::color(PaletteColor::Highlight));
        char rhythm[20];
        snprintf(rhythm, sizeof(rhythm), "%u . %u . %u",
                 static_cast<unsigned>(preset.inhale),
                 static_cast<unsigned>(preset.hold),
                 static_cast<unsigned>(preset.exhale));
        AmaneSerUI::drawText(canvas, rhythm, AmaneSerUI::CX,
                             AmaneSerUI::CY + AmaneSerUI::R_CONTROL,
                             TextRole::Caption,
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
    }
}

void AppRespirar::onExit() {
    gestures.reset();
    breathClosing = false;
    sessionDone = false;
}

void AppRespirar::onButtonB() {
    nextPreset();
}
