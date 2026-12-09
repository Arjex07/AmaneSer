#include "apps/AppEstela.h"

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <Preferences.h>
#include <math.h>

using AmaneSerUI::Gesture;
using AmaneSerUI::PaletteColor;
using AmaneSerUI::TextRole;

namespace {
constexpr uint8_t TALK_PRESET_MINUTES[] = {10, 15, 20, 30, 45, 60};
constexpr uint8_t TALK_PRESET_COUNT =
    sizeof(TALK_PRESET_MINUTES) / sizeof(TALK_PRESET_MINUTES[0]);

// Codigos USB HID Keyboard estandar (Usage Page 0x07)
constexpr uint8_t HID_KEY_B = 0x05;
constexpr uint8_t HID_KEY_RIGHT = 0x4F;
constexpr uint8_t HID_KEY_LEFT = 0x50;

// Descriptor HID compacto para teclado estandar (Report ID 1)
static const uint8_t HID_KEYBOARD_REPORT_MAP[] = {
    0x05, 0x01,  // Usage Page (Generic Desktop)
    0x09, 0x06,  // Usage (Keyboard)
    0xA1, 0x01,  // Collection (Application)
    0x85, 0x01,  //   Report ID (1)
    0x05, 0x07,  //   Usage Page (Key Codes)
    0x19, 0xE0,  //   Usage Minimum (224)
    0x29, 0xE7,  //   Usage Maximum (231)
    0x15, 0x00,  //   Logical Minimum (0)
    0x25, 0x01,  //   Logical Maximum (1)
    0x75, 0x01,  //   Report Size (1)
    0x95, 0x08,  //   Report Count (8)
    0x81, 0x02,  //   Input (Data, Variable, Absolute) - Modifiers
    0x95, 0x01,  //   Report Count (1)
    0x75, 0x08,  //   Report Size (8)
    0x81, 0x01,  //   Input (Constant) - Reserved
    0x95, 0x06,  //   Report Count (6)
    0x75, 0x08,  //   Report Size (8)
    0x15, 0x00,  //   Logical Minimum (0)
    0x25, 0x65,  //   Logical Maximum (101)
    0x05, 0x07,  //   Usage Page (Key Codes)
    0x19, 0x00,  //   Usage Minimum (0)
    0x29, 0x65,  //   Usage Maximum (101)
    0x81, 0x00,  //   Input (Data, Array) - Key array
    0xC0         // End Collection
};

class EstelaServerCallbacks : public NimBLEServerCallbacks {
public:
    volatile bool connected = false;

    void onConnect(NimBLEServer* pServer) override {
        connected = true;
    }

    void onDisconnect(NimBLEServer* pServer) override {
        connected = false;
        if (NimBLEDevice::getInitialized()) {
            NimBLEDevice::startAdvertising();
        }
    }
};

EstelaServerCallbacks g_bleCallbacks;
NimBLEServer* g_bleServer = nullptr;
NimBLEHIDDevice* g_bleHid = nullptr;
NimBLECharacteristic* g_inputKeyboard = nullptr;
bool g_bleRunning = false;
}  // namespace

AppEstela::AppEstela(SystemCore* sys)
    : system(sys), blackScreen(false), leftPressed(false), rightPressed(false),
      showBleHelp(false), enteredAt(0), bondsClearedUntil(0),
      presetIndex(2), timerRunning(false), remainingSeconds(20 * 60),
      lastTickAt(0), warned5Min(false), warned1Min(false), warnedZero(false) {
    loadSettings();
    resetTimerToPreset();
}

AppEstela::~AppEstela() {
    stopBleHid();
}

void AppEstela::loadSettings() {
    Preferences prefs;
    if (prefs.begin("estela", true)) {
        presetIndex = prefs.getUChar("preset", 2);
        prefs.end();
    }
    if (presetIndex >= TALK_PRESET_COUNT) presetIndex = 2;
}

void AppEstela::saveSettings() {
    Preferences prefs;
    if (prefs.begin("estela", false)) {
        prefs.putUChar("preset", presetIndex);
        prefs.end();
    }
}

