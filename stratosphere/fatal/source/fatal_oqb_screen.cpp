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
#include "fatal_oqb_screen.hpp"
#include "fatal_oqb_qr.hpp"
#include "fatal_font.hpp"

namespace ams::fatal::srv::oqb {

    namespace {

        #include "fatal_oqb_logo.inc"

        constexpr u32 Ancho = 1280;
        constexpr u32 Alto  = 720;

        constexpr u16 Rgb(u32 r, u32 g, u32 b) {
            return static_cast<u16>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        }

        /* Gris muy oscuro: casi negro en la OLED sin verse apagado en las LCD. */
        constexpr u16 Fondo  = Rgb(22, 22, 24);
        constexpr u16 Blanco = Rgb(235, 235, 235);
        constexpr u16 Tenue  = Rgb(140, 140, 145);
        constexpr u16 Linea  = Rgb(62, 62, 66);
        constexpr u16 Panel  = Rgb(32, 32, 36);
        constexpr u16 Ambar  = Rgb(244, 184, 84);
        constexpr u16 Papel  = Rgb(255, 255, 255);
        constexpr u16 Tinta  = Rgb(0, 0, 0);

        u16 *g_fb = nullptr;
        u32 (*g_offset)(u32, u32) = nullptr;

        u16 Mezclar(u16 color, u16 fondo, u32 alfa) {
            const u32 cr = (color >> 11) & 0x1F, cg = (color >> 5) & 0x3F, cb = color & 0x1F;
            const u32 fr = (fondo >> 11) & 0x1F, fg = (fondo >> 5) & 0x3F, fb = fondo & 0x1F;
            const u32 r = (cr * alfa + fr * (255 - alfa)) / 255;
            const u32 g = (cg * alfa + fg * (255 - alfa)) / 255;
            const u32 b = (cb * alfa + fb * (255 - alfa)) / 255;
            return static_cast<u16>((r << 11) | (g << 5) | b);
        }

        void Pixel(s32 x, s32 y, u16 color, u32 alfa = 255) {
            if (x < 0 || y < 0 || x >= static_cast<s32>(Ancho) || y >= static_cast<s32>(Alto) || alfa == 0) {
                return;
            }
            u16 *p = g_fb + g_offset(x, y);
            *p = (alfa >= 255) ? color : Mezclar(color, *p, alfa);
        }

        void Rect(s32 x0, s32 y0, s32 x1, s32 y1, u16 color) {
            for (s32 y = y0; y < y1; ++y) {
                for (s32 x = x0; x < x1; ++x) {
                    Pixel(x, y, color);
                }
            }
        }

        /* Formas con borde suavizado: 4x4 muestras por pixel. */
        template<typename F>
        void Forma(s32 x0, s32 y0, s32 x1, s32 y1, u16 color, F dentro) {
            for (s32 y = y0; y < y1; ++y) {
                for (s32 x = x0; x < x1; ++x) {
                    u32 n = 0;
                    for (u32 sy = 0; sy < 4; ++sy) {
                        for (u32 sx = 0; sx < 4; ++sx) {
                            if (dentro(x + (sx + 0.5f) / 4.0f, y + (sy + 0.5f) / 4.0f)) {
                                ++n;
                            }
                        }
                    }
                    Pixel(x, y, color, n * 255 / 16);
                }
            }
        }

        void Circulo(float cx, float cy, float r, u16 color) {
            Forma(cx - r - 1, cy - r - 1, cx + r + 2, cy + r + 2, color, [=](float x, float y) {
                return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
            });
        }

        void Segmento(float ax, float ay, float bx, float by, float grosor, u16 color) {
            const float minx = (ax < bx ? ax : bx) - grosor, maxx = (ax < bx ? bx : ax) + grosor;
            const float miny = (ay < by ? ay : by) - grosor, maxy = (ay < by ? by : ay) + grosor;
            Forma(minx, miny, maxx + 1, maxy + 1, color, [=](float x, float y) {
                const float dx = bx - ax, dy = by - ay;
                float t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
                t = t < 0 ? 0 : (t > 1 ? 1 : t);
                const float px = ax + t * dx - x, py = ay + t * dy - y;
                return px * px + py * py <= (grosor / 2) * (grosor / 2);
            });
        }

        void RectRedondeado(float x0, float y0, float x1, float y1, float radio, u16 color) {
            Forma(x0, y0, x1 + 1, y1 + 1, color, [=](float x, float y) {
                if (x < x0 || x > x1 || y < y0 || y > y1) {
                    return false;
                }
                const float cx = x < x0 + radio ? x0 + radio : (x > x1 - radio ? x1 - radio : x);
                const float cy = y < y0 + radio ? y0 + radio : (y > y1 - radio ? y1 - radio : y);
                return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= radio * radio;
            });
        }

        /* Texto con la esquina superior izquierda en (x, y), como en los mockups. */
        void Texto(u32 x, u32 y, float tam, u16 color, const char *s, bool negrita = false) {
            font::SetFontSizeEm(tam);
            font::SetFontColor(color);
            const u32 base = y + font::GetAscentPixels();
            font::SetPosition(x, base);
            font::Print(s);
            if (negrita) {
                font::SetPosition(x + 1, base);
                font::Print(s);
            }
        }

        u32 AnchoTexto(float tam, const char *s) {
            font::SetFontSizeEm(tam);
            return font::MeasureString(s);
        }

        /* Escribe un párrafo partido en líneas de como mucho `ancho` px. Devuelve la y siguiente. */
        u32 Parrafo(u32 x, u32 y, u32 ancho, float tam, u32 alto_linea, u16 color, const char *s) {
            char linea[256] = {};
            char prueba[256];
            size_t i = 0;
            const size_t len = std::strlen(s);
            while (i < len) {
                /* Siguiente palabra. Una ruta como «Ultrahand › Sysmodules» no se parte. */
                constexpr const char Flecha[] = " \u203a ";
                constexpr size_t FlechaLargo = sizeof(Flecha) - 1;
                size_t fin = i;
                while (fin < len && s[fin] != ' ') {
                    ++fin;
                    if (std::strncmp(s + fin, Flecha, FlechaLargo) == 0) {
                        fin += FlechaLargo;
                    }
                }
                const size_t usado = std::strlen(linea);
                util::SNPrintf(prueba, sizeof(prueba), "%s%s%.*s", linea, usado ? " " : "", static_cast<int>(fin - i), s + i);
                if (usado && AnchoTexto(tam, prueba) > ancho) {
                    Texto(x, y, tam, color, linea);
                    y += alto_linea;
                    util::SNPrintf(linea, sizeof(linea), "%.*s", static_cast<int>(fin - i), s + i);
                } else {
                    std::memcpy(linea, prueba, sizeof(linea));
                }
                i = fin + 1;
            }
            if (linea[0]) {
                Texto(x, y, tam, color, linea);
                y += alto_linea;
            }
            return y;
        }

        /* Botón de encendido: círculo con el símbolo de power. */
        u32 BotonPower(u32 x, u32 y, const char *texto) {
            const float cx = x + 15.0f, cy = y + 15.0f;
            Circulo(cx, cy, 15.0f, Blanco);
            Forma(x, y, x + 31, y + 31, Fondo, [=](float px, float py) {
                const float d = (px - cx) * (px - cx) + (py - cy) * (py - cy);
                const bool anillo = d >= 5.0f * 5.0f && d <= 7.0f * 7.0f;
                const bool hueco = (cy - py) > 0 && (px - cx) * (px - cx) < (cy - py) * (cy - py) * 0.5f;
                return anillo && !hueco;
            });
            Segmento(cx, cy - 8.5f, cx, cy - 2.0f, 2.0f, Fondo);
            Texto(x + 40, y + 3, 21, Blanco, texto);
            return x + 40 + AnchoTexto(21, texto) + 48;
        }

