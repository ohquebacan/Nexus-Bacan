// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_estante_giro.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nvg_util.hpp"
#include "nexus_traduccion.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace sphaira::ui::estante {
namespace {

constexpr float kGrado = float(M_PI) / 180, kLejos = 1400, kMedio = 92, kMargen = 24;
constexpr int kEsquina = 4, kBorde = 4 * (kEsquina + 1);

float Entre(float a, float b, float k) { return a + (b - a) * k; }
float Tope(float v) { return std::clamp(v, 0.f, 1.f); }
float Frena(float k) { const float r = 1 - Tope(k); return 1 - r * r * r; }
float Blando(float k) { k = Tope(k); return k * k * (3 - 2 * k); }
float Rebota(float k) { k = Tope(k) - 1; return 1 + 2.25f * k * k * k + 1.25f * k * k; }   // se pasa un poco y vuelve
float Arco(float k) { return 4 * k * (1 - k); }

Punto Ver(const Camara& c, float x, float y, float z) {
    const float k = kLejos / std::max(200.f, kLejos + z);
    return {640 + x * k, c.suelo - (c.ojos - (c.ojos - y) * k)};
}

// Un punto de la tarjeta: u a lo ancho desde el centro, t a lo alto desde la base, q hacia atrás.
struct Vista {
    const Camara& c; const Pose& p; float cs, sn, cx, sx, medio;
    Vista(const Camara& cam, const Pose& pose, float alto) : c(cam), p(pose), cs(std::cos(pose.ry)), sn(std::sin(pose.ry)),
        cx(std::cos(pose.rx)), sx(std::sin(pose.rx)), medio(alto / 2) {}
    Punto operator()(float u, float t, float q = 0) const {
        if (p.eje != 0 || p.rx != 0) {   // primero gira sobre sí misma y después se vuelca
            q -= p.eje;
            const float hondo = u * sn + q * cs, alto = t - medio;
            return Ver(c, p.x + (u * cs - q * sn) * p.e, p.y + (medio + alto * cx - hondo * sx) * p.e, p.z + (alto * sx + hondo * cx + p.eje) * p.e);
        }
        return Ver(c, p.x + (u * cs - q * sn) * p.e, p.y + t * p.e, p.z + (u * sn + q * cs) * p.e);
    }
};

using Borde = std::array<Punto, kBorde>;
Borde BordeDe(const Vista& v, float h, float r, float q, float encoge = 1) {
    Borde b;
    const float w = kMedio;
    const float cx[] = {w - r, r - w, r - w, w - r}, cy[] = {h - r, h - r, r, r};
    for (int e = 0, n = 0; e < 4; ++e) for (int i = 0; i <= kEsquina; ++i, ++n) {
        const float a = (90 * float(e) + 90.f / kEsquina * float(i)) * kGrado;
        b[n] = v((cx[e] + r * std::cos(a)) * encoge, h / 2 + (cy[e] + r * std::sin(a) - h / 2) * encoge, q);
    }
    return b;
}

template <typename T> void Figura(NVGcontext* vg, const T& p, size_t n) {
    nvgBeginPath(vg);
    for (size_t i = 0; i < n; ++i) { if (i) nvgLineTo(vg, p[i].x, p[i].y); else nvgMoveTo(vg, p[i].x, p[i].y); }
    nvgClosePath(vg);
}

// El contorno que encierra las dos caras: con eso alcanza para dibujar el canto.
size_t Casco(const Borde& a, const Borde& b, std::array<Punto, kBorde * 4 + 2>& out) {
    std::array<Punto, kBorde * 2> p;
    std::copy(a.begin(), a.end(), p.begin()); std::copy(b.begin(), b.end(), p.begin() + kBorde);
    std::sort(p.begin(), p.end(), [](const Punto& m, const Punto& n) { return m.x != n.x ? m.x < n.x : m.y < n.y; });
    const auto cruz = [](const Punto& o, const Punto& m, const Punto& n) { return (m.x - o.x) * (n.y - o.y) - (m.y - o.y) * (n.x - o.x); };
    size_t n = 0;
    for (const auto& q : p) { while (n >= 2 && cruz(out[n - 2], out[n - 1], q) <= 0) --n; out[n++] = q; }
    const size_t base = n + 1;
    for (size_t i = p.size() - 1; i-- > 0;) { while (n >= base && cruz(out[n - 2], out[n - 1], p[i]) <= 0) --n; out[n++] = p[i]; }
    return n - 1;
}

// Una imagen sobre la tarjeta, en columnas. Sin borde suave entre ellas: se vería la unión.
// Volcada también cambia de ancho a lo alto: ahí se parte además en filas.
void Columnas(NVGcontext* vg, const Vista& v, int img, float u0, float u1, float arriba, float abajo, int n, float hondo = 0) {
    const int filas = v.p.rx != 0 ? 3 : 1;
    nvgShapeAntiAlias(vg, 0);
    for (int f = 0; f < filas; ++f) for (int i = 0; i < n; ++i) {
        const float ua = Entre(u0, u1, float(i) / float(n)), ub = Entre(u0, u1, float(i + 1) / float(n));
        const float ta = Entre(arriba, abajo, float(f) / float(filas)), tb = Entre(arriba, abajo, float(f + 1) / float(filas));
        const std::array<Punto, 4> q{v(ua, ta, hondo), v(ub, ta, hondo), v(ub, tb, hondo), v(ua, tb, hondo)};
        const float ancho = ((q[1].x - q[0].x) + (q[2].x - q[3].x)) / 2, alto = ((q[3].y - q[0].y) + (q[2].y - q[1].y)) / 2;
        const float baja = ((q[1].y - q[0].y) + (q[2].y - q[3].y)) / 2, corre = ((q[3].x - q[0].x) + (q[2].x - q[1].x)) / 2;
        if (std::fabs(ancho * alto - baja * corre) < 0.05f) continue;
        const float ci = float(i) + 0.5f, cf = float(f) + 0.5f;
        auto p = nvgImagePattern(vg, 0, 0, float(n), float(filas), 0, img, 1);
        p.xform[0] = ancho; p.xform[1] = baja; p.xform[2] = corre; p.xform[3] = alto;
        p.xform[4] = (q[0].x + q[1].x + q[2].x + q[3].x) / 4 - ancho * ci - corre * cf;
        p.xform[5] = (q[0].y + q[1].y + q[2].y + q[3].y) / 4 - baja * ci - alto * cf;
        Figura(vg, q, 4);
        nvgFillPaint(vg, p); nvgFill(vg);
    }
    nvgShapeAntiAlias(vg, 1);
}

// Deja el lienzo inclinado como la tarjeta alrededor de un punto (para textos).
void Inclinar(NVGcontext* vg, const Vista& v, float t) {
    const auto o = v(0, t), a = v(-10, t), b = v(10, t), s = v(0, t + 10), i = v(0, t - 10);
    nvgTransform(vg, (b.x - a.x) / 20, (b.y - a.y) / 20, (i.x - s.x) / 20, (i.y - s.y) / 20, o.x, o.y);
}

NVGcolor Hex(unsigned v, float a = 1) { return nvgRGBAf(float((v >> 16) & 255) / 255, float((v >> 8) & 255) / 255, float(v & 255) / 255, a); }

} // namespace

