#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppOnda (5): Mando para Spotify/Medios mediante el proxy Wi-Fi del PC.
 */
class AppOnda : public AppBase {
private:
    enum class Feedback : uint8_t {
        NONE,
        PLAY,
        PAUSE,
        NEXT,
        PREVIOUS,
        VOLUME_UP,
        VOLUME_DOWN,
        PC_REQUIRED
    };

    SystemCore* system;

    AmaneSerUI::GestureTracker gestures;
    bool isPlaying;
    int volume;
    Feedback feedback;
    uint32_t feedbackUntil;

    bool canControlPc();
    void showFeedback(Feedback value);
    const char* feedbackText() const;

public:
    AppOnda(SystemCore* sys);
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    // Solo mientras la pildora de confirmacion esta en pantalla.
    bool isAnimating() const override { return feedback != Feedback::NONE; }
    // Mando de reproduccion: se usa a ciegas, con el reloj en la muneca y la
    // pantalla apagada. El enlace con el PC no puede caerse por eso.
    bool needsNetwork() const override { return true; }

    void onButtonB() override;
};
