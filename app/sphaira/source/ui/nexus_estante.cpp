// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_estante.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nvg_util.hpp"
#include "nexus_traduccion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace sphaira::ui::estante {
namespace {

// Medidas de la maqueta aprobada (1280×720).
constexpr float kCentro = 640, kRepisa = 548, kVentana = 216;
constexpr float kW = 184, kH = 276, kRadio = 20;
constexpr float kLado = 0.8f;                 // tamaño de los que no están elegidos
constexpr float kPrimero = 186, kPaso = 162;  // del centro al vecino y entre los demás
constexpr float kAlza = -34;                  // el elegido flota
// Ambientes realistas: el lector está en la mesa, delante de los demás juegos.
constexpr float kLabio = 534;                 // borde de la ranura en la foto
constexpr float kAsoma = 58;                  // lo que queda fuera de la ranura

float Suave(float k) { k = std::clamp(k, 0.f, 1.f); const float r = 1 - k; return 1 - r * r * r; }
constexpr float kFrena = 4;                   // lo rápido que se frena un cartucho girado
float Cae(float k) { k = std::clamp(k, 0.f, 1.f); return k * k; }
float Entre(float a, float b, float k) { return a + (b - a) * k; }

// Una línea centrada; si no cabe, termina en «...» sin cortar una letra por la mitad.
void Centrada(NVGcontext* vg, float cx, float cy, float ancho, float size, const NVGcolor& c, std::string s) {
    nvgFontSize(vg, size);
    if (nvgTextBounds(vg, 0, 0, s.c_str(), nullptr, nullptr) > ancho) {
        while (!s.empty()) {
            do s.pop_back(); while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0x80) &&
                                    (static_cast<unsigned char>(s.back()) & 0xC0) != 0xC0);
            if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0xC0) s.pop_back();
            if (nvgTextBounds(vg, 0, 0, (s + "...").c_str(), nullptr, nullptr) <= ancho) break;
        }
        s += "...";
    }
    gfx::drawText(vg, cx, cy, size, c, s.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
}

NVGcolor Hex(unsigned v, float a = 1) { return nvgRGBA((v >> 16) & 255, (v >> 8) & 255, v & 255, (unsigned char)(std::clamp(a, 0.f, 1.f) * 255 + 0.5f)); }

// Una pieza realista, con su portada debajo, desde el centro de su base.
void Pieza(NVGcontext* vg, const Real& r, const Juego& j, int lamina, const Portada& portada) {
    portada(vg, -r.arte / 2, r.arte_y, r.arte, j.id, r.arte_r);
    gfx::drawImage(vg, -kW / 2 - 24, -r.h - 24, kW + 48, r.h + 48, lamina);
    nvgSave(vg);
    violet::Negrita(vg);
    nvgTextLetterSpacing(vg, 1);
    gfx::drawText(vg, 0.5f, r.codigo_y, r.codigo, Hex(r.tinta_codigo), Codigo(j).c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
}

} // namespace

std::string Peso(u64 bytes, bool junto) {
    if (!bytes) return {};
    char t[32];
    const double gb = double(bytes) / (1024.0 * 1024 * 1024);
    if (gb >= 0.1) std::snprintf(t, sizeof(t), "%.1f%sGB", gb, junto ? "" : " ");
    else std::snprintf(t, sizeof(t), "%.0f%sMB", std::max(1.0, gb * 1024), junto ? "" : " ");
    return t;
}

std::string Codigo(const Juego& j) {
    std::string c = "NX-" + (j.tipo.empty() ? std::string("USB") : j.tipo);
    if (const auto p = Peso(j.bytes, true); !p.empty()) c += "-" + p;
    return c;
}

void Escena::Iniciar(size_t elegido, int en_ranura) {
    sel = juegos.empty() ? 0 : std::min(elegido, juegos.size() - 1);
    puesto = en_ranura >= 0 && size_t(en_ranura) < juegos.size() ? en_ranura : -1;
    pos = float(sel); vel = 0; visto = mirado = sel; vuelo.va = false;
    giro = vuelco = giro_v = vuelco_v = 0;
    tenue = 1; despues = pedido = false;
    Pasar(Fase::Quieta);
}

void Escena::Elegir(size_t i) {
    if (!Ocupada() && i < juegos.size()) sel = i;
}

bool Escena::Jugar() {
    if (Ocupada() || !Jugable()) return false;
    pedido = false;
    if (puesto == int(sel)) Pasar(Fase::Abre);
    else if (puesto >= 0) { despues = true; Pasar(Fase::Saca); }
    else Pasar(Fase::Sube);
    return true;
}

bool Escena::Sacar() {
    if (Ocupada() || puesto < 0) return false;
    despues = false;
    Pasar(Fase::Saca);
    return true;
}

bool Escena::TocaAbrir() {
    if (fase != Fase::Espera || pedido) return false;
    return pedido = true;
}

void Escena::NoAbrio() {
    if (!Abriendo()) return;
    puesto = -1;
    Pasar(Fase::Cierra);
}

