#ifdef AMANESER_ENABLE_PC_APPS
#include "apps/AppFugaz.h"

#include <WiFiClient.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <time.h>

namespace {
constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t CHUNK_SAMPLES = 512;
constexpr size_t MAX_RECORD_SECONDS = 60;
constexpr size_t MAX_RECORD_SAMPLES = SAMPLE_RATE * MAX_RECORD_SECONDS;
constexpr size_t MIN_RECORD_SAMPLES = SAMPLE_RATE / 2;

void writeLe16(uint8_t* target, uint16_t value) {
    target[0] = value & 0xFF;
    target[1] = (value >> 8) & 0xFF;
}

void writeLe32(uint8_t* target, uint32_t value) {
    target[0] = value & 0xFF;
    target[1] = (value >> 8) & 0xFF;
    target[2] = (value >> 16) & 0xFF;
    target[3] = (value >> 24) & 0xFF;
}

void makeWavHeader(uint8_t* header, uint32_t dataBytes) {
    memcpy(header, "RIFF", 4);
    writeLe32(header + 4, 36U + dataBytes);
    memcpy(header + 8, "WAVEfmt ", 8);
    writeLe32(header + 16, 16);
    writeLe16(header + 20, 1);
    writeLe16(header + 22, 1);
    writeLe32(header + 24, SAMPLE_RATE);
    writeLe32(header + 28, SAMPLE_RATE * sizeof(int16_t));
    writeLe16(header + 32, sizeof(int16_t));
    writeLe16(header + 34, 16);
    memcpy(header + 36, "data", 4);
    writeLe32(header + 40, dataBytes);
}
}  // namespace

AppFugaz::AppFugaz(SystemCore* sys)
    : system(sys), state(FUGAZ_REPOSO), stateTimer(0), audioSamples(nullptr),
      sampleCapacity(0), samplesQueued(0), lastAnalyzedSamples(0),
      micEnergy(0.0f), stoppingMic(false), uploadInProgress(false),
      uploadFinished(false), uploadSucceeded(false), uploadHttpCode(0) {}

AppFugaz::~AppFugaz() {
    if (M5.Mic.isRunning()) M5.Mic.end();
    if (!uploadInProgress) releaseAudio();
}

void AppFugaz::onEnter() {
    stateTimer = millis();
    if (uploadInProgress) {
        state = FUGAZ_GUARDANDO;
    } else if (uploadFinished) {
        uploadFinished = false;
        if (uploadSucceeded) {
            releaseAudio();
            state = FUGAZ_CHECK;
        } else {
            state = FUGAZ_ERROR_ENVIO;
        }
    } else if (audioSamples && samplesQueued >= MIN_RECORD_SAMPLES) {
        state = FUGAZ_ERROR_ENVIO;
    } else {
        state = FUGAZ_REPOSO;
    }
}

bool AppFugaz::beginRecording() {
    if (uploadInProgress) return false;
    releaseAudio();

    sampleCapacity = MAX_RECORD_SAMPLES;
    const size_t bytes = sampleCapacity * sizeof(int16_t);
    audioSamples = static_cast<int16_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!audioSamples) {
        Serial.printf("[Fugaz] Sin PSRAM para %u bytes de audio\n",
                      static_cast<unsigned>(bytes));
        sampleCapacity = 0;
        return false;
    }

    samplesQueued = 0;
    lastAnalyzedSamples = 0;
    micEnergy = 0.0f;
    stoppingMic = false;
    uploadFinished = false;
    uploadSucceeded = false;
    uploadHttpCode = 0;

    // El codec del StopWatch comparte I2S entre altavoz y micrófono.
    M5.Speaker.end();
    delay(8);
    if (!M5.Mic.begin()) {
        Serial.println("[Fugaz] No se pudo iniciar el microfono ES8311");
        M5.Speaker.begin();
        releaseAudio();
        return false;
    }

    Serial.printf("[Fugaz] Grabacion local iniciada: %u Hz, max %u s\n",
                  SAMPLE_RATE, static_cast<unsigned>(MAX_RECORD_SECONDS));
    return true;
}

