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

// The round and the bomb: who is on which side, the bomb's journey from carried to
// planted to defused, the plan the attackers share, and the spawns each round.

bool GameApp::playerAtBombSite() const {
    return glm::length(m_player.feetPosition() - m_bombSites.siteA) <= 2.6f ||
           glm::length(m_player.feetPosition() - m_bombSites.siteB) <= 2.6f;
}

bool GameApp::playerAtBomb() const {
    return glm::length(m_player.feetPosition() - m_bombPosition) <= 2.2f &&
           m_world.lineOfSight(m_player.eyePosition(), m_bombPosition + glm::vec3(0,.12f,0));
}

glm::vec3 GameApp::flankWaypoint(const glm::vec3& site) {
    // A point wide of the halfway mark between spawn and site: the second element
    // takes a different line in without ever stopping on it.
    if (m_flankWaypointSite == m_bombPlan.site && m_flankWaypointSet) return m_flankWaypoint;
    glm::vec3 approach = site - m_spawnPoint.feetPosition;
    approach.y = 0.0f;
    if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
    approach = glm::normalize(approach);
    glm::vec3 side = glm::cross(approach, glm::vec3(0.0f, 1.0f, 0.0f));
    side = glm::length(side) < 1e-3f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(side);
    const float span = glm::length(site - m_spawnPoint.feetPosition);
    const glm::vec3 mid = m_spawnPoint.feetPosition + approach * (span * 0.55f);
    m_flankWaypoint = m_nav.nearestWalkable(mid + side * kFlankWidth);
    m_flankWaypointSite = m_bombPlan.site;
    m_flankWaypointSet = true;
    SF_INFO("ENTRY waypoint for site %c at %.1f,%.1f,%.1f", m_bombPlan.site == 0 ? 'A' : 'B',
            m_flankWaypoint.x, m_flankWaypoint.y, m_flankWaypoint.z);
    return m_flankWaypoint;
}

const std::vector<glm::vec3>& GameApp::postPlantHolds() {
    // Worked out once per plant: a ring of points around the bomb that can see it,
    // ordered by how much cover they have from the defenders' side. A defuser has
    // to be visible to be shot, and the man watching him should not be standing in
    // the open doing it.
    if (m_postPlantHoldsReady) return m_postPlantHolds;
    m_postPlantHolds.clear();
    m_postPlantHoldsReady = true;
    glm::vec3 approach = m_spawnPoint.feetPosition - m_bombPosition;
    approach.y = 0.0f;
    if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
    approach = glm::normalize(approach);
    const glm::vec3 bombEye = m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f);
    const float eyeHeight = m_player.eyePosition().y - m_player.feetPosition().y;
    struct Candidate {
        glm::vec3 point;
        int cover;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (int step = 0; step < 16; ++step) {
        const float angle = static_cast<float>(step) * 6.2831853f / 16.0f;
        const glm::vec3 dir(std::cos(angle), 0.0f, std::sin(angle));
        for (float radius : {8.0f, 11.0f}) {
            const glm::vec3 point = m_nav.nearestWalkable(m_bombPosition + dir * radius);
            const float distance = glm::length(point - m_bombPosition);
            if (distance < 6.0f || distance > 13.0f) continue;
            const glm::vec3 eye = point + glm::vec3(0.0f, eyeHeight, 0.0f);
            if (!m_world.lineOfSight(eye, bombEye)) continue;
            // Cover from the defenders' side: something between the point and the
            // direction they come from.
            const bool blocked = !m_world.lineOfSight(eye, eye + approach * 14.0f);
            candidates.push_back({point, blocked ? 1 : 0, distance});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.cover != b.cover) return a.cover > b.cover;
        return a.distance < b.distance;
    });
    for (const Candidate& candidate : candidates) {
        bool tooClose = false;
        for (const glm::vec3& taken : m_postPlantHolds) {
            if (glm::length(taken - candidate.point) < 4.0f) tooClose = true;
        }
        if (!tooClose) m_postPlantHolds.push_back(candidate.point);
    }
    SF_INFO("POSTPLANT_HOLDS %zu points around the bomb", m_postPlantHolds.size());
    return m_postPlantHolds;
}