bool Escena::OtroAmbiente() {
    if (Ocupada()) return false;
    ambiente = Ambiente((int(ambiente) + 1) % int(Ambiente::Total));
    cambio = 0;
    return true;
}

bool Escena::OtroMovimiento(int paso) {
    if (Ocupada()) return false;
    const int n = int(Movimiento::Total);
    movimiento = Movimiento((int(movimiento) + paso + n) % n);
    pos = float(sel); vel = 0; visto = sel; vuelo.va = false;
    llega = cambio_mov = 0;
    return true;
}

// Un resorte: las tarjetas en 3D llegan con impulso y se acomodan.
void Escena::Persigue(float dt) {
    const float antes = pos;
    const bool fium = movimiento == Movimiento::Fium;
    const float w = fium ? 18 : 15.5f, z = fium ? 1 : 0.8f, h = dt / 4;
    for (int i = 0; i < 4; ++i) {
        vel += (w * w * (float(sel) - pos) - 2 * z * w * vel) * h;
        pos += vel * h;
    }
    if (std::fabs(float(sel) - pos) < 0.0008f && std::fabs(vel) < 0.01f) { pos = float(sel); vel = 0; }
    if (vuelo.va && (vuelo.t += dt) > kFiumTotal) vuelo.va = false;
    if (sel != visto) {
        if (fium) {
            const float lado = sel > visto ? 1 : -1, d = float(sel) - antes;
            vuelo = {true, visto, sel, lado, 0, estante::Lugar(movimiento, d != 0 ? d : lado, CamaraDe(ambiente))};
        }
        visto = sel;
    }
}

void Escena::MediaVuelta() {
    if (Ocupada() || sel != mirado || int(sel) == puesto) return;
    giro_v = kFrena * float(M_PI);   // con lo que frena, recorre justo media vuelta
    suelta = 0;
}

void Escena::Voltea(float dt) {
    constexpr float pi = float(M_PI), tope = 1.2f, espera = 1.5f;
    const bool puede = !Ocupada() && sel == mirado && int(sel) != puesto;
    if (puede && (palanca_x != 0 || palanca_y != 0)) {
        const float k = std::min(1.f, 11 * dt);
        giro_v += (palanca_x * 5.4f - giro_v) * k;
        vuelco_v += (palanca_y * 3.6f - vuelco_v) * k;
        suelta = 0;
    } else if (puede && suelta < espera) {   // sigue con el envión y se queda ahí
        suelta += dt;
        const float k = std::exp(-kFrena * dt);
        // Lo que recorre frenando, exacto, para que no dependa de los cuadros por segundo.
        giro += giro_v * ((1 - k) / kFrena - dt * k);
        vuelco += vuelco_v * ((1 - k) / kFrena - dt * k);
        giro_v *= k; vuelco_v *= k;
    } else {   // vuelve de frente; más rápido si ya se eligió otro o va a entrar
        const float w = puede ? 8 : 20, h = dt / 4;
        for (int i = 0; i < 4; ++i) {
            giro_v += (-w * w * giro - 2 * w * giro_v) * h; giro += giro_v * h;
            vuelco_v += (-w * w * vuelco - 2 * w * vuelco_v) * h; vuelco += vuelco_v * h;
        }
        if (std::fabs(giro) + std::fabs(vuelco) < 0.004f && std::fabs(giro_v) + std::fabs(vuelco_v) < 0.05f) giro = vuelco = giro_v = vuelco_v = 0;
        if (giro == 0 && vuelco == 0) mirado = sel;
        dt = 0;
    }
    giro += giro_v * dt; vuelco += vuelco_v * dt;
    if (std::fabs(vuelco) > tope) { vuelco = std::copysign(tope, vuelco); vuelco_v = 0; }
    giro = std::remainder(giro, 2 * pi);
}

void Escena::Paso(float dt) {
    t += dt;
    reloj = std::fmod(reloj + dt, 3600.f);
    cambio = std::min(cambio + dt, 9.f);
    cambio_mov = std::min(cambio_mov + dt, 9.f);
    llega = std::min(llega + dt, 9.f);
    Voltea(dt);
    if (Gira()) Persigue(dt);
    else {
        pos += (float(sel) - pos) * std::min(1.f, 14.f * dt);
        if (std::fabs(float(sel) - pos) < 0.002f) pos = float(sel);
        visto = sel;
    }
    const bool entra = fase == Fase::Sube || fase == Fase::Entra || fase == Fase::Golpe;
    tenue += ((entra ? 0.35f : 1.f) - tenue) * std::min(1.f, 12.f * dt);

    const auto fuera = [this] {
        puesto = -1;
        if (std::exchange(despues, false)) Pasar(Fase::Sube); else Pasar(Fase::Quieta);
    };
    switch (fase) {
        case Fase::Quieta: break;
        case Fase::Saca: if (t >= 0.28f) { if (puesto == int(sel)) fuera(); else Pasar(Fase::Guarda); } break;
        case Fase::Guarda: if (t >= 0.26f) fuera(); break;
        case Fase::Sube: if (t >= 0.19f) Pasar(Fase::Entra); break;
        case Fase::Entra: if (t >= 0.32f) { puesto = int(sel); Pasar(Fase::Golpe); } break;
        case Fase::Golpe: if (t >= 0.30f) Pasar(Fase::Abre); break;
        case Fase::Abre: if (t >= 1.0f) Pasar(Fase::Espera); break;
        case Fase::Espera: break;
        case Fase::Cierra: if (t >= 0.35f) Pasar(Fase::Quieta); break;
    }
}

