// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: pantalla de temas. Al moverse entre tarjetas la app entera
// cambia de color en vivo; A deja el tema, B vuelve al que estaba.
#pragma once
#include "ui/widget.hpp"
#include <string>
#include <vector>

namespace sphaira::ui {

class TemasPicker final : public Widget {
public:
    TemasPicker();
    auto Update(Controller* controller, TouchInfo* touch) -> void override;
    auto Draw(NVGcontext* vg, Theme* theme) -> void override;

private:
    struct Muestra {
        s64 indice{};          // índice en App::GetThemeMetaList()
        std::string nombre;    // sin el prefijo «Nexus Bacán - »
        NVGcolor fondo, panel, linea, acento, fuerte, elegido, texto, info;
    };
    void Mover(int delta);
    std::vector<Muestra> m_muestras;
    size_t m_sel{};
    s64 m_original{};
};

// Color de la marca USB de los íconos del HOME, aparte del tema.
class ColorInsigniaPicker final : public Widget {
public:
    explicit ColorInsigniaPicker(bool icono_app = false);
    auto Update(Controller* controller, TouchInfo* touch) -> void override;
    auto Draw(NVGcontext* vg, Theme* theme) -> void override;

private:
    void Mover(int delta);
    bool m_app{};
    size_t m_sel{};
    int m_original{};
};

} // namespace sphaira::ui
