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

} // namespace sphaira::ui
