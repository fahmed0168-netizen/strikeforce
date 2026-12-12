#include "Game/Economy.h"

#include <algorithm>

namespace sf {

const char* roundEndReasonName(RoundEndReason reason) {
    switch (reason) {
        case RoundEndReason::Elimination: return "elimination";
        case RoundEndReason::BombDetonation: return "bomb detonated";
        case RoundEndReason::BombDefuse: return "bomb defused";
        case RoundEndReason::TimeExpired: return "time expired";
        case RoundEndReason::None: return "round in progress";
    }
    return "unknown";
}

void Economy::reset(const EconomyRules& rules) {
    m_rules = rules;
    m_lossStreak = {0, 0};
}

int Economy::clampMoney(int money) const {
    return std::clamp(money, 0, m_rules.maxMoney);
}

int Economy::awardKill(int teamIndex, int money, bool teamKill) {
    if (teamIndex < 0 || teamIndex >= kTeamCount) return money;
    const int reward = teamKill ? m_rules.teamKillPenalty : m_rules.killReward;
    return clampMoney(money + reward);
}

int Economy::lossStreak(int teamIndex) const {
    if (teamIndex < 0 || teamIndex >= kTeamCount) return 0;
    return m_lossStreak[static_cast<size_t>(teamIndex)];
}

int Economy::pendingLossBonus(int teamIndex) const {
    if (teamIndex < 0 || teamIndex >= kTeamCount) return 0;
    const int streak = m_lossStreak[static_cast<size_t>(teamIndex)];
    return std::min(m_rules.lossBonusFirst + m_rules.lossBonusStep * streak, m_rules.lossBonusMax);
}

std::array<TeamRoundAward, Economy::kTeamCount> Economy::settleRound(int winnerTeam,
                                                                    RoundEndReason reason,
                                                                    bool bombPlanted) {
    std::array<TeamRoundAward, kTeamCount> awards{};

    if (winnerTeam < 0 || winnerTeam >= kTeamCount) return awards;

    int winReward = 0;
    switch (reason) {
        case RoundEndReason::Elimination:
        case RoundEndReason::TimeExpired:
            winReward = m_rules.winByElimination;
            break;
        case RoundEndReason::BombDetonation:
            winReward = m_rules.winByDetonation;
            break;
        case RoundEndReason::BombDefuse:
            winReward = m_rules.winByDefuse;
            break;
        case RoundEndReason::None:
            winReward = 0;
            break;
    }

    const int loserTeam = (winnerTeam + 1) % kTeamCount;

    TeamRoundAward& winner = awards[static_cast<size_t>(winnerTeam)];
    winner.winReward = winReward;
    winner.money = winReward;
    winner.lossStreakAfter = 0;

    TeamRoundAward& loser = awards[static_cast<size_t>(loserTeam)];
    loser.lossBonus = pendingLossBonus(loserTeam);
    loser.money = loser.lossBonus;
    loser.lossStreakAfter = std::min(m_lossStreak[static_cast<size_t>(loserTeam)] + 1, 4);

    // Planting the bomb pays the attacking team even when the round is lost.
    if (bombPlanted) {
        TeamRoundAward& attackers = awards[kAttackingTeam];
        attackers.plantReward = m_rules.bombPlantedReward;
        attackers.money += m_rules.bombPlantedReward;
    }

    m_lossStreak[static_cast<size_t>(winnerTeam)] = 0;
    m_lossStreak[static_cast<size_t>(loserTeam)] = loser.lossStreakAfter;
    return awards;
}

} // namespace sf
