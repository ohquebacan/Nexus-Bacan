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
int Consultar(Status &st, Space &sp, std::string &estado, std::string &formato) {
    st = {}; sp = {}; estado.clear(); formato.clear();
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
    }
    std::fclose(f);
    if (st.mounted && st.ready) st.state = 4;
    return enabled ? 1 : 0;
}

// Nexus está activo si system_settings.ini trae las dos líneas del USB en
// [atmosphere] (la misma regla que usa OQB Updater). Al instalar o actualizar un
// pack se pone el Atmosphère del pack sin esas líneas, pero el archivo de estado
// del USB se queda en la SD con lo último que escribió Nexus: sin esta revisión el
// overlay mostraba ese estado viejo como si siguiera andando.
constexpr const char *IniAtmosphere = "sdmc:/atmosphere/config/system_settings.ini";

std::string Recortar(const char *s) {
    std::string t = s;
    const auto a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = t.find_last_not_of(" \t\r\n");
    return t.substr(a, b - a + 1);
}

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

// Texto de varios renglones (tres como máximo) debajo de los botones: los avisos
// largos no caben como valor de un ListItem y se dibujaban encima del nombre.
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
        u16 y = this->getY() + 24;
        for (const auto &l : m_lineas) { r->drawString(l.c_str(), false, this->getX() + 13, y, 15, tsl::gfx::Renderer::a(tsl::style::color::ColorText)); y += 20; }
    }
    void layout(u16, u16, u16, u16) override { this->setBoundaries(this->getX(), this->getY(), this->getWidth(), 80); }
    tsl::elm::Element *requestFocus(tsl::elm::Element *, tsl::FocusDirection) override { return nullptr; }
private:
    std::vector<std::string> m_lineas;
};

constexpr const char *NotaNormal = "Cierra el juego antes de expulsar.\nPara usarlo otra vez: «Volver a conectar»\no sácalo y vuelve a ponerlo.";

std::string Gb(u64 bytes) { char b[32]; std::snprintf(b, sizeof(b), "%.1f", double(bytes) / (1024.0 * 1024 * 1024)); return b; }

