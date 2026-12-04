#pragma once
#include "AppBase.h"
#include "SystemCore.h" // Necesario para acceder a los colores y Haptics

class AppNadir : public AppBase {
private:
    SystemCore* system; // Referencia al motor central
    int bX, bY;         // Coordenadas de la burbuja
    bool wasLevel;
    bool imuAvailable;
    bool dataValid;
    bool firstSample;
    AmaneSerUI::GestureTracker gestures;
    float tarePitch;
    float tareRoll;
    float filteredPitch;
    float filteredRoll;
    float relativePitch;
    float relativeRoll;
    uint32_t lastValidSampleAt;
    uint32_t calibratedUntil;

    void calibrate();

public:
    AppNadir(SystemCore* sys);
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    // La burbuja sigue al IMU de forma continua.
    bool isAnimating() const override { return true; }
    // Animan siempre porque espejan el acelerometro, pero no guardan nada que
    // perder al apagarse: son la cara opuesta de Orbita. Heredar keepsAwake()
    // de isAnimating() dejaba la pantalla encendida indefinidamente con solo
    // olvidarse el reloj aqui, que es lo que se comia una carga entera.
    bool keepsAwake() const override { return false; }
    void onButtonB() override;
};
