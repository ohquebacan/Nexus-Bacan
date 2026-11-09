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
#include "fatal_font.hpp"

namespace ams::fatal::srv::oqb {

    namespace {

        #include "fatal_oqb_logo.inc"
        #include "fatal_oqb_qr.inc"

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
                /* Siguiente palabra. */
                size_t fin = i;
                while (fin < len && s[fin] != ' ') {
                    ++fin;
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

        void Qr(u32 x, u32 y, u32 lado) {
            Rect(x - 10, y - 10, x + lado + 10, y + lado + 10, Papel);
            for (u32 fila = 0; fila < OqbQrSize; ++fila) {
                for (u32 col = 0; col < OqbQrSize; ++col) {
                    if ((OqbQrRows[fila] >> col) & 1) {
                        Rect(x + col * lado / OqbQrSize, y + fila * lado / OqbQrSize,
                             x + (col + 1) * lado / OqbQrSize, y + (fila + 1) * lado / OqbQrSize, Tinta);
                    }
                }
            }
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

        struct Sysmodule {
            u64 program_id;
            const char *nombre;
        };

        /* Los que trae el pack o se instalan seguido. Si el informe trae el nombre del
           proceso se usa ese; esta tabla cubre cuando no lo trae. */
        constexpr Sysmodule SysmodulesConocidos[] = {
            { 0x0000000000534C56ul, "SaltyNX" },
            { 0x00FF0000636C6BFFul, "sys-clk" },
            { 0x010000000000BD00ul, "MissionControl" },
            { 0x0100000000000352ul, "emuiibo" },
            { 0x420000000000000Bul, "sys-patch" },
            { 0x4200000000000010ul, "ldn_mitm" },
            { 0x420000000000000Eul, "sys-ftpd" },
            { 0x690000000000000Dul, "sys-con" },
            { 0x054E4F4558454000ul, "Noexs" },
        };

        constexpr u64 MenuHome     = 0x0100000000001000ul;
        constexpr u64 Album        = 0x010000000000100Dul;
        constexpr u64 OvlLoader    = 0x420000000007E51Aul;

        bool EsDelSistema(u64 id) { return (id & 0xFFFFFFFFFFFF0000ul) == 0x0100000000000000ul; }
        bool EsForwarder(u64 id)  { return (id >> 56) == 0x05; }
        bool EsJuego(u64 id)      { return (id >> 56) == 0x01 && !EsDelSistema(id); }

        /* Cada pantalla: qué pasó, la causa probable, cuándo descartarla y, si aplica, que
           el HATS PACK esté bien instalado. Lo que trae el pack siempre se publica al día:
           si algo suyo falla, lo probable son archivos viejos de otra versión mezclados al
           copiar a mano, y reinstalar el pack (la app limpia antes de instalar) lo arregla.
           Español si la consola está en español (es, es-419); inglés en cualquier otro. */
        struct Textos {
            const char *codigo_error, *programa, *pie, *mas_ayuda, *escanealo, *telefono, *reiniciar, *abrir_hekate;
            const char *paso_reiniciar, *paso_diagnostico, *paso_hardware;
            const char *fallo_nombre, *fallo_sysmodule, *fallo_acceso;
            const char *version_t, *version_c, *version_p;
            const char *overlays_t, *overlays_c, *overlays_p;
            const char *sysmodule_t, *sysmodule_c, *sysmodule_p;
            const char *homebrew_t, *homebrew_c;
            const char *home_t, *home_c, *home_p;
            const char *home_paso[4];
            const char *acceso_t, *acceso_c;
            const char *juego_t, *juego_c, *juego_p;
            const char *sistema_t, *sistema_c;
            const char *chip_t, *chip_c, *energia_t, *energia_c, *audio_t, *audio_c, *wifi_t, *wifi_c;
            const char *bt_t, *bt_c, *temp_t, *temp_c, *sd_t, *sd_c, *sd_p;
            const char *c_memoria, *c_instruccion, *c_detenido, *c_falta, *c_conflicto, *c_en_uso, *c_espacio;
            const char *c_sd, *c_cartucho, *c_danados, *c_contenido, *c_incompatible, *c_libnx, *c_cargador;
        };

        constexpr Textos Es = {
            "Código de error", "Programa", "Informe guardado en la SD", "Más ayuda", "Escanéalo con", "tu teléfono", "Reiniciar", "Abrir Hekate",
            "Pulsa POWER para reiniciar.",
            "Más detalle en OQB Updater › Inicio › Estado.",
            "Si se repite sin homebrew abierto, es probable que sea una falla de la consola y no de los archivos: llévala a revisión.",
            "Falló %s", "Falló %s (sysmodule)", "Falló %s (acceso directo)",
            "Archivos de Atmosphère de versiones distintas",
            "Hay archivos de Atmosphère de versiones distintas. Es probable que una actualización haya quedado a medias; si la hiciste manualmente, esa puede ser la razón del problema.",
            "Reinstala el HATS PACK completo desde la PC.",
            "Fallaron los overlays (Ultrahand)",
            "Los overlays de Ultrahand se cerraron por un error. Es probable que un overlay no funcione con este firmware. Verifica que el HATS PACK esté instalado correctamente y actualizado.",
            "Si se repite, quita el último overlay que instalaste.",
            "Falló un sysmodule",
            "Un programa que se carga al encender la consola se cerró por un error. Es probable que esté desactualizado o no sea compatible con este firmware. Verifica que el HATS PACK esté instalado correctamente y actualizado.",
            "Si lo agregaste tú, desactívalo en Ultrahand › Sysmodules.",
            "Falló una app de homebrew",
            "La app que abriste se cerró por un error. Es probable que esté desactualizada o no funcione con este firmware. Si pasa con todas las apps, la causa es otra. Verifica que el HATS PACK esté instalado correctamente y actualizado.",
            "Falló el menú HOME",
            "El menú principal se cerró por un error. Lo más probable es un tema o un menú alternativo (HomeNX, Switch U). Para quitarlo no hace falta sacar la SD ni usar la PC; si no tenías ninguno, verifica que el HATS PACK esté instalado correctamente y actualizado.",
            nullptr,
            {"Pulsa un botón de volumen (− o +) para abrir Hekate.",
             "En Hekate toca «More Configs» y elige «LIMPIAR TEMA».",
             "Elige «Limpiar tema» con POWER y confirma con VOL+.",
             "Elige «Volver a hekate» y arranca tu CFW: el menú HOME vuelve al original."},
            "Falló un acceso directo",
            "El acceso directo se cerró por un error. Es probable que falle el acceso directo o la app a la que lleva. Verifica que el HATS PACK esté instalado correctamente o crea un nuevo acceso directo.",
            "Falló un juego",
            "El juego se cerró por un error. Es probable que sea un mod, un cheat o una actualización del juego que falta. Si pasa con todos los juegos, la causa es otra.",
            "Si se repite, quita los mods y cheats de ese juego.",
            "Falló un programa del sistema",
            "Un programa de la consola se cerró por un error. No es posible saber la causa con certeza. Verifica que el HATS PACK esté instalado correctamente y actualizado.",
            "Error con un chip interno", "Falló la comunicación con un chip interno. Es probable que sea el chip de carga (M92T36), sobre todo si la consola no carga bien.",
            "Falló la energía o la batería", "Falló la energía o la batería. Si con otro cargador oficial pasa igual, es probable que sea la batería o el chip de carga.",
            "Falló el audio", "El audio falló. Si los parlantes suenan mal o no suenan, es probable que sea un parlante en corto, el conector de audífonos o el chip de audio.",
            "Falló el Wi-Fi", "El Wi-Fi falló. Si la consola no encuentra ninguna red y otros equipos sí, es probable que sea el chip o las antenas de Wi-Fi.",
            "Falló el Bluetooth", "El Bluetooth falló. Si los controles no se conectan sin cable, es probable que sea el chip o las antenas de Bluetooth.",
            "Falló el control de temperatura", "El control de temperatura falló. Si la consola se calienta mucho o el ventilador no suena, es probable que sea el ventilador o la pasta térmica.",
            "Error al leer la tarjeta SD", "No se pudo leer la tarjeta SD. Es probable que la tarjeta esté dañada o con errores.", "Revisa la tarjeta en la PC o prueba con otra.",
            "acceso a memoria inválido", "instrucción inválida", "el programa se detuvo por un error", "falta un archivo", "archivo en conflicto", "archivo en uso", "sin espacio",
            "fallo al leer la SD", "fallo al leer el cartucho", "datos dañados", "falta una actualización o DLC", "app no compatible con este firmware", "error de una app de homebrew", "error del cargador de homebrew",
        };

        constexpr Textos En = {
            "Error code", "Program", "Report saved on the SD card", "More help", "Scan it with", "your phone", "Restart", "Open Hekate",
            "Press POWER to restart.",
            "More details in OQB Updater › Home › Status.",
            "If it happens again with no homebrew open, it is probably a hardware fault and not a file problem: take the console in for repair.",
            "%s crashed", "%s crashed (sysmodule)", "%s crashed (shortcut)",
            "Atmosphère files from different versions",
            "There are Atmosphère files from different versions. An update probably didn't finish; if you updated manually, that may be the cause of the problem.",
            "Reinstall the full HATS PACK from a PC.",
            "The overlays crashed (Ultrahand)",
            "The Ultrahand overlays closed due to an error. An overlay is probably not compatible with this firmware. Make sure the HATS PACK is installed correctly and up to date.",
            "If it happens again, remove the last overlay you installed.",
            "A sysmodule crashed",
            "A program that loads when the console starts closed due to an error. It is probably outdated or not compatible with this firmware. Make sure the HATS PACK is installed correctly and up to date.",
            "If you added it yourself, disable it in Ultrahand › Sysmodules.",
            "A homebrew app crashed",
            "The app you opened closed due to an error. It is probably outdated or not compatible with this firmware. If it happens with every app, the cause is something else. Make sure the HATS PACK is installed correctly and up to date.",
            "The HOME Menu crashed",
            "The main menu closed due to an error. It is most likely a theme or an alternative menu (HomeNX, Switch U). You don't need to remove the SD card or use a PC to remove it; if you had neither, make sure the HATS PACK is installed correctly and up to date.",
            nullptr,
            {"Press a volume button (− or +) to open Hekate.",
             "In Hekate tap «More Configs» and choose «LIMPIAR TEMA».",
             "Choose «Limpiar tema» with POWER and confirm with VOL+.",
             "Choose «Volver a hekate» and boot your CFW: the HOME Menu is back to the original."},
            "A shortcut crashed",
            "The shortcut closed due to an error. The shortcut or the app it opens is probably failing. Make sure the HATS PACK is installed correctly, or create a new shortcut.",
            "A game crashed",
            "The game closed due to an error. It is probably a mod, a cheat or a missing game update. If it happens with every game, the cause is something else.",
            "If it happens again, remove the mods and cheats for that game.",
            "A system program crashed",
            "A console program closed due to an error. The cause can't be known for sure. Make sure the HATS PACK is installed correctly and up to date.",
            "Internal chip error", "Communication with an internal chip failed. It is probably the charging chip (M92T36), especially if the console doesn't charge properly.",
            "Power or battery failure", "Power or battery management failed. If it also happens with another official charger, it is probably the battery or the charging chip.",
            "Audio failure", "Audio failed. If the speakers sound wrong or don't work, it is probably a shorted speaker, the headphone jack or the audio chip.",
            "Wi-Fi failure", "Wi-Fi failed. If the console finds no networks while other devices do, it is probably the Wi-Fi chip or antennas.",
            "Bluetooth failure", "Bluetooth failed. If controllers don't connect wirelessly, it is probably the Bluetooth chip or antennas.",
            "Temperature control failure", "Temperature control failed. If the console gets very hot or the fan makes no sound, it is probably the fan or the thermal paste.",
            "SD card read error", "The SD card couldn't be read. The card is probably damaged or has errors.", "Check the card on a PC or try another one.",
            "invalid memory access", "invalid instruction", "the program stopped due to an error", "missing file", "file conflict", "file in use", "out of space",
            "SD card read failure", "game card read failure", "corrupted data", "missing update or DLC", "app not compatible with this firmware", "homebrew app error", "homebrew loader error",
        };

        const Textos *g_t = std::addressof(Es);

        const char *NombreConocido(u64 id) {
            for (const auto &s : SysmodulesConocidos) {
                if (s.program_id == id) {
                    return s.nombre;
                }
            }
            return nullptr;
        }

        void Poner(Mensaje &out, const char *titulo, const char *cuerpo, const char *p2) {
            util::SNPrintf(out.titulo, sizeof(out.titulo), "%s", titulo);
            out.cuerpo   = cuerpo;
            out.pasos[1] = p2;
        }

        /* Fallas de hardware: el programa del sistema que maneja la pieza cae con un
           código de su módulo (2000 + módulo, switchbrew "Error codes"). */
        bool MensajeHardware(u32 modulo, Mensaje &out) {
            const Textos &T = *g_t;
            switch (modulo) {
                case 101: Poner(out, T.chip_t,    T.chip_c,    T.paso_hardware); return true;
                case 133:
                case 136: Poner(out, T.energia_t, T.energia_c, T.paso_hardware); return true;
                case 153: Poner(out, T.audio_t,   T.audio_c,   T.paso_hardware); return true;
                case 107: Poner(out, T.wifi_t,    T.wifi_c,    T.paso_hardware); return true;
                case 113: Poner(out, T.bt_t,      T.bt_c,      T.paso_hardware); return true;
                case 139: Poner(out, T.temp_t,    T.temp_c,    T.paso_hardware); return true;
                case 24:  Poner(out, T.sd_t,      T.sd_c,      T.sd_p);          return true;
                default:  return false;
            }
        }

        /* Qué significa el código, en pocas palabras, con los nombres de las tablas de
           Atmosphère (carpeta results de libvapours) y de libnx (result.h). */
        const char *ExplicarCodigo(u32 modulo, u32 desc) {
            const Textos &T = *g_t;
            switch (modulo) {
                case 168: /* creport */
                    if (desc == 2) return T.c_memoria;
                    if (desc == 0 || desc == 1 || desc == 3) return T.c_instruccion;
                    if (desc == 6) return T.c_detenido;
                    return nullptr;
                case 162: /* err */
                    return (desc == 1 || desc == 2) ? T.c_detenido : nullptr;
                case 2: /* fs */
                    if (desc == 1) return T.c_falta;
                    if (desc == 2) return T.c_conflicto;
                    if (desc == 7) return T.c_en_uso;
                    if (desc >= 30 && desc <= 45) return T.c_espacio;
                    if (desc >= 2000 && desc <= 2499) return T.c_sd;
                    if (desc >= 2500 && desc <= 2999) return T.c_cartucho;
                    if (desc >= 4000 && desc <= 4999) return T.c_danados;
                    return nullptr;
                case 5: /* ncm */
                    return (desc == 5 || desc == 7) ? T.c_contenido : nullptr;
                case 345: /* libnx */
                    return desc == 37 ? T.c_incompatible : T.c_libnx;
                case 346: /* homebrew ABI */
                case 347: /* homebrew loader */
                    return T.c_cargador;
                default:
                    return nullptr;
            }
        }

    }

    void ElegirMensaje(const DatosPantalla &datos, Mensaje &out) {
        g_t = datos.ingles ? std::addressof(En) : std::addressof(Es);
        const Textos &T = *g_t;
        const u64 id = datos.program_id;
        const bool con_nombre = datos.nombre_app != nullptr && datos.nombre_app[0] != '\0';
        out.codigo   = ExplicarCodigo(datos.modulo, datos.descripcion);
        out.pasos[0] = T.paso_reiniciar;

        if (datos.version_distinta) {
            Poner(out, T.version_t, T.version_c, T.version_p);
        } else if (id == OvlLoader) {
            Poner(out, T.overlays_t, T.overlays_c, T.overlays_p);
        } else if (const char *conocido = NombreConocido(id); conocido != nullptr || (!EsDelSistema(id) && !EsJuego(id) && !EsForwarder(id))) {
            /* Sysmodules de homebrew: aunque el código sea de una pieza, lo más probable es
               el sysmodule (sys-clk, por ejemplo, cae con códigos de energía). */
            const char *nombre = conocido ? conocido : ((datos.nombre_proceso && datos.nombre_proceso[0]) ? datos.nombre_proceso : nullptr);
            Poner(out, T.sysmodule_t, T.sysmodule_c, T.sysmodule_p);
            if (nombre) {
                util::SNPrintf(out.titulo, sizeof(out.titulo), T.fallo_sysmodule, nombre);
            }
        } else if (id == Album) {
            /* El Álbum es donde corre el homebrew menu: si cae, casi siempre es la app que
               se abrió desde ahí, no el Álbum. */
            Poner(out, T.homebrew_t, T.homebrew_c, nullptr);
            if (con_nombre) {
                util::SNPrintf(out.titulo, sizeof(out.titulo), T.fallo_nombre, datos.nombre_app);
            }
        } else if (EsDelSistema(id) && MensajeHardware(datos.modulo, out)) {
            /* Ya está puesto. */
        } else if (id == MenuHome) {
            /* Casi siempre es un tema: los pasos exactos para quitarlo desde la misma
               consola (Hekate > More Configs > LIMPIAR TEMA), sin SD ni PC. Sin el
               paso del diagnostico: no cabe y aqui lo util es quitar el tema. */
            Poner(out, T.home_t, T.home_c, nullptr);
            for (int i = 0; i < 4; ++i) out.pasos[i] = T.home_paso[i];
            return;
        } else if (EsForwarder(id)) {
            Poner(out, T.acceso_t, T.acceso_c, nullptr);
            if (con_nombre) {
                util::SNPrintf(out.titulo, sizeof(out.titulo), T.fallo_acceso, datos.nombre_app);
            }
        } else if (EsJuego(id)) {
            Poner(out, T.juego_t, T.juego_c, T.juego_p);
        } else {
            Poner(out, T.sistema_t, T.sistema_c, nullptr);
        }

        /* El diagnóstico, siempre al final. */
        for (u32 i = 1; i < 4; ++i) {
            if (out.pasos[i] == nullptr) {
                out.pasos[i] = T.paso_diagnostico;
                break;
            }
        }
    }

    void Dibujar(u16 *fb, size_t fb_pixeles, u32 (*offset)(u32, u32), const DatosPantalla &datos) {
        g_fb = fb;
        g_offset = offset;

        for (size_t i = 0; i < fb_pixeles; ++i) {
            fb[i] = Fondo;
        }

        Mensaje msg = {};
        ElegirMensaje(datos, msg);

        /* Barra superior: código a la izquierda, logo a la derecha. */
        char buf[256];
        if (msg.codigo != nullptr) {
            util::SNPrintf(buf, sizeof(buf), "%s: %04u-%04u  ·  %s", g_t->codigo_error, 2000 + datos.modulo, datos.descripcion, msg.codigo);
        } else {
            util::SNPrintf(buf, sizeof(buf), "%s: %04u-%04u", g_t->codigo_error, 2000 + datos.modulo, datos.descripcion);
        }
        Texto(60, 36, 20, Tenue, buf);
        /* El programa, justo debajo del código: es lo que sale en las fotos de la pantalla. */
        util::SNPrintf(buf, sizeof(buf), "%s: %016lX", g_t->programa, datos.program_id);
        Texto(60, 70, 20, Tenue, buf);
        for (u32 y = 0; y < OqbLogoHeight; ++y) {
            for (u32 x = 0; x < OqbLogoWidth; ++x) {
                Pixel(Ancho - 60 - OqbLogoWidth + x, 26 + y, OqbLogoData[y * OqbLogoWidth + x]);
            }
        }
        Rect(60, 118, Ancho - 60, 120, Linea);

        /* Mensaje. */
        constexpr u32 X = 60, AnchoMensaje = 920;
        u32 y = Parrafo(X, 160, AnchoMensaje, 34, 46, Blanco, msg.titulo);
        /* La fuente del sistema no trae negrita: el título se repite desplazado un pixel. */
        Parrafo(X + 1, 160, AnchoMensaje, 34, 46, Blanco, msg.titulo);
        y += 14;
        y = Parrafo(X, y, AnchoMensaje, 23, 34, Blanco, msg.cuerpo);
        y += 22;
        const u32 sangria = AnchoTexto(22, "0.  ");
        for (u32 i = 0; i < 4; ++i) {
            if (msg.pasos[i] == nullptr) {
                continue;
            }
            util::SNPrintf(buf, sizeof(buf), "%u.", i + 1);
            Texto(X, y, 22, Blanco, buf);
            y = Parrafo(X + sangria, y, AnchoMensaje - sangria, 22, 33, Blanco, msg.pasos[i]);
        }

        /* QR a la ayuda, con su texto debajo. */
        constexpr u32 QrX = Ancho - 60 - 170, QrY = 185, QrLado = 170;
        Qr(QrX, QrY, QrLado);
        const char *etiquetas[] = { g_t->mas_ayuda, g_t->escanealo, g_t->telefono };
        u32 ty = QrY + QrLado + 34;
        for (u32 i = 0; i < 3; ++i) {
            const float tam = i == 0 ? 20 : 18;
            const u32 w = AnchoTexto(tam, etiquetas[i]);
            Texto(QrX + QrLado / 2 - w / 2, ty, tam, i == 0 ? Blanco : Tenue, etiquetas[i], i == 0);
            ty += 28;
        }

        /* Detalle técnico, discreto. */
        util::SNPrintf(buf, sizeof(buf), "Firmware %s  ·  Atmosphère %u.%u.%u OQB  ·  %s",
                       datos.firmware, datos.ams_major, datos.ams_minor, datos.ams_micro, g_t->pie);
        Texto(60, Alto - 128, 16, Tenue, buf);

        /* Barra inferior con los botones, como en los avisos de la consola. */
        Rect(0, Alto - 88, Ancho, Alto - 86, Linea);
        u32 bx = Ancho - 60 - 546;
        const u32 by = Alto - 62;
        bx = BotonPower(bx, by, g_t->reiniciar);
        BotonVolumen(bx, by, g_t->abrir_hekate);
    }

}
