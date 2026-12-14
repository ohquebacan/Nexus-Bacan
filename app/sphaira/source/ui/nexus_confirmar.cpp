// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_confirmar.hpp"
#include "nexus_traduccion.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nexus_dialog.hpp"
#include "ui/nvg_util.hpp"
#include "app.hpp"
#include <cstdio>

namespace sphaira::ui {

ConfirmarMover::ConfirmarMover(std::string titulo, std::string subtitulo, Lado origen, Lado destino,
                               std::string aviso, std::string accion, bool cabe, std::function<void()> confirmar)
: m_titulo{std::move(titulo)}, m_subtitulo{std::move(subtitulo)}, m_aviso{std::move(aviso)}, m_accion{std::move(accion)}
, m_origen{std::move(origen)}, m_destino{std::move(destino)}, m_cabe{cabe}, m_confirmar{std::move(confirmar)} {
    SetPos(0, 0, 1280, 720);
    if (m_cabe) {
        SetAction(Button::A, Action{[this]{
            auto cb = m_confirmar;
            SetPop();
            if (cb) cb();
        }});
    }
    SetAction(Button::B, Action{[this]{ SetPop(); }});
}

void ConfirmarMover::Draw(NVGcontext* vg, Theme* theme) {
    auto velo = violet::Background(); velo.a = 0.82f;
    gfx::drawRect(vg, 0, 0, 1280, 720, velo);
    // El pie de abajo, liso: así no se mezclan los botones de la pantalla de atrás.
    gfx::drawRect(vg, 0, 653, 1280, 67, violet::Background());
    gfx::drawRect(vg, 30, 652, 1220, 1, violet::Line());

    const float w = 760, x = (1280 - w) / 2, y = 112, h = 470;
    violet::Shape(vg, {x, y, w, h}, 12);
    nvgFillColor(vg, violet::Panel()); nvgFill(vg);
    nvgStrokeColor(vg, violet::Accent()); nvgStrokeWidth(vg, 1.5f); nvgStroke(vg);

    const float px = x + 40, pw = w - 80;
    violet::TitleText(vg, px, y + 34, 34, NVG_ALIGN_LEFT | NVG_ALIGN_TOP, violet::Text(), m_titulo);
    nvgSave(vg);
    nvgIntersectScissor(vg, px, y + 82, pw, 34);
    gfx::drawText(vg, px, y + 84, 24, violet::Text(), m_subtitulo.c_str());
    nvgRestore(vg);

    // Antes → después de cada lado.
    const float by = y + 136, bw = (pw - 70) / 2, bh = 92;
    const auto lado = [&](const Lado& l, float bx, bool libera) {
        violet::Shape(vg, {bx, by, bw, bh}, 8);
        nvgFillColor(vg, violet::Background()); nvgFill(vg);
        nvgStrokeColor(vg, violet::Line()); nvgStrokeWidth(vg, 1); nvgStroke(vg);
        gfx::drawText(vg, bx + 18, by + 16, 16, violet::Lilac(), (l.nombre + TR(" · libre")).c_str());
        char t[64];
        if (l.conocido) std::snprintf(t, sizeof(t), "%.1f → %.1f GB", l.antes, l.despues);
        else std::snprintf(t, sizeof(t), TR("sin datos"));
        const auto c = !l.conocido ? violet::Lilac() : libera ? violet::Accent() : (l.despues < 0 ? violet::Red() : violet::Text());
        gfx::drawText(vg, bx + 18, by + 46, 26, c, t);
    };
    lado(m_origen, px, true);
    violet::Title(vg, px + bw + 35, by + bh / 2, 34, violet::Accent(), "→", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    lado(m_destino, px + bw + 70, false);

    // Aviso: verde si todo bien, dorado si no cabe.
    const float ay = by + bh + 24, ah = 92;
    const auto tono = m_cabe ? violet::Accent() : violet::Gold();
    auto fondo = tono; fondo.a = 0.10f;
    violet::Shape(vg, {px, ay, pw, ah}, 8);
    nvgFillColor(vg, fondo); nvgFill(vg);
    nvgStrokeColor(vg, tono); nvgStrokeWidth(vg, 1); nvgStroke(vg);
    nvgSave(vg);
    nvgTextLineHeight(vg, 1.35f);
    nvgIntersectScissor(vg, px + 18, ay + 10, pw - 36, ah - 20);
    gfx::drawTextBox(vg, px + 18, ay + 14, 19, pw - 36, tono, m_aviso.c_str());
    nvgRestore(vg);

    // Dos botones fijos: A hace, B cancela.
    const float boty = y + h - 82, botw = (pw - 20) / 2;
    if (m_cabe) {
        const auto a = std::string(gfx::getButton(Button::A)) + "  " + m_accion;
        nexusdialog::Button(vg, {px, boty, botw, 54}, a.c_str(), true);
    } else {
        nexusdialog::Button(vg, {px, boty, botw, 54}, TR("No hay espacio"), false);
    }
    const auto b = std::string(gfx::getButton(Button::B)) + TR("  Cancelar");
    nexusdialog::Button(vg, {px + botw + 20, boty, botw, 54}, b.c_str(), false);

    Widget::Draw(vg, theme);
}

PantallaListo::PantallaListo(bool ok, std::string frase, std::string detalle, std::string aviso)
: m_ok{ok}, m_frase{std::move(frase)}, m_detalle{std::move(detalle)}, m_aviso{std::move(aviso)} {
    SetPos(0, 0, 1280, 720);
    SetAction(Button::A, Action{[this]{ SetPop(); }});
    SetAction(Button::B, Action{[this]{ SetPop(); }});
}

PantallaListo::PantallaListo(bool ok, std::string frase, std::string detalle, std::string aviso,
                             std::string boton_a, std::function<void()> accion_a, std::string boton_b,
                             std::function<void()> accion_b)
: m_ok{ok}, m_frase{std::move(frase)}, m_detalle{std::move(detalle)}, m_aviso{std::move(aviso)},
  m_boton_a{std::move(boton_a)}, m_boton_b{std::move(boton_b)} {
    SetPos(0, 0, 1280, 720);
    SetAction(Button::A, Action{[this, accion_a]{ SetPop(); if (accion_a) accion_a(); }});
    SetAction(Button::B, Action{[this, accion_b]{ SetPop(); if (accion_b) accion_b(); }});
}

void PantallaListo::Draw(NVGcontext* vg, Theme* theme) {
    gfx::drawRect(vg, 0, 0, 1280, 720, violet::Background());
    violet::Logo(vg, 50, 22, 58);
    const auto tono = m_ok ? violet::Accent() : violet::Gold();
    const char* titulo = m_ok ? TR("LISTO") : TR("NO SE TERMINÓ");
    const float tw = violet::TitleWidth(vg, 64, titulo);
    float y = 150;
    violet::Title(vg, 640 - tw / 2, y, 64, m_ok ? violet::Text() : violet::Gold(), titulo);
    if (m_ok) {
        // Palomita dibujada (Upheaval no trae ✓).
        const float cx = 640 + tw / 2 + 38, cy = y + 32;
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx - 18, cy);
        nvgLineTo(vg, cx - 5, cy + 14);
        nvgLineTo(vg, cx + 20, cy - 16);
        nvgStrokeColor(vg, tono); nvgStrokeWidth(vg, 8); nvgLineCap(vg, NVG_SQUARE); nvgStroke(vg);
    }
    y += 104;
    // Cada bloque mide su alto real: un aviso de tres líneas no se sale del recuadro
    // ni pisa el botón.
    const auto alto = [&](float size, float ancho, float linea, const std::string& t) {
        nvgSave(vg); nvgFontSize(vg, size); nvgTextLineHeight(vg, linea); nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        float b[4]{}; nvgTextBoxBounds(vg, 0, 0, ancho, t.c_str(), nullptr, b); nvgRestore(vg);
        return b[3] - b[1];
    };
    nvgSave(vg);
    nvgTextLineHeight(vg, 1.3f);
    gfx::drawTextBox(vg, 240, y, 28, 800, violet::Text(), m_frase.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
    nvgRestore(vg);
    y += alto(28, 800, 1.3f, m_frase) + 30;
    if (!m_detalle.empty()) {
        nvgSave(vg);
        nvgTextLineHeight(vg, 1.35f);
        gfx::drawTextBox(vg, 240, y, 18, 800, violet::Lilac(), m_detalle.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgRestore(vg);
        y += alto(18, 800, 1.35f, m_detalle) + 30;
    }
    if (!m_aviso.empty()) {
        const float th = alto(19, 660, 1.3f, m_aviso), bh = th + 30;
        auto fondo = tono; fondo.a = 0.10f;
        violet::Shape(vg, {290, y, 700, bh}, 8);
        nvgFillColor(vg, fondo); nvgFill(vg);
        nvgStrokeColor(vg, tono); nvgStrokeWidth(vg, 1); nvgStroke(vg);
        nvgSave(vg);
        nvgTextLineHeight(vg, 1.3f);
        gfx::drawTextBox(vg, 310, y + 15, 19, 660, tono, m_aviso.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgRestore(vg);
        y += bh + 28;
    }
    const auto a = std::string(gfx::getButton(Button::A)) + "  " + m_boton_a;
    if (m_boton_b.empty()) {
        nexusdialog::Button(vg, {490, std::max(y, 560.f), 300, 56}, a.c_str(), true);
    } else {
        const auto b = std::string(gfx::getButton(Button::B)) + "  " + m_boton_b;
        nexusdialog::Button(vg, {330, std::max(y, 560.f), 300, 56}, a.c_str(), true);
        nexusdialog::Button(vg, {650, std::max(y, 560.f), 300, 56}, b.c_str(), false);
    }
    Widget::Draw(vg, theme);
}

namespace {
// Una consola vista de frente: pantalla y los dos mandos a los lados.
void DibujoConsola(NVGcontext* vg, float cx, float cy, const NVGcolor& c) {
    nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 4); nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg); nvgRoundedRect(vg, cx - 46, cy - 28, 92, 56, 10); nvgStroke(vg);
    nvgBeginPath(vg); nvgMoveTo(vg, cx - 26, cy - 28); nvgLineTo(vg, cx - 26, cy + 28);
    nvgMoveTo(vg, cx + 26, cy - 28); nvgLineTo(vg, cx + 26, cy + 28); nvgStroke(vg);
}
// La U de NEXUS: un conector USB visto de frente.
void DibujoUsb(NVGcontext* vg, float cx, float cy, const NVGcolor& c) {
    nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 6); nvgLineJoin(vg, NVG_MITER);
    nvgBeginPath(vg); nvgMoveTo(vg, cx - 30, cy - 32); nvgLineTo(vg, cx - 30, cy + 30);
    nvgLineTo(vg, cx + 30, cy + 30); nvgLineTo(vg, cx + 30, cy - 32); nvgStroke(vg);
    nvgBeginPath(vg); nvgRect(vg, cx - 16, cy - 10, 10, 12); nvgRect(vg, cx + 6, cy - 10, 10, 12);
    nvgFillColor(vg, c); nvgFill(vg);
}
void Flecha(NVGcontext* vg, float x0, float x1, float y, const NVGcolor& c) {
    nvgStrokeColor(vg, c); nvgStrokeWidth(vg, 4); nvgLineCap(vg, NVG_ROUND);
    nvgBeginPath(vg); nvgMoveTo(vg, x0, y); nvgLineTo(vg, x1, y);
    nvgMoveTo(vg, x1 - 14, y - 12); nvgLineTo(vg, x1, y); nvgLineTo(vg, x1 - 14, y + 12); nvgStroke(vg);
}
} // namespace

PantallaVariasConsolas::PantallaVariasConsolas(std::string seguir, std::function<void()> accion)
: m_seguir{std::move(seguir)} {
    SetPos(0, 0, 1280, 720);
    SetAction(Button::A, Action{[this]{ SetPop(); }});
    SetAction(Button::B, Action{[this]{ SetPop(); }});
    if (!m_seguir.empty() && accion) SetAction(Button::X, Action{[this, accion]{ SetPop(); accion(); }});
}

void PantallaVariasConsolas::Draw(NVGcontext* vg, Theme* theme) {
    gfx::drawRect(vg, 0, 0, 1280, 720, violet::Background());
    violet::Logo(vg, 50, 22, 58);
    const auto fg = violet::Text(), muted = violet::Lilac(), acento = violet::Accent();
    violet::Title(vg, 54, 108, 34, fg, TR("UN USB,"));
    violet::Title(vg, 54 + violet::TitleWidth(vg, 34, TR("UN USB, ")), 108, 34, acento, TR("VARIAS CONSOLAS"));
    gfx::drawText(vg, 54, 154, 19, muted, TR("Tus juegos van en el USB; cada consola los agrega con un botón."));

    // El recorrido: tu consola → el USB → otra consola.
    violet::Card(vg, {54, 190, 1172, 240}, false);
    struct Nodo { float cx; const char* titulo; const char* texto; int tipo; };
    const Nodo nodos[] = {
        {250, TR("Tu consola"), TR("Mueves juegos al USB.\nSe guarda su permiso solo."), 0},
        {640, TR("El USB"), TR("Lleva los juegos\ny sus permisos."), 1},
        {1030, TR("Otra consola"), TR("Lo conectas y eliges\n«Agregar». Reinicias."), 0},
    };
    for (const auto& n : nodos) {
        const Vec4 caja{n.cx - 95, 212, 190, 116};
        violet::Card(vg, caja, n.tipo == 1, true);
        if (n.tipo == 1) DibujoUsb(vg, n.cx, 270, acento); else DibujoConsola(vg, n.cx, 270, acento);
        gfx::drawText(vg, n.cx, 344, 21, fg, n.titulo, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgSave(vg); nvgTextLineHeight(vg, 1.3f);
        gfx::drawTextBox(vg, n.cx - 150, 374, 16, 300, muted, n.texto, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgRestore(vg);
    }
    Flecha(vg, 372, 512, 270, acento);
    Flecha(vg, 762, 902, 270, acento);

    // Qué viaja y qué no.
    struct Caja { const char* etiqueta; const char* texto; NVGcolor color; };
    const Caja cajas[] = {
        {TR("VIAJA"), TR("Los juegos, sus actualizaciones y DLC."), violet::Accent()},
        {TR("NO VIAJA"), TR("Las partidas: cada consola tiene las suyas."), muted},
        {TR("A VECES NO"), TR("Lo comprado en la eShop de otra consola: necesita su archivo original."), violet::Gold()},
    };
    const float w = (1172 - 2 * 16) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        const float x = 54 + i * (w + 16);
        violet::Card(vg, {x, 450, w, 112}, false, true);
        violet::Pill(vg, x + w - 18, 474, cajas[i].etiqueta, cajas[i].color);
        nvgSave(vg); nvgTextLineHeight(vg, 1.3f);
        gfx::drawTextBox(vg, x + 20, 498, 17, w - 40, fg, cajas[i].texto);
        nvgRestore(vg);
    }

    const auto a = std::string(gfx::getButton(Button::A)) + TR("  Entendido");
    if (m_seguir.empty()) {
        nexusdialog::Button(vg, {490, 590, 300, 56}, a.c_str(), true);
    } else {
        const auto x = std::string(gfx::getButton(Button::X)) + "  " + m_seguir;
        nexusdialog::Button(vg, {300, 590, 330, 56}, x.c_str(), true);
        nexusdialog::Button(vg, {650, 590, 330, 56}, a.c_str(), false);
    }
    Widget::Draw(vg, theme);
}

} // namespace sphaira::ui
