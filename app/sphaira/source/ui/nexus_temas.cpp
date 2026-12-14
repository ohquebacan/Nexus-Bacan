// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus_insignia.hpp"
#include "ui/nexus_temas.hpp"
#include "nexus_traduccion.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nvg_util.hpp"
#include "app.hpp"
#include "ui/progress_box.hpp"
#include "nexus/home_badges.hpp"
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstdlib>
#include <cstring>

namespace sphaira::ui {
namespace {

constexpr int Columnas = 4;
constexpr float CartaW = 248, CartaH = 138, Hueco = 14;
constexpr float GridX = (1280 - (Columnas * CartaW + (Columnas - 1) * Hueco)) / 2;
constexpr float GridY = 164;   // 3 filas de 4 caben antes de la línea de abajo (652)

NVGcolor Hex(const char* v, NVGcolor def) {
    if (!v) return def;
    while (*v == ' ' || *v == '\t') ++v;
    if (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) v += 2;
    else if (*v == '#') ++v;
    char* fin{};
    const unsigned long n = std::strtoul(v, &fin, 16);
    const auto digitos = fin - v;
    if (digitos == 6) return nvgRGB((n >> 16) & 0xff, (n >> 8) & 0xff, n & 0xff);
    if (digitos == 8) return nvgRGBA((n >> 24) & 0xff, (n >> 16) & 0xff, (n >> 8) & 0xff, n & 0xff);
    return def;
}

// Lee los colores de un tema sin cargarlo, para dibujar su muestra.
// Las rutas romfs:/ solo se pueden leer con el romfs montado.
void LeerColores(const char* ruta, NVGcolor* fondo, NVGcolor* panel, NVGcolor* linea, NVGcolor* acento, NVGcolor* fuerte, NVGcolor* elegido, NVGcolor* texto, NVGcolor* info) {
    const bool romfs = !std::strncmp(ruta, "romfs:", 6);
    if (romfs && R_FAILED(romfsInit())) return;
    if (auto f = std::fopen(ruta, "r")) {
        char linea_txt[256];
        while (std::fgets(linea_txt, sizeof(linea_txt), f)) {
            char* igual = std::strchr(linea_txt, '=');
            if (!igual) continue;
            *igual = 0;
            char* clave = linea_txt;
            while (*clave == ' ') ++clave;
            for (char* e = igual - 1; e >= clave && (*e == ' ' || *e == '\t'); --e) *e = 0;
            const char* valor = igual + 1;
            if (!std::strcmp(clave, "background")) *fondo = Hex(valor, *fondo);
            else if (!std::strcmp(clave, "grid")) *panel = Hex(valor, *panel);
            else if (!std::strcmp(clave, "line_separator")) *linea = Hex(valor, *linea);
            else if (!std::strcmp(clave, "highlight_1")) *acento = Hex(valor, *acento);
            else if (!std::strcmp(clave, "progressbar")) *fuerte = Hex(valor, *fuerte);
            else if (!std::strcmp(clave, "selected_background")) *elegido = Hex(valor, *elegido);
            else if (!std::strcmp(clave, "text")) *texto = Hex(valor, *texto);
            else if (!std::strcmp(clave, "text_info")) *info = Hex(valor, *info);
        }
        std::fclose(f);
    }
    if (romfs) romfsExit();
}

} // namespace

TemasPicker::TemasPicker() {
    SetPos(0, 0, 1280, 720);
    m_original = App::GetThemeIndex();
    const auto lista = App::GetThemeMetaList();
    for (s64 i = 0; i < (s64)lista.size(); ++i) {
        const auto& meta = lista[i];
        // Solo los temas de OQB; los de Nexus/Sphaira no tienen el estilo plano.
        if (!std::strstr(meta.ini_path.s, "bacan_")) continue;
        Muestra m{};
        m.indice = i;
        m.nombre = meta.name;
        const std::string prefijo = "Nexus Bacán - ";
        if (m.nombre.starts_with(prefijo)) m.nombre = m.nombre.substr(prefijo.size());
        m.fondo = nvgRGB(11, 15, 10); m.panel = nvgRGB(18, 23, 17); m.linea = nvgRGB(42, 51, 39);
        m.acento = nvgRGB(157, 234, 154); m.fuerte = m.acento; m.elegido = nvgRGB(27, 42, 24);
        m.texto = nvgRGB(232, 237, 230); m.info = nvgRGB(154, 163, 150);
        LeerColores(meta.ini_path.s, &m.fondo, &m.panel, &m.linea, &m.acento, &m.fuerte, &m.elegido, &m.texto, &m.info);
        if (i == m_original) m_sel = m_muestras.size();
        m_muestras.emplace_back(std::move(m));
    }

    SetAction(Button::LEFT, Action{[this]{ Mover(-1); }});
    SetAction(Button::RIGHT, Action{[this]{ Mover(+1); }});
    SetAction(Button::UP, Action{[this]{ Mover(-Columnas); }});
    SetAction(Button::DOWN, Action{[this]{ Mover(+Columnas); }});
    SetAction(Button::A, Action{TR("Usar este tema"), [this]{
        App::SaveTheme();
        insignia::Precargar();   // la insignia USB toma los colores del tema nuevo
        SetPop();
        // Y los íconos del HOME que ya la tienen se repintan con esos colores.
        App::Push<ProgressBox>(0, TR("Cambiando el color de la marca USB"), TR("Íconos del menú HOME"),
            [](ProgressBox*) { return nexusapp::RepintarInsignias(); }, [](Result) {});
    }});
    SetAction(Button::B, Action{TR("Cancelar"), [this]{
        if (App::GetThemeIndex() != m_original) App::SetTheme(m_original);
        SetPop();
    }});
}

void TemasPicker::Mover(int delta) {
    if (m_muestras.empty()) return;
    const int n = (int)m_muestras.size();
    int nuevo = (int)m_sel + delta;
    if (delta == 1 || delta == -1) nuevo = (nuevo + n) % n;
    else if (nuevo < 0 || nuevo >= n) {
        // Abajo desde la primera fila cae en la última carta si no hay justo debajo.
        if (delta > 0 && (int)m_sel / Columnas < (n - 1) / Columnas) nuevo = n - 1;
        else return;
    }
    if (nuevo == (int)m_sel) return;
    m_sel = nuevo;
    // Vista previa en vivo: toda la app (detrás también) toma el color.
    App::SetTheme(m_muestras[m_sel].indice);
}

void TemasPicker::Update(Controller* controller, TouchInfo* touch) {
    Widget::Update(controller, touch);
}

void TemasPicker::Draw(NVGcontext* vg, Theme* theme) {
    auto velo = violet::Background(); velo.a = 0.94f;
    gfx::drawRect(vg, 0, 0, 1280, 720, velo);

    violet::Title(vg, GridX, 64, 40, violet::Text(), TR("TEMA"));
    violet::Title(vg, GridX + violet::TitleWidth(vg, 40, TR("TEMA ")), 64, 40, violet::Accent(), TR("Y COLORES"));
    gfx::drawText(vg, GridX, 120, 19, violet::Lilac(),
        TR("Mueve el cursor: la app cambia de color al instante. A lo deja, B vuelve al de antes."));

    for (size_t i = 0; i < m_muestras.size(); ++i) {
        const auto& m = m_muestras[i];
        const float x = GridX + (i % Columnas) * (CartaW + Hueco);
        const float y = GridY + (i / Columnas) * (CartaH + Hueco);
        const bool sel = i == m_sel;

        // La carta usa los colores del propio tema, no los del activo.
        nvgBeginPath(vg); nvgRoundedRect(vg, x, y, CartaW, CartaH, 10);
        nvgFillColor(vg, m.fondo); nvgFill(vg);
        nvgStrokeColor(vg, sel ? m.acento : m.linea); nvgStrokeWidth(vg, sel ? 3.0f : 1.0f); nvgStroke(vg);

        // Mini pantalla: marca, una tarjeta elegida, otra normal y la barra.
        // Todo con los colores del propio tema (el texto también: en Claro es oscuro).
        violet::Title(vg, x + 16, y + 12, 16, m.texto, "NEXUS");
        violet::Title(vg, x + 16 + violet::TitleWidth(vg, 16, "NEXUS "), y + 12, 16, m.acento, "BACÁN");
        nvgBeginPath(vg); nvgRoundedRect(vg, x + 16, y + 36, 100, 42, 6);
        nvgFillColor(vg, m.elegido); nvgFill(vg);
        nvgStrokeColor(vg, m.acento); nvgStrokeWidth(vg, 2); nvgStroke(vg);
        nvgBeginPath(vg); nvgRoundedRect(vg, x + 126, y + 36, CartaW - 142, 42, 6);
        nvgFillColor(vg, m.panel); nvgFill(vg);
        nvgStrokeColor(vg, m.linea); nvgStrokeWidth(vg, 1); nvgStroke(vg);
        gfx::drawRect(vg, x + 26, y + 48, 50, 6, m.acento, 3);
        gfx::drawRect(vg, x + 26, y + 62, 72, 4, m.info, 2);
        gfx::drawRect(vg, x + 136, y + 48, 60, 6, m.info, 3);
        gfx::drawRect(vg, x + 16, y + 88, CartaW - 32, 6, m.linea, 3);
        gfx::drawRect(vg, x + 16, y + 88, (CartaW - 32) * 0.64f, 6, m.fuerte, 3);

        violet::Title(vg, x + 16, y + 104, 20, sel ? m.acento : m.texto, m.nombre.c_str());
        if ((s64)m.indice == m_original) {
            gfx::drawText(vg, x + CartaW - 16, y + 108, 14, m.info, TR("actual"), NVG_ALIGN_RIGHT | NVG_ALIGN_TOP);
        }
    }

    gfx::drawRect(vg, 30, 652, 1220, 1, violet::Line());
    Widget::Draw(vg, theme);
}

namespace {
struct ColorMarca { const char* nombre; int rgb; };   // rgb -1 = el del tema
constexpr ColorMarca kColores[] = {
    {"Del tema", -1}, {"Neón", 0xd0ff00}, {"Ámbar", 0xffd25a}, {"Amatista", 0xc0a8ee},
    {"Rojo", 0xf0364c},   {"Verde", 0x9dea9a}, {"Celeste", 0x4cc9f0}, {"Naranja", 0xff8a3d},
    {"Rosa", 0xff6fb5},   {"Grafito", 0xa9b8c8}, {"Blanco", 0xf2f2f2}, {"Negro", 0x0e0e0e},
};
constexpr size_t kNumColores = sizeof(kColores) / sizeof(kColores[0]);
// Para el ícono de la app: «Original» en vez de «Negro» (la U negra sobre su
// fondo oscuro no se vería). -3 = el original.
constexpr ColorMarca kColoresApp[] = {
    {"Original", -3},     {"Del tema", -1}, {"Neón", 0xd0ff00}, {"Ámbar", 0xffd25a},
    {"Amatista", 0xc0a8ee}, {"Rojo", 0xf0364c}, {"Verde", 0x9dea9a}, {"Celeste", 0x4cc9f0},
    {"Naranja", 0xff8a3d}, {"Rosa", 0xff6fb5}, {"Grafito", 0xa9b8c8}, {"Blanco", 0xf2f2f2},
};
static_assert(sizeof(kColoresApp) / sizeof(kColoresApp[0]) == kNumColores);
const ColorMarca& Opcion(bool app, size_t i) { return app ? kColoresApp[i] : kColores[i]; }

// El ícono de la app: la U sobre su fondo oscuro, en el color dado.
void DibujarIconoApp(NVGcontext* vg, float x, float y, float L, const NVGcolor& u) {
    nvgBeginPath(vg); nvgRoundedRect(vg, x, y, L, L, 6);
    nvgFillColor(vg, nvgRGB(12, 11, 16)); nvgFill(vg);
    const float gs = L * 0.64f, k = gs / 164.f, gx = x + (L - gs) / 2, gy = y + (L - gs * 131.f / 164.f) / 2;
    const auto r = [&](float a, float b, float c, float d) {
        nvgRect(vg, gx + (a - 46) * k, gy + (b - 62) * k, (c - a) * k, (d - b) * k);
    };
    nvgBeginPath(vg);
    r(46, 62, 74, 193); r(182, 62, 210, 193); r(46, 166, 210, 193); r(94, 106, 122, 134); r(138, 106, 166, 134);
    nvgFillColor(vg, u); nvgFill(vg);
}

NVGcolor Rgb(int v) { return nvgRGB((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff); }

// La misma insignia que se pone en el HOME: placa del color y la «U» de Nexus
// Bacán en el color que más contraste (fondo del tema, su texto o blanco).
void DibujarMarca(NVGcontext* vg, float x, float y, float L, const NVGcolor& placa) {
    const auto luz = [](const NVGcolor& c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; };
    NVGcolor u = violet::Background();
    for (const auto& o : {violet::Text(), nvgRGBf(1, 1, 1)})
        if (std::fabs(luz(o) - luz(placa)) > std::fabs(luz(u) - luz(placa))) u = o;
    nvgBeginPath(vg); nvgRoundedRect(vg, x, y, L, L, L / 6);
    nvgFillColor(vg, placa); nvgFill(vg);
    const float gs = L * 0.56f, k = gs / 164.f, gx = x + (L - gs) / 2, gy = y + (L - gs * 131.f / 164.f) / 2;
    const auto r = [&](float a, float b, float c, float d) {
        nvgRect(vg, gx + (a - 46) * k, gy + (b - 62) * k, (c - a) * k, (d - b) * k);
    };
    nvgBeginPath(vg);
    r(46, 62, 74, 193); r(182, 62, 210, 193); r(46, 166, 210, 193); r(94, 106, 122, 134); r(138, 106, 166, 134);
    nvgFillColor(vg, u); nvgFill(vg);
}
} // namespace

ColorInsigniaPicker::ColorInsigniaPicker(bool icono_app) : m_app{icono_app} {
    SetPos(0, 0, 1280, 720);
    m_original = m_app ? insignia::ColorApp() : insignia::ColorElegido();
    for (size_t i = 0; i < kNumColores; ++i) if (Opcion(m_app, i).rgb == m_original) m_sel = i;
    SetAction(Button::LEFT, Action{[this]{ Mover(-1); }});
    SetAction(Button::RIGHT, Action{[this]{ Mover(+1); }});
    SetAction(Button::UP, Action{[this]{ Mover(-Columnas); }});
    SetAction(Button::DOWN, Action{[this]{ Mover(+Columnas); }});
    SetAction(Button::A, Action{TR("Usar este color"), [this]{
        const int rgb = Opcion(m_app, m_sel).rgb;
        SetPop();
        if (rgb == m_original) return;
        if (m_app) {
            insignia::ElegirColorApp(rgb);
            App::Push<ProgressBox>(0, TR("Cambiando el color del ícono"), TR("Íconos del menú HOME"),
                [](ProgressBox*) { return nexusapp::RepintarIconoApp(); }, [](Result) {});
            return;
        }
        insignia::ElegirColor(rgb);
        App::Push<ProgressBox>(0, TR("Cambiando el color de la marca USB"), TR("Íconos del menú HOME"),
            [](ProgressBox*) { return nexusapp::RepintarInsignias(); }, [](Result) {});
    }});
    SetAction(Button::B, Action{TR("Cancelar"), [this]{ SetPop(); }});
}

void ColorInsigniaPicker::Mover(int delta) {
    const int n = (int)kNumColores;
    int nuevo = (int)m_sel + delta;
    if (delta == 1 || delta == -1) nuevo = (nuevo + n) % n;
    else if (nuevo < 0 || nuevo >= n) return;
    m_sel = nuevo;
}

void ColorInsigniaPicker::Update(Controller* controller, TouchInfo* touch) {
    Widget::Update(controller, touch);
}

void ColorInsigniaPicker::Draw(NVGcontext* vg, Theme* theme) {
    auto velo = violet::Background(); velo.a = 0.94f;
    gfx::drawRect(vg, 0, 0, 1280, 720, velo);

    const char* t1 = m_app ? TR("ÍCONO DE") : TR("COLOR DE LA");
    const char* t1e = m_app ? TR("ÍCONO DE ") : TR("COLOR DE LA ");
    violet::Title(vg, GridX, 64, 40, violet::Text(), t1);
    violet::Title(vg, GridX + violet::TitleWidth(vg, 40, t1e), 64, 40, violet::Accent(), m_app ? TR("NEXUS BACÁN") : TR("MARCA USB"));
    gfx::drawText(vg, GridX, 120, 19, violet::Lilac(), m_app
        ? TR("El de Nexus Bacán en el menú HOME. A lo deja, B vuelve atrás.")
        : TR("La que va sobre los juegos del USB en el menú HOME. A lo deja, B vuelve atrás."));

    for (size_t i = 0; i < kNumColores; ++i) {
        const auto& c = Opcion(m_app, i);
        const float x = GridX + (i % Columnas) * (CartaW + Hueco);
        const float y = GridY + (i / Columnas) * (CartaH + Hueco);
        const bool sel = i == m_sel;
        const auto placa = c.rgb == -3 ? nvgRGB(192, 168, 238) : c.rgb < 0 ? violet::Marca() : Rgb(c.rgb);

        violet::Card(vg, Vec4(x, y, CartaW, CartaH), sel, true);
        // Un ícono de juego de muestra con la marca en su esquina, como en el HOME.
        const float il = 104, ix = x + 16, iy = y + (CartaH - il) / 2;
        if (m_app) DibujarIconoApp(vg, ix, iy, il, placa);
        else {
            nvgBeginPath(vg); nvgRoundedRect(vg, ix, iy, il, il, 6);
            nvgFillPaint(vg, nvgLinearGradient(vg, ix, iy, ix + il, iy + il, nvgRGB(70, 86, 120), nvgRGB(34, 30, 46)));
            nvgFill(vg);
            DibujarMarca(vg, ix + il - 44, iy + il - 44, 38, placa);
        }

        // Nombre y notas en líneas propias, en el ancho que queda a la derecha.
        const float tx = ix + il + 14;
        std::vector<std::string> notas;
        if (c.rgb == -1) notas.emplace_back(TR("sigue al tema"));
        if (c.rgb == m_original) notas.emplace_back(TR("actual"));
        const float alto = 26 + notas.size() * 20;
        float ty = y + (CartaH - alto) / 2 + 13;
        gfx::drawText(vg, tx, ty, 21, sel ? violet::Accent() : violet::Text(), TR(c.nombre), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        for (const auto& n : notas) {
            ty += 22;
            gfx::drawText(vg, tx, ty, 15, violet::Lilac(), n.c_str(), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        }
    }

    gfx::drawRect(vg, 30, 652, 1220, 1, violet::Line());
    Widget::Draw(vg, theme);
}

} // namespace sphaira::ui
