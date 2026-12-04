#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppRespirar: Guia de respiracion consciente 100 % offline en la corona de Nexo.
 * Ocho niveles en dos familias (Calma 1:4:2 y Equilibrio 1:1:1), confirmacion
 * haptica por pulsos contables y cierre con vibracion CUENCO.
 */
class AppRespirar : public AppBase {
private:
    enum class BreathPhase : uint8_t { INHALE, HOLD, EXHALE };

    SystemCore* system;
    AmaneSerUI::GestureTracker gestures;
    BreathPhase breathPhase;
    uint32_t breathPhaseStartedAt;
    uint8_t breathPreset;
    uint32_t breathEnteredAt;
    uint8_t breathCycles;
    uint32_t breathLevelUntil;
    bool breathClosing;
    uint32_t breathClosingAt;
    bool sessionDone;

    void loadSettings();
    void saveSettings();
    void nextPreset();
    void restartSession();

public:
    explicit AppRespirar(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    bool isAnimating() const override { return !sessionDone; }
    bool keepsAwake() const override { return !sessionDone; }
};
