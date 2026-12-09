#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppEstela (5): Mando BLE HID + Temporizador de Exposicion (M5WatchClicker).
 * Se empareja como teclado Bluetooth LE estandar sin proxy en el PC, controla
 * diapositivas por gestos o Boton B, e incluye Talk Timer con alertas hapticas
 * progresivas (5 min, 1 min y tiempo extra +MM:SS).
 */
class AppEstela : public AppBase {
private:
    SystemCore* system;
    AmaneSerUI::GestureTracker gestures;

    bool blackScreen;
    bool leftPressed;
    bool rightPressed;
    bool showBleHelp;
    uint32_t enteredAt;
    uint32_t bondsClearedUntil;

    // Talk Timer (inspirado en 3110/M5WatchClicker)
    uint8_t presetIndex;      // indice en TALK_PRESET_MINUTES
    bool timerRunning;
    int32_t remainingSeconds; // puede ser negativo en modo overtime (+MM:SS)
    uint32_t lastTickAt;
    bool warned5Min;
    bool warned1Min;
    bool warnedZero;

    void loadSettings();
    void saveSettings();
    void resetTimerToPreset();
    void cyclePreset();
    void toggleTimer();

    // Subsistema NimBLE HID (encendido solo mientras AppEstela esta abierta)
    bool startBleHid();
    void stopBleHid();
    bool isBleConnected() const;
    void sendSlideKey(uint8_t hidUsage);

public:
    explicit AppEstela(SystemCore* sys);
    ~AppEstela() override;

    void onEnter() override;
    void update() override;
    void backgroundUpdate() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    // Mientras corre una charla, hay enlace BLE activo o el usuario esta
    // emparejando (60 s iniciales / tarjeta de ayuda), mantiene la pantalla viva.
    bool keepsAwake() const override {
        return timerRunning || isBleConnected() || showBleHelp ||
               (millis() - enteredAt < 60000UL);
    }
    bool isAnimating() const override { return leftPressed || rightPressed; }
};