// Lugar de un cartucho según a cuántos pasos está del centro; continuo, así el
// carrusel se desliza en vez de saltar.
Escena::Lugar Escena::En(float d) const {
    const float a = std::fabs(d), signo = d < 0 ? -1.f : 1.f;
    const float k = std::min(a, 1.f);
    if (RealDe(ambiente))   // más separados, para dejarle sitio al lector, y de pie en la mesa
        return {signo * (252 * k + 158 * std::max(0.f, a - 1)), Entre(-42, 28, k), Entre(1, kLado, k)};
    return {signo * (kPrimero * k + kPaso * std::max(0.f, a - 1)), Entre(kAlza, 0, k), Entre(1, kLado, k)};
}

float Escena::Dentro() const {
    return RealDe(ambiente) ? kLabio - kRepisa + Alto() - kAsoma : 256;
}

Escena::Lugar Escena::DeCartucho(size_t i) const {
    const auto casa = En(float(i) - pos);
    const float hondo = Dentro();
    const Lugar dentro{0, hondo, 1}, detras{0, RealDe(ambiente) ? -48.f : -24.f, kLado};
    if (int(i) == puesto) {
        if (fase == Fase::Saca) {
            const float k = Suave(t / 0.28f);
            const Lugar fin = i == sel ? casa : detras;
            return {Entre(0, fin.x, k), Entre(hondo, fin.y, k), Entre(1, fin.s, k)};
        }
        if (fase == Fase::Guarda) {
            const float k = Suave(t / 0.26f);
            return {Entre(detras.x, casa.x, k), Entre(detras.y, casa.y, k), Entre(detras.s, casa.s, k)};
        }
        return dentro;
    }
    if (i == sel) {
        if (fase == Fase::Sube) return {casa.x, casa.y - 16 * Suave(t / 0.19f), casa.s};
        if (fase == Fase::Entra) {
            const float k = Cae(t / 0.32f);
            return {Entre(casa.x, 0, k), Entre(casa.y - 16, hondo, k), Entre(casa.s, 1, k)};
        }
    }
    return casa;
}

Pose Escena::PoseDe(size_t i, float atras) const {
    constexpr float grado = float(M_PI) / 180;
    const auto cam = CamaraDe(ambiente);
    const bool elegido = i == sel, en_ranura = int(i) == puesto;
    Pose casa;
    if (!Gira()) {   // en la Fila solo el que mueve la palanca es 3D, y parado donde está el plano
        const auto l = En(float(i) - pos);
        casa.x = l.x; casa.y = cam.suelo - kRepisa - l.y; casa.e = l.s;
        if (RealDe(ambiente)) casa.luz = Entre(1, 0.72f, std::clamp(std::fabs(float(i) - pos), 0.f, 1.f));
    } else if (vuelo.va && i == vuelo.a) casa = Llega(vuelo.t - atras, vuelo.lado, vuelo.desde, cam);
    else if (vuelo.va && i == vuelo.de) casa = Sale(vuelo.t - atras, vuelo.lado, cam);
    else {
        casa = estante::Lugar(movimiento, float(i) - pos, cam);
        // El del centro se ladea con el impulso.
        if (!Ocupada() && (movimiento == Movimiento::CoverFlow || movimiento == Movimiento::Diagonal))
            casa.ry += std::clamp(vel * 2.2f, -16.f, 16.f) * grado * std::clamp(1 - std::fabs(float(i) - pos), 0.f, 1.f);
    }
    if (Gira() && llega < 1.4f) {   // entran una tras otra, desde el centro hacia afuera
        const float n = std::fabs(float(i) - float(sel)), k = Suave((llega - n * 0.055f - atras) / 0.55f), s = i < sel ? -1.f : 1.f;
        auto lejos = casa;
        lejos.x += s * 1250; lejos.z -= 320; lejos.y += 90; lejos.ry += s * 200 * grado; lejos.rz = s * 20 * grado;
        casa = Mezcla(lejos, casa, k);
    }
    // En el abanico cada uno flota a su ritmo; el elegido, siempre.
    if (movimiento == Movimiento::Abanico && !elegido && !en_ranura) {
        casa.y += 5 * std::sin(reloj * 1.15f + float(i) * 1.7f);
        casa.rz += 0.7f * grado * std::sin(reloj * 0.8f + float(i) * 2.3f);
    }
    if (Suelto(i)) { casa.ry += giro; casa.rx += vuelco; casa.eje = kGrosor / 2; }
    if (Gira() && elegido && !en_ranura && !Ocupada()) {
        casa.y += 3 * std::sin(reloj * 1.5f);
        if (RealDe(ambiente)) casa.ry += 2.5f * grado * std::sin(reloj * 0.8f);
    }
    Pose dentro; dentro.y = cam.suelo - Corte() - (Alto() - kAsoma);
    if (!RealDe(ambiente)) dentro.y = -256;
    if (en_ranura) {
        Pose detras; detras.y = cam.suelo - 500; detras.z = 120; detras.e = 0.9f;
        if (fase == Fase::Saca) return Mezcla(dentro, elegido ? casa : detras, Suave(t / 0.28f));
        if (fase == Fase::Guarda) return Mezcla(detras, casa, Suave(t / 0.26f));
        return dentro;
    }
    if (elegido && (fase == Fase::Sube || fase == Fase::Entra)) {
        auto recta = casa; recta.x = recta.z = recta.ry = recta.rz = recta.rx = 0; recta.y += 18;
        return fase == Fase::Sube ? Mezcla(casa, recta, Suave(t / 0.19f)) : Mezcla(recta, dentro, Cae(t / 0.32f));
    }
    return casa;
}

