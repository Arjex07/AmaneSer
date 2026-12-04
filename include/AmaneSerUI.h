#pragma once

#include <M5Unified.h>

namespace AmaneSerUI {

// ===========================================================================
// LIENZO
// El area realmente visible del StopWatch es un circulo de 466 px. El sprite
// es cuadrado, asi que las esquinas existen en memoria pero no en el cristal.
// ===========================================================================
constexpr int WIDTH = 466;
constexpr int HEIGHT = 466;
constexpr int CX = WIDTH / 2;
constexpr int CY = HEIGHT / 2;

constexpr float PHI = 1.61803398875f;
constexpr float PHI_MAJOR = 0.61803398875f;
constexpr float PHI_MINOR = 0.38196601125f;

// ===========================================================================
// ESCALERA RADIAL
// Fibonacci puro. De R_HERO hacia dentro cada peldano divide al anterior por
// phi. Los anillos exteriores no continuan esa division (223, 233 y 213 no son
// terminos de la serie): se derivan como "radio de pantalla menos un peldano",
// que es lo que convierte el borde curvo del cristal en area utilizable.
// ===========================================================================
constexpr int R_MICRO = 13;
constexpr int R_TOUCH = 21;
constexpr int R_DETAIL = 34;
constexpr int R_CONTROL = 55;
constexpr int R_ACTION = 89;
constexpr int R_HERO = 144;
constexpr int R_SCREEN = 233;                    // 466 / 2, borde fisico

// Nada se dibuja fuera de R_SAFE: los ultimos 21 px son curvatura del cristal.
constexpr int R_SAFE = R_SCREEN - R_TOUCH;       // 212
// Corona de apps de Nexo.
constexpr int R_CROWN = R_SCREEN - R_CONTROL;    // 178

// Grosores discretos Fibonacci: evitan lineas inconsistentes en AMOLED.
constexpr int STROKE_FINE = 2;
constexpr int STROKE_REGULAR = 3;
constexpr int STROKE_STRONG = 5;
constexpr int STROKE_HEAVY = 8;

// Banda perimetral, cuando una app la usa: progreso en Orbita, volumen en
// Onda, corona en Nexo.
constexpr int R_BAND_OUTER = R_SAFE;               // 212
constexpr int R_BAND_INNER = R_SAFE - R_MICRO;     // 199
// La banda se parte por su division aurea (13 -> 8 + 5): fuera la corona y su
// marcador, dentro el arco de carga. Asi el indicador de bateria no anade
// ningun elemento nuevo a la pantalla de inicio.
constexpr int R_BAND_GAUGE = R_BAND_OUTER - STROKE_HEAVY;   // 204
// Linea media del texto curvo (titulo arriba, pista abajo), por dentro de la
// banda. Del radio seguro a la corona solo hay 34 px: si el titulo ocupara 34
// no cabria la banda, y por eso el anillo de chrome es tipograficamente
// uniforme — titulo y pista comparten el rol Label.
constexpr int R_CHROME = R_BAND_INNER - R_MICRO;   // 186

// La escalera radial no puede volver a desviarse en silencio.
// Los terminos de Fibonacci convergen a phi alternando por encima y por debajo:
// 8/5 = 1.600 y 13/8 = 1.625 son los dos que lo abrazan mas de cerca. El limite
// inferior tiene que dejar pasar el 1.600 exacto, o excluiria un par legitimo.
constexpr bool isGolden(int larger, int smaller) {
    return larger * 1000 >= smaller * 1595 && larger * 1000 <= smaller * 1640;
}
static_assert(isGolden(R_HERO, R_ACTION), "144/89 debe ser phi");
static_assert(isGolden(R_ACTION, R_CONTROL), "89/55 debe ser phi");
static_assert(isGolden(R_CONTROL, R_DETAIL), "55/34 debe ser phi");
static_assert(isGolden(R_DETAIL, R_TOUCH), "34/21 debe ser phi");
static_assert(isGolden(R_TOUCH, R_MICRO), "21/13 debe ser phi");
static_assert(isGolden(R_SCREEN, R_HERO), "233/144 debe ser phi");

// Escalera de brillo del panel.
//
// En este AMOLED el brillo no gobierna una retroiluminacion de consumo fijo:
// el comando 0x51 regula la corriente de emision. Estos tres peldanos son, por
// tanto, tambien tres escalones de consumo, y cada salto es phi.
//
// Que el ahorro por bateria baja sea exactamente un escalon aureo por debajo de
// la vida normal no es adorno: es la misma razon que gobierna cada radio y cada
// cuerpo de letra del reloj, aplicada a lo unico que de verdad gasta.
constexpr uint8_t BRIGHT_CAPTURE = 233;  // Prisma: el QR necesita ser leido
constexpr uint8_t BRIGHT_BASE    = 144;  // el reloj en su vida normal
constexpr uint8_t BRIGHT_SAVING  = 89;   // techo con la bateria baja
static_assert(isGolden(BRIGHT_CAPTURE, BRIGHT_BASE), "233/144 debe ser phi");
static_assert(isGolden(BRIGHT_BASE, BRIGHT_SAVING), "144/89 debe ser phi");
static_assert(R_CROWN == R_SCREEN - R_CONTROL, "R_CROWN es una derivacion");
static_assert(R_CHROME > R_CROWN,
              "el texto curvo va por fuera de la corona de apps");
// Seccion aurea de la banda: el todo es a la parte mayor lo que la mayor es a
// la menor. 13 : 8 : 5.
static_assert(isGolden(R_BAND_OUTER - R_BAND_INNER,
                       R_BAND_OUTER - R_BAND_GAUGE),
              "13/8 debe ser phi");
static_assert(isGolden(R_BAND_OUTER - R_BAND_GAUGE,
                       R_BAND_GAUGE - R_BAND_INNER),
              "8/5 debe ser phi");

// ===========================================================================
// ESCALERA ANGULAR
// phi aplicada a la circunferencia. Un rotulo curvo barre un arco, y sin
// presupuesto ese arco crece con el texto hasta cortar lo que haya en los
// laterales. En decimas de grado para poder verificarlo en compilacion.
//   3600 = circulo · 2225 = 360/phi · 1375 = angulo aureo · 850 · 525 · 325
// ===========================================================================
constexpr int ARC_FULL = 3600;
constexpr int ARC_MAJOR = 2225;   // 222.5 grados
constexpr int ARC_MINOR = 1375;   // 137.5, el angulo aureo
constexpr int ARC_TITLE = 850;    //  85.0
constexpr int ARC_MARK = 525;     //  52.5
constexpr int ARC_TICK = 325;     //  32.5

static_assert(isGolden(ARC_FULL, ARC_MAJOR), "360/222.5 debe ser phi");
static_assert(isGolden(ARC_MAJOR, ARC_MINOR), "222.5/137.5 debe ser phi");
static_assert(isGolden(ARC_MINOR, ARC_TITLE), "137.5/85 debe ser phi");
static_assert(isGolden(ARC_TITLE, ARC_MARK), "85/52.5 debe ser phi");
static_assert(isGolden(ARC_MARK, ARC_TICK), "52.5/32.5 debe ser phi");

// Presupuesto angular del anillo de chrome. A 137.5 grados un rotulo deja de
// leerse como pie y empieza a espiralar por los laterales, asi que la pista se
// queda en 85 y el titulo en 52.5. Un rotulo mas largo se encoge para caber,
// pero lo correcto es acortar el texto.
constexpr float arcRadians(int tenthsOfDegree) {
    return tenthsOfDegree * 3.14159265358979f / 1800.0f;
}

// ===========================================================================
// ESCALERA LINEAL VERTICAL
// Cortes phi del diametro, mas los ejes derivados de los radios. Es un sistema
// distinto del radial y no se mezcla con el.
// ===========================================================================
constexpr int Y_PHI_MINOR = 178;              // 466 x 0.382
constexpr int Y_PHI_MAJOR = 288;              // 466 x 0.618
constexpr int Y_TOP = CY - R_HERO;            //  89
constexpr int Y_UPPER = CY - R_ACTION;        // 144
constexpr int Y_LOWER = CY + R_ACTION;        // 322
constexpr int Y_BOTTOM = CY + R_HERO;         // 377

// ===========================================================================
// COLUMNAS
// Una coordenada X nunca proviene de una constante Y_*. Los valores coinciden
// con los verticales por simetria del circulo, pero el nombre dice el eje.
// ===========================================================================
constexpr int COL_LEFT = CX - R_ACTION;       // 144
constexpr int COL_CENTER = CX;                // 233
constexpr int COL_RIGHT = CX + R_ACTION;      // 322
constexpr int EDGE_LEFT = CX - R_HERO;        //  89
constexpr int EDGE_RIGHT = CX + R_HERO;       // 377

// ===========================================================================
// ORIENTACION DEL IMU
// Los ejes del BMI270 no coinciden con los de la pantalla, y el signo correcto
// solo se puede fijar con el reloj en la mano. Nadir y Flujo comparten estas
// dos constantes a proposito: la fisica de la gota se derivo de la burbuja del
// nivel, asi que si una app se siente invertida, las dos lo estan. Un solo
// sitio que corregir.
// ===========================================================================
constexpr float IMU_SCREEN_X = 1.0f;    // accelX -> derecha visual
constexpr float IMU_SCREEN_Y = -1.0f;   // accelY -> abajo visual

// ===========================================================================
// MOVIMIENTO
// Un solo juego de tokens para toda animacion. La salida es mas rapida que la
// entrada para que la interfaz se sienta responsiva.
// ===========================================================================
constexpr uint16_t MOTION_FAST = 89;
constexpr uint16_t MOTION_BASE = 144;
constexpr uint16_t MOTION_SLOW = 233;
constexpr float MOTION_EASE = 0.24f;

// Interpolacion compartida hacia un objetivo. Devuelve el nuevo valor.
float approach(float current, float target, float factor = MOTION_EASE);

// ===========================================================================
// GESTOS
// Umbrales unicos para las 11 apps. Antes cada una elegia los suyos: la
// tolerancia de toque iba de 18 a 30 px y la de deslizar de 34 a 60 px.
// ===========================================================================
constexpr int TAP_TOLERANCE = R_TOUCH;        // 21 px de deriva siguen siendo toque
// 55 px verticales en una esfera de 466 es casi un cuarto del radio util: un
// barrido deliberado. Y entre 21 y 55 el gesto no era ni toque ni deslizamiento
// —treinta y tres pixeles que el reloj se tragaba sin avisar de nada—, que es
// justo lo que hacia que subir el volumen en Onda pareciera no funcionar.
//
// R_DETAIL parte el recorrido por la mitad y deja el hueco en trece pixeles,
// suficiente para que un toque con pulso no se confunda con un arrastre.
constexpr int SWIPE_THRESHOLD = R_DETAIL;     // 34 px ya son un deslizamiento

struct Gesture {
    // HOLD se emite REPETIDAMENTE mientras el dedo sigue apoyado sin moverse,
    // no una sola vez. Sirve para los ajustes que avanzan de uno en uno: poner
    // la alarma a las 07:30 desde las 00:00 son trece toques, y eso no es
    // ajustar, es insistir.
    enum class Kind {
        NONE, TAP, HOLD, SWIPE_LEFT, SWIPE_RIGHT, SWIPE_UP, SWIPE_DOWN
    };
    Kind kind = Kind::NONE;
    int x = 0;   // posicion donde termino el gesto
    int y = 0;
    int dx = 0;  // desplazamiento total
    int dy = 0;
};

// Maquina de gestos por app. Se alimenta en cada update() y devuelve un gesto
// resuelto solo en el fotograma en que el dedo se levanta.
class GestureTracker {
public:
    Gesture update();
    void reset();
    bool isActive() const { return tracking; }
    int currentX() const { return lastX; }
    int currentY() const { return lastY; }
    // Desplazamiento acumulado desde el inicio, para arrastres en vivo.
    int liveDeltaX() const { return lastX - startX; }
    int liveDeltaY() const { return lastY - startY; }
    // Reancla el origen sin soltar el dedo: permite repetir una accion durante
    // un arrastre largo (la corona de Nexo lo necesita).
    void anchor();

private:
    bool tracking = false;
    int startX = 0;
    int startY = 0;
    int lastX = 0;
    int lastY = 0;
    uint32_t pressedAt = 0;
    uint32_t nextRepeatAt = 0;
};

// Cuanto hay que sostener antes del primer HOLD, y cada cuanto se repite
// despues. La primera espera es larga para que un toque normal nunca lo
// dispare; las siguientes, cortas, porque para entonces la intencion es clara.
constexpr uint32_t HOLD_DELAY_MS = 450;
constexpr uint32_t HOLD_REPEAT_MS = 140;

// El objetivo tactil minimo es 44 px. hitCircle amplia el area de impacto por
// encima del tamano dibujado, que es lo correcto para iconos pequenos.
bool hitCircle(int touchX, int touchY, int centerX, int centerY,
               int radius = R_DETAIL);
bool hitRow(int touchY, int y, int height);
bool hitBox(int touchX, int touchY, int x, int y, int width, int height);

// ===========================================================================
// COLOR
// Roles semanticos. Los valores de marca no cambian; cambia donde puede
// aparecer cada uno. Contrastes medidos sobre Surface (negro puro):
//   OnSurface 21:1 · Highlight 15:1 · Accent 10.8:1 · Success 8.1:1
//   OnSurfaceDim 5.8:1 · Danger 4.8:1 · Ember 3.0:1 · Structure 1.6:1
//   SurfaceRaised 1.2:1
// Structure, Ember y SurfaceRaised quedan por debajo del minimo de 4.5:1 y por
// eso nunca pueden llevar texto: son anillos, franjas y superficies.
// ===========================================================================
enum class PaletteColor {
    Surface,        // #000000 fondo
    SurfaceRaised,  // #121624 superficie Material, nunca texto
    Structure,      // #4B0082 indigo: anillos y divisores, nunca texto
    OnSurface,      // #FFFFFF texto primario
    OnSurfaceDim,   // #778899 texto secundario y pistas
    Accent,         // #73C2FB celeste: acento primario y seleccion
    Highlight,      // #FFD700 oro: dato vivo y confirmacion
    Danger,         // #F20000 rojo: error y grabacion
    Success,        // #1DB954 verde: enlace externo correcto
    Ember,          // #AD2004 rescoldo: la franja del amanecer del isotipo.
                    // 2.99:1 sobre negro, forma y nunca texto, como Structure.

