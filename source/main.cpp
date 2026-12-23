// SPDX-License-Identifier: GPL-2.0-or-later
// Nexus Bacán — overlay para Ultrahand/Tesla: estado del USB, espacio y
// expulsar con seguridad. Habla con el servicio ams:usb de Nexus Bacán y usa
// el mismo pedido de expulsión que el panel original (archivo en la SD).
#define TESLA_INIT_IMPL
#include <tesla.hpp>
#include <usb_eject_protocol.hpp>
#include <cstdio>
#include <string>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <cmath>
#include <algorithm>

namespace {

struct Status { u8 mounted, ready, state, reserved; u32 result; u64 generation;
    bool Disponible() const { return mounted && ready && state == 4 && !result && generation; } };
struct Space { u64 free, total; };
static_assert(sizeof(Status) == 16 && sizeof(Space) == 16);

constexpr const char *ComandoExpulsar = "sdmc:/atmosphere/logs/usb_eject_command.bin";
constexpr const char *EstadoExpulsar  = "sdmc:/atmosphere/logs/usb_eject_status.txt";
// Por qué Atmosphère rechazó la última expulsión (detalle de NX2, ver MotivoEnUso).
constexpr const char *MotivoExpulsar  = "sdmc:/atmosphere/logs/usb_eject_last_blocked.txt";

constexpr const char *EstadoUsb = "sdmc:/atmosphere/logs/usb_storage_status.txt";

// Nexus escribe el estado del USB en la SD cada pocos segundos. Leerlo no
// necesita hablar con ningún servicio (en un overlay eso falla o puede esperar).
// 0 = no hay archivo (USB apagado en la configuración), 1 = leído.
std::string Recortar(const char *s) {
    std::string t = s;
    const auto a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = t.find_last_not_of(" \t\r\n");
    return t.substr(a, b - a + 1);
}

std::string g_disco;  // «vendor product» del último USB visto
bool g_retenido;      // «Dejar expulsado» activo (Nexus Bacán 1.8.0 en adelante)

int Consultar(Status &st, Space &sp, std::string &estado, std::string &formato) {
    st = {}; sp = {}; estado.clear(); formato.clear(); g_retenido = false;
    std::string vendor, product;
    FILE *f = std::fopen(EstadoUsb, "rb");
    if (!f) return 0;
    char linea[256];
    bool enabled = false;
    while (std::fgets(linea, sizeof(linea), f)) {
        char *igual = std::strchr(linea, '=');
        if (!igual) continue;
        *igual = 0; char *v = igual + 1;
        v[std::strcspn(v, "\r\n")] = 0;
        const std::string k = linea;
        const unsigned long long n = std::strtoull(v, nullptr, 0);
        if (k == "enabled") enabled = n != 0;
        else if (k == "mounted") st.mounted = n != 0;
        else if (k == "ready") st.ready = n != 0;
        else if (k == "media_generation") st.generation = n;
        else if (k == "last_result") st.result = u32(n);
        else if (k == "free_space") sp.free = n;
        else if (k == "total_space") sp.total = n;
        else if (k == "state") estado = v;
        else if (k == "filesystem") formato = v;
        else if (k == "eject_held") g_retenido = n != 0;
        else if (k == "vendor") vendor = Recortar(v);
        else if (k == "product") product = Recortar(v);
    }
    std::fclose(f);
    if (st.mounted && st.ready) st.state = 4;
    if (!vendor.empty() || !product.empty()) g_disco = Recortar((vendor + " " + product).c_str());
    return enabled ? 1 : 0;
}

// Nexus está activo si system_settings.ini trae las dos líneas del USB en
// [atmosphere] (la misma regla que usa OQB Updater). Al instalar o actualizar un
// pack se pone el Atmosphère del pack sin esas líneas, pero el archivo de estado
// del USB se queda en la SD con lo último que escribió Nexus: sin esta revisión el
// overlay mostraba ese estado viejo como si siguiera andando.
constexpr const char *IniAtmosphere = "sdmc:/atmosphere/config/system_settings.ini";


bool NexusActivo() {
    FILE *f = std::fopen(IniAtmosphere, "rb");
    if (!f) return false;
    char linea[256];
    std::string seccion;
    bool contenido = false, ruta = false;
    while (std::fgets(linea, sizeof(linea), f)) {
        const std::string t = Recortar(linea);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t[0] == '[') { seccion = t; continue; }
        if (seccion != "[atmosphere]") continue;
        const auto igual = t.find('=');
        if (igual == std::string::npos) continue;
        const std::string clave = Recortar(t.substr(0, igual).c_str()), valor = Recortar(t.substr(igual + 1).c_str());
        const bool on = valor == "u8!0x1";
        if (clave == "enable_usb_content") contenido = on;
        else if (clave == "enable_usb_content_route") ruta = on;
    }
    std::fclose(f);
    return contenido && ruta;
}

