#include "Game/Difficulty.h"

#include <algorithm>

namespace sf {
namespace {

struct DifficultyRow {
    const char* name;
    const char* key;
    float reactionTime;
    float accuracyDegrees;
    float fireInterval;
    float damagePerShot;
    float viewDistance;
    float hearingRadius;
    float turnRateDegrees;
    float loseSightTime;
    float preferredRange;
};

// The spread is deliberately wide: a recruit has to be beatable by someone who
// has never played a shooter, and an elite bot has to punish standing in the
// open. Reaction time is the biggest lever, then accuracy, then how hard it
// hits.
const DifficultyRow kRows[kDifficultyCount] = {
    {"RECRUIT", "recruit", 0.90f, 7.0f, 0.34f, 6.0f, 45.0f, 16.0f, 150.0f, 0.8f, 10.0f},
    {"REGULAR", "regular", 0.45f, 2.6f, 0.22f, 9.0f, 70.0f, 28.0f, 260.0f, 1.4f, 14.0f},
    {"VETERAN", "veteran", 0.30f, 1.7f, 0.18f, 11.0f, 78.0f, 34.0f, 300.0f, 1.9f, 16.0f},
    {"ELITE", "elite", 0.20f, 1.1f, 0.15f, 13.0f, 88.0f, 42.0f, 360.0f, 2.4f, 18.0f},
};

int rowIndex(Difficulty level) {
    return std::clamp(static_cast<int>(level), 0, kDifficultyCount - 1);
}

} // namespace

const char* difficultyName(Difficulty level) { return kRows[rowIndex(level)].name; }
const char* difficultyKey(Difficulty level) { return kRows[rowIndex(level)].key; }

Difficulty difficultyFromKey(const std::string& key) {
    for (int i = 0; i < kDifficultyCount; ++i) {
        if (key == kRows[i].key) return static_cast<Difficulty>(i);
    }
    return Difficulty::Regular;
}

Difficulty nextDifficulty(Difficulty level, int direction) {
    const int count = kDifficultyCount;
    int index = (rowIndex(level) + direction) % count;
    if (index < 0) index += count;
    return static_cast<Difficulty>(index);
}

BotConfig difficultyConfig(Difficulty level) {
    const DifficultyRow& row = kRows[rowIndex(level)];
    BotConfig config;
    config.reactionTime = row.reactionTime;
    config.accuracyDegrees = row.accuracyDegrees;
    config.fireInterval = row.fireInterval;
    config.damagePerShot = row.damagePerShot;
    config.viewDistance = row.viewDistance;
    config.hearingRadius = row.hearingRadius;
    config.turnRateDegrees = row.turnRateDegrees;
    config.loseSightTime = row.loseSightTime;
    config.preferredRange = row.preferredRange;
    return config;
}

} // namespace sf
