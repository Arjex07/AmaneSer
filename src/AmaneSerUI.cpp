#include "AmaneSerUI.h"

#include <math.h>
#include <string.h>

// Jost*, la revival libre de Futura. Cada rol usa su tamano nativo, generado
// por tools/make_font.py: antes el rol Display escalaba una fuente 3,7x y se
// veia pixelado.
#include "fonts/Jost_Display.h"
#include "fonts/Jost_Numeric.h"
#include "fonts/Jost_Title.h"
#include "fonts/Jost_Label.h"
#include "fonts/Jost_Caption.h"
#include "fonts/Jost_Hero.h"
#include "fonts/JostVlwCaption.h"
#include "fonts/JostVlwHero.h"
#include "fonts/JostVlwDisplay.h"
#include "fonts/JostVlwLabel.h"
#include "fonts/JostVlwNumeric.h"
#include "fonts/JostVlwTitle.h"

namespace AmaneSerUI {
namespace {

bool monochromeEnabled = false;

// Color clave del compositor. Tiene que ser NEGRO, no un color inventado.
//
// Con magenta (0xF81F) el razonamiento era "no esta en la paleta, asi que sirve
// sobre cualquier fondo". En la practica es al reves: todo lo que se dibuja con
// suavizado —drawWideLine, fillSmoothCircle— mezcla su color con el del fondo
// del sprite, y esas mezclas NO son exactamente la clave, asi que no se
// vuelven transparentes: se pintan. La franja del amanecer salia con un halo
// rosa (#C21843, #D61082...) visible en el reloj.
//
// Con negro, las mezclas de borde tienden al negro, que es exactamente el fondo
// real sobre el que se componen estas capas. Y un pixel negro que se vuelva
// transparente da igual: debajo tambien hay negro.
constexpr uint16_t KEY_COLOR = 0x0000;

// Coste de volcar las capas cacheadas, acumulado por fotograma. Un volcado con
// color clave compara pixel a pixel, asi que no es un blit barato: hay que
// poder ver cuanto cuesta en vez de suponerlo.
uint32_t layerMicros = 0;

uint16_t rgb(uint8_t red, uint8_t green, uint8_t blue) {
    if (monochromeEnabled) {
        const uint8_t gray = static_cast<uint8_t>(
            (static_cast<uint16_t>(red) * 30U +
             static_cast<uint16_t>(green) * 59U +
             static_cast<uint16_t>(blue) * 11U) /
            100U);
        red = green = blue = gray;
    }
    return M5.Display.color565(red, green, blue);
}

struct RoleStyle {
    const lgfx::IFont* font;
    int height;
    float tracking;
};

// Fuentes suavizadas.
//
// El formato Adafruit guarda un bit por pixel: el contorno del glifo es duro y
// en diagonal se escalona. VLW guarda un byte de cobertura, y LovyanGFX funde
// el borde con lo que haya debajo. Comprobado en lgfx_fonts.cpp: con un sprite
// legible, sin paleta y fondo transparente entra por la rama de mezcla alfa
// contra el destino, no contra un color base fijo, asi que el borde tambien
// sale bien sobre los chips de Alba o las tarjetas de Sistema.
//
// Mismo cuerpo y MISMOS AVANCES que las Adafruit —verificado glifo a glifo en
// los cinco roles—, asi que no se mueve ni un encaje: lo unico que cambia es el
// borde. Cuestan 180 KB de flash.
//
// El PointerWrapper tiene que sobrevivir a la fuente: VLWfont guarda el puntero
// en _fontData y relee de ahi el mapa de cada glifo al dibujarlo. Los mapas se
// quedan en flash; a PSRAM solo van ~9 bytes de metrica por glifo.
struct AntialiasedFont {
    lgfx::PointerWrapper data;
    lgfx::VLWfont font;
    bool tried = false;
    bool ready = false;
};
AntialiasedFont antialiased[6];

const lgfx::IFont* antialiasedFont(TextRole role) {
    const int index = static_cast<int>(role);
    AntialiasedFont& slot = antialiased[index];
    if (!slot.tried) {
        slot.tried = true;
        static const uint8_t* const blobs[6] = {
            JostVlwHero, JostVlwDisplay, JostVlwNumeric, JostVlwTitle,
            JostVlwLabel, JostVlwCaption};
        static const uint32_t sizes[6] = {
            sizeof(JostVlwHero), sizeof(JostVlwDisplay),
            sizeof(JostVlwNumeric), sizeof(JostVlwTitle),
            sizeof(JostVlwLabel), sizeof(JostVlwCaption)};
        slot.data.set(blobs[index], sizes[index]);
        slot.ready = slot.font.loadFont(&slot.data);
    }
    return slot.ready ? static_cast<const lgfx::IFont*>(&slot.font) : nullptr;
}

RoleStyle roleStyle(TextRole role) {
    // Si la carga de la VLW fallara —PSRAM agotada— se sigue con la Adafruit
    // del mismo cuerpo: se pierde el suavizado, no el texto.
    const lgfx::IFont* smooth = antialiasedFont(role);
    switch (role) {
        case TextRole::Hero:
            return {smooth ? smooth : &Jost_Hero, TEXT_HERO, 3.4f};
        case TextRole::Display:
            return {smooth ? smooth : &Jost_Display, TEXT_DISPLAY, 2.1f};
        case TextRole::Numeric:
            return {smooth ? smooth : &Jost_Numeric, TEXT_NUMERIC, 1.6f};
        case TextRole::Title:
            return {smooth ? smooth : &Jost_Title, TEXT_TITLE, 1.8f};
        case TextRole::Label:
            return {smooth ? smooth : &Jost_Label, TEXT_LABEL, 1.2f};
        case TextRole::Caption:
            return {smooth ? smooth : &Jost_Caption, TEXT_CAPTION, 0.8f};
    }
    return {smooth ? smooth : &Jost_Label, TEXT_LABEL, 1.0f};
}

// El multiplicador sale de la altura real de la fuente, no de una constante
// escrita a mano. Asi el rol conserva su tamano aunque se cambie de fuente.
void applyRole(M5Canvas* canvas, TextRole role) {
    const RoleStyle style = roleStyle(role);
    canvas->setFont(style.font);
    canvas->setTextSize(1.0f);
    const int base = canvas->fontHeight();
    canvas->setTextSize(base > 0 ? static_cast<float>(style.height) / base
                                 : 1.0f);
    canvas->setTextDatum(middle_center);
}

// ---------------------------------------------------------------------------
// Cache del anillo de chrome
// El texto curvo compone glifo a glifo rotando un sprite por caracter. Hacerlo
// en cada fotograma costaba ~1100 rotaciones por segundo con una pista larga.
// Los rotulos solo cambian cuando cambia el estado, asi que se componen una vez
// en una capa con transparencia y se reutilizan.
// ---------------------------------------------------------------------------
M5Canvas* chromeLayer = nullptr;
bool chromeUnavailable = false;
char cachedTitle[32] = {0};
char cachedHint[80] = {0};
uint16_t cachedHintColor = 0;
bool cachedMono = false;
bool cacheValid = false;

M5Canvas* ensureChromeLayer(M5Canvas* parent) {
    if (chromeLayer || chromeUnavailable) return chromeLayer;
    M5Canvas* candidate = new M5Canvas(parent);
    candidate->setPsram(true);
    candidate->setColorDepth(16);
    if (candidate->createSprite(WIDTH, HEIGHT) == nullptr) {
        Serial.println("[UI] Sin PSRAM para la capa de chrome");
        delete candidate;
        chromeUnavailable = true;
        return nullptr;
    }
    chromeLayer = candidate;
    return chromeLayer;
}

bool sameAs(const char* cached, const char* value) {
    if (value == nullptr) return cached[0] == '\0';
    return strcmp(cached, value) == 0;
}

void store(char* cached, size_t size, const char* value) {
    if (value == nullptr) {
        cached[0] = '\0';
        return;
    }
    strncpy(cached, value, size - 1);
    cached[size - 1] = '\0';
}

}  // namespace

void setMonochrome(bool enabled) {
    if (monochromeEnabled != enabled) cacheValid = false;
    monochromeEnabled = enabled;
}


bool isMonochrome() { return monochromeEnabled; }

uint16_t color(PaletteColor role) {
    switch (role) {
        case PaletteColor::Surface: return rgb(0, 0, 0);
        case PaletteColor::SurfaceRaised: return rgb(18, 22, 36);
        case PaletteColor::Structure: return rgb(75, 0, 130);
        case PaletteColor::OnSurface: return rgb(255, 255, 255);
        case PaletteColor::OnSurfaceDim: return rgb(119, 136, 153);
        case PaletteColor::Accent: return rgb(115, 194, 251);
        case PaletteColor::Highlight: return rgb(255, 215, 0);
        case PaletteColor::Danger: return rgb(242, 0, 0);
        case PaletteColor::Success: return rgb(29, 185, 84);
        case PaletteColor::Ember: return rgb(173, 32, 4);
    }
    return rgb(255, 255, 255);
}

uint16_t dim(uint16_t value, uint8_t amount) {
    uint8_t red = ((value >> 11) & 0x1F) * 255 / 31;
    uint8_t green = ((value >> 5) & 0x3F) * 255 / 63;
    uint8_t blue = (value & 0x1F) * 255 / 31;
    red = static_cast<uint16_t>(red) * amount / 255;
    green = static_cast<uint16_t>(green) * amount / 255;
    blue = static_cast<uint16_t>(blue) * amount / 255;
    return M5.Display.color565(red, green, blue);
}

uint16_t blend(uint16_t from, uint16_t to, float t) {
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    // Se expande cada canal a ocho bits antes de mezclar. Interpolar sobre el
    // valor RGB565 empaquetado mezclaria los canales entre si y daria saltos de
    // tono en vez de una transicion.
    const int32_t fromRed = ((from >> 11) & 0x1F) * 255 / 31;
    const int32_t fromGreen = ((from >> 5) & 0x3F) * 255 / 63;
    const int32_t fromBlue = (from & 0x1F) * 255 / 31;
    const int32_t toRed = ((to >> 11) & 0x1F) * 255 / 31;
    const int32_t toGreen = ((to >> 5) & 0x3F) * 255 / 63;
    const int32_t toBlue = (to & 0x1F) * 255 / 31;
    // color() ya paso por rgb(), asi que el modo monocromo viene aplicado en los
    // dos extremos: mezclarlos aqui lo conserva sin volver a convertir.
    return M5.Display.color565(
        static_cast<uint8_t>(fromRed + (toRed - fromRed) * t),
        static_cast<uint8_t>(fromGreen + (toGreen - fromGreen) * t),
        static_cast<uint8_t>(fromBlue + (toBlue - fromBlue) * t));
}

float approach(float current, float target, float factor) {
    const float delta = target - current;
    if (fabsf(delta) < 0.001f) return target;
    return current + delta * factor;
}

// ===========================================================================
// GESTOS
// ===========================================================================

void GestureTracker::reset() { tracking = false; }

void GestureTracker::anchor() {
    startX = lastX;
    startY = lastY;
    // Y el temporizador de HOLD: tras reanclar, quedarse quieto no debe
    // disparar una repeticion heredada del tramo anterior del arrastre.
    nextRepeatAt = millis() + HOLD_DELAY_MS;
    pressedAt = 0;
    nextRepeatAt = 0;
}

Gesture GestureTracker::update() {
    Gesture result;
    const auto touch = M5.Touch.getDetail();

    if (touch.isPressed()) {
        if (!tracking) {
            tracking = true;
            startX = lastX = touch.x;
            startY = lastY = touch.y;
            pressedAt = millis();
            nextRepeatAt = pressedAt + HOLD_DELAY_MS;
        } else {
            lastX = touch.x;
            lastY = touch.y;
        }
        // HOLD solo si el dedo no se ha movido: un arrastre es otra cosa, y
        // emitirlo durante un deslizamiento dispararia acciones sin querer.
        const bool still = abs(lastX - startX) <= TAP_TOLERANCE &&
                           abs(lastY - startY) <= TAP_TOLERANCE;
        if (still && static_cast<int32_t>(millis() - nextRepeatAt) >= 0) {
            nextRepeatAt = millis() + HOLD_REPEAT_MS;
            result.kind = Gesture::Kind::HOLD;
            result.x = lastX;
            result.y = lastY;
        }
        return result;
    }

    if (!tracking) return result;
    tracking = false;

    // Si ya hubo repeticiones, soltar no cuenta ademas como toque: seria un
    // paso de mas al final de cada ajuste sostenido.
    const bool repeated = nextRepeatAt != pressedAt + HOLD_DELAY_MS;

    const int deltaX = lastX - startX;
    const int deltaY = lastY - startY;
    result.x = lastX;
    result.y = lastY;
    result.dx = deltaX;
    result.dy = deltaY;

    const int spanX = abs(deltaX);
    const int spanY = abs(deltaY);
    if (spanX <= TAP_TOLERANCE && spanY <= TAP_TOLERANCE) {
        if (!repeated) result.kind = Gesture::Kind::TAP;
    } else if (spanX >= spanY) {
        // Eje dominante: un gesto diagonal nunca dispara dos acciones.
        if (spanX >= SWIPE_THRESHOLD) {
            result.kind = deltaX > 0 ? Gesture::Kind::SWIPE_RIGHT
                                     : Gesture::Kind::SWIPE_LEFT;
        }
    } else if (spanY >= SWIPE_THRESHOLD) {
        result.kind = deltaY > 0 ? Gesture::Kind::SWIPE_DOWN
                                 : Gesture::Kind::SWIPE_UP;
    }
    return result;
}

bool hitCircle(int touchX, int touchY, int centerX, int centerY, int radius) {
    const int deltaX = touchX - centerX;
    const int deltaY = touchY - centerY;
    // 44 px es el objetivo tactil minimo: el area de impacto puede ser mayor
    // que el circulo dibujado, y para iconos pequenos debe serlo.
    const int reach = max(radius, 22);
    return deltaX * deltaX + deltaY * deltaY <= reach * reach;
}

bool hitRow(int touchY, int y, int height) {
    const int centerY = y + height / 2;
    const int reach = max(height, 44) / 2;
    return abs(touchY - centerY) <= reach;
}

bool hitBox(int touchX, int touchY, int x, int y, int width, int height) {
    const int reachX = max(width, 44) / 2;
    const int reachY = max(height, 44) / 2;
    return abs(touchX - (x + width / 2)) <= reachX &&
           abs(touchY - (y + height / 2)) <= reachY;
}

// ===========================================================================
// TIPOGRAFIA
// ===========================================================================

int chordWidth(int y) {
    // Radio del area de contenido: por dentro del anillo de chrome.
    constexpr int radius = R_CHROME - TEXT_LABEL;
    const int dy = abs(y - CY);
    if (dy >= radius) return 0;
    return 2 * static_cast<int>(sqrtf(static_cast<float>(radius) * radius -
                                      static_cast<float>(dy) * dy));
}

// Encoge el rol si el texto no cabe en la cuerda de su altura. Devuelve el
// factor aplicado.
namespace {
// Ajusta el texto al ancho disponible bajando de ROL, no escalando.
//
// setTextSize con un factor fraccionario reescala el mapa de bits por vecino
// mas proximo: los bordes de los glifos se rompen y el texto se ve dentado.
// Los cinco roles, en cambio, son tamanos nativos generados por
// tools/make_font.py, asi que cambiar de rol deja el texto perfectamente
// nitido. Se baja peldano a peldano hasta que quepa.
//
// Solo si ni el rol mas pequeno cabe se recurre al escalado, que es lo menos
// malo frente a desbordar la pantalla.
//
// Devuelve cuanto ha encogido el texto respecto del rol pedido, que es lo que
// necesita el interletrado de drawTextTracked.
float fitToChord(M5Canvas* canvas, const char* text, int y, TextRole role,
                 float extra, int maxWidth = 0) {
    int available = chordWidth(y);
    if (maxWidth > 0 && maxWidth < available) available = maxWidth;
    if (available <= 0) return 1.0f;
    if (canvas->textWidth(text) + extra <= available) return 1.0f;

    const int requested = roleStyle(role).height;
    int step = static_cast<int>(role);
    while (step < static_cast<int>(TextRole::Caption)) {
        ++step;
        const TextRole smaller = static_cast<TextRole>(step);
        applyRole(canvas, smaller);
        if (canvas->textWidth(text) + extra <= available) {
            return static_cast<float>(roleStyle(smaller).height) / requested;
        }
    }

    const float width = canvas->textWidth(text) + extra;
    const float shrink = available / width;
    canvas->setTextSize(canvas->getTextSizeX() * shrink);
    return shrink * roleStyle(TextRole::Caption).height / requested;
}
}  // namespace

void drawText(M5Canvas* canvas, const char* text, int x, int y, TextRole role,
              uint16_t textColor, int maxWidth) {
    if (!canvas || !text || !text[0]) return;
    applyRole(canvas, role);
    fitToChord(canvas, text, y, role, 0.0f, maxWidth);
    canvas->setTextColor(textColor);
    canvas->drawString(text, x, y);
}

void drawTextScaled(M5Canvas* canvas, const char* text, int x, int y,
                    TextRole role, float scale, uint16_t textColor) {
    if (!canvas || !text || !text[0]) return;
    applyRole(canvas, role);
    canvas->setTextSize(scale);
    canvas->setTextColor(textColor);
    canvas->drawString(text, x, y);
    canvas->setTextSize(1.0f);
}

void drawTextTracked(M5Canvas* canvas, const char* text, int x, int y,
                     TextRole role, uint16_t textColor) {
    if (!canvas || !text || !text[0]) return;
    float tracking = roleStyle(role).tracking;
    applyRole(canvas, role);
    const size_t length = strlen(text);
    tracking *= fitToChord(canvas, text, y, role,
                           tracking * max(0, static_cast<int>(length) - 1));
    canvas->setTextColor(textColor);
    float totalWidth = tracking * max(0, static_cast<int>(length) - 1);
    for (size_t i = 0; i < length; ++i) {
        const char glyph[2] = {text[i], '\0'};
        totalWidth += canvas->textWidth(glyph);
    }

    float cursor = x - totalWidth * 0.5f;
    canvas->setTextDatum(middle_left);
    for (size_t i = 0; i < length; ++i) {
        const char glyph[2] = {text[i], '\0'};
        canvas->drawString(glyph, static_cast<int>(cursor), y);
        cursor += canvas->textWidth(glyph) + tracking;
    }
    canvas->setTextDatum(middle_center);
}

void drawTextCurved(M5Canvas* canvas, const char* text, float radius,
                    float centerAngle, TextRole role, uint16_t textColor,
                    bool top, float maxArc) {
    const RoleStyle style = roleStyle(role);
    applyRole(canvas, role);
    const float size = canvas->getTextSizeX();
    drawCurvedText(canvas, text, radius, centerAngle, style.font, size,
                   textColor, top, style.tracking, maxArc);
}

// ===========================================================================
// PRIMITIVAS DE PANTALLA
// ===========================================================================

void drawAppFrame(M5Canvas* canvas, const char* title, const char* hint,
                  uint16_t hintColor) {
    if (!canvas) return;

    M5Canvas* layer = ensureChromeLayer(canvas);
    if (!layer) {
        // Sin PSRAM se compone directamente. Cuesta mas, pero la interfaz
        // nunca se queda sin sus rotulos.
        if (title) {
            drawTextCurved(canvas, title, R_CHROME, -M_PI_2, TextRole::Label,
                           color(PaletteColor::OnSurfaceDim), true,
                           arcRadians(ARC_MARK));
        }
        if (hint) {
            drawTextCurved(canvas, hint, R_CHROME, M_PI_2, TextRole::Label,
                           hintColor, false, arcRadians(ARC_TITLE));
        }
        return;
    }

    if (!cacheValid || cachedHintColor != hintColor ||
        cachedMono != monochromeEnabled || !sameAs(cachedTitle, title) ||
        !sameAs(cachedHint, hint)) {
        store(cachedTitle, sizeof(cachedTitle), title);
        store(cachedHint, sizeof(cachedHint), hint);
        cachedHintColor = hintColor;
        cachedMono = monochromeEnabled;
        cacheValid = true;

        layer->fillSprite(KEY_COLOR);
        if (title) {
            drawTextCurved(layer, title, R_CHROME, -M_PI_2, TextRole::Label,
                           color(PaletteColor::OnSurfaceDim), true,
                           arcRadians(ARC_MARK));
        }
        if (hint) {
            drawTextCurved(layer, hint, R_CHROME, M_PI_2, TextRole::Label,
                           hintColor, false, arcRadians(ARC_TITLE));
        }
    }

    // Volcar los 424 KB de la capa entera para componer dos rotulos costaba
    // 20 ms por fotograma —medidos en el reloj— en diez de las once apps. Pero
    // el texto curvo solo ocupa dos bandas: 15 KB arriba y 37 KB abajo. El
    // resto de la capa es color clave, es decir, 372 KB de comparar para no
    // pintar nada.
    //
    // LGFXBase::pushImage recorta el rectangulo ANTES de leer la fuente
    // (ajusta src_x32/src_y y solo entonces llama a writeImage), asi que acotar
    // el destino ahorra el trabajo de verdad y no solo la escritura.
    //
    // Las bandas se derivan del radio y del presupuesto angular: si cambian
    // R_CHROME, ARC_MARK o ARC_TITLE, se mueven solas.
    static const struct Bands {
        int titleY, titleH, titleHalf;
        int hintY, hintH, hintHalf;
        Bands() {
            const float titleHalfArc = arcRadians(ARC_MARK) * 0.5f;
            const float hintHalfArc = arcRadians(ARC_TITLE) * 0.5f;
            const int pad = TEXT_LABEL;  // holgura para el alto del glifo
            titleHalf = static_cast<int>(R_CHROME * sinf(titleHalfArc)) + pad;
            titleY = CY - R_CHROME - pad;
            titleH = (CY - static_cast<int>(R_CHROME * cosf(titleHalfArc))) +
                     pad - titleY;
            hintHalf = static_cast<int>(R_CHROME * sinf(hintHalfArc)) + pad;
            hintY = CY + static_cast<int>(R_CHROME * cosf(hintHalfArc)) - pad;
            hintH = (CY + R_CHROME + pad) - hintY;
        }
    } bands;

    const uint32_t chromeStartedAt = micros();
    canvas->setClipRect(CX - bands.titleHalf, bands.titleY,
                        bands.titleHalf * 2, bands.titleH);
    layer->pushSprite(canvas, 0, 0, KEY_COLOR);
    canvas->setClipRect(CX - bands.hintHalf, bands.hintY,
                        bands.hintHalf * 2, bands.hintH);
    layer->pushSprite(canvas, 0, 0, KEY_COLOR);
    canvas->clearClipRect();
    layerMicros += micros() - chromeStartedAt;
}

void drawSensorError(M5Canvas* canvas, const char* sensor, const char* detail) {
    const uint16_t danger = color(PaletteColor::Danger);
    drawSmoothRing(canvas, CX, CY, R_CONTROL, STROKE_STRONG, danger,
                   color(PaletteColor::Surface));
    drawText(canvas, sensor, CX, CY - R_MICRO / 2, TextRole::Title, danger);
    drawText(canvas, detail, CX, CY + R_DETAIL, TextRole::Label,
             color(PaletteColor::OnSurface));
}

namespace {
// Composicion del isotipo. Son ~370 llamadas de dibujo, asi que no puede
// rehacerse en cada fotograma: la publica lo cachea.
void renderBrandmark(M5Canvas* canvas, int x, int horizonY, bool withWordmark,
                     bool leftActive, bool rightActive) {
    if (!canvas) return;

    // Radio del circulo del horizonte. Su centro queda muy por debajo de la
    // pantalla, y de ahi la curvatura sutil de "orbita" que pide la guia.
    constexpr float HORIZON_RADIUS = BRAND_HORIZON_RADIUS;
    auto curveOffset = [](int dx) {
        return HORIZON_RADIUS - sqrtf(HORIZON_RADIUS * HORIZON_RADIUS -
                                      static_cast<float>(dx) * dx);
    };

    // Semicirculo superior, oro continuo y sin bordes, con la cuerda en la cima
    // del arco.
    const uint16_t sun = color(PaletteColor::Highlight);
    canvas->fillArc(x, horizonY, BRAND_SUN_RADIUS, 0, 180, 360, sun);

    // El sol es un semicirculo y el horizonte un arco: dos curvas distintas no
    // coinciden. Prolongar el oro columna a columna hasta la curva hace que el
    // borde inferior del sol SEA el horizonte. Sin esto, de dx=60 hacia afuera
    // el arco caia por debajo de la cuerda y dejaba a la vista una cuna negra y
    // el corte recto del semicirculo.
    for (int dx = -BRAND_SUN_RADIUS; dx <= BRAND_SUN_RADIUS; ++dx) {
        const int depth = static_cast<int>(ceilf(curveOffset(dx)));
        if (depth > 0) canvas->fillRect(x + dx, horizonY, 1, depth, sun);
    }

    // La franja del amanecer: tiras finas que siguen la curva, se apagan y se
    // estrechan hacia abajo. Con tres tiras gruesas se veian los escalones y
    // los extremos se cortaban en seco; siete tiras estrechas que van
    // encogiendo dan un degradado continuo y una forma de lente que se
    // desvanece por los lados. Nunca pasa de la anchura del sol, para no restar
    // lectura a los extremos del horizonte, que llevan el estado.
    constexpr int BAND_STRIPS = 7;
    constexpr int BAND_STEP = R_TOUCH / BAND_STRIPS;   // 3 px por tira
    const uint16_t ember = color(PaletteColor::Ember);
    for (int strip = 0; strip < BAND_STRIPS; ++strip) {
        const float fade = 1.0f - static_cast<float>(strip) / BAND_STRIPS;
        const uint16_t tone = dim(ember, static_cast<uint8_t>(255 * fade * fade));
        const int half = static_cast<int>(
            BRAND_SUN_RADIUS * (1.0f - 0.60f * strip / (BAND_STRIPS - 1)));
        const float top = strip * BAND_STEP + BAND_STEP * 0.5f;
        int previousX = x - half;
        float previousY = horizonY + curveOffset(-half) + top;
        for (int i = 1; i <= 24; ++i) {
            const int dx = -half + (2 * half * i) / 24;
            const int px = x + dx;
            const float py = horizonY + curveOffset(dx) + top;
            canvas->drawWideLine(previousX, previousY, px, py, BAND_STEP + 1,
                                 tone);
            previousX = px;
            previousY = py;
        }
    }

    // Horizonte: arco fino que corta la base del sol y se afila en los
    // extremos. Los tramos que sobresalen del sol llevan el estado.
    const uint16_t accent = color(PaletteColor::Accent);
    const uint16_t faded = dim(accent, 45);
    constexpr int SEGMENTS = 24;
    int previousX = x - BRAND_HORIZON_HALF;
    float previousY = horizonY + curveOffset(-BRAND_HORIZON_HALF);
    for (int i = 1; i <= SEGMENTS; ++i) {
        const int dx = -BRAND_HORIZON_HALF +
                       (2 * BRAND_HORIZON_HALF * i) / SEGMENTS;
        const int px = x + dx;
        const float py = horizonY + curveOffset(dx);
        const float taper =
            1.0f - fabsf(static_cast<float>(dx)) / BRAND_HORIZON_HALF;
        // El tramo central es la marca y siempre esta encendido.
        const int middle = (dx + previousX - x) / 2;
        uint16_t segment = accent;
        if (middle < -BRAND_SUN_RADIUS) segment = leftActive ? accent : faded;
        else if (middle > BRAND_SUN_RADIUS) segment = rightActive ? accent : faded;
        canvas->drawWideLine(previousX, previousY, px, py,
                             1.0f + taper * (STROKE_STRONG - 1), segment);
        previousX = px;
        previousY = py;
    }

    if (!withWordmark) return;

    // Por applyRole, no fijando la fuente a mano.
    //
    // Aqui habia un setFont(&Jost_Title) escrito directamente, que se saltaba
    // la tabla de roles. Cuando los cinco roles pasaron a fuentes VLW
    // suavizadas, este rotulo se quedo solo, en el formato de 1 bit: era el
    // unico texto del reloj con el contorno escalonado, y al lado del resto
    // parecia que el logotipo hubiera perdido calidad.
    applyRole(canvas, TextRole::Title);
    canvas->setTextColor(color(PaletteColor::OnSurface));
    // El arco baja hasta 17 px en los extremos: la palabra deja un peldano de
    // aire por debajo de ese punto, no del centro del horizonte.
    canvas->drawString("AmaneSer", x, horizonY + R_CONTROL + R_MICRO);
}

// Caja del isotipo, con margen para el trazo del horizonte y la palabra.
constexpr int BRAND_W = BRAND_HORIZON_HALF * 2 + STROKE_HEAVY * 2;
constexpr int BRAND_H = BRAND_SUN_RADIUS + R_CONTROL + R_MICRO + TEXT_TITLE;
constexpr int BRAND_LOCAL_X = BRAND_W / 2;
constexpr int BRAND_LOCAL_Y = BRAND_SUN_RADIUS + STROKE_HEAVY;

M5Canvas* brandLayer = nullptr;
bool brandUnavailable = false;
bool brandValid = false;
bool cachedWordmark = false;
bool cachedLeft = false;
bool cachedRight = false;
bool cachedBrandMono = false;

}  // namespace

void drawBrandmark(M5Canvas* canvas, int x, int horizonY, bool withWordmark,
                   bool leftActive, bool rightActive) {
    if (!canvas) return;

    if (!brandLayer && !brandUnavailable) {
        M5Canvas* candidate = new M5Canvas(canvas);
        candidate->setPsram(true);
        candidate->setColorDepth(16);
        if (candidate->createSprite(BRAND_W, BRAND_H) == nullptr) {
            Serial.println("[UI] Sin PSRAM para el isotipo");
            delete candidate;
            brandUnavailable = true;
        } else {
            brandLayer = candidate;
        }
    }

    if (!brandLayer) {
        renderBrandmark(canvas, x, horizonY, withWordmark, leftActive,
                        rightActive);
        return;
    }

    if (!brandValid || cachedWordmark != withWordmark ||
        cachedLeft != leftActive || cachedRight != rightActive ||
        cachedBrandMono != isMonochrome()) {
        cachedWordmark = withWordmark;
        cachedLeft = leftActive;
        cachedRight = rightActive;
        cachedBrandMono = isMonochrome();
        brandValid = true;
        brandLayer->fillSprite(KEY_COLOR);
        renderBrandmark(brandLayer, BRAND_LOCAL_X, BRAND_LOCAL_Y, withWordmark,
                        leftActive, rightActive);
    }

    const uint32_t brandStartedAt = micros();
    brandLayer->pushSprite(canvas, x - BRAND_LOCAL_X, horizonY - BRAND_LOCAL_Y,
                           KEY_COLOR);
    layerMicros += micros() - brandStartedAt;
}

void drawSignature(M5Canvas* canvas, Signature motif) {
    if (!canvas || motif == Signature::None) return;
    const uint16_t structure = color(PaletteColor::Structure);

    switch (motif) {
        case Signature::Wake: {
            // Un rastro que cruza la pantalla y se afila: ancho y visible por
            // delante, fino y apagado por detras.
            for (int i = 0; i < 3; ++i) {
                const int offset = (i - 1) * R_DETAIL;
                const uint16_t tone = dim(structure, 210 - i * 55);
                canvas->drawWideLine(CX - R_HERO, CY + offset - R_MICRO / 2,
                                     CX + R_HERO, CY + offset,
                                     STROKE_STRONG - i, tone);
            }
            break;
        }
        case Signature::Ripple:
            // Ondas que se alejan del boton, no circulos alrededor: dentro de
            // R_ACTION vive el control y ahi las circunferencias eran ruido.
            for (int i = 0; i < 2; ++i) {
                const int r = R_ACTION + R_DETAIL + i * R_DETAIL;
                drawThickCircle(canvas, CX, CY, r, STROKE_FINE,
                                dim(structure, 200 - i * 70));
            }
            break;
        case Signature::Streak: {
            // Estrella fugaz: cola larga que nace fina en la esquina inferior
            // izquierda, cruza la pantalla y se ensancha hacia la cabeza.
            constexpr int SEGMENTS = 8;
            const float tailX = CX - R_CROWN * 0.72f;
            const float tailY = CY + R_CROWN * 0.72f;
            const float headX = CX + R_CROWN * 0.72f;
            const float headY = CY - R_CROWN * 0.72f;
            for (int i = 0; i < SEGMENTS; ++i) {
                const float t0 = i / static_cast<float>(SEGMENTS);
                const float t1 = (i + 1) / static_cast<float>(SEGMENTS);
                canvas->drawWideLine(tailX + (headX - tailX) * t0,
                                     tailY + (headY - tailY) * t0,
                                     tailX + (headX - tailX) * t1,
                                     tailY + (headY - tailY) * t1,
                                     1.0f + t1 * STROKE_HEAVY,
                                     dim(structure, 40 + t1 * 200));
            }
            break;
        }
        case Signature::Currents: {
            // Ondas azules apiladas cuyo trazo se apaga hacia abajo. Es la
            // unica firma que no va en Structure: Aire es la app celeste y el
            // indigo aqui no decia nada. Antes eran tres lineas sueltas.
            constexpr int WAVES = 9;
            constexpr int SEGMENTS = 20;
            const uint16_t wave = color(PaletteColor::Accent);
            for (int i = 0; i < WAVES; ++i) {
                const float fade = 1.0f - static_cast<float>(i) / WAVES;
                // Techo 70, no 118: por encima de ahi la onda superior cruza
                // las etiquetas TEMP y HUM con luminancia suficiente para
                // estorbar, y el verificador lo marca con razon. El degradado
                // sale del recorrido (70 -> 4), no de un extremo brillante:
                // una firma de fondo tiene que ser ambiental en toda la
                // pantalla. El exponente 1.5 reparte mejor los tonos que el
                // cuadrado, que apagaba de golpe las cuatro ultimas.
                const uint16_t tone =
                    dim(wave, static_cast<uint8_t>(70 * powf(fade, 1.5f)));
                const int baseY = CY - R_HERO + (2 * R_HERO * i) / (WAVES - 1);
                const float amplitude = R_MICRO * (0.45f + 0.55f * fade);
                const float phase = i * 0.42f;
                // Cada onda llega hasta la cuerda del circulo a su altura, no
                // hasta un ancho fijo. Con ancho fijo las nueve terminaban en la
                // misma vertical y el conjunto se leia como una tarjeta
                // rectangular flotando en una pantalla redonda.
                const int half = chordWidth(baseY) / 2;
                int previousX = CX - half;
                float previousY = baseY + sinf(phase) * amplitude;
                for (int s = 1; s <= SEGMENTS; ++s) {
                    const int dx = -half + (2 * half * s) / SEGMENTS;
                    const int px = CX + dx;
                    const float py = baseY +
                        sinf(phase + s * (3.0f * M_PI / SEGMENTS)) * amplitude;
                    canvas->drawWideLine(previousX, previousY, px, py,
                                         STROKE_FINE + fade * 2.0f, tone);
                    previousX = px;
                    previousY = py;
                }
            }
            break;
        }
        case Signature::Dawn:
            // La linea del amanecer: el mismo horizonte del isotipo, con su
            // cima en el corte aureo mayor. Antes cruzaba por arriba, que es
            // justo lo contrario de un amanecer.
            drawThickCircle(canvas, CX, CY + BRAND_HORIZON_RADIUS,
                            BRAND_HORIZON_RADIUS - R_CONTROL,
                            STROKE_REGULAR, dim(structure, 190));
            break;
        case Signature::Plumb:
            // La vertical de la plomada y su punto mas bajo.
            canvas->drawWideLine(CX, CY - R_CROWN, CX, CY + R_CROWN,
                                 STROKE_FINE, dim(structure, 120));
            canvas->fillSmoothCircle(CX, CY + R_CROWN, STROKE_STRONG,
                                     dim(structure, 190));
            break;
        default:
            break;
    }
}

void drawCard(M5Canvas* canvas, int y, int height, uint16_t accent) {
    constexpr int cardX = (WIDTH - Y_PHI_MAJOR) / 2;
    canvas->fillRoundRect(cardX, y, Y_PHI_MAJOR, height, R_TOUCH,
                          color(PaletteColor::SurfaceRaised));
    canvas->drawRoundRect(cardX, y, Y_PHI_MAJOR, height, R_TOUCH,
                          dim(accent, 150));
}

void drawActionButton(M5Canvas* canvas, int y, const char* label,
                      uint16_t accent, bool filled) {
    constexpr int buttonW = Y_PHI_MINOR;
    constexpr int buttonX = (WIDTH - buttonW) / 2;
    constexpr int buttonH = R_DETAIL + R_MICRO;  // 47 px: por encima de 44
    if (filled) {
        canvas->fillRoundRect(buttonX, y, buttonW, buttonH, buttonH / 2,
                              accent);
    } else {
        canvas->fillRoundRect(buttonX, y, buttonW, buttonH, buttonH / 2,
                              dim(accent, 52));
        canvas->drawRoundRect(buttonX, y, buttonW, buttonH, buttonH / 2,
                              accent);
    }
    drawTextTracked(canvas, label, CX, y + buttonH / 2, TextRole::Label,
                    filled ? color(PaletteColor::Surface) : accent);
}

void drawStepper(M5Canvas* canvas, int x, int yUp, int yDown, uint16_t accent) {
    auto arrow = [&](int y, bool up) {
        drawSmoothRing(canvas, x, y, R_TOUCH, STROKE_REGULAR, accent,
                       dim(accent, 66));
        const int tip = up ? y - STROKE_HEAVY : y + STROKE_HEAVY;
        const int base = up ? y + 6 : y - 6;
        canvas->fillTriangle(x, tip, x - STROKE_HEAVY, base,
                             x + STROKE_HEAVY, base, accent);
    };
    arrow(yUp, true);
    arrow(yDown, false);
}

void drawStatusDot(M5Canvas* canvas, int x, int y, bool on, uint16_t accent) {
    canvas->fillSmoothCircle(x, y, on ? STROKE_HEAVY : STROKE_STRONG,
                             on ? accent : dim(color(PaletteColor::OnSurface),
                                               58));
}

void drawThickCircle(M5Canvas* canvas, int x, int y, int radius,
                     int thickness, uint16_t lineColor) {
    // Un solo anillo relleno, no N circunferencias apiladas. Apilar Bresenham
    // en radios consecutivos deja sin pintar el 10 % de los pixeles del anillo
    // —repartidos por igual en los ocho sectores, de ahi el aspecto moteado— y
    // ademas cuesta una rasterizacion por cada pixel de grosor.
    const int inner = radius - thickness / 2;
    canvas->fillArc(x, y, inner + thickness, inner, 0, 360, lineColor);
}

// ===========================================================================
// API HISTORICA
// ===========================================================================

const lgfx::IFont* fontUiSmall() { return &fonts::FreeSans9pt7b; }
const lgfx::IFont* fontUi() { return &fonts::FreeSans12pt7b; }
const lgfx::IFont* fontUiBold() { return &fonts::FreeSansBold12pt7b; }
const lgfx::IFont* fontDisplay() { return &fonts::Orbitron_Light_32; }

void useFont(M5Canvas* canvas, const lgfx::IFont* font, float size) {
    canvas->setFont(font);
    canvas->setTextSize(size);
    canvas->setTextDatum(middle_center);
}

void drawCentered(M5Canvas* canvas, const char* text, int x, int y,
                  const lgfx::IFont* font, float size, uint16_t textColor) {
    useFont(canvas, font, size);
    canvas->setTextColor(textColor);
    canvas->drawString(text, x, y);
}

void drawTrackedText(M5Canvas* canvas, const char* text, int x, int y,
                     const lgfx::IFont* font, float size, uint16_t textColor,
                     float tracking) {
    if (!canvas || !text || !text[0]) return;
    useFont(canvas, font, size);
    canvas->setTextColor(textColor);

    const size_t length = strlen(text);
    float totalWidth = tracking * max(0, static_cast<int>(length) - 1);
    for (size_t i = 0; i < length; ++i) {
        char glyph[2] = {text[i], '\0'};
        totalWidth += canvas->textWidth(glyph);
    }

    float cursor = x - totalWidth * 0.5f;
    canvas->setTextDatum(middle_left);
    for (size_t i = 0; i < length; ++i) {
        char glyph[2] = {text[i], '\0'};
        canvas->drawString(glyph, static_cast<int>(cursor), y);
        cursor += canvas->textWidth(glyph) + tracking;
    }
    canvas->setTextDatum(middle_center);
}

void drawCurvedText(M5Canvas* canvas, const char* text, float radius,
                    float centerAngle, const lgfx::IFont* font, float size,
                    uint16_t textColor, bool top, float tracking,
                    float maxArc) {
    if (!canvas || !text || !text[0]) return;

    // Los rotulos se componen glifo a glifo. Un sprite pequeno permite
    // conservar esa geometria sin almacenar una imagen por pantalla.
    static M5Canvas glyph(canvas);
    static bool glyphReady = false;
    if (!glyphReady) {
        glyph.setColorDepth(16);
        glyphReady = glyph.createSprite(64, 64) != nullptr;
        if (!glyphReady) return;
        glyph.setPivot(32, 32);
    }

    useFont(canvas, font, size);

    const size_t length = strlen(text);
    auto measure = [&]() {
        float width = 0.0f;
        for (size_t i = 0; i < length; ++i) {
            char character[2] = {text[i], '\0'};
            width += canvas->textWidth(character);
        }
        if (length > 1) width += tracking * (length - 1);
        return width;
    };

    float totalWidth = measure();

    // Presupuesto angular: un rotulo largo encoge en vez de barrer medio disco
    // y cortar lo que haya en los laterales.
    if (maxArc > 0.0f && totalWidth / radius > maxArc) {
        const float shrink = (maxArc * radius) / totalWidth;
        tracking *= shrink;
        useFont(canvas, font, size * shrink);
        totalWidth = measure();
    }

    const float totalArc = totalWidth / radius;
    float currentAngle = top ? centerAngle - totalArc / 2.0f
                             : centerAngle + totalArc / 2.0f;
    const float previousPivotX = canvas->getPivotX();
    const float previousPivotY = canvas->getPivotY();

    for (size_t i = 0; i < length; ++i) {
        char character[2] = {text[i], '\0'};
        const float glyphWidth = canvas->textWidth(character);
        const float halfAngle = (glyphWidth / 2.0f) / radius;
        const float angle = top ? currentAngle + halfAngle
                                : currentAngle - halfAngle;
        const int x = CX + static_cast<int>(cosf(angle) * radius);
        const int y = CY + static_cast<int>(sinf(angle) * radius);

        // El fondo del glifo es el color clave, no negro: asi el rotulo se
        // compone limpio sobre cualquier fondo.
        glyph.fillSprite(KEY_COLOR);
        useFont(&glyph, font, size);
        glyph.setTextColor(textColor);
        glyph.drawString(character, 32, 32);

        canvas->setPivot(x, y);
        const float rotation = (angle + (top ? M_PI_2 : -M_PI_2)) *
                               180.0f / M_PI;
        glyph.pushRotated(canvas, rotation, KEY_COLOR);

        const float advance = (glyphWidth + tracking) / radius;
        if (top) currentAngle += advance;
        else currentAngle -= advance;
    }

    canvas->setPivot(previousPivotX, previousPivotY);
}

void drawSmoothRing(M5Canvas* canvas, int x, int y, int radius, int thickness,
                    uint16_t ringColor, uint16_t insideColor) {
    const int inner = radius - thickness / 2;
    canvas->fillSmoothCircle(x, y, inner + thickness, ringColor);
    if (inner > 0) canvas->fillSmoothCircle(x, y, inner, insideColor);
}

uint32_t takeLayerMicros() {
    const uint32_t value = layerMicros;
    layerMicros = 0;
    return value;
}

void drawTestPattern(M5Canvas* canvas) {
    if (!canvas) return;
    const uint16_t white = color(PaletteColor::OnSurface);
    canvas->fillSprite(color(PaletteColor::Surface));

    // 1. Grosores de 1 a 8 px en blanco, que enciende los tres subpixeles.
    //    Si ya estas se ven con relieve, el origen es el panel o el volcado.
    int x = 120;
    for (int w : {1, 2, 3, 5, 8}) {
        canvas->fillRect(x, 62, w, 44, white);
        x += 30;
    }

    // 2. Rampa de 16 grises. Escalones marcados = el lienzo cayo a 8 bits.
    for (int i = 0; i < 16; ++i) {
        const uint8_t v = i * 17;
        canvas->fillRect(120 + i * 14, 120, 14, 30, M5.Display.color565(v, v, v));
    }

    // 3. Lo que la foto del reloj apunta: los colores que dejan un canal a cero
    //    apagan por completo ese subpixel y dejan ver la trama del panel. A la
    //    izquierda el color de la paleta, a la derecha el mismo con un suelo del
    //    15 % en los canales vacios. Si el de la derecha se ve mas liso, la
    //    trama es eso y tiene arreglo; si se ven igual, es el panel y no lo
    //    tiene.
    struct Pair { uint16_t plain; uint16_t floored; };
    const Pair pairs[3] = {
        {color(PaletteColor::Highlight), M5.Display.color565(0xFF, 0xD7, 0x26)},
        {color(PaletteColor::Danger),    M5.Display.color565(0xF2, 0x24, 0x24)},
        {color(PaletteColor::Structure), M5.Display.color565(0x4B, 0x14, 0x82)},
    };
    for (int i = 0; i < 3; ++i) {
        const int cx = 120 + i * 100;
        canvas->fillSmoothCircle(cx, 195, 26, pairs[i].plain);
        canvas->fillSmoothCircle(cx + 52, 195, 26, pairs[i].floored);
    }
    drawText(canvas, "paleta / con suelo", CX, 236, TextRole::Caption, white);

    // 4. Los cuatro roles de texto que caben, en blanco sobre negro.
    int y = 265;
    const TextRole roles[] = {TextRole::Caption, TextRole::Label,
                              TextRole::Title, TextRole::Numeric};
    for (TextRole role : roles) {
        drawText(canvas, "Hamburguesa 018", CX, y, role, white);
        y += 8 + roleStyle(role).height;
    }
}

void drawAppIcon(M5Canvas* canvas, int appId, int x, int y, float scale,
                 uint16_t iconColor, float lineWidth) {
    const float solidWidth = max(2.0f, lineWidth * scale);
    auto solidLine = [&](float x1, float y1, float x2, float y2,
                         float width = 0.0f) {
        const float actualWidth = width > 0.0f ? width * scale : solidWidth;
        canvas->drawWideLine(x + x1 * scale, y + y1 * scale,
                             x + x2 * scale, y + y2 * scale,
                             actualWidth, iconColor);
        const int cap = max(1, static_cast<int>(actualWidth * 0.5f));
        canvas->fillSmoothCircle(x + x1 * scale, y + y1 * scale,
                                 cap, iconColor);
        canvas->fillSmoothCircle(x + x2 * scale, y + y2 * scale,
                                 cap, iconColor);
    };
    auto solidCircle = [&](float cx, float cy, float radius) {
        canvas->fillSmoothCircle(x + cx * scale, y + cy * scale,
                                 max(1, static_cast<int>(radius * scale)),
                                 iconColor);
    };

    switch (appId) {
        case 1: // Alba
            solidCircle(0, 0, 8);
            solidLine(0, -12, 0, -17, 3.5f);
            solidLine(0, 12, 0, 17, 3.5f);
            solidLine(-12, 0, -17, 0, 3.5f);
            solidLine(12, 0, 17, 0, 3.5f);
            break;
        case 2: // Orbita
            solidCircle(0, 0, 8);
            solidLine(-16, 6, 16, -6, 4.0f);
            solidCircle(13, -8, 4);
            break;
        case 3: // Nadir
            solidLine(-17, 0, 17, 0, 4.0f);
            solidCircle(0, 0, 7);
            break;
        case 4: // Estela
            canvas->fillTriangle(x - 17 * scale, y - 11 * scale,
                                 x - 3 * scale, y,
                                 x - 17 * scale, y + 11 * scale, iconColor);
            canvas->fillTriangle(x + 1 * scale, y - 12 * scale,
                                 x + 17 * scale, y,
                                 x + 1 * scale, y + 12 * scale, iconColor);
            break;
        case 5: // Onda
            solidLine(-10, -5, -10, 5, 5.0f);
            solidLine(0, -13, 0, 13, 5.0f);
            solidLine(10, -8, 10, 8, 5.0f);
            break;
        case 6: // Fugaz
            solidCircle(0, 0, 12);
            solidCircle(0, 0, 5);
            break;
        case 7: // Prisma oculto
            canvas->fillRect(x - 16 * scale, y - 16 * scale,
                             13 * scale, 13 * scale, iconColor);
            canvas->fillRect(x + 3 * scale, y - 16 * scale,
                             13 * scale, 13 * scale, iconColor);
            canvas->fillRect(x - 16 * scale, y + 3 * scale,
                             13 * scale, 13 * scale, iconColor);
            canvas->fillRect(x + 3 * scale, y + 3 * scale,
                             13 * scale, 13 * scale, iconColor);
            break;
        case 8: // Aire
            solidLine(-17, -8, 8, -8, 4.0f);
            solidLine(-13, 0, 17, 0, 4.0f);
            solidLine(-17, 8, 4, 8, 4.0f);
            solidCircle(12, -8, 3);
            solidCircle(9, 8, 3);
            break;
        case 9: // Flujo (onda limpia sin cruces gruesos sobre el disco dorado)
            solidLine(-15, 2, -7, -6, 2.8f);
            solidLine(-7, -6, 0, 6, 2.8f);
            solidLine(0, 6, 7, -6, 2.8f);
            solidLine(7, -6, 15, 2, 2.8f);
            break;
        case 10: // Sistema
            solidLine(-16, -8, 16, -8, 3.5f);
            solidLine(-16, 8, 16, 8, 3.5f);
            solidCircle(-6, -8, 5);
            solidCircle(6, 8, 5);
            break;
        case 11: // Meditar (esfera en calma sobre base)
            solidCircle(0, -3, 8);
            solidLine(-14, 12, 14, 12, 4.0f);
            break;
        case 12: // Respirar (nucleo y anillo de expansion)
            solidCircle(0, 0, 5);
            solidLine(-8, -14, 8, -14, 3.8f);
            solidLine(-8, 14, 8, 14, 3.8f);
            solidLine(-14, -8, -14, 8, 3.8f);
            solidLine(14, -8, 14, 8, 3.8f);
            break;
        case 13: // Ruleta (radios de rueda y fiel superior)
            solidLine(0, -15, 0, 15, 3.2f);
            solidLine(-13, -8, 13, 8, 3.2f);
            solidLine(-13, 8, 13, -8, 3.2f);
            solidCircle(0, 0, 4.5f);
            solidCircle(0, -16, 3.5f);
            break;
    }
}

}  // namespace AmaneSerUI
