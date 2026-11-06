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

/* OQB: QR de https://ohquebacan.com/errores-switch/ (segno, corrección M, versión 3). Una fila por entrada, el bit 0 es la columna 0. */
constexpr u32 OqbQrSize = 29;

constexpr const u64 OqbQrRows[] = {
    0x000000001FDEFE7FULL,
    0x0000000010549241ULL,
    0x000000001753805DULL,
    0x000000001744965DULL,
    0x000000001745DA5DULL,
    0x00000000104C9D41ULL,
    0x000000001FD5557FULL,
    0x00000000001EC200ULL,
    0x0000000000A80769ULL,
    0x0000000012773B0EULL,
    0x000000000FAF64EDULL,
    0x000000000C90E911ULL,
    0x000000001AF3CCDCULL,
    0x00000000003E2190ULL,
    0x000000001F447153ULL,
    0x000000000AF31E80ULL,
    0x0000000008B3396DULL,
    0x0000000012F3760AULL,
    0x0000000019525579ULL,
    0x0000000019DF4710ULL,
    0x0000000005F816CDULL,
    0x000000001D1F4500ULL,
    0x000000000957027FULL,
    0x000000001F11C941ULL,
    0x0000000019F3985DULL,
    0x000000000FCB335DULL,
    0x000000001702245DULL,
    0x00000000093E6841ULL,
    0x000000000AF33B7FULL,
};

static_assert(util::size(OqbQrRows) == OqbQrSize, "QR definition!");
