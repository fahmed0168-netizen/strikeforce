#include "Game/GameApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <thread>

#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/FileSystem.h"
#include "Core/Version.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Game/GameConstants.h"
#include "Game/MapBuilder.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {

// The network session: snapshots out, snapshots in, remote bodies, prediction and
// reconciliation. Everything here runs only when a match is networked.

void GameApp::sendSnapshot() {
    if (!m_isServer || m_netSession.playerCount() == 0) return;
    SnapshotMessage snapshot;
    snapshot.tick = static_cast<std::uint32_t>(m_snapshotsSent + 1);
    snapshot.roundPhase = static_cast<std::uint8_t>(m_round.phase());
    snapshot.bombState = static_cast<std::uint8_t>(m_round.bomb());
    snapshot.scoreA = static_cast<std::uint8_t>(m_round.playerScore());
    snapshot.scoreB = static_cast<std::uint8_t>(m_round.opponentScore());
    snapshot.roundTimeRemaining = m_round.timeRemaining();
    snapshot.bombTimeRemaining = m_round.bombTimeRemaining();

    auto writeActor = [](NetActor* actor, const glm::vec3& feet, float yaw, float pitch,
                         float health, int team, bool alive, bool isPlayer) {
        actor->x = feet.x;
        actor->y = feet.y;
        actor->z = feet.z;
        actor->yaw = yaw;
        actor->pitch = pitch;
        actor->health = health;
        actor->team = static_cast<std::uint8_t>(team);
        actor->alive = alive ? 1 : 0;
        actor->isPlayer = isPlayer ? 1 : 0;
    };

    snapshot.actorCount = 0;
    writeActor(&snapshot.actors[snapshot.actorCount], m_player.feetPosition(), m_player.yaw(),
               m_player.pitch(), m_playerHealth, playerRole(), m_playerAlive, true);
    snapshot.actors[snapshot.actorCount].id = 0;
    snapshot.actors[snapshot.actorCount].ammo =
        static_cast<std::uint8_t>(std::clamp(m_arsenal.magazineAmmo(), 0, 255));
    ++snapshot.actorCount;
    for (const RemotePlayer& remote : m_remotePlayers) {
        if (snapshot.actorCount >= kMaxNetActors) break;
        writeActor(&snapshot.actors[snapshot.actorCount], remote.controller.feetPosition(),
                   remote.controller.yaw(), remote.controller.pitch(), remote.health, remote.team,
                   remote.alive, true);
        snapshot.actors[snapshot.actorCount].id = static_cast<std::uint8_t>(remote.id);
        snapshot.actors[snapshot.actorCount].ammo =
            static_cast<std::uint8_t>(std::clamp(remote.arsenal.magazineAmmo(), 0, 255));
        ++snapshot.actorCount;
    }
    for (size_t i = 0; i < m_bots.size() && snapshot.actorCount < kMaxNetActors; ++i) {
        writeActor(&snapshot.actors[snapshot.actorCount], m_bots[i].feetPosition(),
                   m_bots[i].yawDegrees(), m_bots[i].pitchDegrees(), m_bots[i].health(),
                   m_bots[i].team(), m_bots[i].alive(), false);
        snapshot.actors[snapshot.actorCount].id = 0;
        snapshot.actors[snapshot.actorCount].ammo =
            static_cast<std::uint8_t>(std::clamp(m_bots[i].magazineAmmo(), 0, 255));
        ++snapshot.actorCount;
    }

    for (const NetPlayerState& player : m_netSession.players()) {
        SnapshotMessage perClient = snapshot;
        perClient.yourId = player.id;
        perClient.ackSequence = player.acknowledgedSequence;
        if (m_options.netDebug && (m_snapshotsSent % 20) == 0) {
            SF_INFO("NETDBG sent yourId=%u ack=%u seq=%u sizeof=%zu", perClient.yourId,
                    perClient.ackSequence, player.lastSequence, sizeof(SnapshotMessage));
        }
        if (m_net.sendTo(player.host, player.port, &perClient, sizeof(perClient))) ++m_snapshotsSent;
    }
}

