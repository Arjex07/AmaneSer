#pragma once
#include "AppBase.h"
#include "SystemCore.h"
#include <qrcode.h>
#include <string>

/*
 * AppPrisma (7): Tarjeta Digital / vCard.
 * Renderiza un QR web de baja densidad, con zona de silencio reglamentaria,
 * optimizado para cámaras de teléfono sobre la pantalla AMOLED.
 */
class AppPrisma : public AppBase {
private:
    SystemCore* system;
    QRCode qrcode;
    
    uint8_t qrcodeBytes[256];
    
    std::string qrPayload;
    bool qrReady;
    // Se guarda el brillo que habia al entrar en vez de restaurar un numero
    // escrito a mano: ese numero vivia en otro fichero y se quedaba obsoleto en
    // cuanto cambiaba el brillo normal del reloj.
    uint8_t brightnessBeforeEntry;

public:
    AppPrisma(SystemCore* sys);
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
};
