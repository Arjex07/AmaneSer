#include "apps/AppMeditar.h"

#include <Preferences.h>
#include <math.h>

namespace {
constexpr uint16_t MEDITATE_MINUTES[] = {5, 20, 40};
constexpr const char* MEDITATE_NAMES[] = {"Empezar", "Establecer", "Crecer"};
constexpr uint8_t MEDITATE_COUNT = 3;

constexpr int ANCHOR_ORIGIN_Y = AmaneSerUI::CY - AmaneSerUI::R_SCREEN;  // 0
constexpr int ANCHOR_RADIUS[] = {
    AmaneSerUI::R_HERO,                            // 144
    AmaneSerUI::R_SCREEN,                          // 233
    AmaneSerUI::R_SCREEN + AmaneSerUI::R_HERO,     // 377
};
static_assert(AmaneSerUI::R_SCREEN * 1000 >= AmaneSerUI::R_HERO * 1595 &&
                  AmaneSerUI::R_SCREEN * 1000 <= AmaneSerUI::R_HERO * 1640,
              "233/144 debe ser phi");

constexpr int ANCHOR_LABEL_Y[] = {AmaneSerUI::R_ACTION + AmaneSerUI::R_TOUCH,
                                  AmaneSerUI::Y_PHI_MINOR,
                                  AmaneSerUI::Y_PHI_MAJOR};
constexpr uint8_t ANCHOR_DIM[] = {70, 120, 180};

constexpr int ECLIPSE_LIGHT = AmaneSerUI::R_ACTION;   //  89
constexpr int ECLIPSE_SHADOW = AmaneSerUI::R_ACTION;  //  89
constexpr int ECLIPSE_TRAVEL = AmaneSerUI::R_CROWN;   // 178
static_assert(ECLIPSE_TRAVEL == ECLIPSE_LIGHT + ECLIPSE_SHADOW,
              "la sombra tiene que soltar la luz justo al terminar");

constexpr uint32_t CARD_MS = 1500;
constexpr uint32_t COUNTDOWN_STEPS = 3;
constexpr uint32_t COUNTDOWN_MS = COUNTDOWN_STEPS * 1000;
constexpr uint32_t UNFOLD_MS = 520;

float smoothstep(float t) {
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}
}  // namespace

AppMeditar::AppMeditar(SystemCore* sys)
    : system(sys), mode(Mode::SELECTOR), anchor(0), startedAt(0),
      durationMs(0), selectorAt(0), tickStep(255) {
    loadSettings();
}

void AppMeditar::loadSettings() {
    Preferences prefs;
    if (prefs.begin("meditar", true)) {
        anchor = prefs.getUChar("anchor", 0);
        prefs.end();
    }
    if (anchor >= MEDITATE_COUNT) anchor = 0;
}

void AppMeditar::saveSettings() {
    Preferences prefs;
    if (prefs.begin("meditar", false)) {
        prefs.putUChar("anchor", anchor);
        prefs.end();
    }
}

void AppMeditar::onEnter() {
    gestures.reset();
    mode = Mode::SELECTOR;
    selectorAt = millis();
}

void AppMeditar::startSession() {
    durationMs = static_cast<uint32_t>(MEDITATE_MINUTES[anchor]) * 60000UL;
    startedAt = millis();
    tickStep = 255;
    mode = Mode::SESSION;
    system->playHaptic(CONFIRMACION);
}

bool AppMeditar::isAnimating() const {
    if (mode == Mode::SELECTOR) {
        return millis() - selectorAt < UNFOLD_MS;
    }
    // Durante la apertura, tarjeta y cuenta atras se anima fluido; una vez en
    // el eclipse, devuelve false para que SystemCore baje la CPU a 80 MHz y el
    // refresco a reposo, ahorrando ~70 % de bateria en sesiones de 20-40 min.
    return millis() - startedAt < UNFOLD_MS + CARD_MS + COUNTDOWN_MS;
}

