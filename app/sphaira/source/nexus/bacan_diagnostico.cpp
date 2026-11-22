// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus/bacan_diagnostico.hpp"
#include "nexus/nx_Client.hpp"
#include "nexus_traduccion.hpp"
#include "defines.hpp"
#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <map>
#include <sys/stat.h>

namespace sphaira::nexusapp::diag {
namespace {

constexpr char Informes[] = "sdmc:/atmosphere/crash_reports";
constexpr char EstadoUsb[] = "sdmc:/atmosphere/logs/usb_storage_status.txt";
constexpr char LogNexus[] = "sdmc:/switch/nexusmanager/nexus.log";
constexpr char Carpeta[] = "sdmc:/config/nexusmanager";
constexpr char Vistos[] = "sdmc:/config/nexusmanager/cierres-vistos.txt";
constexpr char IdReporte[] = "sdmc:/config/nexusmanager/reporte-id";
constexpr char Url[] = "https://oqb-reportes.oqb-reportes.workers.dev/v1/report";

// Lee como mucho `limite` bytes; `desde_final` toma la cola del archivo.
bool Leer(const char* ruta, std::string& out, size_t limite, bool desde_final = false) {
    out.clear();
    FILE* f = std::fopen(ruta, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long tam = std::ftell(f);
    long inicio = 0;
    if (tam > 0 && desde_final && static_cast<size_t>(tam) > limite) inicio = tam - static_cast<long>(limite);
    std::fseek(f, inicio, SEEK_SET);
    out.resize(std::min<size_t>(limite, tam > 0 ? static_cast<size_t>(tam - inicio) : 0));
    const size_t got = out.empty() ? 0 : std::fread(out.data(), 1, out.size(), f);
    out.resize(got);
    std::fclose(f);
    return true;
}

bool Escribir(const char* ruta, const std::string& texto) {
    mkdir("sdmc:/config", 0777);
    mkdir(Carpeta, 0777);
    FILE* f = std::fopen(ruta, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(texto.data(), 1, texto.size(), f) == texto.size();
    return std::fclose(f) == 0 && ok;
}

// "clave=valor" por línea, como lo publica Nexus.
std::map<std::string, std::string> Campos(const std::string& texto) {
    std::map<std::string, std::string> out;
    size_t i = 0;
    while (i < texto.size()) {
        size_t fin = texto.find('\n', i);
        if (fin == std::string::npos) fin = texto.size();
        const auto linea = texto.substr(i, fin - i);
        if (const auto eq = linea.find('='); eq != std::string::npos && eq > 0) out[linea.substr(0, eq)] = linea.substr(eq + 1);
        i = fin + 1;
    }
    return out;
}

u64 Numero(const std::map<std::string, std::string>& c, const char* clave) {
    const auto it = c.find(clave);
    if (it == c.end() || it->second.empty()) return 0;
    return std::strtoull(it->second.c_str(), nullptr, 0);
}

std::string Texto(const std::map<std::string, std::string>& c, const char* clave) {
    const auto it = c.find(clave);
    if (it == c.end()) return {};
    std::string v = it->second;
    while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
    while (!v.empty() && v.front() == ' ') v.erase(v.begin());
    return v;
}

// Nombre «<segundos>_<programa>.log» de los informes de Atmosphère.
bool NombreInforme(const char* nombre, u64& cuando, u64& programa) {
    const size_t n = std::strlen(nombre);
    if (n < 5 || std::strcmp(nombre + n - 4, ".log")) return false;
    const char* guion = std::strchr(nombre, '_');
    if (!guion || guion == nombre) return false;
    char* fin = nullptr;
    cuando = std::strtoull(nombre, &fin, 10);
    if (fin != guion) return false;
    programa = std::strtoull(guion + 1, &fin, 16);
    return fin && !std::strcmp(fin, ".log") && programa;
}

// «Result: 0x1A08C (2140-0208)» al principio del informe.
bool ResultadoInforme(const std::string& texto, u32& resultado) {
    const auto pos = texto.find("Result:");
    if (pos == std::string::npos) return false;
    const auto hex = texto.find("0x", pos);
    if (hex == std::string::npos || hex > pos + 64) return false;
    resultado = static_cast<u32>(std::strtoul(texto.c_str() + hex, nullptr, 16));
    return resultado != 0;
}

std::string Porcentaje(const std::string& s) {
    std::string out;
    char b[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { std::snprintf(b, sizeof(b), "%%%02X", c); out += b; }
    }
    return out;
}

// Un número al azar guardado en la SD: agrupa los reportes de la misma consola
// y es lo que bloquea el botón «Bloquear» del bot. No sale de nada de la consola.
std::string Dispositivo() {
    std::string id;
    if (Leer(IdReporte, id, 64)) {
        while (!id.empty() && (id.back() == '\n' || id.back() == '\r')) id.pop_back();
        if (id.size() == 16 && std::all_of(id.begin(), id.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(c)); })) return id;
    }
    u8 bytes[8]{};
    csrngGetRandomBytes(bytes, sizeof(bytes));
    char hex[17]{};
    for (int i = 0; i < 8; ++i) std::snprintf(hex + i * 2, 3, "%02x", bytes[i]);
    Escribir(IdReporte, std::string(hex) + "\n");
    return hex;
}

std::string Firmware() {
    const u32 v = hosversionGet();
    char t[24];
    std::snprintf(t, sizeof(t), "%u.%u.%u", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v));
    return t;
}

size_t Juntar(char* datos, size_t tam, size_t n, void* destino) {
    auto* s = static_cast<std::string*>(destino);
    if (s->size() < 4096) s->append(datos, std::min<size_t>(tam * n, 4096 - s->size()));
    return tam * n;
}

int Avance(void* p, curl_off_t, curl_off_t, curl_off_t total, curl_off_t hecho) {
    auto* caja = static_cast<ui::ProgressBox*>(p);
    if (caja && caja->ShouldExit()) return 1;
    if (caja && total > 0) caja->UpdateTransfer(hecho, total);
    return 0;
}

// La red es un recurso único en libnx: si otra función ya la tiene abierta
// (por ejemplo, el servidor FTP), no se toma prestada.
struct Red {
    bool sockets{}, nifm{}, curl{};
    Result Abrir() {
        R_TRY(socketInitialize(socketGetDefaultInitConfig()));
        sockets = true;
        R_TRY(nifmInitialize(NifmServiceType_User));
        nifm = true;
        NifmInternetConnectionType tipo{};
        u32 senal{};
        NifmInternetConnectionStatus estado{};
        R_TRY(nifmGetInternetConnectionStatus(&tipo, &senal, &estado));
        R_UNLESS(estado == NifmInternetConnectionStatus_Connected, nexus::Unavailable);
        R_UNLESS(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK, nexus::Unavailable);
        curl = true;
        R_SUCCEED();
    }
    ~Red() {
        if (curl) curl_global_cleanup();
        if (nifm) nifmExit();
        if (sockets) socketExit();
    }
};

} // namespace