void GameApp::applySnapshot(const SnapshotMessage& snapshot) {
    ++m_snapshotsReceived;
    if (snapshot.actorCount == 0) return;

    // The server says which body in this snapshot is ours. Before the welcome
    // arrives the host's body is the only human in the list, so fall back to it.
    const NetActor* mine = nullptr;
    for (int i = 0; i < snapshot.actorCount; ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer == 0) continue;
        if (actor.id == snapshot.yourId) { mine = &actor; break; }
        if (mine == nullptr) mine = &actor;
    }
    if (mine != nullptr) {
        // Position is reconciled, not copied: reconcileLocalPlayer has already put
        // this body where the server says plus our own unacknowledged input.
        m_playerHealth = mine->health;
        m_playerAlive = mine->alive != 0;
        // Ammunition is the server's to count, so the HUD shows its number and
        // not one this machine invented.
        m_arsenal.setMagazine(m_arsenal.current().id, static_cast<int>(mine->ammo));
    }

    // Every other human body in the snapshot gets a body of its own here, keyed
    // by the id the server gave it, so two clients see each other move.
    for (int i = 0; i < snapshot.actorCount; ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer == 0) continue;
        if (mine != nullptr && &actor == mine) continue;
        RemotePlayer* remote = nullptr;
        for (RemotePlayer& candidate : m_remotePlayers) {
            if (candidate.id == actor.id) { remote = &candidate; break; }
        }
        if (remote == nullptr) {
            RemotePlayer fresh;
            fresh.id = actor.id;
            fresh.controller.configure(PlayerConfig());
            char prefix[32];
            std::snprintf(prefix, sizeof(prefix), "remote-%u", actor.id);
            CharacterModel::build(m_scene, m_characterMeshes, m_uniforms[1], m_uniforms[2],
                                  prefix, &fresh.rig);
            m_remotePlayers.push_back(fresh);
            remote = &m_remotePlayers.back();
        }
        remote->controller.teleport(glm::vec3(actor.x, actor.y, actor.z), actor.yaw, actor.pitch);
        remote->yaw = actor.yaw;
        remote->pitch = actor.pitch;
        remote->health = actor.health;
        remote->team = actor.team;
        remote->alive = actor.alive != 0;
        remote->inSnapshot = true;
    }

    // Bots travel in the same list, in the order the server keeps them.
    size_t botIndex = 0;
    for (int i = 0; i < snapshot.actorCount && botIndex < m_bots.size(); ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer != 0) continue;
        m_bots[botIndex].spawn(glm::vec3(actor.x, actor.y, actor.z), actor.yaw);
        if (actor.alive == 0) m_bots[botIndex].applyDamage(1000.0f);
        m_botLastFeet[botIndex] = glm::vec3(actor.x, actor.y, actor.z);
        ++botIndex;
    }
    syncBotEntities();
}

void GameApp::dropRemotePlayer(std::uint32_t id) {
    m_netSession.remove(id);
    for (size_t i = 0; i < m_remotePlayers.size(); ++i) {
        if (m_remotePlayers[i].id != id) continue;
        // Take the body out of the scene, otherwise a departed player's figure
        // keeps standing where they logged out.
        const CharacterRig& rig = m_remotePlayers[i].rig;
        const EntityId parts[] = {rig.head,   rig.torso,        rig.hips,
                                  rig.upperArmLeft, rig.upperArmRight, rig.foreArmLeft,
                                  rig.foreArmRight, rig.thighLeft,    rig.thighRight,
                                  rig.shinLeft,     rig.shinRight};
        for (EntityId part : parts) {
            if (part != kInvalidEntity && m_scene.valid(part)) m_scene.entity(part).hasMesh = false;
        }
        m_remotePlayers.erase(m_remotePlayers.begin() + static_cast<long>(i));
        return;
    }
}