    // Alias historicos. Mismo valor, nombre anterior.
    Black = Surface,
    Panel = SurfaceRaised,
    Indigo = Structure,
    White = OnSurface,
    Muted = OnSurfaceDim,
    Celeste = Accent,
    Gold = Highlight,
    Red = Danger,
    Spotify = Success,
};

void setMonochrome(bool enabled);
bool isMonochrome();
uint16_t color(PaletteColor role);
uint16_t dim(uint16_t value, uint8_t amount);
// Mezcla entre dos colores, con t de 0 a 1. dim() solo sabe atenuar uno; para
// pasar de celeste a dorado y de dorado a rescoldo hace falta interpolar entre
// dos, y hacerlo en RGB565 crudo daria saltos de tono.
uint16_t blend(uint16_t from, uint16_t to, float t);

// ===========================================================================
// TIPOGRAFIA
// Cinco roles en razon phi (89 / 55 / 34 / 21 / 13 px de altura de linea) en
// lugar de los 30 multiplicadores sueltos que habia repartidos por las apps.
// El rol fija fuente, tamano y tracking: el codigo de la app ya no elige.
// ===========================================================================
// La escalera tipografica ES la escalera Fibonacci de la geometria: los mismos
// terminos que los radios, ahora como altura de linea.
// Display es el dato unico de 1 o 2 glifos. Para una hora o un cronometro
// (5 glifos) el rol correcto es Numeric: a 89 px una cifra larga ahoga la
// pantalla y toca los bordes del circulo.
// El peldano mas alto existe por el reloj de Alba, que es el unico dato que
// ocupa una pantalla entera. 144 es el termino Fibonacci siguiente y coincide
// con R_HERO, asi que la escalera tipografica sigue enganchada a la radial y
// ningun assert se relaja para admitirlo.
constexpr int TEXT_HERO = 144;
constexpr int TEXT_DISPLAY = 89;
constexpr int TEXT_NUMERIC = 55;
constexpr int TEXT_TITLE = 34;
constexpr int TEXT_LABEL = 21;
constexpr int TEXT_CAPTION = 13;

static_assert(isGolden(TEXT_HERO, TEXT_DISPLAY), "144/89 debe ser phi");
static_assert(isGolden(TEXT_DISPLAY, TEXT_NUMERIC), "89/55 debe ser phi");
static_assert(isGolden(TEXT_NUMERIC, TEXT_TITLE), "55/34 debe ser phi");
static_assert(isGolden(TEXT_TITLE, TEXT_LABEL), "34/21 debe ser phi");
static_assert(isGolden(TEXT_LABEL, TEXT_CAPTION), "21/13 debe ser phi");
static_assert(TEXT_HERO == R_HERO, "el peldano mas alto es el radio heroe");
static_assert(TEXT_DISPLAY == R_ACTION && TEXT_LABEL == R_TOUCH,
              "tipografia y geometria comparten escalera");
// Titulo y pista comparten el rol Label, asi que Label es el texto mas alto
// que recorre el anillo de chrome.
static_assert(R_CHROME + TEXT_LABEL / 2 < R_BAND_INNER,
              "el texto curvo no debe invadir la banda perimetral");
// No se exige separacion con R_CROWN: del radio seguro a la corona hay 34 px
// justos (13 de banda + 21 de texto) y la unica app con contenido en la corona
// es Nexo, que por eso no usa drawAppFrame.

enum class TextRole {
    Hero,     // 144 px, un solo dato ocupando la pantalla
    Display,  // 89 px, el dato unico de la pantalla
    Numeric,  // 55 px, cifra secundaria
    Title,    // 34 px, titulo de app y estado principal
    Label,    // 21 px, etiquetas de control y pista curva
    Caption,  // 13 px, metadatos
};

// Ancho util a una altura dada: la cuerda del circulo de contenido. En una
// pantalla redonda el ancho disponible no es constante, y esa es la razon de
// que un rotulo centrado quepa a media altura y se salga cerca del borde.
int chordWidth(int y);

// Ambos encogen el texto si no cabe en la cuerda de su altura. maxWidth acota
// ademas a un ancho concreto: sirve para las etiquetas que van dentro de un
// anillo o de un boton, que no pueden pasarse de su contenedor.
void drawText(M5Canvas* canvas, const char* text, int x, int y, TextRole role,
              uint16_t textColor, int maxWidth = 0);
void drawTextScaled(M5Canvas* canvas, const char* text, int x, int y,
                    TextRole role, float scale, uint16_t textColor);
void drawTextTracked(M5Canvas* canvas, const char* text, int x, int y,
                     TextRole role, uint16_t textColor);
void drawTextCurved(M5Canvas* canvas, const char* text, float radius,
                    float centerAngle, TextRole role, uint16_t textColor,
                    bool top, float maxArc = 0.0f);

// ===========================================================================
// PRIMITIVAS DE PANTALLA
// ===========================================================================

// Chrome comun de una app: titulo curvo arriba y pista curva abajo, siempre en
// el mismo radio, tamano y color legible. Cualquiera de los dos puede ser
// nullptr. Sustituye a las 44 llamadas sueltas de texto curvo que habia.
void drawAppFrame(M5Canvas* canvas, const char* title, const char* hint,
                  uint16_t hintColor);

// Cuerpo central de "sensor no disponible", identico en Nadir y en Flujo. El
// titulo y la pista los pone la app con drawAppFrame.
void drawSensorError(M5Canvas* canvas, const char* sensor, const char* detail);

// Isotipo AmaneSer segun la guia del logo: sol semicircular oro sobre un
// horizonte celeste de curvatura muy suave, y debajo la palabra en sans
// regular. La anchura del horizonte y el diametro del sol guardan proporcion
// aurea (178 y 110). horizonY es la linea del horizonte, no el centro.
// Los dos extremos del horizonte, los que sobresalen del sol, pueden llevar
// estado: izquierda Wi-Fi, derecha PC. Un extremo apagado se atenua y el
// horizonte parece terminar antes, sin anadir nada al isotipo.
void drawBrandmark(M5Canvas* canvas, int x, int horizonY,
                   bool withWordmark = true, bool leftActive = true,
                   bool rightActive = true);
// Sol y horizonte son dos peldanos consecutivos de la escalera radial, que es
// justo la proporcion aurea que pide la guia del logo. Los extremos que
// sobresalen del sol miden 55 px cada uno: bastante para leerse de un vistazo.
constexpr int BRAND_SUN_RADIUS = R_ACTION;       //  89 -> 178 de diametro
constexpr int BRAND_HORIZON_HALF = R_HERO;       // 144 -> 288 de anchura
// Radio del circulo del horizonte. Su centro queda muy por debajo de la
// pantalla, y de ahi la curvatura sutil de "orbita" que pide la guia.
constexpr int BRAND_HORIZON_RADIUS = 610;        // termino Fibonacci
static_assert(isGolden(BRAND_HORIZON_HALF, BRAND_SUN_RADIUS),
              "horizonte y sol deben guardar proporcion aurea");


// ===========================================================================
// FIRMA GRAFICA
// Cada app lleva un motivo de fondo que alude a su nombre. Va en Structure
// (1.6:1 sobre negro): como forma funciona, y al no poder llevar texto nunca
// compite con el dato. Se dibuja justo despues del fondo, antes del contenido.
// ===========================================================================
enum class Signature {
    None,
    Wake,      // Estela: rastro que se afila y se apaga hacia atras
    Ripple,    // Onda: circulos concentricos que se alejan
    Streak,    // Fugaz: trazo diagonal con cabeza brillante
    Currents,  // Aire: ondas azules en degradado de opacidad
    Dawn,      // Alba: la linea del horizonte al amanecer
    Plumb,     // Nadir: la vertical y su punto mas bajo
};
void drawSignature(M5Canvas* canvas, Signature motif);

// Superficie elevada Material. Solo en las apps de configuracion y estado.
void drawCard(M5Canvas* canvas, int y, int height, uint16_t accent);
void drawActionButton(M5Canvas* canvas, int y, const char* label,
                      uint16_t accent, bool filled);
void drawStepper(M5Canvas* canvas, int x, int yUp, int yDown, uint16_t accent);
void drawStatusDot(M5Canvas* canvas, int x, int y, bool on, uint16_t accent);

void drawThickCircle(M5Canvas* canvas, int x, int y, int radius,
                     int thickness, uint16_t lineColor);

// Anillo con los dos bordes suavizados, para el patron "disco tenido + aro"
// que se repite en los nucleos de Fugaz y Aire, los chips de Alba, el boton de
// Onda, los medidores y los steppers. Dibuja tambien el interior, asi que
// sustituye a la pareja fillSmoothCircle + drawThickCircle: dos llamadas en vez
// de tres y sin los bordes dentados de fillArc. No sirve donde el anillo va
// sobre algo ya dibujado —anillos concentricos, firmas graficas—: ahi el
// interior se perderia y hay que seguir con drawThickCircle.
void drawSmoothRing(M5Canvas* canvas, int x, int y, int radius, int thickness,
                    uint16_t ringColor, uint16_t insideColor);
void drawAppIcon(M5Canvas* canvas, int appId, int x, int y, float scale,
                 uint16_t iconColor, float lineWidth = 3.0f);

// Carta de ajuste para diagnosticar la nitidez. Cada franja aisla una causa
// distinta, de modo que una foto de la pantalla basta para saber cual es.
// Se activa con -DAMANESER_TEST_PATTERN.
void drawTestPattern(M5Canvas* canvas);

// Instrumentacion: microsegundos gastados volcando las capas cacheadas (chrome
// e isotipo). Devuelve el acumulado y lo pone a cero.
uint32_t takeLayerMicros();

// ===========================================================================
// API HISTORICA
// Se conserva mientras quede codigo sin migrar a los roles tipograficos.
// ===========================================================================
constexpr int GOLDEN_MINOR = Y_PHI_MINOR;
constexpr int GOLDEN_MAJOR = Y_PHI_MAJOR;
constexpr int OUTER_RADIUS = R_SAFE;
constexpr int CONTENT_RADIUS = R_CROWN;
constexpr int HERO_RADIUS = R_HERO;
constexpr int ACTION_RADIUS = R_ACTION;
constexpr int CONTROL_RADIUS = R_CONTROL;
constexpr int DETAIL_RADIUS = R_DETAIL;
constexpr int TOUCH_RADIUS = R_TOUCH;
constexpr int MICRO_RADIUS = R_MICRO;
constexpr int CURVE_RADIUS = R_CHROME;

const lgfx::IFont* fontUiSmall();
const lgfx::IFont* fontUi();
const lgfx::IFont* fontUiBold();
const lgfx::IFont* fontDisplay();

void useFont(M5Canvas* canvas, const lgfx::IFont* font, float size = 1.0f);
void drawCentered(M5Canvas* canvas, const char* text, int x, int y,
                  const lgfx::IFont* font, float size, uint16_t textColor);
void drawTrackedText(M5Canvas* canvas, const char* text, int x, int y,
                     const lgfx::IFont* font, float size, uint16_t textColor,
                     float tracking = 1.6f);
// maxArc en radianes: 0 = sin limite. Si el rotulo barre mas arco del
// permitido, se reduce su tamano hasta caber.
void drawCurvedText(M5Canvas* canvas, const char* text, float radius,
                    float centerAngle, const lgfx::IFont* font, float size,
                    uint16_t textColor, bool top = false,
                    float tracking = 1.6f, float maxArc = 0.0f);

}  // namespace AmaneSerUI
