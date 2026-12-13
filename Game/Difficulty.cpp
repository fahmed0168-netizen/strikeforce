#include "Game/Difficulty.h"

#include <algorithm>

namespace sf {
namespace {

struct DifficultyRow {
    const char* name;
    const char* key;
    float reactionTime;
    float accuracyDegrees;
    float viewDistance;
    float hearingRadius;
    float turnRateDegrees;
    float loseSightTime;
    float preferredRange;
    float calloutRange;
    bool grenadeJudgement;
};

// The spread is deliberately wide: a recruit has to be beatable by someone who
// has never played a shooter, and an elite bot has to punish standing in the
// open. Reaction time is the biggest lever, then accuracy, then how hard it
// hits.
// Accuracy is the lever now that every bot fires its weapon's real damage at its
// real rate: a bot's aim wanders by this many degrees, and that is what makes a
// recruit miss and an elite not. The numbers were set by measuring the duel
// table, not by taste.
const DifficultyRow kRows[kDifficultyCount] = {
    // Callout range is the teamwork lever, kept separate from accuracy: a recruit
    // fights alone, a regular shares a room, an elite shares the map.
    // Grenade judgement is a decision, so a recruit does not have it: it never
    // flashes, which is what "basic decisions" has to mean if it means anything.
    {"RECRUIT", "recruit", 0.75f, 7.5f, 52.0f, 18.0f, 150.0f, 0.9f, 10.0f, 0.0f, false},
    {"REGULAR", "regular", 0.45f, 4.2f, 70.0f, 28.0f, 260.0f, 1.4f, 14.0f, 16.0f, true},
    {"VETERAN", "veteran", 0.30f, 2.4f, 78.0f, 34.0f, 300.0f, 1.9f, 16.0f, 26.0f, true},
    {"ELITE", "elite", 0.20f, 1.3f, 88.0f, 42.0f, 360.0f, 2.4f, 18.0f, 36.0f, true},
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
    config.viewDistance = row.viewDistance;
    config.hearingRadius = row.hearingRadius;
    config.turnRateDegrees = row.turnRateDegrees;
    config.loseSightTime = row.loseSightTime;
    config.preferredRange = row.preferredRange;
    config.calloutRange = row.calloutRange;
    config.grenadeJudgement = row.grenadeJudgement;
    return config;
}

} // namespace sf
