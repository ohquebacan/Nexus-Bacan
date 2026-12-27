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
#include <exosphere.hpp>
#include "fatal_display.hpp"
#include "fatal_oqb.hpp"
#include "fs/fatal_fs_api.hpp"
#include "../../../stratosphere/fatal/source/fatal_oqb_qr.hpp"

namespace ams::secmon::fatal::oqb {

    namespace {

        #include "fatal_oqb_letra.inc"
        #include "../../../stratosphere/fatal/source/fatal_oqb_tablas.inc"

        constexpr u32 Ancho = 1280, Alto = 720, X = 60, AnchoMensaje = 880;

        /* Solo grises: así no importa el orden de los colores de cada pantalla. */
        constexpr u8 Fondo = 22, Blanco = 235, Tenue = 140, Linea = 62;

        constexpr u64 AmsMitm      = 0x010041544D530000ul;
        constexpr u64 ProgramaBoot = 0x0100000000000005ul;
        constexpr u64 TicksPorSegundo = 19'200'000ul;

        constinit u32 *g_fb = nullptr;
        constinit bool g_ingles = false;

        struct {
            bool leida, rescate, clasico, boot2;
        } constinit g_sd = {};

        constinit char g_texto[0x200] = {};
        constinit u8 g_qr[ams::fatal::srv::oqb::QrLado][ams::fatal::srv::oqb::QrLado] = {};

        const char *T(const char *es, const char *en) { return g_ingles ? en : es; }

        /* ---- Dibujo ---- */

        void Pixel(u32 x, u32 y, u32 gris) {
            if (x < Ancho && y < Alto) {
                g_fb[(FrameBufferWidth - 1 - x) * FrameBufferHeight + y] = 0xFF000000u | (gris << 16) | (gris << 8) | gris;
            }
        }

        void Rect(u32 x0, u32 y0, u32 x1, u32 y1, u32 gris) {
            for (u32 x = x0; x < x1; ++x) {
                for (u32 y = y0; y < y1; ++y) {
                    Pixel(x, y, gris);
                }
            }
        }

        struct Tipo {
            const Glifo *glifos;
            const u8 *datos;
        };
        constexpr Tipo Titulo = { TituloGlifos, TituloDatos }, Texto = { TextoGlifos, TextoDatos }, Chica = { ChicaGlifos, ChicaDatos };

        /* Un carácter UTF-8 de hasta tres bytes. */
        u32 Siguiente(const char *&s) {
            const u8 c = static_cast<u8>(*s++);
            if (c < 0x80) {
                return c;
            }
            u32 cp = c < 0xE0 ? c & 0x1F : c & 0x0F;
            for (u32 i = c < 0xE0 ? 1 : 2; i > 0 && (*s & 0xC0) == 0x80; --i) {
                cp = (cp << 6) | (static_cast<u8>(*s++) & 0x3F);
            }
            return cp;
        }

        const Glifo *Buscar(const Tipo &t, u32 cp) {
            for (size_t i = 0; i < util::size(Letras); ++i) {
                if (Letras[i] == cp) {
                    return t.glifos + i;
                }
            }
            return nullptr;
        }

        void Letra(const Tipo &t, const Glifo &g, s32 x, s32 y, u32 gris) {
            const u8 *datos = t.datos + g.pos;
            u32 n = 0, repite = 0, a = 0;
            const auto Medio = [&] { const u8 b = datos[n / 2]; return static_cast<u32>((n++ & 1) ? b & 0xF : b >> 4); };
            const bool columnas = (g.alto & 0x80) != 0;
            const s32 alto = g.alto & 0x7F;
            for (s32 i = 0; i < (columnas ? g.ancho : alto); ++i) {
                for (s32 j = 0; j < (columnas ? alto : g.ancho); ++j) {
                    if (repite > 0) {
                        --repite;
                    } else {
                        a = Medio();
                        if (a == 0 || a == 15) {
                            repite = Medio();
                            if (repite == 15) {
                                repite = Medio() << 4;
                                repite = 15 + (repite | Medio());
                            }
                        }
                    }
                    if (a > 0) {
                        Pixel(x + g.x + (columnas ? i : j), y + g.y + (columnas ? j : i), Fondo + (gris - Fondo) * a / 15);
                    }
                }
            }
        }

