#pragma once

#include <glm/glm.hpp>

namespace sf {

/// One enemy position a teammate passed on.
struct EnemyContact {
    glm::vec3 position{0.0f};
    /// Which teammate saw it, so a bot does not treat its own sighting as news.
    int reporter = -1;
    /// Seconds since that sighting.
    float age = 0.0f;
    bool live = false;
};

/// What one team knows about the enemy, as opposed to what one bot can see.
///
/// A bot that has no line of sight is not blind to the fight: a teammate's
/// sighting gives it a place to look and an angle to hold. The table is small and
/// time-limited on purpose - a callout that is a few seconds old is a place the
/// enemy was, not a place they are, and treating it as current is how bots end up
/// shooting at corners.
class SquadIntel {
public:
    static constexpr int kMaxContacts = 8;
    /// A sighting older than this is history, not information.
    static constexpr float kMaxAge = 3.0f;

    void reset();
    void update(float deltaSeconds);

    /// A teammate saw an enemy at this position. A newer sighting from the same
    /// reporter replaces its old one; a full table drops the oldest.
    void report(const glm::vec3& position, int reporter);
    /// A teammate died at this position: the enemy was there and is close to it.
    void reportLoss(const glm::vec3& position, int reporter);

    /// The freshest contact worth acting on for a bot standing at `from`: recent
    /// enough, within `maxDistance`, and not the asker's own sighting.
    bool freshest(const glm::vec3& from, float maxAge, float maxDistance, int asker,
                  EnemyContact* out) const;

    /// How many live contacts the team holds.
    int contactCount() const;

    const EnemyContact* contacts() const { return m_contacts; }

private:
    EnemyContact m_contacts[kMaxContacts];
};

} // namespace sf