constexpr const char *NotaDesactivado = "Nexus Bacán está desactivado (probablemente\nal instalar o actualizar un pack). Reactívalo\nen OQB Updater › Nexus Bacán.";

void Cerrar() {}

u64 AhoraMs() { return armTicksToNs(armGetSystemTick()) / 1000000ULL; }

bool LeerEstadoExpulsion(nexus_eject::Snapshot &s) {
    FILE *f = std::fopen(EstadoExpulsar, "rb");
    if (!f) return false;
    char buf[512]; const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f); std::fclose(f);
    return nexus_eject::Parse(buf, n, s);
}

bool PedirExpulsion(u32 accion, u64 generation, u64 &nonce) {
    nexus_eject::Snapshot s{};
    if (!LeerEstadoExpulsion(s)) return false;
    nexus_eject::Request r{};
    r.magic = nexus_eject::Magic; r.boot = s.boot; r.sample_ms = AhoraMs();
    r.generation = generation ? generation : s.generation;
    nonce = (armGetSystemTick() << 1) | 1; r.nonce = nonce; r.action = accion;
    FILE *f = std::fopen(ComandoExpulsar, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(&r, 1, sizeof(r), f) == sizeof(r);
    std::fclose(f);
    return ok;
}

// El motivo real del «en uso», en tres renglones como máximo (cabe en la nota).
// Atmosphère (base NX2) deja el detalle del último rechazo en
// usb_eject_last_blocked.txt: «request=<nonce>», «check=<motivo> … title=<id>» y
// una línea «handle[N] … path=<ruta>» por cada archivo abierto en el USB.
// Solo se usa si el request coincide con el pedido de este overlay.
std::string MotivoEnUso(u64 nonce) {
    std::string txt;
    if (FILE *f = std::fopen(MotivoExpulsar, "rb")) {
        char buf[4096]; const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f); std::fclose(f);
        txt.assign(buf, n);
    }
    // Valor de «clave=» (al inicio, tras un espacio o tras un salto de línea).
    auto valor = [](const std::string &de, const char *clave) -> std::string {
        const std::string k = std::string(clave) + "=";
        for (size_t p = de.find(k); p != std::string::npos; p = de.find(k, p + 1)) {
            if (p && de[p - 1] != ' ' && de[p - 1] != '\n') continue;
            const size_t ini = p + k.size(), fin = de.find_first_of(" \n", ini);
            return de.substr(ini, fin == std::string::npos ? std::string::npos : fin - ini);
        }
        return {};
    };
    const char *Generico = "Probablemente hay algo abierto que usa\nel USB. Cierra el juego o el Álbum\ny vuelve a intentar.";
    if (txt.empty()) return Generico;
    char esperado[32]; std::snprintf(esperado, sizeof(esperado), "%llu", static_cast<unsigned long long>(nonce));
    if (!nonce || valor(txt, "request") != esperado) return Generico;
    const std::string check = valor(txt, "check");
    const unsigned long long titulo = std::strtoull(valor(txt, "title").c_str(), nullptr, 16);
    // El primer archivo abierto: solo el nombre (la ruta completa no cabe).
    std::string archivo;
    if (const size_t h = txt.find("\nhandle["); h != std::string::npos) {
        const size_t fin = txt.find('\n', h + 1);
        // La ruta va al final de la línea y puede tener espacios.
        const std::string linea = txt.substr(h + 1, fin == std::string::npos ? std::string::npos : fin - h - 1);
        if (const size_t p = linea.find(" path="); p != std::string::npos) archivo = linea.substr(p + 6);
        if (archivo == "-") archivo.clear();
        if (const auto barra = archivo.rfind('/'); barra != std::string::npos && barra + 1 < archivo.size()) archivo = archivo.substr(barra + 1);
        if (archivo.size() > 34) archivo = archivo.substr(0, 31) + "...";
    }
    char t[200];
    if (check == "application_still_open") return "Hay un juego abierto. Ciérralo\n(HOME › X) y vuelve a intentar.";
    // Rechazado sin motivo propio: Atmosphère esperó 15 s a que se cerrara el
    // juego o la app abierta y seguía abierta (deja «check=accepted»).
    if (check == "accepted") return "Hay un juego o una app abierta.\nCiérrala (HOME › X) y vuelve a intentar.";
    if (check.rfind("album_", 0) == 0) return "El Álbum está abierto. Ciérralo\ny vuelve a intentar.";
    if (check == "loader_binding_process_alive") {
        if ((titulo >> 56) == 0x01) {
            std::snprintf(t, sizeof(t), "Un juego abierto desde el USB sigue en uso\n(%016llX). Ciérralo; si ya lo cerraste,\nreinicia la consola para soltarlo.", titulo);
            return t;
        }
        return "Un port o una app del USB está abierta.\nCiérrala y vuelve a intentar.";
    }
    if (check.rfind("loader_binding_", 0) == 0) return "Un juego del USB no terminó de cerrarse.\nEspera unos segundos y vuelve a intentar;\nsi sigue, reinicia la consola.";
    if (check == "open_usb_handles") {
        if (!archivo.empty()) {
            std::snprintf(t, sizeof(t), "Sigue abierto en el USB:\n%s\nCierra lo que lo usa o reinicia la consola.", archivo.c_str());
            return t;
        }
        return "Probablemente quedó un archivo abierto\nen el USB. Cierra lo que estés usando\no reinicia la consola.";
    }
    if (check.rfind("storage_", 0) == 0) return "El USB todavía se está conectando\no desconectando. Vuelve a intentar\nen unos segundos.";
    if (check == "eject_already_in_progress_or_finished") return "El USB ya se estaba expulsando.\nEspera a que termine.";
    if (check == "media_generation_mismatch") return "El USB cambió (se sacó o se reconectó).\nVuelve a intentar.";
    if (check == "application_process_query_failed" || check == "volume_io_lock_held" || check == "power_admission")
        return "El USB estaba ocupado en ese momento.\nVuelve a intentar en unos segundos.";
    return Generico;
}

