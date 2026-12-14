// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: desplazamiento suave de las listas (como OQB Updater y JKSV).
// La posición va en píxeles: el dedo la arrastra 1:1, al soltar sigue de largo y
// frena sola, en los bordes estira un poco y vuelve; con el mando se desliza hasta
// dejar a la vista lo elegido.
#pragma once
#include "ui/types.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace sphaira::ui {
struct Desliz {
    float pos = 0;  // px desde arriba del contenido

    // Una vez por cuadro, con el toque de ese cuadro; zona: si el dedo empezó en la lista.
    void tocar(const TouchInfo& t, bool zona) {
        const double ahora = Ahora();
        if (t.is_touching && t.is_scroll && (dedo || zona)) {
            if (!dedo) { dedo = true; inicio = pos; vel = 0; ultimo_y = t.cur.y; ultimo_t = ahora; base = float(t.cur.y); }
            float p = inicio - (float(t.cur.y) - base);
            if (p < 0) p *= 0.35f;
            else if (p > maximo) p = maximo + (p - maximo) * 0.35f;
            pos = p;
            const float dt = float(ahora - ultimo_t);
            if (dt > 0.004f) {
                const float v = -(float(t.cur.y) - ultimo_y) / dt;
                vel = vel * 0.6f + v * 0.4f;     // suavizada: un cuadro suelto no la dispara
                ultimo_y = float(t.cur.y); ultimo_t = ahora;
            }
            return;
        }
        if (dedo && !t.is_touching) {
            dedo = false;
            // Si el dedo se quedó quieto antes de soltar, no hay inercia.
            if (ahora - ultimo_t > 0.08) vel = 0;
            vel = std::fabs(vel) < 120 ? 0 : std::clamp(vel, -6000.f, 6000.f);
        }
    }

    // Avanza la animación; una vez por cuadro. maximo: cuánto se puede bajar;
    // arriba/abajo: lo elegido en px del contenido; visible: alto de lo que se ve.
    void paso(float maximo_, float arriba, float abajo, float visible) {
        const double t = Ahora();
        const float dt = std::min(0.05f, float(t - ultimo));
        ultimo = t;
        maximo = std::max(0.f, maximo_);
        if (dedo) return;
        if (vel != 0) {
            pos += vel * dt;
            vel *= std::exp(-3.2f * dt);
            if (std::fabs(vel) < 40) vel = 0;
            if (pos < 0 || pos > maximo) vel *= std::exp(-18.f * dt);
        }
        const float k = std::min(1.f, 14.f * dt);
        if (pos < 0) pos += (0 - pos) * k;
        else if (pos > maximo) pos += (maximo - pos) * k;
        else if (vel == 0 && arriba >= 0 && visible > 0) {
            float objetivo = pos;
            if (arriba < pos) objetivo = arriba;
            else if (abajo > pos + visible) objetivo = abajo - visible;
            objetivo = std::clamp(objetivo, 0.f, maximo);
            pos += (objetivo - pos) * k;
            if (std::fabs(objetivo - pos) < 0.5f) pos = objetivo;
        }
        if (std::fabs(pos) < 0.3f) pos = 0;
    }
    // Sin el estirón del borde: para decidir qué filas se ven.
    float limitada() const { return std::clamp(pos, 0.f, maximo); }
    // false mientras el dedo arrastra o la inercia sigue: ahí manda el toque, no lo elegido.
    bool libre() const { return !dedo && vel == 0; }
    void arriba() { pos = 0; vel = 0; dedo = false; }

private:
    static double Ahora() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    float inicio = 0, base = 0, vel = 0, maximo = 0, ultimo_y = 0;
    double ultimo_t = 0, ultimo = Ahora();
    bool dedo = false;
};
}
