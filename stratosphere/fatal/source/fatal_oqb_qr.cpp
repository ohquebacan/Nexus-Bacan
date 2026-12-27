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
#include <vapours.hpp>
#include "fatal_oqb_qr.hpp"

/* OQB: QR versión 5 con corrección M: dos bloques de 43 bytes con 24 de corrección.
   Alcanza para la dirección de la página de errores con el código, el programa y el
   firmware; una sola versión hace que el dibujo mida siempre lo mismo. */
namespace ams::fatal::srv::oqb {

    namespace {

        constexpr int DATOS = 86, BLOQUES = 2, POR_BLOQUE = 43, CORR = 24;
        constexpr int N = QrLado;
        constexpr u8 FIJO = 2; /* Marca los módulos que no llevan datos. */

        u8 gf_mul(u8 a, u8 b)
        {
            u32 r = 0;
            for (int i = 7; i >= 0; i--)
            {
                r = (r << 1) ^ ((r >> 7) * 0x11D);
                r ^= ((b >> i) & 1) * a;
            }
            return r;
        }

        void corregir(const u8 *datos, u8 *out)
        {
            u8 gen[CORR];
            std::memset(gen, 0, CORR);
            gen[CORR - 1] = 1;
            u8 raiz = 1;
            for (int i = 0; i < CORR; i++)
            {
                for (int j = 0; j < CORR; j++)
                {
                    gen[j] = gf_mul(gen[j], raiz);
                    if (j + 1 < CORR)
                        gen[j] ^= gen[j + 1];
                }
                raiz = gf_mul(raiz, 2);
            }
            std::memset(out, 0, CORR);
            for (int i = 0; i < POR_BLOQUE; i++)
            {
                u8 f = datos[i] ^ out[0];
                std::memmove(out, out + 1, CORR - 1);
                out[CORR - 1] = 0;
                for (int j = 0; j < CORR; j++)
                    out[j] ^= gf_mul(gen[j], f);
            }
        }

        void cuadro(u8 m[N][N], int cy, int cx, int r)
        {
            for (int dy = -r; dy <= r; dy++)
                for (int dx = -r; dx <= r; dx++)
                {
                    int y = cy + dy, x = cx + dx, a = dy < 0 ? -dy : dy, b = dx < 0 ? -dx : dx, d = a > b ? a : b;
                    if (y >= 0 && y < N && x >= 0 && x < N)
                        m[y][x] = FIJO | (r == 4 ? d != 2 && d != 4 : d != 1);
                }
        }

        void formato(u8 m[N][N], int mascara)
        {
            u32 dato = mascara, resto = dato; /* Corrección M = 00. */
            for (int i = 0; i < 10; i++)
                resto = (resto << 1) ^ ((resto >> 9) * 0x537);
            u32 bits = (dato << 10 | resto) ^ 0x5412;
            for (int i = 0; i < 15; i++)
            {
                u8 v = FIJO | ((bits >> i) & 1);
                if (i < 6)
                    m[i][8] = v;
                else if (i < 8)
                    m[i + 1][8] = v;
                else if (i == 8)
                    m[8][7] = v;
                else
                    m[8][14 - i] = v;
                if (i < 8)
                    m[8][N - 1 - i] = v;
                else
                    m[N - 15 + i][8] = v;
            }
            m[N - 8][8] = FIJO | 1;
        }

        int en_mascara(int k, int y, int x)
        {
            switch (k)
            {
            case 0: return (x + y) % 2 == 0;
            case 1: return y % 2 == 0;
            case 2: return x % 3 == 0;
            case 3: return (x + y) % 3 == 0;
            case 4: return (x / 3 + y / 2) % 2 == 0;
            case 5: return x * y % 2 + x * y % 3 == 0;
            case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
            default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
            }
        }

