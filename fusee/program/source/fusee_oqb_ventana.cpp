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
/* OQB: la misma ventana de error de mariko_fatal, para las consolas V1. Va aparte, al final de
   package3, y solo se carga en IRAM cuando hay un error que mostrar. */
#define OQB_ERISTA 1
#include "../../../exosphere/mariko_fatal/source/fatal_oqb.cpp"
#include "../../../stratosphere/fatal/source/fatal_oqb_qr.cpp"

namespace ams::nxboot {

    void VentanaError(u32 *frame_buffer, const ams::impl::FatalErrorContext *f_ctx, bool guardado) {
        secmon::fatal::oqb::RevisarSd(f_ctx->program_id);
        secmon::fatal::oqb::Dibujar(frame_buffer, f_ctx, guardado);
    }

}
