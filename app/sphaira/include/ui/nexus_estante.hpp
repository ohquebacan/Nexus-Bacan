// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: el Estante. Los juegos de Direct Play como cartuchos: se elige uno,
// entra en la ranura y se abre. Aquí está solo la escena (posiciones, animación y
// dibujo); abrir el juego y leer el USB le toca a quien la usa (estante_menu).
#pragma once
#include "nanovg.h"
#include "ui/nexus_estante_giro.hpp"
#include "ui/types.hpp"
#include <string>
#include <vector>

namespace sphaira::ui::estante {

struct Juego {
    u64 id{};
    std::string nombre;
    std::string tipo;   // «NSP», «XCI»… (vacío si no se sabe)
    u64 bytes{};        // lo que pesa en el USB (0 si no se sabe)
    bool fuera{};       // su archivo está en otro USB
};

// «9.7 GB», o «85 MB» si no llega a 0.1 GB. Vacío si no se sabe.
std::string Peso(u64 bytes, bool junto = false);
// El código impreso en el cartucho: «NX-XCI-9.7GB».
std::string Codigo(const Juego& j);

struct Escena {
    std::vector<Juego> juegos;
    size_t sel{};
    int puesto{-1};          // el que está en la ranura
    unsigned usb_state{};    // el de PolledData: 1 = conectado
    Ambiente ambiente{Ambiente::Clasico};
    Movimiento movimiento{Movimiento::Fila};
    // La portada ya cargada de un juego (0 si no hay): hace falta para inclinarla.
    std::function<int(u64)> imagen;

    void Iniciar(size_t elegido, int en_ranura);
    bool Ocupada() const { return fase != Fase::Quieta; }
    bool Abriendo() const { return fase == Fase::Abre || fase == Fase::Espera; }
    bool Jugable() const { return usb_state == 1 && sel < juegos.size() && !juegos[sel].fuera; }
    void Elegir(size_t i);
    // Falsos si no se pudo (ocupada, sin USB o ranura vacía).
    bool Jugar();
    bool Sacar();
    void Paso(float dt);
    // Pasa al ambiente siguiente (falso si hay un juego entrando o saliendo).
    bool OtroAmbiente();
    // La manera siguiente (1) o anterior (-1) de presentar los juegos.
    bool OtroMovimiento(int paso);
    // La palanca, de -1 a 1: gira el elegido (x) y lo vuelca (y). Al soltarla se queda un
    // momento como quedó y vuelve solo de frente.
    void Palanca(float x, float y) { palanca_x = x; palanca_y = y; }
    // Media vuelta de un envión, para verle el dorso sin palanca.
    void MediaVuelta();
    // Verdadero una sola vez: la pantalla ya está en negro y toca abrir juegos[sel].
    bool TocaAbrir();
    // No se abrió: vuelve al estante con la ranura vacía.
    void NoAbrio();
    // El cartucho que está bajo el dedo, o -1.
    int Bajo(float x, float y) const;
    // La foto de los ambientes realistas, a pantalla completa (nada en el Clásico).
    void DibujarFondo(NVGcontext* vg, const Laminas& lam) const;
    // con_fondo: la foto ya está puesta detrás de la cabecera; si no, va solo entre las dos líneas.
    void Dibujar(NVGcontext* vg, const Laminas& lam, const Portada& portada, bool con_fondo) const;
    // Encima de todo: la portada crece y la pantalla queda en negro, donde empieza el juego.
    void DibujarApertura(NVGcontext* vg, const Laminas& lam, const Portada& portada) const;

private:
    enum class Fase { Quieta, Saca, Guarda, Sube, Entra, Golpe, Abre, Espera, Cierra };
    struct Lugar { float x, y, s; };
    Lugar En(float d) const;
    float Alto() const { const auto r = RealDe(ambiente); return r ? r->h : 276; }
    float Dentro() const;
    Lugar DeCartucho(size_t i) const;
    void Pasar(Fase f) { fase = f; t = 0; }
    void Cartucho(NVGcontext* vg, size_t i, const Laminas& lam, const Portada& portada) const;
    void Escenario(NVGcontext* vg, const Laminas& lam, const Portada& portada) const;
    void EscenarioReal(NVGcontext* vg, const Real& r, const Laminas& lam, const Portada& portada) const;
    void PiezaReal(NVGcontext* vg, const Real& r, size_t i, const Laminas& lam, const Portada& portada) const;
    void Acercar(NVGcontext* vg) const;
    std::string Letrero(bool corto) const;
    // Las tarjetas en 3D: todos los movimientos menos la Fila.
    bool Gira() const { return movimiento != Movimiento::Fila; }
    float Corte() const { return RealDe(ambiente) ? 534 : 548; }
    Pose PoseDe(size_t i, float atras = 0) const;
    void Girando(NVGcontext* vg, const Laminas& lam, const Portada& portada, bool cerca) const;
    void Dibuja3D(NVGcontext* vg, size_t i, Pose p, const Laminas& lam, const Portada& portada, bool estela) const;
    void Persigue(float dt);
    bool Suelto(size_t i) const { return i == mirado && int(i) != puesto && (giro != 0 || vuelco != 0); }
    void Voltea(float dt);
    void Hueco(NVGcontext* vg, const Lugar& l) const;

    Fase fase{Fase::Quieta};
    float t{};               // segundos en esta fase
    float pos{};             // la posición del carrusel, que persigue a sel
    float tenue{1};          // opacidad de los demás mientras uno entra
    bool despues{};          // al terminar de sacar, meter el elegido
    bool pedido{};
    float reloj{};           // para lo que se mueve solo en el fondo
    float cambio{9};         // segundos desde que cambió de ambiente
    float cambio_mov{9};     // y de movimiento
    float vel{};             // con qué velocidad se desliza el carrusel
    float llega{};           // las tarjetas entran volando al abrir y al cambiar de movimiento
    size_t visto{};          // el último elegido, para notar que cambió
    float palanca_x{}, palanca_y{};
    size_t mirado{};         // a cuál giró la palanca
    float giro{}, vuelco{}, giro_v{}, vuelco_v{};
    float suelta{9};         // segundos desde que se soltó
    struct { bool va{}; size_t de{}, a{}; float lado{}, t{}; Pose desde; } vuelo;   // «¡Fium!»
};

} // namespace sphaira::ui::estante
