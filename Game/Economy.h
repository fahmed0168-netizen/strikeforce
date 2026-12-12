#pragma once

#include <array>
#include <string>

namespace sf {

/// Why a round ended. The reward depends on it, so it is part of the economy
/// rather than a string the HUD prints.
enum class RoundEndReason {
    Elimination,   ///< one team has no players left
    BombDetonation,
    BombDefuse,
    TimeExpired,   ///< the round timer ran out with the bomb not planted
    None
};

const char* roundEndReasonName(RoundEndReason reason);

/// Money rules. Every number here is a gameplay decision, kept in one place so
/// it can be read and changed without hunting through the round loop.
struct EconomyRules {
    int startingMoney = 800;
    int maxMoney = 16000;
    int killReward = 300;
    int teamKillPenalty = -300;
    int winByElimination = 3250;
    int winByDetonation = 3500;
    int winByDefuse = 3500;
    /// The losing team's money climbs by one step for each round it keeps
    /// losing, and drops back to the first step as soon as it wins.
    int lossBonusFirst = 1400;
    int lossBonusStep = 500;
    int lossBonusMax = 3400;
    /// Extra money for the attacking team when the bomb was planted, win or
    /// lose. This is what makes a lost-but-planted round less punishing.
    int bombPlantedReward = 800;
};

/// What one team is owed for a finished round.
struct TeamRoundAward {
    int money = 0;
    int lossStreakAfter = 0;
    int winReward = 0;
    int lossBonus = 0;
    int plantReward = 0;
};

/// The money side of a match: per-team loss streaks, round awards and the
/// clamps that keep a wallet inside its bounds. No rendering, no scene, so the
/// whole thing is exercised round by round in the tests.
class Economy {
public:
    static constexpr int kTeamCount = 2;
    static constexpr int kAttackingTeam = 0;

    void reset(const EconomyRules& rules);

    const EconomyRules& rules() const { return m_rules; }

    /// Adds a kill reward to a player's wallet and returns the new balance.
    int awardKill(int teamIndex, int money, bool teamKill);
    int clampMoney(int money) const;

    /// The loss bonus the team would receive if it lost the next round.
    int pendingLossBonus(int teamIndex) const;

    /// Settles a finished round for both teams.
    /// winnerTeam is the team that won; bombPlanted says whether the attacking
    /// team got the bomb down during the round.
    std::array<TeamRoundAward, kTeamCount> settleRound(int winnerTeam, RoundEndReason reason,
                                                       bool bombPlanted);

    int lossStreak(int teamIndex) const;

private:
    EconomyRules m_rules;
    std::array<int, kTeamCount> m_lossStreak{0, 0};
};

} // namespace sf
