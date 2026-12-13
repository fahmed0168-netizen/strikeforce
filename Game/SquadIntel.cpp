#include "Game/SquadIntel.h"

#include <cmath>

namespace sf {

void SquadIntel::reset() {
    for (EnemyContact& contact : m_contacts) contact = EnemyContact();
}

void SquadIntel::update(float deltaSeconds) {
    if (deltaSeconds <= 0.0f) return;
    for (EnemyContact& contact : m_contacts) {
        if (!contact.live) continue;
        contact.age += deltaSeconds;
        if (contact.age > kMaxAge) contact = EnemyContact();
    }
}

void SquadIntel::report(const glm::vec3& position, int reporter) {
    // Same reporter: this replaces its old sighting, so one teammate cannot fill
    // the table with its own history.
    for (EnemyContact& contact : m_contacts) {
        if (contact.live && contact.reporter == reporter) {
            contact.position = position;
            contact.age = 0.0f;
            return;
        }
    }
    for (EnemyContact& contact : m_contacts) {
        if (contact.live) continue;
        contact.position = position;
        contact.reporter = reporter;
        contact.age = 0.0f;
        contact.live = true;
        return;
    }
    // Full: the oldest callout is the one to lose.
    EnemyContact* oldest = nullptr;
    for (EnemyContact& contact : m_contacts) {
        if (oldest == nullptr || contact.age > oldest->age) oldest = &contact;
    }
    if (oldest == nullptr) return;
    oldest->position = position;
    oldest->reporter = reporter;
    oldest->age = 0.0f;
    oldest->live = true;
}

void SquadIntel::reportLoss(const glm::vec3& position, int reporter) {
    // A teammate going down is a sighting of the enemy that got them.
    report(position, reporter);
}

bool SquadIntel::freshest(const glm::vec3& from, float maxAge, float maxDistance, int asker,
                          EnemyContact* out) const {
    const EnemyContact* best = nullptr;
    for (const EnemyContact& contact : m_contacts) {
        if (!contact.live || contact.age > maxAge) continue;
        if (contact.reporter == asker) continue;
        if (glm::length(contact.position - from) > maxDistance) continue;
        if (best == nullptr || contact.age < best->age) best = &contact;
    }
    if (best == nullptr) return false;
    if (out) *out = *best;
    return true;
}

int SquadIntel::contactCount() const {
    int count = 0;
    for (const EnemyContact& contact : m_contacts) {
        if (contact.live) ++count;
    }
    return count;
}

} // namespace sf
