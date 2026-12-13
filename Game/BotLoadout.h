#pragma once

#include <string>

#include "Game/Difficulty.h"
#include "Game/Weapons.h"

namespace sf {

/// How much of its money a level is willing to spend on a weapon. A recruit
/// takes what it can get; an elite saves for the best gun it can afford.
float botSpendingFraction(Difficulty level);

/// Picks the weapon a bot carries, from the same database the player buys from.
/// The bot can only spend money it has, the level decides how much of it to
/// spend and which categories it prefers, and the choice is deterministic for a
/// given level, wallet and seed so a test can pin it down.
std::string selectBotWeapon(const WeaponDatabase& database, Difficulty level, int money,
                            unsigned seed);

} // namespace sf