void Escena::Dibuja3D(NVGcontext* vg, size_t i, Pose p, const Laminas& lam, const Portada& portada, bool estela) const {
    const auto& j = juegos[i];
    const bool dentro = int(i) == puesto || (i == sel && fase == Fase::Entra), real = RealDe(ambiente);
    if (usb_state != 1 || j.fuera) { if (!Gira() && !real) p.al *= 0.38f; else p.luz *= 0.45f; }   // como el plano
    if (i != sel && int(i) != puesto) p.luz *= tenue;
    const bool filo = !real && i == sel && !dentro;
    DibujarTarjeta(vg, ambiente, lam, {j.id, Codigo(j), imagen ? imagen(j.id) : 0, filo, filo ? std::clamp(1 - std::fabs(float(i) - pos) * 2, 0.f, 1.f) : 0,
        dentro ? Corte() : 0, estela, Gira()}, p, portada);
}

// cerca: el elegido y los que pasan por delante; van después del lector.
void Escena::Girando(NVGcontext* vg, const Laminas& lam, const Portada& portada, bool cerca) const {
    std::vector<std::pair<size_t, Pose>> v;
    for (size_t i = 0; i < juegos.size(); ++i) {
        const bool volando = vuelo.va && (i == vuelo.a || i == vuelo.de);
        if (int(i) == puesto || (!volando && i != sel && std::fabs(float(i) - pos) > 7)) continue;
        const auto p = PoseDe(i);
        if (p.al > 0.01f && (i == sel || p.z < -30) == cerca) v.emplace_back(i, p);
    }
    std::sort(v.begin(), v.end(), [this](const auto& a, const auto& b) { return a.second.z != b.second.z ? a.second.z > b.second.z : b.first == sel; });
    const auto dibuja = [&](size_t i, const Pose& p, bool estela) { Dibuja3D(vg, i, p, lam, portada, estela); };
    nvgSave(vg);
    if (!RealDe(ambiente)) nvgIntersectScissor(vg, 0, 99, 1280, kRepisa - 99);
    for (const auto& [i, p] : v) {
        const bool rapido = vuelo.va && ((i == vuelo.a && vuelo.t < kFiumLlega) || (i == vuelo.de && vuelo.t > kFiumGolpe));
        if (rapido && !Ocupada()) for (int q = 3; q; --q) dibuja(i, PoseDe(i, float(q) * 0.016f), true);
        dibuja(i, p, false);
    }
    if (!cerca && puesto >= 0 && size_t(puesto) < juegos.size()) dibuja(size_t(puesto), PoseDe(size_t(puesto)), false);
    nvgRestore(vg);
}

int Escena::Bajo(float x, float y) const {
    const bool real = RealDe(ambiente);
    if (Gira()) {
        const auto cam = CamaraDe(ambiente);
        int mejor = -1; float z = 1e9f;
        for (size_t i = 0; i < juegos.size(); ++i) {
            if (int(i) == puesto) continue;
            const auto p = PoseDe(i);
            const auto c = CajaDe(cam, MedidaDe(ambiente), p);
            if (p.al < 0.3f || x < c.x0 || x > c.x1 || y < c.y0 || y > c.y1) continue;
            if (i == sel) return int(i);
            if (p.z < z) { z = p.z; mejor = int(i); }
        }
        if (mejor < 0 && puesto >= 0 && std::fabs(x - kCentro) < kW / 2 && y > 460 && y < Corte()) return puesto;
        return mejor;
    }
    if (y < kVentana || y >= (real ? 580 : kRepisa)) return -1;
    const auto toca = [&](size_t i) {
        const auto l = DeCartucho(i);
        const float w = kW * l.s, h = Alto() * l.s, x0 = kCentro + l.x - w / 2, y0 = kRepisa + l.y - h;
        return x >= x0 && x < x0 + w && y >= y0 && y < y0 + h;
    };
    if (sel < juegos.size() && int(sel) != puesto && toca(sel)) return int(sel);
    for (size_t i = 0; i < juegos.size(); ++i) if (i != sel && int(i) != puesto && toca(i)) return int(i);
    // Lo que asoma de la ranura, y el hueco de donde salió.
    if (puesto >= 0) {
        if (toca(size_t(puesto)) && (!real || y < kLabio)) return puesto;
        const auto l = En(float(puesto) - pos);
        if (std::fabs(x - kCentro - l.x) < kW * l.s / 2 && y >= kRepisa + l.y - Alto() * l.s && y < kRepisa + l.y) return puesto;
    }
    return -1;
}

