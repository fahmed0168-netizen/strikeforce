#pragma once

#include "Game/Economy.h"

namespace sf {

enum class RoundPhase { Buy, Live, Ended, MatchOver, Halftime };

const char* roundPhaseName(RoundPhase phase);

enum class BombState { Carried, Planted, Defused, Detonated, Dropped };

const char* bombStateName(BombState state);

struct RoundConfig {
    /// Freeze time at the start of a round, for buying.
    float buySeconds = 15.0f;
    /// Time the attackers have to plant. When it runs out with no bomb down,
    /// the defenders win.
    float roundSeconds = 115.0f;
    float bombFuseSeconds = 40.0f;
    float plantSeconds = 3.5f;
    float defuseSeconds = 5.0f;
    /// Pause after a round ends before the next one starts.
    float endPauseSeconds = 4.0f;
    int roundsToWin = 5;
    int halftimeAfter = 0;
    float halftimeSeconds = 5.0f;
};

/// What the round needs to know this step. The game feeds it the living player
/// and bot counts, and whether someone is holding the plant or defuse key.
struct RoundInput {
    bool plantHeld = false;
    bool defuseHeld = false;
    int aliveAttackers = 0;
    int aliveDefenders = 0;
};

/// One round of bomb defusal: freeze time, live time, the plant, the fuse, the
/// defuse, the score, and the pause between rounds. Pure logic, no scene and no
/// rendering, so a whole match can be simulated in the tests.
class RoundManager {
public:
    static constexpr int kTeamCount = 2;
    static constexpr int kAttackingTeam = 0;
    static constexpr int kDefendingTeam = 1;

    void reset(const RoundConfig& config);
    void update(float deltaSeconds, const RoundInput& input);

    RoundPhase phase() const { return m_phase; }
    BombState bomb() const { return m_bomb; }
    bool dropBomb();
    bool pickUpBomb();
    bool sidesSwapped() const { return m_sidesSwapped; }
    int playerRole() const { return m_sidesSwapped ? kDefendingTeam : kAttackingTeam; }
    int playerScore() const { return score(playerRole()); }
    int opponentScore() const { return score(1-playerRole()); }
    float timeRemaining() const { return m_timer; }
    float bombTimeRemaining() const { return m_bombTimer; }
    float plantProgress() const { return m_plantProgress; }
    float defuseProgress() const { return m_defuseProgress; }
    int score(int team) const;
    int roundNumber() const { return m_roundNumber; }
    int lastWinner() const { return m_lastWinner; }
    RoundEndReason lastReason() const { return m_lastReason; }
    bool matchOver() const { return m_phase == RoundPhase::MatchOver; }
    int matchWinner() const;
    const RoundConfig& config() const { return m_config; }

private:
    void endRound(int winnerTeam, RoundEndReason reason);
    void beginNextRound();

    RoundConfig m_config;
    RoundPhase m_phase = RoundPhase::Buy;
    BombState m_bomb = BombState::Carried;
    float m_timer = 15.0f;
    float m_bombTimer = 0.0f;
    float m_plantProgress = 0.0f;
    float m_defuseProgress = 0.0f;
    int m_score[kTeamCount] = {0, 0};
    int m_roundNumber = 1;
    bool m_sidesSwapped = false;
    int m_lastWinner = -1;
    RoundEndReason m_lastReason = RoundEndReason::None;
};

} // namespace sf
