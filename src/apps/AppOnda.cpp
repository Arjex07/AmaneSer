#ifdef AMANESER_ENABLE_PC_APPS
#include "apps/AppOnda.h"

using AmaneSerUI::Gesture;
using AmaneSerUI::PaletteColor;
using AmaneSerUI::TextRole;

namespace {
// La banda de volumen ocupa el arco superior, entre los ejes 216 y 324 grados.
constexpr float VOLUME_ARC_START = 216.0f;
constexpr float VOLUME_ARC_END = 324.0f;
// El estado va por debajo del boton (que termina en Y_LOWER), no dentro.
constexpr int STATE_Y = AmaneSerUI::Y_LOWER + AmaneSerUI::R_TOUCH;
// La cifra de volumen acompana a su banda, arriba. Abajo competia con el
// estado y con la pista curva: tres textos por el mismo borde.
constexpr int VOLUME_Y = AmaneSerUI::Y_TOP;
}  // namespace

AppOnda::AppOnda(SystemCore* sys)
    : system(sys), isPlaying(false), volume(70), feedback(Feedback::NONE),
      feedbackUntil(0) {}

void AppOnda::onEnter() { gestures.reset(); }

bool AppOnda::canControlPc() {
    if (system->isPcConnected()) return true;
    showFeedback(Feedback::PC_REQUIRED);
    system->playHaptic(DOBLE_PULSO);
    return false;
}

void AppOnda::showFeedback(Feedback value) {
    feedback = value;
    feedbackUntil = millis() + 1200;
}

const char* AppOnda::feedbackText() const {
    switch (feedback) {
        case Feedback::PLAY: return "REPRODUCIENDO";
        case Feedback::PAUSE: return "EN PAUSA";
        case Feedback::NEXT: return "PISTA SIGUIENTE";
        case Feedback::PREVIOUS: return "PISTA ANTERIOR";
        case Feedback::VOLUME_UP: return "VOLUMEN +";
        case Feedback::VOLUME_DOWN: return "VOLUMEN -";
        case Feedback::PC_REQUIRED: return "CONECTA EL PC";
        default: return "";
    }
}

void AppOnda::update() {
    const Gesture gesture = gestures.update();

    switch (gesture.kind) {
        case Gesture::Kind::TAP:
            if (!canControlPc()) break;
            isPlaying = !isPlaying;
            system->sendUdpCommand("PLAY_PAUSE");
            system->playHaptic(CONFIRMACION);
            showFeedback(isPlaying ? Feedback::PLAY : Feedback::PAUSE);
            break;
        case Gesture::Kind::SWIPE_RIGHT:
            if (!canControlPc()) break;
            system->sendUdpCommand("NEXT_TRACK");
            showFeedback(Feedback::NEXT);
            system->playHaptic(TICK_SUAVE);
            break;
        case Gesture::Kind::SWIPE_LEFT:
            if (!canControlPc()) break;
            system->sendUdpCommand("PREV_TRACK");
            showFeedback(Feedback::PREVIOUS);
            system->playHaptic(TICK_SUAVE);
            break;
        case Gesture::Kind::SWIPE_UP:
            if (!canControlPc()) break;
            volume = min(100, volume + 10);
            system->sendUdpCommand("VOLUME_UP");
            showFeedback(Feedback::VOLUME_UP);
            system->playHaptic(TICK_SUAVE);
            break;
        case Gesture::Kind::SWIPE_DOWN:
            if (!canControlPc()) break;
            volume = max(0, volume - 10);
            system->sendUdpCommand("VOLUME_DOWN");
            showFeedback(Feedback::VOLUME_DOWN);
            system->playHaptic(TICK_SUAVE);
            break;
        default:
            break;
    }

    if (feedback != Feedback::NONE &&
        static_cast<int32_t>(millis() - feedbackUntil) >= 0) {
        feedback = Feedback::NONE;
    }
}