        /* Botones de volumen: una pastilla con "−" y "+", como los de la consola. */
        u32 BotonVolumen(u32 x, u32 y, const char *texto) {
            constexpr float W = 56;
            RectRedondeado(x, y, x + W, y + 30, 15, Blanco);
            Segmento(x + W / 2, y + 7, x + W / 2, y + 23, 2, Fondo);
            Segmento(x + 9, y + 15, x + 19, y + 15, 3, Fondo);
            Segmento(x + W - 19, y + 15, x + W - 9, y + 15, 3, Fondo);
            Segmento(x + W - 14, y + 10, x + W - 14, y + 20, 3, Fondo);
            Texto(x + W + 10, y + 3, 21, Blanco, texto);
            return x + W + 10 + AnchoTexto(21, texto) + 48;
        }

        /* ---- Qué falló ---- */

        constexpr u64 MenuHome     = 0x0100000000001000ul;
        constexpr u64 Album        = 0x010000000000100Dul;
        constexpr u64 ProgramaBoot = 0x0100000000000005ul;
        constexpr u64 AmsMitm      = 0x010041544D530000ul;

        constexpr bool EsDelSistema(u64 id) { return (id >> 16) == 0x010000000000ul; }
        constexpr bool EsForwarder(u64 id)  { return (id >> 56) == 0x05; }
        constexpr bool EsJuego(u64 id)      { return (id >> 56) == 0x01 && !EsDelSistema(id); }

        const SysmoduleConocido *BuscarSysmodule(u64 id) {
            for (const auto &s : Sysmodules) {
                if (s.id == id) {
                    return std::addressof(s);
                }
            }
            return nullptr;
        }

        const ProgramaConocido *BuscarPrograma(u64 id) {
            for (const auto &p : Programas) {
                if (p.id == id) {
                    return std::addressof(p);
                }
            }
            return nullptr;
        }

        Fallo PorCodigo(u32 modulo, u32 desc) {
            constexpr auto Unir = [](u32 m, u32 d) { return m * 10000 + d; };
            const u32 codigo = Unir(modulo, desc);
            for (const auto &r : Codigos) {
                if (codigo >= Unir(r.modulo_desde, r.desc_desde) && codigo <= Unir(r.modulo_hasta, r.desc_hasta)) {
                    return r.fallo;
                }
            }
            return Fallo_Ninguno;
        }

        /* ---- Los textos ----
           Cada caso dice qué pasó, la causa probable y cuándo descartarla, y pasos que se
           puedan hacer desde esta pantalla. Español si la consola está en español (es,
           es-419); inglés en cualquier otro idioma. */

        bool g_ingles = false;
        Mensaje *g_msg = nullptr;

        const char *T(const char *es, const char *en) {
            return g_ingles ? en : es;
        }

        template<size_t N, typename... Args>
        void Formar(char (&out)[N], const char *fmt, Args... args) {
            if constexpr (sizeof...(args) == 0) {
                util::SNPrintf(out, N, "%s", fmt);
            } else {
                util::SNPrintf(out, N, fmt, args...);
            }
        }

        template<typename... Args> NOINLINE void Titulo(const char *fmt, Args... args)  { Formar(g_msg->titulo, fmt, args...); }
        template<typename... Args> NOINLINE void QuePaso(const char *fmt, Args... args) { Formar(g_msg->que_paso, fmt, args...); }
        template<typename... Args> NOINLINE void Paso(const char *fmt, Args... args) {
            if (g_msg->num_pasos < util::size(g_msg->pasos)) {
                Formar(g_msg->pasos[g_msg->num_pasos++], fmt, args...);
            }
        }
        template<typename... Args> NOINLINE void Dato(bool pista, const char *nombre, const char *fmt, Args... args) {
            if (g_msg->num_datos < util::size(g_msg->datos)) {
                auto &d = g_msg->datos[g_msg->num_datos++];
                d.nombre = nombre;
                d.pista  = pista;
                Formar(d.valor, fmt, args...);
            }
        }

        const char *SiNo(bool v) { return v ? T("Sí", "Yes") : "No"; }

        /* Pasos que se repiten. */
        void PasoReiniciar() { Paso(T("Pulsa POWER para reiniciar.", "Press POWER to restart.")); }
        void PasoPack()      { Paso(T("Si se repite, instala el HATS PACK otra vez desde OQB Updater PC.", "If it happens again, install the HATS PACK again with OQB Updater PC.")); }
        void PasoRevision()  { Paso(T("Si se repite en STOCK y sin homebrew, es probable que sea una pieza de la consola: llévala a revisión.", "If it also happens in STOCK with no homebrew, it is probably a hardware part: have the console checked.")); }
        void PasoActualizarApp() { Paso(T("Actualízala en OQB Updater › Apps.", "Update it in OQB Updater › Apps.")); }

        void PasoHekate() {
            Paso(T("Pulsa un botón de volumen (− o +) para abrir Hekate.", "Press a volume button (− or +) to open Hekate."));
        }

        void PasoArrancar(const Hallazgos &h) {
            if (h.emunand_vista && h.emunand) {
                Paso(T("Vuelve a Hekate y arranca tu emuNAND.", "Go back to Hekate and boot your emuNAND."));
            } else {
                Paso(T("Vuelve a Hekate y arranca la consola.", "Go back to Hekate and boot the console."));
            }
        }

        /* Los botones se nombran como salen en Hekate, que puede estar en otro idioma. */
        void PasoRescate(const Hallazgos &h, const char *que_es, const char *que_en) {
            constexpr const char *Boton[] = { "Rescate", "Rescue", "Resgate" };
            const char *que = h.idioma_hekate == 1 ? que_en : que_es;
            if (h.inicio_clasico) {
                Paso(T("Toca «More Configs», abre «RESCATE» y elige «%s».", "Tap «More Configs», open «RESCATE» and choose «%s»."), que);
            } else {
                Paso(T("Toca «%s» y elige «%s».", "Tap «%s» and choose «%s»."), Boton[h.idioma_hekate], que);
            }
        }

        bool SeQuitaDesdeHekate(const Hallazgos &h) { return h.rescate || h.limpiar_tema; }

        void PasosQuitarTema(const Hallazgos &h) {
            if (h.rescate) {
                PasoHekate();
                PasoRescate(h, "Quitar el tema", "Remove the theme");
            } else if (h.limpiar_tema) {
                PasoHekate();
                Paso(h.inicio_clasico ? T("Toca «More Configs» y elige «LIMPIAR TEMA».", "Tap «More Configs» and choose «LIMPIAR TEMA».")
                                      : T("Toca «Limpiar tema», en Acciones.", "Tap «Limpiar tema» (Clean theme), under Acciones."));
                Paso(T("Elige «Borrar el tema» y confirma con «Borrar».", "Choose «Borrar el tema» and confirm with «Borrar»."));
            } else {
                Paso(T("Mantén POWER 12 segundos para apagar la consola y pon la SD en la computadora.", "Hold POWER for 12 seconds to turn the console off and put the SD card in a computer."));
                Paso(T("Borra la carpeta 0100000000001000, que está en atmosphere/contents.", "Delete the folder 0100000000001000, inside atmosphere/contents."));
                Paso(T("Pon la SD otra vez y arranca la consola.", "Put the SD card back and boot the console."));
                return;
            }
            PasoArrancar(h);
        }

        /* Datos que se repiten. */
        void DatoVeces(u64 id, const Hallazgos &h) {
            if (!h.fallos_vistos) {
                return;
            }
            const char *nombre = id == Album ? T("Fallos desde el Álbum", "Crashes from the Album") : T("Veces que falló", "Times it crashed");
            if (h.en_24h > 1) {
                Dato(h.en_24h > 2, nombre, T("%u en 24 horas", "%u in 24 hours"), h.en_24h);
            } else if (h.en_7d > 1) {
                Dato(false, nombre, T("%u en 7 días", "%u in 7 days"), h.en_7d);
            } else if (h.total > 1) {
                Dato(false, nombre, T("%u en total", "%u in total"), h.total);
            } else {
                Dato(false, nombre, T("Primera vez", "First time"));
            }
        }