void AppMeditar::update() {
    const AmaneSerUI::Gesture gesture = gestures.update();

    if (mode == Mode::SELECTOR) {
        if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
            const int dx = gesture.x - AmaneSerUI::CX;
            const int dy = gesture.y - ANCHOR_ORIGIN_Y;
            const int distance = static_cast<int>(sqrtf(dx * dx + dy * dy));
            uint8_t chosen = MEDITATE_COUNT - 1;
            for (uint8_t i = 0; i < MEDITATE_COUNT; ++i) {
                if (distance <= ANCHOR_RADIUS[i]) {
                    chosen = i;
                    break;
                }
            }
            if (chosen != anchor) {
                anchor = chosen;
                saveSettings();
                system->playHaptic(TICK_SUAVE);
            }
        }
        return;
    }

    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP ||
        gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_UP) {
        mode = Mode::SELECTOR;
        selectorAt = millis();
        system->playHaptic(TICK_SUAVE);
        return;
    }

    backgroundUpdate();
}

void AppMeditar::backgroundUpdate() {
    if (mode != Mode::SESSION) return;

    const uint32_t since = millis() - startedAt;
    if (since >= UNFOLD_MS + CARD_MS &&
        since < UNFOLD_MS + CARD_MS + COUNTDOWN_MS) {
        const uint32_t step = (since - UNFOLD_MS - CARD_MS) / 1000;
        if (step != tickStep) {
            tickStep = static_cast<uint8_t>(step);
            system->playHaptic(TICK_SUAVE);
        }
    }

    if (since >= durationMs + UNFOLD_MS + CARD_MS + COUNTDOWN_MS) {
        mode = Mode::SELECTOR;
        selectorAt = millis();
        system->playHaptic(LATIDO);
    }
}

void AppMeditar::drawSelector(M5Canvas* canvas, float unfold) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;
    if (unfold <= 0.0f) return;

    const uint16_t structure = AmaneSerUI::color(PaletteColor::Structure);
    for (int i = MEDITATE_COUNT - 1; i >= 0; --i) {
        const int radius = static_cast<int>(ANCHOR_RADIUS[i] * unfold);
        if (radius <= 0) continue;
        canvas->fillArc(AmaneSerUI::CX, ANCHOR_ORIGIN_Y, radius, 0, 0.0f, 180.0f,
                        AmaneSerUI::dim(structure, ANCHOR_DIM[i]));
    }

    const uint8_t ink = static_cast<uint8_t>(255 * unfold * unfold);
    if (ink < 8) return;

    static const char* const MEDITATE_NAMES_EN[3] = {"Begin", "Settle", "Deepen"};
    for (uint8_t i = 0; i < MEDITATE_COUNT; ++i) {
        char label[28];
        snprintf(label, sizeof(label), "%s %u min",
                 system->isEnglish() ? MEDITATE_NAMES_EN[i] : MEDITATE_NAMES[i],
                 static_cast<unsigned>(MEDITATE_MINUTES[i]));
        const uint16_t tint = AmaneSerUI::color(
            i == anchor ? PaletteColor::Highlight : PaletteColor::OnSurfaceDim);
        AmaneSerUI::drawText(canvas, label, AmaneSerUI::CX, ANCHOR_LABEL_Y[i],
                             TextRole::Label, AmaneSerUI::dim(tint, ink));
    }

    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    constexpr float BUTTON_ANGLE = -M_PI / 4.0f;
    const float pulse = 0.55f + 0.45f * sinf(millis() / 380.0f);
    const uint8_t beat = static_cast<uint8_t>(ink * (0.55f + 0.45f * pulse));

    const int ax = AmaneSerUI::CX +
                   static_cast<int>(AmaneSerUI::R_SAFE * cosf(BUTTON_ANGLE));
    const int ay = AmaneSerUI::CY +
                   static_cast<int>(AmaneSerUI::R_SAFE * sinf(BUTTON_ANGLE));
    const int hx = AmaneSerUI::CX +
                   static_cast<int>((AmaneSerUI::R_SAFE - AmaneSerUI::R_DETAIL) *
                                    cosf(BUTTON_ANGLE));
    const int hy = AmaneSerUI::CY +
                   static_cast<int>((AmaneSerUI::R_SAFE - AmaneSerUI::R_DETAIL) *
                                    sinf(BUTTON_ANGLE));
    const int px = static_cast<int>(AmaneSerUI::R_TOUCH * -sinf(BUTTON_ANGLE));
    const int py = static_cast<int>(AmaneSerUI::R_TOUCH * cosf(BUTTON_ANGLE));
    canvas->fillTriangle(ax, ay, hx - px, hy - py, hx + px, hy + py,
                         AmaneSerUI::dim(highlight, beat));

    AmaneSerUI::drawText(canvas, "Meditar", AmaneSerUI::CX, AmaneSerUI::R_DETAIL,
                         TextRole::Numeric, AmaneSerUI::dim(highlight, ink));
}