void GameApp::placeBombVisual(bool visible) {
    if (m_bombEntity == kInvalidEntity) return;
    Entity& bomb = m_scene.entity(m_bombEntity);
    const glm::vec3 at = visible ? m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f)
                                 : glm::vec3(0.0f, -200.0f, 0.0f);
    bomb.transform.position = at;
    bomb.worldBoundsCenter = at;
    if (m_bombLampEntity != kInvalidEntity) {
        Entity& lamp = m_scene.entity(m_bombLampEntity);
        lamp.transform.position = at + glm::vec3(0.0f, 0.16f, 0.0f);
        lamp.worldBoundsCenter = lamp.transform.position;
    }
}

void GameApp::dropBombAt(const glm::vec3& at) {
    if (!m_round.dropBomb()) return;
    m_dropper = m_bombCarrier;
    m_bombCarrier = -2;
    m_pickupCooldown = 1.0f;
    m_bombPosition = m_nav.nearestWalkable(at);
    placeBombVisual(true);
    SF_INFO("Bomb dropped at %.1f %.1f %.1f", m_bombPosition.x, m_bombPosition.y, m_bombPosition.z);
}

bool GameApp::canUseBomb() const {
    if (!m_playerAlive || m_round.phase() != RoundPhase::Live) return false;
    if (playerRole() == RoundManager::kDefendingTeam)
        return m_round.bomb() == BombState::Planted && playerAtBomb();
    if (m_round.bomb() == BombState::Dropped) return playerAtBomb();
    return m_round.bomb() == BombState::Carried && m_bombCarrier == -1 && playerAtBombSite();
}

void GameApp::seedDeathmatchPickups() {
    // A deathmatch opens with guns on the floor to fight over, not a bare map:
    // four of the rack placed on walkable ground away from the spawns, so a body
    // that starts with nothing has somewhere to go.
    const std::vector<WeaponDefinition>& rack = m_weaponDatabase.all();
    if (rack.empty()) return;
    unsigned int state = 0x5f3a91u;
    const char* wanted[] = {"pistol", "smg", "rifle", "shotgun"};
    int placed = 0;
    for (const char* id : wanted) {
        const WeaponDefinition* found = nullptr;
        for (const WeaponDefinition& weapon : rack) {
            if (weapon.id == id) {
                found = &weapon;
                break;
            }
        }
        if (found == nullptr) continue;
        // Walkable points, spread out by taking one every other draw.
        const glm::vec3 spot = m_nav.randomWalkablePoint(&state);
        dropWeapon(found->id, spot, found->magazine);
        ++placed;
    }
    SF_INFO("Deathmatch: %d weapons placed for pickup", placed);
}

void GameApp::beginRoundSpawns() {
    const bool swapped = m_round.sidesSwapped();
    const auto feet = swapped ? glm::vec3(0,0,-26) : m_spawnPoint.feetPosition;
    const float yaw = swapped ? 90.0f : m_spawnPoint.yawDegrees;
    m_player.teleport(feet, yaw, m_spawnPoint.pitchDegrees);
    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();
    m_playerHealth = 100;
    m_playerAlive = true;
    clearGroundWeapons();
    if (m_round.deathmatch()) seedDeathmatchPickups();
    // Grenades are bought per round like the rest of the kit.
    m_smokeGrenades = 0;
    m_flashGrenades = 0;
    m_grenades.clear();
    m_flashVisuals.clear();
    m_flashBlind = 0.0f;
    m_flashPeak = 0.0f;
    m_bombCarrier = swapped ? (static_cast<std::size_t>(m_allyCount) < m_bots.size() ? m_allyCount : -2) : -1;
    m_attackArrivals.assign(m_bots.size(), -1.0f);
    m_postPlantClock = -1.0f;
    m_firstDefenderAtBomb = -1.0f;
    m_postPlantLogged = false;
    m_postPlantHoldsReady = false;
    m_postPlantHolds.clear();
    m_flankWaypointSet = false;
    m_firstArrivalLogged = false;
    m_dropper = -2;
    m_pickupCooldown = 0;
    placeBombVisual(false);
    for (size_t i = 0; i < m_bots.size(); ++i) {
        const auto spot = m_botSpawnFeet[i];
        const bool attacker = (static_cast<int>(i) < m_allyCount) != swapped;
        m_bots[i].spawn(spot, attacker ? m_spawnPoint.yawDegrees : 90.0f);
        // Deathmatch is free for all: one team each, so the enemy test in Bot
        // makes every other body a target and nobody an ally.
        const int team = m_round.deathmatch()
                             ? 100 + static_cast<int>(i)
                             : (attacker ? RoundManager::kAttackingTeam
                                         : RoundManager::kDefendingTeam);
        m_bots[i].setTeam(team);
        m_botFall[i] = 0.0f;
        m_botLastFeet[i] = spot;
        if (i < m_botCharacters.size()) {
            m_botCharacters[i].time = 0;
            m_botCharacters[i].shots = static_cast<unsigned>(m_bots[i].shotsFired());
            m_botCharacters[i].motion = CharacterMotion::Idle;
        }
    }
    syncBotEntities();
    SF_INFO("Round %d begins: %s, player %s", m_round.roundNumber(), roundPhaseName(m_round.phase()),
            swapped ? "defender" : "attacker");
}

