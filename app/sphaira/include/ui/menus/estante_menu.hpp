// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/menus/menu_base.hpp"
#include "ui/nexus_estante.hpp"

namespace sphaira::ui::menu::estantemenu {

// Lo que pone Nexus Manager, que sigue abierto debajo de esta pantalla.
struct Datos {
    std::vector<estante::Juego> juegos;
    estante::Portada portada;
    // La imagen de la portada de un juego (0 si todavía no hay).
    std::function<int(u64)> imagen;
    // Nombre ya cargado de un juego (vacío mientras no se sepa).
    std::function<std::string(u64)> nombre;
    // Deja libre el USB antes de abrir. Con texto vacío se abre; si no, dice qué pasa
    // y si igual vale la pena intentarlo.
    struct Aviso { std::string texto; bool intentar{}; };
    std::function<Aviso(u64)> preparar;
    // Pone al día el peso y si está en otro USB, cuando ya se sabe (o siempre, si se pide).
    std::function<void(std::vector<estante::Juego>&, bool)> al_dia;
};

struct Menu final : MenuBase {
    explicit Menu(Datos datos);
    ~Menu();
    const char* GetShortTitle() const override { return "Estante"; }
    void Update(Controller*, TouchInfo*) override;
    void Draw(NVGcontext*, Theme*) override;
    bool DibujarFondo(NVGcontext*) override;

private:
    void Botones();
    void Cargar();
    void Soltar();
    void Nombres();
    void Ordenar(u64 elegido, u64 en_ranura);
    void Abrir();
    void Lanzar(u64 id);
    void Guardar(u64 id) const;

    Datos d;
    estante::Escena escena;
    estante::Laminas lam;   // solo las del ambiente en uso
    double ultimo{};
    double pedido{};        // cuándo se le pidió a la consola abrir el juego
    bool movio{};           // ya eligió algo: los nombres que lleguen no reordenan
    bool nombres_listos{};
    bool con_palanca{};     // la derecha está fuera del centro
    bool arrastra{};
    size_t arrastra_desde{};
    std::string firma;      // lo que muestra el pie, para no rehacerlo en cada cuadro
};

} // namespace sphaira::ui::menu::estantemenu