void GameApp::updateRemotePlayers(double stepSeconds) {
    const float step = static_cast<float>(stepSeconds);
    for (RemotePlayer& remote : m_remotePlayers) {
        if (!remote.alive) continue;
        remote.controller.setViewAngles(remote.yaw, remote.pitch);
        // The controller resolves its own collisions through the world it was
        // given. Teleporting the result back each frame would zero the velocity
        // and the player would never get going.
        remote.controller.update(remote.input, step);
        const glm::vec3 feet = remote.controller.feetPosition();
        const glm::vec3 velocity = remote.controller.velocity();
        remote.horizontalSpeed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        remote.walkPhase += remote.horizontalSpeed * step;
        if (m_options.netDebug) {
            SF_INFO("NETDBG player %u wish %.2f,%.2f vel %.2f alive %d pos %.2f,%.2f,%.2f", remote.id,
                    remote.input.wishDirection.x, remote.input.wishDirection.z,
                    remote.horizontalSpeed, remote.alive ? 1 : 0, feet.x, feet.y, feet.z);
        }
    }
    updateRemoteCombat(stepSeconds);
}

void GameApp::updateRemoteCombat(double stepSeconds) {
    const float step = static_cast<float>(stepSeconds);
    const bool roundLive = m_round.phase() == RoundPhase::Live;
    for (RemotePlayer& remote : m_remotePlayers) {
        remote.arsenal.update(step);
        const bool pressed = remote.triggerHeld && !remote.triggerWasHeld;
        remote.triggerWasHeld = remote.triggerHeld;
        if (!remote.alive || !roundLive) continue;

        // Every body this player can hit, described the way the host's shots
        // describe them, so a networked player deals exactly the damage a bot at
        // the same range would. The muzzle sits inside the shooter's own
        // capsule, so his own body is not in the list.
        std::vector<HitTarget> bodies;
        bodies.reserve(m_remotePlayers.size() + m_bots.size() + 1);
        if (m_playerAlive) {
            bodies.push_back(HitTarget::humanoid(kPlayerHitHandle, playerRole(), true,
                                                 m_player.feetPosition(),
                                                 m_player.capsule().radius,
                                                 m_player.capsule().height));
        }
        for (const RemotePlayer& other : m_remotePlayers) {
            if (other.id == remote.id || !other.alive) continue;
            bodies.push_back(HitTarget::humanoid(
                kRemoteHitHandleBase + static_cast<int>(other.id), other.team, true,
                other.controller.feetPosition(), other.controller.capsule().radius,
                other.controller.capsule().height));
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            if (!m_bots[i].alive()) continue;
            bodies.push_back(HitTarget::humanoid(static_cast<int>(i), m_bots[i].team(), true,
                                                 m_bots[i].feetPosition(),
                                                 m_bots[i].config().bodyRadius,
                                                 m_bots[i].config().bodyHeight));
        }

        ShotRequest shot;
        bool dryFire = false;
        if (!remote.arsenal.updateTrigger(remote.triggerHeld, pressed, remote.horizontalSpeed,
                                          &shot, &dryFire)) {
            continue;
        }
        if (m_options.netDebug) {
            SF_INFO("NETDBG player %u fired %s ammo %d bodies %zu", remote.id,
                    remote.arsenal.current().id.c_str(), remote.arsenal.magazineAmmo(),
                    bodies.size());
        }

        const glm::vec3 origin = remote.controller.eyePosition();
        const glm::vec3 direction = viewForward(remote.yaw, remote.pitch);
        const ShotOutcome outcome = m_combat.resolveShot(shot, origin, direction, m_world, nullptr,
                                                         bodies, remote.team, false);
        for (const TargetHit& hit : outcome.targetHits) {
            if (hit.handle == kPlayerHitHandle) {
                damagePlayer(hit.damage, origin);
                continue;
            }
            if (hit.handle >= kRemoteHitHandleBase) {
                const std::uint32_t targetId =
                    static_cast<std::uint32_t>(hit.handle - kRemoteHitHandleBase);
                for (RemotePlayer& other : m_remotePlayers) {
                    if (other.id != targetId || !other.alive) continue;
                    other.health -= hit.damage;
                    if (other.health <= 0.0f) {
                        other.health = 0.0f;
                        other.alive = false;
                        other.input = PlayerInputState();
                        other.useHeld = false;
                        SF_INFO("Network: player %u killed player %u", remote.id, other.id);
                    }
                    break;
                }
                continue;
            }
            if (hit.handle < 0 || static_cast<size_t>(hit.handle) >= m_bots.size()) continue;
            Bot& bot = m_bots[static_cast<size_t>(hit.handle)];
            if (!bot.alive()) continue;
            if (bot.applyDamage(hit.damage)) {
                SF_INFO("Network: player %u killed bot %d", remote.id, hit.handle);
                if (!bot.weaponId().empty()) {
                    dropWeapon(bot.weaponId(), bot.feetPosition(), bot.magazineAmmo());
                }
            }
        }
        if (m_showDebugOverlay) {
            m_lines.addLine(origin, outcome.impactPoint, glm::vec4(1.0f, 0.62f, 0.30f, 0.5f));
        }
    }
}

