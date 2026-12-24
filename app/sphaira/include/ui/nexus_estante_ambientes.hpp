// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: los ambientes del Estante. El Clásico usa los colores del tema; los
// realistas son una foto (render 3D hecho en Blender) con las piezas a juego:
//   romfs:/estante/<n>.jpg         el lugar, con el lector ya puesto en la mesa
//   romfs:/estante/<n>-pieza.png   el cartucho; deja ver la portada, que va debajo
//   romfs:/estante/<n>-suelo.png   su sombra y su reflejo sobre la mesa, de frente
//   romfs:/estante/<n>-reflejo.png solo el reflejo, para cuando gira (nexus_estante_giro)
//   romfs:/estante/<n>-dorso.png  la pieza por detrás (el Clásico usa la de la sala)
//
// Cuidado con cuánto se dibuja: el NanoVG de la consola guarda 128 KB de órdenes por
// cuadro y pasarse cierra la app.
#pragma once
#include "nanovg.h"
#include "ui/types.hpp"
#include <functional>

namespace sphaira::ui::estante {

// Dibuja la portada de un juego (x, y, lado, esquinas redondas).
using Portada = std::function<void(NVGcontext*, float, float, float, u64, float)>;

enum class Ambiente : int { Clasico, Sala, Neon, Total };

// Imágenes ya cargadas del ambiente en uso (0 = no hay). El Clásico solo usa la pieza.
// «giro» es la pieza con margen, para las tarjetas en 3D (en los realistas, la misma).
struct Laminas { int fondo{}, pieza{}, suelo{}, reflejo{}, giro{}, dorso{}; };

// Medidas de un ambiente realista. Las de la pieza, desde el centro de su base.
struct Real {
    const char* archivo;
    float h, r;                    // alto y esquinas de la pieza (el ancho es el mismo en todas)
    float arte_y, arte, arte_r;    // portada: borde de arriba, lado y esquinas
    float codigo_y, codigo;        // código impreso: altura y tamaño
    unsigned tinta_codigo, tinta_letrero;
    float sombra;                  // cuánto oscurece la mesa
    unsigned cuerpo_claro, cuerpo_oscuro;   // el plástico, visto de canto
};
// Nulo en el Clásico.
const Real* RealDe(Ambiente a);
// Las mismas medidas, también para el Clásico.
const Real& MedidaDe(Ambiente a);
const char* NombreDe(Ambiente a);

// Lo que se mueve solo encima de la foto: polvo en la luz o el pulso del neón.
void Brillo(NVGcontext* vg, Ambiente a, float reloj);
void Aire(NVGcontext* vg, Ambiente a, float reloj);

} // namespace sphaira::ui::estante
