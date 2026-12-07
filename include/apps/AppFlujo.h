#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppFlujo (6): Simulacion Hidrodinamica FLIP (STOPWATCH-FluidBox) + Acuarela.
 * Modo principal: liquido de particulas incompresibles en vasija circular
 * guiado por IMU de 6 ejes (BMI270) y remolinos tactiles, con detector de
 * quietud de 30 s para apagar giroscopio y pantalla si queda sobre la mesa.
 * Boton B alterna con el Modo Acuarela persistente.
 */
class AppFlujo : public AppBase {
private:
    enum class FlujoMode : uint8_t { FLUIDBOX, WATERCOLOR };

    struct FluidData;
    SystemCore* system;
    M5Canvas* paintCanvas;
    FluidData* fluid;
    FlujoMode mode;

    // Estado fisico del modo Acuarela (pinta con el dedo + inclinacion mueve la pintura humeda)
    struct WetDrop {
        float x;
        float y;
        float vx;
        float vy;
        float lastX;
        float lastY;
        float wetness;
        float radius;
        uint16_t color;
    };
    static constexpr int MAX_WET_DROPS = 36;
    WetDrop wetDrops[MAX_WET_DROPS];
    int nextWetDrop;
    bool paintingStroke;
    float lastDropSpawnX;
    float lastDropSpawnY;

    float pincelX;
    float pincelY;
    float velocityX;
    float velocityY;
    float filteredAccelX;
    float filteredAccelY;
    float filteredAccelZ;
    float tiltStrength;
    float lastStampX;
    float lastStampY;

    // Detector de quietud IMU (30 s sin movimiento ni toques -> reposo)
    float prevMotionAx;
    float prevMotionAy;
    float prevMotionAz;
    uint32_t lastMotionAt;
    bool fluidSettled;
    bool prevTouchActive;
    float prevTouchX;
    float prevTouchY;

    int colorActivo; // 0 = Agua Celeste, 1 = Mercurio Oro, 2 = Magma Rescoldo
    bool primerFrame;
    bool penDown;
    bool hasPaint;
    bool imuAvailable;
    bool dataValid;
    bool firstSample;
    uint32_t lastShake;
    uint32_t lastSloshHapticAt;
    uint32_t lastPhysicsAt;
    uint32_t lastValidSampleAt;
    uint32_t lastStampAt;
    AmaneSerUI::GestureTracker gestures;
    uint32_t colorLabelUntil;
    uint32_t modeLabelUntil;

    void ensurePaintCanvas();
    void clearCanvas();
    void stampWatercolorAt(M5Canvas* target, float cxF, float cyF,
                           float baseR, uint16_t color, float alphaScale);
    void spawnWetDrop(float x, float y, float radius, uint16_t color);
    void stepWetPaint(float dt, float gravX, float gravY);
    void selectColor(int color);

    bool ensureFluid();
    void resetFluid();
    void stepFluid(float dt, float gxAcc, float gyAcc, float gyroZ,
                   bool touchDown, float tx, float ty, float tvx, float tvy);
    void drawFluid(M5Canvas* canvas);

public:
    explicit AppFlujo(SystemCore* sys);
    ~AppFlujo() override;

    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    bool isAnimating() const override { return !fluidSettled; }
    bool keepsAwake() const override { return false; }
};
