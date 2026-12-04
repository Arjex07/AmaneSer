#pragma once

#include "AppBase.h"
#include "SystemCore.h"

class AppSistema : public AppBase {
private:
    enum class ViewMode { OVERVIEW, WIFI_GUIDE, TIME_EDITOR, BATTERY_DETAILS };
    enum class DateTimePage { TIME, DATE };

    SystemCore* system;
    int selectedSetting;
    int alarmMelody;
    ViewMode viewMode;
    AmaneSerUI::GestureTracker gestures;
    DateTimePage dateTimePage;
    uint16_t editYear;
    uint8_t editMonth;
    uint8_t editDay;
    uint8_t editHour;
    uint8_t editMinute;
    uint32_t savedDateTimeAt;

    void selectSetting(int setting);
    void activateSetting();
    void handleTimeTouch(int x, int y);
    void changeDateField(int field, int delta);
    void clampCalendarDay();
    void saveDateTime();
    void drawOverview(M5Canvas* canvas);
    void drawTimeEditor(M5Canvas* canvas);
    void drawGuide(M5Canvas* canvas);
    void drawBatteryDetails(M5Canvas* canvas);

public:
    explicit AppSistema(SystemCore* sys);

    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;
};