const char* NombreDe(Movimiento m) {
    switch (m) {
        case Movimiento::CoverFlow: return "Cover flow";
        case Movimiento::Fium: return TR("¡Fium!");
        case Movimiento::Abanico: return TR("Abanico");
        case Movimiento::Rueda: return TR("Rueda");
        case Movimiento::Diagonal: return TR("Diagonal");
        default: return TR("Fila");
    }
}

Camara CamaraDe(Ambiente a) {
    return RealDe(a) ? Camara{575, 400, 69} : Camara{548, 60, 34};
}

Pose Mezcla(const Pose& a, const Pose& b, float k) {
    return {Entre(a.x, b.x, k), Entre(a.y, b.y, k), Entre(a.z, b.z, k), Entre(a.ry, b.ry, k),
            Entre(a.rz, b.rz, k), Entre(a.e, b.e, k), Entre(a.al, b.al, k), Entre(a.luz, b.luz, k), Entre(a.rx, b.rx, k), Entre(a.eje, b.eje, k)};
}

Pose Lugar(Movimiento m, float d, const Camara& c) {
    const float a = std::fabs(d), s = d < 0 ? -1.f : 1.f, k = std::min(a, 1.f), kb = Blando(k), mas = std::max(0.f, a - 1);
    Pose p;
    switch (m) {
        case Movimiento::CoverFlow:
            p = {s * (290 * kb + 122 * mas), Entre(c.flota, 0, kb), 150 * kb + 16 * mas, -s * 54 * kGrado * kb, 0, 1, Tope(6.6f - a), Entre(1, 0.92f, kb) - 0.05f * mas};
            break;
        case Movimiento::Fium:
            p = {s * (450 * k + 150 * mas), Entre(c.flota, 0, k), 560 * k + 70 * mas, -s * 34 * kGrado * k, 0, 1, Tope(4 - a), Entre(1, 0.66f, k)};
            break;
        case Movimiento::Abanico: {
            const float g = (d * 7.8f + s * 0.9f * kb) * kGrado, radio = 1250;
            p = {std::sin(g) * radio, Entre(c.flota, c.flota + 56 - (1 - std::cos(g)) * radio * 0.62f, kb), 4 + a * 7, 0, g, Entre(1, 0.75f, kb), Tope(5 - a), Entre(1, 0.86f, kb) - 0.02f * a};
            break;
        }
        case Movimiento::Rueda: {
            const float g = std::clamp(d, -4.4f, 4.4f) * 40 * kGrado, fondo = 1 - std::cos(g);
            p = {std::sin(g) * 507, Entre(c.flota, 0, k), 430 * fondo, std::sin(g) * 46 * kGrado, 0, 1, Tope(4.7f - a), Entre(1, 0.5f, fondo / 2)};
            break;
        }
        case Movimiento::Diagonal:
            if (d >= 0) p = {236 * k + 150 * mas, Entre(c.flota, 0, k), 110 * k + 150 * mas, -32 * kGrado * k, 0, 1, Tope(5.4f - d), std::max(0.4f, 1 - 0.085f * d)};
            else p = {-560 * a - 240 * a * a, c.flota + 30 * a, -330 * a, -50 * kGrado * a, -12 * kGrado * a, 1, Tope(1.9f - 1.15f * a), 1};
            break;
        default: p.y = c.flota; break;
    }
    return p;
}