// ── Estilo de Nexus Bacán ────────────────────────────────────────────────────
// Colores en 4 bits por canal (RGBA4444) como los usa libtesla.
using tsl::Color;
constexpr Color Fondo   = {0x1, 0x1, 0x3, 0xE};   // 0b0f2b, casi opaco
constexpr Color Tarjeta = {0x1, 0x1, 0x4, 0xF};   // 151a3d
constexpr Color Pista   = {0x2, 0x3, 0x6, 0xF};   // 272d5c
constexpr Color Texto   = {0xF, 0xF, 0xF, 0xF};
constexpr Color Tenue   = {0xA, 0xA, 0xC, 0xF};   // 9fa0cc
constexpr Color Verde   = {0x9, 0xE, 0x9, 0xF};
constexpr Color Rojo    = {0xF, 0x3, 0x4, 0xF};
constexpr Color Ambar   = {0xF, 0xD, 0x5, 0xF};
constexpr Color Negro   = {0x0, 0x0, 0x1, 0xF};

Color g_acento = {0xC, 0xA, 0xE, 0xF};  // lila de la marca

// El color de la marca USB que se eligió en Nexus Manager: marca-color.txt lo
// escribe Nexus con el color ya resuelto (también «Del tema»); insignia-color.txt
// es el que se eligió a mano. Sin ninguno, el lila de siempre.
void LeerAcento() {
    for (const char *ruta : {"sdmc:/config/nexusmanager/marca-color.txt", "sdmc:/config/nexusmanager/insignia-color.txt"}) {
        FILE *f = std::fopen(ruta, "rb");
        if (!f) continue;
        char b[32]{}; std::fgets(b, sizeof(b), f); std::fclose(f);
        const char *p = b; while (*p == ' ' || *p == '#') ++p;
        char *fin{}; const unsigned long v = std::strtoul(p, &fin, 16);
        if (fin == p) continue;
        g_acento = {u8((v >> 20) & 0xF), u8((v >> 12) & 0xF), u8((v >> 4) & 0xF), 0xF};
        // Un color muy oscuro (Negro) no se ve sobre el fondo: se queda el lila.
        if (g_acento.r + g_acento.g + g_acento.b < 6) g_acento = {0xC, 0xA, 0xE, 0xF};
        return;
    }
}