Result BuscarCierresUsb(std::vector<Cierre>& out) {
    out.clear();
    DIR* d = opendir(Informes);
    if (!d) R_SUCCEED();   // sin carpeta: nunca hubo cierres
    std::vector<Cierre> todos;
    while (const auto* e = readdir(d)) {
        Cierre c;
        if (!NombreInforme(e->d_name, c.cuando, c.programa)) continue;
        // Solo juegos y apps: los programas del sistema no son algo que la persona abra.
        if (c.programa < 0x0100000000010000ULL) continue;
        c.archivo = std::string(Informes) + "/" + e->d_name;
        todos.push_back(std::move(c));
        if (todos.size() >= 512) break;
    }
    closedir(d);
    std::sort(todos.begin(), todos.end(), [](const Cierre& a, const Cierre& b) { return a.cuando > b.cuando; });
    for (auto& c : todos) {
        std::string cabeza;
        if (!Leer(c.archivo.c_str(), cabeza, 512)) continue;
        u32 r{};
        if (!ResultadoInforme(cabeza, r) || R_MODULE(r) != ModuloUsb) continue;
        c.resultado = r;
        out.push_back(std::move(c));
        if (out.size() >= 20) break;
    }
    R_SUCCEED();
}

u64 CierresVistosHasta() {
    std::string t;
    if (!Leer(Vistos, t, 64)) return 0;
    return std::strtoull(t.c_str(), nullptr, 10);
}

