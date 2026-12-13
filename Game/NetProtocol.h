#pragma once

#include <cstdint>

#include <glm/glm.hpp>

namespace sf {

/// Wire format. Everything is a flat POD struct sent as one datagram, which is
/// fine for a LAN game between two x86 machines: both ends agree on layout and
/// byte order. Anything larger than a snapshot (say, map data) would need a
/// proper serialiser, and does not exist here.
enum class NetMessageType : std::uint8_t {
    Hello = 1,     ///< client -> server: I am here
    Welcome = 2,   ///< server -> client: you are player N
    Input = 3,     ///< client -> server: my input this tick
    Snapshot = 4,  ///< server -> client: the world
    Bye = 5,       ///< either way: leaving
};

struct NetMessageHeader {
    std::uint8_t type = 0;
    std::uint8_t reserved[3] = {0, 0, 0};
};

constexpr int kMaxNetActors = 12;

/// One body in a snapshot.
struct NetActor {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float health = 0.0f;
    std::uint8_t team = 0;
    std::uint8_t alive = 0;
    std::uint8_t isPlayer = 0;
    /// Player id for a human body, or 0 for a bot. The client uses it to find
    /// its own body and to tell the other players apart.
    std::uint8_t id = 0;
    /// Rounds left in that body's magazine, as the server counts them.
    std::uint8_t ammo = 0;
};

struct HelloMessage {
    NetMessageHeader header{static_cast<std::uint8_t>(NetMessageType::Hello)};
    std::uint32_t protocol = 1;
    std::uint32_t nonce = 0;
};

struct WelcomeMessage {
    NetMessageHeader header{static_cast<std::uint8_t>(NetMessageType::Welcome)};
    std::uint32_t playerIndex = 0;
    std::uint32_t tickRate = 120;
};

/// The client's input for one tick, applied by the server to that player's body.
struct InputMessage {
    NetMessageHeader header{static_cast<std::uint8_t>(NetMessageType::Input)};
    std::uint32_t sequence = 0;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float moveX = 0.0f;
    float moveZ = 0.0f;
    std::uint8_t jump = 0;
    std::uint8_t crouch = 0;
    std::uint8_t sprint = 0;
    std::uint8_t firing = 0;
    /// Edge-triggered actions for this tick. The server applies them to this
    /// player's own body and weapon, never to anybody else's.
    std::uint8_t reload = 0;
    /// 0 none, 1..7 the buy-menu slot, 200 next weapon, 199 previous.
    std::uint8_t switchWeapon = 0;
    /// 1 smoke, 2 flash, 0 nothing.
    std::uint8_t grenade = 0;
    /// 1 = use what is in front of me: pick up, plant, defuse.
    std::uint8_t use = 0;
};

struct SnapshotMessage {
    NetMessageHeader header{static_cast<std::uint8_t>(NetMessageType::Snapshot)};
    std::uint32_t tick = 0;
    std::uint8_t actorCount = 0;
    std::uint8_t roundPhase = 0;
    std::uint8_t bombState = 0;
    std::uint8_t scoreA = 0;
    std::uint8_t scoreB = 0;
    std::uint8_t pad[3] = {0, 0, 0};
    /// Which player this snapshot was written for, and the last input of theirs
    /// the server has applied. A client settles its prediction up to that input.
    std::uint32_t yourId = 0;
    std::uint32_t ackSequence = 0;
    float roundTimeRemaining = 0.0f;
    float bombTimeRemaining = 0.0f;
    NetActor actors[kMaxNetActors];
};

/// True when a message's type matches what the caller expects. Guards against
/// reading a short or malformed datagram as a longer struct.
template <typename T>
bool messageLooksValid(const void* data, int bytes) {
    if (!data || bytes < static_cast<int>(sizeof(NetMessageHeader))) return false;
    if (bytes < static_cast<int>(sizeof(T))) return false;
    const auto* header = static_cast<const NetMessageHeader*>(data);
    return header->type == static_cast<std::uint8_t>(T{}.header.type);
}

} // namespace sf