Color Mezcla(Color c, u8 alfa) { c.a = alfa; return c; }

// Fila por fila, sin que nada se pinte dos veces: con colores translúcidos
// (la pastilla del estado) las esquinas hechas con círculos salían más oscuras.
void Redondeado(tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h, s32 rad, Color c) {
    rad = std::min(rad, std::min(w, h) / 2);
    for (s32 i = 0; i < h; ++i) {
        s32 dentro = 0;
        const float dy = i < rad ? float(rad - i) - 0.5f : i >= h - rad ? float(i - (h - rad)) + 0.5f : -1.f;
        if (dy >= 0) dentro = rad - s32(std::sqrt(std::max(0.f, float(rad * rad) - dy * dy)) + 0.5f);
        r->drawRect(x + dentro, y + i, w - 2 * dentro, 1, c);
    }
}

void Borde(tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h, s32 rad, Color c) {
    for (s32 g = 0; g < 2; ++g) {
        r->drawRect(x + rad, y + g, w - 2 * rad, 1, c);
        r->drawRect(x + rad, y + h - 1 - g, w - 2 * rad, 1, c);
        r->drawRect(x + g, y + rad, 1, h - 2 * rad, c);
        r->drawRect(x + w - 1 - g, y + rad, 1, h - 2 * rad, c);
        // Cuartos de círculo de las esquinas.
        const s32 rr = rad - g;
        for (s32 i = 0; i <= rr; ++i) {
            const s32 j = s32(std::sqrt(float(rr * rr - i * i)) + 0.5f);
            const s32 px[4] = {x + rad - i, x + w - 1 - rad + i, x + rad - i, x + w - 1 - rad + i};
            const s32 py[4] = {y + rad - j, y + rad - j, y + h - 1 - rad + j, y + h - 1 - rad + j};
            const s32 qx[4] = {x + rad - j, x + w - 1 - rad + j, x + rad - j, x + w - 1 - rad + j};
            const s32 qy[4] = {y + rad - i, y + rad - i, y + h - 1 - rad + i, y + h - 1 - rad + i};
            for (int k = 0; k < 4; ++k) { r->drawRect(px[k], py[k], 1, 1, c); r->drawRect(qx[k], qy[k], 1, 1, c); }
        }
    }
}

// La carita de Nexus (la U con dos ojos) en un cuadro de lado «t».
void Carita(tsl::gfx::Renderer *r, s32 x, s32 y, s32 t, Color c) {
    auto f = [t](float v) { return s32(v * t + 0.5f); };
    const s32 g = std::max<s32>(2, f(0.12f));
    r->drawRect(x + f(0.08f), y + f(0.18f), g, f(0.64f), c);
    r->drawRect(x + f(0.92f) - g, y + f(0.18f), g, f(0.64f), c);
    r->drawRect(x + f(0.08f), y + f(0.82f) - g, f(0.84f), g, c);
    r->drawRect(x + f(0.32f), y + f(0.40f), f(0.13f), f(0.13f), c);
    r->drawRect(x + f(0.55f), y + f(0.40f), f(0.13f), f(0.13f), c);
}

std::string Gb1(u64 bytes) { char b[32]; std::snprintf(b, sizeof(b), "%.1f GB", double(bytes) / (1024.0 * 1024 * 1024)); return b; }
std::string Gb0(u64 bytes) { char b[32]; std::snprintf(b, sizeof(b), "%.0f GB", double(bytes) / (1024.0 * 1024 * 1024)); return b; }

class Marco : public tsl::elm::OverlayFrame {
public:
    Marco() : OverlayFrame("Nexus Bacán", "OH! QUÉ BACÁN") {}
    void draw(tsl::gfx::Renderer *r) override {
        r->fillScreen(a(Fondo));
        r->drawRect(tsl::cfg::FramebufferWidth - 1, 0, 1, tsl::cfg::FramebufferHeight, a(Pista));
        Redondeado(r, 20, 24, 52, 52, 12, a(Negro));
        Carita(r, 26, 30, 40, a(g_acento));
        r->drawString("Nexus Bacán", false, 86, 52, 28, a(Texto));
        r->drawString("OH! QUÉ BACÁN", false, 87, 73, 14, a(g_acento));
        r->drawRect(20, tsl::cfg::FramebufferHeight - 73, tsl::cfg::FramebufferWidth - 40, 1, a(Pista));
        r->drawString("  Atrás       Aceptar", false, 30, 693, 23, a(Texto));
        if (this->m_contentElement) this->m_contentElement->frame(r);
    }
    void layout(u16 px, u16 py, u16 pw, u16 ph) override {
        this->setBoundaries(px, py, pw, ph);
        if (this->m_contentElement) {
            this->m_contentElement->setBoundaries(px + 20, py + 100, pw - 40, ph - 73 - 100);
            this->m_contentElement->invalidate();
        }
    }
};