        void DatoEncendida(const Hallazgos &h, bool pista = false) {
            const char *nombre = T("Encendida hace", "Turned on");
            const u32 s = h.encendida_s, m = s / 60;
            if (s < 60) {
                Dato(pista, nombre, T("%u s", "%u s ago"), s);
            } else if (m < 60) {
                Dato(pista, nombre, T("%u min", "%u min ago"), m);
            } else if (m < 48 * 60) {
                Dato(pista, nombre, T("%u h %u min", "%u h %u min ago"), m / 60, m % 60);
            } else {
                Dato(pista, nombre, T("%u días", "%u days ago"), m / (24 * 60));
            }
        }

        void DatoArranque(const Hallazgos &h) {
            if (h.emunand_vista) {
                Dato(false, T("Arranque", "Booted from"), h.emunand ? "emuNAND" : T("Memoria interna", "Internal storage"));
            }
        }

        void DatoSysmodules(const Hallazgos &h, bool pista = false) {
            if (h.sysmodules_vistos) {
                Dato(pista && h.sysmodules > 0, T("Sysmodules encendidos", "Sysmodules on"), "%u", h.sysmodules);
            }
        }

        void DatosHome(const Hallazgos &h) {
            if (h.home_visto) {
                Dato(h.tema, T("Tema instalado", "Theme installed"), SiNo(h.tema));
                Dato(h.menu, T("Menú alternativo", "Custom menu"), SiNo(h.menu));
            }
        }

        /* ---- Un caso por fallo ---- */

        void RedactarHome(const Hallazgos &h) {
            Titulo(T("Falló el menú HOME", "The HOME Menu crashed"));
            DatosHome(h);

            if (h.home_visto && !h.tema && !h.menu) {
                QuePaso(T("No hay ningún tema ni menú alternativo instalado, así que la causa es otra. Es probable que falten archivos del pack o sean de otra versión.",
                          "There is no theme or custom menu installed, so the cause is something else. Files from the pack are probably missing or from another version."));
                PasoReiniciar();
                PasoPack();
                return;
            }

            const bool aqui = SeQuitaDesdeHekate(h);
            if (!h.home_visto) {
                QuePaso(T("Lo más probable es un tema o un menú alternativo que no es compatible con este firmware. Si no tenías ninguno, la causa es otra.",
                          "It is most likely a theme or a custom menu that isn't compatible with this firmware. If you had neither, the cause is something else."));
            } else if (h.menu) {
                QuePaso(aqui ? T("Tienes otro menú en lugar del menú HOME y es lo más probable. Puedes quitarlo aquí mismo, sin sacar la SD. Si falla igual sin él, la causa es otra.",
                                 "You have a custom menu instead of the HOME Menu and that is most likely it. You can remove it right here, without taking out the SD card. If it still fails without it, the cause is something else.")
                             : T("Tienes otro menú en lugar del menú HOME y es lo más probable. Si falla igual sin él, la causa es otra.",
                                 "You have a custom menu instead of the HOME Menu and that is most likely it. If it still fails without it, the cause is something else."));
            } else {
                QuePaso(aqui ? T("Tienes un tema instalado y es lo más probable. Puedes quitarlo aquí mismo, sin sacar la SD. Si falla igual sin él, la causa es otra.",
                                 "You have a theme installed and that is most likely it. You can remove it right here, without taking out the SD card. If it still fails without it, the cause is something else.")
                             : T("Tienes un tema instalado y es lo más probable. Si falla igual sin él, la causa es otra.",
                                 "You have a theme installed and that is most likely it. If it still fails without it, the cause is something else."));
            }
            PasosQuitarTema(h);
        }

        void RedactarSysmodule(const DatosPantalla &d) {
            const Hallazgos &h = d.h;
            const SysmoduleConocido *s = BuscarSysmodule(d.program_id);
            const char *nombre = h.nombre[0] != '\0' && (s == nullptr || std::strcmp(h.nombre, "Horizon OC") == 0) ? h.nombre
                               : s != nullptr ? s->nombre
                               : d.nombre_proceso != nullptr && d.nombre_proceso[0] != '\0' ? d.nombre_proceso : nullptr;
            const bool al_encender = h.encendida_s < 90 && (!h.contenido_visto || h.boot2);
            const bool del_pack = s != nullptr && s->del_pack;

            if (nombre == nullptr) {
                Titulo(al_encender ? T("Falló un sysmodule al encender", "A sysmodule crashed on startup") : T("Falló un sysmodule", "A sysmodule crashed"));
                nombre = T("el que falla", "the one that fails");
            } else {
                Titulo(al_encender ? T("Falló %s al encender", "%s crashed on startup") : T("Falló %s", "%s crashed"), nombre);
            }

            if (al_encender) {
                QuePaso(T("Se carga solo al encender, así que puede fallar en cada arranque. Es probable que no sea compatible con este firmware. Si falla también sin él, la causa es otra.",
                          "It loads by itself when the console starts, so it can crash on every boot. It is probably not compatible with this firmware. If it still crashes without it, the cause is something else."));
                PasoHekate();
                if (h.rescate) {
                    if (h.inicio_clasico) {
                        Paso(T("Toca «More Configs», abre «RESCATE», entra a «Sysmodules» y apaga %s.", "Tap «More Configs», open «RESCATE», go to «Sysmodules» and turn off %s."), nombre);
                    } else {
                        Paso(T("Toca «%s», entra a «Sysmodules» y apaga %s.", "Tap «%s», go to «Sysmodules» and turn off %s."), h.idioma_hekate == 1 ? "Rescue" : h.idioma_hekate == 2 ? "Resgate" : "Rescate", nombre);
                    }
                } else {
                    Paso(T("Toca «SD al PC» y borra la carpeta atmosphere/contents/%016lX.",
                           "Connect the SD card to a computer and delete the folder atmosphere/contents/%016lX."), d.program_id);
                }
                PasoArrancar(h);
            } else {
                QuePaso(T("Es un sysmodule: un programa que se carga solo al encender. Es probable que esté desactualizado o que no sea compatible con este firmware. Si falla también sin él, la causa es otra.",
                          "It is a sysmodule: a program that loads by itself when the console starts. It is probably outdated or not compatible with this firmware. If it still crashes without it, the cause is something else."));
                PasoReiniciar();
                Paso(T("Si se repite, apágalo en Ultrahand › Sysmodules y reinicia.", "If it happens again, turn it off in Ultrahand › Sysmodules and restart."));
            }
            if (!del_pack) {
                Paso(T("Busca una versión para este firmware antes de volver a usarlo.", "Look for a version made for this firmware before using it again."));
            } else if (al_encender && !h.rescate) {
                Paso(T("Actualiza el HATS PACK para recuperarlo.", "Update the HATS PACK to get it back."));
            } else {
                Paso(T("Actualiza el HATS PACK y vuelve a encenderlo en Ultrahand.", "Update the HATS PACK and turn it back on in Ultrahand."));
            }

            DatoVeces(d.program_id, h);
            DatoEncendida(h, al_encender);
            DatoSysmodules(h);
            DatoArranque(h);
        }

        /* Homebrew: una app abierta desde el Álbum o desde su acceso en el menú HOME. */
        void TituloApp(const DatosPantalla &d, const char *es, const char *en) {
            if (d.h.nombre_app[0] != '\0') {
                Titulo(T("Falló %s", "%s crashed"), d.h.nombre_app);
            } else {
                Titulo(T(es, en));
            }
        }

        void DatosApp(const DatosPantalla &d) {
            if (d.program_id == Album || EsForwarder(d.program_id)) {
                Dato(false, T("Se abrió desde", "Opened from"), d.program_id == Album ? T("El Álbum", "The Album") : T("Un acceso del HOME", "A HOME shortcut"));
            }
        }

        void DatosComunes(const DatosPantalla &d) {
            DatoVeces(d.program_id, d.h);
            DatoEncendida(d.h);
            DatoArranque(d.h);
        }

