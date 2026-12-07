#include "apps/AppFlujo.h"

#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

namespace {
constexpr int BRUSH_OUTER_RADIUS = AmaneSerUI::R_DETAIL;
constexpr int BRUSH_MIDDLE_RADIUS = AmaneSerUI::R_TOUCH;
constexpr float VELOCITY_RESPONSE = 8.0f;
constexpr float MAX_BRUSH_SPEED = 233.0f;
constexpr float TILT_DEADZONE = 0.035f;
constexpr float PAINT_STEP = 3.0f;
constexpr uint32_t PAINT_INTERVAL_MS = 89;
constexpr float TRAVEL_RADIUS = 152.0f;
constexpr int CANVAS_CY = AmaneSerUI::CY + 22;  // 255: deja libres colores arriba e instrucciones abajo
constexpr int CANVAS_RING_R = 156;

// Parametros FLIP / PIC inspirados en STOPWATCH-FluidBox / esp32-fluidbox
constexpr int NUM_PARTICLES = 420;
constexpr int GRID_N = 32;
constexpr float CELL_H = 10.5f;
constexpr float DOMAIN_HALF = (GRID_N * CELL_H) * 0.5f; // 168 px
constexpr float VESSEL_RADIUS = 152.0f;
constexpr float PARTICLE_RADIUS = 4.2f;
constexpr float MIN_PARTICLE_DIST = 8.4f;
constexpr uint32_t STILLNESS_SETTLE_MS = 4500;
constexpr uint32_t STILLNESS_SLEEP_MS = 30000;

constexpr uint8_t CELL_SOLID = 0;
constexpr uint8_t CELL_AIR = 1;
constexpr uint8_t CELL_FLUID = 2;

constexpr int SWATCH_Y = 68;
constexpr int SWATCH_RING_R = 17;
constexpr int swatchX(int index) {
    return AmaneSerUI::CX + (index - 1) * AmaneSerUI::R_CONTROL;
}

float removeDeadzone(float value) {
    const float magnitude = fabsf(value);
    if (magnitude <= TILT_DEADZONE) return 0.0f;
    return copysignf(magnitude - TILT_DEADZONE, value);
}
}  // namespace

struct AppFlujo::FluidData {
    float px[NUM_PARTICLES];
    float py[NUM_PARTICLES];
    float vx[NUM_PARTICLES];
    float vy[NUM_PARTICLES];

    float u[GRID_N * GRID_N];
    float v[GRID_N * GRID_N];
    float du[GRID_N * GRID_N];
    float dv[GRID_N * GRID_N];
    float prevU[GRID_N * GRID_N];
    float prevV[GRID_N * GRID_N];
    uint8_t solid[GRID_N * GRID_N];
    uint8_t cellType[GRID_N * GRID_N];

    // Spatial hash para separacion rapida entre particulas
    int16_t head[GRID_N * GRID_N];
    int16_t next[NUM_PARTICLES];
};

AppFlujo::AppFlujo(SystemCore* sys)
    : system(sys), paintCanvas(nullptr), fluid(nullptr),
      mode(FlujoMode::FLUIDBOX), wetDrops{}, nextWetDrop(0),
      paintingStroke(false), lastDropSpawnX(AmaneSerUI::CX),
      lastDropSpawnY(AmaneSerUI::CY), pincelX(AmaneSerUI::CX),
      pincelY(AmaneSerUI::CY), velocityX(0.0f), velocityY(0.0f),
      filteredAccelX(0.0f), filteredAccelY(0.0f), filteredAccelZ(0.0f),
      tiltStrength(0.0f), lastStampX(AmaneSerUI::CX),
      lastStampY(AmaneSerUI::CY), prevMotionAx(0.0f), prevMotionAy(0.0f),
      prevMotionAz(1.0f), lastMotionAt(0), fluidSettled(false),
      prevTouchActive(false), prevTouchX(AmaneSerUI::CX),
      prevTouchY(AmaneSerUI::CY), colorActivo(0), primerFrame(true),
      penDown(true), hasPaint(false), imuAvailable(false), dataValid(false),
      firstSample(true), lastShake(0), lastSloshHapticAt(0), lastPhysicsAt(0),
      lastValidSampleAt(0), lastStampAt(0), colorLabelUntil(0),
      modeLabelUntil(0) {}

AppFlujo::~AppFlujo() {
    if (paintCanvas) {
        paintCanvas->deleteSprite();
        delete paintCanvas;
    }
    if (fluid) {
        heap_caps_free(fluid);
        fluid = nullptr;
    }
}