// Tarjeta con el estado del USB: nombre, estado en una pastilla de color,
// espacio libre en grande con su barra, y el formato.
class TarjetaUsb : public tsl::elm::Element {
public:
    std::string estado{"..."}, formato;
    Color tono = Tenue;
    u64 libre{}, total{};
    void draw(tsl::gfx::Renderer *r) override {
        const s32 x = getX(), y = getY(), w = getWidth();
        Redondeado(r, x, y, w, total ? 168 : 128, 14, a(Tarjeta));
        std::string nombre = g_disco.empty() ? "Tu USB" : g_disco;
        if (nombre.size() > 22) nombre = nombre.substr(0, 21) + "…";
        r->drawString(nombre.c_str(), false, x + 18, y + 36, 20, a(Texto));
        // Pastilla del estado, pegada a la derecha.
        auto [tw, th] = r->drawString(estado.c_str(), false, 0, 0, 15, tsl::style::color::ColorTransparent);
        const s32 pw = s32(tw) + 24, pxx = x + w - 16 - pw;
        Redondeado(r, pxx, y + 17, pw, 26, 13, a(Mezcla(tono, 0x4)));
        r->drawString(estado.c_str(), false, pxx + 12, y + 36, 15, a(tono));
        if (total) {
            auto [lw, lh] = r->drawString(Gb1(libre).c_str(), false, x + 18, y + 92, 36, a(Texto));
            r->drawString(("libres de " + Gb0(total)).c_str(), false, x + 26 + s32(lw), y + 92, 16, a(Tenue));
            const s32 bw = w - 36;
            Redondeado(r, x + 18, y + 110, bw, 8, 4, a(Pista));
            const s32 usado = s32(double(bw) * double(total - std::min(libre, total)) / double(total));
            if (total > libre) Redondeado(r, x + 18, y + 110, std::max<s32>(usado, 8), 8, 4, a(g_acento));
            r->drawString(formato.empty() ? "USB" : formato.c_str(), false, x + 18, y + 148, 15, a(Tenue));
        } else {
            r->drawString(m_pista.c_str(), false, x + 18, y + 96, 22, a(Tenue));
        }
    }
    void pista(const char *t) { m_pista = t; }
    void layout(u16, u16, u16, u16) override { this->setBoundaries(getX(), getY(), getWidth(), m_alto); }
    // Más baja sin USB; al cambiar hay que volver a acomodar la lista.
    bool alto(bool con_espacio) { const u16 n = con_espacio ? 184 : 144; if (n == m_alto) return false; m_alto = n; return true; }
    u16 m_alto = 144;
    tsl::elm::Element *requestFocus(tsl::elm::Element *, tsl::FocusDirection) override { return nullptr; }
private:
    std::string m_pista{"Conéctalo para ver su espacio."};
};

// Botón con ícono, fondo redondeado y borde del color de la marca al elegirlo.
enum class Icono { Expulsar, Retener, Conectar };
class Boton : public tsl::elm::ListItem {
    Icono m_icono;
public:
    Boton(const std::string &t, Icono i) : ListItem(t), m_icono(i) {}
    void draw(tsl::gfx::Renderer *r) override {
        const s32 x = getX(), y = getY() + 4, w = getWidth(), h = getHeight() - 8;
        Redondeado(r, x, y, w, h, 12, a(Tarjeta));
        if (m_focused) Borde(r, x, y, w, h, 12, a(g_acento));
        const Color c = m_focused ? g_acento : Tenue;
        const s32 ix = x + 20, iy = y + h / 2;
        if (m_icono == Icono::Expulsar) {
            for (s32 i = 0; i < 9; ++i) r->drawRect(ix + 9 - i, iy - 10 + i, 2 * i + 2, 1, a(c));
            r->drawRect(ix, iy + 2, 20, 4, a(c));
        } else if (m_icono == Icono::Retener) {
            // Expulsar con el símbolo de pausa: se queda así.
            for (s32 i = 0; i < 9; ++i) r->drawRect(ix + 9 - i, iy - 10 + i, 2 * i + 2, 1, a(c));
            r->drawRect(ix + 3, iy + 2, 5, 9, a(c));
            r->drawRect(ix + 12, iy + 2, 5, 9, a(c));
        } else {
            r->drawRect(ix + 3, iy - 5, 14, 9, a(c));
            r->drawRect(ix + 6, iy - 11, 2, 6, a(c));
            r->drawRect(ix + 12, iy - 11, 2, 6, a(c));
            r->drawRect(ix + 9, iy + 4, 2, 7, a(c));
        }
        std::string t = m_text;
        if (t.size() > 30) t = t.substr(0, 29) + "…";
        r->drawString(t.c_str(), false, x + 54, y + h / 2 + 8, 21, a(Texto));
    }
    void drawFocusBackground(tsl::gfx::Renderer *) override {}
    void drawHighlight(tsl::gfx::Renderer *) override {}
};

