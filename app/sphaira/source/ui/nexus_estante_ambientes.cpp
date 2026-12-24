// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_estante_ambientes.hpp"
#include "nexus_traduccion.hpp"
#include <cmath>

namespace sphaira::ui::estante {
namespace {

// Siempre el mismo valor para el mismo número: el polvo no salta entre cuadros.
float Azar(int n) { const float v = std::sin(float(n) * 127.1f + 11.7f) * 4375.85f; return v - std::floor(v); }
float Vuelta(float v, float n) { v = std::fmod(v, n); return v < 0 ? v + n : v; }

constexpr Real kSala{"sala", 276, 17, -210, 158, 0, -38, 13, 0xE9E9EC, 0xFFFFFF, 0.75f, 0x2A2A2E, 0x0C0C0E};
constexpr Real kClasico{"clasico", 276, 20, -210, 158, 0, -41.5f, 14.5f, 0xFFFFFF, 0xFFFFFF, 0, 0x232326, 0x0E0E10};
constexpr Real kNeon{"neon", 276, 17, -210, 158, 0, -37.5f, 13, 0x07131C, 0x7DEAFF, 0.5f, 0x7A45E0, 0x2A1066};

} // namespace

const Real* RealDe(Ambiente a) {
    switch (a) {
        case Ambiente::Sala: return &kSala;
        case Ambiente::Neon: return &kNeon;
        default: return nullptr;
    }
}

const Real& MedidaDe(Ambiente a) { const auto* r = RealDe(a); return r ? *r : kClasico; }

const char* NombreDe(Ambiente a) {
    switch (a) {
        case Ambiente::Sala: return TR("Clásico realista");
        case Ambiente::Neon: return TR("Neón realista");
        default: return TR("Clásico");
    }
}

void Brillo(NVGcontext* vg, Ambiente a, float reloj) {
    if (a != Ambiente::Neon) return;
    // El aro de neón respira y cada tanto parpadea.
    const float corte = std::sin(reloj * 0.9f) > 0.985f ? 0.f : 1.f;
    const float f = (0.05f + 0.025f * std::sin(reloj * 2.1f)) * corte;
    nvgBeginPath(vg); nvgRect(vg, 0, 0, 1280, 720);
    nvgFillPaint(vg, nvgRadialGradient(vg, 640, 175, 120, 520, nvgRGBAf(1, 0.16f, 0.51f, f), nvgRGBAf(1, 0.16f, 0.51f, 0)));
    nvgFill(vg);
}

void Aire(NVGcontext* vg, Ambiente a, float reloj) {
    if (a != Ambiente::Sala) return;
    // Polvo en la luz de la lámpara. En tres grupos: cada grupo es una sola figura.
    for (int g = 0; g < 3; ++g) {
        nvgBeginPath(vg);
        for (int i = 0; i < 14; ++i) {
            const int n = g * 50 + i;
            const float r = Azar(n + 300), fase = Azar(n + 500) * 6.28f;
            const float x = Vuelta(Azar(n) * 1280 + reloj * (4 + 7 * Azar(n + 700)) + 20 * std::sin(reloj * 0.3f + fase), 1280);
            const float y = 110 + Vuelta(Azar(n + 90) * 500 - reloj * (2 + 4 * r), 500);
            nvgCircle(vg, x, y, 0.7f + 1.5f * r);
        }
        nvgFillColor(vg, nvgRGBAf(1, 0.84f, 0.63f, 0.17f + 0.10f * std::sin(reloj * 0.7f + float(g) * 2.1f)));
        nvgFill(vg);
    }
}

} // namespace sphaira::ui::estante
