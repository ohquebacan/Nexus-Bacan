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
#include "fatal_oqb_sondeo.hpp"

/* OQB: pantalla de error en español, al estilo de los avisos de la consola.
   Lo que se sabe es el programa que cayó, el código y lo que hay en la SD, no la causa:
   por eso los textos hablan de lo más probable y dicen cuándo descartarlo. El detalle
   técnico (registros, backtrace) sigue en el informe de la SD. */
namespace ams::fatal::srv::oqb {

    #include "fatal_oqb_tablas.inc"

    struct DatosPantalla {
        u64 program_id;
        u32 modulo;
        u32 descripcion;
        bool version_distinta;
        bool ingles;                /* consola en un idioma que no es español */
        const char *nombre_proceso;
        const char *firmware;
        u32 ams_major;
        u32 ams_minor;
        u32 ams_micro;
        const Hallazgos &h;
    };

    struct Mensaje {
        Fallo fallo;
        char titulo[0x70];
        char que_paso[0x160];
        char pasos[4][0xE0];
        u32 num_pasos;
        struct {
            const char *nombre;
            char valor[0x30];
            bool pista;             /* apunta a la causa: va resaltado */
        } datos[4];
        u32 num_datos;
    };

    /* El mismo orden que usa la página de errores: así el QR lleva a la misma explicación. */
    Fallo Clasificar(u64 program_id, u32 modulo, u32 descripcion);

    void Redactar(const DatosPantalla &datos, Mensaje &out);

    /* Devuelve si todo cupo en su sitio (lo comprueban las pruebas de la Mac). */
    bool Dibujar(u16 *fb, size_t fb_pixeles, u32 (*offset)(u32, u32), const DatosPantalla &datos);

}