Pose Llega(float t, float lado, const Pose& desde, const Camara& c) {
    const float q = Tope(t / kFiumLlega), k = Rebota(q);
    auto p = Mezcla(desde, Lugar(Movimiento::Fium, 0, c), k);
    p.z = Entre(desde.z, 0, k) - 430 * Arco(std::min(1.f, q * 1.05f));
    p.y += 70 * Arco(q);
    p.ry = desde.ry * (1 - k) - lado * 2 * float(M_PI) * (1 - Frena(q));
    p.rz = lado * 22 * kGrado * Arco(q);
    p.luz = p.al = 1;
    return p;
}

Pose Sale(float t, float lado, const Camara& c) {
    const float q = Tope((t - kFiumGolpe) / (kFiumTotal - kFiumGolpe)), k = Frena(q);
    const auto fin = Lugar(Movimiento::Fium, -lado, c);
    auto p = Mezcla(Lugar(Movimiento::Fium, 0, c), fin, k);
    p.x -= lado * 230 * Arco(q);
    p.z -= 170 * Arco(q);
    p.y = Entre(c.flota, fin.y, q * q) + 90 * Arco(q);
    p.ry = fin.ry * k - lado * 2 * float(M_PI) * k * (1 - q) * 1.6f;
    p.rz = -lado * 34 * kGrado * Arco(q);
    return p;
}

Caja CajaDe(const Camara& c, const Real& m, const Pose& p) {
    const Vista v(c, p, m.h);
    Caja r{1e9f, 1e9f, -1e9f, -1e9f};
    for (const float u : {-kMedio, kMedio}) for (const float t : {0.f, m.h}) {
        const auto o = v(u, t);
        r = {std::min(r.x0, o.x), std::min(r.y0, o.y), std::max(r.x1, o.x), std::max(r.y1, o.y)};
    }
    return r;
}

