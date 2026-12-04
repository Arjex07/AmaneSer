#include "apps/AppSistema.h"

namespace {
constexpr int SETTING_COUNT = 8;
constexpr int CARD_W = AmaneSerUI::Y_PHI_MAJOR;
constexpr int CARD_X = (AmaneSerUI::WIDTH - CARD_W) / 2;
constexpr int ACTION_W = AmaneSerUI::Y_PHI_MINOR;
constexpr int ACTION_X = (AmaneSerUI::WIDTH - ACTION_W) / 2;
constexpr int ACTION_H = AmaneSerUI::R_DETAIL + AmaneSerUI::R_MICRO;
constexpr int TIME_TAB_Y = AmaneSerUI::Y_UPPER - AmaneSerUI::R_DETAIL;
constexpr int TIME_TAB_H = AmaneSerUI::R_DETAIL + AmaneSerUI::R_MICRO;
constexpr int TIME_UP_Y = AmaneSerUI::Y_PHI_MINOR;
constexpr int TIME_DOWN_Y = AmaneSerUI::Y_PHI_MAJOR;
constexpr int TIME_SAVE_Y = AmaneSerUI::Y_LOWER + AmaneSerUI::R_TOUCH;

// Fila de puntos. Con siete ajustes, a 55 px de separacion se saldrian del area
// segura (irian de x=68 a x=398 y el limite a esa altura es 77..389), asi que la
// separacion baja a 34. A esa distancia las zonas tactiles de 44 px se solapan,
// y por eso el toque elige el punto MAS CERCANO y no el primero que coincide.
constexpr int DOT_SPACING = AmaneSerUI::R_DETAIL;
constexpr int DOT_Y = AmaneSerUI::Y_TOP;
constexpr int dotX(int index) {
    return AmaneSerUI::CX +
           (2 * index - (SETTING_COUNT - 1)) * DOT_SPACING / 2;
}

uint16_t settingColor(int setting) {
    using AmaneSerUI::PaletteColor;
    const uint16_t colors[SETTING_COUNT] = {
        AmaneSerUI::color(PaletteColor::Accent),       // 0: WI-FI
        AmaneSerUI::color(PaletteColor::Highlight),    // 1: FECHA/HORA
        AmaneSerUI::color(PaletteColor::Highlight),    // 2: BRILLO
        AmaneSerUI::color(PaletteColor::Accent),       // 3: REPOSO
        AmaneSerUI::color(PaletteColor::Accent),       // 4: IDIOMA
        AmaneSerUI::color(PaletteColor::OnSurfaceDim), // 5: MODO NOCHE
        AmaneSerUI::color(PaletteColor::Danger),       // 6: MELODIA
        AmaneSerUI::color(PaletteColor::Success)       // 7: BATERIA
    };
    return colors[setting];
}
}  // namespace

AppSistema::AppSistema(SystemCore* sys)
    : system(sys), selectedSetting(0), alarmMelody(0),
      viewMode(ViewMode::OVERVIEW), dateTimePage(DateTimePage::TIME), editYear(2026), editMonth(1),
      editDay(1), editHour(12), editMinute(0), savedDateTimeAt(0) {}

void AppSistema::onEnter() {
    viewMode = ViewMode::OVERVIEW;
    gestures.reset();
    alarmMelody = system->getAlarmMelody();
}

void AppSistema::selectSetting(int setting) {
    setting = (setting % SETTING_COUNT + SETTING_COUNT) % SETTING_COUNT;
    if (setting == selectedSetting) return;
    selectedSetting = setting;
    system->playHaptic(TICK_SUAVE);
}