class Panel : public tsl::Gui {
    tsl::elm::ListItem *m_estado{}, *m_espacio{}, *m_expulsar{}, *m_volver{};
    Nota *m_nota{};
    Status m_st{}; Space m_sp{};
    u64 m_ultima{}, m_nonce{}; u32 m_accion{}; u64 m_desde{}, m_listo{}; bool m_ocultar{}; u64 m_nonce_volver{}, m_desde_volver{};
    bool m_activo = true, m_avisado{};
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Nexus Bacán", "USB · OH! QUÉ BACÁN");
        auto *list = new tsl::elm::List();
        list->addItem(new tsl::elm::CategoryHeader("Tu USB"));
        m_estado = new tsl::elm::ListItem("Estado", "...");
        m_espacio = new tsl::elm::ListItem("Libre", "...");
        list->addItem(m_estado);
        list->addItem(m_espacio);
        list->addItem(new tsl::elm::CategoryHeader("Antes de desconectarlo"));
        m_expulsar = new tsl::elm::ListItem("Expulsar con seguridad");
        m_expulsar->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (!m_activo) { m_expulsar->setValue("Desactivado"); return true; }
            if (!(m_st.mounted && m_st.ready)) { m_expulsar->setValue("No hay USB"); return true; }
            m_nota->setText(NotaNormal);
            // Con el overlay abierto Nexus no termina de expulsar: se pide y se cierra el
            // overlay; la notificación de Nexus avisa cuando ya se puede sacar.
            if (PedirExpulsion(nexus_eject::Eject, m_st.generation, m_nonce)) { m_accion = nexus_eject::Eject; m_desde = AhoraMs(); m_ocultar = true; m_expulsar->setValue("Expulsando..."); }
            else m_expulsar->setValue("No se pudo pedir");
            return true;
        });
        list->addItem(m_expulsar);
        // Monta otra vez un USB expulsado sin sacarlo (útil en el dock).
        m_volver = new tsl::elm::ListItem("Volver a conectar el USB");
        m_volver->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (!m_activo) { m_volver->setValue("Desactivado"); return true; }
            if (m_st.mounted && m_st.ready) { m_volver->setValue("Ya está conectado"); return true; }
            nexus_eject::Snapshot ej{};
            if (!LeerEstadoExpulsion(ej)) { m_volver->setValue("No se pudo pedir"); return true; }
            if (ej.phase != 3) { m_volver->setValue("No se puede"); m_nota->setText("Para volver a conectarlo, sácalo\ny vuelve a ponerlo."); return true; }
            if (PedirExpulsion(nexus_eject::Resume, ej.generation, m_nonce_volver)) { m_desde_volver = AhoraMs(); m_volver->setValue("Conectando..."); }
            else m_volver->setValue("No se pudo pedir");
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
            m_estado->setValue("Desactivado");
            m_espacio->setValue("-");
            if (!m_avisado) { m_nota->setText(NotaDesactivado); m_avisado = true; }
            return;
        }
        if (m_avisado) { m_nota->setText(NotaNormal); m_avisado = false; m_expulsar->setValue(""); m_volver->setValue(""); }
        std::string estado, formato;
        if (m_listo && ahora - m_listo < 20000) {}
        else if (!Consultar(m_st, m_sp, estado, formato)) {
            m_estado->setValue("Apagado");
            m_espacio->setValue("-");
        } else if (m_st.mounted && m_st.ready) {
            std::string fs = formato == "exfat" ? "exFAT" : formato == "fat32" ? "FAT32" : formato;
            m_estado->setValue(fs.empty() || fs == "unknown" ? "Conectado" : "Conectado · " + fs);
            m_espacio->setValue(m_sp.total ? Gb(m_sp.free) + " de " + Gb(m_sp.total) + " GB" : "-");
        } else {
            nexus_eject::Snapshot ej{};
            const bool expulsado = LeerEstadoExpulsion(ej) && ej.phase == 3 && !ej.ready;
            m_estado->setValue(expulsado ? "Expulsado" : estado == "waiting_for_device" ? "Sin conectar" : "Revisando...");
            m_espacio->setValue("-");
        }
        // Respuesta al pedido de expulsar: se ve aquí mismo, sin cerrar el overlay.
        if (m_nonce) {
            nexus_eject::Snapshot ej{};
            if (LeerEstadoExpulsion(ej) && ej.ack == m_nonce) {
                if (ej.ack_result) { m_expulsar->setValue("En uso"); m_nota->setText(MotivoEnUso(m_nonce)); m_nonce = 0; m_ocultar = false; }
                else if (ej.phase == 4) { m_expulsar->setValue("No se pudo"); m_nota->setText("No se pudo expulsar: el USB sigue\nconectado. Vuelve a intentar."); m_nonce = 0; }
                else if (ej.phase == 3 && !ej.ready) {
                    m_expulsar->setValue("Ya puedes sacarlo");
                    m_estado->setValue("Expulsado");
                    m_espacio->setValue("-");
                    m_nonce = 0; m_listo = ahora; m_ocultar = false;
                }
            } else if (ahora - m_desde > 30000) {
                m_expulsar->setValue("Sin respuesta");
                m_nota->setText("No hubo respuesta. Vuelve a intentar\nen unos segundos.");
                m_nonce = 0;
            }
        }
        if (m_nonce_volver) {
            nexus_eject::Snapshot ej{};
            if (LeerEstadoExpulsion(ej) && ej.ack == m_nonce_volver) {
                m_volver->setValue(ej.ack_result ? "No se pudo" : "Montando...");
                if (ej.ack_result) m_nota->setText("No se pudo volver a conectar:\nsácalo y vuelve a ponerlo.");
                m_nonce_volver = 0; m_listo = 0;
            } else if (ahora - m_desde_volver > 15000) { m_volver->setValue("Sin respuesta"); m_nota->setText("No hubo respuesta. Vuelve a intentar\nen unos segundos."); m_nonce_volver = 0; }
        } else if (m_st.mounted && m_st.ready && m_volver) {
            m_volver->setValue("");
        }
        if (false) {
        } else if (m_listo && ahora - m_listo > 20000) {
            m_expulsar->setValue(""); m_listo = 0;
        }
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
