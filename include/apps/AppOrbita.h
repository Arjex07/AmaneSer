#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppOrbita (2): Contador / Pomodoro autonomo (25 / 5 / 20 min).
 */
class AppOrbita : public AppBase {
private:
    SystemCore* system;
    bool isRunning;
    long totalSeconds;
    long remainingSeconds;
    uint64_t lastTickUs;
    uint32_t lastUpdateAt;
    int pomodoroCount;
    int orbitaState; // 0 = Trabajo, 1 = Descanso Corto, 2 = Descanso Largo

    AmaneSerUI::GestureTracker gestures;

public:
    explicit AppOrbita(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void backgroundUpdate() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    bool keepsAwake() const override { return isRunning; }
    uint32_t nextBackgroundWakeSec() const override {
        return (isRunning && remainingSeconds > 0)
                   ? static_cast<uint32_t>(remainingSeconds)
                   : 0u;
    }
    // Durante el bloque de trabajo solo cambia una vez por segundo: devolver
    // false permite a SystemCore correr a 5 fps y 80 MHz. En descanso respira.
    bool isAnimating() const override { return isRunning && orbitaState != 0; }
};
