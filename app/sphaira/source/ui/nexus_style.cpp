// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: piezas del estilo OQB que necesitan a App (ver nexus_violet.hpp).
#include "app.hpp"
#include "ui/nexus_violet.hpp"

namespace sphaira::ui::violet {

NVGcolor Tema(ThemeEntryID id) {
    return App::GetThemeColour(id);
}

void Title(NVGcontext* vg, float x, float y, float size, const NVGcolor& c, const char* text, int align) {
    nvgSave(vg);
    if (App::GetTitleFont() >= 0) {
        nvgFontFaceId(vg, App::GetTitleFont());
    }
    gfx::drawText(vg, x, y, size, c, text, align);
    nvgRestore(vg);
}

namespace {
// Mayúsculas en UTF-8 para el español (las tildes y la ñ salen de la fuente normal).
std::string Mayusculas(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = s[i];
        if (c >= 'a' && c <= 'z') out += char(c - 32);
        else if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = s[i + 1];
            if (d >= 0xA0 && d <= 0xBE && d != 0xB7) d -= 0x20;  // á é í ó ú ñ ü …
            out += char(c); out += char(d); ++i;
        } else out += char(c);
    }
    return out;
}
}

void TitleText(NVGcontext* vg, float x, float y, float size, int align, const NVGcolor& c, const std::string& text) {
    std::string t = text;
    if (nvgTranslateHook) {
        const char* fin = nullptr;
        if (const char* tr = nvgTranslateHook(text.c_str(), nullptr, &fin)) t.assign(tr, fin);
    }
    Title(vg, x, y, size, c, Mayusculas(t).c_str(), align);
}

float TitleWidth(NVGcontext* vg, float size, const char* text) {
    nvgSave(vg);
    if (App::GetTitleFont() >= 0) {
        nvgFontFaceId(vg, App::GetTitleFont());
    }
    nvgFontSize(vg, size);
    float b[4]{};
    const float w = nvgTextBounds(vg, 0, 0, text, nullptr, b);
    nvgRestore(vg);
    return w;
}

void Pill(NVGcontext* vg, float right, float cy, const char* text, const NVGcolor& c) {
    nvgSave(vg);
    nvgFontSize(vg, 15);
    float b[4]{};
    nvgTextBounds(vg, 0, 0, text, nullptr, b);
    const float w = (b[2] - b[0]) + 20, h = 24, x = right - w, y = cy - h / 2;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, 6);
    nvgFillColor(vg, nvgRGBA(c.r * 255, c.g * 255, c.b * 255, 28));
    nvgFill(vg);
    nvgStrokeColor(vg, nvgRGBA(c.r * 255, c.g * 255, c.b * 255, 110));
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
    gfx::drawText(vg, x + w / 2, cy, 15, c, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
}

} // namespace sphaira::ui::violet
