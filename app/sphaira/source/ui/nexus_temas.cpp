// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus_insignia.hpp"
#include "ui/nexus_temas.hpp"
#include "nexus_traduccion.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nvg_util.hpp"
#include "app.hpp"
#include <cstdio>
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

} // namespace sphaira::ui
