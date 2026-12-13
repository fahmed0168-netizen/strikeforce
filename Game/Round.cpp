#include "Game/Round.h"

#include <algorithm>

namespace sf {

const char* roundPhaseName(RoundPhase phase) {
    switch (phase) {
        case RoundPhase::Buy: return "BUY PHASE";
        case RoundPhase::Live: return "LIVE";
        case RoundPhase::Ended: return "ROUND OVER";
        case RoundPhase::Halftime: return "HALFTIME - SIDES SWITCH";
        case RoundPhase::MatchOver: return "MATCH OVER";
    }
    return "UNKNOWN";
}

const char* gameModeName(GameMode mode) {
    return mode == GameMode::Deathmatch ? "DEATHMATCH" : "DEFUSAL";
}

bool gameModeFromName(const std::string& name, GameMode* mode) {
    if (!mode) return false;
    if (name == "defusal") {
        *mode = GameMode::Defusal;
        return true;
    }
    if (name == "deathmatch" || name == "dm") {
        *mode = GameMode::Deathmatch;
        return true;
    }
    return false;
}

const char* bombStateName(BombState state) {
    switch (state) {
        case BombState::Carried: return "carried";
        case BombState::Dropped: return "dropped";
        case BombState::Planted: return "planted";
        case BombState::Defused: return "defused";
        case BombState::Detonated: return "detonated";
    }
    return "unknown";
}

void RoundManager::reset(const RoundConfig& config) {
    m_config = config;
    for (int& kills : m_kills) kills = 0;
    m_score[0] = 0;
    m_score[1] = 0;
    m_roundNumber = 1;
    m_sidesSwapped = false;
    m_lastWinner = -1;
    m_lastReason = RoundEndReason::None;
    beginNextRound();
}

void RoundManager::beginNextRound() {
    if (deathmatch()) {
        // One round, the length of the match, and nothing to plant.
        m_phase = RoundPhase::Live;
        m_bomb = BombState::Carried;
        m_timer = m_config.matchSeconds;
        m_bombTimer = 0.0f;
        m_plantProgress = 0.0f;
        m_defuseProgress = 0.0f;
        return;
    }
    m_phase = RoundPhase::Buy;
    m_bomb = BombState::Carried;
    m_timer = m_config.buySeconds;
    m_bombTimer = 0.0f;
    m_plantProgress = 0.0f;
    m_defuseProgress = 0.0f;
}

void RoundManager::registerKill(int killerSlot) {
    if (killerSlot < 0 || killerSlot >= kMaxPlayers) return;
    ++m_kills[killerSlot];
}

int RoundManager::kills(int slot) const {
    if (slot < 0 || slot >= kMaxPlayers) return 0;
    return m_kills[slot];
}

int RoundManager::leaderSlot() const {
    int best = 0;
    for (int slot = 1; slot < kMaxPlayers; ++slot) {
        if (m_kills[slot] > m_kills[best]) best = slot;
    }
    return best;
}

int RoundManager::leaderKills() const { return m_kills[leaderSlot()]; }

int RoundManager::totalKills() const {
    int total = 0;
    for (const int kills : m_kills) total += kills;
    return total;
}

bool RoundManager::dropBomb() {
    if (m_phase != RoundPhase::Live || m_bomb != BombState::Carried) return false;
    m_bomb = BombState::Dropped;
    m_plantProgress = 0;
    return true;
}

bool RoundManager::pickUpBomb() {
    if (m_phase != RoundPhase::Live || m_bomb != BombState::Dropped) return false;
    m_bomb = BombState::Carried;
    return true;
}

int RoundManager::score(int team) const {
    if (team < 0 || team >= kTeamCount) return 0;
    return m_score[team];
}

int RoundManager::matchWinner() const {
    if (!matchOver()) return -1;
    // A deathmatch is won by a body, not by a side: the winner is the slot the
    // clock left in front.
    if (deathmatch()) return m_lastWinner;
    if (m_score[0] == m_score[1]) return -1;
    return m_score[0] > m_score[1] ? 0 : 1;
}

void RoundManager::endRound(int winnerTeam, RoundEndReason reason) {
    m_phase = RoundPhase::Ended;
    m_lastWinner = winnerTeam;
    m_lastReason = reason;
    if (winnerTeam >= 0 && winnerTeam < kTeamCount) ++m_score[winnerTeam];
    m_timer = m_config.endPauseSeconds;
    m_plantProgress = 0.0f;
    m_defuseProgress = 0.0f;
    if (m_score[0] >= m_config.roundsToWin || m_score[1] >= m_config.roundsToWin) {
        m_phase = RoundPhase::MatchOver;
    }
}

void RoundManager::update(float deltaSeconds, const RoundInput& input) {
    if (deltaSeconds <= 0.0f) return;

    if (deathmatch()) {
        // The clock is the whole match. No bomb, no elimination check, no buy.
        if (m_phase == RoundPhase::MatchOver) return;
        m_timer -= deltaSeconds;
        if (m_timer <= 0.0f) {
            m_timer = 0.0f;
            m_phase = RoundPhase::MatchOver;
            m_lastWinner = leaderSlot();
            m_lastReason = RoundEndReason::TimeExpired;
        }
        return;
    }

    switch (m_phase) {
        case RoundPhase::MatchOver:
            return;

        case RoundPhase::Halftime:
            m_timer -= deltaSeconds;
            if (m_timer <= 0.0f) {
                m_sidesSwapped = true;
                std::swap(m_score[0], m_score[1]);
                ++m_roundNumber;
                beginNextRound();
            }
            return;

        case RoundPhase::Ended: {
            m_timer -= deltaSeconds;
            if (m_timer <= 0.0f) {
                if (!m_sidesSwapped && m_config.halftimeAfter > 0 && m_roundNumber == m_config.halftimeAfter) {
                    m_phase = RoundPhase::Halftime;
                    m_timer = m_config.halftimeSeconds;
                } else {
                    ++m_roundNumber;
                    beginNextRound();
                }
            }
            return;
        }

        case RoundPhase::Buy: {
            m_timer -= deltaSeconds;
            if (m_timer <= 0.0f) {
                m_phase = RoundPhase::Live;
                m_timer = m_config.roundSeconds;
            }
            return;
        }

        case RoundPhase::Live:
        default:
            break;
    }

    // Live round.
    if (m_bomb == BombState::Carried || m_bomb == BombState::Dropped) {
        m_timer -= deltaSeconds;
        if (input.plantHeld && m_bomb == BombState::Carried) {
            m_plantProgress += deltaSeconds / std::max(m_config.plantSeconds, 0.01f);
            if (m_plantProgress >= 1.0f) {
                m_plantProgress = 1.0f;
                m_bomb = BombState::Planted;
                m_bombTimer = m_config.bombFuseSeconds;
            }
        } else if (m_plantProgress > 0.0f) {
            // Letting go loses the progress: no planting in dribs and drabs.
            m_plantProgress = std::max(0.0f, m_plantProgress - deltaSeconds * 2.0f);
        }

        if (input.aliveDefenders <= 0) {
            endRound(kAttackingTeam, RoundEndReason::Elimination);
            return;
        }
        if (input.aliveAttackers <= 0) {
            endRound(kDefendingTeam, RoundEndReason::Elimination);
            return;
        }
        if (m_timer <= 0.0f) {
            endRound(kDefendingTeam, RoundEndReason::TimeExpired);
            return;
        }
        return;
    }

    if (m_bomb == BombState::Planted) {
        m_bombTimer -= deltaSeconds;
        if (input.defuseHeld) {
            m_defuseProgress += deltaSeconds / std::max(m_config.defuseSeconds, 0.01f);
            if (m_defuseProgress >= 1.0f) {
                m_defuseProgress = 1.0f;
                m_bomb = BombState::Defused;
                endRound(kDefendingTeam, RoundEndReason::BombDefuse);
                return;
            }
        } else if (m_defuseProgress > 0.0f) {
            m_defuseProgress = std::max(0.0f, m_defuseProgress - deltaSeconds * 2.0f);
        }

        // While the bomb ticks, only the bomb decides. Killing the last
        // attacker does not save the defenders: they still have to defuse it.
        if (input.aliveDefenders <= 0) {
            endRound(kAttackingTeam, RoundEndReason::Elimination);
            return;
        }
        if (m_bombTimer <= 0.0f) {
            m_bomb = BombState::Detonated;
            endRound(kAttackingTeam, RoundEndReason::BombDetonation);
            return;
        }
    }
}

} // namespace sf