bool AppFlujo::ensureFluid() {
    if (fluid) return true;
    fluid = static_cast<FluidData*>(
        heap_caps_calloc(1, sizeof(FluidData), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!fluid) {
        fluid = static_cast<FluidData*>(calloc(1, sizeof(FluidData)));
    }
    if (!fluid) return false;

    for (int gy = 0; gy < GRID_N; ++gy) {
        for (int gx = 0; gx < GRID_N; ++gx) {
            const float cx = (gx + 0.5f) * CELL_H - DOMAIN_HALF;
            const float cy = (gy + 0.5f) * CELL_H - DOMAIN_HALF;
            const bool inside = (cx * cx + cy * cy) <=
                                (VESSEL_RADIUS + CELL_H * 0.5f) *
                                    (VESSEL_RADIUS + CELL_H * 0.5f) &&
                                gx > 0 && gx < GRID_N - 1 &&
                                gy > 0 && gy < GRID_N - 1;
            fluid->solid[gy * GRID_N + gx] = inside ? 1 : 0;
        }
    }
    resetFluid();
    return true;
}

void AppFlujo::resetFluid() {
    if (!fluid) return;
    memset(fluid->u, 0, sizeof(fluid->u));
    memset(fluid->v, 0, sizeof(fluid->v));

    // Sembrar las particulas en la mitad inferior de la vasija circular
    int idx = 0;
    const float spacing = MIN_PARTICLE_DIST * 0.96f;
    for (float y = VESSEL_RADIUS - PARTICLE_RADIUS; y >= -VESSEL_RADIUS && idx < NUM_PARTICLES; y -= spacing) {
        const float maxX = sqrtf(max(0.0f, (VESSEL_RADIUS - PARTICLE_RADIUS) *
                                               (VESSEL_RADIUS - PARTICLE_RADIUS) -
                                           y * y));
        const float rowJitter = ((idx & 1) ? 0.5f : -0.5f) * spacing * 0.35f;
        for (float x = -maxX + spacing * 0.5f; x <= maxX - spacing * 0.5f && idx < NUM_PARTICLES; x += spacing) {
            fluid->px[idx] = x + rowJitter;
            fluid->py[idx] = y;
            fluid->vx[idx] = 0.0f;
            fluid->vy[idx] = 0.0f;
            ++idx;
        }
    }
    while (idx < NUM_PARTICLES) {
        const float a = idx * 2.399963f; // angulo aureo
        const float r = 4.0f * sqrtf(static_cast<float>(idx % 90));
        fluid->px[idx] = cosf(a) * r;
        fluid->py[idx] = sinf(a) * r;
        fluid->vx[idx] = 0.0f;
        fluid->vy[idx] = 0.0f;
        ++idx;
    }
    fluidSettled = false;
}

void AppFlujo::ensurePaintCanvas() {
    if (paintCanvas) return;

    M5Canvas* candidate = new M5Canvas(&M5.Display);
    candidate->setPsram(true);
    candidate->setColorDepth(16);
    if (candidate->createSprite(AmaneSerUI::WIDTH,
                                AmaneSerUI::HEIGHT) == nullptr) {
        delete candidate;
        return;
    }
    paintCanvas = candidate;
    clearCanvas();
}

void AppFlujo::clearCanvas() {
    if (paintCanvas) {
        paintCanvas->fillSprite(AmaneSerUI::color(AmaneSerUI::PaletteColor::Surface));
    }
    memset(wetDrops, 0, sizeof(wetDrops));
    nextWetDrop = 0;
    paintingStroke = false;
    primerFrame = true;
    hasPaint = false;
    pincelX = AmaneSerUI::CX;
    pincelY = AmaneSerUI::CY;
    velocityX = 0.0f;
    velocityY = 0.0f;
    lastStampX = pincelX;
    lastStampY = pincelY;
    lastDropSpawnX = pincelX;
    lastDropSpawnY = pincelY;
    lastStampAt = millis();
}

void AppFlujo::onEnter() {
    ensureFluid();
    ensurePaintCanvas();
    gestures.reset();
    dataValid = false;
    firstSample = true;
    velocityX = 0.0f;
    velocityY = 0.0f;
    tiltStrength = 0.0f;
    fluidSettled = false;
    prevTouchActive = false;
    const uint32_t now = millis();
    lastPhysicsAt = now;
    lastValidSampleAt = now;
    lastMotionAt = now;
    imuAvailable = M5.Imu.isEnabled();
    if (!imuAvailable) {
        imuAvailable = M5.Imu.begin(&M5.In_I2C, M5.getBoard());
    }
    if (mode == FlujoMode::FLUIDBOX) {
        system->setImuGyroEnabled(true);
    }
    if (!paintCanvas) primerFrame = true;
    colorLabelUntil = now + 1500;
}

void AppFlujo::selectColor(int color) {
    color = (color % 3 + 3) % 3;
    if (color != colorActivo) {
        colorActivo = color;
        system->playHaptic(TICK_SUAVE);
    }
    colorLabelUntil = millis() + 1100;
}

void AppFlujo::stampWatercolorAt(M5Canvas* target, float cxF, float cyF,
                                 float baseR, uint16_t color, float alphaScale) {
    if (!target || alphaScale <= 0.02f) return;

    const int cx = lroundf(cxF);
    const int cy = lroundf(cyF);
    const int maxR = max(4, static_cast<int>(ceilf(baseR * 1.24f)));

    // Fase pseudoaleatoria por trazo para bordes organicos sin repeticion rigida
    static uint32_t washSeed = 0;
    const float phase = static_cast<float>(++washSeed) * 0.73f;

    const int x0 = max(0, cx - maxR);
    const int x1 = min(AmaneSerUI::WIDTH - 1, cx + maxR);
    const int y0 = max(0, cy - maxR);
    const int y1 = min(AmaneSerUI::HEIGHT - 1, cy + maxR);

    for (int py = y0; py <= y1; ++py) {
        const float dy = static_cast<float>(py - cy);
        for (int px = x0; px <= x1; ++px) {
            const float dx = static_cast<float>(px - cx);
            const float dist2 = dx * dx + dy * dy;
            if (dist2 > static_cast<float>(maxR * maxR)) continue;

            // Recorte limpio al lienzo circular para no manchar colores ni instrucciones
            const float rx = static_cast<float>(px - AmaneSerUI::CX);
            const float ry = static_cast<float>(py - CANVAS_CY);
            if (rx * rx + ry * ry > TRAVEL_RADIUS * TRAVEL_RADIUS) continue;

            const float dist = sqrtf(dist2);
            const float ang = atan2f(dy, dx);
            const float lobe = 1.0f + 0.14f * sinf(ang * 3.0f + phase) +
                               0.09f * cosf(ang * 5.0f - phase * 1.3f);
            const float effR = baseR * lobe;
            if (dist > effR) continue;

            const float u = dist / effR;  // 0 en el centro -> 1 en el borde humedo
            // Veladura translucida (mezcla real de pigmentos wet-on-wet)
            float alpha = 0.13f + 0.10f * (1.0f - u);
            // Anillo de pigmento en el borde (watercolor bloom)
            if (u > 0.70f) {
                const float tEdge = (u - 0.70f) / 0.30f;
                alpha += 0.13f * sinf(tEdge * static_cast<float>(M_PI));
            }
            // Grano sutil de papel humedo
            const uint32_t h = (static_cast<uint32_t>(px) * 73856093u) ^
                               (static_cast<uint32_t>(py) * 19349663u);
            const float grain = 0.85f + static_cast<float>(h & 15u) * (0.30f / 15.0f);
            alpha = constrain(alpha * grain * alphaScale, 0.03f, 0.38f);

            const uint16_t bg = target->readPixel(px, py);
            const uint16_t blended = AmaneSerUI::blend(bg, color, alpha);
            target->drawPixel(px, py, blended);
        }
    }

    lastStampX = cxF;
    lastStampY = cyF;
    lastStampAt = millis();
    hasPaint = true;
}

void AppFlujo::spawnWetDrop(float x, float y, float radius, uint16_t color) {
    WetDrop& d = wetDrops[nextWetDrop];
    nextWetDrop = (nextWetDrop + 1) % MAX_WET_DROPS;
    d.x = x;
    d.y = y;
    d.vx = 0.0f;
    d.vy = 0.0f;
    d.lastX = x;
    d.lastY = y;
    d.wetness = 1.0f;
    d.radius = radius;
    d.color = color;
    lastDropSpawnX = x;
    lastDropSpawnY = y;
}

void AppFlujo::stepWetPaint(float dt, float gravX, float gravY) {
    if (!paintCanvas) return;

    // Zona muerta suave para que sobre la mesa plana la pintura no escurra sola
    constexpr float FLOW_DEADZONE = 0.09f;
    const float gx = fabsf(gravX) > FLOW_DEADZONE
                         ? copysignf(fabsf(gravX) - FLOW_DEADZONE, gravX)
                         : 0.0f;
    const float gy = fabsf(gravY) > FLOW_DEADZONE
                         ? copysignf(fabsf(gravY) - FLOW_DEADZONE, gravY)
                         : 0.0f;
    const bool tilting = (gx != 0.0f || gy != 0.0f);

    for (int i = 0; i < MAX_WET_DROPS; ++i) {
        WetDrop& d = wetDrops[i];
        if (d.wetness <= 0.02f) continue;

        // Secado progresivo natural (~9 s en reposo, un poco mas rapido al correr)
        d.wetness -= dt * (tilting ? 0.14f : 0.08f);
        if (d.wetness <= 0.02f) {
            d.wetness = 0.0f;
            continue;
        }

        // Gravedad por inclinacion mueve las gotas humedas sobre el papel
        const float drag = expf(-3.8f * dt);
        d.vx = d.vx * drag + gx * 220.0f * dt;
        d.vy = d.vy * drag + gy * 220.0f * dt;
        d.x += d.vx * dt;
        d.y += d.vy * dt;

        // Contencion dentro del lienzo circular
        const float ox = d.x - AmaneSerUI::CX;
        const float oy = d.y - CANVAS_CY;
        const float dist = hypotf(ox, oy);
        if (dist > TRAVEL_RADIUS && dist > 0.0f) {
            const float nx = ox / dist;
            const float ny = oy / dist;
            d.x = AmaneSerUI::CX + nx * TRAVEL_RADIUS;
            d.y = CANVAS_CY + ny * TRAVEL_RADIUS;
            const float out = d.vx * nx + d.vy * ny;
            if (out > 0.0f) {
                d.vx -= out * nx;
                d.vy -= out * ny;
            }
        }

        const float moved = hypotf(d.x - d.lastX, d.y - d.lastY);
        if (moved >= 4.5f) {
            const float bleedR = max(5.0f, d.radius * (0.45f + 0.55f * d.wetness));
            stampWatercolorAt(paintCanvas, d.x, d.y, bleedR, d.color,
                              0.60f * d.wetness);
            d.lastX = d.x;
            d.lastY = d.y;
            d.wetness = max(0.0f, d.wetness - 0.028f);
        }
    }
}

void AppFlujo::stepFluid(float dt, float gxAcc, float gyAcc, float gyroZ,
                         bool touchDown, float tx, float ty,
                         float tvx, float tvy) {
    if (!fluid) return;

    constexpr float GRAVITY_SCALE = 1250.0f;
    const float gX = gxAcc * GRAVITY_SCALE;
    const float gY = gyAcc * GRAVITY_SCALE;
    const float swirl = constrain(gyroZ, -300.0f, 300.0f) * 0.032f;
    const float localTx = tx - AmaneSerUI::CX;
    const float localTy = ty - CANVAS_CY;
    const float wallR = VESSEL_RADIUS - PARTICLE_RADIUS;

    // 1. Integrar fuerzas externas (gravedad IMU + giro de muneca + dedo)
    for (int i = 0; i < NUM_PARTICLES; ++i) {
        float vx = fluid->vx[i] + (gX - fluid->py[i] * swirl) * dt;
        float vy = fluid->vy[i] + (gY + fluid->px[i] * swirl) * dt;

        if (touchDown) {
            const float dx = fluid->px[i] - localTx;
            const float dy = fluid->py[i] - localTy;
            const float d2 = dx * dx + dy * dy;
            constexpr float TOUCH_R = static_cast<float>(AmaneSerUI::R_CONTROL);
            if (d2 < TOUCH_R * TOUCH_R && d2 > 1.0f) {
                const float d = sqrtf(d2);
                const float falloff = 1.0f - d / TOUCH_R;
                vx += (tvx * 0.55f + (dx / d) * 180.0f) * falloff;
                vy += (tvy * 0.55f + (dy / d) * 180.0f) * falloff;
            }
        }

        fluid->vx[i] = vx;
        fluid->vy[i] = vy;
        fluid->px[i] += vx * dt;
        fluid->py[i] += vy * dt;
    }

    // 2. Separacion de particulas mediante Spatial Hash (2 pasadas)
    const float minDist2 = MIN_PARTICLE_DIST * MIN_PARTICLE_DIST;
    for (int iter = 0; iter < 2; ++iter) {
        memset(fluid->head, -1, sizeof(fluid->head));
        for (int i = 0; i < NUM_PARTICLES; ++i) {
            const int cx = constrain(
                static_cast<int>((fluid->px[i] + DOMAIN_HALF) / CELL_H), 0, GRID_N - 1);
            const int cy = constrain(
                static_cast<int>((fluid->py[i] + DOMAIN_HALF) / CELL_H), 0, GRID_N - 1);
            const int cell = cy * GRID_N + cx;
            fluid->next[i] = fluid->head[cell];
            fluid->head[cell] = static_cast<int16_t>(i);
        }

        for (int i = 0; i < NUM_PARTICLES; ++i) {
            const int cx = constrain(
                static_cast<int>((fluid->px[i] + DOMAIN_HALF) / CELL_H), 1, GRID_N - 2);
            const int cy = constrain(
                static_cast<int>((fluid->py[i] + DOMAIN_HALF) / CELL_H), 1, GRID_N - 2);

            for (int ny = cy - 1; ny <= cy + 1; ++ny) {
                for (int nx = cx - 1; nx <= cx + 1; ++nx) {
                    int j = fluid->head[ny * GRID_N + nx];
                    while (j >= 0) {
                        if (j > i) {
                            const float dx = fluid->px[j] - fluid->px[i];
                            const float dy = fluid->py[j] - fluid->py[i];
                            const float d2 = dx * dx + dy * dy;
                            if (d2 > 0.0001f && d2 < minDist2) {
                                const float d = sqrtf(d2);
                                const float push = 0.5f * (MIN_PARTICLE_DIST - d) / d;
                                const float ox = dx * push;
                                const float oy = dy * push;
                                fluid->px[i] -= ox;
                                fluid->py[i] -= oy;
                                fluid->px[j] += ox;
                                fluid->py[j] += oy;
                            }
                        }
                        j = fluid->next[j];
                    }
                }
            }
        }
    }

    // 3. Colision contra la pared circular de la vasija
    float maxWallHit = 0.0f;
    for (int i = 0; i < NUM_PARTICLES; ++i) {
        const float r2 = fluid->px[i] * fluid->px[i] + fluid->py[i] * fluid->py[i];
        if (r2 > wallR * wallR && r2 > 0.0f) {
            const float r = sqrtf(r2);
            const float nx = fluid->px[i] / r;
            const float ny = fluid->py[i] / r;
            fluid->px[i] = nx * wallR;
            fluid->py[i] = ny * wallR;
            const float vn = fluid->vx[i] * nx + fluid->vy[i] * ny;
            if (vn > 0.0f) {
                if (vn > maxWallHit) maxWallHit = vn;
                fluid->vx[i] -= 1.15f * vn * nx;
                fluid->vy[i] -= 1.15f * vn * ny;
            }
        }
    }
    if (maxWallHit > 290.0f && millis() - lastSloshHapticAt > 380) {
        lastSloshHapticAt = millis();
        system->playHaptic(TICK_SUAVE);
    }

    // 4. Transferencia Particulas -> Grilla (P2G)
    memset(fluid->u, 0, sizeof(fluid->u));
    memset(fluid->v, 0, sizeof(fluid->v));
    memset(fluid->du, 0, sizeof(fluid->du));
    memset(fluid->dv, 0, sizeof(fluid->dv));
    for (int c = 0; c < GRID_N * GRID_N; ++c) {
        fluid->cellType[c] = fluid->solid[c] ? CELL_AIR : CELL_SOLID;
    }

    const float invH = 1.0f / CELL_H;
    for (int i = 0; i < NUM_PARTICLES; ++i) {
        const float x = constrain(fluid->px[i] + DOMAIN_HALF, CELL_H,
                                  (GRID_N - 2) * CELL_H);
        const float y = constrain(fluid->py[i] + DOMAIN_HALF, CELL_H,
                                  (GRID_N - 2) * CELL_H);

        const int cx = static_cast<int>(x * invH);
        const int cy = static_cast<int>(y * invH);
        if (fluid->cellType[cy * GRID_N + cx] == CELL_AIR) {
            fluid->cellType[cy * GRID_N + cx] = CELL_FLUID;
        }

        // Componente U
        const int ux0 = min(cx, GRID_N - 2);
        const int uy0 = min(static_cast<int>((y - 0.5f * CELL_H) * invH), GRID_N - 2);
        const float txU = (x - ux0 * CELL_H) * invH;
        const float tyU = ((y - 0.5f * CELL_H) - uy0 * CELL_H) * invH;
        const float wU00 = (1.0f - txU) * (1.0f - tyU);
        const float wU10 = txU * (1.0f - tyU);
        const float wU01 = (1.0f - txU) * tyU;
        const float wU11 = txU * tyU;
        const int cU = uy0 * GRID_N + ux0;
        fluid->u[cU] += fluid->vx[i] * wU00;             fluid->du[cU] += wU00;
        fluid->u[cU + 1] += fluid->vx[i] * wU10;         fluid->du[cU + 1] += wU10;
        fluid->u[cU + GRID_N] += fluid->vx[i] * wU01;    fluid->du[cU + GRID_N] += wU01;
        fluid->u[cU + GRID_N + 1] += fluid->vx[i] * wU11; fluid->du[cU + GRID_N + 1] += wU11;

        // Componente V
        const int vx0 = min(static_cast<int>((x - 0.5f * CELL_H) * invH), GRID_N - 2);
        const int vy0 = min(cy, GRID_N - 2);
        const float txV = ((x - 0.5f * CELL_H) - vx0 * CELL_H) * invH;
        const float tyV = (y - vy0 * CELL_H) * invH;
        const float wV00 = (1.0f - txV) * (1.0f - tyV);
        const float wV10 = txV * (1.0f - tyV);
        const float wV01 = (1.0f - txV) * tyV;
        const float wV11 = txV * tyV;
        const int cV = vy0 * GRID_N + vx0;
        fluid->v[cV] += fluid->vy[i] * wV00;             fluid->dv[cV] += wV00;
        fluid->v[cV + 1] += fluid->vy[i] * wV10;         fluid->dv[cV + 1] += wV10;
        fluid->v[cV + GRID_N] += fluid->vy[i] * wV01;    fluid->dv[cV + GRID_N] += wV01;
        fluid->v[cV + GRID_N + 1] += fluid->vy[i] * wV11; fluid->dv[cV + GRID_N + 1] += wV11;
    }

    for (int c = 0; c < GRID_N * GRID_N; ++c) {
        if (!fluid->solid[c]) {
            fluid->u[c] = 0.0f;
            fluid->v[c] = 0.0f;
        } else {
            if (fluid->du[c] > 0.0001f) fluid->u[c] /= fluid->du[c];
            if (fluid->dv[c] > 0.0001f) fluid->v[c] /= fluid->dv[c];
        }
    }
    memcpy(fluid->prevU, fluid->u, sizeof(fluid->u));
    memcpy(fluid->prevV, fluid->v, sizeof(fluid->v));

    // 5. Proyeccion de Incompresibilidad (Gauss-Seidel estable)
    for (int iter = 0; iter < 6; ++iter) {
        for (int gy = 1; gy < GRID_N - 1; ++gy) {
            for (int gx = 1; gx < GRID_N - 1; ++gx) {
                const int idx = gy * GRID_N + gx;
                if (fluid->cellType[idx] != CELL_FLUID) continue;

                const int sL = fluid->solid[idx - 1];
                const int sR = fluid->solid[idx + 1];
                const int sT = fluid->solid[idx - GRID_N];
                const int sB = fluid->solid[idx + GRID_N];
                const int sSum = sL + sR + sT + sB;
                if (sSum == 0) continue;

                const float div = (fluid->u[idx + 1] - fluid->u[idx] +
                                   fluid->v[idx + GRID_N] - fluid->v[idx]);
                const float p = -div / static_cast<float>(sSum) * 1.50f;

                fluid->u[idx] -= sL * p;
                fluid->u[idx + 1] += sR * p;
                fluid->v[idx] -= sT * p;
                fluid->v[idx + GRID_N] += sB * p;
            }
        }
    }

    // 6. Transferencia Grilla -> Particulas (G2P: 88% FLIP + 12% PIC)
    constexpr float FLIP_RATIO = 0.88f;
    float maxSpeed2 = 0.0f;
    for (int i = 0; i < NUM_PARTICLES; ++i) {
        const float x = constrain(fluid->px[i] + DOMAIN_HALF, CELL_H,
                                  (GRID_N - 2) * CELL_H);
        const float y = constrain(fluid->py[i] + DOMAIN_HALF, CELL_H,
                                  (GRID_N - 2) * CELL_H);

        const int ux0 = min(static_cast<int>(x * invH), GRID_N - 2);
        const int uy0 = min(static_cast<int>((y - 0.5f * CELL_H) * invH), GRID_N - 2);
        const float txU = (x - ux0 * CELL_H) * invH;
        const float tyU = ((y - 0.5f * CELL_H) - uy0 * CELL_H) * invH;
        const int cU = uy0 * GRID_N + ux0;
        const float picU =
            fluid->u[cU] * (1.0f - txU) * (1.0f - tyU) +
            fluid->u[cU + 1] * txU * (1.0f - tyU) +
            fluid->u[cU + GRID_N] * (1.0f - txU) * tyU +
            fluid->u[cU + GRID_N + 1] * txU * tyU;
        const float dU =
            (fluid->u[cU] - fluid->prevU[cU]) * (1.0f - txU) * (1.0f - tyU) +
            (fluid->u[cU + 1] - fluid->prevU[cU + 1]) * txU * (1.0f - tyU) +
            (fluid->u[cU + GRID_N] - fluid->prevU[cU + GRID_N]) * (1.0f - txU) * tyU +
            (fluid->u[cU + GRID_N + 1] - fluid->prevU[cU + GRID_N + 1]) * txU * tyU;

        const int vx0 = min(static_cast<int>((x - 0.5f * CELL_H) * invH), GRID_N - 2);
        const int vy0 = min(static_cast<int>(y * invH), GRID_N - 2);
        const float txV = ((x - 0.5f * CELL_H) - vx0 * CELL_H) * invH;
        const float tyV = (y - vy0 * CELL_H) * invH;
        const int cV = vy0 * GRID_N + vx0;
        const float picV =
            fluid->v[cV] * (1.0f - txV) * (1.0f - tyV) +
            fluid->v[cV + 1] * txV * (1.0f - tyV) +
            fluid->v[cV + GRID_N] * (1.0f - txV) * tyV +
            fluid->v[cV + GRID_N + 1] * txV * tyV;
        const float dV =
            (fluid->v[cV] - fluid->prevV[cV]) * (1.0f - txV) * (1.0f - tyV) +
            (fluid->v[cV + 1] - fluid->prevV[cV + 1]) * txV * (1.0f - tyV) +
            (fluid->v[cV + GRID_N] - fluid->prevV[cV + GRID_N]) * (1.0f - txV) * tyV +
            (fluid->v[cV + GRID_N + 1] - fluid->prevV[cV + GRID_N + 1]) * txV * tyV;

        fluid->vx[i] = ((1.0f - FLIP_RATIO) * picU +
                        FLIP_RATIO * (fluid->vx[i] + dU)) * 0.992f;
        fluid->vy[i] = ((1.0f - FLIP_RATIO) * picV +
                        FLIP_RATIO * (fluid->vy[i] + dV)) * 0.992f;

        const float sp2 = fluid->vx[i] * fluid->vx[i] + fluid->vy[i] * fluid->vy[i];
        if (sp2 > maxSpeed2) maxSpeed2 = sp2;
    }

    if (millis() - lastMotionAt > STILLNESS_SETTLE_MS && maxSpeed2 < 25.0f) {
        fluidSettled = true;
    }
}

void AppFlujo::update() {
    const uint32_t now = millis();
    const auto touch = M5.Touch.getDetail();
    const bool touchDown = touch.isPressed();
    float tvx = 0.0f;
    float tvy = 0.0f;
    if (touchDown) {
        if (prevTouchActive) {
            tvx = (touch.x - prevTouchX) * 30.0f;
            tvy = (touch.y - prevTouchY) * 30.0f;
        }
        prevTouchX = touch.x;
        prevTouchY = touch.y;
        prevTouchActive = true;
        lastMotionAt = now;
        fluidSettled = false;
        if (mode == FlujoMode::FLUIDBOX) system->setImuGyroEnabled(true);
    } else {
        prevTouchActive = false;
    }

    const AmaneSerUI::Gesture gesture = gestures.update();
    if (gesture.kind == AmaneSerUI::Gesture::Kind::TAP) {
        for (int i = 0; i < 3; ++i) {
            if (AmaneSerUI::hitCircle(gesture.x, gesture.y, swatchX(i),
                                      SWATCH_Y, AmaneSerUI::R_TOUCH)) {
                selectColor(i);
                break;
            }
        }
    }

    // En modo Acuarela: pintar directamente con el dedo en la pantalla
    if (mode == FlujoMode::WATERCOLOR && paintCanvas) {
        if (touchDown) {
            bool onSwatch = false;
            for (int i = 0; i < 3; ++i) {
                if (AmaneSerUI::hitCircle(touch.x, touch.y, swatchX(i),
                                          SWATCH_Y, AmaneSerUI::R_TOUCH)) {
                    onSwatch = true;
                    break;
                }
            }
            if (!onSwatch) {
                float fx = static_cast<float>(touch.x);
                float fy = static_cast<float>(touch.y);
                const float ox = fx - AmaneSerUI::CX;
                const float oy = fy - CANVAS_CY;
                const float dist = hypotf(ox, oy);
                if (dist > TRAVEL_RADIUS && dist > 0.0f) {
                    fx = AmaneSerUI::CX + (ox / dist) * TRAVEL_RADIUS;
                    fy = CANVAS_CY + (oy / dist) * TRAVEL_RADIUS;
                }
                const uint16_t palette[] = {
                    AmaneSerUI::color(AmaneSerUI::PaletteColor::Accent),
                    AmaneSerUI::color(AmaneSerUI::PaletteColor::Highlight),
                    AmaneSerUI::color(AmaneSerUI::PaletteColor::Danger)
                };
                const uint16_t activeColor = palette[colorActivo];
                pincelX = fx;
                pincelY = fy;
                if (!paintingStroke) {
                    paintingStroke = true;
                    stampWatercolorAt(paintCanvas, fx, fy, 17.0f, activeColor, 1.0f);
                    spawnWetDrop(fx, fy, 15.0f, activeColor);
                } else {
                    const float seg = hypotf(fx - lastStampX, fy - lastStampY);
                    if (seg >= 7.0f) {
                        const int steps = min(6, max(1, static_cast<int>(seg / 7.0f)));
                        const float startX = lastStampX;
                        const float startY = lastStampY;
                        const float brushR = constrain(18.0f - seg * 0.14f, 10.0f, 18.0f);
                        for (int s = 1; s <= steps; ++s) {
                            const float t = static_cast<float>(s) / static_cast<float>(steps);
                            const float ix = startX + (fx - startX) * t;
                            const float iy = startY + (fy - startY) * t;
                            stampWatercolorAt(paintCanvas, ix, iy, brushR, activeColor, 0.92f);
                        }
                    }
                    if (hypotf(fx - lastDropSpawnX, fy - lastDropSpawnY) >= 18.0f) {
                        spawnWetDrop(fx, fy, 14.0f, activeColor);
                    }
                }
            }
        } else {
            paintingStroke = false;
        }
    }

    if (!imuAvailable) return;

    float accelX = 0.0f, accelY = 0.0f, accelZ = 0.0f;
    const bool sampleRead = M5.Imu.getAccelData(&accelX, &accelY, &accelZ);
    float gyroX = 0.0f, gyroY = 0.0f, gyroZ = 0.0f;
    if (mode == FlujoMode::FLUIDBOX && system->isImuGyroEnabled()) {
        M5.Imu.getGyroData(&gyroX, &gyroY, &gyroZ);
    }

    accelX *= AmaneSerUI::IMU_SCREEN_X;
    accelY *= AmaneSerUI::IMU_SCREEN_Y;
    const float magnitude = sqrtf(accelX * accelX + accelY * accelY +
                                  accelZ * accelZ);
    const bool finiteSample = isfinite(accelX) && isfinite(accelY) &&
                              isfinite(accelZ) && magnitude > 0.20f &&
                              magnitude < 3.20f;
    if (!sampleRead || !finiteSample) {
        if (now - lastValidSampleAt > 900) dataValid = false;
        return;
    }
    dataValid = true;
    lastValidSampleAt = now;

    // Detector de movimiento / quietud por ancla de inclinacion (evita que
    // inclinaciones lentas y suaves queden por debajo del umbral entre frames)
    if (firstSample) {
        prevMotionAx = accelX;
        prevMotionAy = accelY;
        prevMotionAz = accelZ;
    }
    const float motionDelta =
        fabsf(accelX - prevMotionAx) + fabsf(accelY - prevMotionAy) +
        fabsf(accelZ - prevMotionAz) +
        (fabsf(gyroX) + fabsf(gyroY) + fabsf(gyroZ)) * 0.003f;

    if (motionDelta > 0.045f) {
        prevMotionAx = accelX;
        prevMotionAy = accelY;
        prevMotionAz = accelZ;
        lastMotionAt = now;
        fluidSettled = false;
        if (mode == FlujoMode::FLUIDBOX) system->setImuGyroEnabled(true);
        system->notifyActivity();
    } else if (now - lastMotionAt >= STILLNESS_SLEEP_MS) {
        // 30 s sin movimiento ni toques: apagar giroscopio y permitir reposo
        system->setImuGyroEnabled(false);
        fluidSettled = true;
        if (!system->isBatteryCharging() && !system->isBatteryFull()) {
            system->sleepDevice(true);
            return;
        }
    }

    if ((magnitude > 1.85f || magnitude < 0.22f) && now - lastShake > 1000) {
        if (mode == FlujoMode::FLUIDBOX) {
            // En FluidBox la sacudida agita el liquido; en Acuarela limpia
            if (fluid) {
                for (int i = 0; i < NUM_PARTICLES; ++i) {
                    fluid->vx[i] += ((i % 7) - 3) * 95.0f;
                    fluid->vy[i] -= 260.0f;
                }
            }
            fluidSettled = false;
        } else {
            clearCanvas();
        }
        lastShake = now;
        system->playHaptic(DOBLE_PULSO);
    }

    if (firstSample) {
        filteredAccelX = accelX;
        filteredAccelY = accelY;
        filteredAccelZ = accelZ;
        firstSample = false;
    } else {
        constexpr float FILTER_ALPHA = 0.35f;
        filteredAccelX += (accelX - filteredAccelX) * FILTER_ALPHA;
        filteredAccelY += (accelY - filteredAccelY) * FILTER_ALPHA;
        filteredAccelZ += (accelZ - filteredAccelZ) * FILTER_ALPHA;
    }

    const float dt = constrain((now - lastPhysicsAt) / 1000.0f, 0.004f, 0.036f);
    lastPhysicsAt = now;

    // Rotacion de 90 grados del BMI270 respecto a la pantalla del StopWatch:
    // gravX = +filteredAccelY (izquierda/derecha), gravY = -filteredAccelX (arriba/abajo)
    const float gravX = filteredAccelY;
    const float gravY = -filteredAccelX;

    if (mode == FlujoMode::FLUIDBOX) {
        if (!fluidSettled) {
            stepFluid(dt, gravX, gravY, gyroZ,
                      touchDown, touch.x, touch.y, tvx, tvy);
        }
        return;
    }

    // --- Fisica del Modo Acuarela: la inclinacion mueve la pintura humeda ---
    stepWetPaint(dt, gravX, gravY);
}

void AppFlujo::drawFluid(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    AmaneSerUI::drawThickCircle(
        canvas, AmaneSerUI::CX, CANVAS_CY,
        CANVAS_RING_R,
        AmaneSerUI::STROKE_FINE,
        AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Structure), 170));

    if (!fluid) return;

    uint16_t baseColor = AmaneSerUI::color(PaletteColor::Accent);
    uint16_t crestColor = AmaneSerUI::color(PaletteColor::OnSurface);
    if (colorActivo == 1) {
        baseColor = AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Highlight), 185);
        crestColor = AmaneSerUI::color(PaletteColor::OnSurface);
    } else if (colorActivo == 2) {
        baseColor = AmaneSerUI::color(PaletteColor::Ember);
        crestColor = AmaneSerUI::color(PaletteColor::Highlight);
    }

    const uint16_t midColor = AmaneSerUI::blend(baseColor, crestColor, 0.45f);
    for (int i = 0; i < NUM_PARTICLES; ++i) {
        const int sx = AmaneSerUI::CX + static_cast<int>(lroundf(fluid->px[i]));
        const int sy = CANVAS_CY + static_cast<int>(lroundf(fluid->py[i]));
        const float sp2 = fluid->vx[i] * fluid->vx[i] + fluid->vy[i] * fluid->vy[i];
        const uint16_t pColor = sp2 > 36000.0f ? crestColor
                              : sp2 > 9000.0f  ? midColor
                                               : baseColor;
        canvas->fillCircle(sx, sy, 4, pColor);
    }
}

