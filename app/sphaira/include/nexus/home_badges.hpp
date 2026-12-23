// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <switch.h>
#include <vector>
namespace sphaira::nexusapp {
struct Game;
// Cosmetic errors are logged, never change install/move success or delete games.
Result UpdateHomeBadge(const Game&);
// Repinta la insignia de los juegos que ya la tienen (al cambiar de tema).
Result RepintarInsignias();
// Hace que el HOME vuelva a pedir el ícono de cada juego con insignia.
void AvisarAlHome();
// Repinta el ícono de Nexus Bacán en el HOME con el color elegido.
Result RepintarIconoApp();
Result EnableHomeBadges(bool enable);
// Ícono guardado en la SD de un juego cuyo USB no está. Solo lee; false si no hay.
bool IconoGuardado(u64 id,std::vector<u8>& jpeg);
}
