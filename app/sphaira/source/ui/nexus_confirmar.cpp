// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_confirmar.hpp"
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
        SetAction(Button::A, Action{m_accion, [this]{
            auto cb = m_confirmar;
            SetPop();
            if (cb) cb();
        }});
    }
    SetAction(Button::B, Action{"Cancelar", [this]{ SetPop(); }});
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
        gfx::drawText(vg, bx + 18, by + 16, 16, violet::Lilac(), (l.nombre + " · libre").c_str());
        char t[64];
        if (l.conocido) std::snprintf(t, sizeof(t), "%.1f → %.1f GB", l.antes, l.despues);
        else std::snprintf(t, sizeof(t), "sin datos");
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
        nexusdialog::Button(vg, {px, boty, botw, 54}, "No hay espacio", false);
    }
    const auto b = std::string(gfx::getButton(Button::B)) + "  Cancelar";
    nexusdialog::Button(vg, {px + botw + 20, boty, botw, 54}, b.c_str(), false);

    Widget::Draw(vg, theme);
}

PantallaListo::PantallaListo(bool ok, std::string frase, std::string detalle, std::string aviso)
: m_ok{ok}, m_frase{std::move(frase)}, m_detalle{std::move(detalle)}, m_aviso{std::move(aviso)} {
    SetPos(0, 0, 1280, 720);
    SetAction(Button::A, Action{"Aceptar", [this]{ SetPop(); }});
    SetAction(Button::B, Action{[this]{ SetPop(); }});
}

void PantallaListo::Draw(NVGcontext* vg, Theme* theme) {
    gfx::drawRect(vg, 0, 0, 1280, 720, violet::Background());
    violet::Logo(vg, 50, 22, 58);
    const auto tono = m_ok ? violet::Accent() : violet::Gold();
    const char* titulo = m_ok ? "LISTO" : "NO SE TERMINÓ";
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
    nvgSave(vg);
    nvgTextLineHeight(vg, 1.3f);
    gfx::drawTextBox(vg, 240, y, 28, 800, violet::Text(), m_frase.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
    nvgRestore(vg);
    y += 90;
    if (!m_detalle.empty()) {
        nvgSave(vg);
        nvgTextLineHeight(vg, 1.35f);
        nvgIntersectScissor(vg, 240, y, 800, 120);
        gfx::drawTextBox(vg, 240, y, 18, 800, violet::Lilac(), m_detalle.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgRestore(vg);
        y += 130;
    }
    if (!m_aviso.empty()) {
        auto fondo = tono; fondo.a = 0.10f;
        violet::Shape(vg, {290, y, 700, 70}, 8);
        nvgFillColor(vg, fondo); nvgFill(vg);
        nvgStrokeColor(vg, tono); nvgStrokeWidth(vg, 1); nvgStroke(vg);
        nvgSave(vg);
        nvgTextLineHeight(vg, 1.3f);
        gfx::drawTextBox(vg, 310, y + 14, 19, 660, tono, m_aviso.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgRestore(vg);
        y += 94;
    }
    const auto a = std::string(gfx::getButton(Button::A)) + "  Aceptar";
    nexusdialog::Button(vg, {490, std::max(y, 560.f), 300, 56}, a.c_str(), true);
    Widget::Draw(vg, theme);
}

} // namespace sphaira::ui
