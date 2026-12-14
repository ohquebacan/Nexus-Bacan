// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus_insignia.hpp"
#include "nexus/badge_pixels.hpp"
#include "image.hpp"
#include <switch.h>
#include <mutex>
#include <vector>
#include <cmath>
#include "ui/nexus_violet.hpp"

namespace sphaira::insignia {
namespace {
std::mutex g_mutex;
bool g_cargada = false;
bool g_propia = false;          // la de /config: se respeta tal cual
std::vector<std::uint8_t> g_original, g_256, g_174;
std::uint32_t g_clave = 0;      // colores del tema con que se pintó

// Estilo B (Emilio, 14-dic-2026): placa del color de acento del tema con la «U» de
// Nexus Bacán encima, en el color que más contraste haga con el acento (el fondo
// oscuro del tema, su texto o blanco). Se dibuja aquí, con bordes suavizados (4x4
// muestras por píxel), en la esquina de abajo a la derecha del icono de 256 px.
float Luz(const NVGcolor& c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }
void Pintar(const NVGcolor& placa, const NVGcolor& fondo, const NVGcolor& texto) {
    NVGcolor u = fondo;
    for (const auto& o : {texto, nvgRGBf(1, 1, 1)})
        if (std::fabs(Luz(o) - Luz(placa)) > std::fabs(Luz(u) - Luz(placa))) u = o;
    // Placa: misma posición y tamaño que la insignia anterior (60 px, esquinas de 10, a 8 px del borde).
    const float X0 = 188, Y0 = 188, L = 60, R = 10;
    // La U del ícono de la app (en sus unidades: 46..210 x 62..193) ocupa el 56 % de la placa.
    const float gs = L * 0.56f, k = gs / 164.f, gx = X0 + (L - gs) / 2, gy = Y0 + (L - gs * 131.f / 164.f) / 2;
    const auto en_u = [&](float x, float y) {
        const float ux = (x - gx) / k + 46, uy = (y - gy) / k + 62;
        const auto r = [&](float a, float b, float c, float d) { return ux >= a && ux < c && uy >= b && uy < d; };
        return r(46, 62, 74, 193) || r(182, 62, 210, 193) || r(46, 166, 210, 193) || r(94, 106, 122, 134) || r(138, 106, 166, 134);
    };
    const auto en_placa = [&](float x, float y) {
        if (x < X0 || y < Y0 || x >= X0 + L || y >= Y0 + L) return false;
        const float cx = std::clamp(x, X0 + R, X0 + L - R), cy = std::clamp(y, Y0 + R, Y0 + L - R);
        return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= R * R;
    };
    g_256.assign(256u * 256 * 4, 0);
    for (int py = int(Y0); py < int(Y0 + L); ++py)
        for (int px = int(X0); px < int(X0 + L); ++px) {
            int dentro = 0, letra = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    const float x = px + (sx + 0.5f) / 4, y = py + (sy + 0.5f) / 4;
                    if (!en_placa(x, y)) continue;
                    ++dentro;
                    if (en_u(x, y)) ++letra;
                }
            if (!dentro) continue;
            const float t = dentro ? float(letra) / dentro : 0;
            auto* q = &g_256[(std::size_t(py) * 256 + px) * 4];
            q[0] = std::uint8_t(std::clamp((placa.r * (1 - t) + u.r * t) * 255.f, 0.f, 255.f));
            q[1] = std::uint8_t(std::clamp((placa.g * (1 - t) + u.g * t) * 255.f, 0.f, 255.f));
            q[2] = std::uint8_t(std::clamp((placa.b * (1 - t) + u.b * t) * 255.f, 0.f, 255.f));
            q[3] = std::uint8_t(dentro * 255 / 16);
        }
    auto chico = ImageResize(g_256, 256, 256, 174, 174);
    if (chico.data.size() == 174u * 174 * 4) g_174 = std::move(chico.data);
}
std::uint32_t Clave(const NVGcolor& a, const NVGcolor& b, const NVGcolor& c) {
    const auto u = [](const NVGcolor& x) { return std::uint32_t(x.r * 255) << 16 | std::uint32_t(x.g * 255) << 8 | std::uint32_t(x.b * 255); };
    return u(a) * 31u + u(b) * 17u + u(c);
}

bool Cargar(const char* ruta, bool romfs) {
    const bool montado = romfs && R_SUCCEEDED(romfsInit());
    if (romfs && !montado) return false;
    auto img = ImageLoadFromFile(fs::FsPath{ruta});
    if (montado) romfsExit();
    if (img.data.empty() || img.w <= 0 || img.h <= 0) return false;
    if (img.data.size() != std::size_t(img.w) * img.h * 4) return false;
    if (img.w != 256 || img.h != 256) {
        img = ImageResize(img.data, img.w, img.h, 256, 256);
        if (img.data.size() != 256u * 256 * 4) return false;
    }
    g_256 = img.data;
    g_original = img.data;
    auto chico = ImageResize(g_256, 256, 256, 174, 174);
    if (chico.data.size() != 174u * 174 * 4) return false;
    g_174 = std::move(chico.data);
    return true;
}
}

void Precargar() {
    std::lock_guard lock(g_mutex);
    if (!g_cargada) {
        g_propia = Cargar("/config/nexusmanager/insignia-usb.png", false);
        g_cargada = g_propia || Cargar("romfs:/insignia-usb.png", true);
    }
    // La de la app toma los colores del tema (y se vuelve a pintar si cambia).
    if (g_cargada && !g_propia && g_original.size() == 256u * 256 * 4) {
        const auto a = ui::violet::Accent(), f = ui::violet::Background(), t = ui::violet::Text();
        const auto clave = Clave(a, f, t);
        if (clave != g_clave) { g_clave = clave; Pintar(a, f, t); }
    }
}

bool Aplicar(std::uint8_t* rgba, std::size_t bytes, unsigned size) {
    if (!rgba || (size != 256 && size != 174) || bytes != std::size_t(size) * size * 4) return false;
    const std::vector<std::uint8_t>* capa = nullptr;
    {
        std::lock_guard lock(g_mutex);
        if (g_cargada) capa = size == 256 ? &g_256 : &g_174;
    }
    if (!capa) return nexus_badge::Overlay(rgba, bytes, size);
    // Mezcla «encima» con el alfa del PNG; el icono queda opaco.
    for (std::size_t i = 0; i < bytes; i += 4) {
        const unsigned a = (*capa)[i + 3];
        if (!a) continue;
        for (int k = 0; k < 3; ++k)
            rgba[i + k] = std::uint8_t(((*capa)[i + k] * a + rgba[i + k] * (255 - a) + 127) / 255);
    }
    return true;
}
std::uint32_t Estilo() {
    std::lock_guard lock(g_mutex);
    if (g_propia) return 1;               // la propia de /config: siempre la misma
    return g_clave ^ 0x42600000u;         // «B» de 60 px (cambia si cambia el dibujo, para repintar)
}
}