// El sitio vacío del que está en la ranura: contorno a rayas (NanoVG no las trae).
void Escena::Hueco(NVGcontext* vg, const Lugar& l) const {
    constexpr float m = 2, raya = 9;
    const float w = kW - 2 * m, h = kH - 2 * m, r = kRadio - 1;
    const float recta_w = w - 2 * r, recta_h = h - 2 * r, arco = r * float(M_PI) / 2;
    const float total = 2 * (recta_w + recta_h) + 4 * arco;
    const auto punto = [&](float s, float& x, float& y) {
        // Desde arriba a la izquierda, en el sentido del reloj; cuatro lados con su esquina.
        const float largos[] = {recta_w, recta_h, recta_w, recta_h};
        const float ox[] = {r, w, w - r, 0}, oy[] = {0, r, h, h - r};
        const float dx[] = {1, 0, -1, 0}, dy[] = {0, 1, 0, -1};
        const float cx[] = {w - r, w - r, r, r}, cy[] = {r, h - r, h - r, r};
        for (int i = 0; i < 4; ++i) {
            if (s <= largos[i]) { x = ox[i] + dx[i] * s; y = oy[i] + dy[i] * s; return; }
            s -= largos[i];
            if (s <= arco || i == 3) {
                const float a = float(M_PI) / 2 * (float(i) - 1 + std::min(1.f, s / arco));
                x = cx[i] + r * std::cos(a); y = cy[i] + r * std::sin(a); return;
            }
            s -= arco;
        }
    };
    const int n = std::max(1, int(total / (2 * raya)));
    const float paso = total / float(n);
    nvgSave(vg);
    nvgTranslate(vg, kCentro + l.x, kRepisa + l.y);
    nvgScale(vg, l.s, l.s);
    nvgTranslate(vg, -kW / 2 + m, -kH + m);
    nvgBeginPath(vg);
    for (int i = 0; i < n; ++i) for (int k = 0; k <= 3; ++k) {
        float x = 0, y = 0;
        punto(paso * float(i) + paso / 2 * float(k) / 3, x, y);
        if (k) nvgLineTo(vg, x, y); else nvgMoveTo(vg, x, y);
    }
    auto c = violet::Lilac(); c.a = 0.5f;
    nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 2.5f); nvgStroke(vg);
    nvgRestore(vg);
}

void Escena::Cartucho(NVGcontext* vg, size_t i, const Laminas& lam, const Portada& portada) const {
    if (Suelto(i)) { Dibuja3D(vg, i, PoseDe(i), lam, portada, false); return; }
    const auto l = DeCartucho(i);
    const float x = kCentro + l.x;
    if (x + kW < 0 || x - kW > 1280) return;
    const auto& j = juegos[i];
    const bool elegido = i == sel;
    nvgSave(vg);
    nvgTranslate(vg, x, kRepisa + l.y);
    nvgScale(vg, l.s, l.s);
    nvgSave(vg);
    // Sin su USB queda apagado; mientras otro entra, los demás ceden.
    float a = usb_state == 1 && !j.fuera ? 1.f : 0.38f;
    if (!elegido && int(i) != puesto) a *= tenue;
    nvgGlobalAlpha(vg, a);
    portada(vg, -79, -210, 158, j.id, 0);
    if (lam.pieza > 0) gfx::drawImage(vg, -kW / 2, -kH, kW, kH, lam.pieza);
    else {   // sin la imagen: un marco liso alrededor de la portada
        nvgBeginPath(vg); nvgRoundedRect(vg, -kW / 2, -kH, kW, kH, kRadio);
        nvgRect(vg, -79, -210, 158, 158); nvgPathWinding(vg, NVG_HOLE);
        nvgFillColor(vg, nvgRGB(27, 27, 28)); nvgFill(vg);
    }
    violet::Negrita(vg);
    nvgTextLetterSpacing(vg, 1.1f);
    gfx::drawText(vg, 0.5f, -41.5f, 14.5f, nvgRGB(255, 255, 255), Codigo(j).c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
    // El filo aparece a medida que llega al centro.
    if (elegido && int(i) != puesto && fase != Fase::Entra) {
        auto c = violet::Accent();
        c.a *= std::clamp(1 - std::fabs(float(i) - pos) * 2, 0.f, 1.f);
        nvgBeginPath(vg); nvgRoundedRect(vg, -kW / 2 - 2.5f, -kH - 2.5f, kW + 5, kH + 5, kRadio + 2.5f);
        nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 3); nvgStroke(vg);
    }
    nvgRestore(vg);
}

