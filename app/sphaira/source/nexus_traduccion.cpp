// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: los textos de Nexus están escritos en inglés directo en el
// código. En vez de tocar cada uno, se traducen donde nanovg mide y dibuja:
// así el ancho que calcula cada pantalla es el del texto que se ve.
//
// Tabla: romfs:/i18n/nexus_bacan_<idioma>.tsv, una línea por frase:
//   inglés<TAB>traducción
// "{}" en el inglés marca una parte variable (números, nombres); la misma
// cantidad de "{}" en la traducción la recibe en el mismo orden.
// "~" delante del inglés lo vuelve un fragmento: se reemplaza dentro de
// cualquier texto que no tenga traducción completa (listas armadas por partes,
// como «Celeste - Base game [id]»). Se aplican en el orden de la tabla.
#include "nexus_traduccion.hpp"
#include "i18n.hpp"
#include <nanovg.h>
#include <switch.h>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace sphaira::traduccion {
namespace {

struct Plantilla {
    std::vector<std::string> partes;   // el inglés cortado en cada "{}"
    std::vector<std::string> destino;  // la traducción cortada igual
};

std::unordered_map<std::string, std::string> g_exactas;
std::vector<Plantilla> g_plantillas;
std::vector<std::pair<std::string, std::string>> g_fragmentos;
std::unordered_map<std::string, std::string> g_cache;  // incluye los "sin traducción" como cadena vacía
constexpr size_t CACHE_MAX = 4096;

// Textos propios (TR). Se llena solo en Iniciar(), antes de que haya otros
// hilos; después solo se lee, así TR se puede llamar desde cualquier hilo.
std::vector<std::string> g_propio_textos;
std::unordered_map<std::string_view, const char*> g_propio;

// "\n" escrito en la tabla es un salto de línea de verdad
void Saltos(std::string& t) {
    size_t p = 0;
    while ((p = t.find("\\n", p)) != std::string::npos) t.replace(p, 2, "\n");
}

void CargarPropio(const std::string& idioma) {
    g_propio.clear();
    g_propio_textos.clear();
    if (idioma == "es") return;
    FILE* f = std::fopen(("romfs:/i18n/nexus_propio_" + idioma + ".tsv").c_str(), "r");
    if (!f) f = std::fopen("romfs:/i18n/nexus_propio_en.tsv", "r");
    if (!f) return;
    std::vector<std::pair<std::string, std::string>> pares;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), f)) {
        std::string linea(buf);
        while (!linea.empty() && (linea.back() == '\n' || linea.back() == '\r')) linea.pop_back();
        if (linea.empty() || linea[0] == '#') continue;
        const auto tab = linea.find('\t');
        if (tab == std::string::npos) continue;
        std::string es = linea.substr(0, tab), tr = linea.substr(tab + 1);
        Saltos(es);
        Saltos(tr);
        pares.emplace_back(std::move(es), std::move(tr));
    }
    std::fclose(f);
    // Primero todos los textos y después las vistas: así no se mueven al crecer.
    g_propio_textos.reserve(pares.size() * 2);
    for (auto& [es, tr] : pares) {
        g_propio_textos.push_back(std::move(es));
        g_propio_textos.push_back(std::move(tr));
    }
    for (size_t i = 0; i + 1 < g_propio_textos.size(); i += 2)
        g_propio.emplace(std::string_view(g_propio_textos[i]), g_propio_textos[i + 1].c_str());
}

std::vector<std::string> Cortar(const std::string& s) {
    std::vector<std::string> out;
    size_t ini = 0, p;
    while ((p = s.find("{}", ini)) != std::string::npos) {
        out.push_back(s.substr(ini, p - ini));
        ini = p + 2;
    }
    out.push_back(s.substr(ini));
    return out;
}

bool Aplicar(const Plantilla& t, const std::string& s, std::string& out) {
    const auto& p = t.partes;
    if (s.compare(0, p[0].size(), p[0]) != 0) return false;
    size_t pos = p[0].size();
    std::vector<std::string> huecos;
    for (size_t i = 1; i < p.size(); ++i) {
        size_t fin;
        if (i + 1 == p.size()) {
            // la última parte tiene que cerrar la frase
            if (s.size() < pos + p[i].size() || s.compare(s.size() - p[i].size(), p[i].size(), p[i]) != 0) return false;
            fin = s.size() - p[i].size();
        } else {
            if (p[i].empty()) return false;  // dos "{}" seguidos: ambiguo
            fin = s.find(p[i], pos);
            if (fin == std::string::npos) return false;
        }
        if (fin == pos) return false;  // un hueco vacío no es esta frase
        huecos.push_back(s.substr(pos, fin - pos));
        pos = fin + p[i].size();
    }
    out = t.destino[0];
    for (size_t i = 1; i < t.destino.size(); ++i) {
        out += i - 1 < huecos.size() ? huecos[i - 1] : "";
        out += t.destino[i];
    }
    return true;
}