void AppSistema::activateSetting() {
    switch (selectedSetting) {
        case 0:
            system->startWifiSetup();
            viewMode = ViewMode::WIFI_GUIDE;
            system->playHaptic(CONFIRMACION);
            break;
        case 1:
            if (!system->getDateTime(editYear, editMonth, editDay,
                                     editHour, editMinute)) {
                editYear = 2026;
                editMonth = 1;
                editDay = 1;
                editHour = 12;
                editMinute = 0;
            }
            dateTimePage = DateTimePage::TIME;
            viewMode = ViewMode::TIME_EDITOR;
            system->playHaptic(CONFIRMACION);
            break;
        case 2: {
            const uint8_t cur = system->getBrightness();
            const uint8_t next = (cur <= AmaneSerUI::BRIGHT_SAVING)
                                     ? AmaneSerUI::BRIGHT_BASE
                                     : (cur <= AmaneSerUI::BRIGHT_BASE
                                            ? AmaneSerUI::BRIGHT_CAPTURE
                                            : AmaneSerUI::BRIGHT_SAVING);
            system->setUserBrightness(next);
            system->playHaptic(CONFIRMACION);
            break;
        }
        case 3: {
            const uint16_t curSec = system->getAutoSleepSeconds();
            const uint16_t nextSec = (curSec <= 15) ? 30 : (curSec <= 30 ? 60 : 15);
            system->setAutoSleepSeconds(nextSec);
            system->playHaptic(CONFIRMACION);
            break;
        }
        case 4:
            system->setEnglish(!system->isEnglish());
            system->playHaptic(CONFIRMACION);
            break;
        case 5:
            system->setMonochrome(!system->isMonochrome());
            system->playHaptic(CONFIRMACION);
            break;
        case 6:
            alarmMelody = (alarmMelody + 1) % 3;
            system->setAlarmMelody(alarmMelody);
            system->playHaptic(CONFIRMACION);
            system->playMelody(alarmMelody + 1);
            break;
        case 7:
            viewMode = ViewMode::BATTERY_DETAILS;
            system->playHaptic(CONFIRMACION);
            break;
    }
}

void AppSistema::handleTimeTouch(int x, int y) {
    if (AmaneSerUI::hitBox(x, y, ACTION_X, TIME_SAVE_Y, ACTION_W, ACTION_H)) {
        saveDateTime();
        return;
    }

    if (AmaneSerUI::hitBox(x, y, AmaneSerUI::COL_LEFT, TIME_TAB_Y,
                           AmaneSerUI::R_ACTION * 2, TIME_TAB_H)) {
        const DateTimePage next = x < AmaneSerUI::CX ? DateTimePage::TIME
                                                     : DateTimePage::DATE;
        if (next != dateTimePage) {
            dateTimePage = next;
            system->playHaptic(TICK_SUAVE);
        }
        return;
    }

    // La fila completa es tactil: no hay que acertar exactamente en el
    // triangulo dibujado.
    const int delta = AmaneSerUI::hitRow(y, TIME_UP_Y - AmaneSerUI::R_DETAIL,
                                         AmaneSerUI::R_DETAIL * 2)
                          ? 1
                          : (AmaneSerUI::hitRow(y,
                                                TIME_DOWN_Y -
                                                    AmaneSerUI::R_DETAIL,
                                                AmaneSerUI::R_DETAIL * 2)
                                 ? -1
                                 : 0);
    if (delta == 0) return;

    // Los limites horizontales son columnas, no constantes del eje vertical.
    if (x < AmaneSerUI::EDGE_LEFT || x > AmaneSerUI::EDGE_RIGHT) return;

    if (dateTimePage == DateTimePage::TIME) {
        if (x < AmaneSerUI::CX) {
            editHour = static_cast<uint8_t>((editHour + delta + 24) % 24);
        } else {
            editMinute = static_cast<uint8_t>((editMinute + delta + 60) % 60);
        }
    } else {
        constexpr int DAY_MONTH_SPLIT =
            (AmaneSerUI::COL_LEFT + AmaneSerUI::CX) / 2;
        constexpr int MONTH_YEAR_SPLIT =
            (AmaneSerUI::CX + AmaneSerUI::COL_RIGHT) / 2;
        const int field = x < DAY_MONTH_SPLIT
                              ? 0
                              : (x < MONTH_YEAR_SPLIT ? 1 : 2);
        changeDateField(field, delta);
    }
    system->playHaptic(TICK_SUAVE);
}

void AppSistema::changeDateField(int field, int delta) {
    if (field == 0) {
        const int days = editMonth == 2
                             ? ((editYear % 400 == 0 ||
                                 (editYear % 4 == 0 && editYear % 100 != 0))
                                    ? 29 : 28)
                             : ((editMonth == 4 || editMonth == 6 ||
                                 editMonth == 9 || editMonth == 11) ? 30 : 31);
        editDay = static_cast<uint8_t>((editDay - 1 + delta + days) % days + 1);
    } else if (field == 1) {
        editMonth = static_cast<uint8_t>((editMonth - 1 + delta + 12) % 12 + 1);
        clampCalendarDay();
    } else {
        editYear = static_cast<uint16_t>(constrain(
            static_cast<int>(editYear) + delta, 2000, 2099));
        clampCalendarDay();
    }
}