void GameApp::predictLocalFrame(float deltaSeconds) {
    if (!m_isClient || !m_playerAlive || deltaSeconds <= 0.0f) return;
    PendingInput pending;
    pending.sequence = m_clientFrameSequence;
    pending.input = m_clientFrameInput;
    pending.dt = deltaSeconds;
    m_pendingInputs.push_back(pending);
    // Nothing the server will not acknowledge for a while; a long silence must not
    // grow this without bound.
    if (m_pendingInputs.size() > 240) m_pendingInputs.erase(m_pendingInputs.begin());

    const glm::vec3 before = m_player.feetPosition();
    m_player.update(m_clientFrameInput, deltaSeconds);
    m_predictedTravel += glm::length(m_player.feetPosition() - before);
}

void GameApp::watchNearestPlayer() {
    if (m_remotePlayers.empty()) return;

    if (!m_netWatchPlaced) {
        // Place the camera once, six metres off the body on the side this client
        // already stands on, and keep it there. A body walking across a still
        // frame is what shows interpolation on screen; a camera that follows it
        // would keep it in the same place in every shot.
        // Where the snapshot history puts the body, not where it was last drawn:
        // on the first frame with a body in it, it has not been drawn yet.
        const float placeTime =
            static_cast<float>(nowSeconds()) - SnapshotBuffer::kInterpolationDelay;
        glm::vec3 best(0.0f);
        float bestDistance = 1e9f;
        for (const RemotePlayer& remote : m_remotePlayers) {
            glm::vec3 at = remote.lastDrawnFeet;
            glm::vec3 sampled(0.0f);
            float sampledYaw = 0.0f;
            float sampledPitch = 0.0f;
            if (m_snapshots.sampleActorById(static_cast<std::uint8_t>(remote.id), placeTime, &sampled,
                                            &sampledYaw, &sampledPitch)) {
                at = sampled;
            }
            const float distance = glm::length(at - m_player.feetPosition());
            if (distance < bestDistance) {
                bestDistance = distance;
                best = at;
            }
        }
        glm::vec3 away = m_player.feetPosition() - best;
        away.y = 0.0f;
        if (glm::length(away) < 0.5f) away = glm::vec3(1.0f, 0.0f, 0.0f);
        away = glm::normalize(away);
        m_netWatchEye = m_nav.nearestWalkable(best + away * 6.0f);
        const glm::vec3 target = best + glm::vec3(0.0f, 1.05f, 0.0f);
        const glm::vec3 delta = target - (m_netWatchEye + glm::vec3(0.0f, 1.62f, 0.0f));
        const float flat = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        m_netWatchYaw = degreesf(std::atan2(delta.z, delta.x));
        m_netWatchPitch = degreesf(std::atan2(delta.y, flat));
        m_netWatchPlaced = true;
        SF_INFO("NETWATCH camera at %.2f,%.2f,%.2f yaw %.0f pitch %.0f, watching from %.2f m",
                m_netWatchEye.x, m_netWatchEye.y, m_netWatchEye.z, m_netWatchYaw, m_netWatchPitch,
                glm::length(best - m_netWatchEye));
    }

    // The server's snapshots put this client's own body back where the server says
    // it is, every snapshot, so the camera is re-placed every frame instead.
    m_player.teleport(m_netWatchEye, m_netWatchYaw, m_netWatchPitch);
    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();
}