void MarcarCierresVistos(u64 cuando) {
    if (cuando > CierresVistosHasta()) Escribir(Vistos, std::to_string(cuando) + "\n");
}

std::string ExplicarCierre(u32 resultado) {
    switch (R_DESCRIPTION(resultado)) {
        case 208:  // MediaChanged
            return TR("El USB se volvió a montar mientras el juego lo leía: probablemente la consola entró en reposo, o el disco se desconectó un momento. Lo más probable es que el juego esté bien; ábrelo de nuevo.");
        case 214:  // ScsiCommandFailed
            return TR("El disco rechazó una orden mientras el juego lo leía. Probablemente es el adaptador o el cable; también pasa con discos que se quedan sin corriente. Si se repite, revisa tu disco en Tu USB.");
        case 205:  // FileNotFound
            return TR("Faltaba un archivo del juego en el USB. Probablemente se borró o se movió a medias. Revisa el juego en Tus juegos o usa Reparar.");
        case 204:  // CorruptedFilesystem
            return TR("El sistema de archivos del USB tiene errores. Probablemente el disco se desconectó mientras se escribía. Revísalo en la PC antes de seguir usándolo.");
        case 401:  // TransactionError
        case 409:  // Interrupted
            return TR("Se cortó la comunicación con el disco mientras el juego lo leía. Probablemente el cable o el adaptador; un disco duro necesita su propia corriente.");
        case 206:  // ResourceBusy
            return TR("El USB estaba ocupado y el juego no pudo leer a tiempo. Si se repite, cierra otras apps que usen el USB.");
        default:
            return TR("El juego se cerró por un error del USB. Si se repite, revisa tu disco en Tu USB y envía un reporte a OQB.");
    }
}

std::string Hace(u64 cuando) {
    const s64 ahora = static_cast<s64>(std::time(nullptr));
    const s64 seg = ahora - static_cast<s64>(cuando);
    char t[64];
    if (seg < 0) return TR("hace poco");
    if (seg < 3600) std::snprintf(t, sizeof(t), TR("hace %d min"), int(std::max<s64>(1, seg / 60)));
    else if (seg < 86400) std::snprintf(t, sizeof(t), TR("hace %d h"), int(seg / 3600));
    else std::snprintf(t, sizeof(t), seg < 2 * 86400 ? TR("hace %d día") : TR("hace %d días"), int(seg / 86400));
    return t;
}