// Al abrir un juego, la cámara se acerca al lector mientras todo se va a negro.
void Escena::Acercar(NVGcontext* vg) const {
    const float k = fase == Fase::Abre ? std::clamp(t / 0.75f, 0.f, 1.f) : fase == Fase::Espera ? 1 : fase == Fase::Cierra ? 1 - Suave(t / 0.35f) : 0;
    if (k <= 0) return;
    const float z = 1 + 0.32f * k * k;
    nvgTranslate(vg, kCentro, 520); nvgScale(vg, z, z); nvgTranslate(vg, -kCentro, -520);
}

void Escena::DibujarFondo(NVGcontext* vg, const Laminas& lam) const {
    if (!RealDe(ambiente)) return;
    nvgSave(vg);
    Acercar(vg);
    gfx::drawImage(vg, 0, 0, 1280, 720, lam.fondo);
    Brillo(vg, ambiente, reloj);
    nvgRestore(vg);
    // Sombra arriba y abajo: los textos se leen sobre cualquier foto.
    const auto banda = [vg](float y0, float y1, float a, float b) {
        nvgBeginPath(vg); nvgRect(vg, 0, y0, 1280, y1 - y0);
        nvgFillPaint(vg, nvgLinearGradient(vg, 0, y0, 0, y1, nvgRGBAf(0, 0, 0, a), nvgRGBAf(0, 0, 0, b)));
        nvgFill(vg);
    };
    nvgShapeAntiAlias(vg, 0);   // sin borde suave: entre banda y banda se vería una línea
    banda(0, 105, 0.86f, 0.60f); banda(105, 250, 0.60f, 0);
    banda(612, 671, 0, 0.62f); banda(671, 720, 0.62f, 0.85f);
    nvgShapeAntiAlias(vg, 1);
}

std::string Escena::Letrero(bool corto) const {
    if (usb_state == 0) return TR("Buscando el USB…");
    if (usb_state != 1) return corto ? TR("Conecta el USB") : TR("Conecta el USB para jugar");
    const bool llena = puesto >= 0 && size_t(puesto) < juegos.size() && fase != Fase::Saca && fase != Fase::Guarda;
    return llena ? juegos[size_t(puesto)].nombre : std::string(TR("Ranura libre"));
}

void Escena::PiezaReal(NVGcontext* vg, const Real& r, size_t i, const Laminas& lam, const Portada& portada) const {
    if (Suelto(i)) { Dibuja3D(vg, i, PoseDe(i), lam, portada, false); return; }
    const auto l = DeCartucho(i);
    const float x = kCentro + l.x;
    if (x + kW < 0 || x - kW > 1280) return;
    const auto& j = juegos[i];
    const bool elegido = i == sel, en_ranura = int(i) == puesto, dentro = en_ranura || (elegido && fase == Fase::Entra);
    const float lejos = std::clamp(std::fabs(float(i) - pos), 0.f, 1.f);
    nvgSave(vg);
    if (dentro) nvgIntersectScissor(vg, 0, 0, 1280, kLabio);
    nvgTranslate(vg, x, kRepisa + l.y);
    nvgScale(vg, l.s, l.s);
    // Solo pisan la mesa los que no están en el centro.
    if (!en_ranura && lejos > 0.02f && lam.suelo > 0) gfx::drawImage(vg, -132, -12, 264, 92, lam.suelo, 0, lejos);
    Pieza(vg, r, j, lam.pieza, portada);
    // Los demás quedan más en sombra; sin su USB, casi apagados.
    float luz = usb_state == 1 && !j.fuera ? 1.f : 0.45f;
    if (!dentro) luz *= Entre(1, 0.72f, lejos) * (elegido ? 1 : tenue);
    if (luz < 0.995f) {
        nvgBeginPath(vg); nvgRoundedRect(vg, -kW / 2, -r.h, kW, r.h, r.r);
        nvgFillColor(vg, nvgRGBAf(0, 0, 0, 1 - luz)); nvgFill(vg);
    }
    nvgRestore(vg);
}