        /* Cuánto cuesta leerlo: tiras largas, bloques de 2×2, falsas esquinas y exceso de negro. */
        int costo(u8 m[N][N])
        {
            int c = 0, negros = 0;
            for (int eje = 0; eje < 2; eje++)
                for (int a = 0; a < N; a++)
                {
                    int tira = 0, ant = -1;
                    u32 h = 0;
                    for (int b = 0; b < N; b++)
                    {
                        int v = (eje ? m[b][a] : m[a][b]) & 1;
                        tira = v == ant ? tira + 1 : 1;
                        ant = v;
                        if (tira == 5)
                            c += 3;
                        else if (tira > 5)
                            c++;
                        h = ((h << 1) | v) & 0x7FF;
                        if (b >= 10 && (h == 0x05D || h == 0x5D0))
                            c += 40;
                    }
                }
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++)
                {
                    int v = m[y][x] & 1;
                    negros += v;
                    if (y && x && v == (m[y - 1][x] & 1) && v == (m[y][x - 1] & 1) && v == (m[y - 1][x - 1] & 1))
                        c += 3;
                }
            int d = negros * 20 - N * N * 10;
            return c + (d < 0 ? -d : d) / (N * N) * 10;
        }

    }

    bool CrearQr(const char *texto, u8 m[QrLado][QrLado])
    {
        u32 n = std::strlen(texto);
        if (n > DATOS - 2)
            return false;

        /* Modo byte (4 bits), largo (8 bits) y el texto, corrido medio byte. */
        u8 d[DATOS];
        std::memset(d, 0, sizeof(d));
        d[0] = 0x40 | n >> 4;
        d[1] = n << 4;
        for (u32 i = 0; i < n; i++)
        {
            d[i + 1] |= (u8)texto[i] >> 4;
            d[i + 2] = (u8)texto[i] << 4;
        }
        for (u32 i = n + 2, k = 0; i < DATOS; i++, k++)
            d[i] = k & 1 ? 0x11 : 0xEC;

        u8 corr[BLOQUES][CORR], todo[(POR_BLOQUE + CORR) * BLOQUES];
        int t = 0;
        for (int b = 0; b < BLOQUES; b++)
            corregir(d + b * POR_BLOQUE, corr[b]);
        for (int i = 0; i < POR_BLOQUE; i++)
            for (int b = 0; b < BLOQUES; b++)
                todo[t++] = d[b * POR_BLOQUE + i];
        for (int i = 0; i < CORR; i++)
            for (int b = 0; b < BLOQUES; b++)
                todo[t++] = corr[b][i];

        std::memset(m, 0, N * N);
        for (int i = 0; i < N; i++)
            m[6][i] = m[i][6] = FIJO | !(i & 1);
        cuadro(m, 3, 3, 4);
        cuadro(m, 3, N - 4, 4);
        cuadro(m, N - 4, 3, 4);
        cuadro(m, 30, 30, 2);
        formato(m, 0);

        /* Los datos suben y bajan en columnas de dos, de derecha a izquierda. */
        int k = 0;
        for (int der = N - 1; der >= 1; der -= 2)
        {
            if (der == 6)
                der = 5;
            for (int v = 0; v < N; v++)
                for (int j = 0; j < 2; j++)
                {
                    int x = der - j, y = ((der + 1) & 2) == 0 ? N - 1 - v : v;
                    if (m[y][x] & FIJO)
                        continue;
                    if (k < t * 8)
                        m[y][x] = (todo[k >> 3] >> (7 - (k & 7))) & 1;
                    k++;
                }
        }

        int mejor = 0, menos = 1 << 30;
        for (int paso = 0; paso < 9; paso++)
        {
            int q = paso < 8 ? paso : mejor;
            formato(m, q);
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++)
                    if (!(m[y][x] & FIJO))
                        m[y][x] ^= en_mascara(q, y, x);
            if (paso == 8)
                break;
            int c = costo(m);
            if (c < menos)
                menos = c, mejor = q;
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++)
                    if (!(m[y][x] & FIJO))
                        m[y][x] ^= en_mascara(q, y, x);
        }
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                m[y][x] &= 1;
        return true;
    }

}