        u32 AnchoTexto(const Tipo &t, const char *s, const char *fin = nullptr) {
            u32 cuartos = 0;
            while (*s != '\0' && (fin == nullptr || s < fin)) {
                if (const Glifo *g = Buscar(t, Siguiente(s)); g != nullptr) {
                    cuartos += g->avance;
                }
            }
            return (cuartos + 3) / 4;
        }

        u32 Escribir(const Tipo &t, u32 x, u32 y, u32 gris, const char *s, const char *fin = nullptr) {
            u32 cuartos = x * 4;
            while (*s != '\0' && (fin == nullptr || s < fin)) {
                if (const Glifo *g = Buscar(t, Siguiente(s)); g != nullptr) {
                    if (g->ancho > 0) {
                        Letra(t, *g, (cuartos + 2) / 4, y, gris);
                    }
                    cuartos += g->avance;
                }
            }
            return (cuartos + 3) / 4;
        }

        /* Escribe en varias líneas y devuelve dónde sigue. «Ultrahand › Sysmodules» no se parte. */
        u32 Parrafo(u32 x, u32 y, u32 ancho, u32 alto_linea, const char *s) {
            while (*s != '\0') {
                const char *corte = nullptr;
                for (const char *p = s;; ++p) {
                    if (*p != '\0' && *p != ' ') {
                        continue;
                    }
                    if (corte != nullptr && AnchoTexto(Texto, s, p) > ancho) {
                        break;
                    }
                    if (std::strncmp(p, " \u203a", 4) != 0 && !(p - s >= 3 && std::strncmp(p - 3, "\u203a", 3) == 0)) {
                        corte = p;
                    }
                    if (*p == '\0') {
                        break;
                    }
                }
                Escribir(Texto, x, y, Blanco, s, corte);
                y += alto_linea;
                s = corte;
                while (*s == ' ') {
                    ++s;
                }
            }
            return y;
        }

        /* ---- Mensajes ---- */

        char *g_salida = nullptr;
        char *const g_fin = g_texto + sizeof(g_texto) - 1;

        void Poner(const char *s) {
            while (*s != '\0' && g_salida < g_fin) {
                *g_salida++ = *s++;
            }
            *g_salida = '\0';
        }

        void PonerHex(u64 v, u32 cifras) {
            char hex[17] = {};
            for (u32 i = 0; i < cifras; ++i) {
                hex[i] = "0123456789ABCDEF"[(v >> (4 * (cifras - 1 - i))) & 0xF];
            }
            Poner(hex);
        }

        /* Junta un texto cambiando el % por el nombre. */
        const char *Armar(const char *s, const char *nombre = "") {
            g_salida = g_texto;
            *g_salida = '\0';
            for (; *s != '\0'; ++s) {
                if (*s == '%') {
                    Poner(nombre);
                } else {
                    const char letra[2] = { *s, '\0' };
                    Poner(letra);
                }
            }
            return g_texto;
        }

        enum class Caso { Sysmodule, Atributo, Exfat, Ajustes, AmsMitm, Arranque, Nucleo, Sistema };

        constexpr u32 ModuloAjustes = 105;