void AppFugaz::queueAudioBlocks() {
    if (state != FUGAZ_GRABANDO || !audioSamples) return;

    // Mic_Class dispone de dos ranuras. Mantener ambas alimentadas evita huecos
    // aunque la interfaz se dibuje a 30 FPS.
    for (int slot = 0; slot < 2 && M5.Mic.isRecording() < 2; ++slot) {
        if (samplesQueued + CHUNK_SAMPLES > sampleCapacity) {
            stopRecording();
            break;
        }
        if (!M5.Mic.record(audioSamples + samplesQueued, CHUNK_SAMPLES,
                           SAMPLE_RATE, false)) {
            break;
        }
        samplesQueued += CHUNK_SAMPLES;
    }

    const size_t pendingSamples =
        min(static_cast<size_t>(M5.Mic.isRecording()), static_cast<size_t>(2)) *
        CHUNK_SAMPLES;
    const size_t completedSamples = samplesQueued >= pendingSamples
                                        ? samplesQueued - pendingSamples : 0;
    if (completedSamples >= CHUNK_SAMPLES &&
        completedSamples != lastAnalyzedSamples) {
        const int16_t* block = audioSamples + completedSamples - CHUNK_SAMPLES;
        uint32_t average = 0;
        for (size_t i = 0; i < CHUNK_SAMPLES; i += 4) {
            average += abs(static_cast<int>(block[i]));
        }
        average /= CHUNK_SAMPLES / 4;
        const float level = constrain(average / 7000.0f, 0.04f, 1.0f);
        micEnergy = micEnergy * 0.55f + level * 0.45f;
        lastAnalyzedSamples = completedSamples;
    } else {
        micEnergy *= 0.94f;
    }
}

void AppFugaz::stopRecording() {
    if (state != FUGAZ_GRABANDO) return;
    state = FUGAZ_GUARDANDO;
    stateTimer = millis();
    stoppingMic = true;
    system->playHaptic(DOBLE_PULSO);
}

void AppFugaz::finishMicCapture() {
    if (!stoppingMic || M5.Mic.isRecording()) return;
    M5.Mic.end();
    // Antes se reabria aqui el altavoz. Ya no hace falta: SystemCore::playMelody
    // llama a begin() por su cuenta, y dejarlo abierto solo mantenia encendidos
    // el codec y el amplificador hasta que el temporizador de silencio los
    // cerraba unos segundos despues.
    stoppingMic = false;

    if (samplesQueued < MIN_RECORD_SAMPLES) {
        state = FUGAZ_ERROR_MIC;
        stateTimer = millis();
        releaseAudio();
        system->playHaptic(DOBLE_PULSO);
        return;
    }

    Serial.printf("[Fugaz] Capturados %u samples (%.1f s)\n",
                  static_cast<unsigned>(samplesQueued),
                  samplesQueued / static_cast<float>(SAMPLE_RATE));
    if (!beginUpload()) {
        state = FUGAZ_ERROR_ENVIO;
        stateTimer = millis();
        system->playHaptic(DOBLE_PULSO);
    }
}

void AppFugaz::uploadTask(void* context) {
    auto* app = static_cast<AppFugaz*>(context);
    app->uploadSucceeded = app->uploadRecording();
    app->uploadInProgress = false;
    app->uploadFinished = true;
    vTaskDelete(nullptr);
}

bool AppFugaz::beginUpload() {
    if (!audioSamples || samplesQueued == 0 || uploadInProgress ||
        !system->isFugazUploadReady()) {
        return false;
    }

    uploadFinished = false;
    uploadSucceeded = false;
    uploadHttpCode = 0;
    uploadInProgress = true;
    state = FUGAZ_GUARDANDO;
    stateTimer = millis();
    if (xTaskCreate(uploadTask, "fugaz_upload", 7168, this, 2, nullptr) !=
        pdPASS) {
        uploadInProgress = false;
        uploadHttpCode = -4;
        return false;
    }
    return true;
}