void Escena::EscenarioReal(NVGcontext* vg, const Real& r, const Laminas& lam, const Portada& portada) const {
    nvgSave(vg);
    Acercar(vg);
    if (Gira()) {
        // El golpe de «¡Fium!» sacude un poco la mesa.
        if (const float g = vuelo.t - kFiumGolpe; vuelo.va && g > 0 && g < 0.16f) nvgTranslate(vg, vuelo.lado * -5 * std::sin(g / 0.16f * 2 * float(M_PI)), 0);
        Girando(vg, lam, portada, false);
        Centrada(vg, kCentro, 591.5f, 250, 17, Hex(r.tinta_letrero), Letrero(true));
        Girando(vg, lam, portada, true);
        Aire(vg, ambiente, reloj);
        nvgRestore(vg);
        return;
    }
    const bool libre = int(sel) != puesto;
    if (libre) for (size_t i = 0; i < juegos.size(); ++i) { if (i != sel && int(i) != puesto) PiezaReal(vg, r, i, lam, portada); }
    else for (size_t i = 0; i < juegos.size(); ++i) { if (i != sel) PiezaReal(vg, r, i, lam, portada); }
    if (puesto >= 0 && size_t(puesto) < juegos.size()) PiezaReal(vg, r, size_t(puesto), lam, portada);
    Centrada(vg, kCentro, 591.5f, 250, 17, Hex(r.tinta_letrero), Letrero(true));
    if (libre) PiezaReal(vg, r, sel, lam, portada);
    Aire(vg, ambiente, reloj);
    nvgRestore(vg);
}

void Escena::Escenario(NVGcontext* vg, const Laminas& lam, const Portada& portada) const {
    // Los cartuchos. El de la ranura va detrás de todos y el elegido delante.
    if (Gira()) { Girando(vg, lam, portada, false); Girando(vg, lam, portada, true); }
    else {
    nvgSave(vg);
    nvgIntersectScissor(vg, 0, kVentana, 1280, kRepisa - kVentana);
    if (puesto >= 0) {
        Hueco(vg, En(float(puesto) - pos));
        if (size_t(puesto) < juegos.size()) Cartucho(vg, size_t(puesto), lam, portada);
    }
    for (size_t i = 0; i < juegos.size(); ++i) if (i != sel && int(i) != puesto) Cartucho(vg, i, lam, portada);
    if (int(sel) != puesto) Cartucho(vg, sel, lam, portada);
    nvgRestore(vg);
    }

    // La repisa y la ranura; al encajar, la ranura cede un poco.
    gfx::drawRect(vg, 0, kRepisa, 1280, 8, violet::PanelSelected());
    const float baja = fase == Fase::Golpe && t < 0.12f ? 4 * std::sin(float(M_PI) * t / 0.12f) : 0;
    nvgSave(vg);
    nvgTranslate(vg, 0, baja);
    const bool llena = puesto >= 0 && size_t(puesto) < juegos.size() && fase != Fase::Saca && fase != Fase::Guarda;
    nvgBeginPath(vg); nvgRoundedRectVarying(vg, 430, kRepisa, 420, 76, 0, 0, 14, 14);
    nvgFillColor(vg, violet::Panel()); nvgFill(vg);
    nvgBeginPath(vg); nvgRoundedRectVarying(vg, 538, kRepisa, 204, 12, 0, 0, 6, 6);
    nvgFillColor(vg, nvgRGB(0, 0, 0)); nvgFill(vg);
    const std::string letrero = Letrero(false);
    nvgFontSize(vg, 19);
    const float lw = std::min(330.f, nvgTextBounds(vg, 0, 0, letrero.c_str(), nullptr, nullptr));
    Centrada(vg, kCentro + 11, 592, 330, 19, violet::Text(), letrero);
    nvgBeginPath(vg); nvgCircle(vg, kCentro - lw / 2 - 6, 592, 5);
    nvgFillColor(vg, usb_state == 1 && llena ? violet::Accent() : violet::Line()); nvgFill(vg);
    nvgRestore(vg);
}