void AppSistema::clampCalendarDay() {
    int days = 31;
    if (editMonth == 2) {
        days = (editYear % 400 == 0 ||
                (editYear % 4 == 0 && editYear % 100 != 0)) ? 29 : 28;
    } else if (editMonth == 4 || editMonth == 6 || editMonth == 9 ||
               editMonth == 11) {
        days = 30;
    }
    editDay = static_cast<uint8_t>(min(static_cast<int>(editDay), days));
}

void AppSistema::saveDateTime() {
    if (!system->setDateTime(editYear, editMonth, editDay,
                             editHour, editMinute)) {
        system->playHaptic(DOBLE_PULSO);
        return;
    }
    savedDateTimeAt = millis();
    viewMode = ViewMode::OVERVIEW;
    system->playHaptic(CONFIRMACION);
}

void AppSistema::update() {
    const AmaneSerUI::Gesture gesture = gestures.update();
    if (gesture.kind == AmaneSerUI::Gesture::Kind::NONE) return;

    if (viewMode == ViewMode::OVERVIEW) {
        if (gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_LEFT) {
            selectSetting(selectedSetting + 1);
            return;
        }
        if (gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_RIGHT) {
            selectSetting(selectedSetting - 1);
            return;
        }
        if (gesture.kind != AmaneSerUI::Gesture::Kind::TAP) return;

        // El punto mas cercano, no el primero que coincida: con 34 px de
        // separacion las zonas de 44 px se solapan y el primero ganaba siempre.
        if (AmaneSerUI::hitRow(gesture.y, DOT_Y - AmaneSerUI::R_TOUCH,
                               AmaneSerUI::R_TOUCH * 2)) {
            int nearest = 0;
            int best = abs(gesture.x - dotX(0));
            for (int i = 1; i < SETTING_COUNT; ++i) {
                const int distance = abs(gesture.x - dotX(i));
                if (distance < best) {
                    best = distance;
                    nearest = i;
                }
            }
            selectSetting(nearest);
            return;
        }
        activateSetting();
        return;
    }

    if (viewMode == ViewMode::TIME_EDITOR) {
        // El cambio de pestana por gesto solo nace sobre el selector. Asi un
        // pequeno arrastre al pulsar +/- minutos nunca cambia de pagina.
        const bool horizontal =
            gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_LEFT ||
            gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_RIGHT;
        if (horizontal && gesture.y - gesture.dy <= AmaneSerUI::Y_UPPER) {
            const DateTimePage next =
                gesture.kind == AmaneSerUI::Gesture::Kind::SWIPE_LEFT
                    ? DateTimePage::DATE
                    : DateTimePage::TIME;
            if (next != dateTimePage) {
                dateTimePage = next;
                system->playHaptic(TICK_SUAVE);
            }
            return;
        }
        if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
            handleTimeTouch(gesture.x, gesture.y);
        }
        return;
    }

    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
        viewMode = ViewMode::OVERVIEW;
        system->playHaptic(TICK_SUAVE);
    }
}

void AppSistema::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(AmaneSerUI::PaletteColor::Surface));
    if (viewMode == ViewMode::OVERVIEW) drawOverview(canvas);
    else if (viewMode == ViewMode::TIME_EDITOR) drawTimeEditor(canvas);
    else if (viewMode == ViewMode::BATTERY_DETAILS) drawBatteryDetails(canvas);
    else drawGuide(canvas);
}