void AppOnda::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Ripple);

    const bool linked = system->isPcConnected();
    const uint16_t success = AmaneSerUI::color(PaletteColor::Success);
    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
    const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);

    // Banda de volumen en el anillo perimetral, por fuera del anillo de chrome.
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_BAND_OUTER,
                    AmaneSerUI::R_BAND_INNER, VOLUME_ARC_START,
                    VOLUME_ARC_END,
                    AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Structure),
                                    150));
    if (volume > 0) {
        const float volumeEnd =
            VOLUME_ARC_START +
            (VOLUME_ARC_END - VOLUME_ARC_START) * volume / 100.0f;
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                        AmaneSerUI::R_BAND_OUTER, AmaneSerUI::R_BAND_INNER,
                        VOLUME_ARC_START, volumeEnd, accent);
    }

    // Boton principal: una sola accion primaria por pantalla. Sin PC el boton
    // se ve deshabilitado, no alarmante: el rojo queda para el estado y la
    // pista, que son quienes explican por que no se puede pulsar.
    const uint16_t buttonTint =
        linked ? success : AmaneSerUI::color(PaletteColor::OnSurfaceDim);
    AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                               AmaneSerUI::R_ACTION, AmaneSerUI::STROKE_STRONG,
                               buttonTint, AmaneSerUI::dim(buttonTint, 38));

    const uint16_t glyphTint = linked ? highlight : buttonTint;
    if (isPlaying) {
        const int barW = AmaneSerUI::R_TOUCH;
        const int gap = AmaneSerUI::R_MICRO;
        canvas->fillRoundRect(AmaneSerUI::CX - gap - barW,
                              AmaneSerUI::CY - AmaneSerUI::R_DETAIL, barW,
                              AmaneSerUI::R_DETAIL * 2, AmaneSerUI::R_MICRO,
                              glyphTint);
        canvas->fillRoundRect(AmaneSerUI::CX + gap,
                              AmaneSerUI::CY - AmaneSerUI::R_DETAIL, barW,
                              AmaneSerUI::R_DETAIL * 2, AmaneSerUI::R_MICRO,
                              glyphTint);
    } else {
        canvas->fillTriangle(AmaneSerUI::CX - AmaneSerUI::R_DETAIL,
                             AmaneSerUI::CY - AmaneSerUI::R_CONTROL,
                             AmaneSerUI::CX + AmaneSerUI::R_CONTROL,
                             AmaneSerUI::CY,
                             AmaneSerUI::CX - AmaneSerUI::R_DETAIL,
                             AmaneSerUI::CY + AmaneSerUI::R_CONTROL,
                             glyphTint);
    }

    // Controles laterales explicitos: refuerzan el gesto horizontal.
    canvas->fillTriangle(AmaneSerUI::EDGE_LEFT, AmaneSerUI::CY,
                         AmaneSerUI::EDGE_LEFT + AmaneSerUI::R_TOUCH,
                         AmaneSerUI::CY - AmaneSerUI::R_MICRO,
                         AmaneSerUI::EDGE_LEFT + AmaneSerUI::R_TOUCH,
                         AmaneSerUI::CY + AmaneSerUI::R_MICRO,
                         AmaneSerUI::dim(accent, 150));
    canvas->fillTriangle(AmaneSerUI::EDGE_RIGHT, AmaneSerUI::CY,
                         AmaneSerUI::EDGE_RIGHT - AmaneSerUI::R_TOUCH,
                         AmaneSerUI::CY - AmaneSerUI::R_MICRO,
                         AmaneSerUI::EDGE_RIGHT - AmaneSerUI::R_TOUCH,
                         AmaneSerUI::CY + AmaneSerUI::R_MICRO,
                         AmaneSerUI::dim(accent, 150));

    const bool feedbackVisible =
        feedback != Feedback::NONE &&
        static_cast<int32_t>(feedbackUntil - millis()) > 0;
    const char* stateText =
        feedbackVisible ? feedbackText()
                        : (!linked ? "SIN PC"
                                   : (isPlaying ? "REPRODUCIENDO"
                                                : "EN PAUSA"));
    const uint16_t stateColor =
        !linked || feedback == Feedback::PC_REQUIRED
            ? danger
            : (feedbackVisible ? highlight
                               : AmaneSerUI::color(PaletteColor::OnSurface));
    AmaneSerUI::drawTextTracked(canvas, stateText, AmaneSerUI::CX, STATE_Y,
                                TextRole::Title, stateColor);

    char volumeText[8];
    snprintf(volumeText, sizeof(volumeText), "%d%%", volume);
    AmaneSerUI::drawTextTracked(canvas, volumeText, AmaneSerUI::CX, VOLUME_Y,
                                TextRole::Label, accent);

    AmaneSerUI::drawAppFrame(canvas, "ONDA",
                             linked ? "TOCA: PLAY"
                                    : "CONECTA EL PC EN SISTEMA",
                             linked ? success : danger);
}

void AppOnda::onExit() { gestures.reset(); }

void AppOnda::onButtonB() {
    if (!canControlPc()) return;
    system->sendUdpCommand("NEXT_TRACK");
    showFeedback(Feedback::NEXT);
    system->playHaptic(TICK_SUAVE);
}
#endif // AMANESER_ENABLE_PC_APPS
