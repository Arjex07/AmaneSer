#include "apps/AppNexo.h"

#include <math.h>

using AmaneSerUI::Gesture;
using AmaneSerUI::PaletteColor;
using AmaneSerUI::TextRole;

AppNexo::AppNexo(SystemCore* sys)
    : system(sys), selectedIndex(0), wasTracking(false),
      rotatedDuringDrag(false), markerAngle(-M_PI_2), markerReady(false) {}

void AppNexo::registerApp(AppBase* app, std::string name, int iconId) {
    appList.push_back(app);
    appNames.push_back(name);
    appIds.push_back(iconId);
}

void AppNexo::onEnter() {
    gestures.reset();
    wasTracking = false;
    rotatedDuringDrag = false;
    if (!markerReady && !appList.empty()) {
        markerAngle = angleForIndex(selectedIndex);
        markerReady = true;
    }
}

float AppNexo::angleForIndex(int index) const {
    if (appList.empty()) return -M_PI_2;
    return -M_PI_2 + (2.0f * M_PI * index) / appList.size();
}

void AppNexo::selectIndex(int index) {
    if (appList.empty()) return;
    const int count = static_cast<int>(appList.size());
    index = (index % count + count) % count;
    if (index == selectedIndex) return;
    selectedIndex = index;
    system->playHaptic(TICK_SUAVE);
}

void AppNexo::openSelected() {
    if (appList.empty()) return;
    system->playHaptic(CONFIRMACION);
    system->switchApp(appList[selectedIndex]);
}

int AppNexo::indexAtPoint(int x, int y) const {
    for (int i = 0; i < static_cast<int>(appList.size()); ++i) {
        const float angle = angleForIndex(i);
        const int px = AmaneSerUI::CX + cosf(angle) * AmaneSerUI::R_CROWN;
        const int py = AmaneSerUI::CY + sinf(angle) * AmaneSerUI::R_CROWN;
        // El icono dibujado mide 26 px pero el area de impacto es de 68: nunca
        // hace falta precision para abrir una app.
        if (AmaneSerUI::hitCircle(x, y, px, py, AmaneSerUI::R_DETAIL)) return i;
    }
    return -1;
}

void AppNexo::update() {
    if (appList.empty()) return;

    const Gesture gesture = gestures.update();
    const bool tracking = gestures.isActive();

    if (tracking && !wasTracking) rotatedDuringDrag = false;
    wasTracking = tracking;

    if (tracking) {
        // La corona responde mientras el dedo se mueve. Cada R_DETAIL de
        // recorrido avanza una posicion y reancla el origen.
        const int live = gestures.liveDeltaX();
        if (live <= -AmaneSerUI::R_DETAIL) {
            selectIndex(selectedIndex + 1);
            gestures.anchor();
            rotatedDuringDrag = true;
        } else if (live >= AmaneSerUI::R_DETAIL) {
            selectIndex(selectedIndex - 1);
            gestures.anchor();
            rotatedDuringDrag = true;
        }
        return;
    }

    if (gesture.kind != Gesture::Kind::TAP || rotatedDuringDrag) return;

    // Tocar una marca abre esa app; tocar el centro abre la seleccionada. El
    // acceso nunca exige mas de dos pasos.
    const int tapped = indexAtPoint(gesture.x, gesture.y);
    if (tapped >= 0) selectedIndex = tapped;
    openSelected();
}

