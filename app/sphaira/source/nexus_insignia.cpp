// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus_insignia.hpp"
#include "nexus/badge_pixels.hpp"
#include "image.hpp"
#include <switch.h>
#include <mutex>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>
#include <sys/stat.h>
#include "ui/nexus_violet.hpp"

namespace sphaira::insignia {
namespace {
std::mutex g_mutex;
bool g_cargada = false;
bool g_propia = false;          // la de /config: se respeta tal cual
std::vector<std::uint8_t> g_original, g_256, g_174;
std::uint32_t g_clave = 0;      // colores del tema con que se pintó
// Color de la placa elegido aparte del tema: -1 = el del tema, -2 = sin leer.
constexpr const char* kColor = "sdmc:/config/nexusmanager/insignia-color.txt";
int g_color = -2;
// Color del ícono de la app en el HOME: -3 el original, -1 el acento del tema
// (sin archivo), 0xRRGGBB uno elegido; -4 = sin leer. Se resuelve en el hilo principal.
constexpr const char* kColorApp = "sdmc:/config/nexusmanager/icono-app-color.txt";
int g_app = -4;
bool g_app_on = false;
std::uint32_t g_app_rgb = 0;
int AppGuardado() {
    if (g_app != -4) return g_app;
    g_app = -1;
    if (FILE* f = std::fopen(kColorApp, "r")) {
        char b[16]{}; char* fin{};
        if (std::fgets(b, sizeof(b), f)) {
            if (!std::strncmp(b, "original", 8)) g_app = -3;
            else if (!std::strncmp(b, "tema", 4)) g_app = -1;
            else { const unsigned long v = std::strtoul(b, &fin, 16); if (fin - b >= 6) g_app = int(v & 0xffffff); }
        }
        std::fclose(f);
    }
    return g_app;
}
void ResolverApp() {
    const int c = AppGuardado();
    g_app_on = c != -3;
    if (c == -1) {
        const auto a = ui::violet::Marca();
        g_app_rgb = std::uint32_t(a.r * 255) << 16 | std::uint32_t(a.g * 255) << 8 | std::uint32_t(a.b * 255);
    } else if (c >= 0) g_app_rgb = std::uint32_t(c);
}
int ColorGuardado() {
    if (g_color != -2) return g_color;
    g_color = -1;
    if (FILE* f = std::fopen(kColor, "r")) {
        char b[16]{}; char* fin{};
        if (std::fgets(b, sizeof(b), f)) {
            const unsigned long v = std::strtoul(b, &fin, 16);
            if (fin - b >= 6) g_color = int(v & 0xffffff);
        }
        std::fclose(f);
    }
    return g_color;
}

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

// El overlay de Ultrahand pinta su acento con el color de la marca ya resuelto
// (también «Del tema»): se deja en un archivo solo si cambió.
// Íconos de las notificaciones de Ultrahand (Atmosphère las escribe como
// ams-usb[-estado]-<tick>.notify; Ultrahand busca <nombre>.rgba de 50x50 en
// /config/ultrahand/assets/notifications). La carita de Nexus va en el color de
// la marca y el punto del estado conserva su color fijo. Mismo dibujo que
// oqb-usb/notificaciones/hacer_iconos.py.
namespace {
float DistSeg(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay;
    float t = (vx * wx + vy * wy) / (vx * vx + vy * vy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float dx = px - (ax + t * vx), dy = py - (ay + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}
// marca: 0 = sin punto, 1 = conectado, 2 = desconectado, 3 = listo para sacar.
std::vector<std::uint8_t> IconoAviso(int rgb, int marca) {
    constexpr int N = 50, SS = 4;
    std::vector<std::uint8_t> out(N * N * 4);
    const float acento[3] = {float((rgb >> 16) & 0xff), float((rgb >> 8) & 0xff), float(rgb & 0xff)};
    const float oscuro[3] = {12, 11, 16};
    const float puntos[4][3] = {{0, 0, 0}, {76, 201, 240}, {240, 54, 76}, {157, 234, 154}};
    const float cx = 42.f, cy = 42.f;
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        float acc[4] = {};
        for (int sy = 0; sy < SS; ++sy) for (int sx = 0; sx < SS; ++sx) {
            const float px = x + (sx + .5f) / SS, py = y + (sy + .5f) / SS;
            // Cuadro de fondo con esquinas de radio 11.
            const float r = 11.f;
            const float qx = std::max(std::max(r - px, px - (N - r)), 0.f), qy = std::max(std::max(r - py, py - (N - r)), 0.f);
            if (qx * qx + qy * qy > r * r) continue;
            const float* c = oscuro;
            const float u = px / N, v = py / N;
            const bool cara = (v >= .24f && v <= .76f && ((u >= .17f && u <= .275f) || (u >= .725f && u <= .83f))) ||
                              (v >= .655f && v <= .76f && u >= .17f && u <= .83f) ||
                              (v >= .41f && v <= .52f && ((u >= .36f && u <= .47f) || (u >= .53f && u <= .64f)));
            if (cara) c = acento;
            if (marca) {
                const float d = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
                if (d <= 9.5f) c = oscuro;
                if (d <= 7.5f) {
                    c = puntos[marca];
                    if (marca == 3 && (DistSeg(px, py, cx - 3.6f, cy + .2f, cx - 1.f, cy + 2.8f) <= 1.1f ||
                                       DistSeg(px, py, cx - 1.f, cy + 2.8f, cx + 4.f, cy - 2.8f) <= 1.1f)) c = oscuro;
                    if (marca == 2 && (DistSeg(px, py, cx - 2.8f, cy - 2.8f, cx + 2.8f, cy + 2.8f) <= 1.1f ||
                                       DistSeg(px, py, cx - 2.8f, cy + 2.8f, cx + 2.8f, cy - 2.8f) <= 1.1f)) c = oscuro;
                }
            }
            acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2]; acc[3] += 255.f;
        }
        const float n = SS * SS;
        std::uint8_t* o = &out[(y * N + x) * 4];
        const float cob = acc[3] / 255.f;
        for (int k = 0; k < 3; ++k) o[k] = std::uint8_t(cob > 0 ? acc[k] / cob + .5f : 0);
        o[3] = std::uint8_t(acc[3] / n + .5f);
    }
    return out;
}
// ¿Los íconos ya tienen la carita en este color? Se mira un píxel de la U en
// cada uno (los del zip vienen en lila; sin Ultrahand no hace falta ninguno).
bool IconosAlDia(int rgb) {
    struct stat st{};
    if (stat("/config/ultrahand", &st) != 0) return true;
    for (const char* n : {"ams-usb", "ams-usb-connected", "ams-usb-disconnected", "ams-usb-safe"}) {
        FILE* f = std::fopen((std::string("/config/ultrahand/assets/notifications/") + n + ".rgba").c_str(), "rb");
        if (!f) return false;
        std::uint8_t p[4]{};
        const bool ok = !std::fseek(f, (25 * 50 + 11) * 4, SEEK_SET) && std::fread(p, 1, 4, f) == 4;
        std::fclose(f);
        if (!ok || std::abs(p[0] - ((rgb >> 16) & 0xff)) > 2 || std::abs(p[1] - ((rgb >> 8) & 0xff)) > 2 || std::abs(p[2] - (rgb & 0xff)) > 2) return false;
    }
    return true;
}
void EscribirIconosAviso(int rgb) {
    struct stat st{};
    if (stat("/config/ultrahand", &st) != 0) return;  // sin Ultrahand no hace falta
    mkdir("/config/ultrahand/assets", 0777);
    mkdir("/config/ultrahand/assets/notifications", 0777);
    static constexpr const char* nombres[4] = {"ams-usb", "ams-usb-connected", "ams-usb-disconnected", "ams-usb-safe"};
    for (int m = 0; m < 4; ++m) {
        const auto px = IconoAviso(rgb, m);
        const std::string ruta = std::string("/config/ultrahand/assets/notifications/") + nombres[m] + ".rgba";
        const std::string tmp = ruta + ".tmp";
        FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) continue;
        const bool ok = std::fwrite(px.data(), 1, px.size(), f) == px.size();
        std::fclose(f);
        if (ok) { std::remove(ruta.c_str()); std::rename(tmp.c_str(), ruta.c_str()); }
        else std::remove(tmp.c_str());
    }
}
}

static void AnotarMarca(const NVGcolor& c) {
    char hex[8];
    std::snprintf(hex, sizeof(hex), "%02x%02x%02x", int(c.r * 255.f + .5f), int(c.g * 255.f + .5f), int(c.b * 255.f + .5f));
    constexpr const char* ruta = "/config/nexusmanager/marca-color.txt";
    char actual[16]{};
    if (FILE* f = std::fopen(ruta, "rb")) { std::fgets(actual, sizeof(actual), f); std::fclose(f); }
    const int rgb = int(std::strtol(hex, nullptr, 16));
    if (!std::strncmp(actual, hex, 6) && !actual[6] && IconosAlDia(rgb)) return;
    if (FILE* f = std::fopen(ruta, "wb")) { std::fputs(hex, f); std::fclose(f); }
    EscribirIconosAviso(rgb);
}

void Precargar() {
    std::lock_guard lock(g_mutex);
    if (!g_cargada) {
        g_propia = Cargar("/config/nexusmanager/insignia-usb.png", false);
        g_cargada = g_propia || Cargar("romfs:/insignia-usb.png", true);
    }
    // La de la app toma los colores del tema (y se vuelve a pintar si cambia).
    if (g_cargada && !g_propia && g_original.size() == 256u * 256 * 4) {
        const int elegido = ColorGuardado();
        const auto a = elegido >= 0 ? nvgRGB((elegido >> 16) & 0xff, (elegido >> 8) & 0xff, elegido & 0xff) : ui::violet::Marca();
        const auto f = ui::violet::Background(), t = ui::violet::Text();
        const auto clave = Clave(a, f, t);
        if (clave != g_clave) { g_clave = clave; Pintar(a, f, t); }
        AnotarMarca(a);
    }
    ResolverApp();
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
int ColorElegido() {
    std::lock_guard lock(g_mutex);
    return ColorGuardado();
}
void ElegirColor(int rgb) {
    {
        std::lock_guard lock(g_mutex);
        if (rgb < 0) std::remove(kColor);
        else if (FILE* f = std::fopen(kColor, "w")) { std::fprintf(f, "%06x\n", unsigned(rgb) & 0xffffff); std::fclose(f); }
        g_color = rgb < 0 ? -1 : (rgb & 0xffffff);
    }
    Precargar();
}
int ColorApp() {
    std::lock_guard lock(g_mutex);
    return AppGuardado();
}
void ElegirColorApp(int v) {
    std::lock_guard lock(g_mutex);
    if (FILE* f = std::fopen(kColorApp, "w")) {
        if (v == -3) std::fputs("original\n", f);
        else if (v == -1) std::fputs("tema\n", f); else std::fprintf(f, "%06x\n", unsigned(v) & 0xffffff);
        std::fclose(f);
    }
    g_app = v;
    ResolverApp();
}
bool ColorAppActivo(std::uint32_t* rgb) {
    std::lock_guard lock(g_mutex);
    if (!g_app_on) return false;
    if (rgb) *rgb = g_app_rgb;
    return true;
}
void RecolorearIconoApp(std::uint8_t* rgba, std::size_t bytes, std::uint32_t rgb) {
    // El ícono es la U clara sobre fondo oscuro. Cada píxel se mide como mezcla
    // entre el fondo (esquina) y el color de la U (el más lejano al fondo), y se
    // vuelve a mezclar con el color nuevo: el fondo y los bordes suaves quedan igual.
    if (!rgba || bytes < 16) return;
    const int B[3] = {rgba[8], rgba[9], rgba[10]};
    int L[3] = {B[0], B[1], B[2]}; long mejor = -1;
    for (std::size_t i = 0; i + 3 < bytes; i += 4) {
        long d = 0; for (int k = 0; k < 3; ++k) d += long(rgba[i + k] - B[k]) * (rgba[i + k] - B[k]);
        if (d > mejor) { mejor = d; L[0] = rgba[i]; L[1] = rgba[i + 1]; L[2] = rgba[i + 2]; }
    }
    if (mejor <= 0) return;
    const int C[3] = {int(rgb >> 16 & 0xff), int(rgb >> 8 & 0xff), int(rgb & 0xff)};
    for (std::size_t i = 0; i + 3 < bytes; i += 4) {
        long dot = 0; for (int k = 0; k < 3; ++k) dot += long(rgba[i + k] - B[k]) * (L[k] - B[k]);
        const float t = std::clamp(float(dot) / float(mejor), 0.f, 1.f);
        for (int k = 0; k < 3; ++k) rgba[i + k] = std::uint8_t(std::clamp(B[k] + t * (C[k] - B[k]) + 0.5f, 0.f, 255.f));
    }
}
}
