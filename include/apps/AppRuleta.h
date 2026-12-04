#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppRuleta (7): Ruleta de Decisiones Tactil y Configurable.
 * Permite ajustar de 2 a 12 divisiones (con modo SI/NO en 2), girar mediante
 * impulso angular tactil o Boton B, y sentir cada sector con trinquete haptico.
 */
class AppRuleta : public AppBase {
private:
    SystemCore* system;
    AmaneSerUI::GestureTracker gestures;

    uint8_t divisions;      // 2..12 divisiones persistidas en NVS
    float wheelAngle;       // radianes acumulados
    float angularVelocity;  // rad/s
    bool spinning;
    bool hasResult;
    int winningIndex;
    int lastSectorUnderPointer;
    uint32_t lastStepAt;

    // Seguimiento angular en vivo del dedo para giro tangencial real
    bool draggingWheel;
    float prevFingerAngle;
    uint32_t prevFingerAt;
    float smoothedDragOmega;

    void loadSettings();
    void saveSettings();
    void changeDivisions(int delta);
    void triggerRandomSpin();
    int sectorAtPointer() const;

public:
    explicit AppRuleta(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    bool isAnimating() const override { return spinning || draggingWheel; }
    bool keepsAwake() const override { return spinning; }
};