Result RevisarDisco(ui::ProgressBox* p, Disco& out) {
    out = {};
    std::string estado;
    if (Leer(EstadoUsb, estado, 64 * 1024)) {
        const auto c = Campos(estado);
        out.estado_leido = !c.empty();
        out.conectado = Numero(c, "mounted") && Numero(c, "ready");
        auto modelo = Texto(c, "vendor") + " " + Texto(c, "product");
        while (!modelo.empty() && modelo.front() == ' ') modelo.erase(modelo.begin());
        while (!modelo.empty() && modelo.back() == ' ') modelo.pop_back();
        out.modelo = modelo;
        out.sistema = Texto(c, "filesystem");
        out.paquete = static_cast<u32>(Numero(c, "usb_bulk_in_max_packet"));
        const u64 rb = Numero(c, "io_disk_read_bytes"), rus = Numero(c, "io_disk_read_us");
        const u64 wb = Numero(c, "io_disk_write_bytes"), wus = Numero(c, "io_disk_write_us");
        // Solo con suficiente uso: unos pocos KB no dicen nada de la velocidad.
        if (rus && rb >= 32ULL * 1024 * 1024) out.lectura_promedio = double(rb) / double(rus);
        if (wus && wb >= 32ULL * 1024 * 1024) out.escritura_promedio = double(wb) / double(wus);
        out.fallos_transporte = Numero(c, "usb_transport_failures");
        out.reconexiones = Numero(c, "usb_reconnect_requests");
        out.fallos_keepalive = Numero(c, "usb_keep_alive_failures");
        out.fallos_reposo = Numero(c, "usb_sleep_failures") + Numero(c, "usb_sleep_storage_failures");
        out.libre = Numero(c, "free_space");
        out.total = Numero(c, "total_space");
    }
    // Prueba de lectura: el archivo más grande de los primeros juegos del USB.
    // Solo lee; nunca escribe ni crea nada en el disco.
    nexus::Client usb;
    nexus::Status s{};
    if (R_SUCCEEDED(usb.Query(s)) && s.Available()) {
        out.conectado = true;
        std::string mejor;
        u64 tam_mejor = 0;
        std::vector<nexus::Entry> carpetas;
        if (R_SUCCEEDED(usb.List(s.generation, "/registered", carpetas))) {
            size_t vistas = 0;
            for (const auto& c : carpetas) {
                if (!c.directory || ++vistas > 48) continue;
                if (p) R_TRY(p->ShouldExitResult());
                std::vector<nexus::Entry> archivos;
                const std::string dir = std::string("/registered/") + c.name;
                if (R_FAILED(usb.List(s.generation, dir, archivos))) continue;
                for (const auto& a : archivos)
                    if (!a.directory && a.size > tam_mejor) { tam_mejor = a.size; mejor = dir + "/" + a.name; }
                if (tam_mejor >= 512ULL * 1024 * 1024) break;
            }
        }
        if (!mejor.empty() && tam_mejor >= 16ULL * 1024 * 1024) {
            const u64 leer = std::min<u64>(tam_mejor, 256ULL * 1024 * 1024);
            // Desde la mitad del archivo, para no medir lo que ya está en caché del arranque.
            const u64 inicio = tam_mejor > leer ? (tam_mejor - leer) / 2 & ~0xFFFFFULL : 0;
            std::vector<u8> buf(4 * 1024 * 1024);
            u64 hecho = 0;
            const u64 t0 = armGetSystemTick();
            while (hecho < leer) {
                if (p) R_TRY(p->ShouldExitResult());
                const size_t n = static_cast<size_t>(std::min<u64>(buf.size(), leer - hecho));
                u64 got = 0;
                if (R_FAILED(usb.Read(s.generation, mejor, inicio + hecho, buf.data(), n, got)) || got != n) break;
                hecho += got;
                if (p) p->UpdateTransfer(hecho, leer);
            }
            const u64 ns = armTicksToNs(armGetSystemTick() - t0);
            if (hecho >= 16ULL * 1024 * 1024 && ns) {
                out.bytes_prueba = hecho;
                out.lectura_prueba = double(hecho) / (double(ns) / 1e9) / (1024.0 * 1024.0);
            }
        }
        nexus::Space esp{};
        if (!out.total && R_SUCCEEDED(usb.GetSpace(s.generation, esp))) { out.libre = esp.free; out.total = esp.total; }
    }
    R_SUCCEED();
}

std::string TextoDisco(const Disco& d) {
    char t[256];
    std::string texto;
    if (!d.conectado) return TR("No hay un USB listo. Conéctalo, espera unos segundos y vuelve a revisar.");
    std::vector<std::string> malas;
    if (d.paquete == 512)
        malas.push_back(TR("Conecta como USB 2. Probablemente el puerto, el cable o el adaptador no son USB 3: los juegos cargan más lento. En la consola sin dock, prueba un adaptador USB-C 3.0."));
    const double velocidad = d.lectura_prueba > 0 ? d.lectura_prueba : d.lectura_promedio;
    if (velocidad > 0 && velocidad < 20) {
        std::snprintf(t, sizeof(t), TR("Lee a %.0f MB/s, bastante lento. Probablemente un disco duro viejo, una memoria barata o una conexión USB 2."), velocidad);
        malas.push_back(t);
    }
    if (d.reconexiones || d.fallos_transporte) {
        std::snprintf(t, sizeof(t), TR("Se desconectó o falló %llu veces desde que encendiste. Probablemente el cable, el adaptador o la corriente: un disco duro necesita su propia fuente."),
                      static_cast<unsigned long long>(d.reconexiones + d.fallos_transporte));
        malas.push_back(t);
    }
    if (d.fallos_reposo)
        malas.push_back(TR("Falló al entrar o salir del reposo. Si un juego del USB se cierra después de dormir la consola, es por esto: ciérralo antes de dormirla."));
    if (!d.sistema.empty() && d.sistema != "exfat" && d.sistema != "exFAT")
        malas.push_back(std::string(TR("Está en ")) + d.sistema + TR(". Para juegos de más de 4 GB conviene exFAT."));

    texto = malas.empty() ? TR("Tu disco va bien.") : TR("Encontré algo que revisar en tu disco.");
    texto += "\n\n";
    if (!d.modelo.empty()) texto += std::string(TR("Disco: ")) + d.modelo + "\n";
    if (d.paquete) texto += std::string(TR("Conexión: ")) + (d.paquete >= 1024 ? "USB 3" : "USB 2") + "\n";
    if (d.lectura_prueba > 0) {
        std::snprintf(t, sizeof(t), TR("Lectura (prueba de ahora): %.0f MB/s\n"), d.lectura_prueba);
        texto += t;
    } else if (d.lectura_promedio > 0) {
        std::snprintf(t, sizeof(t), TR("Lectura (promedio): %.0f MB/s\n"), d.lectura_promedio);
        texto += t;
    }
    if (d.escritura_promedio > 0) {
        std::snprintf(t, sizeof(t), TR("Escritura (promedio): %.0f MB/s\n"), d.escritura_promedio);
        texto += t;
    }
    if (!d.sistema.empty()) texto += std::string(TR("Formato: ")) + d.sistema + "\n";
    if (d.total) {
        std::snprintf(t, sizeof(t), TR("Espacio: %.1f GB libres de %.1f GB\n"), double(d.libre) / (1024.0 * 1024 * 1024), double(d.total) / (1024.0 * 1024 * 1024));
        texto += t;
    }
    for (const auto& m : malas) texto += "\n• " + m;
    texto += std::string("\n\n") + TR("No se cambió nada: solo se leyó.");
    return texto;
}