        void RedactarJuego(const DatosPantalla &d) {
            const Hallazgos &h = d.h;
            Titulo(T("Falló un juego", "A game crashed"));
            if (h.contenido_visto) {
                Dato(h.mods, T("Mods en este juego", "Mods in this game"), SiNo(h.mods));
                Dato(h.cheats && !h.mods, "Cheats", SiNo(h.cheats));
            }
            if (h.contenido_visto && !h.mods && !h.cheats) {
                QuePaso(T("Este juego no tiene mods ni cheats. Es probable que le falte una actualización o que se haya instalado mal. Si fallan todos los juegos, es más probable que sea la tarjeta SD.",
                          "This game has no mods or cheats. It is probably missing an update or wasn't installed correctly. If every game crashes, it is more likely the SD card."));
                PasoReiniciar();
                Paso(T("Instala la última actualización del juego.", "Install the latest update for the game."));
                Paso(T("Si se repite, borra el juego e instálalo otra vez. La partida no se borra.", "If it happens again, delete the game and install it again. Your save is kept."));
                return;
            }
            QuePaso(!h.contenido_visto ? T("Es probable que sea un mod, un cheat o una actualización del juego que falta. Si fallan todos los juegos, la causa es otra.",
                                           "It is probably a mod, a cheat or a missing game update. If every game crashes, the cause is something else.")
                  : h.mods             ? T("Este juego tiene mods instalados y es lo más probable, sobre todo si el juego se actualizó hace poco.",
                                           "This game has mods installed and that is most likely it, especially if the game was updated recently.")
                                       : T("Este juego tiene cheats instalados y es lo más probable, sobre todo si el juego se actualizó hace poco.",
                                           "This game has cheats installed and that is most likely it, especially if the game was updated recently."));
            PasoReiniciar();
            Paso(T("Abre el juego manteniendo L: así arranca sin mods ni cheats.", "Open the game while holding L: it starts without mods or cheats."));
            Paso(T("Si así funciona, actualiza o quita esos mods o cheats. Si falla igual, la causa es otra.", "If it works that way, update or remove those mods or cheats. If it still crashes, the cause is something else."));
        }

        void RedactarFaltaArchivo(const DatosPantalla &d) {
            Dato(true, T("Archivo", "File"), T("No encontrado", "Not found"));
            if (EsForwarder(d.program_id)) {
                TituloApp(d, "Falló un acceso directo", "A shortcut crashed");
                QuePaso(T("No encontró un archivo que necesita. Es probable que hayas borrado o movido la app a la que lleva este acceso.",
                          "It couldn't find a file it needs. You probably deleted or moved the app this shortcut opens."));
                PasoReiniciar();
                Paso(T("Instala la app otra vez desde OQB Updater › Apps.", "Install the app again from OQB Updater › Apps."));
                Paso(T("Si ya no la usas, borra este acceso del menú HOME.", "If you no longer use it, delete this shortcut from the HOME Menu."));
            } else if (d.program_id == Album) {
                TituloApp(d, "Falló una app de homebrew", "A homebrew app crashed");
                QuePaso(T("La app no encontró un archivo que necesita. Es probable que se haya copiado a medias.", "The app couldn't find a file it needs. It probably wasn't copied completely."));
                PasoReiniciar();
                Paso(T("Instala la app otra vez desde OQB Updater › Apps.", "Install the app again from OQB Updater › Apps."));
            } else if (EsJuego(d.program_id)) {
                Titulo(T("Falló un juego", "A game crashed"));
                QuePaso(T("El juego no encontró un archivo que necesita. Es probable que falte la actualización o un DLC, o que un mod esté incompleto.",
                          "The game couldn't find a file it needs. An update or DLC is probably missing, or a mod is incomplete."));
                PasoReiniciar();
                Paso(T("Abre el juego manteniendo L para probarlo sin mods.", "Open the game while holding L to try it without mods."));
                Paso(T("Si falla igual, instala la última actualización y los DLC del juego.", "If it still crashes, install the latest update and DLC for the game."));
            } else {
                QuePaso(T("No encontró un archivo que necesita. Es probable que falten archivos del pack.", "It couldn't find a file it needs. Files from the pack are probably missing."));
                PasoReiniciar();
                PasoPack();
            }
        }

        /* Título de los programas de la consola: «Falló el servicio de descargas». */
        void TituloPrograma(const DatosPantalla &d) {
            const ProgramaConocido *p = BuscarPrograma(d.program_id);
            if (EsForwarder(d.program_id) || d.program_id == Album) {
                TituloApp(d, "Falló una app de homebrew", "A homebrew app crashed");
            } else if (EsJuego(d.program_id)) {
                Titulo(T("Falló un juego", "A game crashed"));
            } else if (p == nullptr) {
                Titulo(T("Falló un programa del sistema", "A system program crashed"));
            } else if (g_ingles) {
                Titulo("%s crashed", p->en);
            } else {
                const bool plural = std::strncmp(p->es, "los ", 4) == 0 || std::strncmp(p->es, "las ", 4) == 0;
                Titulo(plural ? "Fallaron %s" : "Falló %s", p->es);
            }
        }

        void DatoPrograma(const DatosPantalla &d) {
            const ProgramaConocido *p = BuscarPrograma(d.program_id);
            const char *nombre = d.nombre_proceso != nullptr && d.nombre_proceso[0] != '\0' ? d.nombre_proceso : p != nullptr ? p->tecnico : nullptr;
            if (nombre != nullptr) {
                Dato(false, T("Programa", "Program"), "%.20s", nombre);
            }
        }