void AppSistema::drawOverview(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    const bool en = system->isEnglish();
    const char* namesEs[SETTING_COUNT] = {
        "WI-FI", "FECHA/HORA", "BRILLO", "REPOSO", "IDIOMA", "MODO NOCHE", "MELODIA", "BATERIA"
    };
    const char* namesEn[SETTING_COUNT] = {
        "WI-FI", "DATE/TIME", "BRIGHTNESS", "AUTO SLEEP", "LANGUAGE", "NIGHT MODE", "MELODY", "BATTERY"
    };
    const char* melodies[] = {"AVES", "DESPIERTA", "ANIMA"};
    const uint16_t accent = settingColor(selectedSetting);

    for (int i = 0; i < SETTING_COUNT; ++i) {
        AmaneSerUI::drawStatusDot(canvas, dotX(i), DOT_Y, i == selectedSetting,
                                  accent);
    }

    AmaneSerUI::drawTextTracked(canvas, en ? namesEn[selectedSetting] : namesEs[selectedSetting],
                                AmaneSerUI::CX, AmaneSerUI::Y_UPPER,
                                TextRole::Title, accent);

    constexpr int CARD_H = 124;
    constexpr int CARD_Y = 171;
    AmaneSerUI::drawCard(canvas, CARD_Y, CARD_H, accent);

    String status;
    String detail;
    String action;
    bool positive = false;

    if (selectedSetting == 0) {
        switch (system->getWifiState()) {
            case WifiSetupState::OFF: status = system->tr("APAGADO", "OFF"); break;
            case WifiSetupState::CONNECTING: status = system->tr("BUSCANDO", "SCANNING"); break;
            case WifiSetupState::CONNECTED: status = system->tr("CONECTADO", "CONNECTED"); positive = true; break;
            case WifiSetupState::PORTAL: status = system->tr("CONFIGURAR", "SETUP"); break;
            case WifiSetupState::FAILED: status = system->tr("SIN RED", "NO NETWORK"); break;
        }
        detail = system->isWifiConnected()
                     ? system->getWifiName()
                     : String(system->tr("TOCA PARA AJUSTAR", "TAP TO CONFIGURE"));
        action = system->isWifiConnected()
                     ? system->tr("CAMBIAR RED", "CHANGE WI-FI")
                     : system->tr("CONFIGURAR", "CONFIGURE");
    } else if (selectedSetting == 1) {
        uint16_t year = 0;
        uint8_t month = 0, day = 0, hour = 0, minute = 0;
        char value[8] = "--:--";
        char date[32];
        snprintf(date, sizeof(date), "%s", system->tr("NO CONFIGURADA", "NOT SET"));
        if (system->getDateTime(year, month, day, hour, minute)) {
            snprintf(value, sizeof(value), "%02u:%02u", hour, minute);
            snprintf(date, sizeof(date), "%02u/%02u/%04u", day, month, year);
        }
        if (system->didRtcLosePower()) {
            snprintf(date, sizeof(date), "%s", system->tr("RTC SIN BATERIA", "RTC LOW POWER"));
        }
        status = value;
        detail = (millis() - savedDateTimeAt < 2200 && savedDateTimeAt != 0)
                     ? String(system->tr("GUARDADO", "SAVED"))
                     : String(date);
        action = system->tr("CONFIGURAR", "SET TIME");
        positive = !system->didRtcLosePower();
    } else if (selectedSetting == 2) {
        const uint8_t cur = system->getBrightness();
        status = (cur <= AmaneSerUI::BRIGHT_SAVING) ? system->tr("SUAVE", "SOFT")
                 : (cur <= AmaneSerUI::BRIGHT_BASE ? "NORMAL" : system->tr("ALTO", "HIGH"));
        detail = system->tr("ESCALA AUREA AMOLED", "GOLDEN AMOLED SCALE");
        action = system->tr("CAMBIAR", "CYCLE");
        positive = true;
    } else if (selectedSetting == 3) {
        char secBuf[16];
        snprintf(secBuf, sizeof(secBuf), "%u %s",
                 static_cast<unsigned>(system->getAutoSleepSeconds()),
                 system->tr("SEG", "SEC"));
        status = secBuf;
        detail = system->tr("APAGADO AUTOMATICO", "SCREEN TIMEOUT");
        action = system->tr("CAMBIAR", "CYCLE");
        positive = true;
    } else if (selectedSetting == 4) {
        status = en ? "EN" : "ES";
        detail = en ? "ENGLISH" : "ESPANOL";
        action = system->tr("CAMBIAR", "SWITCH");
        positive = true;
    } else if (selectedSetting == 5) {
        positive = system->isMonochrome();
        status = positive ? system->tr("ACTIVO", "ACTIVE") : "COLOR";
        detail = system->tr("INTERFAZ MONOCROMA", "MONOCHROME UI");
        action = positive ? system->tr("DESACTIVAR", "DISABLE")
                          : system->tr("ACTIVAR", "ENABLE");
    } else if (selectedSetting == 6) {
        status = melodies[alarmMelody];
        detail = system->tr("ALARMA ALBA", "ALBA ALARM");
        action = system->tr("CAMBIAR", "NEXT");
        positive = true;
    } else {
        const int level = system->getBatteryLevel();
        if (level < 0) {
            status = "--";
            detail = system->tr("SIN LECTURA", "NO READING");
            positive = false;
        } else {
            status = String(level) + "%";
            const int32_t left = system->getBatteryMinutesLeft();
            char autonomy[24];
            if (left >= 0) {
                snprintf(autonomy, sizeof(autonomy),
                         en ? "%ldH %02ldM LEFT" : "QUEDAN %ldH %02ldM",
                         static_cast<long>(left / 60), static_cast<long>(left % 60));
            }
            if (system->isBatteryFull()) {
                detail = system->tr("CARGA COMPLETA", "FULLY CHARGED");
                positive = true;
            } else if (system->isBatteryCharging()) {
                detail = system->tr("CARGANDO", "CHARGING");
                positive = true;
            } else if (system->isLowBattery()) {
                detail = system->tr("BATERIA BAJA", "LOW BATTERY");
                positive = false;
            } else {
                detail = (left < 0 ? system->tr("MIDIENDO...", "MEASURING...") : autonomy);
                positive = true;
            }
        }
        action = system->tr("REGISTROS", "TELEMETRY");
    }

    const bool isNumeric = (selectedSetting == 1 || selectedSetting == 7);
    if (isNumeric) {
        AmaneSerUI::drawText(canvas, status.c_str(), AmaneSerUI::CX,
                             208, TextRole::Numeric,
                             positive ? accent : AmaneSerUI::color(PaletteColor::OnSurface));
    } else {
        AmaneSerUI::drawTextTracked(
            canvas, status.c_str(), AmaneSerUI::CX,
            208, TextRole::Title,
            positive ? accent : AmaneSerUI::color(PaletteColor::OnSurface));
    }

    AmaneSerUI::drawText(canvas, detail.c_str(), AmaneSerUI::CX,
                         264, TextRole::Label,
                         positive ? accent : AmaneSerUI::color(PaletteColor::OnSurface));

    AmaneSerUI::drawActionButton(canvas, AmaneSerUI::Y_LOWER, action.c_str(),
                                 accent, true);

    AmaneSerUI::drawAppFrame(canvas, "SISTEMA",
                             system->tr("DESLIZA Y TOCA", "SWIPE AND TAP"),
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
}

void AppSistema::drawBatteryDetails(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    const uint16_t accent = settingColor(7);
    const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);

    constexpr int CARD_H = 196;
    constexpr int CARD_Y = 118;
    AmaneSerUI::drawCard(canvas, CARD_Y, CARD_H, accent);

    const uint16_t vbat = system->getBatteryVoltageMv();
    const uint16_t vbus = system->getVbusVoltageMv();
    const int level = system->getBatteryLevel();
    const bool isFull = system->isBatteryFull();
    const bool isChg = system->isBatteryCharging();

    char lineVbat[32];
    snprintf(lineVbat, sizeof(lineVbat), "VBAT: %u mV (%.2fV)", vbat, vbat / 1000.0f);

    char lineVbus[32];
    if (vbus >= 4400) {
        snprintf(lineVbus, sizeof(lineVbus), "VBUS: %u mV (USB)", vbus);
    } else {
        snprintf(lineVbus, sizeof(lineVbus), "VBUS: %u mV (BAT)", vbus);
    }

    const char* lineState = isFull
        ? system->tr("ESTADO: COMPLETA", "STATE: FULL")
        : (isChg ? system->tr("ESTADO: CARGANDO", "STATE: CHARGING")
                 : system->tr("ESTADO: DESCARGA", "STATE: DISCHARGE"));

    char lineLevel[32];
    snprintf(lineLevel, sizeof(lineLevel), "%s: %d%% (M5PM1)",
             system->tr("NIVEL", "LEVEL"), level >= 0 ? level : 0);

    char lineExtra[32];
    const int32_t left = system->getBatteryMinutesLeft();
    if (left >= 0) {
        snprintf(lineExtra, sizeof(lineExtra), "%s: %ldH %02ldM (%uMHz)",
                 system->tr("AUTON", "EST"),
                 static_cast<long>(left / 60), static_cast<long>(left % 60),
                 getCpuFrequencyMhz());
    } else {
        snprintf(lineExtra, sizeof(lineExtra), "CPU: %u MHz", getCpuFrequencyMhz());
    }

    const char* lines[5] = { lineVbat, lineVbus, lineState, lineLevel, lineExtra };
    constexpr int LINE_START_Y = 144;
    constexpr int LINE_GAP = 35;

    for (int i = 0; i < 5; ++i) {
        AmaneSerUI::drawText(canvas, lines[i], AmaneSerUI::CX,
                             LINE_START_Y + i * LINE_GAP, TextRole::Label,
                             (i == 2 && (isFull || isChg)) ? accent : onSurface);
    }

    AmaneSerUI::drawActionButton(canvas, AmaneSerUI::Y_LOWER + AmaneSerUI::R_TOUCH,
                                 system->tr("TOCA PARA VOLVER", "TAP TO RETURN"),
                                 accent, false);
    AmaneSerUI::drawAppFrame(canvas, system->tr("TELEMETRIA PMIC", "PMIC TELEMETRY"),
                             system->tr("TOCA PARA VOLVER", "TAP TO RETURN"),
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
}

void AppSistema::drawTimeEditor(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    constexpr int TAB_W = AmaneSerUI::R_ACTION;
    constexpr int TAB_X = AmaneSerUI::COL_LEFT;
    const bool onTime = dateTimePage == DateTimePage::TIME;
    const uint16_t active = AmaneSerUI::color(onTime ? PaletteColor::Accent
                                                     : PaletteColor::Highlight);

    // Selector de dos pestanas centrado sobre la columna aurea.
    canvas->drawRoundRect(TAB_X, TIME_TAB_Y, TAB_W * 2, TIME_TAB_H,
                          TIME_TAB_H / 2,
                          AmaneSerUI::dim(active, 110));
    canvas->fillRoundRect(TAB_X + (onTime ? 0 : TAB_W) + AmaneSerUI::STROKE_REGULAR,
                          TIME_TAB_Y + AmaneSerUI::STROKE_REGULAR,
                          TAB_W - AmaneSerUI::STROKE_REGULAR * 2,
                          TIME_TAB_H - AmaneSerUI::STROKE_REGULAR * 2,
                          (TIME_TAB_H - AmaneSerUI::STROKE_REGULAR * 2) / 2,
                          active);
    AmaneSerUI::drawText(canvas, system->tr("HORA", "TIME"), TAB_X + TAB_W / 2,
                         TIME_TAB_Y + TIME_TAB_H / 2, TextRole::Label,
                         onTime ? AmaneSerUI::color(PaletteColor::Surface)
                                : AmaneSerUI::color(PaletteColor::OnSurfaceDim));
    AmaneSerUI::drawText(canvas, system->tr("FECHA", "DATE"), TAB_X + TAB_W + TAB_W / 2,
                         TIME_TAB_Y + TIME_TAB_H / 2, TextRole::Label,
                         onTime ? AmaneSerUI::color(PaletteColor::OnSurfaceDim)
                                : AmaneSerUI::color(PaletteColor::Surface));

    if (onTime) {
        // Dos columnas a un peldano del centro: a COL_LEFT/COL_RIGHT quedaba
        // un hueco de 178 px y la hora se leia como dos cifras sueltas.
        constexpr int centers[2] = {AmaneSerUI::CX - AmaneSerUI::R_CONTROL,
                                    AmaneSerUI::CX + AmaneSerUI::R_CONTROL};
        for (int center : centers) {
            AmaneSerUI::drawStepper(canvas, center, TIME_UP_Y, TIME_DOWN_Y,
                                    active);
        }

        char hourText[4];
        char minuteText[4];
        snprintf(hourText, sizeof(hourText), "%02u", editHour);
        snprintf(minuteText, sizeof(minuteText), "%02u", editMinute);
        AmaneSerUI::drawText(canvas, hourText, centers[0], AmaneSerUI::CY,
                             TextRole::Numeric,
                             AmaneSerUI::color(PaletteColor::OnSurface));
        AmaneSerUI::drawText(canvas, ":", AmaneSerUI::CX, AmaneSerUI::CY,
                             TextRole::Numeric, active);
        AmaneSerUI::drawText(canvas, minuteText, centers[1], AmaneSerUI::CY,
                             TextRole::Numeric,
                             AmaneSerUI::color(PaletteColor::OnSurface));
    } else {
        const int centers[3] = {AmaneSerUI::COL_LEFT, AmaneSerUI::COL_CENTER,
                                AmaneSerUI::COL_RIGHT};
        const char* labels[3] = {
            system->tr("DIA", "DAY"),
            system->tr("MES", "MON"),
            system->tr("ANO", "YR")
        };
        char values[3][6];
        snprintf(values[0], sizeof(values[0]), "%02u", editDay);
        snprintf(values[1], sizeof(values[1]), "%02u", editMonth);
        snprintf(values[2], sizeof(values[2]), "%04u", editYear);

        for (int i = 0; i < 3; ++i) {
            AmaneSerUI::drawStepper(canvas, centers[i], TIME_UP_Y, TIME_DOWN_Y,
                                    active);
            // Title, no Numeric: a 55 px los valores tocaban los steppers de
            // abajo, que empiezan en TIME_DOWN_Y - R_TOUCH.
            AmaneSerUI::drawText(canvas, values[i], centers[i],
                                 AmaneSerUI::CY + AmaneSerUI::R_MICRO,
                                 TextRole::Title,
                                 AmaneSerUI::color(PaletteColor::OnSurface));
            AmaneSerUI::drawText(canvas, labels[i], centers[i],
                                 AmaneSerUI::CY - AmaneSerUI::R_TOUCH,
                                 TextRole::Caption, active);
        }
    }

    AmaneSerUI::drawActionButton(canvas, TIME_SAVE_Y,
                                 system->tr("GUARDAR TODO", "SAVE ALL"),
                                 AmaneSerUI::color(PaletteColor::Highlight),
                                 true);
    AmaneSerUI::drawAppFrame(canvas, system->tr("FECHA Y HORA", "DATE & TIME"),
                             system->tr("B: GUARDA", "B: SAVE"),
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
}

void AppSistema::drawGuide(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    String title = system->tr("CONECTAR WI-FI", "CONNECT WI-FI");
    String status = system->getWifiPortalName();
    const char* lines[3] = {
        system->tr("1  EN EL TELEFONO: WI-FI", "1  OPEN PHONE WI-FI"),
        system->tr("2  ELIGE LA RED MOSTRADA", "2  JOIN NETWORK ABOVE"),
        system->tr("3  ABRE 192.168.4.1", "3  OPEN 192.168.4.1")
    };
    uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);

    AmaneSerUI::drawTextTracked(canvas, status.c_str(), AmaneSerUI::CX,
                                AmaneSerUI::Y_UPPER, TextRole::Title,
                                AmaneSerUI::color(PaletteColor::OnSurface));

    AmaneSerUI::drawCard(canvas, AmaneSerUI::Y_PHI_MINOR, AmaneSerUI::R_HERO,
                         accent);
    for (int i = 0; i < 3; ++i) {
        AmaneSerUI::drawText(canvas, lines[i], AmaneSerUI::CX,
                             AmaneSerUI::CY - AmaneSerUI::R_TOUCH +
                                 i * AmaneSerUI::R_DETAIL,
                             TextRole::Label,
                             i == 2 ? accent
                                    : AmaneSerUI::color(PaletteColor::OnSurface));
    }

    AmaneSerUI::drawActionButton(canvas, AmaneSerUI::Y_LOWER + AmaneSerUI::R_TOUCH,
                                 system->tr("TOCA PARA VOLVER", "TAP TO RETURN"),
                                 accent, false);
    AmaneSerUI::drawAppFrame(canvas, title.c_str(),
                             system->tr("TOCA PARA VOLVER", "TAP TO RETURN"),
                             AmaneSerUI::color(PaletteColor::OnSurfaceDim));
}

void AppSistema::onExit() { gestures.reset(); }

void AppSistema::onButtonB() {
    if (viewMode == ViewMode::OVERVIEW) {
        activateSetting();
    } else if (viewMode == ViewMode::TIME_EDITOR) {
        saveDateTime();
    } else {
        viewMode = ViewMode::OVERVIEW;
        system->playHaptic(TICK_SUAVE);
    }
}