HuellaUsb TomarHuella() {
    HuellaUsb h;
    std::string estado;
    if (Leer(EstadoUsb, estado, 64 * 1024)) {
        const auto c = Campos(estado);
        if (!c.empty()) {
            h.leida = true;
            h.cortes = Numero(c, "usb_reconnect_requests") + Numero(c, "usb_transport_failures") +
                       Numero(c, "usb_keep_alive_failures") + Numero(c, "usb_link_missing_events");
        }
    }
    nexus::Client usb;
    nexus::Status s{};
    if (R_SUCCEEDED(usb.Query(s)) && s.Available()) h.generacion = s.generation;
    return h;
}

std::string ExplicarCorteUsb(const HuellaUsb& antes, Result rc) {
    bool corte = false;
    if (R_FAILED(rc) && R_MODULE(rc) == ModuloUsb) {
        // 0 NotInitialized (el USB ya no está), 208 MediaChanged, 214 ScsiCommandFailed,
        // 401 TransactionError, 409 Interrupted: el disco dejó de responder.
        const u32 d = R_DESCRIPTION(rc);
        corte = d == 0 || d == 208 || d == 214 || d == 401 || d == 409;
    }
    const auto ahora = TomarHuella();
    if (antes.leida && ahora.leida && ahora.cortes > antes.cortes) corte = true;
    if (antes.generacion && ahora.generacion != antes.generacion) corte = true;
    if (!corte) return {};
    return TR("El disco USB se desconectó a mitad de la operación. Si no lo desconectaste tú, probablemente le falta corriente: los discos duros de 2.5\" se alimentan solo del cable USB y suelen caerse con juegos grandes. Prueba un hub con su propia fuente o un cable en Y, y revisa tu disco en Tu USB › Revisar mi disco. Tus otros juegos no se tocaron.");
}

std::string QueSeEnvia() {
    return TR("Se envía al equipo de OQB:\n• lo que escribas y tu @ de Telegram si lo pones\n• versión de la app, firmware e idioma\n• el estado del USB (modelo del disco, conexión, fallos)\n• los últimos cierres de juegos por el USB\n• el final de nexus.log\n\nNo se envían tus partidas, tu cuenta, el número de serie ni tus juegos.");
}