bool AppFugaz::uploadRecording() {
    const IPAddress address = system->getPcAddress();
    if (!system->isFugazUploadReady() ||
        (address[0] == 0 && address[1] == 0 &&
         address[2] == 0 && address[3] == 0)) {
        uploadHttpCode = -1;
        return false;
    }

    char filename[48];
    time_t now;
    time(&now);
    struct tm localTime;
    if (now > 1577836800 && localtime_r(&now, &localTime)) {
        strftime(filename, sizeof(filename), "nota_fugaz_%Y%m%d_%H%M%S.wav",
                 &localTime);
    } else {
        snprintf(filename, sizeof(filename), "nota_fugaz_%010lu.wav",
                 static_cast<unsigned long>(millis()));
    }

    WiFiClient client;
    client.setTimeout(10000);
    const uint16_t port = system->getFugazUploadPort();
    if (!client.connect(address, port)) {
        uploadHttpCode = -1;
        Serial.printf("[Fugaz] PC %s:%u no acepta la conexion\n",
                      address.toString().c_str(), port);
        return false;
    }

    const uint32_t dataBytes =
        static_cast<uint32_t>(samplesQueued * sizeof(int16_t));
    const uint32_t contentBytes = 44U + dataBytes;
    client.print("POST /fugaz/upload HTTP/1.1\r\n");
    client.printf("Host: %s:%u\r\n", address.toString().c_str(), port);
    client.print("Content-Type: audio/wav\r\n");
    client.printf("Content-Length: %lu\r\n",
                  static_cast<unsigned long>(contentBytes));
    client.printf("X-Fugaz-Filename: %s\r\n", filename);
    client.print("Connection: close\r\n\r\n");

    uint8_t wavHeader[44];
    makeWavHeader(wavHeader, dataBytes);
    if (client.write(wavHeader, sizeof(wavHeader)) != sizeof(wavHeader)) {
        uploadHttpCode = -2;
        client.stop();
        return false;
    }

    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(audioSamples);
    size_t sent = 0;
    while (sent < dataBytes && client.connected()) {
        const size_t block = min(static_cast<size_t>(4096),
                                 static_cast<size_t>(dataBytes) - sent);
        const size_t written = client.write(bytes + sent, block);
        if (written == 0) {
            uploadHttpCode = -2;
            client.stop();
            return false;
        }
        sent += written;
        delay(1);
    }
    if (sent != dataBytes) {
        uploadHttpCode = -2;
        client.stop();
        return false;
    }

    const uint32_t responseDeadline = millis() + 12000U;
    while (!client.available() && client.connected() &&
           static_cast<int32_t>(millis() - responseDeadline) < 0) {
        delay(10);
    }
    if (!client.available()) {
        uploadHttpCode = -3;
        client.stop();
        return false;
    }

    const String statusLine = client.readStringUntil('\n');
    const int firstSpace = statusLine.indexOf(' ');
    uploadHttpCode = firstSpace >= 0
                         ? statusLine.substring(firstSpace + 1).toInt() : -3;
    client.stop();
    Serial.printf("[Fugaz] %s -> HTTP %d (%lu bytes)\n", filename,
                  uploadHttpCode, static_cast<unsigned long>(contentBytes));
    return uploadHttpCode >= 200 && uploadHttpCode < 300;
}

void AppFugaz::releaseAudio() {
    if (audioSamples) {
        heap_caps_free(audioSamples);
        audioSamples = nullptr;
    }
    sampleCapacity = 0;
    samplesQueued = 0;
    lastAnalyzedSamples = 0;
}

void AppFugaz::toggleRecording() {
    if (state == FUGAZ_REPOSO || state == FUGAZ_ERROR_MIC) {
        if (!system->isPcConnected()) {
            state = FUGAZ_SIN_PC;
            stateTimer = millis();
            system->playHaptic(DOBLE_PULSO);
            return;
        }
        if (!system->isFugazUploadReady()) {
            state = FUGAZ_PROXY_ANTIGUO;
            stateTimer = millis();
            system->playHaptic(DOBLE_PULSO);
            return;
        }
        if (!beginRecording()) {
            state = FUGAZ_ERROR_MIC;
            stateTimer = millis();
            system->playHaptic(DOBLE_PULSO);
            return;
        }
        state = FUGAZ_GRABANDO;
        stateTimer = millis();
        queueAudioBlocks();
        system->playHaptic(CONFIRMACION);
    } else if (state == FUGAZ_GRABANDO) {
        stopRecording();
    } else if (state == FUGAZ_ERROR_ENVIO) {
        if (beginUpload()) {
            system->playHaptic(CONFIRMACION);
        } else {
            system->playHaptic(DOBLE_PULSO);
        }
    }
}

