#pragma once
#include "AppBase.h"
#include "SystemCore.h"

enum FugazState {
    FUGAZ_REPOSO,
    FUGAZ_GRABANDO,
    FUGAZ_GUARDANDO,
    FUGAZ_CHECK,
    FUGAZ_SIN_PC,
    FUGAZ_PROXY_ANTIGUO,
    FUGAZ_ERROR_MIC,
    FUGAZ_ERROR_ENVIO
};

class AppFugaz : public AppBase {
private:
    SystemCore* system;
    FugazState state;
    uint32_t stateTimer;
    int16_t* audioSamples;
    size_t sampleCapacity;
    size_t samplesQueued;
    size_t lastAnalyzedSamples;
    float micEnergy;
    bool stoppingMic;
    volatile bool uploadInProgress;
    volatile bool uploadFinished;
    volatile bool uploadSucceeded;
    volatile int uploadHttpCode;

    void toggleRecording();
    bool beginRecording();
    void queueAudioBlocks();
    void stopRecording();
    void finishMicCapture();
    bool beginUpload();
    bool uploadRecording();
    void releaseAudio();
    static void uploadTask(void* context);

public:
    explicit AppFugaz(SystemCore* sys);
    ~AppFugaz() override;
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    // Grabando: el nivel de entrada se mueve de continuo.
    bool isAnimating() const override { return state == FUGAZ_GRABANDO; }
    // Grabar necesita fotogramas; subir no, pero tampoco puede dormirse a
    // medias: dormido no se ejecuta update(), y Fugaz no tiene backgroundUpdate,
    // asi que la subida se quedaria congelada para siempre.
    bool keepsAwake() const override {
        return state == FUGAZ_GRABANDO || state == FUGAZ_GUARDANDO;
    }
    bool needsNetwork() const override { return true; }
    void onButtonB() override;
};