void AppEstela::resetTimerToPreset() {
    timerRunning = false;
    remainingSeconds = static_cast<int32_t>(TALK_PRESET_MINUTES[presetIndex]) * 60;
    warned5Min = (remainingSeconds <= 5 * 60);
    warned1Min = (remainingSeconds <= 60);
    warnedZero = false;
    lastTickAt = millis();
}

void AppEstela::cyclePreset() {
    presetIndex = (presetIndex + 1) % TALK_PRESET_COUNT;
    saveSettings();
    resetTimerToPreset();
    system->playHaptic(TICK_SUAVE);
}

void AppEstela::toggleTimer() {
    timerRunning = !timerRunning;
    lastTickAt = millis();
    system->playHaptic(timerRunning ? CONFIRMACION : TICK_SUAVE);
}

bool AppEstela::startBleHid() {
    if (g_bleRunning) return true;

    // Liberar Wi-Fi antes de iniciar el controlador BLE para evitar contencion
    // en el front-end de 2.4 GHz.
    system->releaseWifiForBle();

    g_bleCallbacks.connected = false;
    NimBLEDevice::init("AmaneSer Estela");
    NimBLEDevice::setPower(ESP_PWR_LVL_P3);
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

    g_bleServer = NimBLEDevice::createServer();
    if (!g_bleServer) {
        NimBLEDevice::deinit(true);
        system->notifyBleReleased();
        return false;
    }
    g_bleServer->setCallbacks(&g_bleCallbacks);

    g_bleHid = new NimBLEHIDDevice(g_bleServer);
    g_inputKeyboard = g_bleHid->inputReport(1);

    g_bleHid->manufacturer()->setValue("AmaneSer OS");
    g_bleHid->pnp(0x02, 0xe502, 0xa111, 0x0210);
    g_bleHid->hidInfo(0x00, 0x01);
    g_bleHid->reportMap(const_cast<uint8_t*>(HID_KEYBOARD_REPORT_MAP),
                        sizeof(HID_KEYBOARD_REPORT_MAP));
    g_bleHid->startServices();

    const int bat = system->getBatteryLevel();
    g_bleHid->setBatteryLevel(bat >= 0 ? static_cast<uint8_t>(bat) : 100);

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->setAppearance(HID_KEYBOARD);
    adv->addServiceUUID(g_bleHid->hidService()->getUUID());
    adv->setScanResponse(true);
    adv->start();

    g_bleRunning = true;
    Serial.println("[Estela] BLE HID listo y anunciando");
    return true;
}

void AppEstela::stopBleHid() {
    if (!g_bleRunning) return;
    g_bleCallbacks.connected = false;
    g_inputKeyboard = nullptr;
    if (g_bleHid) {
        delete g_bleHid;
        g_bleHid = nullptr;
    }
    g_bleServer = nullptr;

    if (NimBLEDevice::getInitialized()) {
        NimBLEDevice::stopAdvertising();
        NimBLEDevice::deinit(true);
    }
    g_bleRunning = false;
    delay(50);
    system->notifyBleReleased();
    Serial.println("[Estela] BLE HID liberado");
}

bool AppEstela::isBleConnected() const {
    return g_bleRunning && g_bleCallbacks.connected;
}

