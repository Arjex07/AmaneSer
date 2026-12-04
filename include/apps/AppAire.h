#pragma once
#include "AppBase.h"
#include "SystemCore.h"
#include <HTTPClient.h>
#include <time.h>

class AppAire : public AppBase {
private:
    enum class AireState : uint8_t {
        DISCOVERING,
        FETCHING,
        LIVE
    };

    enum class DataSource : uint8_t {
        NONE,
        SENSOR,
        WEB,
        DEMO
    };

    SystemCore* system;
    unsigned long discoveryStartedAt;
    unsigned long cachedAtMs;
    time_t cachedRtcEpoch;

    float temp;
    float hum;
    float pm25;
    float pm10;
    int iaq;

    volatile bool dataLoaded;
    volatile bool fetchInProgress;
    volatile bool fetchRequested;
    volatile bool networkBurstActive;
    volatile bool wifiReleasePending;
    volatile AireState state;
    volatile DataSource source;
    AmaneSerUI::GestureTracker gestures;

    static void fetchTask(void* context);
    void runCascadeFetch();
    bool tryFetchKalMonitor();
    bool tryFetchOpenMeteo();
    void populateDemoData();
    bool isCacheFresh() const;
    void markCacheNow();
    void startLiveBurst(bool forceRefresh);

public:
    explicit AppAire(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;

    // Zero-Idle Radio: solicita Wi-Fi unicamente durante la rafaga activa de
    // consulta; al recibir el JSON o pasar a DEMO devuelve false y apaga radio.
    bool needsNetwork() const override { return networkBurstActive; }
    bool isAnimating() const override {
        return state == AireState::DISCOVERING || state == AireState::FETCHING;
    }
};
