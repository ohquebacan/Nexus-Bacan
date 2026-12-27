/*
 * Copyright (c) Atmosphère-NX
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <stratosphere.hpp>
#include <atomic>
#include "fatal_oqb_sondeo.hpp"

namespace ams::fatal::srv::oqb {

    namespace {

        constexpr u64 MenuHome     = 0x0100000000001000ul;
        constexpr u64 Album        = 0x010000000000100Dul;
        constexpr u64 RelojOverclock = 0x00FF0000636C6BFFul;

        constexpr TimeSpan Limite = TimeSpan::FromMilliSeconds(2500);

        enum Grupo : u32 {
            Grupo_Hekate     = (1 << 0),
            Grupo_Home       = (1 << 1),
            Grupo_Contenido  = (1 << 2),
            Grupo_Sysmodules = (1 << 3),
            Grupo_Fallos     = (1 << 4),
            Grupo_Programa   = (1 << 5),
            Grupo_App        = (1 << 6),
        };

        /* Lo llena el hilo que lee la SD. Un grupo solo se lee cuando su bit ya está puesto,
           y el hilo no lo vuelve a tocar después: así se puede cortar la espera en
           cualquier momento sin leer un dato a medias. */
        constinit Hallazgos g_hallazgos = {};
        constinit std::atomic<u32> g_grupos = 0;
        constinit std::atomic<bool> g_cortar = false;

        void Publicar(Grupo grupo) {
            g_grupos.fetch_or(grupo, std::memory_order_release);
        }

        constinit char g_texto[0x1000] = {};
        constinit fs::DirectoryEntry g_entradas[4] = {};

        bool HayCarpeta(const char *ruta) {
            bool hay = false;
            return R_SUCCEEDED(fs::HasDirectory(std::addressof(hay), ruta)) && hay;
        }

        bool HayArchivo(const char *ruta) {
            bool hay = false;
            return R_SUCCEEDED(fs::HasFile(std::addressof(hay), ruta)) && hay;
        }

        /* Lee el principio de un archivo de texto en g_texto. */
        bool LeerTexto(const char *ruta) {
            fs::FileHandle f;
            if (R_FAILED(fs::OpenFile(std::addressof(f), ruta, fs::OpenMode_Read))) {
                return false;
            }
            ON_SCOPE_EXIT { fs::CloseFile(f); };

            size_t leido = 0;
            if (R_FAILED(fs::ReadFile(std::addressof(leido), f, 0, g_texto, sizeof(g_texto) - 1))) {
                return false;
            }
            g_texto[leido] = '\0';
            return true;
        }

        template<typename F>
        bool Recorrer(const char *ruta, fs::OpenDirectoryMode modo, F f) {
            fs::DirectoryHandle dir;
            if (R_FAILED(fs::OpenDirectory(std::addressof(dir), ruta, modo))) {
                return false;
            }
            ON_SCOPE_EXIT { fs::CloseDirectory(dir); };

            s64 n = 0;
            while (!g_cortar && R_SUCCEEDED(fs::ReadDirectory(std::addressof(n), g_entradas, dir, util::size(g_entradas))) && n > 0) {
                for (s64 i = 0; i < n; ++i) {
                    f(g_entradas[i].name);
                }
            }
            return !g_cortar;
        }

        /* contents, y las carpetas de un solo lado que usan los temas. */
        constexpr const char *Contenidos[] = { "contents", "contents_emummc", "contents_sysmmc" };

        bool LadoActivo(u32 i, const Hallazgos &h) {
            return i == 0 || !h.emunand_vista || h.emunand == (i == 1);
        }

        s32 Cifra(char c) {
            return (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        }

        bool LeerPrograma(const char *s, u64 &out) {
            out = 0;
            for (u32 i = 0; i < 16; ++i) {
                const s32 c = Cifra(s[i]);
                if (c < 0) {
                    return false;
                }
                out = (out << 4) | static_cast<u64>(c);
            }
            return true;
        }

        /* Modo de prueba para mostrar la pantalla sin un fallo real. La app
           OQB-PruebaError deja en este archivo el programa a simular: 16 cifras hex y,
           opcional, un nombre. Solo se obedece si el error lo lanzó el homebrew (el
           Álbum o un forwarder), y el archivo se borra al leerlo para que no quede
           pegado al siguiente error de verdad. */
        constexpr const char RutaPrueba[] = "sdmc:/atmosphere/config/oqb-prueba-error.txt";

        bool EsHomebrew(u64 id) {
            return id == Album || (id >> 56) == 0x05;
        }

        void RevisarPrueba(u64 lanzador, Hallazgos &h) {
            if (EsHomebrew(lanzador) && LeerTexto(RutaPrueba)) {
                R_DISCARD(fs::DeleteFile(RutaPrueba));

                u64 id;
                if (LeerPrograma(g_texto, id)) {
                    size_t n = 0;
                    if (g_texto[16] != '\0') {
                        for (const char *p = g_texto + 17; *p != '\0' && *p != '\n' && *p != '\r' && n + 1 < sizeof(h.nombre_prueba); ++p) {
                            h.nombre_prueba[n++] = *p;
                        }
                    }
                    h.nombre_prueba[n] = '\0';
                    h.program_id = id;
                    h.es_prueba  = true;
                    if (EsHomebrew(id)) {
                        util::SNPrintf(h.nombre_app, sizeof(h.nombre_app), "%s", h.nombre_prueba);
                    }
                }
            }
            Publicar(Grupo_Programa);
        }

        /* Nombre de la app de homebrew que cayó. Cuando el fallo viene de creport, su
           informe ya está en crash_reports (lo guarda antes de llamar a fatal), y la línea
           del PC dice en qué módulo estaba: "PC: 0000003feeca74 (tinfoil + 0x2eca74)".
           Solo se usa si la dirección coincide con el PC de este fallo, así nunca se toma
           el nombre de una caída anterior. */
        bool LeerNombreApp(u64 programa, u64 pc, char *nombre, size_t nombre_len) {
            char sufijo[32];
            util::SNPrintf(sufijo, sizeof(sufijo), "_%016lx.log", programa);

            /* El informe más nuevo de este programa: el nombre empieza con la fecha. */
            char mejor[0x40] = {};
            if (!Recorrer("sdmc:/atmosphere/crash_reports", fs::OpenDirectoryMode_File, [&](const char *e) {
                    const size_t len = std::strlen(e), sufijo_len = std::strlen(sufijo);
                    if (len > sufijo_len && len < sizeof(mejor) && std::strcmp(e + len - sufijo_len, sufijo) == 0 && std::strcmp(e, mejor) > 0) {
                        util::SNPrintf(mejor, sizeof(mejor), "%s", e);
                    }
                }) || mejor[0] == '\0')
            {
                return false;
            }

            char ruta[0x80];
            util::SNPrintf(ruta, sizeof(ruta), "sdmc:/atmosphere/crash_reports/%s", mejor);
            if (!LeerTexto(ruta)) {
                return false;
            }

            const char *hilo  = std::strstr(g_texto, "Crashed Thread Info:");
            const char *linea = hilo != nullptr ? std::strstr(hilo, "PC:") : nullptr;
            if (linea == nullptr) {
                return false;
            }
            for (linea += 3; *linea == ' '; ++linea) { /* ... */ }

            u64 direccion = 0;
            for (; Cifra(*linea) >= 0; ++linea) {
                direccion = (direccion << 4) | static_cast<u64>(Cifra(*linea));
            }
            if (direccion != pc) {
                return false;
            }

            /* "(tinfoil + 0x...)": los módulos sin nombre salen como "([f35b0f5b] + ...)". */
            const char *abre = std::strchr(linea, '(');
            if (abre == nullptr || abre[1] == '[') {
                return false;
            }
            size_t n = 0;
            for (++abre; *abre != '\0' && *abre != ' ' && *abre != ')' && *abre != '\n' && n + 1 < nombre_len; ++abre) {
                nombre[n++] = *abre;
            }
            nombre[n] = '\0';
            return n > 0;
        }

        void RevisarApp(u64 pc, Hallazgos &h) {
            if (!h.es_prueba && pc != 0 && EsHomebrew(h.program_id) && !LeerNombreApp(h.program_id, pc, h.nombre_app, sizeof(h.nombre_app))) {
                h.nombre_app[0] = '\0';
            }
            Publicar(Grupo_App);
        }

        void RevisarHekate(Hallazgos &h) {
            h.rescate      = HayArchivo("sdmc:/bootloader/payloads/OQB-Rescate.bin");
            h.limpiar_tema = HayArchivo("sdmc:/bootloader/payloads/OQB-LimpiaTema.bin");
            if (LeerTexto("sdmc:/bootloader/nyx.ini")) {
                const char *idioma = std::strstr(g_texto, "oqblang=");
                h.idioma_hekate  = idioma != nullptr && idioma[8] >= '0' && idioma[8] <= '2' ? idioma[8] - '0' : 0;
                h.inicio_clasico = std::strstr(g_texto, "oqbclassic=1") != nullptr;
            }
            Publicar(Grupo_Hekate);
        }

        /* Las mismas señales que usa Rescate para «Quitar el tema». */
        void RevisarHome(Hallazgos &h) {
            char ruta[0x80];
            for (u32 i = 0; i < util::size(Contenidos); ++i) {
                if (!LadoActivo(i, h)) {
                    continue;
                }
                for (const char *pieza : { "0100000000001000/romfs", "0100000000001013/romfs/lyt", "0100000000001007/romfs/lyt" }) {
                    util::SNPrintf(ruta, sizeof(ruta), "sdmc:/atmosphere/%s/%s", Contenidos[i], pieza);
                    h.tema = h.tema || HayCarpeta(ruta);
                }
                util::SNPrintf(ruta, sizeof(ruta), "sdmc:/atmosphere/%s/%016lX/exefs.nsp", Contenidos[i], MenuHome);
                h.menu = h.menu || HayArchivo(ruta);
            }
            Publicar(Grupo_Home);
        }

        void RevisarContenido(u64 id, Hallazgos &h) {
            char base[0x60], ruta[0x80];
            util::SNPrintf(base, sizeof(base), "sdmc:/atmosphere/contents/%016lX", id);

            for (const char *carpeta : { "romfs", "exefs" }) {
                util::SNPrintf(ruta, sizeof(ruta), "%s/%s", base, carpeta);
                h.mods = h.mods || HayCarpeta(ruta);
            }
            for (const char *archivo : { "romfs.bin", "exefs.nsp" }) {
                util::SNPrintf(ruta, sizeof(ruta), "%s/%s", base, archivo);
                h.mods = h.mods || HayArchivo(ruta);
            }
            util::SNPrintf(ruta, sizeof(ruta), "%s/cheats", base);
            h.cheats = HayCarpeta(ruta);
            util::SNPrintf(ruta, sizeof(ruta), "%s/flags/boot2.flag", base);
            h.boot2 = HayArchivo(ruta);

            /* El mismo programa que sys-clk, pero en los packs con overclock es Horizon OC. */
            util::SNPrintf(ruta, sizeof(ruta), "%s/toolbox.json", base);
            if (id == RelojOverclock && HayCarpeta("sdmc:/config/horizon-oc")) {
                util::SNPrintf(h.nombre, sizeof(h.nombre), "Horizon OC");
            } else if (LeerTexto(ruta)) {
                const char *p = std::strstr(g_texto, "\"name\"");
                p = p != nullptr ? std::strchr(p + 6, ':') : nullptr;
                p = p != nullptr ? std::strchr(p, '"') : nullptr;
                if (p != nullptr) {
                    size_t n = 0;
                    for (++p; *p != '\0' && *p != '"' && *p != '\n' && *p != '\\' && n + 1 < sizeof(h.nombre); ++p) {
                        h.nombre[n++] = *p;
                    }
                    /* Sin partir una letra con tilde a la mitad. */
                    while (n > 0 && *p != '"' && (static_cast<u8>(h.nombre[n - 1]) & 0x80)) {
                        --n;
                    }
                    h.nombre[n] = '\0';
                }
            }
            Publicar(Grupo_Contenido);
        }

        void RevisarSysmodules(Hallazgos &h) {
            u32 n = 0;
            if (Recorrer("sdmc:/atmosphere/contents", fs::OpenDirectoryMode_Directory, [&](const char *nombre) {
                    u64 id;
                    char ruta[0x80];
                    if (!g_cortar && std::strlen(nombre) == 16 && LeerPrograma(nombre, id)) {
                        util::SNPrintf(ruta, sizeof(ruta), "sdmc:/atmosphere/contents/%s/flags/boot2.flag", nombre);
                        n += HayArchivo(ruta) ? 1 : 0;
                    }
                }) && !g_cortar)
            {
                h.sysmodules = n;
                Publicar(Grupo_Sysmodules);
            }
        }

        /* Cuántas veces ha fallado este programa. Cada informe se llama «fecha_programa.log».
           Sin reloj (fallos muy tempranos) la fecha son los ticks desde que encendió: esos
           cuentan en el total, pero no en los de hoy ni en los de la semana. */
        void RevisarFallos(u64 id, Hallazgos &h) {
            constexpr u64 FechaMinima = 1'500'000'000ul;
            constexpr u64 Dia = 24 * 60 * 60;

            u32 en_24h = 0, en_7d = 0, total = 0;
            u64 ultimo = 0;
            /* Dos vueltas: primero la fecha del más nuevo (este), después cuántos hay cerca. */
            for (u32 vuelta = 0; vuelta < 2; ++vuelta) {
                bool alguna = false;
                for (const char *carpeta : { "sdmc:/atmosphere/crash_reports", "sdmc:/atmosphere/fatal_reports" }) {
                    alguna |= Recorrer(carpeta, fs::OpenDirectoryMode_File, [&](const char *nombre) {
                        u64 fecha = 0, programa = 0;
                        const char *p = nombre;
                        for (; *p >= '0' && *p <= '9'; ++p) {
                            fecha = fecha * 10 + static_cast<u64>(*p - '0');
                        }
                        if (*p != '_' || p == nombre || std::strlen(p) != 1 + 16 + 4 || std::strcmp(p + 17, ".log") != 0 || !LeerPrograma(p + 1, programa) || programa != id) {
                            return;
                        }
                        if (vuelta == 0) {
                            ++total;
                            ultimo = std::max(ultimo, fecha);
                        } else if (fecha >= FechaMinima && ultimo >= FechaMinima) {
                            en_24h += (ultimo - fecha <= Dia) ? 1 : 0;
                            en_7d  += (ultimo - fecha <= 7 * Dia) ? 1 : 0;
                        }
                    });
                    if (g_cortar) {
                        return;
                    }
                }
                if (!alguna) {
                    return;
                }
            }
            if (total == 0) {
                return;
            }
            h.en_24h = en_24h;
            h.en_7d  = en_7d;
            h.total  = total;
            Publicar(Grupo_Fallos);
        }

        /* Hilo que lee la SD. */
        alignas(os::MemoryPageSize) constinit u8 g_pila[0x3000] = {};
        constinit os::ThreadType g_hilo = {};
        constinit Peticion g_peticion = {};
        os::Event g_listo(os::EventClearMode_ManualClear);

        void Hilo(void *) {
            RevisarSd(g_peticion);
            g_listo.Signal();
        }

    }

    void RevisarSd(const Peticion &peticion) {
        Hallazgos &h = g_hallazgos;

        /* De lo que más cambia el mensaje a lo que menos. */
        h.program_id = peticion.program_id;
        RevisarPrueba(peticion.lanzador, h);
        RevisarHekate(h);
        RevisarHome(h);
        RevisarContenido(h.program_id, h);
        RevisarApp(peticion.pc, h);
        RevisarSysmodules(h);

        /* El informe de este fallo también cuenta: se espera a que termine de escribirse. */
        if (peticion.informe != nullptr) {
            peticion.informe->TimedWait(TimeSpan::FromSeconds(1));
        }
        RevisarFallos(h.program_id, h);
    }

    void Sondear(const Peticion &peticion, Hallazgos &out) {
        /* Esto no depende de la SD. */
        g_hallazgos.encendida_s = static_cast<u32>(os::GetSystemTick().ToTimeSpan().GetSeconds());
        u64 emummc = 0;
        if (R_SUCCEEDED(spl::impl::GetConfig(std::addressof(emummc), spl::ConfigItem::ExosphereEmummcType))) {
            g_hallazgos.emunand_vista = true;
            g_hallazgos.emunand       = emummc != 0;
        }

        g_peticion = peticion;
        if (R_SUCCEEDED(os::CreateThread(std::addressof(g_hilo), Hilo, nullptr, g_pila, sizeof(g_pila), AMS_GET_SYSTEM_THREAD_PRIORITY(fatalsrv, FatalTaskThread), 3))) {
            os::SetThreadNamePointer(std::addressof(g_hilo), AMS_GET_SYSTEM_THREAD_NAME(fatalsrv, FatalTaskThread));
            os::StartThread(std::addressof(g_hilo));
            g_listo.TimedWait(Limite);
            g_cortar = true;
        }

        /* Solo lo que ya está completo. */
        const u32 grupos = g_grupos.load(std::memory_order_acquire);
        out = {};
        out.program_id    = peticion.program_id;
        out.encendida_s   = g_hallazgos.encendida_s;
        out.emunand_vista = g_hallazgos.emunand_vista;
        out.emunand       = g_hallazgos.emunand;
        if (grupos & Grupo_Programa) {
            out.program_id = g_hallazgos.program_id;
            out.es_prueba  = g_hallazgos.es_prueba;
            std::memcpy(out.nombre_prueba, g_hallazgos.nombre_prueba, sizeof(out.nombre_prueba));
        }
        if (grupos & Grupo_App) {
            std::memcpy(out.nombre_app, g_hallazgos.nombre_app, sizeof(out.nombre_app));
        }
        if (grupos & Grupo_Hekate) {
            out.hekate_visto   = true;
            out.rescate        = g_hallazgos.rescate;
            out.limpiar_tema   = g_hallazgos.limpiar_tema;
            out.inicio_clasico = g_hallazgos.inicio_clasico;
            out.idioma_hekate  = g_hallazgos.idioma_hekate;
        }
        if (grupos & Grupo_Home) {
            out.home_visto = true;
            out.tema       = g_hallazgos.tema;
            out.menu       = g_hallazgos.menu;
        }
        if (grupos & Grupo_Contenido) {
            out.contenido_visto = true;
            out.mods            = g_hallazgos.mods;
            out.cheats          = g_hallazgos.cheats;
            out.boot2           = g_hallazgos.boot2;
            std::memcpy(out.nombre, g_hallazgos.nombre, sizeof(out.nombre));
        }
        if (grupos & Grupo_Sysmodules) {
            out.sysmodules_vistos = true;
            out.sysmodules        = g_hallazgos.sysmodules;
        }
        if (grupos & Grupo_Fallos) {
            out.fallos_vistos = true;
            out.en_24h        = g_hallazgos.en_24h;
            out.en_7d         = g_hallazgos.en_7d;
            out.total         = g_hallazgos.total;
        }
    }

}
