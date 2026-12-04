#pragma once
#include "AppBase.h"
#include "SystemCore.h"
#include <vector>
#include <string>

/*
 * AppNexo (0): El menú principal o "Launcher".
 * Se encarga de mostrar la ruleta de aplicaciones y gestionar las transiciones.
 */
class AppNexo : public AppBase {
private:
    SystemCore* system;
    
    // Lista de punteros a las otras aplicaciones registradas
    std::vector<AppBase*> appList;
    std::vector<std::string> appNames;
    std::vector<int> appIds;
    
    int selectedIndex;

    // Gestos: la maquina compartida sustituye a los umbrales propios que
    // tenia cada app.
    AmaneSerUI::GestureTracker gestures;
    bool wasTracking;
    bool rotatedDuringDrag;
    float markerAngle;
    bool markerReady;

    float angleForIndex(int index) const;
    void selectIndex(int index);
    void openSelected();
    int indexAtPoint(int x, int y) const;
    void drawCrown(M5Canvas* canvas);
    void drawCenter(M5Canvas* canvas);

public:
    AppNexo(SystemCore* sys);
    
    // Permite registrar apps en el menú dinámicamente
    void registerApp(AppBase* app, std::string name, int iconId);
    
    void onEnter() override;
    void update() override;
    void draw(M5Canvas* canvas) override;
    void onExit() override;
    void onButtonB() override;
};
