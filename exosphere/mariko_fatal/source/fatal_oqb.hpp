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
#include <exosphere.hpp>

/* OQB: ventana de error del arranque, con el mismo diseño que la pantalla de error.
   Aquí no hay sistema: ni idioma, ni letra de la consola, ni otros programas. */
namespace ams::secmon::fatal::oqb {

    /* Lee de la SD lo que cambia el mensaje. Solo si la SD ya funcionó al guardar el informe. */
    void RevisarSd(u64 program_id);

    void Dibujar(u32 *frame_buffer, const ams::impl::FatalErrorContext *f_ctx, bool guardado);

}
