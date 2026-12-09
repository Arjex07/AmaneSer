#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppMeditar: Espacio contemplativo de primera fila en la corona de Nexo.
 * Tres anclajes (5, 20, 40 min) desplegados desde el canto superior y un
 * eclipse dorado/indigo que recorre R_CROWN a 80 MHz con cierre haptico LATIDO.
 */
class AppMeditar : public AppBase {
private:
    enum class Mode : uint8_t { SELECTOR, SESSION };

    SystemCore* system;
    AmaneSerUI::GestureTracker gestures;
    Mode mode;
    uint8_t anchor; // 0 = Empezar (5m), 1 = Establecer (20m), 2 = Crecer (40m)
    uint32_t startedAt;
    uint32_t durationMs;
    uint32_t selectorAt;
    uint8_t tickStep;

    void loadSettings();
    void saveSettings();
    void startSession();
    void drawSelector(M5Canvas* canvas, float unfold);

public:
    explicit AppMeditar(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void backgroundUpdate() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    bool keepsAwake() const override { return mode == Mode::SESSION; }
    bool isAnimating() const override;
};