Result EnviarReporte(ui::ProgressBox* p, const std::string& version, const std::string& mensaje,
                     const std::string& contacto, std::string& detalle) {
    detalle = TR("No se pudo enviar el reporte. No se cambió nada.");
    // Cuerpo de texto: el Worker lo reconoce por la primera línea.
    std::string cuerpo = "== Nexus Bacán · diagnóstico\n";
    cuerpo += "App: " + version + "\nFirmware: " + Firmware() + "\n";
    {
        char t[64];
        std::snprintf(t, sizeof(t), "Hora: %lld\n", static_cast<long long>(std::time(nullptr)));
        cuerpo += t;
    }
    std::vector<Cierre> cierres;
    BuscarCierresUsb(cierres);
    cuerpo += "\n== Cierres por el USB (" + std::to_string(cierres.size()) + ")\n";
    for (size_t i = 0; i < cierres.size() && i < 5; ++i) {
        char t[96];
        std::snprintf(t, sizeof(t), "%016" PRIX64 " 2%03u-%04u %s\n", cierres[i].programa, R_MODULE(cierres[i].resultado),
                      R_DESCRIPTION(cierres[i].resultado), Hace(cierres[i].cuando).c_str());
        cuerpo += t;
    }
    std::string trozo;
    if (Leer(EstadoUsb, trozo, 48 * 1024)) cuerpo += "\n== usb_storage_status.txt\n" + trozo + "\n";
    if (!cierres.empty() && Leer(cierres.front().archivo.c_str(), trozo, 6 * 1024)) cuerpo += "\n== Último cierre\n" + trozo + "\n";
    if (Leer(LogNexus, trozo, 96 * 1024, true)) cuerpo += "\n== nexus.log (final)\n" + trozo + "\n";

    R_TRY(romfsInit());
    ON_SCOPE_EXIT(romfsExit());
    Red red;
    if (R_FAILED(red.Abrir())) {
        detalle = TR("No hay internet o la red está ocupada por otra función (por ejemplo, el FTP). Conéctate al Wi-Fi y vuelve a intentarlo.");
        return nexus::Unavailable;
    }
    CURL* curl = curl_easy_init();
    R_UNLESS(curl, nexus::Unavailable);
    ON_SCOPE_EXIT(curl_easy_cleanup(curl));
    curl_slist* cabeceras = nullptr;
    const std::string lineas[] = {
        "Content-Type: text/plain; charset=utf-8",
        "X-OQB-App: " + Porcentaje("Nexus Bacán"),
        "X-TSNX-Version: " + Porcentaje(version),
        "X-OQB-Device: " + Dispositivo(),
        "X-TSNX-Firmware: " + Firmware(),
        std::string("X-TSNX-Lang: ") + (std::strcmp(TR("Cancelar"), "Cancelar") ? "en" : "es"),
        "X-TSNX-Contact: " + Porcentaje(contacto.substr(0, 40)),
        "X-TSNX-Message: " + Porcentaje(mensaje.substr(0, 600)),
    };
    for (const auto& l : lineas) cabeceras = curl_slist_append(cabeceras, l.c_str());
    ON_SCOPE_EXIT(curl_slist_free_all(cabeceras));
    std::string respuesta;
    curl_easy_setopt(curl, CURLOPT_URL, Url);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, cuerpo.data());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(cuerpo.size()));
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, cabeceras);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, ("Nexus-Bacan/" + version).c_str());
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CAINFO, "romfs:/certs/cacert.pem");
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 90L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Juntar);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respuesta);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Avance);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, p);
    const auto rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        detalle = std::string(TR("No se pudo conectar con OQB. Revisa el Wi-Fi y la hora de la consola. Detalle: ")) + curl_easy_strerror(rc);
        nexus::Log("reporte-oqb-curl", nexus::Unavailable, rc);
        return nexus::Unavailable;
    }
    long codigo = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &codigo);
    nexus::Log("reporte-oqb-http", 0, static_cast<u64>(codigo));
    if (codigo == 200) {
        detalle = TR("Reporte enviado. Gracias: el equipo de OQB lo revisa y, si dejaste tu @, te escribe por Telegram.");
        R_SUCCEED();
    }
    if (codigo == 429) detalle = TR("Se enviaron muchos reportes seguidos. Espera unos minutos y vuelve a intentarlo.");
    else if (codigo == 403) detalle = TR("Este equipo no puede enviar reportes.");
    else {
        char t[160];
        std::snprintf(t, sizeof(t), TR("OQB respondió con un error (%ld). Prueba de nuevo más tarde."), codigo);
        detalle = t;
    }
    return nexus::Unavailable;
}

} // namespace sphaira::nexusapp::diag
