#pragma once
#include "AppBase.h"
#include "SystemCore.h"

/*
 * AppAlba (1): Reloj y Alarma Sensorial.
 * Incluye configurador táctil de alarma (Horas y Minutos) y control IMU.
 */
class AppAlba : public AppBase {
private:
    SystemCore* system;
    bool isAlarmRinging;
    // Instante en que empezo a sonar y en que el gesto de apagado empezo a
    // cumplirse. Sin estos dos, la alarma se apagaba sola: los gestos se
    // evaluaban en la misma llamada que la encendia.
    uint32_t ringingSince;
    uint32_t gestureHeldSince;
    // Ultimo minuto del dia evaluado, para detectar el CRUCE de la hora de la
    // alarma en vez de exigir que coincida el minuto exacto. -1 mientras no se
    // ha evaluado ninguno.
    int16_t lastCheckedMinute;
    int16_t lastTriggerDay;
    bool snoozeActive;
    bool alarmEnabled;
    int alarmHour;
    int alarmMinute;
    bool configMode;
    int displayMode; // 0 = Digital, 1 = Sundial
    time_t snoozeUntil;
    time_t lastAlarmTrigger;
    int8_t lastBirdHour;
    uint32_t birdStartAt;
    bool birdChimeDone;
    AmaneSerUI::GestureTracker gestures;

    void loadSettings();
    void saveSettings();
    void drawDawnLight(M5Canvas* canvas);
    void drawFalcon(M5Canvas* canvas);
    void drawDigital(M5Canvas* canvas, const struct tm* now, bool validTime);
    void drawSundial(M5Canvas* canvas, const struct tm* now, bool validTime);

public:
    AppAlba(SystemCore* sys);
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    // El parpadeo de la alarma o el vuelo del halcon (3.6 s al pasar la hora).
    bool isAnimating() const override { return isAlarmRinging || birdStartAt != 0; }
    void onButtonB() override;
    void backgroundUpdate() override;

private:
    void startRinging();
    void stopRinging(bool allowSnooze = false);
    void adjustAlarm(int x, int y, bool repeating);

public:
};
