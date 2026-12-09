#include <Arduino.h>
#include <esp_task_wdt.h>
#include "SystemCore.h"
#include "apps/AppNexo.h"
#include "apps/AppAlba.h"
#include "apps/AppOrbita.h"
#include "apps/AppMeditar.h"
#include "apps/AppRespirar.h"
#include "apps/AppEstela.h"
#include "apps/AppFlujo.h"
#include "apps/AppRuleta.h"
#include "apps/AppNadir.h"
#include "apps/AppAire.h"
#include "apps/AppSistema.h"

#ifdef AMANESER_ENABLE_PRISMA
#include "apps/AppPrisma.h"
#endif

#ifdef AMANESER_ENABLE_PC_APPS
#include "apps/AppOnda.h"
#include "apps/AppFugaz.h"
#endif

SystemCore amaneserOS;

#ifdef AMANESER_TEST_PATTERN
class AppCarta : public AppBase {
public:
    void onEnter() override {}
    void update() override {}
    void draw(M5Canvas* canvas) override { AmaneSerUI::drawTestPattern(canvas); }
    void onExit() override {}
};
AppCarta* appCarta;
#endif

// Punteros Globales
AppNexo* appNexo;
AppAlba* appAlba;
AppOrbita* appOrbita;
AppMeditar* appMeditar;
AppRespirar* appRespirar;
AppEstela* appEstela;
AppFlujo* appFlujo;
AppRuleta* appRuleta;
AppNadir* appNadir;
AppAire* appAire;
AppSistema* appSistema;
#ifdef AMANESER_ENABLE_PRISMA
AppPrisma* appPrisma;
#endif

#ifdef AMANESER_ENABLE_PC_APPS
AppOnda* appOnda;
AppFugaz* appFugaz;
#endif

void setup() {
    amaneserOS.begin();

    // 1. Instanciacion en Heap
    appNexo = new AppNexo(&amaneserOS);
    appAlba = new AppAlba(&amaneserOS);
    appOrbita = new AppOrbita(&amaneserOS);
    appMeditar = new AppMeditar(&amaneserOS);
    appRespirar = new AppRespirar(&amaneserOS);
    appEstela = new AppEstela(&amaneserOS);
    appFlujo = new AppFlujo(&amaneserOS);
    appRuleta = new AppRuleta(&amaneserOS);
    appNadir = new AppNadir(&amaneserOS);
    appAire = new AppAire(&amaneserOS);
    appSistema = new AppSistema(&amaneserOS);
#ifdef AMANESER_ENABLE_PRISMA
    appPrisma = new AppPrisma(&amaneserOS);
#endif

#ifdef AMANESER_ENABLE_PC_APPS
    appOnda = new AppOnda(&amaneserOS);
    appFugaz = new AppFugaz(&amaneserOS);
#endif

    // 2. Registro explicito de los 10 puestos de la Corona de Nexo (36 grados/app)
    appNexo->registerApp(appAlba, "ALBA", 1);
    appNexo->registerApp(appOrbita, "ORBITA", 2);
    appNexo->registerApp(appMeditar, "MEDITAR", 11);
    appNexo->registerApp(appRespirar, "RESPIRAR", 12);
    appNexo->registerApp(appEstela, "ESTELA", 4);
    appNexo->registerApp(appFlujo, "FLUJO", 9);
    appNexo->registerApp(appRuleta, "RULETA", 13);
    appNexo->registerApp(appNadir, "NADIR", 3);
    appNexo->registerApp(appAire, "AIRE", 8);
    appNexo->registerApp(appSistema, "SISTEMA", 10);

    // 3. Apps Globales (Nexo en Boton A) y Alarma en fondo
#ifdef AMANESER_ENABLE_PRISMA
    amaneserOS.setGlobalApps(appNexo, appPrisma);
#else
    amaneserOS.setGlobalApps(appNexo, nullptr);
#endif
    amaneserOS.registerBackgroundApp(appAlba);
    amaneserOS.registerBackgroundApp(appOrbita);

    // 4. Arranque de sistema
#ifdef AMANESER_TEST_PATTERN
    appCarta = new AppCarta();
    amaneserOS.switchApp(appCarta);
#else
    amaneserOS.switchApp(appNexo);
#endif

    esp_task_wdt_init(60, true);
    esp_task_wdt_add(nullptr);
}

void loop() {
    esp_task_wdt_reset();
    amaneserOS.loop();
    delay(5);
}