void GameApp::updateRound(float stepSeconds) {
    if (m_round.deathmatch()) {
        // Deathmatch has no rounds, no bomb and no objectives: the clock is the
        // match, and the bots hunt. Their teams are set once at spawn, one team
        // each, so every body in the match is an enemy of every other.
        m_round.update(stepSeconds, RoundInput());
        if (m_round.matchOver() && m_screen == Screen::Playing) {
            SF_INFO("Deathmatch over: %s wins with %d kills, %d kills in the match",
                    m_round.matchWinner() == 0 ? "you" : "a bot", m_round.leaderKills(),
                    m_round.totalKills());
            setScreen(Screen::MatchOver);
        }
        return;
    }
    const int roundBefore = m_round.roundNumber();
    const bool wasSwapped = m_round.sidesSwapped();
    const auto phaseBefore = m_round.phase();
    const bool live = phaseBefore == RoundPhase::Live;
    RoundInput input;
    input.aliveAttackers = m_playerAlive && playerRole() == RoundManager::kAttackingTeam;
    input.aliveDefenders = m_playerAlive && playerRole() == RoundManager::kDefendingTeam;
    for (const auto& bot : m_bots) {
        if (!bot.alive()) continue;
        if (bot.team() == RoundManager::kAttackingTeam) ++input.aliveAttackers;
        else ++input.aliveDefenders;
    }
    glm::vec3 plantFeet = m_player.feetPosition();
    // Which connected player is carrying the bomb, 0 when none is. The round
    // only knows that somebody carries it; this is who.
    if (m_bombPlayerCarrier != 0) {
        bool stillThere = false;
        for (const RemotePlayer& remote : m_remotePlayers) {
            if (remote.id == static_cast<std::uint32_t>(m_bombPlayerCarrier) && remote.alive) {
                stillThere = true;
                plantFeet = remote.controller.feetPosition();
            }
        }
        if (!stillThere) {
            // The carrier is gone: the bomb goes where they fell.
            const glm::vec3 at = plantFeet;
            if (m_round.bomb() == BombState::Carried) {
                m_bombPlayerCarrier = 0;
                m_bombCarrier = -2;
                dropBombAt(at);
            } else {
                m_bombPlayerCarrier = 0;
            }
        }
    }
    if (live) {
        m_pickupCooldown = std::max(0.0f, m_pickupCooldown - stepSeconds);
        if (m_bombCarrier >= 0 && !m_bots[static_cast<size_t>(m_bombCarrier)].alive())
            dropBombAt(m_bots[static_cast<size_t>(m_bombCarrier)].feetPosition());
        if (m_round.bomb() == BombState::Dropped) {
            int pickup = -2;
            if (m_playerAlive && playerRole() == RoundManager::kAttackingTeam && playerAtBomb() &&
                m_window.input().keyDown(Key::E) && (m_dropper != -1 || m_pickupCooldown <= 0)) pickup = -1;
            for (size_t i = 0; pickup == -2 && i < m_bots.size(); ++i) {
                const auto& bot = m_bots[i];
                if (bot.alive() && bot.team() == RoundManager::kAttackingTeam &&
                    (m_dropper != static_cast<int>(i) || m_pickupCooldown <= 0) &&
                    glm::length(bot.feetPosition()-m_bombPosition) < 1.6f &&
                    m_world.lineOfSight(bot.eyePosition(),m_bombPosition+glm::vec3(0,.12f,0))) pickup = static_cast<int>(i);
            }
            if (pickup == -2) {
                for (const RemotePlayer& remote : m_remotePlayers) {
                    if (!remote.alive || remote.team != RoundManager::kAttackingTeam) continue;
                    if (!remote.useHeld) continue;
                    if (glm::length(remote.controller.feetPosition() - m_bombPosition) > 2.2f) continue;
                    if (!m_world.lineOfSight(remote.controller.eyePosition(),
                                             m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                        continue;
                    }
                    pickup = -3;
                    m_bombPlayerCarrier = static_cast<int>(remote.id);
                    break;
                }
            }
            if (pickup != -2 && m_round.pickUpBomb()) {
                if (pickup >= 0 || pickup == -1) m_bombCarrier = pickup;
                if (pickup == -3) m_bombCarrier = -2;
                placeBombVisual(false);
                SF_INFO("Bomb picked up by %s",
                        pickup == -1 ? "player"
                                     : (pickup == -3 ? "a connected player" : "attacker bot"));
            }
        }
        if (m_round.bomb() != BombState::Planted) updateBombPlan(stepSeconds);
        // Post-plant: what the attacking side does once the bomb is down decides
        // whether the round is held. Measured at the moment the first defender
        // reaches the bomb, which is the decision point, not at the round end.
        if (m_round.bomb() == BombState::Planted && !m_postPlantLogged) {
            const float roundClock =
                static_cast<float>(m_round.config().roundSeconds - m_round.timeRemaining());
            if (m_postPlantClock < 0.0f) m_postPlantClock = roundClock;
            if (m_firstDefenderAtBomb < 0.0f) {
                float nearestDefender = 1.0e9f;
                for (const Bot& other : m_bots) {
                    if (!other.alive() || other.team() != RoundManager::kDefendingTeam) continue;
                    nearestDefender =
                        std::min(nearestDefender,
                                 glm::length(other.feetPosition() - m_bombPosition));
                }
                if (nearestDefender <= 3.5f) {
                    m_firstDefenderAtBomb = roundClock - m_postPlantClock;
                    SF_INFO("POSTPLANT_ARRIVE after=%.1fs nearest_defender=%.1f bomb=%.1f,%.1f,%.1f",
                            static_cast<double>(m_firstDefenderAtBomb),
                            static_cast<double>(nearestDefender), m_bombPosition.x,
                            m_bombPosition.y, m_bombPosition.z);
                }
            }
            if (m_firstDefenderAtBomb >= 0.0f) {
                int alive = 0;
                int onBomb = 0;
                int covering = 0;
                float nearest = 1.0e9f;
                float total = 0.0f;
                for (const Bot& other : m_bots) {
                    if (!other.alive() || other.team() != RoundManager::kAttackingTeam) continue;
                    ++alive;
                    const float distance = glm::length(other.feetPosition() - m_bombPosition);
                    nearest = std::min(nearest, distance);
                    total += distance;
                    if (distance <= 3.0f) {
                        ++onBomb;
                    } else if (distance <= 20.0f &&
                               m_world.lineOfSight(other.eyePosition(),
                                                   m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                        ++covering;
                    }
                }
                SF_INFO("POSTPLANT alive=%d on_bomb=%d covering=%d nearest=%.1f mean=%.1f "
                        "defender_at_bomb=%.1fs",
                        alive, onBomb, covering, alive ? nearest : 0.0f,
                        alive ? total / static_cast<float>(alive) : 0.0f, m_firstDefenderAtBomb);
                m_postPlantLogged = true;
            }
        }
        {
            // Entry timing and togetherness: when each attacker first reached the
            // site, and how many of the side were there when the first one was.
            const glm::vec3 site = bombTargetPosition();
            if (m_attackArrivals.size() != m_bots.size()) m_attackArrivals.assign(m_bots.size(), -1.0f);
            const float roundClock =
                static_cast<float>(m_round.config().roundSeconds - m_round.timeRemaining());
            bool anyArrived = false;
            for (size_t i = 0; i < m_bots.size(); ++i) {
                if (m_attackArrivals[i] >= 0.0f) {
                    anyArrived = true;
                    continue;
                }
                if (!m_bots[i].alive() || m_bots[i].team() != RoundManager::kAttackingTeam) continue;
                if (glm::length(m_bots[i].feetPosition() - site) > 3.0f) continue;
                m_attackArrivals[i] = roundClock;
                anyArrived = true;
                SF_INFO("ATTACK_ARRIVE bot=%zu t=%.1f", i, static_cast<double>(roundClock));
            }
            if (anyArrived && !m_firstArrivalLogged) {
                m_firstArrivalLogged = true;
                int together = 0;
                for (size_t i = 0; i < m_bots.size(); ++i) {
                    if (!m_bots[i].alive() || m_bots[i].team() != RoundManager::kAttackingTeam) continue;
                    if (glm::length(m_bots[i].feetPosition() - site) <= 6.0f) ++together;
                }
                SF_INFO("ATTACK_TOGETHER attackers=%d at t=%.1f", together,
                        static_cast<double>(roundClock));
            }
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            auto& bot = m_bots[i];
            if (!bot.alive()) continue;
            const bool attacker = bot.team() == RoundManager::kAttackingTeam;
            // Who has a job that outranks the firefight: the carrier walking to a
            // site, anyone going to a dropped bomb, a defender going to a planted
            // one.
            const bool carrier = static_cast<int>(i) == m_bombCarrier;
            const BombState bombState = m_round.bomb();
            bot.setObjectiveIsUrgent((carrier && bombState == BombState::Carried) ||
                                     (attacker && bombState == BombState::Dropped) ||
                                     (!attacker && bombState == BombState::Planted));
            if (attacker && m_round.bomb() == BombState::Planted) {
                // Hold the bomb, do not stand on it. Each attacker takes a point
                // 7-12 m off it with a line to it, so a defuser can be shot, and
                // prefers one with something between it and the way the defenders
                // come from.
                const std::vector<glm::vec3>& holds = postPlantHolds();
                if (!holds.empty()) {
                    bot.goToObjective(holds[i % holds.size()]);
                } else {
                    bot.goToObjective(m_bombPosition);
                }
            } else if ((attacker && m_round.bomb() == BombState::Dropped) ||
                (!attacker && m_round.bomb() == BombState::Planted)) bot.goToObjective(m_bombPosition);
            else if (attacker) {
                // Two bearings, both moving from the start: half the side swings
                // wide of the direct line on the way in, so the second contact
                // comes from an angle the defenders are not holding while the first
                // one is still alive. Nothing waits, because a parked element is
                // pressure the site does not feel.
                const glm::vec3 site = bombTargetPosition();
                const bool flank = (i % 2) == 1 && static_cast<int>(i) != m_bombCarrier;
                if (!flank) {
                    bot.goToObjective(site);
                } else {
                    const glm::vec3 wide = flankWaypoint(site);
                    bot.goToObjective(glm::length(bot.feetPosition() - wide) > 5.0f ? wide : site);
                }
            } else {
                // Defenders split across the two sites and rotate: the side the
                // attackers are pushing gets two of every three, the other site
                // keeps one watching.
                // Rotation by what the side actually knows, not by the plan: the
                // site an attacker was most recently seen or reported near gets
                // two of every three defenders, and with no contact at all the
                // side splits evenly instead of guessing.
                float scoreA = 1.0e9f;
                float scoreB = 1.0e9f;
                const EnemyContact* contacts =
                    m_squadIntel[RoundManager::kDefendingTeam].contacts();
                const int contactCount = m_squadIntel[RoundManager::kDefendingTeam].contactCount();
                for (int c = 0; c < contactCount; ++c) {
                    if (!contacts[c].live) continue;
                    scoreA = std::min(scoreA, glm::length(contacts[c].position - m_bombSites.siteA) +
                                                 contacts[c].age * 4.0f);
                    scoreB = std::min(scoreB, glm::length(contacts[c].position - m_bombSites.siteB) +
                                                 contacts[c].age * 4.0f);
                }
                const bool hotIsA = scoreA <= scoreB;
                const bool haveContact = std::min(scoreA, scoreB) < 1.0e8f;
                const bool holdHotSite = haveContact ? (i % 3) != 0 : (i % 2) == 0;
                const glm::vec3 hot = hotIsA ? m_bombSites.siteA : m_bombSites.siteB;
                const glm::vec3 cold = hotIsA ? m_bombSites.siteB : m_bombSites.siteA;
                // Hold the approach, not the plant spot. A defender standing on
                // the site is behind the fight by the time anyone arrives, and one
                // standing in the open lane is the first thing shot. The hold
                // point sits off the site on the side the attackers come from, and
                // the two men on a site are offset sideways so they do not stand
                // in each other's line.
                const glm::vec3 watched = holdHotSite ? hot : cold;
                glm::vec3 approach = m_spawnPoint.feetPosition - watched;
                approach.y = 0.0f;
                if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
                approach = glm::normalize(approach);
                const glm::vec3 sideways =
                    glm::normalize(glm::cross(approach, glm::vec3(0.0f, 1.0f, 0.0f)));
                const float lateral = (i % 2 == 0) ? 1.0f : -1.0f;
                const glm::vec3 holdPoint = m_nav.nearestWalkable(
                    watched + approach * kDefenderHoldDistance + sideways * (lateral * 3.0f));
                // A snapped hold point that lands nowhere near the site is worse
                // than standing on it.
                bot.goToObjective(glm::length(holdPoint - watched) <= 16.0f ? holdPoint : watched);
            }
            if (!attacker && m_round.bomb() == BombState::Planted &&
                glm::length(bot.feetPosition()-m_bombPosition) < 2.0f &&
                m_world.lineOfSight(bot.eyePosition(), m_bombPosition + glm::vec3(0,.12f,0))) input.defuseHeld = true;
        }
        const bool useHeld = m_playerAlive && m_window.input().keyDown(Key::E);
        if (m_round.bomb() == BombState::Carried) {
            if (m_bombCarrier == -1) input.plantHeld = useHeld && playerAtBombSite() && m_player.grounded();
            if (m_bombCarrier >= 0) {
                const auto& carrier = m_bots[static_cast<size_t>(m_bombCarrier)];
                plantFeet = carrier.feetPosition();
                input.plantHeld = carrier.alive() &&
                                  glm::length(plantFeet - bombTargetPosition()) < 2.2f;
            }
        }
        if (playerRole() == RoundManager::kDefendingTeam && useHeld && playerAtBomb())
            input.defuseHeld = true;

        // A connected player plants and defuses through the same round state the
        // host does: their use key becomes the round's plant or defuse input, and
        // the site or bomb position is theirs, not the host's.
        if (m_round.bomb() == BombState::Carried && m_bombPlayerCarrier != 0) {
            for (const RemotePlayer& remote : m_remotePlayers) {
                if (remote.id != static_cast<std::uint32_t>(m_bombPlayerCarrier)) continue;
                if (!remote.alive || !remote.useHeld) break;
                const glm::vec3 feet = remote.controller.feetPosition();
                const bool atSite = glm::length(feet - m_bombSites.siteA) <= 2.6f ||
                                    glm::length(feet - m_bombSites.siteB) <= 2.6f;
                plantFeet = feet;
                input.plantHeld = atSite && remote.controller.grounded();
                break;
            }
        }
        if (m_round.bomb() == BombState::Planted) {
            for (const RemotePlayer& remote : m_remotePlayers) {
                if (!remote.alive || remote.team != RoundManager::kDefendingTeam) continue;
                if (!remote.useHeld) continue;
                if (glm::length(remote.controller.feetPosition() - m_bombPosition) > 2.2f) continue;
                if (!m_world.lineOfSight(remote.controller.eyePosition(),
                                         m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                    continue;
                }
                input.defuseHeld = true;
            }
        }
    }

    const BombState bombBefore = m_round.bomb();
    m_round.update(stepSeconds, input);

    if (bombBefore == BombState::Carried && m_round.bomb() == BombState::Planted) {
        m_bombPosition = plantFeet;
        const int planter = m_bombCarrier;
        const int planterPlayer = m_bombPlayerCarrier;
        m_bombPlayerCarrier = 0;
        m_bombCarrier = -2;
        m_bombPlantedThisRound = true;
        m_audio.play(SoundId::BombPlanted, 0.7f);
        m_bombBeepTimer = 0.0f;
        placeBombVisual(true);
        SF_INFO("Bomb planted by %s; %.0f s fuse",
                planterPlayer != 0 ? "a connected player"
                                   : (planter == -1 ? "player" : "attacker bot"),
                m_round.bombTimeRemaining());
    }
    if (m_bombLampEntity != kInvalidEntity) {
        const bool onTheGround = m_round.bomb() == BombState::Planted ||
                                 m_round.bomb() == BombState::Dropped;
        const float rate = m_round.bomb() == BombState::Planted ? 6.0f : 1.6f;
        m_bombLampPhase += stepSeconds * rate;
        const bool lit = onTheGround && std::fmod(m_bombLampPhase, 1.0f) < 0.5f;
        Entity& lamp = m_scene.entity(m_bombLampEntity);
        lamp.renderer.visible = lit;
        lamp.worldBoundsCenter = onTheGround ? lamp.transform.position : glm::vec3(0.0f, -200.0f, 0.0f);
    }
    if (m_round.bomb() == BombState::Planted) {
        // The beep speeds up as the fuse runs down.
        m_bombBeepTimer -= stepSeconds;
        if (m_bombBeepTimer <= 0.0f) {
            const float fuse = std::max(0.05f, m_round.bombTimeRemaining() / m_round.config().bombFuseSeconds);
            m_audio.playAt(SoundId::BombBeep, m_bombPosition, 0.7f, 0.9f + 0.6f * (1.0f - fuse));
            m_bombBeepTimer = std::max(0.12f, 1.0f * fuse);
        }
    }

    if ((m_round.phase() == RoundPhase::Ended || m_round.matchOver()) && !m_roundSettled) {
        m_roundSettled = true;
        SF_INFO("ROUND_END round=%d reason=%s winner=%d score=%d-%d planted=%d",
                m_round.roundNumber(), roundEndReasonName(m_round.lastReason()),
                static_cast<int>(m_round.lastWinner()), m_round.playerScore(),
                m_round.opponentScore(), m_bombPlantedThisRound ? 1 : 0);
        const auto awards = m_economy.settleRound(m_round.lastWinner(), m_round.lastReason(),
                                                  m_bombPlantedThisRound);
        m_playerMoney = m_economy.clampMoney(m_playerMoney + awards[playerRole()].money);
        for (std::size_t i = 0; i < m_bots.size() && i < m_botMoney.size(); ++i) {
            m_botMoney[i] = m_economy.clampMoney(m_botMoney[i] + awards[m_bots[i].team()].money);
        }
        if (m_round.lastReason() == RoundEndReason::BombDefuse) {
            m_audio.play(SoundId::BombDefused, 0.7f);
        }
        m_audio.play(m_round.lastWinner() == playerRole() ? SoundId::RoundWin : SoundId::RoundLose, 0.7f);
        SF_INFO("Round %d: %s, +$%d, wallet $%d", m_round.roundNumber(),
                roundEndReasonName(m_round.lastReason()), awards[playerRole()].money, m_playerMoney);
    }
    if (m_round.phase() == RoundPhase::Ended || m_round.phase() == RoundPhase::MatchOver) {
        if (phaseBefore != m_round.phase()) {
            SF_INFO("Round over: %s, score %d - %d", roundEndReasonName(m_round.lastReason()),
                    m_round.playerScore(), m_round.opponentScore());
        }
        placeBombVisual(false);
    }
    if (m_round.matchOver() && m_screen == Screen::Playing) {
        setScreen(Screen::MatchOver);
    }
    if (phaseBefore != RoundPhase::Halftime && m_round.phase() == RoundPhase::Halftime)
        SF_INFO("HALFTIME: %d-%d; switching sides in %.0fs",m_round.playerScore(), m_round.opponentScore(),m_round.timeRemaining());
    if (!wasSwapped && m_round.sidesSwapped()) {
        m_economy.reset(EconomyRules());
        m_playerMoney = m_economy.rules().startingMoney;
        m_playerArmour = 0;
        m_botMoney.clear();
        m_arsenal.reset(m_weaponDatabase);
        const int count = static_cast<int>(m_bots.size());
        spawnBots(count);
        SF_INFO("HALFTIME: player now defends; score preserved at %d-%d", m_round.playerScore(),m_round.opponentScore());
    }
    if (m_round.roundNumber() != roundBefore) {
        // A new round started: everyone is back on their feet.
        m_roundShotsAtStart = 0.0f;
        m_roundSettled = false;
        m_bombPlantedThisRound = false;
        m_bombPlanValid = false;
        m_bombPlanTimer = 0.0f;
        beginRoundSpawns();
        // A new round means a new buy: bots spend what they have.
        assignBotWeapons();
        m_audio.play(SoundId::RoundStart, 0.6f);
    }
}


} // namespace sf
