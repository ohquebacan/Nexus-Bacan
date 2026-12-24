// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: los juegos del Estante como tarjetas con grosor que giran en 3D, y las
// maneras de presentarlos (Movimiento). La cámara es la misma con que se hizo la foto
// de los ambientes realistas, así que pisan la mesa donde deben.
//
// NanoVG solo dibuja en plano: la perspectiva se logra partiendo cada imagen en pocas
// columnas. Son varias órdenes por tarjeta; ver el límite en nexus_estante_ambientes.hpp.
#pragma once
#include "ui/nexus_estante_ambientes.hpp"
#include <string>

namespace sphaira::ui::estante {

enum class Movimiento : int { Fila, CoverFlow, Fium, Abanico, Rueda, Diagonal, Total };
const char* NombreDe(Movimiento m);

// La mesa (altura en pantalla), los ojos (altura sobre la mesa) y a cuánto flota el elegido.
struct Camara { float suelo, ojos, flota; };
Camara CamaraDe(Ambiente a);

// Centro de la base de la tarjeta (y hacia arriba, z hacia el fondo), giro sobre sí
// misma, inclinación en el plano, tamaño, opacidad y luz. rx la vuelca hacia atrás y eje
// es a qué hondura del canto gira (0: la cara de adelante).
struct Pose { float x{}, y{}, z{}, ry{}, rz{}, e{1}, al{1}, luz{1}, rx{}, eje{}; };
Pose Mezcla(const Pose& a, const Pose& b, float k);

// d: a cuántos lugares está del centro (con signo).
Pose Lugar(Movimiento m, float d, const Camara& c);
// «¡Fium!»: el que llega girando desde su lado y el que sale volando con el golpe.
Pose Llega(float t, float lado, const Pose& desde, const Camara& c);
Pose Sale(float t, float lado, const Camara& c);
inline constexpr float kGrosor = 30;
inline constexpr float kFiumLlega = 0.44f, kFiumGolpe = 0.26f, kFiumTotal = 0.76f;

struct Punto { float x, y; };
struct Caja { float x0, y0, x1, y1; };
Caja CajaDe(const Camara& c, const Real& m, const Pose& p);

struct Tarjeta {
    u64 id{};
    std::string codigo;
    int portada{};          // imagen ya cargada (0: se pide con Portada)
    bool filo{};            // el borde de color del elegido (solo en el Clásico)
    float alfa_filo{};
    float corte{};          // en la ranura: no se dibuja debajo de esta altura (0 = entera)
    bool estela{};          // una copia tenue del rastro: sin detalles
    bool sombra{true};
};
void DibujarTarjeta(NVGcontext* vg, Ambiente a, const Laminas& lam, const Tarjeta& t, const Pose& p, const Portada& portada);

} // namespace sphaira::ui::estante
