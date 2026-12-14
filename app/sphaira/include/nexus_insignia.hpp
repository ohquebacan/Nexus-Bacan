// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: la insignia USB de los iconos es un PNG de 256x256 con
// transparencia que se pone encima del icono del juego. Si hay uno en
// /config/nexusmanager/insignia-usb.png se usa ese; si no, el de la app.
#pragma once
#include <cstddef>
#include <cstdint>
namespace sphaira::insignia {
// Carga el PNG (llamar en el hilo principal al abrir la app).
void Precargar();
// Pone la insignia sobre un icono RGBA de 256 o 174 px. Si no hay PNG
// cargado usa la insignia dibujada original de Nexus.
bool Aplicar(std::uint8_t* rgba, std::size_t bytes, unsigned size);
// Número que cambia cuando cambia cómo se ve la insignia (estilo o colores del
// tema); los íconos guardados con otro estilo se vuelven a pintar.
std::uint32_t Estilo();
// Color de la placa elegido aparte del tema (0xRRGGBB), o -1 si sigue al tema.
int ColorElegido();
// Lo guarda en /config/nexusmanager/insignia-color.txt y repinta la insignia.
void ElegirColor(int rgb);
// Color del ícono de Nexus Bacán en el HOME: -3 el original, -1 el del tema,
// o 0xRRGGBB. Se guarda en /config/nexusmanager/icono-app-color.txt.
int ColorApp();
void ElegirColorApp(int v);
// true si hay que pintarlo, con el color ya resuelto (el del tema incluido).
bool ColorAppActivo(std::uint32_t* rgb);
// Cambia el color de la U del ícono (RGBA) por rgb, conservando fondo y bordes.
void RecolorearIconoApp(std::uint8_t* rgba, std::size_t bytes, std::uint32_t rgb);
}