void AppEstela::sendSlideKey(uint8_t hidUsage) {
    if (!isBleConnected() || !g_inputKeyboard) return;
    uint8_t pressReport[8] = {0, 0, hidUsage, 0, 0, 0, 0, 0};
    g_inputKeyboard->setValue(pressReport, sizeof(pressReport));
    g_inputKeyboard->notify();
    delay(12);
    uint8_t releaseReport[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    g_inputKeyboard->setValue(releaseReport, sizeof(releaseReport));
    g_inputKeyboard->notify();
}

void AppEstela::onEnter() {
    gestures.reset();
    blackScreen = false;
    showBleHelp = false;
    leftPressed = rightPressed = false;
    enteredAt = millis();
    bondsClearedUntil = 0;
    lastTickAt = enteredAt;
    startBleHid();
}

void AppEstela::backgroundUpdate() {
    // Actualizar Talk Timer y disparar hitos hapticos incluso con pantalla apagada
    if (timerRunning) {
        const uint32_t now = millis();
        const uint32_t elapsed = now - lastTickAt;
        if (elapsed >= 1000) {
            const int32_t steps = static_cast<int32_t>(elapsed / 1000);
            remainingSeconds -= steps;
            lastTickAt += static_cast<uint32_t>(steps) * 1000UL;

            if (!warned5Min && remainingSeconds <= 5 * 60 && remainingSeconds > 60) {
                warned5Min = true;
                system->playHaptic(DOBLE_PULSO);
            }
            if (!warned1Min && remainingSeconds <= 60 && remainingSeconds > 0) {
                warned1Min = true;
                system->playHaptic(CRESCENDO);
            }
            if (!warnedZero && remainingSeconds <= 0) {
                warnedZero = true;
                system->playHaptic(LATIDO);
            }
        }
    }
}

void AppEstela::update() {
    // 1. Actualizar Talk Timer y disparar hitos hapticos en la palma
    backgroundUpdate();

    const Gesture gesture = gestures.update();

    if (gestures.isActive()) {
        const int gx = gestures.currentX();
        const int gy = gestures.currentY();
        const bool inTopZone = (gy <= AmaneSerUI::Y_UPPER - AmaneSerUI::R_MICRO);
        const bool inCenter = AmaneSerUI::hitCircle(gx, gy, AmaneSerUI::CX,
                                                    AmaneSerUI::CY,
                                                    AmaneSerUI::R_CONTROL);
        const bool inPresetRow = (!timerRunning && gy >= AmaneSerUI::Y_PHI_MAJOR);
        if (!inTopZone && !inCenter && !inPresetRow && !blackScreen && !showBleHelp) {
            leftPressed = gx < AmaneSerUI::CX;
            rightPressed = !leftPressed;
        } else {
            leftPressed = rightPressed = false;
        }
    } else {
        leftPressed = rightPressed = false;
    }

    if (gesture.kind == Gesture::Kind::NONE) return;

    if (showBleHelp) {
        if (gesture.kind == Gesture::Kind::HOLD) {
            if (NimBLEDevice::getInitialized()) {
                NimBLEDevice::deleteAllBonds();
                NimBLEDevice::startAdvertising();
            }
            bondsClearedUntil = millis() + 1800;
            system->playHaptic(DOBLE_PULSO);
        } else if (gesture.kind == Gesture::Kind::TAP ||
                   gesture.kind == Gesture::Kind::SWIPE_UP) {
            showBleHelp = false;
            system->playHaptic(TICK_SUAVE);
        }
        return;
    }

    if (blackScreen) {
        if (gesture.kind == Gesture::Kind::SWIPE_UP ||
            gesture.kind == Gesture::Kind::TAP) {
            blackScreen = false;
            sendSlideKey(HID_KEY_B);
            system->playHaptic(TICK_SUAVE);
        }
        return;
    }

    switch (gesture.kind) {
        case Gesture::Kind::SWIPE_DOWN:
            blackScreen = true;
            sendSlideKey(HID_KEY_B);
            system->playHaptic(DOBLE_PULSO);
            break;
        case Gesture::Kind::SWIPE_RIGHT:
            sendSlideKey(HID_KEY_RIGHT);
            if (!timerRunning &&
                remainingSeconds == static_cast<int32_t>(TALK_PRESET_MINUTES[presetIndex]) * 60) {
                timerRunning = true;
                lastTickAt = millis();
            }
            system->playHaptic(CONFIRMACION);
            break;
        case Gesture::Kind::SWIPE_LEFT:
            sendSlideKey(HID_KEY_LEFT);
            system->playHaptic(TICK_SUAVE);
            break;
        case Gesture::Kind::HOLD:
            if (!timerRunning && gesture.y >= AmaneSerUI::Y_PHI_MAJOR) {
                if (gesture.x < AmaneSerUI::CX) {
                    presetIndex = (presetIndex + TALK_PRESET_COUNT - 1) % TALK_PRESET_COUNT;
                    saveSettings();
                    resetTimerToPreset();
                    system->playHaptic(TICK_SUAVE);
                } else {
                    cyclePreset();
                }
            } else if (AmaneSerUI::hitCircle(gesture.x, gesture.y, AmaneSerUI::CX,
                                             AmaneSerUI::CY, AmaneSerUI::R_ACTION)) {
                resetTimerToPreset();
                system->playHaptic(DOBLE_PULSO);
            }
            break;
        case Gesture::Kind::TAP:
            if (gesture.y <= AmaneSerUI::Y_UPPER - AmaneSerUI::R_MICRO) {
                showBleHelp = true;
                system->playHaptic(TICK_SUAVE);
            } else if (!timerRunning && gesture.y >= AmaneSerUI::Y_PHI_MAJOR) {
                // Toda la franja inferior (>= 288) pertenece al selector < XX MIN >:
                // nunca dispara por accidente siguiente diapositiva ni oculta el chip.
                if (gesture.x < AmaneSerUI::CX) {
                    presetIndex = (presetIndex + TALK_PRESET_COUNT - 1) % TALK_PRESET_COUNT;
                    saveSettings();
                    resetTimerToPreset();
                    system->playHaptic(TICK_SUAVE);
                } else {
                    cyclePreset();
                }
            } else if (AmaneSerUI::hitCircle(gesture.x, gesture.y, AmaneSerUI::CX,
                                             AmaneSerUI::CY, AmaneSerUI::R_CONTROL)) {
                toggleTimer();
            } else if (gesture.x > AmaneSerUI::CX) {
                sendSlideKey(HID_KEY_RIGHT);
                if (!timerRunning &&
                    remainingSeconds == static_cast<int32_t>(TALK_PRESET_MINUTES[presetIndex]) * 60) {
                    timerRunning = true;
                    lastTickAt = millis();
                }
                system->playHaptic(CONFIRMACION);
            } else {
                sendSlideKey(HID_KEY_LEFT);
                system->playHaptic(TICK_SUAVE);
            }
            break;
        default:
            break;
    }
}

void AppEstela::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    if (showBleHelp) {
        const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
        const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);
        const uint16_t onSurface = AmaneSerUI::color(PaletteColor::OnSurface);
        const uint16_t dimText = AmaneSerUI::color(PaletteColor::OnSurfaceDim);
        const bool cleared = static_cast<int32_t>(bondsClearedUntil - millis()) > 0;

        AmaneSerUI::drawTextTracked(canvas, system->tr("EMPAREJAR BLE", "PAIR BLE"),
                                    AmaneSerUI::CX, AmaneSerUI::Y_UPPER,
                                    TextRole::Title, accent);
        AmaneSerUI::drawText(canvas,
                             system->tr("1. ABRE BLUETOOTH EN PC", "1. OPEN BLUETOOTH ON PC"),
                             AmaneSerUI::CX, AmaneSerUI::CY - AmaneSerUI::R_TOUCH,
                             TextRole::Label, onSurface);
        AmaneSerUI::drawText(canvas,
                             system->tr("2. ELIGE AMANESER ESTELA", "2. SELECT AMANESER ESTELA"),
                             AmaneSerUI::CX, AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             TextRole::Label, highlight);
        AmaneSerUI::drawText(canvas,
                             cleared ? system->tr("ENLACES BORRADOS", "BONDS CLEARED")
                                     : system->tr("SIN PIN  |  MANTEN: BORRAR", "NO PIN  |  HOLD: FORGET"),
                             AmaneSerUI::CX, AmaneSerUI::Y_LOWER,
                             TextRole::Caption, cleared ? highlight : dimText);
        AmaneSerUI::drawAppFrame(canvas, "ESTELA",
                                 system->tr("TOCA PARA VOLVER", "TAP TO RETURN"),
                                 accent);
        return;
    }

    if (blackScreen) {
        AmaneSerUI::drawAppFrame(canvas, "ESTELA",
                                 system->tr("ARRIBA: VOLVER", "UP: RETURN"),
                                 AmaneSerUI::color(PaletteColor::Danger));
        return;
    }

    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Wake);

    const bool linked = isBleConnected();
    const bool overtime = remainingSeconds < 0;
    const int32_t totalSec =
        static_cast<int32_t>(TALK_PRESET_MINUTES[presetIndex]) * 60;

    // Color semantico del temporizador de charla
    const uint16_t timerColor = AmaneSerUI::color(
        overtime                  ? PaletteColor::Danger
        : remainingSeconds <= 60  ? PaletteColor::Danger
        : remainingSeconds <= 300 ? PaletteColor::Highlight
                                  : PaletteColor::Accent);

    // Banda perimetral exterior (212..207): progreso restante de la charla sin
    // invadir el anillo de chrome (R_CHROME = 186).
    constexpr int BAND_INNER = AmaneSerUI::R_BAND_OUTER - AmaneSerUI::STROKE_STRONG;
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_BAND_OUTER,
                    BAND_INNER, 0, 360,
                    AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Structure), 150));
    if (overtime) {
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                        AmaneSerUI::R_BAND_OUTER, BAND_INNER,
                        0, 360, timerColor);
    } else if (remainingSeconds > 0 && totalSec > 0) {
        const float ratio =
            constrain(remainingSeconds / static_cast<float>(totalSec), 0.0f, 1.0f);
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                        AmaneSerUI::R_BAND_OUTER, BAND_INNER,
                        -90.0f, -90.0f + 360.0f * ratio, timerColor);
    }

    // Galones laterales fuera del reloj central (x = CX +- 123 y CX +- 152)
    const uint16_t control = AmaneSerUI::color(
        linked ? PaletteColor::Accent : PaletteColor::OnSurfaceDim);
    auto chevron = [&](int x, int direction, uint8_t strength, bool pressed) {
        const uint16_t tint = AmaneSerUI::dim(control, pressed ? 255 : strength);
        const int depth = AmaneSerUI::R_MICRO * direction;
        canvas->drawWideLine(x - depth, AmaneSerUI::CY - AmaneSerUI::R_TOUCH,
                             x + depth, AmaneSerUI::CY,
                             AmaneSerUI::STROKE_STRONG, tint);
        canvas->drawWideLine(x + depth, AmaneSerUI::CY,
                             x - depth, AmaneSerUI::CY + AmaneSerUI::R_TOUCH,
                             AmaneSerUI::STROKE_STRONG, tint);
    };
    const int stops[2] = {AmaneSerUI::R_ACTION + AmaneSerUI::R_DETAIL,
                          AmaneSerUI::R_HERO + AmaneSerUI::STROKE_HEAVY};
    const uint8_t strengths[2] = {240, 120};
    for (int i = 0; i < 2; ++i) {
        chevron(AmaneSerUI::CX - stops[i], -1, strengths[i], leftPressed);
        chevron(AmaneSerUI::CX + stops[i], 1, strengths[i], rightPressed);
    }

    // Estado BLE arriba (muestra el nombre exacto del dispositivo al emparejar)
    const uint16_t bleColor = AmaneSerUI::color(
        linked ? PaletteColor::Success : PaletteColor::OnSurfaceDim);
    AmaneSerUI::drawStatusDot(canvas, AmaneSerUI::CX,
                              AmaneSerUI::Y_TOP - AmaneSerUI::R_TOUCH,
                              linked, bleColor);
    AmaneSerUI::drawText(canvas,
                         linked ? system->tr("BLE LISTO", "BLE READY")
                                : "BT: AMANESER ESTELA",
                         AmaneSerUI::CX,
                         AmaneSerUI::Y_TOP + AmaneSerUI::R_MICRO,
                         TextRole::Label, bleColor);

    // Reloj central de exposicion (Numeric 55 px)
    const int32_t absSec = overtime ? -remainingSeconds : remainingSeconds;
    char clockBuf[12];
    if (overtime) {
        snprintf(clockBuf, sizeof(clockBuf), "+%02ld:%02ld",
                 static_cast<long>(absSec / 60), static_cast<long>(absSec % 60));
    } else {
        snprintf(clockBuf, sizeof(clockBuf), "%02ld:%02ld",
                 static_cast<long>(absSec / 60), static_cast<long>(absSec % 60));
    }
    AmaneSerUI::drawText(canvas, clockBuf, AmaneSerUI::CX, AmaneSerUI::CY,
                         TextRole::Numeric,
                         overtime ? timerColor
                                  : AmaneSerUI::color(PaletteColor::OnSurface));

    // Selector inferior visible de duracion (en pausa) o estado vivo (en charla)
    char subLabel[28];
    uint16_t subColor = AmaneSerUI::color(PaletteColor::OnSurfaceDim);
    if (!timerRunning) {
        snprintf(subLabel, sizeof(subLabel), "< %u MIN >",
                 static_cast<unsigned>(TALK_PRESET_MINUTES[presetIndex]));
        subColor = AmaneSerUI::color(PaletteColor::Highlight);
        constexpr int CHIP_W = AmaneSerUI::R_HERO;      // 144 px
        constexpr int CHIP_H = AmaneSerUI::R_DETAIL;    //  34 px
        canvas->fillRoundRect(AmaneSerUI::CX - CHIP_W / 2,
                              AmaneSerUI::Y_LOWER - CHIP_H / 2,
                              CHIP_W, CHIP_H, CHIP_H / 2,
                              AmaneSerUI::color(PaletteColor::SurfaceRaised));
        canvas->drawRoundRect(AmaneSerUI::CX - CHIP_W / 2,
                              AmaneSerUI::Y_LOWER - CHIP_H / 2,
                              CHIP_W, CHIP_H, CHIP_H / 2,
                              AmaneSerUI::dim(subColor, 180));
        AmaneSerUI::drawText(canvas, subLabel, AmaneSerUI::CX,
                             AmaneSerUI::Y_LOWER, TextRole::Label, subColor);
    } else {
        if (overtime) {
            snprintf(subLabel, sizeof(subLabel), "%s",
                     system->tr("TIEMPO EXTRA", "OVERTIME"));
            subColor = timerColor;
        } else if (remainingSeconds <= 60) {
            snprintf(subLabel, sizeof(subLabel), "%s",
                     system->tr("ULTIMO MINUTO", "LAST MINUTE"));
            subColor = timerColor;
        } else if (remainingSeconds <= 300) {
            snprintf(subLabel, sizeof(subLabel), "%s",
                     system->tr("RECTA FINAL", "FINAL 5 MIN"));
            subColor = timerColor;
        } else {
            snprintf(subLabel, sizeof(subLabel), "%s",
                     system->tr("EN CURSO", "RUNNING"));
            subColor = AmaneSerUI::color(PaletteColor::Accent);
        }
        AmaneSerUI::drawTextTracked(canvas, subLabel, AmaneSerUI::CX,
                                    AmaneSerUI::Y_LOWER, TextRole::Label, subColor);
    }

    AmaneSerUI::drawAppFrame(
        canvas, "ESTELA",
        linked ? system->tr("DESLIZA O B  |  ABAJO: NEGRO", "SWIPE OR B  |  DOWN: BLACK")
               : system->tr("TOCA ARRIBA: GUIA BLE", "TAP TOP: BLE GUIDE"),
        linked ? AmaneSerUI::color(PaletteColor::Accent)
               : AmaneSerUI::color(PaletteColor::Highlight));
}

void AppEstela::onExit() {
    gestures.reset();
    leftPressed = rightPressed = false;
    blackScreen = false;
    stopBleHid();
}

void AppEstela::onButtonB() {
    sendSlideKey(HID_KEY_RIGHT);
    if (!timerRunning &&
        remainingSeconds == static_cast<int32_t>(TALK_PRESET_MINUTES[presetIndex]) * 60) {
        timerRunning = true;
        lastTickAt = millis();
    }
    system->playHaptic(CONFIRMACION);
}
