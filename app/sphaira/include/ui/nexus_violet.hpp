// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: estilo plano de OQB. Reemplaza el violeta neón de Nexus.
// Los colores salen del tema activo (romfs:/themes/bacan_*.ini), así que
// cambiar de tema cambia toda la app sin tocar las pantallas. El nombre del
// espacio (violet) se conserva para no cambiar cada llamada de Nexus.
#pragma once
#include "ui/nvg_util.hpp"
#include "ui/types.hpp"
#include <string>

namespace sphaira::ui::violet {

// Color del tema activo (lo da App; ver App::GetThemeColour).
NVGcolor Tema(ThemeEntryID id);

// Acento claro (texto destacado, selección) y fuerte (barras, botones).
inline NVGcolor Accent() { return Tema(ThemeEntryID_HIGHLIGHT_1); }
inline NVGcolor AccentStrong() { return Tema(ThemeEntryID_PROGRESSBAR); }
// Texto secundario. Antes era lila; ahora el gris tenue del tema.
inline NVGcolor Lilac() { return Tema(ThemeEntryID_TEXT_INFO); }
inline NVGcolor Text() { return Tema(ThemeEntryID_TEXT); }
inline NVGcolor Background() { return Tema(ThemeEntryID_BACKGROUND); }
inline NVGcolor Panel() { return Tema(ThemeEntryID_GRID); }
inline NVGcolor PanelSelected() { return Tema(ThemeEntryID_SELECTED_BACKGROUND); }
inline NVGcolor Line() { return Tema(ThemeEntryID_LINE_SEPARATOR); }
// Estados: no cambian con el tema, significan lo mismo en todos (como en OQB Updater).
inline NVGcolor Gold() { return nvgRGB(230, 185, 92); }      // SD y avisos
inline NVGcolor Green() { return nvgRGB(157, 234, 154); }    // listo / al día
inline NVGcolor Red() { return nvgRGB(240, 149, 149); }      // falla
inline NVGcolor Track() { return Tema(ThemeEntryID_PROGRESSBAR_BACKGROUND); }
// Nombres del Nexus oficial (0.2.7x) para las mismas superficies del tema.
inline NVGcolor Surface() { return Panel(); }
inline NVGcolor Selected() { return PanelSelected(); }

inline constexpr float Radius = 10.0f;

inline void Shape(NVGcontext* vg, const Vec4& r, float radius = Radius) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, r.x, r.y, r.w, r.h, radius);
}

// Tarjeta plana: panel con borde fino; la elegida lleva el acento.
inline void Card(NVGcontext* vg, const Vec4& r, bool selected, bool compact = false) {
    nvgSave(vg);
    Shape(vg, r, compact ? 8.0f : Radius);
    nvgFillColor(vg, selected ? PanelSelected() : Panel());
    nvgFill(vg);
    nvgStrokeColor(vg, selected ? Accent() : Line());
    nvgStrokeWidth(vg, selected ? 2.0f : 1.0f);
    nvgStroke(vg);
    nvgRestore(vg);
}

// Títulos en Upheaval (la fuente de OQB). Si no cargó, sale con la del sistema.
void Title(NVGcontext* vg, float x, float y, float size, const NVGcolor& c, const char* text, int align = NVG_ALIGN_LEFT | NVG_ALIGN_TOP);

// Igual que Title pero con la firma de Text() de Nexus, traducido y en mayúsculas.
void TitleText(NVGcontext* vg, float x, float y, float size, int align, const NVGcolor& c, const std::string& text);

// Ancho de un título en Upheaval, para poner otro texto a continuación.
float TitleWidth(NVGcontext* vg, float size, const char* text);

// Logo de Nexus Bacán (la U es un USB): «NEXUS» en el color del texto y
// «OH! QUÉ BACÁN» en el acento del tema. Devuelve el ancho dibujado.
float Logo(NVGcontext* vg, float x, float y, float height);

// Píldora de ubicación (SD en dorado, USB en verde, el resto en gris).
void Pill(NVGcontext* vg, float right, float cy, const char* text, const NVGcolor& c);

} // namespace sphaira::ui::violet
