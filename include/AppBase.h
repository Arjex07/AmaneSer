#pragma once
#include <M5Unified.h>

/*
 * Clase Virtual Pura (Interfaz) para todas las apps de AmaneSer.
 * Obliga a implementar la lógica de estado estándar.
 */
class AppBase {
public:
    virtual ~AppBase() {} // Destructor virtual esencial para el polimorfismo

    // Llamado UNA VEZ al entrar a la app (Cargar recursos, conectar BLE, etc.)
    virtual void onEnter() = 0;

    // Llamado a 60fps antes de dibujar. Aquí va la lógica (IMU, matemáticas, leer botones)
    virtual void update() = 0;

    // Llamado a 60fps después de update(). Aquí solo se dibuja en el canvas proporcionado.
    virtual void draw(M5Canvas* canvas) = 0;

    // Llamado UNA VEZ al salir de la app (Liberar RAM, apagar sensores, etc.)
    virtual void onExit() = 0;

    // Acción contextual del botón físico B. SystemCore la ejecuta únicamente
    // al soltar una pulsación corta, así una pulsación larga nunca dispara dos
    // acciones antes de abrir Prisma.
    virtual void onButtonB() {}

    // ¿Hay algo moviéndose en esta pantalla ahora mismo?
    //
    // Redibujar y volcar los 466x466 cuesta 69 ms en Nexo y 103 en Flujo,
    // medidos en el reloj: el volcado al panel solo son 32 ms fijos. Hacerlo 30
    // veces por segundo para un reloj que cambia una vez por segundo es pagar
    // treinta veces por un cambio.
    //
    // Devolver true mantiene los 30 fps; false deja que SystemCore baje a ritmo
    // de reposo. El toque, los botones y las transiciones ya fuerzan el ritmo
    // rápido por su cuenta, así que esto es solo para animación propia de la
    // app: una gota que cae, una burbuja que sigue al IMU, un cronómetro.
    virtual bool isAnimating() const { return false; }

    // ¿Debe seguir despierto el reloj aunque nadie lo toque?
    //
    // No es lo mismo que isAnimating(), aunque casi siempre coincida: animar es
    // "necesito 30 fps", esto es "no me apagues". Órbita las separa — un
    // pomodoro en marcha cambia una vez por segundo, así que no necesita fps,
    // pero apagar la pantalla detendría la cuenta y el aviso de fin.
    virtual bool keepsAwake() const { return isAnimating(); }

    // ¿Necesita la red aunque la pantalla se apague?
    //
    // Tercera pregunta distinta de las dos anteriores. Un mando a distancia
    // —Estela pasando diapositivas, Onda subiendo el volumen— quiere justo lo
    // contrario que Flujo: que la pantalla se apague cuanto antes, porque el
    // usuario esta mirando otra cosa, pero que el enlace con el PC siga vivo.
    //
    // Sin esto, SystemCore suelta el Wi-Fi al minuto de dormir y el siguiente
    // gesto llega despues de una reconexion entera.
    virtual bool needsNetwork() const { return false; }

    // Servicio liviano opcional para funciones que deben continuar aunque la
    // pantalla de la app no esté abierta (p. ej. la alarma de Alba o el
    // temporizador de Órbita).
    virtual void backgroundUpdate() {}

    // Si la app tiene un temporizador corriendo en segundo plano mientras la
    // pantalla esta apagada, indica en cuantos segundos necesita despertar el
    // timer de light_sleep (0 = sin plazo urgente, usar intervalo por defecto).
    virtual uint32_t nextBackgroundWakeSec() const { return 0; }
};
