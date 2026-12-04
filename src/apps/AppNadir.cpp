#include "apps/AppNadir.h"

#include <math.h>

namespace {
constexpr int PLATE_RADIUS = AmaneSerUI::R_HERO;
constexpr float MAX_ANGLE = 20.0f;
constexpr float BUBBLE_TRAVEL = AmaneSerUI::R_CONTROL * 2.0f;
constexpr float LEVEL_ENTER_DEG = 0.75f;
constexpr float LEVEL_EXIT_DEG = 1.20f;
}

AppNadir::AppNadir(SystemCore* sys)
    : system(sys), bX(AmaneSerUI::CX), bY(AmaneSerUI::CY),
      wasLevel(false), imuAvailable(false), dataValid(false),
      firstSample(true), tarePitch(0.0f), tareRoll(0.0f),
      filteredPitch(0.0f), filteredRoll(0.0f), relativePitch(0.0f),
      relativeRoll(0.0f), lastValidSampleAt(0), calibratedUntil(0) {}

void AppNadir::onEnter() {
    wasLevel = false;
    firstSample = true;
    gestures.reset();
    dataValid = false;
    lastValidSampleAt = millis();
    imuAvailable = M5.Imu.isEnabled();

    // Si el sensor no respondió durante el arranque, Nadir hace un único
    // intento controlado de recuperarlo y muestra el resultado en pantalla.
    if (!imuAvailable) {
        imuAvailable = M5.Imu.begin(&M5.In_I2C, M5.getBoard());
    }
    Serial.printf("[Nadir] IMU enabled=%d type=%d\n", imuAvailable,
                  static_cast<int>(M5.Imu.getType()));
}

void AppNadir::calibrate() {
    if (!dataValid) {
        system->playHaptic(DOBLE_PULSO);
        return;
    }
    tarePitch = filteredPitch;
    tareRoll = filteredRoll;
    relativePitch = 0.0f;
    relativeRoll = 0.0f;
    bX = AmaneSerUI::CX;
    bY = AmaneSerUI::CY;
    wasLevel = true;
    calibratedUntil = millis() + 1400;
    system->playHaptic(CONFIRMACION);
}

void AppNadir::update() {
    if (gestures.update().kind == AmaneSerUI::Gesture::Kind::TAP) calibrate();

    if (!imuAvailable) return;

    float accelX = 0.0f;
    float accelY = 0.0f;
    float accelZ = 0.0f;
    const bool sampleRead = M5.Imu.getAccelData(&accelX, &accelY, &accelZ);
    const float magnitude = sqrtf(accelX * accelX + accelY * accelY +
                                  accelZ * accelZ);
    const bool finiteSample = isfinite(accelX) && isfinite(accelY) &&
                              isfinite(accelZ) && magnitude > 0.20f &&
                              magnitude < 2.50f;
    if (!sampleRead || !finiteSample) {
        if (millis() - lastValidSampleAt > 900) dataValid = false;
        return;
    }
    dataValid = true;
    lastValidSampleAt = millis();

    // A los ejes de pantalla antes de calcular nada: asi el resto de la funcion
    // razona en "derecha" y "abajo", no en ejes del sensor.
    accelX *= AmaneSerUI::IMU_SCREEN_X;
    accelY *= AmaneSerUI::IMU_SCREEN_Y;

    // Ángulos respecto del plano de la pantalla. El denominador conserva el
    // resultado tanto si el eje Z del montaje apunta arriba como hacia abajo.
    const float pitch = atan2f(accelX,
                               sqrtf(accelY * accelY + accelZ * accelZ)) *
                        180.0f / M_PI;
    const float roll = atan2f(accelY,
                              sqrtf(accelX * accelX + accelZ * accelZ)) *
                       180.0f / M_PI;

    if (firstSample) {
        filteredPitch = pitch;
        filteredRoll = roll;
        firstSample = false;
    } else {
        // 0,18 ofrece estabilidad sin la sensación de burbuja retrasada.
        filteredPitch += (pitch - filteredPitch) * 0.18f;
        filteredRoll += (roll - filteredRoll) * 0.18f;
    }

    relativePitch = filteredPitch - tarePitch;
    relativeRoll = filteredRoll - tareRoll;

    float bubbleDx = constrain(relativePitch, -MAX_ANGLE, MAX_ANGLE) *
                     (BUBBLE_TRAVEL / MAX_ANGLE);
    float bubbleDy = constrain(relativeRoll, -MAX_ANGLE, MAX_ANGLE) *
                     (BUBBLE_TRAVEL / MAX_ANGLE);
    const float travel = hypotf(bubbleDx, bubbleDy);
    if (travel > BUBBLE_TRAVEL) {
        bubbleDx *= BUBBLE_TRAVEL / travel;
        bubbleDy *= BUBBLE_TRAVEL / travel;
    }
    bX = AmaneSerUI::CX + static_cast<int>(bubbleDx);
    bY = AmaneSerUI::CY + static_cast<int>(bubbleDy);

    const float inclination = hypotf(relativePitch, relativeRoll);
    const bool isLevel = wasLevel ? inclination < LEVEL_EXIT_DEG
                                  : inclination < LEVEL_ENTER_DEG;
    if (isLevel && !wasLevel) system->playHaptic(CONFIRMACION);
    wasLevel = isLevel;
}

