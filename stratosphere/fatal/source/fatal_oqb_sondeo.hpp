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

/* OQB: lo que se revisa en la consola para decir cuál es la causa más probable (hay un
   tema, el juego tiene mods, cuántas veces ha fallado...). Cada grupo lleva su marca de
   «visto»: si la SD no responde a tiempo, la pantalla sale sin ese dato. */
namespace ams::fatal::srv::oqb {

    struct Hallazgos {
        u64 program_id;             /* el que falló, o el que se simula en el modo de prueba */
        bool es_prueba;
        char nombre_prueba[0x20];
        char nombre_app[0x40];      /* app de homebrew que cayó, si se sabe */

        bool hekate_visto;
        bool rescate;               /* está el payload Rescate */
        bool limpiar_tema;          /* está el payload anterior, Limpiar tema */
        bool inicio_clasico;        /* Hekate con el Inicio clásico */
        u8 idioma_hekate;           /* 0 español, 1 inglés, 2 portugués */

        bool home_visto;
        bool tema;
        bool menu;                  /* otro programa en lugar del menú HOME */

        bool contenido_visto;       /* atmosphere/contents/<programa> */
        bool mods;
        bool cheats;
        bool boot2;                 /* se carga al encender */
        char nombre[0x40];          /* cómo se llama, según su toolbox.json */

        bool sysmodules_vistos;
        u32 sysmodules;             /* cuántos se cargan al encender */

        bool fallos_vistos;         /* contando este */
        u32 en_24h, en_7d, total;

        bool emunand_vista;
        bool emunand;
        u32 encendida_s;
    };

    struct Peticion {
        u64 program_id;
        u64 lanzador;               /* quién avisó del fallo */
        u64 pc;                     /* dónde cayó, si lo dice el informe; 0 si no */
        os::Event *informe;         /* se avisa cuando el informe de este fallo ya está escrito */
    };

    /* Revisa la SD con un límite de tiempo. Nunca se queda esperando a una SD colgada. */
    void Sondear(const Peticion &peticion, Hallazgos &out);

    /* La revisión en sí, sin límite de tiempo (la usa Sondear en su propio hilo). */
    void RevisarSd(const Peticion &peticion);

}
