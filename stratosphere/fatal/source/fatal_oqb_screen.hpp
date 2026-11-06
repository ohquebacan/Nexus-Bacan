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
#pragma once
#include <stratosphere.hpp>

/* OQB: pantalla de error en español, al estilo de los avisos de la consola.
   Lo que se ve es el programa que cayó y el código, no la causa: por eso
   los textos hablan de lo más probable y dicen cuándo descartarlo. El
   detalle técnico (registros, backtrace) sigue en el informe de la SD. */
namespace ams::fatal::srv::oqb {

    struct DatosPantalla {
        u64 program_id;
        u32 modulo;
        u32 descripcion;
        bool version_distinta;
        bool ingles;                /* consola en un idioma que no es español */
        const char *nombre_proceso;
        const char *nombre_app;     /* app de homebrew que cayó, si se sabe */
        const char *firmware;
        u32 ams_major;
        u32 ams_minor;
        u32 ams_micro;
    };

    struct Mensaje {
        char titulo[96];
        const char *cuerpo;
        const char *codigo;         /* qué significa el código, si se conoce */
        const char *pasos[4];
    };

    void ElegirMensaje(const DatosPantalla &datos, Mensaje &out);

    void Dibujar(u16 *fb, size_t fb_pixeles, u32 (*offset)(u32, u32), const DatosPantalla &datos);

}