        const char *NombreSysmodule(u64 id) {
            for (const auto &s : Sysmodules) {
                if (s.id == id) {
                    return s.nombre;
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

        Caso Clasificar(const ams::impl::FatalErrorContext *c) {
            const u64 id = c->program_id;
            if (c->error_desc == ams::impl::FatalErrorContext::KernelPanicDesc) {
                return Caso::Nucleo;
            }
            if (NombreSysmodule(id) != nullptr) {
                return Caso::Sysmodule;
            }
            if (id == AmsMitm) {
                /* Al detenerse, el programa deja su código de error en el primer registro. */
                if (c->error_desc == ams::impl::FatalErrorContext::StdAbortErrorDesc) {
                    if (c->gprs[0] == fs::ResultExFatUnavailable().GetValue()) {
                        return Caso::Exfat;
                    }
                    if ((c->gprs[0] & 0x1FF) == ModuloAjustes) {
                        return Caso::Ajustes;
                    }
                    /* Con el atributo de archivo mal puesto falla al crear su copia automática. */
                    constexpr const char Copia[] = "automatic_backups/X";
                    constexpr size_t Largo = sizeof(Copia) - 1;
                    if (c->gprs[0] == fs::ResultPathNotFound().GetValue()) {
                        for (size_t i = 0; i + Largo < std::min<size_t>(c->stack_dump_size, sizeof(c->stack_dump)); ++i) {
                            if (std::memcmp(c->stack_dump + i, Copia, Largo) == 0) {
                                return Caso::Atributo;
                            }
                        }
                    }
                }
                return Caso::AmsMitm;
            }
            if (id == ProgramaBoot) {
                return Caso::Arranque;
            }
            return (id >> 16) == 0x010000000000ul && !g_sd.boot2 ? Caso::Sistema : Caso::Sysmodule;
        }

    }

    void RevisarSd(u64 program_id) {
        const auto Contiene = [](const char *s, const char *clave) {
            const size_t largo = std::strlen(clave);
            for (; *s != '\0'; ++s) {
                if (std::strncmp(s, clave, largo) == 0) {
                    return true;
                }
            }
            return false;
        };

        #if !defined(OQB_ERISTA) /* En las V1 la SD ya está montada. */
        if (!fs::MountSdCard()) {
            return;
        }
        ON_SCOPE_EXIT { fs::UnmountSdCard(); };
        #endif

        const auto HayArchivo = [](const char *ruta) {
            fs::FileHandle f;
            if (R_FAILED(fs::OpenFile(std::addressof(f), ruta, fs::OpenMode_Read))) {
                return false;
            }
            fs::CloseFile(f);
            return true;
        };

        g_sd.rescate = HayArchivo("/bootloader/payloads/OQB-Rescate.bin");
        g_salida = g_texto;
        Poner("/atmosphere/contents/");
        PonerHex(program_id, 16);
        Poner("/flags/boot2.flag");
        g_sd.boot2 = HayArchivo(g_texto);

        /* El idioma y el estilo del Inicio de Hekate. Se lee de a poco, repitiendo el final
           del trozo anterior para no perder una clave partida. */
        fs::FileHandle f;
        if (R_SUCCEEDED(fs::OpenFile(std::addressof(f), "/bootloader/nyx.ini", fs::OpenMode_Read))) {
            constexpr size_t Trozo = 0x100, Repite = 0x20;
            for (s64 pos = 0; pos < static_cast<s64>(4_KB); pos += Trozo - Repite) {
                size_t leido = 0;
                if (R_FAILED(fs::ReadFile(std::addressof(leido), f, pos, g_texto, Trozo)) || leido == 0) {
                    break;
                }
                g_texto[leido] = '\0';
                g_ingles     = g_ingles     || Contiene(g_texto, "oqblang=1");
                g_sd.clasico = g_sd.clasico || Contiene(g_texto, "oqbclassic=1");
                if (leido < Trozo) {
                    break;
                }
            }
            fs::CloseFile(f);
        }
        g_sd.leida = true;
    }

    void Dibujar(u32 *frame_buffer, const ams::impl::FatalErrorContext *c, bool guardado) {
        g_fb = frame_buffer;
        for (size_t i = 0; i < FrameBufferSize / sizeof(u32); ++i) {
            g_fb[i] = 0xFF000000u | (Fondo << 16) | (Fondo << 8) | Fondo;
        }

        const u64 id    = c->program_id;
        const Caso caso = Clasificar(c);
        const char *nombre = NombreSysmodule(id);
        /* El informe se numera con lo que llevaba encendida la consola. */
        const bool al_encender = c->report_identifier < 90 * TicksPorSegundo;

        /* Título. */
        switch (caso) {
            case Caso::Sysmodule:
                if (nombre != nullptr) {
                    Armar(al_encender ? T("Falló % al encender", "% crashed on startup") : T("Falló %", "% crashed"), nombre);
                } else {
                    Armar(al_encender ? T("Falló un sysmodule al encender", "A sysmodule crashed on startup") : T("Falló un sysmodule", "A sysmodule crashed"));
                }
                break;
            case Caso::Atributo:
            case Caso::AmsMitm:
                Armar(T("Falló una parte de Atmosphère", "A part of Atmosphère crashed"));
                break;
            case Caso::Exfat:
                Armar(T("La tarjeta está en exFAT", "The card is formatted as exFAT"));
                break;
            case Caso::Ajustes:
                Armar(T("Un archivo de ajustes está mal escrito", "A settings file has a mistake"));
                break;
            case Caso::Arranque:
                Armar(T("El arranque está a medias", "The startup files are incomplete"));
                break;
            case Caso::Nucleo:
                Armar(T("Se detuvo el núcleo del sistema", "The system kernel stopped"));
                break;
            case Caso::Sistema:
                if (const auto *p = BuscarPrograma(id); p == nullptr) {
                    Armar(T("Falló un programa del sistema", "A system program crashed"));
                } else if (g_ingles) {
                    Armar("% crashed", p->en);
                } else {
                    Armar(std::strncmp(p->es, "los ", 4) == 0 || std::strncmp(p->es, "las ", 4) == 0 ? "Fallaron %" : "Falló %", p->es);
                }
                break;
        }
        Escribir(Titulo, X, 38, Blanco, g_texto);

        g_salida = g_texto;
        Poner(T("Código  0x", "Code  0x"));
        PonerHex(c->error_desc, 3);
        Poner(T("   ·   Programa  ", "   ·   Program  "));
        PonerHex(id, 16);
        Escribir(Chica, X, 95, Tenue, g_texto);

        /* Qué pasó. */
        const char *que = nullptr;
        switch (caso) {
            case Caso::Sysmodule:
                que = al_encender ? T("La consola no terminó de arrancar porque este sysmodule se cerró. Es probable que no sea compatible con este firmware. Si falla también sin él, la causa es otra.",
                                      "The console didn't finish booting because this sysmodule closed. It is probably not compatible with this firmware. If it still crashes without it, the cause is something else.")
                                  : T("Es un sysmodule: un programa que se carga solo al encender. Es probable que esté desactualizado o que no sea compatible con este firmware.",
                                      "It is a sysmodule: a program that loads by itself when the console starts. It is probably outdated or not compatible with this firmware.");
                break;
            case Caso::Atributo:
                que = T("No pudo escribir en la tarjeta SD. Es probable que la carpeta atmosphere tenga mal puesto un atributo, algo común al copiarla desde una Mac.",
                        "It couldn't write to the SD card. The atmosphere folder probably has a wrong attribute, which is common after copying it from a Mac.");
                break;
            case Caso::AmsMitm:
                que = T("Es la parte que carga temas y mods. Es probable que no pueda leer o escribir en la tarjeta SD, o que falten archivos del pack.",
                        "This is the part that loads themes and mods. It probably can't read or write to the SD card, or files from the pack are missing.");
                break;
            case Caso::Exfat:
                que = T("Es probable que tu firmware no tenga el soporte para tarjetas en exFAT. La Switch funciona mejor en FAT32.",
                        "Your firmware probably doesn't have support for exFAT cards. The Switch works better with FAT32.");
                break;
            case Caso::Ajustes:
                que = T("Es probable que sea system_settings.ini, si lo editaste a mano o lo copiaste de otro pack. Si nunca lo tocaste, es más probable que se haya copiado mal.",
                        "It is probably system_settings.ini, if you edited it or copied it from another pack. If you never touched it, it was more likely copied incorrectly.");
                break;
            case Caso::Arranque:
                que = T("Falló el programa que prepara la consola al encender. Es probable que una actualización del firmware o del pack no haya terminado.",
                        "The program that prepares the console on startup failed. A firmware or pack update probably didn't finish.");
                break;
            case Caso::Nucleo:
                que = T("Es probable que sea un sysmodule o el overclock. Si se repite sin ellos, puede ser una pieza de la consola. Una sola vez no es preocupante.",
                        "It is probably a sysmodule or the overclock. If it happens without them, it may be a hardware part. If it only happens once, there is no need to worry.");
                break;
            case Caso::Sistema:
                que = al_encender ? T("La consola no terminó de arrancar. Es probable que falten archivos del pack, que sean de otra versión o que la tarjeta SD no se lea bien.",
                                      "The console didn't finish booting. Files from the pack are probably missing or from another version, or the SD card can't be read properly.")
                                  : T("Se cerró un programa que la consola necesita. Es probable que lo haya afectado un sysmodule o la tarjeta SD. Una sola vez no es preocupante.",
                                      "A program the console needs closed. A sysmodule or the SD card probably affected it. If it only happens once, there is no need to worry.");
                break;
        }
        u32 y = Parrafo(X, 146, AnchoMensaje, 35, que) + 20;

        /* Qué hacer. */
        Escribir(Chica, X, y, Tenue, T("Qué hacer", "What to do"));
        y += 34;
        const u32 sangria = AnchoTexto(Texto, "0.  ");
        u32 num = 0;
        const auto Paso = [&](const char *s, const char *n = "") {
            const char cifra[] = { static_cast<char>('1' + num++), '.', '\0' };
            Escribir(Texto, X, y, Blanco, cifra);
            y = Parrafo(X + sangria, y, AnchoMensaje - sangria, 34, Armar(s, n)) + 3;
        };
        const auto PasoRescate = [&](const char *es, const char *en, const char *n = "") {
            Paso(g_sd.clasico ? T("Toca «More Configs» y abre «RESCATE».", "Tap «More Configs» and open «RESCATE».")
                              : T("Toca «Rescate».", "Tap «Rescue»."));
            Paso(T(es, en), n);
        };

        #if defined(OQB_ERISTA)
        /* En las V1, POWER vuelve a encender Atmosphère sin pasar por Hekate. */
        Paso(T("Mantén POWER 12 segundos para apagarla y entra a Hekate.", "Hold POWER for 12 seconds to turn it off, then open Hekate."));
        #else
        Paso(T("Pulsa POWER para reiniciar y volver a Hekate.", "Press POWER to restart and go back to Hekate."));
        #endif
        switch (caso) {
            case Caso::Sysmodule: {
                if (g_sd.rescate) {
                    PasoRescate("Entra a «Sysmodules» y apaga %.", "Go to «Sysmodules» and turn off %.", nombre != nullptr ? nombre : T("el que falla", "the one that fails"));
                } else {
                    char carpeta[17];
                    for (u32 i = 0; i < 16; ++i) {
                        carpeta[i] = "0123456789ABCDEF"[(id >> (60 - 4 * i)) & 0xF];
                    }
                    carpeta[16] = '\0';
                    Paso(T("Toca «SD al PC» y borra la carpeta atmosphere/contents/%.", "Connect the SD card to a computer and delete the folder atmosphere/contents/%."), carpeta);
                }
                bool del_pack = false;
                for (const auto &s : Sysmodules) {
                    del_pack = del_pack || (s.id == id && s.del_pack);
                }
                Paso(del_pack ? T("Arranca la consola y actualiza el HATS PACK.", "Boot the console and update the HATS PACK.")
                              : T("Busca una versión para este firmware antes de volver a usarlo.", "Look for a version made for this firmware before using it again."));
                break;
            }
            case Caso::Atributo:
                Paso(T("En Herramientas, toca «Fix Archive Bit».", "In Tools, tap «Fix Archive Bit»."));
                Paso(T("Arranca la consola otra vez.", "Boot the console again."));
                break;
            case Caso::Exfat:
                Paso(T("Actualiza el HATS PACK con OQB Updater PC y prueba otra vez.", "Update the HATS PACK with OQB Updater PC and try again."));
                Paso(T("Si se repite, hay que pasar la tarjeta a FAT32. Eso borra todo: escanea el QR antes para guardar tus partidas.", "If it happens again, the card has to be changed to FAT32. That erases everything: scan the QR code first to back up your saves."));
                break;
            case Caso::Ajustes:
                Paso(T("Toca «SD al PC» y conecta el cable.", "Connect the SD card to a computer."));
                Paso(T("En atmosphere/config, cambia el nombre de system_settings.ini y prueba otra vez.", "In atmosphere/config, rename system_settings.ini and try again."));
                break;
            case Caso::Arranque:
                Paso(T("Instala el HATS PACK otra vez con OQB Updater PC.", "Install the HATS PACK again with OQB Updater PC."));
                Paso(T("Si sigue igual, puede hacer falta reinstalar el firmware. El QR explica cómo.", "If nothing changes, the firmware may need to be reinstalled. The QR code explains how."));
                break;
            case Caso::AmsMitm:
            case Caso::Nucleo:
            case Caso::Sistema:
                if (g_sd.rescate) {
                    PasoRescate("Activa «Modo seguro»: apaga tema, sysmodules y overclock. Se puede deshacer.", "Turn on «Safe mode»: it turns off theme, sysmodules and overclock. It can be undone.");
                }
                Paso(T("Si se repite, instala el HATS PACK otra vez con OQB Updater PC.", "If it happens again, install the HATS PACK again with OQB Updater PC."));
                break;
        }

        /* QR de este error. El núcleo no apunta a un programa. */
        {
            using namespace ams::fatal::srv::oqb;
            constexpr u32 Lado = 6 * QrLado, QrX = Ancho - X - Lado - 12, QrY = 50;
            g_salida = g_texto;
            Poner("https://ohquebacan.com/errores-switch/#");
            if (caso == Caso::Ajustes) {
                const u32 desc = static_cast<u32>(c->gprs[0] >> 9) & 0x1FFF;
                const char codigo[] = { '2', '1', '0', '5', '-', static_cast<char>('0' + desc / 1000 % 10), static_cast<char>('0' + desc / 100 % 10), static_cast<char>('0' + desc / 10 % 10), static_cast<char>('0' + desc % 10), '\0' };
                Poner(codigo);
            } else {
                Poner("0x");
                PonerHex(c->error_desc, 3);
            }
            if (caso != Caso::Nucleo) {
                Poner("/");
                PonerHex(id, 16);
            }
            if (CrearQr(g_texto, g_qr)) {
                Rect(QrX - 12, QrY - 12, QrX + Lado + 12, QrY + Lado + 12, 255);
                for (u32 f = 0; f < static_cast<u32>(QrLado); ++f) {
                    for (u32 k = 0; k < static_cast<u32>(QrLado); ++k) {
                        if (g_qr[f][k]) {
                            Rect(QrX + k * 6, QrY + f * 6, QrX + (k + 1) * 6, QrY + (f + 1) * 6, 0);
                        }
                    }
                }
                const char *lineas[] = { T("Este error, explicado", "This error, explained"), T("Escanéalo con tu teléfono", "Scan it with your phone") };
                for (u32 i = 0; i < util::size(lineas); ++i) {
                    Escribir(Chica, QrX + Lado / 2 - AnchoTexto(Chica, lineas[i]) / 2, QrY + Lado + 28 + i * 28, i == 0 ? Blanco : Tenue, lineas[i]);
                }
            }
        }

        /* Barra inferior. */
        Rect(0, Alto - 88, Ancho, Alto - 86, Linea);
        g_salida = g_texto;
        Poner("Atmosphère OQB");
        if (guardado) {
            Poner(T("  ·  Informe guardado en la SD", "  ·  Report saved on the SD card"));
        }
        Poner("  ·  ohquebacan.com/errores-switch");
        Escribir(Chica, X, Alto - 57, Tenue, g_texto);

        const char *reiniciar = T("Reiniciar", "Restart");
        const u32 bx = Ancho - X - AnchoTexto(Texto, reiniciar) - 40;
        Letra(Texto, *Buscar(Texto, BotonPower), bx, Alto - 62, Blanco);
        Escribir(Texto, bx + 40, Alto - 62, Blanco, reiniciar);
    }

}
