// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: confirmar un movimiento en una sola pantalla (maqueta 3):
// qué se mueve, cuánto espacio queda en cada lado y dos botones fijos
// (A hace la acción, B cancela). Sin cursor: no se puede confirmar por error
// con el botón equivocado.
#pragma once
#include "ui/widget.hpp"
#include <functional>
#include <string>

namespace sphaira::ui {

class ConfirmarMover final : public Widget {
public:
    struct Lado {
        std::string nombre;     // «Tarjeta SD», «USB», «Consola»
        bool conocido{};        // si se sabe el espacio libre
        double antes{}, despues{};  // GB libres
    };
    ConfirmarMover(std::string titulo, std::string subtitulo, Lado origen, Lado destino,
                   std::string aviso, std::string accion, bool cabe, std::function<void()> confirmar);
    auto Draw(NVGcontext* vg, Theme* theme) -> void override;

private:
    std::string m_titulo, m_subtitulo, m_aviso, m_accion;
    Lado m_origen, m_destino;
    bool m_cabe;
    std::function<void()> m_confirmar;
};

// Pantalla final (maqueta 6): una sola acción siguiente.
class PantallaListo final : public Widget {
public:
    // ok=false muestra «NO SE TERMINÓ» en dorado con el detalle.
    PantallaListo(bool ok, std::string frase, std::string detalle, std::string aviso);
    auto Draw(NVGcontext* vg, Theme* theme) -> void override;
private:
    bool m_ok;
    std::string m_frase, m_detalle, m_aviso;
};

} // namespace sphaira::ui
