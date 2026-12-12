#pragma once

#include <string>

#include "Game/Bot.h"

namespace sf {

/// How hard the bots play. One preset per level, every number a balance value
/// for this game, not a claim about anyone else's.
enum class Difficulty { Recruit, Regular, Veteran, Elite };

constexpr int kDifficultyCount = 4;

/// The name shown on the settings row.
const char* difficultyName(Difficulty level);
/// The lowercase name written to the settings file.
const char* difficultyKey(Difficulty level);
/// Reads the lowercase name. Returns Regular when the text is not a level.
Difficulty difficultyFromKey(const std::string& key);
/// Steps through the levels, wrapping at both ends.
Difficulty nextDifficulty(Difficulty level, int direction);

/// The bot config for a level. Everything a bot is allowed to be good at lives
/// here, so a level is one row of numbers and nothing else has to know about it.
BotConfig difficultyConfig(Difficulty level);

} // namespace sf
