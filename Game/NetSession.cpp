#include "Game/NetSession.h"

#include <algorithm>
#include <cmath>

namespace sf {
namespace {

bool finite(float value) { return std::isfinite(value); }

} // namespace

void NetSession::reset() {
    m_players.clear();
    m_nextId = 1;
}

std::uint32_t NetSession::accept(const std::string& host, std::uint16_t port, int team,
                                 const glm::vec3& feet) {
    if (playerCount() >= kMaxPlayers) return 0;
    NetPlayerState player;
    player.used = true;
    player.id = m_nextId++;
    player.host = host;
    player.port = port;
    player.team = team;
    player.feet = feet;
    m_players.push_back(player);
    return player.id;
}

void NetSession::remove(std::uint32_t id) {
    for (std::size_t i = 0; i < m_players.size(); ++i) {
        if (m_players[i].id != id) continue;
        m_players.erase(m_players.begin() + static_cast<std::ptrdiff_t>(i));
        return;
    }
}

bool NetSession::inputLooksValid(const InputMessage& input, std::string* error) {
    const auto fail = [error](const char* reason) {
        if (error) *error = reason;
        return false;
    };
    if (!finite(input.yaw) || !finite(input.pitch)) return fail("non-finite look");
    if (std::fabs(input.yaw) > kMaxYawDegrees) return fail("yaw out of range");
    if (std::fabs(input.pitch) > 89.0f) return fail("pitch out of range");
    if (!finite(input.moveX) || !finite(input.moveZ)) return fail("non-finite movement");
    if (std::fabs(input.moveX) > kMaxMoveAxis || std::fabs(input.moveZ) > kMaxMoveAxis) {
        return fail("movement axis out of range");
    }
    if (input.jump > 1 || input.crouch > 1 || input.sprint > 1 || input.firing > 1) {
        return fail("button out of range");
    }
    return true;
}

bool NetSession::receiveInput(std::uint32_t id, const InputMessage& input, std::string* error) {
    NetPlayerState* player = nullptr;
    for (NetPlayerState& candidate : m_players) {
        if (candidate.id == id) player = &candidate;
    }
    if (!player) {
        if (error) *error = "unknown player";
        return false;
    }
    if (!inputLooksValid(input, error)) return false;
    // Out of order or repeated input is dropped rather than applied twice: a
    // duplicated packet must never move a body a second time.
    if (player->hasSequence && input.sequence <= player->lastSequence) {
        if (error) *error = "stale sequence";
        return false;
    }
    player->lastSequence = input.sequence;
    player->hasSequence = true;
    player->acknowledgedSequence = input.sequence;
    player->idleSeconds = 0.0f;
    player->yaw = input.yaw;
    player->pitch = input.pitch;
    return true;
}

void NetSession::tick(float deltaSeconds) {
    for (NetPlayerState& player : m_players) player.idleSeconds += deltaSeconds;
    for (std::size_t i = m_players.size(); i-- > 0;) {
        if (m_players[i].idleSeconds < kTimeoutSeconds) continue;
        m_players.erase(m_players.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

int NetSession::playerCount() const {
    int count = 0;
    for (const NetPlayerState& player : m_players) {
        if (player.used) ++count;
    }
    return count;
}

const NetPlayerState* NetSession::find(std::uint32_t id) const {
    for (const NetPlayerState& player : m_players) {
        if (player.id == id) return &player;
    }
    return nullptr;
}

void SnapshotBuffer::reset() {
    m_newest = -1;
    m_count = 0;
}

void SnapshotBuffer::push(const SnapshotMessage& snapshot, float now) {
    m_newest = (m_newest + 1) % kHistory;
    m_samples[m_newest].time = now;
    m_samples[m_newest].snapshot = snapshot;
    if (m_count < kHistory) ++m_count;
}

bool SnapshotBuffer::latest(SnapshotMessage* out) const {
    if (m_count == 0 || m_newest < 0) return false;
    if (out) *out = m_samples[m_newest].snapshot;
    return true;
}

bool SnapshotBuffer::sampleActor(int actorIndex, float renderTime, glm::vec3* feet, float* yaw,
                                 float* pitch) const {
    if (m_count == 0 || m_newest < 0) return false;
    const SnapshotSample& newest = m_samples[m_newest];
    if (actorIndex < 0 || actorIndex >= static_cast<int>(newest.snapshot.actorCount)) return false;

    // Walk back to the two samples that bracket the render time.
    const SnapshotSample* older = nullptr;
    const SnapshotSample* newer = nullptr;
    for (int step = 0; step < m_count; ++step) {
        const int index = (m_newest - step + kHistory) % kHistory;
        const SnapshotSample& sample = m_samples[index];
        if (actorIndex >= static_cast<int>(sample.snapshot.actorCount)) continue;
        if (sample.time <= renderTime) {
            older = &sample;
            break;
        }
        newer = &sample;
    }
    if (!older && !newer) return false;
    if (!older) older = newer;
    if (!newer) newer = older;

    const NetActor& a = older->snapshot.actors[actorIndex];
    const NetActor& b = newer->snapshot.actors[actorIndex];
    float t = 0.0f;
    const float span = newer->time - older->time;
    if (span > 1e-5f) t = (renderTime - older->time) / span;
    t = std::clamp(t, 0.0f, 1.0f);

    if (feet) {
        *feet = glm::vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
    }
    if (yaw) *yaw = a.yaw + (b.yaw - a.yaw) * t;
    if (pitch) *pitch = a.pitch + (b.pitch - a.pitch) * t;
    return true;
}

namespace {

/// Index of the actor with this id in one snapshot, or -1.
int findActorById(const SnapshotMessage& snapshot, std::uint8_t id) {
    for (int i = 0; i < static_cast<int>(snapshot.actorCount); ++i) {
        if (snapshot.actors[i].id == id) return i;
    }
    return -1;
}

/// Pose of one actor between two snapshots at `renderTime`.
bool interpolateActor(const SnapshotSample& older, int olderIndex, const SnapshotSample& newer,
                      int newerIndex, float renderTime, glm::vec3* feet, float* yaw,
                      float* pitch) {
    if (olderIndex < 0 || newerIndex < 0) return false;
    const NetActor& a = older.snapshot.actors[olderIndex];
    const NetActor& b = newer.snapshot.actors[newerIndex];
    float t = 0.0f;
    const float span = newer.time - older.time;
    if (span > 1e-5f) t = (renderTime - older.time) / span;
    t = std::clamp(t, 0.0f, 1.0f);
    if (feet) {
        *feet = glm::vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
    }
    if (yaw) *yaw = a.yaw + (b.yaw - a.yaw) * t;
    if (pitch) *pitch = a.pitch + (b.pitch - a.pitch) * t;
    return true;
}

} // namespace

bool SnapshotBuffer::sampleActorById(std::uint8_t id, float renderTime, glm::vec3* feet, float* yaw,
                                     float* pitch) const {
    if (m_count == 0 || m_newest < 0) return false;
    const SnapshotSample& newest = m_samples[m_newest];
    if (findActorById(newest.snapshot, id) < 0) return false;

    const SnapshotSample* older = nullptr;
    const SnapshotSample* newer = nullptr;
    for (int step = 0; step < m_count; ++step) {
        const int index = (m_newest - step + kHistory) % kHistory;
        const SnapshotSample& sample = m_samples[index];
        if (findActorById(sample.snapshot, id) < 0) continue;
        if (sample.time <= renderTime) {
            older = &sample;
            break;
        }
        newer = &sample;
    }
    if (!older && !newer) return false;
    if (!older) older = newer;
    if (!newer) newer = older;
    return interpolateActor(*older, findActorById(older->snapshot, id), *newer,
                            findActorById(newer->snapshot, id), renderTime, feet, yaw, pitch);
}

} // namespace sf