void GameApp::syncRemotePlayerEntities() {
    const float renderTime = static_cast<float>(nowSeconds()) - SnapshotBuffer::kInterpolationDelay;
    for (RemotePlayer& remote : m_remotePlayers) {
        glm::vec3 feet = remote.controller.feetPosition();
        float yaw = remote.controller.yaw();
        float pitch = remote.controller.pitch();
        if (m_isClient) {
            // Another machine's body is drawn between the two snapshots that
            // bracket the render time, so it walks instead of stepping 20 times
            // a second. With no history yet, its last known pose stands.
            glm::vec3 sampledFeet(0.0f);
            float sampledYaw = 0.0f;
            float sampledPitch = 0.0f;
            if (m_snapshots.sampleActorById(static_cast<std::uint8_t>(remote.id), renderTime,
                                            &sampledFeet, &sampledYaw, &sampledPitch)) {
                feet = sampledFeet;
                yaw = sampledYaw;
                pitch = sampledPitch;
            }
        }
        remote.walkPhase += glm::length(feet - remote.lastDrawnFeet);
        remote.lastDrawnFeet = feet;
        CharacterModel::pose(m_scene, remote.rig, feet, yaw, remote.walkPhase,
                             remote.alive ? 0.0f : 1.0f);
    }
}

void GameApp::reconcileLocalPlayer(const SnapshotMessage& snapshot) {
    for (int i = 0; i < static_cast<int>(snapshot.actorCount); ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.id != snapshot.yourId || actor.isPlayer == 0) continue;
        const glm::vec3 authoritative(actor.x, actor.y, actor.z);
        const glm::vec3 predicted = m_player.feetPosition();

        // Everything the server has applied is settled; everything after it is
        // still ours to replay.
        while (!m_pendingInputs.empty() &&
               m_pendingInputs.front().sequence <= snapshot.ackSequence) {
            m_pendingInputs.erase(m_pendingInputs.begin());
        }

        // The view is this machine's to own: the server's yaw and pitch are what
        // we sent it, so taking them back would fight the mouse.
        m_player.teleport(authoritative, m_player.yaw(), m_player.pitch());
        for (const PendingInput& pending : m_pendingInputs) {
            m_player.update(pending.input, pending.dt);
        }

        const float error = glm::length(m_player.feetPosition() - predicted);
        if (!m_clientPlaced) {
            // The first snapshot puts this body where the server spawned it. That
            // is a placement, not a drift, so it is reported on its own.
            m_clientPlaced = true;
            m_firstPlacementGap = error;
            return;
        }
        m_maxReplayError = std::max(m_maxReplayError, error);
        if (error > kReconcileSnapDistance) ++m_clientSnaps;
        return;
    }
}

