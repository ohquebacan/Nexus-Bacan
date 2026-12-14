// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <switch.h>
namespace sphaira::nexusapp {
struct Game;
// Cosmetic errors are logged, never change install/move success or delete games.
Result UpdateHomeBadge(const Game&);
// Anota con qué estilo de insignia quedaron los íconos (tras revisarlos todos).
void GuardarEstiloInsignia();
Result EnableHomeBadges(bool enable);
}
