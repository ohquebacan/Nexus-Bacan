// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: piezas del estilo OQB que necesitan a App (ver nexus_violet.hpp).
#include "app.hpp"
#include <switch.h>
#include "ui/nexus_violet.hpp"

namespace sphaira::ui::violet {

bool FondoClaro() { const auto b = Tema(ThemeEntryID_BACKGROUND); return 0.299f * b.r + 0.587f * b.g + 0.114f * b.b > 0.6f; }
NVGcolor Tema(ThemeEntryID id) {
    return App::GetThemeColour(id);
}

namespace {
// Upheaval se carga la primera vez que hace falta: al iniciar la app el romfs
// todavía no está montado y nvgCreateFont fallaba en silencio.
int Fuente(NVGcontext* vg) {
    static int fuente = -2;
    if (fuente == -2) {
        fuente = nvgFindFont(vg, "Upheaval");
        if (fuente < 0) {
            // El romfs se monta solo mientras se lee (igual que los temas):
            // nanovg copia la fuente a memoria al crearla.
            const bool montado = R_SUCCEEDED(romfsInit());
            fuente = nvgCreateFont(vg, "Upheaval", "romfs:/fonts/upheavtt.ttf");
            if (montado) romfsExit();
        }
        if (fuente >= 0) {
            // Upheaval no trae tildes ni ñ: esas salen de la fuente del sistema.
            const int estandar = nvgFindFont(vg, "Standard");
            if (estandar >= 0) nvgAddFallbackFontId(vg, fuente, estandar);
            const int extendida = nvgFindFont(vg, "Extended");
            if (extendida >= 0) nvgAddFallbackFontId(vg, fuente, extendida);
        }
    }
    return fuente;
}
// Instrument Sans SemiBold (la de OQB) para títulos de tarjeta y cifras chicas.
int FuenteNegrita(NVGcontext* vg) {
    static int fuente = -2;
    if (fuente == -2) {
        fuente = nvgFindFont(vg, "Negrita");
        if (fuente < 0) {
            const bool montado = R_SUCCEEDED(romfsInit());
            fuente = nvgCreateFont(vg, "Negrita", "romfs:/fonts/InstrumentSans-SemiBold.ttf");
            if (montado) romfsExit();
        }
        if (fuente >= 0) {
            const int estandar = nvgFindFont(vg, "Standard");
            if (estandar >= 0) nvgAddFallbackFontId(vg, fuente, estandar);
            const int extendida = nvgFindFont(vg, "Extended");
            if (extendida >= 0) nvgAddFallbackFontId(vg, fuente, extendida);
        }
    }
    return fuente;
}
}

namespace {
// Imágenes del logo, blancas con transparencia: se tiñen con el color del tema.
struct Imagenes { int nexus{-2}, oqb{-2}, wn{}, hn{}, wo{}, ho{}; };
Imagenes& LogoImgs(NVGcontext* vg) {
    static Imagenes img;
    if (img.nexus == -2) {
        const bool montado = R_SUCCEEDED(romfsInit());
        img.nexus = nvgCreateImage(vg, "romfs:/logo-nexus.png", 0);
        img.oqb = nvgCreateImage(vg, "romfs:/logo-oqb.png", 0);
        if (montado) romfsExit();
        if (img.nexus > 0) nvgImageSize(vg, img.nexus, &img.wn, &img.hn);
        if (img.oqb > 0) nvgImageSize(vg, img.oqb, &img.wo, &img.ho);
    }
    return img;
}
void Tenida(NVGcontext* vg, int imagen, float x, float y, float w, float h, NVGcolor c) {
    auto paint = nvgImagePattern(vg, x, y, w, h, 0, imagen, 1.0f);
    paint.innerColor = c; paint.outerColor = c;
    nvgBeginPath(vg); nvgRect(vg, x, y, w, h); nvgFillPaint(vg, paint); nvgFill(vg);
}
}

float Logo(NVGcontext* vg, float x, float y, float height) {
    auto& img = LogoImgs(vg);
    if (img.nexus <= 0 || img.oqb <= 0 || !img.hn || !img.ho) {
        Title(vg, x, y, height * 0.66f, Text(), "NEXUS");
        const float w = TitleWidth(vg, height * 0.66f, "NEXUS ");
        Title(vg, x + w, y, height * 0.66f, Accent(), "BACÁN");
        return w + TitleWidth(vg, height * 0.66f, "BACÁN");
    }
    // Proporciones del diseño: marca 77 px, hueco 19, texto 44 (total 140).
    const float k = height / 140.0f;
    const float wn = img.wn * k, hn = img.hn * k, wo = img.wo * k, ho = img.ho * k;
    nvgSave(vg);
    Tenida(vg, img.nexus, x, y, wn, hn, Text());
    Tenida(vg, img.oqb, x, y + height - ho, wo, ho, Accent());
    nvgRestore(vg);
    return wn > wo ? wn : wo;
}

void Negrita(NVGcontext* vg) {
    if (FuenteNegrita(vg) >= 0) nvgFontFaceId(vg, FuenteNegrita(vg));
}

void Title(NVGcontext* vg, float x, float y, float size, const NVGcolor& c, const char* text, int align) {
    nvgSave(vg);
    if (Fuente(vg) >= 0) {
        nvgFontFaceId(vg, Fuente(vg));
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
    if (Fuente(vg) >= 0) {
        nvgFontFaceId(vg, Fuente(vg));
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
    nvgRoundedRect(vg, x, y, w, h, h / 2);
    nvgFillColor(vg, nvgRGBA(c.r * 255, c.g * 255, c.b * 255, 38));
    nvgFill(vg);
    gfx::drawText(vg, x + w / 2, cy, 15, c, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
}

} // namespace sphaira::ui::violet
