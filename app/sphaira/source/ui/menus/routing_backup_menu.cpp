// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: respaldo de las rutas del USB dentro de la consola (de Nexus N4R2).
// El firmware guarda solo una copia de las tres tablas de rutas en una partida
// del sistema; desde aquí se ve su estado, se actualiza y se restaura si la SD
// perdió las suyas.
#include "nexus/routing_backup.hpp"
#include "nexus/index_recovery.hpp"
#include "nexus_traduccion.hpp"
#include "ui/sidebar.hpp"
#include "ui/option_box.hpp"
#include "ui/progress_box.hpp"
#include "app.hpp"
#include <cstdio>
namespace sphaira::nexusapp {
namespace {
void Mensaje(const std::string& texto, Result rc = 0) {
    std::string m = texto;
    if (R_FAILED(rc)) {
        char codigo[64]{};
        std::snprintf(codigo, sizeof(codigo), TR("\n\nCódigo para soporte: 0x%08X"), rc);
        m += codigo;
    }
    App::Push<ui::OptionBox>(m, TR("Cerrar"), [](auto) {});
}
void Restaurar() {
    auto plan = std::make_shared<RecoveryPlan>();
    App::Push<ui::ProgressBox>(0, TR("Revisar el respaldo"), TR("Se revisa antes de cambiar nada"),
        [plan](ui::ProgressBox* p) { return ScanConsoleRoutingRestore(p, *plan); },
        [plan](Result rc) {
            if (R_FAILED(rc)) { Mensaje(plan->detail, rc); return; }
            App::Push<ui::OptionBox>(plan->detail, TR("Cancelar"), TR("Restaurar"), 0, [plan](auto elegido) {
                if (!elegido || *elegido != 1) return;
                App::Push<ui::ProgressBox>(0, TR("Restaurar las rutas del USB"), TR("Tus juegos y partidas se quedan"),
                    [plan](ui::ProgressBox* p) { return ApplyConsoleRoutingRestore(p, *plan); },
                    [plan](Result r) { Mensaje(plan->detail, r); });
            });
        },
        ui::ProgressBoxOption::None, nexus::safety::Operation::ReadOnly);
}
}  // namespace

void DisplayConsoleRoutingBackup() {
    auto menu = std::make_unique<ui::Sidebar>(TR("Respaldo de las rutas del USB"), TR("Guardado en la consola, aparte de tus partidas"),
                                              ui::Sidebar::Side::RIGHT);
    menu->Add<ui::SidebarEntryCallback>(TR("Ver el estado del respaldo"), [] {
        auto estado = std::make_shared<nexus::routing_backup::Status>();
        App::Push<ui::ProgressBox>(0, TR("Revisar el respaldo"), TR("Leyendo la partida del sistema"),
            [estado](ui::ProgressBox*) { return QueryConsoleRoutingBackup(*estado); },
            [estado](Result rc) {
                if (R_FAILED(rc)) {
                    Mensaje(TR("No se pudo leer el respaldo de la consola. Probablemente el Atmosphère que arrancó no es el de esta versión de Nexus Bacán: reinstálalo desde OQB Updater. Tus juegos y partidas no se tocaron."), rc);
                    return;
                }
                std::string t = (estado->flags & 1)
                    ? TR("Esta consola tiene un respaldo revisado de las rutas del USB.\n\nSi se borra la carpeta atmosphere de la SD, sirve para recuperar las rutas: reinstala Nexus Bacán y después elige «Restaurar las rutas que faltan».")
                    : TR("Todavía no hay respaldo. Se guarda solo al arrancar, cuando las rutas están bien. También puedes elegir «Guardar las rutas ahora».");
                if (estado->last_result)
                    t += TR("\n\nEl último intento de guardar no terminó, así que se mantuvo el respaldo anterior. Revisa la biblioteca del USB con Reparar y vuelve a guardar.");
                Mensaje(t);
            },
            ui::ProgressBoxOption::None, nexus::safety::Operation::ReadOnly);
    }, false, TR("Si esta sysNAND o emuNAND tiene una copia válida"));
    menu->Add<ui::SidebarEntryCallback>(TR("Guardar las rutas ahora"), [] {
        App::Push<ui::ProgressBox>(0, TR("Guardar el respaldo"), TR("Revisando las rutas actuales"),
            [](ui::ProgressBox*) { return CheckpointConsoleRoutingBackup(); },
            [](Result rc) {
                Mensaje(R_SUCCEEDED(rc)
                    ? TR("Respaldo al día, guardado en la partida propia de Nexus en esta consola. Los cambios nuevos se respaldan solos.")
                    : TR("No se pudieron respaldar las rutas actuales; se mantuvo el respaldo anterior. Probablemente hay algo a medias en la biblioteca del USB: revísala con Reparar y vuelve a intentarlo."), rc);
            });
    }, false, TR("Actualiza el respaldo ya. No copia juegos, llaves, permisos ni partidas."));
    menu->Add<ui::SidebarEntryCallback>(TR("Restaurar las rutas que faltan"), [] { Restaurar(); }, false,
                                        TR("Revisa el respaldo contra esta consola y el USB conectado antes de restaurar"));
    menu->Add<ui::SidebarEntryCallback>(TR("¿Qué se respalda?"), [] {
        Mensaje(TR("Las tres tablas de rutas del USB.\n\nVan en una partida del sistema propia de Nexus, con dos revisiones comprobadas. No incluye juegos, llaves, permisos ni partidas. Cada sysNAND o emuNAND tiene su respaldo.\n\nBorrar la carpeta atmosphere no lo borra; borrar o rehacer la emuNAND, sí.\n\nRestaurar solo completa las rutas que faltan: las que ya están se quedan. Para arreglar esas, usa Reparar."));
    }, false, TR("Qué guarda y qué no"));
    App::Push(std::move(menu));
}
}  // namespace sphaira::nexusapp
