// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: resumen de los juegos del USB para OQB Updater.
//
// OQB Updater no puede leer el disco (el exFAT del USB lo sirve Nexus), así que
// su tarjeta del USB solo veía los juegos de esta consola. Cada escaneo completo
// del USB deja aquí qué juegos hay, cuánto ocupan y si ya están en esta consola,
// también los que vienen de otra.
#include "nexus/usb_import_scan.hpp"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <sys/stat.h>

namespace sphaira::nexusapp {
namespace {

constexpr char Carpeta[] = "/config/nexusmanager";
constexpr char Ruta[] = "/config/nexusmanager/usb-juegos.json";
constexpr char Temporal[] = "/config/nexusmanager/usb-juegos.json.tmp";

bool EsHex(const std::string& s) {
    if (s.size() != 16) return false;
    for (char c : s) if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

std::string Escapar(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
        else out += static_cast<char>(c);
    }
    return out;
}

// Los nombres del resumen anterior: el escaneo de fondo no lee nombres, y así no se pierden.
std::map<u64, std::string> NombresPrevios() {
    std::map<u64, std::string> out;
    FILE* f = std::fopen(Ruta, "rb");
    if (!f) return out;
    std::string t;
    char b[4096];
    size_t n;
    while ((n = std::fread(b, 1, sizeof(b), f)) > 0 && t.size() < 512 * 1024) t.append(b, n);
    std::fclose(f);
    size_t p = 0;
    while ((p = t.find("\"id\":\"", p)) != std::string::npos) {
        p += 6;
        const u64 id = std::strtoull(t.c_str() + p, nullptr, 16);
        const size_t q = t.find("\"nombre\":\"", p);
        const size_t fin_obj = t.find('}', p);
        if (q == std::string::npos || q > fin_obj) continue;
        std::string nombre;
        for (size_t i = q + 10; i < t.size() && t[i] != '"'; ++i) {
            if (t[i] == '\\' && i + 1 < t.size()) {
                if (t[i + 1] == 'u') { i += 5; continue; }
                nombre += t[++i];
            } else nombre += t[i];
        }
        if (id && !nombre.empty()) out[id] = nombre;
    }
    return out;
}

}  // namespace

void GuardarResumenUsb(const UsbImportScan& scan, bool con_nombres) {
    if (!scan.complete) return;
    struct Familia { std::string nombre; u64 bytes{}; bool base{}, aqui{}, lista{}; };
    std::map<u64, Familia> familias;
    for (const auto& row : scan.titles) {
        if (!row.record.key.id) continue;
        const u64 app = row.record.application_id ? row.record.application_id : row.record.key.id;
        auto& f = familias[app];
        for (const auto& c : row.record.content) {
            u64 tam{};
            ncmContentInfoSizeToU64(&c.info, &tam);
            f.bytes += tam;
        }
        if (row.record.key.type == NcmContentMetaType_Application) f.base = true;
        if (row.status == UsbImportStatus::AlreadyRegistered) f.aqui = true;
        if (row.status == UsbImportStatus::Ready) f.lista = true;
        if (con_nombres && f.nombre.empty() && !row.name.empty() && !EsHex(row.name)) f.nombre = row.name;
    }
    const auto previos = NombresPrevios();
    std::string out = "{\"version\":1,\"fecha\":" + std::to_string(static_cast<long long>(std::time(nullptr))) +
                      ",\"generacion\":" + std::to_string(scan.generation) + ",\"juegos\":[";
    bool primero = true;
    for (auto& [id, f] : familias) {
        // Restos sueltos (sin juego base y sin nada registrado aquí) no son un juego.
        if (!f.base && !f.aqui) continue;
        if (f.nombre.empty()) { const auto it = previos.find(id); if (it != previos.end()) f.nombre = it->second; }
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
        const char* estado = f.aqui ? "aqui" : (f.lista ? "agregar" : "revisar");
        out += std::string(primero ? "" : ",") + "{\"id\":\"" + hex + "\",\"nombre\":\"" + Escapar(f.nombre) +
               "\",\"bytes\":" + std::to_string(f.bytes) + ",\"estado\":\"" + estado + "\"}";
        primero = false;
    }
    out += "]}\n";
    mkdir("/config", 0777);
    mkdir(Carpeta, 0777);
    FILE* f = std::fopen(Temporal, "wb");
    if (!f) return;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    if (!ok) { std::remove(Temporal); return; }
    std::remove(Ruta);
    std::rename(Temporal, Ruta);
}

}  // namespace sphaira::nexusapp