void AppNexo::drawCrown(M5Canvas* canvas) {
    const uint16_t structure = AmaneSerUI::color(PaletteColor::Structure);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);

    // Banda perimetral estructural. El indigo tiene 1.6:1 de contraste, asi que
    // sirve como forma pero nunca lleva texto.
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_BAND_OUTER,
                    AmaneSerUI::R_BAND_INNER, 0, 360, structure);

    // Arco de carga en los 5 px interiores de la banda, su division aurea. No
    // anade ningun elemento nuevo: aprovecha la estructura que ya existe.
    const int battery = system->getBatteryLevel();
    if (battery >= 0) {
        // Cargando va en verde, no en oro: el oro es el marcador de seleccion
        // y ambos corren pegados en la misma banda.
        const uint16_t batteryTint = AmaneSerUI::color(
            system->isBatteryCharging()  ? PaletteColor::Success
            : system->isLowBattery()     ? PaletteColor::Danger
                                         : PaletteColor::Accent);
        // Pista del medidor: mismo tono que el relleno, apagada.
        //
        // Sin ella, la parte no cargada mostraba el indigo del fondo de
        // banda, que con el verde a cero se lee como NEGRO en este AMOLED:
        // el arco parecia tener un mordisco, y con la bateria cerca del
        // 50 % ese corte cae justo en el borde inferior.
        //
        // A 90 da 2,07:1, apenas mas que el indigo que sustituye (1,62), pero
        // enciende los tres subpixeles en vez de dejar el verde a cero: la
        // diferencia no esta en la luminancia sino en que se ve como un
        // color y no como una trama oscura.
        canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                        AmaneSerUI::R_BAND_GAUGE, AmaneSerUI::R_BAND_INNER,
                        0, 360, AmaneSerUI::dim(batteryTint, 90));
        if (battery > 0) {
            canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                            AmaneSerUI::R_BAND_GAUGE, AmaneSerUI::R_BAND_INNER,
                            -90.0f, -90.0f + 3.6f * battery, batteryTint);
        }
    }

    // La corona permanece fija: cada app conserva su lugar en el espacio. Solo
    // el marcador se anima, por el camino circular mas corto.
    const float targetAngle = angleForIndex(selectedIndex);
    float angleError = targetAngle - markerAngle;
    while (angleError > M_PI) angleError -= 2.0f * M_PI;
    while (angleError < -M_PI) angleError += 2.0f * M_PI;
    markerAngle = AmaneSerUI::approach(markerAngle, markerAngle + angleError);

    float markerDegrees = markerAngle * 180.0f / M_PI;
    while (markerDegrees < 0.0f) markerDegrees += 360.0f;
    while (markerDegrees >= 360.0f) markerDegrees -= 360.0f;
    // El marcador ocupa un arco derivado (32.5 grados), que cabe holgado en
    // el hueco de 40 grados que deja cada app de la corona.
    constexpr float markerHalf = AmaneSerUI::ARC_TICK / 20.0f;
    canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY, AmaneSerUI::R_BAND_OUTER,
                    AmaneSerUI::R_BAND_INNER, markerDegrees - markerHalf,
                    markerDegrees + markerHalf, highlight);

    for (int i = 0; i < static_cast<int>(appList.size()); ++i) {
        const float angle = angleForIndex(i);
        const int px = AmaneSerUI::CX + cosf(angle) * AmaneSerUI::R_CROWN;
        const int py = AmaneSerUI::CY + sinf(angle) * AmaneSerUI::R_CROWN;

        if (i == selectedIndex) {
            canvas->fillSmoothCircle(px, py, AmaneSerUI::R_TOUCH, highlight);
            AmaneSerUI::drawAppIcon(canvas, appIds[i], px, py, 0.62f,
                                    AmaneSerUI::color(PaletteColor::Surface),
                                    4.0f);
        } else {
            AmaneSerUI::drawAppIcon(
                canvas, appIds[i], px, py, 0.55f,
                AmaneSerUI::color(PaletteColor::OnSurfaceDim),
                4.5f);
        }
    }
}

void AppNexo::drawCenter(M5Canvas* canvas) {
    AmaneSerUI::drawTextTracked(
        canvas, appNames[selectedIndex].c_str(), AmaneSerUI::CX,
        AmaneSerUI::Y_TOP + AmaneSerUI::R_MICRO, TextRole::Title,
        AmaneSerUI::color(PaletteColor::Accent));

    uint8_t hour = 0;
    uint8_t minute = 0;
    char clock[8] = "--:--";
    if (system->getClock(hour, minute)) {
        snprintf(clock, sizeof(clock), "%02u:%02u", hour, minute);
    }
    AmaneSerUI::drawText(canvas, clock, AmaneSerUI::CX,
                         AmaneSerUI::Y_PHI_MINOR, TextRole::Numeric,
                         AmaneSerUI::color(PaletteColor::OnSurface));

    // Isotipo AmaneSer integro: sin dependencia del PC, las dos alas del
    // horizonte lucen simetricas salvo cuando entra el modo de ahorro critico.
    const bool fullHorizon = !system->isLowBattery();
    AmaneSerUI::drawBrandmark(canvas, AmaneSerUI::CX, AmaneSerUI::Y_PHI_MAJOR,
                              true, fullHorizon, fullHorizon);
}

void AppNexo::draw(M5Canvas* canvas) {
    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    if (appList.empty()) return;

    drawCrown(canvas);
    drawCenter(canvas);

    // Nexo no usa drawAppFrame: su corona ocupa justamente el anillo donde el
    // resto de apps escribe su titulo y su pista. La propia corona es la
    // affordance, y el nombre seleccionado ya esta en el centro.
}

void AppNexo::onExit() { gestures.reset(); }

void AppNexo::onButtonB() { openSelected(); }