        void RedactarFallo(const DatosPantalla &d, Fallo fallo) {
            const Hallazgos &h = d.h;
            switch (fallo) {
                case Fallo_Home:
                    return RedactarHome(h);
                case Fallo_Sysmodule:
                    return RedactarSysmodule(d);
                case Fallo_Juego:
                    return RedactarJuego(d);
                case Fallo_FaltaArchivo:
                    TituloPrograma(d);
                    return RedactarFaltaArchivo(d);

                case Fallo_Version:
                    Titulo(T("Versiones de Atmosphère mezcladas", "Mixed Atmosphère versions"));
                    QuePaso(T("En la SD hay archivos de Atmosphère de dos versiones. Es probable que una actualización haya quedado a medias, sobre todo si copiaste los archivos a mano.",
                              "The SD card has Atmosphère files from two versions. An update probably didn't finish, especially if you copied the files by hand."));
                    Paso(T("Mantén POWER 12 segundos para apagar la consola y pon la SD en la computadora.", "Hold POWER for 12 seconds to turn the console off and put the SD card in a computer."));
                    Paso(T("Instala el HATS PACK otra vez con OQB Updater PC. No borra juegos, partidas ni la emuNAND.", "Install the HATS PACK again with OQB Updater PC. It keeps your games, saves and emuNAND."));
                    return;

                case Fallo_Choque:
                    Titulo(T("Dos programas chocan entre sí", "Two programs are in conflict"));
                    QuePaso(T("Dos sysmodules piden el mismo servicio de la consola y solo uno puede tenerlo. Es probable que sea el último que instalaste.",
                              "Two sysmodules are asking for the same console service and only one can have it. It is probably the last one you installed."));
                    PasoHekate();
                    if (h.rescate) {
                        PasoRescate(h, "Sysmodules", "Sysmodules");
                        Paso(T("Apaga el último sysmodule que agregaste.", "Turn off the last sysmodule you added."));
                    } else {
                        Paso(T("Toca «SD al PC» y, en la computadora, borra flags/boot2.flag del último sysmodule, en atmosphere/contents.",
                               "Connect the SD card to a computer from there and delete flags/boot2.flag of the last sysmodule, in atmosphere/contents."));
                    }
                    PasoArrancar(h);
                    DatoSysmodules(h, true);
                    return;

                case Fallo_Overlays:
                    Titulo(T("Fallaron los overlays (Ultrahand)", "The overlays crashed (Ultrahand)"));
                    QuePaso(T("El menú que se abre sobre el juego se cerró. Es probable que un overlay no funcione con este firmware. Si no agregaste ninguno, es más probable que sean archivos del pack.",
                              "The menu that opens over the game closed. An overlay is probably not compatible with this firmware. If you didn't add any, it is more likely the pack files."));
                    PasoReiniciar();
                    Paso(T("Si se repite, borra el último overlay que instalaste, en la carpeta switch/.overlays.", "If it happens again, delete the last overlay you installed, in the switch/.overlays folder."));
                    Paso(T("Si no agregaste ninguno, instala el HATS PACK otra vez desde OQB Updater PC.", "If you didn't add any, install the HATS PACK again with OQB Updater PC."));
                    return;

                case Fallo_Homebrew:
                case Fallo_Libnx:
                    TituloApp(d, "Falló una app de homebrew", "A homebrew app crashed");
                    QuePaso(T("El error es de la propia app. Es probable que esté desactualizada o que no funcione con este firmware. Si fallan todas las apps, la causa es otra.",
                              "The error comes from the app itself. It is probably outdated or not compatible with this firmware. If every app crashes, the cause is something else."));
                    PasoReiniciar();
                    PasoActualizarApp();
                    if (d.program_id == Album) {
                        Paso(T("Si se repite, ábrela en modo completo: mantén R mientras abres un juego.", "If it happens again, open it in full mode: hold R while opening a game."));
                    }
                    DatosApp(d);
                    return;

                case Fallo_MemoriaApp:
                    TituloApp(d, "Una app se quedó sin memoria", "An app ran out of memory");
                    DatosApp(d);
                    if (d.program_id == Album) {
                        g_msg->datos[0].pista = true;
                        QuePaso(T("Desde el Álbum las apps tienen muy poca memoria, y es probable que esa sea la causa. Si también falla en modo completo, es más probable que sea la app.",
                                  "Apps opened from the Album have very little memory, and that is probably the cause. If it also crashes in full mode, it is more likely the app."));
                        PasoReiniciar();
                        Paso(T("Ábrela en modo completo: mantén R mientras abres un juego, o usa su acceso en el menú HOME.", "Open it in full mode: hold R while opening a game, or use its HOME Menu shortcut."));
                    } else {
                        if (d.modulo == 359) {
                            Dato(true, T("Memoria para gráficos", "Graphics memory"), T("Agotada", "Used up"));
                        }
                        QuePaso(d.modulo == 359 ? T("La app se quedó sin memoria para los gráficos. Es probable que el fallo sea de la app y no de tu consola.",
                                                    "The app ran out of graphics memory. The fault is probably in the app, not in your console.")
                                                : T("La app se quedó sin memoria o perdió el acceso a la pantalla. Es probable que el fallo sea de la app y no de tu consola.",
                                                    "The app ran out of memory or lost access to the screen. The fault is probably in the app, not in your console."));
                        Paso(T("Pulsa POWER para reiniciar y vuelve a abrirla.", "Press POWER to restart and open it again."));
                    }
                    Paso(T("Si se repite, busca una versión más nueva en OQB Updater › Apps.", "If it happens again, look for a newer version in OQB Updater › Apps."));
                    return;

                case Fallo_Incompatible:
                    TituloApp(d, "Esta app no funciona con tu firmware", "This app doesn't work with your firmware");
                    QuePaso(T("La app avisa que fue hecha para otra versión del firmware.", "The app says it was made for another firmware version."));
                    PasoReiniciar();
                    PasoActualizarApp();
                    Paso(T("Si no hay versión nueva, espera a que quien la hizo la actualice.", "If there is no newer version, wait for its developer to update it."));
                    DatosApp(d);
                    return;

                case Fallo_Acceso:
                    TituloApp(d, "Falló un acceso directo", "A shortcut crashed");
                    QuePaso(T("Se cerró la app que abre este acceso del menú HOME. Es probable que esté desactualizada o que no funcione con este firmware. Si fallan todas, la causa es otra.",
                              "The app this HOME Menu shortcut opens has closed. It is probably outdated or not compatible with this firmware. If they all crash, the cause is something else."));
                    PasoReiniciar();
                    Paso(T("Actualiza la app en OQB Updater › Apps.", "Update the app in OQB Updater › Apps."));
                    Paso(T("Si se repite, borra el acceso y créalo otra vez en OQB Updater › Herramientas.", "If it happens again, delete the shortcut and create it again in OQB Updater › Tools."));
                    DatosApp(d);
                    return;

                case Fallo_Ventana:
                    Titulo(T("Se cerró una ventana del sistema", "A system window closed"));
                    DatosHome(h);
                    if (h.home_visto && h.tema) {
                        QuePaso(T("Falló una ventana como el teclado, la elección de usuario o el Álbum. Tienes un tema instalado y es probable que la haya afectado. Si falla igual sin él, la causa es otra.",
                                  "A window like the keyboard, user selection or the Album failed. You have a theme installed and it probably affected it. If it still fails without it, the cause is something else."));
                        PasosQuitarTema(h);
                    } else {
                        QuePaso(T("Falló una ventana como el teclado, la elección de usuario o el Álbum. Es probable que la haya afectado la última app que abriste o que falten archivos del pack.",
                                  "A window like the keyboard, user selection or the Album failed. The last app you opened probably affected it, or files from the pack are missing."));
                        PasoReiniciar();
                        PasoPack();
                    }
                    return;

                case Fallo_Conexion:
                    TituloPrograma(d);
                    QuePaso(T("Perdió la conexión con otro programa de la consola. Es probable que el fallo haya empezado en ese otro programa. Una sola vez no es preocupante.",
                              "It lost its connection to another console program. The failure probably started in that other program. If it only happens once, there is no need to worry."));
                    PasoReiniciar();
                    Paso(T("Si se repite, apaga el último sysmodule que agregaste, en Ultrahand › Sysmodules.", "If it happens again, turn off the last sysmodule you added, in Ultrahand › Sysmodules."));
                    DatoPrograma(d);
                    DatoSysmodules(h, h.sysmodules > 6);
                    return;

                case Fallo_Recursos:
                    Titulo(T("La consola se quedó sin memoria para el sistema", "The console ran out of system memory"));
                    QuePaso(T("Los programas que se cargan al encender comparten una memoria pequeña. Es probable que haya demasiados sysmodules encendidos.",
                              "The programs that load on startup share a small amount of memory. There are probably too many sysmodules on."));
                    PasoReiniciar();
                    Paso(T("Apaga los sysmodules que no uses, en Ultrahand › Sysmodules, y reinicia.", "Turn off the sysmodules you don't use, in Ultrahand › Sysmodules, and restart."));
                    if (h.rescate) {
                        Paso(T("Si no llega a encender, apágalos desde Hekate, en «%s».", "If it doesn't boot, turn them off from Hekate, in «%s»."), h.idioma_hekate == 1 ? "Rescue" : h.idioma_hekate == 2 ? "Resgate" : "Rescate");
                    }
                    DatoSysmodules(h, true);
                    DatoPrograma(d);
                    return;

                case Fallo_JuegoFalta:
                    Titulo(T("Al juego le falta una parte", "Part of the game is missing"));
                    QuePaso(T("Falta la actualización o un DLC que el juego espera encontrar.", "An update or DLC the game expects is missing."));
                    PasoReiniciar();
                    Paso(T("Instala la última actualización y los DLC del juego.", "Install the latest update and DLC for the game."));
                    Paso(T("Si se repite, borra el juego e instálalo otra vez. La partida no se borra.", "If it happens again, delete the game and install it again. Your save is kept."));
                    return;

                case Fallo_DatosDanados:
                    Titulo(T("Datos dañados", "Corrupted data"));
                    QuePaso(T("La consola leyó datos que no coinciden con lo que deberían ser. Es probable que el juego se haya copiado mal. Si fallan varios juegos, es más probable que sea la tarjeta SD.",
                              "The console read data that doesn't match what it should be. The game was probably copied incorrectly. If several games crash, it is more likely the SD card."));
                    PasoReiniciar();
                    Paso(T("Borra ese juego e instálalo otra vez. La partida no se borra.", "Delete that game and install it again. Your save is kept."));
                    Paso(T("Si pasa con otros, prueba la tarjeta con OQB Updater PC › Probar tarjeta.", "If it happens with others, test the card with OQB Updater PC."));
                    return;

                case Fallo_PartidaDanada:
                    TituloPrograma(d);
                    QuePaso(T("Los datos guardados no se pueden leer. Suele pasar si la consola se apagó mientras guardaba o si la tarjeta SD está fallando.",
                              "The saved data can't be read. This usually happens if the console turned off while saving or if the SD card is failing."));
                    PasoReiniciar();
                    Paso(T("Si se repite, prueba la tarjeta con OQB Updater PC › Probar tarjeta.", "If it happens again, test the card with OQB Updater PC."));
                    Paso(T("Si no llega a encender, no borres nada todavía: puede que las partidas se puedan rescatar.", "If it doesn't boot, don't delete anything yet: the saves can probably be recovered."));
                    return;

                case Fallo_Cartucho:
                    Titulo(T("No se pudo leer el cartucho", "The game card couldn't be read"));
                    QuePaso(T("Es probable que los contactos estén sucios o que el cartucho no haya entrado bien. Si no lee ningún cartucho, es más probable que sea el lector.",
                              "The contacts are probably dirty or the game card isn't fully inserted. If it reads no game cards at all, it is more likely the reader."));
                    PasoReiniciar();
                    Paso(T("Saca el cartucho, pasa un paño seco por los contactos y ponlo otra vez.", "Remove the game card, wipe the contacts with a dry cloth and insert it again."));
                    Paso(T("Prueba con otro cartucho.", "Try another game card."));
                    return;

                case Fallo_Sd:
                    Titulo(T("No se pudo leer la tarjeta SD", "The SD card couldn't be read"));
                    QuePaso(T("Es probable que la tarjeta esté dañada, mal puesta o que no sea original. Si con otra tarjeta pasa lo mismo, es más probable que sea el lector de la consola.",
                              "The card is probably damaged, loose or not genuine. If the same thing happens with another card, it is more likely the console's reader."));
                    Paso(T("Mantén POWER 12 segundos para apagar la consola. Saca la tarjeta y ponla otra vez.", "Hold POWER for 12 seconds to turn the console off. Remove the card and insert it again."));
                    Paso(T("Si se repite, pruébala con OQB Updater PC › Probar tarjeta.", "If it happens again, test it with OQB Updater PC."));
                    Paso(T("Si sale mal, pasa todo a una nueva con OQB Updater PC › Migrar.", "If the test fails, move everything to a new card with OQB Updater PC."));
                    return;

                case Fallo_Espacio:
                    Titulo(T("No queda espacio", "There is no space left"));
                    QuePaso(T("Es probable que la tarjeta SD o la memoria de la consola esté llena.", "The SD card or the console storage is probably full."));
                    PasoReiniciar();
                    Paso(T("Borra juegos o capturas que no uses.", "Delete games or captures you don't use."));
                    Paso(T("Si quieres una tarjeta más grande, OQB Updater PC › Migrar pasa todo a la nueva.", "If you want a bigger card, OQB Updater PC can move everything to the new one."));
                    return;

                case Fallo_Exfat:
                    Titulo(T("La tarjeta está en exFAT", "The card is formatted as exFAT"));
                    QuePaso(T("Es probable que tu firmware no tenga el soporte para tarjetas en exFAT. La Switch funciona mejor en FAT32.",
                              "Your firmware probably doesn't have support for exFAT cards. The Switch works better with FAT32."));
                    Paso(T("Actualiza el HATS PACK con OQB Updater PC y prueba otra vez.", "Update the HATS PACK with OQB Updater PC and try again."));
                    Paso(T("Si se repite, hay que pasar la tarjeta a FAT32. Eso borra todo: escanea el QR antes para guardar tus partidas.", "If it happens again, the card has to be changed to FAT32. That erases everything: scan the QR code first to back up your saves."));
                    return;

                case Fallo_MemoriaInterna:
                    Titulo(T("Falló la memoria de la consola", "The console storage failed"));
                    QuePaso(h.emunand_vista && h.emunand
                              ? T("La consola no pudo leer su memoria. Estás en la emuNAND, que está en la tarjeta SD: es probable que sea la tarjeta.",
                                  "The console couldn't read its storage. You are on emuNAND, which is on the SD card: it is probably the card.")
                              : T("La consola no pudo leer su memoria. Es probable que esté fallando.", "The console couldn't read its storage. It is probably failing."));
                    PasoReiniciar();
                    Paso(T("Arranca STOCK. Si ahí funciona, prueba la tarjeta con OQB Updater PC › Probar tarjeta.", "Boot STOCK. If it works there, test the card with OQB Updater PC."));
                    Paso(T("Si STOCK también falla, es probable que sea la memoria interna: llévala a revisión.", "If STOCK also fails, it is probably the internal storage: have the console checked."));
                    return;

                case Fallo_Chip:
                    Titulo(T("Error con un chip interno", "Internal chip error"));
                    QuePaso(T("La consola no pudo comunicarse con un chip interno. Si además carga mal o no carga, es probable que sea el chip de carga (M92T36).",
                              "The console couldn't communicate with an internal chip. If it also charges poorly or not at all, it is probably the charging chip (M92T36)."));
                    PasoReiniciar();
                    Paso(T("Prueba con otro cargador oficial.", "Try another official charger."));
                    PasoRevision();
                    return;

                case Fallo_Energia:
                    Titulo(T("Falló la energía o la batería", "Power or battery failure"));
                    QuePaso(T("Es probable que sea la batería, el puerto de carga o el chip de carga. Si con otro cargador oficial no pasa, era el cargador.",
                              "It is probably the battery, the charging port or the charging chip. If it doesn't happen with another official charger, it was the charger."));
                    PasoReiniciar();
                    Paso(T("Prueba con otro cargador oficial. Si tienes overclock, quítalo.", "Try another official charger. If you use overclock, turn it off."));
                    PasoRevision();
                    return;

                case Fallo_Audio:
                    Titulo(T("Falló el audio", "Audio failure"));
                    QuePaso(T("Es probable que sea un parlante, el conector de audífonos o el chip de audio. Si con audífonos suena bien, es más probable que sean los parlantes.",
                              "It is probably a speaker, the headphone jack or the audio chip. If headphones sound fine, it is more likely the speakers."));
                    PasoReiniciar();
                    Paso(T("Prueba con audífonos y sin ellos.", "Try with and without headphones."));
                    PasoRevision();
                    return;

                case Fallo_Parlante:
                    Titulo(T("Un parlante pide demasiada corriente", "A speaker is drawing too much power"));
                    QuePaso(T("La consola cortó el audio para protegerse. Es probable que un parlante esté en corto, algo común después de una caída o de que le entre líquido.",
                              "The console cut the audio to protect itself. A speaker is probably shorted, which is common after a drop or liquid damage."));
                    PasoReiniciar();
                    Paso(T("Úsala con audífonos mientras tanto.", "Use headphones in the meantime."));
                    PasoRevision();
                    return;

                case Fallo_Wifi:
                    Titulo(T("Falló el Wi-Fi", "Wi-Fi failure"));
                    QuePaso(T("Si la consola no encuentra ninguna red y tu teléfono sí, es probable que sea el chip o las antenas de Wi-Fi. Una sola vez no es preocupante.",
                              "If the console finds no networks but your phone does, it is probably the Wi-Fi chip or antennas. If it only happens once, there is no need to worry."));
                    PasoReiniciar();
                    Paso(T("Revisa si aparecen redes en Ajustes › Internet.", "Check if networks show up in Settings › Internet."));
                    PasoRevision();
                    return;

                case Fallo_Bluetooth:
                    Titulo(T("Falló el Bluetooth", "Bluetooth failure"));
                    QuePaso(T("Es probable que sea MissionControl, el sysmodule que conecta controles de otras marcas. Si con él apagado los Joy-Con tampoco conectan, es más probable que sea el chip.",
                              "It is probably MissionControl, the sysmodule that connects third-party controllers. If Joy-Con don't connect with it off either, it is more likely the chip."));
                    PasoReiniciar();
                    Paso(T("Apaga MissionControl en Ultrahand › Sysmodules y reinicia.", "Turn off MissionControl in Ultrahand › Sysmodules and restart."));
                    PasoRevision();
                    return;

                case Fallo_Temperatura:
                    Titulo(T("Falló el control de temperatura", "Temperature control failure"));
                    QuePaso(T("Es probable que sea el ventilador, la pasta térmica o el sensor. Si solo pasa con overclock, es más probable que sea eso.",
                              "It is probably the fan, the thermal paste or the sensor. If it only happens with overclock, that is more likely the cause."));
                    PasoReiniciar();
                    Paso(T("Escucha si el ventilador gira y revisa que la rejilla no esté tapada.", "Listen for the fan and check that the vent isn't blocked."));
                    PasoRevision();
                    return;

                case Fallo_AmsMitm:
                    Titulo(T("Falló una parte de Atmosphère", "A part of Atmosphère crashed"));
                    QuePaso(T("Es la parte que carga temas y mods. Es probable que no pueda escribir en la tarjeta SD, porque está llena, dañada o con archivos bloqueados.",
                              "This is the part that loads themes and mods. It probably can't write to the SD card because it is full, damaged or has locked files."));
                    PasoHekate();
                    Paso(T("En Herramientas, toca «Fix Archive Bit».", "In Tools, tap «Fix Archive Bit»."));
                    Paso(T("Revisa que quede espacio libre en la tarjeta.", "Check that the card has free space."));
                    PasoPack();
                    return;

                case Fallo_PiezaVieja:
                    TituloPrograma(d);
                    QuePaso(T("Un programa pidió algo que otro no conoce, o su archivo no es para este firmware. Es probable que sea un sysmodule o una parte del pack de otra versión.",
                              "A program asked for something another one doesn't know, or its file isn't for this firmware. It is probably a sysmodule or a pack file from another version."));
                    PasoReiniciar();
                    Paso(T("Si se repite, apaga el último sysmodule que agregaste, en Ultrahand › Sysmodules.", "If it happens again, turn off the last sysmodule you added, in Ultrahand › Sysmodules."));
                    PasoPack();
                    DatoPrograma(d);
                    DatoSysmodules(h, h.sysmodules > 6);
                    return;

                case Fallo_Ajustes:
                    Titulo(T("Un archivo de ajustes está mal escrito", "A settings file has a mistake"));
                    QuePaso(T("Atmosphère no entendió un ajuste. Es probable que sea system_settings.ini, si lo editaste a mano o lo copiaste de otro pack. Si nunca lo tocaste, es más probable que se haya copiado mal.",
                              "Atmosphère didn't understand a setting. It is probably system_settings.ini, if you edited it or copied it from another pack. If you never touched it, it was more likely copied incorrectly."));
                    PasoHekate();
                    Paso(T("Pasa la SD a la computadora y, en atmosphere/config, cambia el nombre de system_settings.ini.", "Connect the SD card to a computer and rename system_settings.ini in atmosphere/config."));
                    PasoPack();
                    return;

                case Fallo_Usb:
                    Titulo(T("Falló el USB", "USB failure"));
                    QuePaso(T("Es probable que sea lo que está conectado: el disco USB, su cable o el dock. Si falla sin nada conectado, es más probable que sea el puerto de la consola.",
                              "It is probably what is connected: the USB drive, its cable or the dock. If it fails with nothing connected, it is more likely the console's port."));
                    Paso(T("Desconecta el disco o el dock y pulsa POWER para reiniciar.", "Disconnect the drive or the dock and press POWER to restart."));
                    Paso(T("Prueba con otro cable, otro puerto del dock u otro disco.", "Try another cable, another dock port or another drive."));
                    PasoRevision();
                    return;

                case Fallo_Mandos:
                    Titulo(T("Falló la conexión con un control", "A controller connection failed"));
                    QuePaso(T("Es probable que sea un sysmodule de controles, como MissionControl o sys-con, o un control con problemas. Si pasa sin ellos y con cualquier control, es más probable que sea la consola.",
                              "It is probably a controller sysmodule, like MissionControl or sys-con, or a faulty controller. If it happens without them and with any controller, it is more likely the console."));
                    PasoReiniciar();
                    Paso(T("Apaga esos sysmodules en Ultrahand › Sysmodules y reinicia.", "Turn off those sysmodules in Ultrahand › Sysmodules and restart."));
                    PasoRevision();
                    return;

                case Fallo_ArranqueViejo:
                    Titulo(T("El arranque está a medias", "The startup files are incomplete"));
                    QuePaso(T("Falló el programa que prepara la consola al encender. Es probable que una actualización del firmware o del pack no haya terminado.",
                              "The program that prepares the console on startup failed. A firmware or pack update probably didn't finish."));
                    Paso(T("Instala el HATS PACK otra vez con OQB Updater PC.", "Install the HATS PACK again with OQB Updater PC."));
                    Paso(T("Si sigue igual, puede hacer falta reinstalar el firmware. El QR explica cómo.", "If nothing changes, the firmware may need to be reinstalled. The QR code explains how."));
                    return;

                case Fallo_PackIncompleto:
                    TituloPrograma(d);
                    QuePaso(T("Un archivo choca con otro que ya existe. Es probable que el pack se haya copiado a medias o que se mezclaran dos versiones.",
                              "A file conflicts with one that already exists. The pack probably wasn't copied completely, or two versions were mixed."));
                    PasoReiniciar();
                    PasoPack();
                    return;

                case Fallo_SinNintendo:
                case Fallo_Baneo:
                    TituloPrograma(d);
                    QuePaso(T("Falló al conectarse a internet. En la emuNAND es normal que no conecte con Nintendo: el pack bloquea sus servidores para proteger tu consola.",
                              "It failed while connecting to the internet. On emuNAND it is normal not to reach Nintendo: the pack blocks its servers to protect your console."));
                    PasoReiniciar();
                    Paso(T("Si se repite, apaga el Wi-Fi y prueba otra vez.", "If it happens again, turn Wi-Fi off and try again."));
                    DatoPrograma(d);
                    return;

                case Fallo_Sistema:
                case Fallo_Ninguno:
                default:
                    TituloPrograma(d);
                    QuePaso(T("Se cerró un programa de la consola. Este código no alcanza para saber la causa. Una sola vez no es preocupante.",
                              "A console program closed. This code isn't enough to know the cause. If it only happens once, there is no need to worry."));
                    PasoReiniciar();
                    PasoPack();
                    PasoRevision();
                    DatoPrograma(d);
                    DatoSysmodules(h);
                    return;
            }
        }

    }

