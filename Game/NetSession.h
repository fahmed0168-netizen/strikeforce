#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Game/NetProtocol.h"

namespace sf {

/// One connected player, as the server sees it. The server owns the body; the
/// client only sends intent, and every packet that arrives is checked before it
/// is allowed to move anything.
struct NetPlayerState {
    bool used = false;
    std::uint32_t id = 0;
    std::string host;
    std::uint16_t port = 0;
    std::uint32_t lastSequence = 0;
    bool hasSequence = false;
    /// Seconds since this player last sent anything.
    float idleSeconds = 0.0f;
    glm::vec3 feet{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    int team = 0;
    float health = 100.0f;
    bool alive = true;
    /// The sequence of the last input the server actually applied, echoed back so
    /// the client knows which of its predicted moves have been settled.
    std::uint32_t acknowledgedSequence = 0;
};

/// The server's table of connected players. Pure logic: no sockets, so a test
/// can drive it packet by packet.
class NetSession {
public:
    static constexpr int kMaxPlayers = 4;
    static constexpr float kTimeoutSeconds = 5.0f;
    static constexpr float kMaxMoveAxis = 1.0f;
    static constexpr float kMaxYawDegrees = 3600.0f;

    void reset();

    /// Reserves a slot for a new connection. Returns the player id, or 0 when the
    /// server is full.
    std::uint32_t accept(const std::string& host, std::uint16_t port, int team,
                         const glm::vec3& feet);
    void remove(std::uint32_t id);

    /// Checks an input packet and, if it passes, records it as this player's
    /// intent. Stale or malformed packets are refused with a reason and change
    /// nothing.
    bool receiveInput(std::uint32_t id, const InputMessage& input, std::string* error);

    /// Ages every connection and drops the ones that have gone quiet.
    void tick(float deltaSeconds);

    int playerCount() const;
    const NetPlayerState* find(std::uint32_t id) const;
    const std::vector<NetPlayerState>& players() const { return m_players; }

    /// True when the packet could move a body: finite, in range, and not stale.
    static bool inputLooksValid(const InputMessage& input, std::string* error);

private:
    std::vector<NetPlayerState> m_players;
    std::uint32_t m_nextId = 1;
};

/// One snapshot and when it arrived.
struct SnapshotSample {
    float time = 0.0f;
    SnapshotMessage snapshot;
};

/// The client's copy of the world, kept as a short history so remote bodies can
/// be drawn between two snapshots instead of teleporting to the newest one.
class SnapshotBuffer {
public:
    static constexpr int kHistory = 8;

    void reset();
    void push(const SnapshotMessage& snapshot, float now);
    bool latest(SnapshotMessage* out) const;
    int sampleCount() const { return m_count; }

    /// Pose of one actor at `renderTime`, interpolated between the two snapshots
    /// that bracket it. Falls back to the newest snapshot when the time is newer
    /// than anything held.
    bool sampleActor(int actorIndex, float renderTime, glm::vec3* feet, float* yaw,
                     float* pitch) const;

    /// Same interpolation, but found by the body's id instead of its slot, so a
    /// player joining or leaving cannot slide another player's pose onto it.
    bool sampleActorById(std::uint8_t id, float renderTime, glm::vec3* feet, float* yaw,
                         float* pitch) const;

    /// How far behind the newest snapshot the client should draw, in seconds.
    static constexpr float kInterpolationDelay = 0.1f;

private:
    SnapshotSample m_samples[kHistory];
    int m_newest = -1;
    int m_count = 0;
};

} // namespace sf