void AppFugaz::update() {
    const auto touch = M5.Touch.getDetail();
    if (touch.wasPressed()) toggleRecording();

    if (state == FUGAZ_GRABANDO) {
        queueAudioBlocks();
    } else if (state == FUGAZ_GUARDANDO) {
        if (stoppingMic) finishMicCapture();
        if (uploadFinished) {
            uploadFinished = false;
            stateTimer = millis();
            if (uploadSucceeded) {
                releaseAudio();
                state = FUGAZ_CHECK;
                system->playHaptic(CONFIRMACION);
            } else {
                state = FUGAZ_ERROR_ENVIO;
                system->playHaptic(DOBLE_PULSO);
            }
        }
    } else if (state == FUGAZ_CHECK) {
        if (millis() - stateTimer > 2200) state = FUGAZ_REPOSO;
    } else if ((state == FUGAZ_SIN_PC || state == FUGAZ_PROXY_ANTIGUO) &&
               millis() - stateTimer > 3000) {
        state = FUGAZ_REPOSO;
    }
}

void AppFugaz::draw(M5Canvas* canvas) {
    using AmaneSerUI::PaletteColor;
    using AmaneSerUI::TextRole;

    canvas->fillSprite(AmaneSerUI::color(PaletteColor::Surface));
    AmaneSerUI::drawSignature(canvas, AmaneSerUI::Signature::Streak);

    const uint16_t danger = AmaneSerUI::color(PaletteColor::Danger);
    const uint16_t accent = AmaneSerUI::color(PaletteColor::Accent);
    const uint16_t highlight = AmaneSerUI::color(PaletteColor::Highlight);

    // Los siete estados comparten una sola estructura: un nucleo circular con
    // su etiqueta y el chrome de la app. Antes cada uno tenia su propio
    // tamano de texto y su propia geometria.
    auto hero = [&](const char* label, uint16_t tint, bool filled) {
        if (filled) {
            canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                                     AmaneSerUI::R_CONTROL, tint);
        } else {
            AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                       AmaneSerUI::R_CONTROL,
                                       AmaneSerUI::STROKE_STRONG, tint,
                                       AmaneSerUI::color(PaletteColor::Surface));
        }
        // Acotada al interior del anillo: "ENVIANDO" a 34 px era mas ancha
        // que los 110 px del circulo y lo desbordaba por ambos lados.
        AmaneSerUI::drawText(canvas, label, AmaneSerUI::CX, AmaneSerUI::CY,
                             TextRole::Title,
                             filled ? AmaneSerUI::color(PaletteColor::Surface)
                                    : AmaneSerUI::color(PaletteColor::OnSurface),
                             AmaneSerUI::R_CONTROL * 2 - AmaneSerUI::R_MICRO);
    };

    const char* hint = "";
    uint16_t hintColor = accent;

    switch (state) {
        case FUGAZ_REPOSO: {
            const bool pcReady = system->isFugazUploadReady();
            // Mismo anillo que en grabacion, en reposo: el objetivo tactil se
            // lee igual y la pantalla deja de ser un punto en el vacio.
            AmaneSerUI::drawSmoothRing(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                       AmaneSerUI::R_ACTION,
                                       AmaneSerUI::STROKE_REGULAR,
                                       AmaneSerUI::dim(danger, 110),
                                       AmaneSerUI::color(PaletteColor::Surface));
            canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                                     AmaneSerUI::R_CONTROL,
                                     AmaneSerUI::dim(danger, 45));
            canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                                     AmaneSerUI::R_DETAIL, danger);
            hint = !system->isPcConnected()
                       ? "CONECTA EL PC"
                       : (!pcReady ? "REINICIA EL PROXY"
                                   : "TOCA PARA GRABAR");
            hintColor = pcReady ? AmaneSerUI::color(PaletteColor::OnSurfaceDim)
                                : danger;
            break;
        }
        case FUGAZ_GRABANDO: {
            // Los dos aros respiran con la energia real del microfono.
            const float scale = constrain(micEnergy, 0.04f, 1.0f);
            const int rIn = AmaneSerUI::R_CONTROL +
                            static_cast<int>(AmaneSerUI::R_DETAIL * scale);
            const int rOut = AmaneSerUI::R_ACTION +
                             static_cast<int>(AmaneSerUI::R_CONTROL * scale);
            AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                        rOut, AmaneSerUI::STROKE_STRONG,
                                        highlight);
            AmaneSerUI::drawThickCircle(canvas, AmaneSerUI::CX, AmaneSerUI::CY,
                                        rIn, AmaneSerUI::STROKE_STRONG,
                                        highlight);
            canvas->fillSmoothCircle(AmaneSerUI::CX, AmaneSerUI::CY,
                                     AmaneSerUI::R_CONTROL, danger);

            char elapsed[16];
            snprintf(elapsed, sizeof(elapsed), "%.1fs",
                     samplesQueued / static_cast<float>(SAMPLE_RATE));
            AmaneSerUI::drawText(canvas, elapsed, AmaneSerUI::CX,
                                 AmaneSerUI::CY, TextRole::Title,
                                 AmaneSerUI::color(PaletteColor::OnSurface));
            hint = "TOCA PARA DETENER";
            hintColor = highlight;
            break;
        }
        case FUGAZ_GUARDANDO: {
            const int angle = (millis() / 3) % 360;
            canvas->fillArc(AmaneSerUI::CX, AmaneSerUI::CY,
                            AmaneSerUI::R_ACTION,
                            AmaneSerUI::R_ACTION - AmaneSerUI::R_MICRO, angle,
                            angle + 234, accent);
            hero(stoppingMic ? "CERRANDO" : "ENVIANDO", accent, false);
            hint = system->isDriveConnected() ? "DRIVE EN COLA"
                                              : "ENVIANDO AL PC";
            break;
        }
        case FUGAZ_CHECK:
            hero("OK", accent, true);
            hint = system->isDriveConnected()
                       ? "DRIVE EN COLA"
                       : "RECIBIDO POR EL PC";
            break;
        case FUGAZ_SIN_PC:
            hero("PC", danger, false);
            hint = "CONECTA EL PC EN SISTEMA";
            hintColor = danger;
            break;
        case FUGAZ_PROXY_ANTIGUO:
            hero("PROXY", danger, false);
            hint = "REINICIA EL PROXY";
            hintColor = highlight;
            break;
        case FUGAZ_ERROR_MIC:
            hero("MIC", danger, false);
            hint = "TOCA: REINTENTAR";
            hintColor = danger;
            break;
        case FUGAZ_ERROR_ENVIO: {
            char error[28];
            if (uploadHttpCode > 0) {
                snprintf(error, sizeof(error), "HTTP %d",
                         static_cast<int>(uploadHttpCode));
            } else {
                snprintf(error, sizeof(error), "E%d",
                         static_cast<int>(uploadHttpCode));
            }
            hero(error, danger, false);

            const IPAddress pc = system->getPcAddress();
            char target[32];
            snprintf(target, sizeof(target), "%s:%u", pc.toString().c_str(),
                     system->getFugazUploadPort());
            AmaneSerUI::drawText(canvas, target, AmaneSerUI::CX,
                                 AmaneSerUI::Y_PHI_MAJOR, TextRole::Caption,
                                 AmaneSerUI::color(PaletteColor::OnSurfaceDim));
            hint = "TOCA: REENVIAR";
            hintColor = highlight;
            break;
        }
    }

    AmaneSerUI::drawAppFrame(canvas, "FUGAZ", hint, hintColor);
}

void AppFugaz::onExit() {
    if (state == FUGAZ_GRABANDO || stoppingMic) {
        M5.Mic.end();
        stoppingMic = false;
        releaseAudio();
        state = FUGAZ_REPOSO;
    }
}

void AppFugaz::onButtonB() { toggleRecording(); }
#endif // AMANESER_ENABLE_PC_APPS