const char* Traducir(const char* string, const char* end, const char** out_end) {
    if (!string) return nullptr;
    const std::string s = end ? std::string(string, end) : std::string(string);
    if (s.size() < 2) return nullptr;
    auto it = g_cache.find(s);
    if (it == g_cache.end()) {
        if (g_cache.size() >= CACHE_MAX) g_cache.clear();
        const auto buscar = [](const std::string& k, std::string& tr) {
            if (auto e = g_exactas.find(k); e != g_exactas.end()) { tr = e->second; return; }
            for (const auto& t : g_plantillas) {
                if (Aplicar(t, k, tr)) return;
                tr.clear();
            }
        };
        std::string tr;
        buscar(s, tr);
        // Botones con el glifo delante («Ⓐ  Cancel»): se traduce lo que sigue al glifo.
        // Mensajes armados por partes: se traduce línea por línea y, dentro de
        // cada línea, oración por oración. Lo que no está en la tabla queda igual.
        if (tr.empty() && (s.find('\n') != std::string::npos || s.find(". ") != std::string::npos)) {
            std::string res; bool alguno = false; size_t ini = 0;
            while (ini <= s.size()) {
                size_t fin = s.find('\n', ini); if (fin == std::string::npos) fin = s.size();
                const std::string linea = s.substr(ini, fin - ini);
                std::string tl; if (!linea.empty()) buscar(linea, tl);
                if (!tl.empty()) { res += tl; alguno = true; }
                else {
                    // oraciones: corta después de ". ", "! " o "? " si sigue mayúscula o número
                    size_t a = 0; std::string acum;
                    for (size_t i = 0; i < linea.size(); ++i) {
                        const bool corte = (linea[i] == '.' || linea[i] == '!' || linea[i] == '?') && i + 2 < linea.size() && linea[i + 1] == ' ' &&
                            ((linea[i + 2] >= 'A' && linea[i + 2] <= 'Z') || (linea[i + 2] >= '0' && linea[i + 2] <= '9') || linea[i + 2] == '(');
                        if (corte || i + 1 == linea.size()) {
                            const std::string o = linea.substr(a, i + 1 - a);
                            std::string to; buscar(o, to);
                            if (!to.empty()) { acum += to; alguno = true; } else acum += o;
                            if (corte) { acum += ' '; a = i + 2; ++i; }
                        }
                    }
                    res += acum;
                }
                if (fin == s.size()) break;
                res += '\n'; ini = fin + 1;
            }
            if (alguno) tr = res;
        }
        if (tr.empty() && (unsigned char)s[0] >= 0x80) {
            size_t i = 0;
            while (i < s.size() && (unsigned char)s[i] >= 0x80) ++i;
            while (i < s.size() && s[i] == ' ') ++i;
            if (i > 0 && i < s.size()) {
                std::string resto;
                buscar(s.substr(i), resto);
                if (!resto.empty()) tr = s.substr(0, i) + resto;
            }
        }
        if (!g_fragmentos.empty()) {
            std::string r = tr.empty() ? s : tr;
            bool cambio = false;
            for (const auto& [en, es] : g_fragmentos) {
                size_t p = 0;
                while ((p = r.find(en, p)) != std::string::npos) { r.replace(p, en.size(), es); p += es.size(); cambio = true; }
            }
            if (cambio) tr = std::move(r);
        }
        it = g_cache.emplace(s, std::move(tr)).first;
    }
    if (it->second.empty()) return nullptr;
    *out_end = it->second.data() + it->second.size();
    return it->second.data();
}

} // namespace

void Iniciar() {
    g_exactas.clear();
    g_plantillas.clear();
    g_fragmentos.clear();
    g_cache.clear();
    nvgTranslateHook = nullptr;

    // Las tablas son por idioma base: «es-419» y «es» usan la misma; «en-US», la de «en».
    std::string idioma = i18n::GetLanguageCode();
    if (const auto guion = idioma.find('-'); guion != std::string::npos && idioma.compare(0, 2, "zh") != 0) idioma.resize(guion);
    const std::string ruta = "romfs:/i18n/nexus_bacan_" + idioma + ".tsv";
    // El romfs de la app se monta solo mientras se lee (igual que los temas).
    const bool montado = R_SUCCEEDED(romfsInit());
    CargarPropio(idioma);
    FILE* f = std::fopen(ruta.c_str(), "r");
    if (!f) {
        if (montado) romfsExit();
        return;
    }
    char buf[2048];
    while (std::fgets(buf, sizeof(buf), f)) {
        std::string linea(buf);
        while (!linea.empty() && (linea.back() == '\n' || linea.back() == '\r')) linea.pop_back();
        if (linea.empty() || linea[0] == '#') continue;
        const auto tab = linea.find('\t');
        if (tab == std::string::npos) continue;
        std::string en = linea.substr(0, tab), es = linea.substr(tab + 1);
        // "\n" escrito en la tabla es un salto de línea de verdad
        for (auto* t : {&en, &es}) {
            size_t p = 0;
            while ((p = t->find("\\n", p)) != std::string::npos) t->replace(p, 2, "\n");
        }
        if (en.size() > 1 && en[0] == '~') g_fragmentos.emplace_back(en.substr(1), es);
        else if (en.find("{}") != std::string::npos) g_plantillas.push_back({Cortar(en), Cortar(es)});
        else g_exactas.emplace(std::move(en), std::move(es));
    }
    std::fclose(f);
    if (montado) romfsExit();
    if (!g_exactas.empty() || !g_plantillas.empty() || !g_fragmentos.empty()) nvgTranslateHook = Traducir;
}

bool Tiene(std::string_view en) {
    if (g_exactas.empty() && g_plantillas.empty()) return false;
    const std::string k(en);
    if (g_exactas.count(k)) return true;
    std::string tr;
    for (const auto& t : g_plantillas) if (Aplicar(t, k, tr)) return true;
    return false;
}

} // namespace sphaira::traduccion

const char* TR(const char* es) {
    using namespace sphaira::traduccion;
    if (!es || g_propio.empty()) return es;
    const auto it = g_propio.find(std::string_view(es));
    return it == g_propio.end() ? es : it->second;
}