void AppFlujo::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    const uint16_t palette[] = {
        AmaneSerUI::color(PaletteColor::Accent),
        AmaneSerUI::color(PaletteColor::Highlight),
        AmaneSerUI::color(PaletteColor::Danger)
    };

    if (!imuAvailable || !dataValid) {
        canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
        AmaneSerUI::drawSensorError(canvas, "IMU",
                                    imuAvailable ? "SIN DATOS"
                                                 : "NO DETECTADA");
        AmaneSerUI::drawAppFrame(canvas, "FLUJO", "NECESITA EL SENSOR",
                                 AmaneSerUI::color(PaletteColor::Danger));
        return;
    }

    if (mode == FlujoMode::FLUIDBOX) {
        drawFluid(canvas);
    } else {
        if (paintCanvas) {
            paintCanvas->pushSprite(canvas, 0, 0);
        } else if (primerFrame) {
            canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
            primerFrame = false;
        }
        // Aro discreto del lienzo ampliado (sin tapar selector ni instrucciones)
        AmaneSerUI::drawThickCircle(
            canvas, AmaneSerUI::CX, CANVAS_CY,
            CANVAS_RING_R,
            AmaneSerUI::STROKE_FINE,
            AmaneSerUI::dim(AmaneSerUI::color(PaletteColor::Structure), 110));

        // Brillo sutil en las gotas todavia humedas que corren al inclinar
        for (int i = 0; i < MAX_WET_DROPS; ++i) {
            const WetDrop& d = wetDrops[i];
            if (d.wetness > 0.28f) {
                const uint8_t sheen = static_cast<uint8_t>(d.wetness * 140.0f);
                canvas->fillCircle(lroundf(d.x), lroundf(d.y), 2,
                                   AmaneSerUI::dim(d.color, sheen));
            }
        }

        // Aro del pincel solo mientras el dedo pinta
        if (paintingStroke) {
            const int brushX = lroundf(pincelX);
            const int brushY = lroundf(pincelY);
            AmaneSerUI::drawThickCircle(canvas, brushX, brushY, AmaneSerUI::R_TOUCH,
                                        AmaneSerUI::STROKE_FINE,
                                        AmaneSerUI::dim(palette[colorActivo], 210));
        }
    }

    for (int i = 0; i < 3; ++i) {
        const int x = swatchX(i);
        if (i == colorActivo) {
            AmaneSerUI::drawThickCircle(
                canvas, x, SWATCH_Y, SWATCH_RING_R,
                AmaneSerUI::STROKE_REGULAR,
                AmaneSerUI::color(PaletteColor::OnSurface));
        }
        canvas->fillSmoothCircle(x, SWATCH_Y, AmaneSerUI::R_MICRO - 1, palette[i]);
    }

    if (static_cast<int32_t>(modeLabelUntil - millis()) > 0) {
        AmaneSerUI::drawTextTracked(
            canvas,
            mode == FlujoMode::FLUIDBOX ? "FLUIDBOX"
                                        : system->tr("ACUARELA", "WATERCOLOR"),
            AmaneSerUI::CX, AmaneSerUI::Y_UPPER, TextRole::Label,
            AmaneSerUI::color(PaletteColor::OnSurface));
    } else if (static_cast<int32_t>(colorLabelUntil - millis()) > 0) {
        const char* colorNamesEs[] = {"AGUA", "ORO", "MAGMA"};
        const char* colorNamesEn[] = {"WATER", "GOLD", "MAGMA"};
        AmaneSerUI::drawTextTracked(
            canvas, system->isEnglish() ? colorNamesEn[colorActivo] : colorNamesEs[colorActivo],
            AmaneSerUI::CX, AmaneSerUI::Y_UPPER,
            TextRole::Label, palette[colorActivo]);
    }

    const char* hint =
        mode == FlujoMode::FLUIDBOX
            ? system->tr("INCLINA  |  B: ACUARELA", "TILT  |  B: WATERCOLOR")
            : system->tr("PINTA · INCLINA  |  B: FLUIDO", "PAINT · TILT  |  B: FLUID");
    // Titulo e instrucciones en Caption (13 px) sobre R_BAND_INNER (199 px)
    // para maximizar el lienzo circular sin invadir colores ni texto.
    AmaneSerUI::drawTextCurved(canvas, "FLUJO", AmaneSerUI::R_BAND_INNER, -M_PI_2,
                               TextRole::Caption,
                               AmaneSerUI::color(PaletteColor::OnSurfaceDim),
                               true, AmaneSerUI::arcRadians(AmaneSerUI::ARC_MARK));
    AmaneSerUI::drawTextCurved(canvas, hint, AmaneSerUI::R_BAND_INNER, M_PI_2,
                               TextRole::Caption, palette[colorActivo],
                               false, AmaneSerUI::arcRadians(AmaneSerUI::ARC_TITLE));
}

void AppFlujo::onExit() {
    gestures.reset();
    velocityX = 0.0f;
    velocityY = 0.0f;
    prevTouchActive = false;
    system->setImuGyroEnabled(false);
}

void AppFlujo::onButtonB() {
    mode = (mode == FlujoMode::FLUIDBOX) ? FlujoMode::WATERCOLOR
                                         : FlujoMode::FLUIDBOX;
    system->setImuGyroEnabled(mode == FlujoMode::FLUIDBOX);
    fluidSettled = false;
    lastMotionAt = millis();
    modeLabelUntil = lastMotionAt + 1300;
    system->playHaptic(CONFIRMACION);
}