void DibujarTarjeta(NVGcontext* vg, Ambiente a, const Laminas& lam, const Tarjeta& t, const Pose& p, const Portada& portada) {
    if (p.al <= 0.01f) return;
    const auto cam = CamaraDe(a);
    const auto& m = MedidaDe(a);
    const Vista v(cam, p, m.h);
    const auto caja = CajaDe(cam, m, p);
    // Las que quedan fuera de la pantalla no gastan órdenes (inclinadas sobresalen un poco).
    const float fuera = p.rz != 0 ? 120 : 16;
    if (caja.x1 < -fuera || caja.x0 > 1280 + fuera) return;
    // Qué cara mira hacia acá. De canto puede no verse ninguna.
    const auto mira = [&](float hondo) {
        const auto a = v(-kMedio, m.h, hondo), b = v(kMedio, m.h, hondo), c = v(-kMedio, 0, hondo);
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    };
    const bool suelta = p.eje != 0 || p.rx != 0;   // la mueven con la palanca
    const bool frente = suelta ? mira(0) > 0 : v.cs > 0, dorso = suelta ? mira(kGrosor) < 0 : !frente;
    const bool girada = std::fabs(v.sn) > 0.02f || p.rx != 0 || !frente;
    const float al = p.al * (t.estela ? 0.13f : 1);
    nvgSave(vg);
    nvgGlobalAlpha(vg, al);
    // Sombra y reflejo en la mesa; se van perdiendo mientras más alto flota.
    if (RealDe(a) && t.sombra && !t.estela && t.corte <= 0) {
        const float cerca = Tope(1 - p.y / 200) * 0.8f;
        const auto s = Ver(cam, p.x, 0, p.z);
        const float k = kLejos / std::max(200.f, kLejos + p.z), rx = kMedio * 1.32f * k * p.e * (0.35f + 0.65f * std::fabs(v.cs)), fin = rx * (1.1f + p.y / 300);
        if (cerca > 0.02f && s.y < 700) {
            nvgSave(vg);
            nvgTranslate(vg, s.x, s.y); nvgScale(vg, 1, 0.11f);
            nvgBeginPath(vg); nvgRect(vg, -fin, -fin, 2 * fin, 2 * fin);
            nvgFillPaint(vg, nvgRadialGradient(vg, 0, 0, rx * 0.35f, fin, nvgRGBAf(0, 0, 0, m.sombra * cerca), nvgRGBAf(0, 0, 0, 0)));
            nvgFill(vg);
            nvgRestore(vg);
        }
        if (lam.reflejo > 0 && p.y < 40 && v.cs > 0.1f && p.rz == 0 && p.rx == 0) {
            auto suelo = p; suelo.y = -p.y;
            nvgSave(vg);
            nvgGlobalAlpha(vg, al * (1 - p.y / 40));
            Columnas(vg, Vista(cam, suelo, m.h), lam.reflejo, -132, 132, 12, -80, girada ? 3 : 1);
            nvgRestore(vg);
        }
    }
    if (t.corte > 0) nvgIntersectScissor(vg, 0, 0, 1280, t.corte);
    if (p.rz != 0) {
        const auto o = v(0, m.h / 2);
        nvgTranslate(vg, o.x, o.y); nvgRotate(vg, p.rz); nvgTranslate(vg, -o.x, -o.y);
    }
    const auto delante = BordeDe(v, m.h, m.r, 0);
    const auto atras = BordeDe(v, m.h, m.r, kGrosor);
    if (girada) {
        std::array<Punto, kBorde * 4 + 2> c;
        const auto n = Casco(delante, atras, c);
        float x0 = c[0].x, x1 = c[0].x;
        for (size_t i = 1; i < n; ++i) { x0 = std::min(x0, c[i].x); x1 = std::max(x1, c[i].x); }
        const auto claro = nvgLerpRGBA(Hex(m.cuerpo_claro), nvgRGB(255, 255, 255), suelta ? 0.1f * std::hypot(v.sn, v.sx) : 0), oscuro = Hex(m.cuerpo_oscuro);
        Figura(vg, c, n);
        if (suelta) {   // el canto que se ve es el claro, esté del lado que esté
            const auto a = v(0, m.h / 2), b = v(0, m.h / 2, kGrosor);
            const float dx = b.x - a.x, dy = b.y - a.y, l = std::max(0.01f, std::hypot(dx, dy)), rx = dx / l * 110, ry = dy / l * 110;
            const float k = 0.5f + 0.5f * std::clamp(v.cs * v.cx * 4, -1.f, 1.f), ox = (a.x + b.x) / 2, oy = (a.y + b.y) / 2;
            nvgFillPaint(vg, nvgLinearGradient(vg, ox + rx, oy + ry, ox - rx, oy - ry, nvgLerpRGBA(oscuro, claro, k), nvgLerpRGBA(claro, oscuro, k)));
        } else nvgFillPaint(vg, nvgLinearGradient(vg, x0, 0, x1, 0, v.sn > 0 ? claro : oscuro, v.sn > 0 ? oscuro : claro));
        nvgFill(vg);
        if (dorso && lam.dorso <= 0) {
            Figura(vg, atras, atras.size());
            nvgFillPaint(vg, nvgLinearGradient(vg, x0, 0, x1, 60, oscuro, claro)); nvgFill(vg);
            const auto hundido = BordeDe(v, m.h, m.r, kGrosor, 0.84f);
            Figura(vg, hundido, hundido.size());
            nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.22f)); nvgFill(vg);
        }
    }
    const int n = !girada ? 1 : t.estela ? 2 : std::clamp(int(std::ceil((caja.x1 - caja.x0) / 40)) + 1, 2, p.rx != 0 ? 4 : 6);
    if (dorso && lam.dorso > 0) Columnas(vg, v, lam.dorso, kMedio + kMargen, -kMedio - kMargen, m.h + kMargen, -kMargen, n, kGrosor);
    if (frente) {
        const float arriba = -m.arte_y, medio = m.arte / 2;
        if (t.portada > 0) Columnas(vg, v, t.portada, -medio, medio, arriba, arriba - m.arte, n);
        else {   // sin imagen: el cuadro de color con las iniciales, inclinado igual
            nvgSave(vg);
            Inclinar(vg, v, arriba - medio);
            portada(vg, -medio, -medio, m.arte, t.id, 0);
            nvgRestore(vg);
        }
        Columnas(vg, v, lam.giro, -kMedio - kMargen, kMedio + kMargen, m.h + kMargen, -kMargen, n);
        if (!t.estela) {
            nvgSave(vg);
            Inclinar(vg, v, -m.codigo_y);
            violet::Negrita(vg);
            nvgTextLetterSpacing(vg, 1);
            gfx::drawText(vg, 0.5f, 0, m.codigo, Hex(m.tinta_codigo), t.codigo.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgRestore(vg);
        }
    }
    if ((frente || dorso) && !t.estela) {
        const auto& cara = frente ? delante : atras;
        const float hondo = frente ? 0 : kGrosor;
        {
            const float luz = p.luz * (1 - (suelta ? 0.2f : 0.38f) * std::fabs(v.sn)) * (1 - 0.12f * std::fabs(v.sx));
            if (luz < 0.995f) { Figura(vg, cara, cara.size()); nvgFillColor(vg, nvgRGBAf(0, 0, 0, 1 - luz)); nvgFill(vg); }
            // El brillo cruza la tarjeta mientras gira.
            const float brillo = 0.26f * std::fabs(std::sin(2 * p.ry)) * luz;
            if (brillo > 0.02f) {
                const float x0 = v(-kMedio, m.h / 2, hondo).x, w = v(kMedio, m.h / 2, hondo).x - x0, c = x0 + w * std::clamp(0.5f - v.sn * 0.9f, -0.2f, 1.2f), ancho = std::fabs(w) * 0.3f;
                const auto si = nvgRGBAf(1, 1, 1, brillo), no = nvgRGBAf(1, 1, 1, 0);
                nvgSave(vg);
                nvgIntersectScissor(vg, c - ancho, -200, ancho, 1200);
                Figura(vg, cara, cara.size()); nvgFillPaint(vg, nvgLinearGradient(vg, c - ancho, 0, c, 0, no, si)); nvgFill(vg);
                nvgRestore(vg); nvgSave(vg);
                nvgIntersectScissor(vg, c, -200, ancho, 1200);
                Figura(vg, cara, cara.size()); nvgFillPaint(vg, nvgLinearGradient(vg, c, 0, c + ancho, 0, si, no)); nvgFill(vg);
                nvgRestore(vg);
            }
            if (t.filo && t.alfa_filo > 0) {
                auto c = violet::Accent(); c.a *= t.alfa_filo;
                Figura(vg, cara, cara.size());
                nvgLineJoin(vg, NVG_ROUND); nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 3); nvgStroke(vg);
            }
        }
    }
    nvgRestore(vg);
}

} // namespace sphaira::ui::estante