    Fallo Clasificar(u64 id, u32 modulo, u32 desc) {
        Fallo clave = PorCodigo(modulo, desc);
        if (clave == Fallo_Version || clave == Fallo_Choque) {
            return clave;
        }
        for (const u64 o : Overlays) {
            if (id == o) {
                return Fallo_Overlays;
            }
        }
        if (BuscarSysmodule(id) != nullptr) {
            return Fallo_Sysmodule;
        }
        if (id == AmsMitm) {
            return clave == Fallo_Exfat || clave == Fallo_Ajustes ? clave : Fallo_AmsMitm;
        }
        if (id == ProgramaBoot) {
            return Fallo_ArranqueViejo;
        }
        if (!EsDelSistema(id) && !EsJuego(id) && !EsForwarder(id)) {
            return Fallo_Sysmodule;
        }
        if (id == Album || !EsDelSistema(id)) {
            /* En una app son errores suyos, no de los ajustes ni de los controles. */
            if (clave == Fallo_Ajustes || clave == Fallo_Mandos) {
                clave = Fallo_Ninguno;
            }
        }
        if (clave == Fallo_PiezaVieja && (id == Album || EsForwarder(id))) {
            clave = Fallo_Incompatible;
        }
        if (EsDelSistema(id)) {
            /* Estas piezas solo se culpan si falló un programa de la consola. */
            for (const u32 pieza : { 24, 101, 107, 113, 133, 136, 139, 153 }) {
                if (modulo == pieza) {
                    return clave;
                }
            }
        }
        if (id == Album) {
            /* El Álbum es donde corre el homebrew menu: si cae, casi siempre es la app que
               se abrió desde ahí, no el Álbum. */
            if (clave != Fallo_Ninguno && clave != Fallo_DatosDanados) {
                return clave;
            }
            return modulo == 168 && desc == 2 ? Fallo_MemoriaApp : Fallo_Homebrew;
        }
        if (id == MenuHome) {
            return clave == Fallo_Ventana ? Fallo_Ventana : Fallo_Home;
        }
        if (EsForwarder(id)) {
            return clave != Fallo_Ninguno ? clave : Fallo_Acceso;
        }
        if (EsDelSistema(id)) {
            return clave == Fallo_DatosDanados ? Fallo_PartidaDanada : clave != Fallo_Ninguno ? clave : Fallo_Sistema;
        }
        switch (clave) {
            case Fallo_JuegoFalta:
            case Fallo_DatosDanados:
            case Fallo_PartidaDanada:
            case Fallo_Sd:
            case Fallo_Espacio:
            case Fallo_Cartucho:
            case Fallo_FaltaArchivo:
                return clave;
            default:
                return Fallo_Juego;
        }
    }