void GameApp::updateNetworking(double frameDelta) {
    if (!m_net.isOpen()) return;
    char buffer[1024];
    std::string fromHost;
    unsigned short fromPort = 0;
    int received = 0;
    while ((received = m_net.receiveFrom(buffer, sizeof(buffer), &fromHost, &fromPort)) > 0) {
        const auto* header = reinterpret_cast<const NetMessageHeader*>(buffer);
        if (header->type == static_cast<std::uint8_t>(NetMessageType::Hello) &&
            messageLooksValid<HelloMessage>(buffer, received) && m_isServer) {
            const std::uint32_t id =
                m_netSession.accept(fromHost, fromPort, RoundManager::kDefendingTeam,
                                    m_nav.nearestWalkable(m_bombSites.siteB));
            WelcomeMessage welcome;
            welcome.playerIndex = id;
            if (id != 0) {
                RemotePlayer remote;
                remote.id = id;
                remote.spawnFeet = m_nav.nearestWalkable(m_bombSites.siteB);
                remote.controller.configure(PlayerConfig());
                remote.controller.teleport(remote.spawnFeet, 90.0f, 0.0f);
                remote.arsenal.reset(m_weaponDatabase);
                remote.arsenal.equipById("rifle");
                remote.controller.setWorld(&m_world);
                remote.health = 100.0f;
                remote.alive = true;
                char prefix[32];
                std::snprintf(prefix, sizeof(prefix), "remote-%u", id);
                CharacterModel::build(m_scene, m_characterMeshes, m_uniforms[1], m_uniforms[2],
                                      prefix, &remote.rig);
                m_remotePlayers.push_back(remote);
                SF_INFO("Network: player %u joined from %s:%u", id, fromHost.c_str(), fromPort);
            } else {
                SF_INFO("Network: refused a connection from %s:%u, the server is full",
                        fromHost.c_str(), fromPort);
            }
            m_net.sendTo(fromHost, fromPort, &welcome, sizeof(welcome));
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Input) &&
                   messageLooksValid<InputMessage>(buffer, received) && m_isServer) {
            ++m_inputsReceived;
            std::uint32_t sender = 0;
            for (const NetPlayerState& player : m_netSession.players()) {
                if (player.host == fromHost && player.port == fromPort) sender = player.id;
            }
            const InputMessage& message = *reinterpret_cast<const InputMessage*>(buffer);
            std::string error;
            if (sender != 0 && m_netSession.receiveInput(sender, message, &error)) {
                for (RemotePlayer& remote : m_remotePlayers) {
                    if (remote.id != sender) continue;
                    const float yawRadians = radiansf(message.yaw);
                    const glm::vec3 forward(std::cos(yawRadians), 0.0f, std::sin(yawRadians));
                    const glm::vec3 right(-std::sin(yawRadians), 0.0f, std::cos(yawRadians));
                    glm::vec3 wish = forward * message.moveZ + right * message.moveX;
                    const float length = glm::length(wish);
                    if (length > 1.0f) wish /= length;
                    remote.yaw = message.yaw;
                    remote.pitch = message.pitch;
                    remote.input.wishDirection = wish;
                    remote.input.jump = message.jump != 0;
                    remote.input.crouch = message.crouch != 0;
                    remote.input.sprint = message.sprint != 0;
                    remote.triggerHeld = message.firing != 0;
                    remote.useHeld = message.use != 0;
                    if (message.grenade != 0 && remote.alive &&
                        m_round.phase() == RoundPhase::Live) {
                        // The throw comes from this player's hand along this
                        // player's view, not from the host's.
                        const GrenadeKind kind = message.grenade == 2 ? GrenadeKind::Flash
                                                                     : GrenadeKind::Smoke;
                        int& carried = kind == GrenadeKind::Smoke ? remote.smokeGrenades
                                                                  : remote.flashGrenades;
                        const glm::vec3 forward = viewForward(remote.yaw, remote.pitch);
                        const glm::vec3 origin = remote.controller.eyePosition() + forward * 0.45f;
                        const glm::vec3 direction = forward + glm::vec3(0.0f, 0.10f, 0.0f);
                        if (carried > 0 &&
                            m_grenades.throwGrenade(kind, origin, direction, remote.team, true)) {
                            --carried;
                            SF_INFO("Network: player %u threw a %s (%d left)", remote.id,
                                    grenadeKindName(kind), carried);
                        }
                    }
                    if (message.reload != 0) remote.arsenal.startReload();
                    if (message.switchWeapon != 0) {
                        static const char* kSlots[] = {"pistol",  "rifle",        "smg", "shotgun",
                                                       "sniper", "machinegun", "knife"};
                        if (message.switchWeapon >= 1 && message.switchWeapon <= 7) {
                            remote.arsenal.equipById(kSlots[message.switchWeapon - 1]);
                        } else if (message.switchWeapon == 200) {
                            remote.arsenal.cycleWeapon(1);
                        } else if (message.switchWeapon == 199) {
                            remote.arsenal.cycleWeapon(-1);
                        }
                    }
                }
            } else if (sender != 0) {
                SF_INFO("Network: refused input from player %u (%s)", sender, error.c_str());
            }
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Snapshot) &&
                   messageLooksValid<SnapshotMessage>(buffer, received) && m_isClient) {
            const SnapshotMessage& snapshot = *reinterpret_cast<const SnapshotMessage*>(buffer);
            m_snapshots.push(snapshot, static_cast<float>(nowSeconds()));
            reconcileLocalPlayer(snapshot);
            applySnapshot(snapshot);
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Bye) &&
                   received >= static_cast<int>(sizeof(NetMessageHeader)) && m_isServer) {
            for (const NetPlayerState& player : m_netSession.players()) {
                if (player.host != fromHost || player.port != fromPort) continue;
                SF_INFO("Network: player %u left", player.id);
                dropRemotePlayer(player.id);
                break;
            }
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Welcome) &&
                   messageLooksValid<WelcomeMessage>(buffer, received)) {
            m_localPlayerId = reinterpret_cast<const WelcomeMessage*>(buffer)->playerIndex;
            SF_INFO("Network: joined the server as player %u", m_localPlayerId);
        }
    }

    if (m_isServer) {
        m_netSession.tick(static_cast<float>(frameDelta));
        // A client that went quiet loses its slot; its body goes with it.
        for (size_t i = m_remotePlayers.size(); i-- > 0;) {
            if (m_netSession.find(m_remotePlayers[i].id) == nullptr) {
                SF_INFO("Network: player %u timed out", m_remotePlayers[i].id);
                dropRemotePlayer(m_remotePlayers[i].id);
            }
        }
        // 20 snapshots a second is plenty at these speeds and keeps the packet
        // rate small on a LAN.
        m_snapshotTimer += static_cast<float>(frameDelta);
        if (m_snapshotTimer >= 0.05f) {
            m_snapshotTimer = 0.0f;
            sendSnapshot();
        }
    } else if (m_isClient) {
        InputMessage input;
        input.sequence = ++m_inputSequence;
        input.yaw = m_player.yaw();
        input.pitch = m_player.pitch();
        const Input& keys = m_window.input();
        input.moveZ = (keys.keyDown(Key::W) ? 1.0f : 0.0f) - (keys.keyDown(Key::S) ? 1.0f : 0.0f);
        input.moveX = (keys.keyDown(Key::D) ? 1.0f : 0.0f) - (keys.keyDown(Key::A) ? 1.0f : 0.0f);
        input.jump = m_playerInput.jump ? 1 : 0;
        input.crouch = m_playerInput.crouch ? 1 : 0;
        input.sprint = m_playerInput.sprint ? 1 : 0;
        input.firing = (keys.mouseDown(0) && m_cursorCaptured && m_playerAlive) ? 1 : 0;
        input.reload = keys.keyPressed(Key::R) ? 1 : 0;
        static const Key kSlotKeys[] = {Key::Digit1, Key::Digit2, Key::Digit3, Key::Digit4,
                                        Key::Digit5, Key::Digit6, Key::Digit7};
        for (int slot = 0; slot < 7; ++slot) {
            if (keys.keyPressed(kSlotKeys[slot])) {
                input.switchWeapon = static_cast<std::uint8_t>(slot + 1);
            }
        }
        if (keys.keyPressed(Key::Q)) input.switchWeapon = 199;
        if (keys.keyPressed(Key::F)) input.grenade = 1;
        if (keys.keyPressed(Key::V)) input.grenade = 2;
        m_net.sendTo(m_connectHost, m_connectPort, &input, sizeof(input));

        // The same wish the server will build from this packet, so this machine
        // can move its own body now instead of waiting for the round trip.
        const float yawRadians = radiansf(input.yaw);
        const glm::vec3 forward(std::cos(yawRadians), 0.0f, std::sin(yawRadians));
        const glm::vec3 right(-std::sin(yawRadians), 0.0f, std::cos(yawRadians));
        glm::vec3 wish = forward * input.moveZ + right * input.moveX;
        if (glm::length(wish) > 1.0f) wish = glm::normalize(wish);
        m_clientFrameInput.wishDirection = wish;
        m_clientFrameInput.jump = input.jump != 0;
        m_clientFrameInput.crouch = input.crouch != 0;
        m_clientFrameInput.sprint = input.sprint != 0;
        m_clientFrameSequence = input.sequence;
    }
}


} // namespace sf