// Texto de varios renglones (tres como máximo) debajo de los botones: los avisos
// largos no caben en un botón.
class Nota : public tsl::elm::Element {
public:
    explicit Nota(const std::string &texto) { setText(texto); }
    void setText(const std::string &texto) {
        m_lineas.clear();
        size_t i = 0;
        while (m_lineas.size() < 3) {
            const size_t j = texto.find('\n', i);
            m_lineas.push_back(texto.substr(i, j == std::string::npos ? std::string::npos : j - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
    }
    void draw(tsl::gfx::Renderer *r) override {
        u16 y = this->getY() + 26;
        for (const auto &l : m_lineas) { r->drawString(l.c_str(), false, this->getX() + 6, y, 16, a(Tenue)); y += 22; }
    }
    void layout(u16, u16, u16, u16) override { this->setBoundaries(this->getX(), this->getY(), this->getWidth(), 86); }
    tsl::elm::Element *requestFocus(tsl::elm::Element *, tsl::FocusDirection) override { return nullptr; }
private:
    std::vector<std::string> m_lineas;
};

constexpr const char *NotaNormal = "Cierra el juego antes de expulsar.\nPara usarlo otra vez: «Volver a conectar»\no sácalo y vuelve a ponerlo.";
constexpr const char *NotaRetenido = "Nexus no usa el USB hasta que toques\n«Volver a conectar» o reinicies la consola.\nSirve para dejárselo a otra app.";


class Panel : public tsl::Gui {
    TarjetaUsb *m_tarjeta{};
    Boton *m_expulsar{}, *m_retener{}, *m_volver{};
    // El estado reemplaza el nombre de la fila en vez de ir a la derecha:
    // «Expulsar con seguridad» + «Ya puedes sacarlo» no caben juntos y se enciman.
    std::string m_txt_exp{"Expulsar con seguridad"}, m_txt_ret{"Dejar expulsado"}, m_txt_vol{"Volver a conectar el USB"};
    static void Poner(tsl::elm::ListItem *item, std::string &actual, const char *t, const char *normal) {
        const std::string nuevo = *t ? t : normal;
        if (nuevo == actual) return;  // setText reinicia el desplazamiento: solo si cambia
        actual = nuevo; item->setText(nuevo); item->setValue("");
    }
    void Exp(const char *t) { Poner(m_expulsar, m_txt_exp, t, "Expulsar con seguridad"); }
    void Ret(const char *t) { Poner(m_retener, m_txt_ret, t, "Dejar expulsado"); }
    // La respuesta se muestra en el botón que se tocó.
    void Resp(const char *t) { if (m_accion == nexus_eject::Hold) Ret(t); else Exp(t); }
    void Vol(const char *t) { Poner(m_volver, m_txt_vol, t, "Volver a conectar el USB"); }
    Nota *m_nota{};
    Status m_st{}; Space m_sp{};
    u64 m_ultima{}, m_nonce{}; u32 m_accion{}; u64 m_desde{}, m_listo{}; bool m_ocultar{}; u64 m_nonce_volver{}, m_desde_volver{};
    bool m_activo = true, m_avisado{};
public:
    tsl::elm::Element *createUI() override {
        LeerAcento();
        auto *frame = new Marco();
        auto *list = new tsl::elm::List();
        m_tarjeta = new TarjetaUsb();
        list->addItem(m_tarjeta);
        m_expulsar = new Boton("Expulsar con seguridad", Icono::Expulsar);
        m_expulsar->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (!m_activo) { Exp("Desactivado"); return true; }
            if (!(m_st.mounted && m_st.ready)) { Exp("No hay USB"); return true; }
            m_nota->setText(NotaNormal);
            // Con el overlay abierto Nexus no termina de expulsar: se pide y se cierra el
            // overlay; la notificación de Nexus avisa cuando ya se puede sacar.
            if (PedirExpulsion(nexus_eject::Eject, m_st.generation, m_nonce)) { m_accion = nexus_eject::Eject; m_desde = AhoraMs(); m_ocultar = true; Ret(""); Exp("Expulsando…"); }
            else Exp("No se pudo pedir");
            return true;
        });
        list->addItem(m_expulsar);
        // Igual que expulsar, pero Nexus no lo vuelve a tomar solo: para que otra
        // app (un emulador, por ejemplo) pueda usar el USB.
        m_retener = new Boton("Dejar expulsado", Icono::Retener);
        m_retener->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (!m_activo) { Ret("Desactivado"); return true; }
            if (g_retenido) { Ret("Ya está así"); m_nota->setText(NotaRetenido); return true; }
            const bool montado = m_st.mounted && m_st.ready;
            nexus_eject::Snapshot ej{};
            // Si ya estaba expulsado solo se pide que no vuelva solo.
            if (!montado && !(LeerEstadoExpulsion(ej) && ej.phase == 3)) { Ret("No hay USB"); return true; }
            m_nota->setText(NotaRetenido);
            if (PedirExpulsion(nexus_eject::Hold, montado ? m_st.generation : ej.generation, m_nonce)) { m_accion = nexus_eject::Hold; m_desde = AhoraMs(); m_ocultar = montado; Exp(""); Ret("Expulsando…"); }
            else Ret("No se pudo pedir");
            return true;
        });
        list->addItem(m_retener);
        // Monta otra vez un USB expulsado sin sacarlo (útil en el dock).
        m_volver = new Boton("Volver a conectar el USB", Icono::Conectar);
        m_volver->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (!m_activo) { Vol("Desactivado"); return true; }
            if (m_st.mounted && m_st.ready) { Vol("Ya está conectado"); return true; }
            nexus_eject::Snapshot ej{};
            if (!LeerEstadoExpulsion(ej)) { Vol("No se pudo pedir"); return true; }
            if (ej.phase != 3) { Vol("No se puede"); m_nota->setText("Para volver a conectarlo, sácalo\ny vuelve a ponerlo."); return true; }
            if (PedirExpulsion(nexus_eject::Resume, ej.generation, m_nonce_volver)) { m_desde_volver = AhoraMs(); Vol("Conectando…"); }
            else Vol("No se pudo pedir");
            return true;
        });
        list->addItem(m_volver);
        m_nota = new Nota(NotaNormal);
        list->addItem(m_nota);
        frame->setContent(list);
        return frame;
    }

    void update() override {
        const u64 ahora = AhoraMs();
        // Si en 6 s no llegó la respuesta, se cierra el overlay y avisa la notificación de Nexus.
        // El pedido se sigue (m_nonce): con un juego abierto Atmosphère espera hasta
        // 15 s a que se cierre, y la respuesta se muestra al volver a abrir el overlay.
        // Solo se oculta si Atmosphère ya aceptó el pedido (con el overlay abierto no
        // termina de expulsar). Si todavía no contesta, lo más probable es que espere
        // a que se cierre un juego o una app: el overlay se queda y muestra el rechazo.
        if (m_ocultar && m_nonce && ahora - m_desde > 6000) {
            nexus_eject::Snapshot ej{};
            if (LeerEstadoExpulsion(ej) && ej.ack == m_nonce) {
                if (!ej.ack_result) { m_ocultar = false; tsl::Overlay::get()->hide(); return; }
            } else {
                m_ocultar = false;
                m_nota->setText("Esperando a que se cierre el juego o la\napp abierta (hasta 15 s). Ciérrala con\nHOME › X; si no, sale el motivo aquí.");
            }
        }
        if (ahora - m_ultima < 1000) return;
        m_ultima = ahora;
        m_activo = NexusActivo();
        if (!m_activo) {
            m_st = {}; m_sp = {};
            m_tarjeta->estado = "Desactivado"; m_tarjeta->tono = Rojo; m_tarjeta->total = 0;
            m_tarjeta->pista("Reactívalo en OQB Updater.");
            if (!m_avisado) { m_nota->setText(NotaDesactivado); m_avisado = true; }
            return;
        }
        if (m_avisado) { m_nota->setText(NotaNormal); m_avisado = false; Exp(""); Ret(""); Vol(""); }
        std::string estado, formato;
        if (m_listo && ahora - m_listo < 20000) {}
        else if (!Consultar(m_st, m_sp, estado, formato)) {
            m_tarjeta->estado = "Apagado"; m_tarjeta->tono = Tenue; m_tarjeta->total = 0;
            m_tarjeta->pista("El USB está apagado en Nexus.");
        } else if (m_st.mounted && m_st.ready) {
            std::string fs = formato == "exfat" ? "exFAT" : formato == "fat32" ? "FAT32" : formato;
            m_tarjeta->estado = "Conectado"; m_tarjeta->tono = Verde;
            m_tarjeta->formato = fs.empty() || fs == "unknown" ? "" : fs;
            m_tarjeta->libre = m_sp.free; m_tarjeta->total = m_sp.total;
        } else {
            nexus_eject::Snapshot ej{};
            const bool expulsado = LeerEstadoExpulsion(ej) && ej.phase == 3 && !ej.ready;
            m_tarjeta->estado = expulsado ? "Expulsado" : estado == "waiting_for_device" ? "Sin conectar" : "Revisando…";
            m_tarjeta->tono = expulsado ? Ambar : Tenue; m_tarjeta->total = 0;
            m_tarjeta->pista(expulsado ? (g_retenido ? "Se queda así." : "Ya puedes sacarlo.") : estado == "waiting_for_device" ? "Conéctalo para ver su espacio." : "Un momento…");
        }
        // Respuesta al pedido de expulsar: se ve aquí mismo, sin cerrar el overlay.
        if (m_nonce) {
            nexus_eject::Snapshot ej{};
            if (LeerEstadoExpulsion(ej) && ej.ack == m_nonce) {
                if (ej.ack_result) { Resp("En uso"); m_nota->setText(MotivoEnUso(m_nonce)); m_nonce = 0; m_ocultar = false; }
                else if (ej.phase == 4) { Resp("No se pudo"); m_nota->setText("No se pudo expulsar: el USB sigue\nconectado. Vuelve a intentar."); m_nonce = 0; }
                else if (ej.phase == 3 && !ej.ready) {
                    Resp(m_accion == nexus_eject::Hold ? "Quedó expulsado" : "Ya puedes sacarlo");
                    m_tarjeta->estado = "Expulsado"; m_tarjeta->tono = Ambar; m_tarjeta->total = 0;
                    m_tarjeta->pista(m_accion == nexus_eject::Hold ? "Se queda así." : "Ya puedes sacarlo.");
                    m_nonce = 0; m_listo = ahora; m_ocultar = false;
                }
            } else if (ahora - m_desde > 30000) {
                Resp("Sin respuesta");
                m_nota->setText("No hubo respuesta. Vuelve a intentar\nen unos segundos.");
                m_nonce = 0;
            }
        }
        if (m_nonce_volver) {
            nexus_eject::Snapshot ej{};
            if (LeerEstadoExpulsion(ej) && ej.ack == m_nonce_volver) {
                Vol(ej.ack_result ? "No se pudo" : "Montando…");
                if (!ej.ack_result) { m_nota->setText(NotaNormal); Exp(""); Ret(""); }
                else m_nota->setText("No se pudo volver a conectar:\nsácalo y vuelve a ponerlo.");
                m_nonce_volver = 0; m_listo = 0;
            } else if (ahora - m_desde_volver > 15000) { Vol("Sin respuesta"); m_nota->setText("No hubo respuesta. Vuelve a intentar\nen unos segundos."); m_nonce_volver = 0; }
        } else if (m_st.mounted && m_st.ready && m_volver) {
            Vol("");
        }
        if (m_listo && ahora - m_listo > 20000) { Exp(""); Ret(""); m_listo = 0; }
        if (m_tarjeta->alto(m_tarjeta->total != 0) && m_tarjeta->getParent()) m_tarjeta->getParent()->invalidate();
    }
};

class Overlay : public tsl::Overlay {
public:
    void initServices() override { fsdevMountSdmc(); }
    void exitServices() override { Cerrar(); fsdevUnmountDevice("sdmc"); }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<Panel>(); }
};

} // namespace

int main(int argc, char **argv) { return tsl::loop<Overlay>(argc, argv); }