void AppMeditar::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    if (mode == Mode::SELECTOR) {
        drawSelector(canvas, smoothstep((millis() - selectorAt) /
                                        static_cast<float>(UNFOLD_MS)));
        return;
    }

    const uint32_t sinceStart = millis() - startedAt;
    if (sinceStart < UNFOLD_MS) {
        drawSelector(canvas, 1.0f - smoothstep(sinceStart /
                                               static_cast<float>(UNFOLD_MS)));
        return;
    }

    if (sinceStart < UNFOLD_MS + CARD_MS) {
        static const char* const MEDITATE_NAMES_EN[3] = {"Begin", "Settle", "Deepen"};
        AmaneSerUI::drawText(canvas,
                             system->isEnglish() ? MEDITATE_NAMES_EN[anchor]
                                                 : MEDITATE_NAMES[anchor],
                             AmaneSerUI::CX, AmaneSerUI::Y_UPPER,
                             TextRole::Title,
                             AmaneSerUI::color(PaletteColor::Highlight));
        char note[24];
        snprintf(note, sizeof(note), "%u %s",
                 static_cast<unsigned>(MEDITATE_MINUTES[anchor]),
                 system->tr("MINUTOS", "MINUTES"));
        AmaneSerUI::drawText(canvas, note, AmaneSerUI::CX, AmaneSerUI::CY,
                             TextRole::Numeric,
                             AmaneSerUI::color(PaletteColor::OnSurface));
        AmaneSerUI::drawText(canvas,
                             system->tr("TOCA PARA TERMINAR", "TAP TO FINISH"),
                             AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                             TextRole::Label,
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
        return;
    }

    if (sinceStart < UNFOLD_MS + CARD_MS + COUNTDOWN_MS) {
        const uint32_t elapsed = sinceStart - UNFOLD_MS - CARD_MS;
        const uint32_t remaining = COUNTDOWN_STEPS - elapsed / 1000;
        const float within = (elapsed % 1000) / 1000.0f;
        char digit[4];
        snprintf(digit, sizeof(digit), "%u", static_cast<unsigned>(remaining));
        constexpr int DIGIT_INK_OFFSET = 16;
        AmaneSerUI::drawText(canvas, digit, AmaneSerUI::CX,
                             AmaneSerUI::CY + DIGIT_INK_OFFSET, TextRole::Hero,
                             AmaneSerUI::color(PaletteColor::Highlight));
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, ECLIPSE_LIGHT,
                        ECLIPSE_LIGHT - AmaneSerUI::STROKE_HEAVY, -90.0f,
                        -90.0f + 360.0f * (1.0f - within),
                        AmaneSerUI::dim(
                            AmaneSerUI::color(PaletteColor::Highlight), 130));
        return;
    }

    const uint32_t eclipseSince =
        sinceStart - (UNFOLD_MS + CARD_MS + COUNTDOWN_MS);
    const float progress =
        durationMs == 0
            ? 1.0f
            : min(1.0f, eclipseSince / static_cast<float>(durationMs));

    canvas->fillSmoothCircle(
        AmaneSerUI::CX, AmaneSerUI::CY, ECLIPSE_LIGHT,
        AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Highlight), 150));

    const int offset = static_cast<int>(ECLIPSE_TRAVEL * progress);
    canvas->fillSmoothCircle(
        AmaneSerUI::CX + offset, AmaneSerUI::CY, ECLIPSE_SHADOW,
        AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Structure), 90));

    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                ECLIPSE_LIGHT, AmaneSerUI::STROKE_FINE,
                                AmaneSerUI::color(PaletteColor::Highlight));
}

void AppMeditar::onExit() {
    gestures.reset();
    mode = Mode::SELECTOR;
}

void AppMeditar::onButtonB() {
    if (mode == Mode::SELECTOR) {
        startSession();
    }
}
