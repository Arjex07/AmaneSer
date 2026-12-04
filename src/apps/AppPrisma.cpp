#include "apps/AppPrisma.h"

AppPrisma::AppPrisma(SystemCore* sys) : system(sys), qrReady(false) {}

void AppPrisma::onEnter() {
    // La vCard anterior forzaba 57x57 módulos y cada módulo medía apenas 5 px.
    // Un enlace corto permite versión 3 (29x29), suficiente para llevar a una
    // ficha web actualizable sin volver a compilar el reloj.
    qrPayload = "https://raizcircularconsultores.com";
    qrReady = qrcode_initText(&qrcode, qrcodeBytes, 3, ECC_MEDIUM,
                              qrPayload.c_str()) == 0;
    if (!qrReady) {
        qrReady = qrcode_initText(&qrcode, qrcodeBytes, 4, ECC_MEDIUM,
                                  qrPayload.c_str()) == 0;
    }

    // Un peldano por encima del brillo normal: el QR tiene que poder leerlo una
    // camara. No se sube al 100 %, que sobreexpone y genera halo blanco.
    brightnessBeforeEntry = system->getBrightness();
    system->setBrightness(AmaneSerUI::BRIGHT_CAPTURE);
    Serial.printf("[Prisma] QR ready=%d version=%u size=%u payload=%u\n",
                  qrReady, qrReady ? qrcode.version : 0,
                  qrReady ? qrcode.size : 0,
                  static_cast<unsigned>(qrPayload.length()));
}

void AppPrisma::update() {
    // Prisma es estática en su renderizado, se apoya en el SystemCore para volver al Nexo o activar el atajo
}

void AppPrisma::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));

    if (!qrReady || qrcode.size == 0) {
        AmaneSerUI::drawSensorError(canvas, "QR", "NO DISPONIBLE");
        AmaneSerUI::drawAppFrame(canvas, "PRISMA", "A PARA VOLVER",
                                 AmaneSerUI::color(PaletteColor::Danger));
        return;
    }

    // ISO/IEC 18004 requiere una zona blanca de cuatro modulos. Se incluye en
    // el calculo antes de elegir el tamano entero de modulo para evitar bordes
    // fraccionarios. V3 produce modulos de 7x7 px en el display real.
    constexpr int quietModules = 4;
    constexpr int maxBox = AmaneSerUI::Y_PHI_MAJOR;
    const int totalModules = qrcode.size + quietModules * 2;
    const int moduleSize = maxBox / totalModules;
    const int boxSize = totalModules * moduleSize;
    const int boxX = AmaneSerUI::CX - boxSize / 2;
    const int boxY = AmaneSerUI::CY - boxSize / 2;
    const int matrixX = boxX + quietModules * moduleSize;
    const int matrixY = boxY + quietModules * moduleSize;
    canvas->fillRoundRect(boxX, boxY, boxSize, boxSize, AmaneSerUI::R_MICRO,
                          AmaneSerUI::color(PaletteColor::OnSurface));

    for (uint8_t y = 0; y < qrcode.size; y++) {
        for (uint8_t x = 0; x < qrcode.size; x++) {
            if (qrcode_getModule(&qrcode, x, y)) {
                canvas->fillRect(matrixX + x * moduleSize,
                                 matrixY + y * moduleSize, moduleSize,
                                 moduleSize,
                                 AmaneSerUI::color(PaletteColor::Surface));
            }
        }
    }

    // El logotipo ya no tapa modulos: la correccion de errores queda completa
    // para reflejos, enfoque y curvatura optica del cristal.
    AmaneSerUI::drawAppFrame(canvas, "PRISMA",
                             "ESCANEA PARA ABRIR",
                             AmaneSerUI::color(PaletteColor::Accent));
}

void AppPrisma::onExit() {
    // Se devuelve el brillo que habia, no una constante repetida aqui.
    system->setBrightness(brightnessBeforeEntry);
}