void Escena::Dibujar(NVGcontext* vg, const Laminas& lam, const Portada& portada, bool con_fondo) const {
    if (juegos.empty() || sel >= juegos.size()) return;
    const auto* real = RealDe(ambiente);
    nvgSave(vg);
    if (real && !con_fondo) { nvgIntersectScissor(vg, 0, 99, 1280, 553); DibujarFondo(vg, lam); }
    if (real) EscenarioReal(vg, *real, lam, portada); else Escenario(vg, lam, portada);
    nvgRestore(vg);
    // Sobre la foto, siempre en blanco; en el Clásico, los colores del tema.
    const auto fg = real ? nvgRGB(255, 255, 255) : violet::Text(), muted = real ? nvgRGBA(255, 255, 255, 210) : violet::Lilac();
    const auto acento = real ? nvgRGB(208, 255, 0) : violet::Accent();
    const auto& j = juegos[sel];
    const bool usb = usb_state == 1;
    const float ty = real ? 164 : 177, my = real ? 196 : 207;

    // Título de la página.
    violet::TitleText(vg, 54, 114, 30, NVG_ALIGN_LEFT | NVG_ALIGN_TOP, fg, TR("Estante"));
    const float tw = violet::TitleWidth(vg, 30, TR("ESTANTE"));
    nvgSave(vg);
    nvgFontSize(vg, 15);
    const float pw = nvgTextBounds(vg, 0, 0, "Direct Play", nullptr, nullptr) + 20;
    nvgRestore(vg);
    violet::Pill(vg, 54 + tw + 20 + pw, 130, "Direct Play", acento);
    char n[48];
    std::snprintf(n, sizeof(n), juegos.size() == 1 ? TR("1 juego") : TR("%zu juegos"), juegos.size());
    gfx::drawText(vg, 1226, 130, 17, muted, n, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);

    // El juego elegido.
    nvgSave(vg);
    violet::Negrita(vg);
    Centrada(vg, kCentro, ty, 1100, 32, fg, j.nombre);
    nvgRestore(vg);
    std::string meta;
    if (usb_state == 0) meta = TR("Buscando el USB…");
    else if (!usb) meta = TR("Se abre cuando el USB está conectado");
    else if (j.fuera) meta = TR("Está en otro USB · conéctalo para jugarlo");
    else if (puesto == int(sel) && !Ocupada()) meta = TR("Está en la ranura");
    else {
        meta = j.tipo;
        if (const auto p = Peso(j.bytes); !p.empty()) meta += (meta.empty() ? "" : " · ") + p;
    }
    Centrada(vg, kCentro, my, 1100, 17, muted, meta);

    // Al cambiar de ambiente: entra desde negro y dice cuál es.
    if (cambio < 0.4f) {
        auto c = con_fondo ? nvgRGB(0, 0, 0) : violet::Background(); c.a = 1 - cambio / 0.4f;
        if (con_fondo) gfx::drawRect(vg, 0, 0, 1280, 720, c); else gfx::drawRect(vg, 0, 99, 1280, 553, c);
    }
    if (const float hace = std::min(cambio, cambio_mov); hace < 2) {
        const float a = std::clamp((2 - hace) / 0.4f, 0.f, 1.f);
        const bool mov = cambio_mov <= cambio;
        const std::string nombre = std::string(mov ? NombreDe(movimiento) : NombreDe(ambiente)) + "  " + std::to_string((mov ? int(movimiento) : int(ambiente)) + 1) +
            "/" + std::to_string(mov ? int(Movimiento::Total) : int(Ambiente::Total));
        nvgSave(vg);
        nvgFontSize(vg, 18);
        const float w = nvgTextBounds(vg, 0, 0, nombre.c_str(), nullptr, nullptr) + 36;
        nvgBeginPath(vg); nvgRoundedRect(vg, 1226 - w, 152, w, 34, 17);
        nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.78f * a)); nvgFill(vg);
        gfx::drawText(vg, 1226 - w / 2, 169.5f, 18, nvgRGBAf(1, 1, 1, a), nombre.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgRestore(vg);
    }
}

void Escena::DibujarApertura(NVGcontext* vg, const Laminas& lam, const Portada& portada) const {
    if ((!Abriendo() && fase != Fase::Cierra) || sel >= juegos.size()) return;
    const auto* real = RealDe(ambiente);
    // En los realistas el negro llega más lento, para que se note que la cámara se acerca.
    const float ka = std::clamp(t / 0.75f, 0.f, 1.f);
    const float a = fase == Fase::Abre ? (real ? ka * ka : Suave(t / 0.35f)) : fase == Fase::Cierra ? 1 - Suave(t / 0.35f) : 1;
    const float k = fase == Fase::Abre ? Suave(t / 0.45f) : 1;
    nvgSave(vg);
    nvgGlobalAlpha(vg, a);
    gfx::drawRect(vg, 0, 0, 1280, 720, nvgRGB(0, 0, 0));
    if (real) {
        const float e = fase == Fase::Abre ? Entre(1.05f, 1.25f, Suave((t - 0.35f) / 0.5f)) : 1.25f;
        nvgSave(vg);
        if (fase == Fase::Abre) nvgGlobalAlpha(vg, std::clamp((t - 0.35f) / 0.3f, 0.f, 1.f));
        nvgTranslate(vg, kCentro, 300 + real->h * e / 2);
        nvgScale(vg, e, e);
        Pieza(vg, *real, juegos[sel], lam.pieza, portada);
        nvgRestore(vg);
    } else {
        nvgSave(vg);
        nvgTranslate(vg, kCentro, 330 + 230 * (1 - k));
        nvgScale(vg, Entre(0.5f, 1, k), Entre(0.5f, 1, k));
        portada(vg, -140, -140, 280, juegos[sel].id, 16);
        nvgRestore(vg);
    }
    char m[256];
    std::snprintf(m, sizeof(m), TR("Abriendo %s…"), juegos[sel].nombre.c_str());
    // El texto entra cuando la portada ya subió: antes se cruzarían.
    if (fase == Fase::Abre) nvgGlobalAlpha(vg, a * std::clamp((t - (real ? 0.45f : 0.3f)) / 0.2f, 0.f, 1.f));
    Centrada(vg, kCentro, real ? 540 : 524, 1100, 22, nvgRGB(255, 255, 255), m);
    nvgRestore(vg);
}

} // namespace sphaira::ui::estante