    void Redactar(const DatosPantalla &d, Mensaje &out) {
        out = {};
        g_msg    = std::addressof(out);
        g_ingles = d.ingles;

        out.fallo = d.version_distinta ? Fallo_Version : Clasificar(d.program_id, d.modulo, d.descripcion);
        RedactarFallo(d, out.fallo);

        /* Lo que quede libre de la franja, con lo que sirve en cualquier caso. */
        if (out.fallo != Fallo_Sysmodule) {
            DatosComunes(d);
        }
    }

    bool Dibujar(u16 *fb, size_t fb_pixeles, u32 (*offset)(u32, u32), const DatosPantalla &datos) {
        g_fb = fb;
        g_offset = offset;

        for (size_t i = 0; i < fb_pixeles; ++i) {
            fb[i] = Fondo;
        }

        static constinit Mensaje msg = {};
        Redactar(datos, msg);

        constexpr u32 X = 60, AnchoMensaje = 880;
        bool cabe = true;
        char buf[0x100];

        /* Título y, debajo, lo que se fotografía para soporte. */
        float tam = 38;
        while (AnchoTexto(tam, msg.titulo) > AnchoMensaje && tam > 24) {
            tam -= 2;
        }
        Texto(X, 38, tam, Blanco, msg.titulo, true);
        util::SNPrintf(buf, sizeof(buf), "%s  %04u-%04u   ·   %s  %016lX", T("Código", "Code"), 2000 + datos.modulo, datos.descripcion, T("Programa", "Program"), datos.program_id);
        Texto(X, 92, 20, Tenue, buf);

        /* Qué pasó y qué hacer. */
        u32 y = Parrafo(X, 146, AnchoMensaje, 25, 36, Blanco, msg.que_paso) + 20;
        Texto(X, y, 19, Tenue, T("Qué hacer", "What to do"));
        y += 32;
        const u32 sangria = AnchoTexto(24, "0.  ");
        for (u32 i = 0; i < msg.num_pasos; ++i) {
            util::SNPrintf(buf, sizeof(buf), "%u.", i + 1);
            Texto(X, y, 24, Blanco, buf);
            y = Parrafo(X + sangria, y, AnchoMensaje - sangria, 24, 35, Blanco, msg.pasos[i]) + 2;
        }

        /* QR de este error: la página lo abre ya explicado. */
        {
            constexpr u32 Lado = 6 * QrLado, QrX = Ancho - X - Lado - 12, QrY = 50;
            static constinit u8 qr[QrLado][QrLado] = {};
            util::SNPrintf(buf, sizeof(buf), "https://ohquebacan.com/errores-switch/#%04u-%04u/%016lX/%s", 2000 + datos.modulo, datos.descripcion, datos.program_id, datos.firmware);
            if (CrearQr(buf, qr)) {
                RectRedondeado(QrX - 12, QrY - 12, QrX + Lado + 12, QrY + Lado + 12, 10, Papel);
                for (u32 f = 0; f < static_cast<u32>(QrLado); ++f) {
                    for (u32 c = 0; c < static_cast<u32>(QrLado); ++c) {
                        if (qr[f][c]) {
                            Rect(QrX + c * 6, QrY + f * 6, QrX + (c + 1) * 6, QrY + (f + 1) * 6, Tinta);
                        }
                    }
                }
                const char *lineas[] = { T("Este error, explicado", "This error, explained"), T("Escanéalo con tu teléfono", "Scan it with your phone") };
                for (u32 i = 0; i < util::size(lineas); ++i) {
                    const float t = i == 0 ? 20 : 18;
                    Texto(QrX + Lado / 2 - AnchoTexto(t, lineas[i]) / 2, QrY + Lado + 28 + i * 28, t, i == 0 ? Blanco : Tenue, lineas[i], i == 0);
                }
            } else {
                cabe = false;
            }
        }

        /* Lo que se encontró en la consola. Si los pasos no dejan sitio, se queda fuera. */
        constexpr u32 PanelY = 508, PanelAlto = 92, PanelAncho = Ancho - 2 * X;
        if (y > PanelY - 6) {
            cabe = false;
        } else if (msg.num_datos > 0) {
            RectRedondeado(X, PanelY, X + PanelAncho, PanelY + PanelAlto, 12, Panel);

            /* Cada casilla ocupa según su texto; lo que sobra se reparte por igual. */
            u32 anchos[util::size(msg.datos)] = {}, suma = 0, n = 0;
            for (; n < msg.num_datos; ++n) {
                const u32 valor = AnchoTexto(23, msg.datos[n].valor) + (msg.datos[n].pista ? 20 : 0), nombre = AnchoTexto(17, msg.datos[n].nombre);
                anchos[n] = std::max(valor, nombre);
                if (suma + anchos[n] + 40 * (n + 1) > PanelAncho) {
                    cabe = false;
                    break;
                }
                suma += anchos[n];
            }
            const u32 aire = n > 0 ? (PanelAncho - suma) / n : 0;
            for (u32 i = 0, x = X; i < n; ++i) {
                const auto &d = msg.datos[i];
                if (i > 0) {
                    Rect(x, PanelY + 20, x + 1, PanelY + PanelAlto - 20, Linea);
                }
                Texto(x + 26, PanelY + 18, 17, Tenue, d.nombre);
                if (d.pista) {
                    Circulo(x + 26 + 5, PanelY + 60, 5, Ambar);
                }
                Texto(x + 26 + (d.pista ? 20 : 0), PanelY + 46, 23, d.pista ? Ambar : Blanco, d.valor);
                x += anchos[i] + aire;
            }
        }

        /* Barra inferior: las versiones a la izquierda, con el logo como firma de la
           pantalla, y los botones a la derecha. */
        Rect(0, Alto - 88, Ancho, Alto - 86, Linea);
        for (u32 ly = 0; ly < LogoAlto; ++ly) {
            for (u32 lx = 0; lx < LogoAncho; ++lx) {
                Pixel(X + lx, Alto - 61 + ly, Logo[ly * LogoAncho + lx]);
            }
        }
        util::SNPrintf(buf, sizeof(buf), "Firmware %s  ·  Atmosphère %u.%u.%u OQB  ·  %s", datos.firmware, datos.ams_major, datos.ams_minor, datos.ams_micro,
                       T("Informe guardado en la SD", "Report saved on the SD card"));
        Texto(X + LogoAncho + 16, Alto - 55, 17, Tenue, buf);

        const char *reiniciar = T("Reiniciar", "Restart"), *hekate = T("Abrir Hekate", "Open Hekate");
        u32 bx = Ancho - X - (40 + AnchoTexto(21, reiniciar) + 48 + 56 + 10 + AnchoTexto(21, hekate));
        bx = BotonPower(bx, Alto - 62, reiniciar);
        BotonVolumen(bx, Alto - 62, hekate);

        return cabe;
    }

}
