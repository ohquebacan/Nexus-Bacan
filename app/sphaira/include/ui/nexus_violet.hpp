// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: estilo plano de OQB. Reemplaza el violeta neón de Nexus.
// Los colores salen del tema activo (romfs:/themes/bacan_*.ini), así que
// cambiar de tema cambia toda la app sin tocar las pantallas. El nombre del
// espacio (violet) se conserva para no cambiar cada llamada de Nexus.
#pragma once
#include "ui/nvg_util.hpp"
#include "ui/types.hpp"
#include <string>
#include <algorithm>

namespace sphaira::ui::violet {

// Color del tema activo (lo da App; ver App::GetThemeColour).
NVGcolor Tema(ThemeEntryID id);

// Acento claro (texto destacado, selección) y fuerte (barras, botones).
inline NVGcolor Accent() { return Tema(ThemeEntryID_HIGHLIGHT_1); }
inline NVGcolor AccentStrong() { return Tema(ThemeEntryID_PROGRESSBAR); }
// Color de la marca USB y del ícono de la app con «Del tema» (highlight_2; en casi
// todos los temas es el acento, en Miami el rosa).
inline NVGcolor Marca() { const auto c = Tema(ThemeEntryID_HIGHLIGHT_2); return c.a > 0 ? c : Accent(); }
// Texto secundario. Antes era lila; ahora el gris tenue del tema.
inline NVGcolor Lilac() { return Tema(ThemeEntryID_TEXT_INFO); }
inline NVGcolor Text() { return Tema(ThemeEntryID_TEXT); }
inline NVGcolor Background() { return Tema(ThemeEntryID_BACKGROUND); }
inline NVGcolor Panel() { return Tema(ThemeEntryID_GRID); }
inline NVGcolor PanelSelected() { return Tema(ThemeEntryID_SELECTED_BACKGROUND); }
inline NVGcolor Line() { return Tema(ThemeEntryID_LINE_SEPARATOR); }
// Estados: no cambian con el tema, significan lo mismo en todos (como en OQB Updater).
// En los temas claros (Claro) los tonos pastel no se leen sobre blanco: van más oscuros.
bool FondoClaro();
inline NVGcolor Gold() { return FondoClaro() ? nvgRGB(156, 100, 0) : nvgRGB(230, 185, 92); }      // SD y avisos
inline NVGcolor Green() { return FondoClaro() ? nvgRGB(22, 120, 40) : nvgRGB(157, 234, 154); }    // listo / al día
inline NVGcolor Red() { return FondoClaro() ? nvgRGB(190, 20, 40) : nvgRGB(240, 149, 149); }      // falla
inline NVGcolor Track() { return Tema(ThemeEntryID_PROGRESSBAR_BACKGROUND); }
// Círculo de los íconos y el ícono encima (si el tema no los trae, el panel elegido y el acento).
inline NVGcolor Circle() { const auto c = Tema(ThemeEntryID_CIRCLE); return c.a > 0 ? c : PanelSelected(); }
inline NVGcolor CircleOn() { const auto c = Tema(ThemeEntryID_CIRCLE_ON); return c.a > 0 ? c : Accent(); }
// Texto sobre el acento: el fondo o el texto del tema, el que más contraste.
inline float Luz(const NVGcolor& c) {
    const auto l = [](float v) { return v <= 0.03928f ? v / 12.92f : __builtin_powf((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * l(c.r) + 0.7152f * l(c.g) + 0.0722f * l(c.b);
}
inline NVGcolor OnAccent() {
    const auto a = Accent(), f = Background(), t = Text();
    const float la = Luz(a), lf = Luz(f), lt = Luz(t);
    const auto ct = [&](float l) { return (std::max(la, l) + 0.05f) / (std::min(la, l) + 0.05f); };
    return ct(lf) >= ct(lt) ? f : t;
}
// Nombres del Nexus oficial (0.2.7x) para las mismas superficies del tema.
inline NVGcolor Surface() { return Panel(); }
inline NVGcolor Selected() { return PanelSelected(); }

inline constexpr float Radius = 14.0f;

inline void Shape(NVGcontext* vg, const Vec4& r, float radius = Radius) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, r.x, r.y, r.w, r.h, radius);
}

// Tarjeta plana sin borde; la elegida, un tono más clara, con el filo del acento y sombra.
inline void Card(NVGcontext* vg, const Vec4& r, bool selected, bool compact = false, float radio = 0) {
    const float rad = radio > 0 ? radio : compact ? 10.0f : Radius;
    nvgSave(vg);
    if (selected) {
        const auto sombra = nvgBoxGradient(vg, r.x, r.y + 8, r.w, r.h, rad, 24, nvgRGBA(0, 0, 0, 90), nvgRGBA(0, 0, 0, 0));
        nvgBeginPath(vg); nvgRect(vg, r.x - 30, r.y - 20, r.w + 60, r.h + 60);
        nvgRoundedRect(vg, r.x, r.y, r.w, r.h, rad); nvgPathWinding(vg, NVG_HOLE);
        nvgFillPaint(vg, sombra); nvgFill(vg);
    }
    Shape(vg, r, rad);
    nvgFillColor(vg, selected ? PanelSelected() : Panel());
    nvgFill(vg);
    if (selected) {
        Shape(vg, {r.x - 1, r.y - 1, r.w + 2, r.h + 2}, rad + 1);
        nvgStrokeColor(vg, Accent()); nvgStrokeWidth(vg, 2.0f); nvgStroke(vg);
    }
    nvgRestore(vg);
}

// Títulos en Upheaval (la fuente de OQB). Si no cargó, sale con la del sistema.
void Title(NVGcontext* vg, float x, float y, float size, const NVGcolor& c, const char* text, int align = NVG_ALIGN_LEFT | NVG_ALIGN_TOP);

// Igual que Title pero con la firma de Text() de Nexus, traducido y en mayúsculas.
void TitleText(NVGcontext* vg, float x, float y, float size, int align, const NVGcolor& c, const std::string& text);

// Pone la negrita de OQB (Instrument Sans SemiBold) como fuente actual; va entre nvgSave/nvgRestore.
void Negrita(NVGcontext* vg);

// Ancho de un título en Upheaval, para poner otro texto a continuación.
float TitleWidth(NVGcontext* vg, float size, const char* text);

// Logo de Nexus Bacán (la U es un USB): «NEXUS» en el color del texto y
// «OH! QUÉ BACÁN» en el acento del tema. Devuelve el ancho dibujado.
float Logo(NVGcontext* vg, float x, float y, float height);

// Píldora de ubicación (SD en dorado, USB en verde, el resto en gris).
void Pill(NVGcontext* vg, float right, float cy, const char* text, const NVGcolor& c);

} // namespace sphaira::ui::violet