void AppNadir::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    if (!imuAvailable || !dataValid) {
        AmaneSerUI::drawSensorError(canvas, "IMU",
                                    imuAvailable ? "SIN DATOS"
                                                 : "NO DETECTADA");
        AmaneSerUI::drawAppFrame(canvas, "NADIR",
                                 "REINICIA EL RELOJ",
                                 AmaneSerUI::color(PaletteColor::Danger));
        return;
    }

    // El nadir es el punto mas bajo de la vertical.
    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Plumb);
    const uint16_t structure = AmaneSerUI::color(PaletteColor::Structure);

    // Plato aureo canonico: 144, 89 y 55 px.
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                PLATE_RADIUS, AmaneSerUI::STROKE_STRONG,
                                structure);
    AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                AmaneSerUI::R_ACTION,
                                AmaneSerUI::STROKE_REGULAR,
                                AmaneSerUI::dim(structure, 170));
    canvas->drawWideLine(AmaneSerUI::CX - PLATE_RADIUS, AmaneSerUI::CY,
                         AmaneSerUI::CX + PLATE_RADIUS, AmaneSerUI::CY,
                         AmaneSerUI::STROKE_FINE, structure);
    canvas->drawWideLine(AmaneSerUI::CX, AmaneSerUI::CY - PLATE_RADIUS,
                         AmaneSerUI::CX, AmaneSerUI::CY + PLATE_RADIUS,
                         AmaneSerUI::STROKE_FINE, structure);
    AmaneSerUI::drawThickCircle(
        canvas, AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_CONTROL,
        AmaneSerUI::STROKE_STRONG,
        AmaneSerUI::color(wasLevel ? PaletteColor::Accent
                                   : PaletteColor::OnSurface));

    const uint16_t bubbleColor = AmaneSerUI::color(
        wasLevel ? PaletteColor::Accent : PaletteColor::Highlight);
    canvas->fillSmoothCircle(bX, bY, AmaneSerUI::R_MICRO, bubbleColor);
    AmaneSerUI::drawThickCircle(canvas, bX, bY, AmaneSerUI::R_TOUCH,
                                AmaneSerUI::STROKE_REGULAR,
                                AmaneSerUI::dim(bubbleColor, 150));

    char angles[36];
    snprintf(angles, sizeof(angles), "X %+.1f   Y %+.1f",
             relativePitch, relativeRoll);
    AmaneSerUI::drawTextTracked(canvas, angles, AmaneSerUI::CX,
                                AmaneSerUI::Y_BOTTOM, TextRole::Label,
                                bubbleColor);

    AmaneSerUI::drawAppFrame(
        canvas, "NADIR",
        static_cast<int32_t>(calibratedUntil - millis()) > 0
            ? system->tr("CALIBRADO", "CALIBRATED")
            : (wasLevel ? system->tr("NIVEL PERFECTO", "PERFECT LEVEL")
                        : system->tr("TOCA O B: CALIBRAR", "TAP OR B: CALIBRATE")),
        bubbleColor);
}

void AppNadir::onExit() { gestures.reset(); }

void AppNadir::onButtonB() { calibrate(); }
