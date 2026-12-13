#include "Game/BotLoadout.h"

#include <algorithm>
#include <vector>

namespace sf {
namespace {

/// The order a level likes weapon categories in, best first. The first category
/// it can afford wins; if it cannot afford any of them it falls back to the most
/// expensive weapon its money reaches.
const char* categoryAt(Difficulty level, int index, int* count) {
    static const char* kRecruit[] = {"smg", "pistol", "shotgun"};
    static const char* kRegular[] = {"assault_rifle", "smg", "shotgun", "pistol"};
    static const char* kVeteran[] = {"assault_rifle", "sniper_rifle", "smg", "shotgun"};
    static const char* kElite[] = {"machine_gun", "assault_rifle", "sniper_rifle", "smg"};
    const char** list = kRegular;
    switch (level) {
        case Difficulty::Recruit: list = kRecruit; *count = 3; break;
        case Difficulty::Veteran: list = kVeteran; *count = 4; break;
        case Difficulty::Elite: list = kElite; *count = 4; break;
        case Difficulty::Regular:
        default: list = kRegular; *count = 4; break;
    }
    if (index < 0 || index >= *count) return nullptr;
    return list[index];
}

} // namespace

float botSpendingFraction(Difficulty level) {
    switch (level) {
        case Difficulty::Recruit: return 0.55f;
        case Difficulty::Regular: return 0.75f;
        case Difficulty::Veteran: return 0.9f;
        case Difficulty::Elite: return 1.0f;
    }
    return 0.75f;
}

std::string selectBotWeapon(const WeaponDatabase& database, Difficulty level, int money,
                            unsigned seed) {
    const int budget = static_cast<int>(static_cast<float>(std::max(money, 0)) *
                                        botSpendingFraction(level));

    // The level's own preference order first: the best category it can afford.
    int categoryCount = 0;
    for (int i = 0; i < 4; ++i) {
        const char* category = categoryAt(level, i, &categoryCount);
        if (!category) break;
        const WeaponDefinition* best = nullptr;
        for (const WeaponDefinition& weapon : database.all()) {
            if (weapon.price <= 0 || weapon.price > budget) continue;
            if (weapon.category != category) continue;
            if (!best || weapon.price > best->price) best = &weapon;
        }
        if (best) return best->id;
    }

    // Nothing in its preferred categories is affordable: take the most expensive
    // weapon the budget reaches, breaking ties on the seed so a squad does not
    // all pick the same one.
    const WeaponDefinition* best = nullptr;
    int bestScore = -1;
    for (const WeaponDefinition& weapon : database.all()) {
        if (weapon.price <= 0 || weapon.price > budget) continue;
        const int jitter = static_cast<int>((seed * 2654435761u + weapon.price) % 97u);
        const int score = weapon.price * 100 + jitter;
        if (score > bestScore) {
            bestScore = score;
            best = &weapon;
        }
    }
    if (best) return best->id;

    // Even the cheapest weapon is out of reach: it still gets the cheapest one,
    // because a bot with no gun is not a bot.
    const WeaponDefinition* cheapest = nullptr;
    for (const WeaponDefinition& weapon : database.all()) {
        if (weapon.price <= 0) continue;
        if (!cheapest || weapon.price < cheapest->price) cheapest = &weapon;
    }
    return cheapest ? cheapest->id : std::string("pistol");
}

} // namespace sf
