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

// The bots: spawning, the per-step update, their weapons and their shots, and the
// link between a bot's state and the entity that draws it.

void GameApp::spawnBots(int count) {
    // The map places ten bodies: slot 0 of each side is the player's, the rest are
    // the bots'. The arrays are swapped with the sides so an ally always stands on
    // the side it is fighting for.
    const bool sidesSwapped = m_round.sidesSwapped();
    glm::vec3 allySpawns[5];
    glm::vec3 defenderSpawns[5];
    for (int slot = 0; slot < 5; ++slot) {
        const SpawnPoint& attacking = m_mapSpawns.attackerSlots[slot];
        const SpawnPoint& defending = m_mapSpawns.defenderSlots[slot];
        allySpawns[slot] = sidesSwapped ? defending.feetPosition : attacking.feetPosition;
        defenderSpawns[slot] = sidesSwapped ? attacking.feetPosition : defending.feetPosition;
    }
    const int total = std::clamp(count, 0, m_characterLineup ? kLineupCount : kMaxMatchBots);
    // At least one bot has to be an enemy, otherwise a round ends the moment it
    // starts; any bots beyond that split into allies and enemies. The line-up
    // pass splits them evenly so both teams stand in equal rows.
    const int allies = m_characterLineup ? (total + 1) / 2
                                         : total / 2;
    m_allyCount = allies;

    const bool swapped = m_round.sidesSwapped();
    for (const CharacterRig& rig : m_botRigs) {
        for (EntityId id : {rig.head, rig.torso, rig.hips, rig.upperArmLeft, rig.upperArmRight,
                            rig.foreArmLeft, rig.foreArmRight, rig.thighLeft, rig.thighRight,
                            rig.shinLeft, rig.shinRight}) {
            if (id != kInvalidEntity) m_scene.entity(id).renderer.visible = false;
        }
    }
    for (auto& instance : m_botCharacters) m_importedCharacter.hide(m_scene, instance);
    m_botCharacters.clear();
    m_botCharacters.reserve(static_cast<std::size_t>(total));
    m_bots.clear();
    m_botSpawnFeet.clear();
    m_botRigs.clear();
    m_botWalkPhase.clear();
    m_botFall.clear();
    m_botLastFeet.clear();
    m_lineupMotions.clear();
    // One row per team, each figure holding a different state of the animation
    // set, so a single screenshot compares every pose and both silhouettes.
    static const CharacterMotion kLineupMotions[] = {
        CharacterMotion::Idle, CharacterMotion::Walk,   CharacterMotion::Run,
        CharacterMotion::Crouch, CharacterMotion::Shoot, CharacterMotion::Reload,
        CharacterMotion::Death};
    constexpr int kLineupMotionCount = static_cast<int>(sizeof(kLineupMotions) / sizeof(kLineupMotions[0]));
    for (int i = 0; i < total; ++i) {
        Bot bot;
        BotConfig combatConfig = difficultyConfig(m_difficulty);
        combatConfig.respawnTime = 3600.0f; // The next round, not the middle of this one.
        bot.configure(combatConfig);
        const bool attacker = m_characterLineup ? i < allies : (i < allies) != swapped;
        glm::vec3 spot;
        float yaw = 0.0f;
        if (m_characterLineup) {
            const bool allyRow = i < allies;
            const int index = allyRow ? i : i - allies;
            const int rowCount = allyRow ? allies : total - allies;
            // The two rows are staggered so each defender stands just off the
            // shoulder of the ally holding the same pose.
            // Spacing fitted to the clear width the map actually offers, so every
            // figure in the row stands in the open instead of inside a wall.
            const float spacing = std::min(1.7f, 2.0f * m_lineupHalfWidth /
                                                     std::max(1.0f, static_cast<float>(rowCount - 1)));
            const float rowOffset = allyRow ? 0.0f : 0.35f;
            const glm::vec3 base = m_lineupSpot;
            spot = glm::vec3(base.x + (static_cast<float>(index) - 0.5f * static_cast<float>(rowCount - 1)) * spacing +
                                 rowOffset,
                             base.y, base.z + (allyRow ? 3.0f : 0.0f));
            yaw = 90.0f;
            m_lineupMotions.push_back(kLineupMotions[index % kLineupMotionCount]);
        } else {
            const int slot = i < allies ? i : i - allies;
            if (m_round.deathmatch()) {
                // Free for all: spread the bodies over all ten slots instead of
                // lining them up shoulder to shoulder, or every bot opens the
                // match at point blank range on another.
                spot = i < 5 ? allySpawns[i] : defenderSpawns[i - 5];
            } else {
                spot = attacker ? allySpawns[std::min(slot + 1, 4)]
                                : defenderSpawns[swapped ? std::min(slot + 1, 4) : std::min(slot, 4)];
            }
            yaw = attacker ? m_spawnPoint.yawDegrees : 90.0f;
        }
        // Snap to walkable ground: a slot derived from a map's spawn point can
        // land inside cover, and a body that starts inside geometry is a defect
        // the benchmark catches before it catches anything else.
        if (m_nav.valid()) spot = m_nav.nearestWalkable(spot);
        bot.spawn(spot, yaw);
        m_botSpawnFeet.push_back(spot);
        // Allies share the player side; both teams use the same AI.
        bot.setTeam(attacker ? RoundManager::kAttackingTeam : RoundManager::kDefendingTeam);
        bot.setRepathPhase(0.07f * static_cast<float>(i));
        m_bots.push_back(bot);

        char prefix[32];
        std::snprintf(prefix, sizeof(prefix), "bot-%d", i);
        CharacterRig rig;
        CharacterModel::build(m_scene, m_characterMeshes,
                              m_uniforms[bot.team() == kPlayerTeam ? 0 : 1], m_uniforms[2], prefix, &rig);
        if (m_useImportedCharacter) {
            for (EntityId id : {rig.head, rig.torso, rig.hips, rig.upperArmLeft, rig.upperArmRight,
                                rig.foreArmLeft, rig.foreArmRight, rig.thighLeft, rig.thighRight,
                                rig.shinLeft, rig.shinRight}) {
                if (id != kInvalidEntity) m_scene.entity(id).renderer.visible = false;
            }
            m_botCharacters.emplace_back();
            const auto* rifle = heldWeaponFor("rifle");
            m_importedCharacter.spawn(m_scene, m_botCharacters.back(), !attacker,
                                      rifle && rifle->material ? rifle->bodyMesh : 0,
                                      rifle && rifle->material ? rifle->material : m_arenaHandles.weaponMaterial);
        }
        m_botRigs.push_back(rig);
        m_botWalkPhase.push_back(0.0f);
        m_botFall.push_back(0.0f);
        m_botLastFeet.push_back(spot);
    }
    // Every bot now buys a weapon from the same table the player does, and the
    // mesh in its hands follows that choice.
    assignBotWeapons();
    if (m_bombCarrier >= 0) m_bombCarrier = -2;
    if (m_round.bomb() == BombState::Carried && !m_characterLineup)
        m_bombCarrier = swapped ? (allies < total ? allies : -2) : -1;
    syncBotEntities();
    SF_INFO("Bots: %d spawned, navigation mesh %dx%d cells (%d walkable)", total, m_nav.width(),
            m_nav.depth(), m_nav.walkableCellCount());
}

void GameApp::updateBots(float stepSeconds) {
    const auto started = std::chrono::steady_clock::now();

    const glm::vec3 velocity = m_player.velocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);

    m_actors.clear();
    ActorView playerActor;
    playerActor.feet = m_player.feetPosition();
    playerActor.eye = m_player.eyePosition();
    playerActor.team = playerRole();
    playerActor.alive = m_playerAlive;
    playerActor.isPlayer = true;
    playerActor.madeNoise = m_muzzleFlash > 0.0f || speed > 6.2f;
    playerActor.noisePosition = playerActor.feet;
    m_actors.push_back(playerActor);
    for (const Bot& bot : m_bots) {
        ActorView actor;
        actor.feet = bot.feetPosition();
        actor.eye = bot.eyePosition();
        actor.team = bot.team();
        actor.alive = bot.alive();
        actor.madeNoise = false;
        actor.noisePosition = bot.feetPosition();
        m_actors.push_back(actor);
    }

    m_botShots.clear();
    const bool roundLive = m_round.phase() == RoundPhase::Live;
    for (Bot& bot : m_bots) bot.setSmokeField(&m_grenades.clouds());

    // Footsteps and reloads placed at the bot that made them: this is what lets
    // a player hear someone coming round a corner, and from which side.
    if (m_botStepTimers.size() != m_bots.size()) {
        m_botStepTimers.assign(m_bots.size(), 0.0f);
        m_botReloading.assign(m_bots.size(), false);
    }
    for (std::size_t i = 0; i < m_bots.size(); ++i) {
        Bot& bot = m_bots[i];
        if (!bot.alive()) {
            m_botStepTimers[i] = 0.0f;
            m_botReloading[i] = false;
            continue;
        }
        const glm::vec3 velocity = bot.velocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        if (speed > 0.6f) {
            m_botStepTimers[i] += stepSeconds;
            // Faster movement, quicker steps: a sprinting bot gives itself away.
            const float interval = std::clamp(1.9f / std::max(speed, 1.0f), 0.30f, 0.60f);
            if (m_botStepTimers[i] >= interval) {
                m_botStepTimers[i] = 0.0f;
                m_audio.playAt(SoundId::Footstep, bot.feetPosition(), 0.55f,
                               0.92f + 0.12f * static_cast<float>((i * 37u) % 5u) / 5.0f);
            }
        } else {
            m_botStepTimers[i] = 0.0f;
        }
        const bool reloading = bot.state() == BotState::Reload;
        if (reloading && !m_botReloading[i]) {
            m_audio.playAt(SoundId::Reload, bot.feetPosition(), 0.55f);
        }
        m_botReloading[i] = reloading;
    }
    for (size_t i = 0; i < m_bots.size(); ++i) {
        std::vector<BotShot>* shots = roundLive ? &m_botShots : nullptr;
        m_bots[i].update(stepSeconds, m_nav, m_world, m_actors, static_cast<int>(i) + 1, shots);
    }
    // What the side knows, as opposed to what each bot can see. A bot that saw an
    // enemy passes the position on, and a teammate with no line of sight of its own
    // turns to cover it instead of walking blind.
    for (SquadIntel& intel : m_squadIntel) intel.update(static_cast<float>(stepSeconds));
    for (size_t i = 0; i < m_bots.size(); ++i) {
        if (!m_bots[i].alive() || !m_bots[i].canSeeTarget()) continue;
        const int team = std::clamp(m_bots[i].team(), 0, 1);
        m_squadIntel[team].report(m_bots[i].lastKnownTargetPosition(), static_cast<int>(i));
    }
    for (size_t i = 0; i < m_bots.size(); ++i) {
        if (!m_bots[i].alive() || m_bots[i].canSeeTarget()) continue;
        const int team = std::clamp(m_bots[i].team(), 0, 1);
        EnemyContact contact;
        if (!m_squadIntel[team].freshest(m_bots[i].feetPosition(), 1.5f,
                                         m_bots[i].config().calloutRange, static_cast<int>(i),
                                         &contact)) {
            continue;
        }
        m_bots[i].noteTeammateContact(contact.position, contact.age);
    }
    // A bot that cannot win the next second takes the fight away: smoke between
    // itself and the enemy, thrown from its own hand along its own line.
    for (Bot& bot : m_bots) {
        if (!bot.alive() || !bot.wantsSmoke()) continue;
        const glm::vec3 origin = bot.eyePosition();
        glm::vec3 toEnemy = bot.lastKnownTargetPosition() - origin;
        const float smokeRange = glm::length(toEnemy);
        if (smokeRange < 0.5f) continue;
        toEnemy = toEnemy / smokeRange;
        const glm::vec3 direction = glm::normalize(toEnemy + glm::vec3(0.0f, 0.18f, 0.0f));
        // A cloud that lands on the site the round is being fought over fogs the
        // side's own entry as well as the enemy's, so it is not thrown there.
        // Judged on where it lands, not where it was aimed.
        const glm::vec3 smokeLanding = origin + direction * (smokeRange * kLobLandingFraction);
        if (glm::length(smokeLanding - bombTargetPosition()) < kSmokeSiteKeepOut) continue;
        if (m_grenades.throwGrenade(GrenadeKind::Smoke, origin + direction * 0.45f, direction,
                                    bot.team(), false)) {
            bot.noteSmokeThrown();
            SF_INFO("Bot smoke thrown at %.1f,%.1f,%.1f", origin.x, origin.y, origin.z);
        }
    }

    // A flash worth throwing: an enemy this bot knows about but cannot see, on the
    // way to where it is going, with nobody of its own side inside the burst. The
    // judgement lives in the bot; the ally check needs the whole side, so it
    // happens here.
    for (size_t i = 0; i < m_bots.size(); ++i) {
        Bot& bot = m_bots[i];
        if (!bot.alive()) continue;
        const glm::vec3 target = bot.lastKnownTargetPosition();
        // A flash is 16 m of blindness for anyone in sight of it, so the question
        // is not just the enemy: it is who else is inside that sphere, measured
        // where the grenade will actually pop rather than where the enemy stands.
        // A flat lob lands well short of what it was thrown at, and judging the
        // throw by the target's position blinds the thrower's own side instead.
        const glm::vec3 origin0 = bot.eyePosition();
        glm::vec3 aim = target - origin0;
        const float aimRange = glm::length(aim);
        if (aimRange < 0.5f) continue;
        aim = aim / aimRange;
        const glm::vec3 burstEstimate = origin0 + aim * (aimRange * kLobLandingFraction);
        bool allyInBurst = false;
        bool enemyInBurst = false;
        for (size_t j = 0; j < m_bots.size(); ++j) {
            if (j == i || !m_bots[j].alive()) continue;
            const float distance =
                glm::length(m_bots[j].feetPosition() - burstEstimate);
            if (distance > m_grenades.spec().flashRadius) continue;
            if (m_bots[j].team() == bot.team()) allyInBurst = true;
            else enemyInBurst = true;
        }
        // Throwing a flash that catches only your own side is worse than not
        // throwing it, so it needs an enemy in the sphere and no ally.
        if (!enemyInBurst) continue;
        if (!bot.wantsFlash(allyInBurst)) continue;
        const glm::vec3 origin = bot.eyePosition();
        glm::vec3 toTarget = target - origin;
        const float range = glm::length(toTarget);
        if (range < 0.5f) continue;
        toTarget = toTarget / range;
        const glm::vec3 direction = glm::normalize(toTarget + glm::vec3(0.0f, 0.10f, 0.0f));
        if (m_grenades.throwGrenade(GrenadeKind::Flash, origin + direction * 0.45f, direction,
                                    bot.team(), false)) {
            bot.noteFlashThrown(target);
            SF_INFO("BOT_FLASH team=%d range=%.1f at %.1f,%.1f,%.1f", bot.team(),
                    static_cast<double>(range), origin.x, origin.y, origin.z);
        }
    }

    const auto finished = std::chrono::steady_clock::now();
    m_botUpdateMs = std::chrono::duration<double, std::milli>(finished - started).count();
    m_botUpdateMsPerBot = m_bots.empty() ? 0.0 : m_botUpdateMs / static_cast<double>(m_bots.size());
    m_botUpdateMsMax = std::max(m_botUpdateMsMax, m_botUpdateMs);

    resolveBotShots(stepSeconds);
    syncBotEntities(stepSeconds);
    syncRemotePlayerEntities();
}

glm::vec3 GameApp::bombTargetPosition() const {
    return m_bombPlan.site == 1 ? m_bombSites.siteB : m_bombSites.siteA;
}

void GameApp::updateBombPlan(float stepSeconds) {
    m_bombPlanTimer -= stepSeconds;
    if (m_bombPlanTimer > 0.0f) return;
    // Twice a second would chase noise; every few seconds is enough for a carrier
    // to change its mind once and commit.
    m_bombPlanTimer = 3.0f;

    glm::vec3 carrierFeet = m_player.feetPosition();
    if (m_bombCarrier >= 0 && static_cast<size_t>(m_bombCarrier) < m_bots.size()) {
        carrierFeet = m_bots[static_cast<size_t>(m_bombCarrier)].feetPosition();
    } else if (m_round.bomb() == BombState::Dropped) {
        carrierFeet = m_bombPosition;
    }

    const auto report = [&](const glm::vec3& site) {
        SiteReport report;
        report.position = site;
        std::vector<glm::vec3> path;
        if (m_nav.valid() && m_nav.findPath(m_nav.nearestWalkable(carrierFeet),
                                            m_nav.nearestWalkable(site), &path)) {
            report.pathDistance = walkedDistance(path, carrierFeet, site);
        } else {
            report.pathDistance = glm::length(site - carrierFeet);
        }
        for (const Bot& bot : m_bots) {
            if (!bot.alive() || bot.team() != RoundManager::kAttackingTeam) continue;
            if (glm::length(bot.feetPosition() - site) <= kSiteInfluenceRadius) {
                ++report.livingTeammatesNear;
            }
            // What the attacking side actually knows: where one of its own last
            // saw a defender. A defender nobody has seen does not count.
            if (!bot.hasTarget()) continue;
            const glm::vec3 seen = bot.lastKnownTargetPosition();
            if (glm::length(seen - site) <= kSiteInfluenceRadius) ++report.knownEnemiesNear;
            if (glm::length(seen - site) <= kSiteHoldRadius) report.compromised = true;
        }
        if (m_playerAlive) {
            if (playerRole() == RoundManager::kAttackingTeam &&
                glm::length(m_player.feetPosition() - site) <= kSiteInfluenceRadius) {
                ++report.livingTeammatesNear;
            }
        }
        return report;
    };

    const BombPlan fresh = planBombSite(report(m_bombSites.siteA), report(m_bombSites.siteB));
    if (m_forcedBombSite >= 0) {
        m_bombPlan = fresh;
        m_bombPlan.site = m_forcedBombSite;
        m_bombPlanValid = true;
        return;
    }
    const bool changed = !m_bombPlanValid || fresh.site != m_bombPlan.site;
    if (!m_bombPlanValid || shouldSwitchBombSite(m_bombPlan, fresh)) {
        m_bombPlan = fresh;
        m_bombPlanValid = true;
    } else {
        // Keep the current site but take the fresher scores, so the next
        // comparison is against what is true now.
        const int site = m_bombPlan.site;
        m_bombPlan = fresh;
        m_bombPlan.site = site;
    }
    if (changed) {
        SF_INFO("Bomb plan: site %s (A %.2f, B %.2f) - %s", m_bombPlan.site == 0 ? "A" : "B",
                m_bombPlan.scoreA.total, m_bombPlan.scoreB.total, m_bombPlan.reason);
    }
}

uint32_t GameApp::botWeaponMesh(const std::string& weaponId) {
    const auto found = m_botWeaponMeshes.find(weaponId);
    if (found != m_botWeaponMeshes.end()) return found->second;
    GpuResources& resources = m_renderer.resources();
    const uint32_t mesh = resources.addMesh(buildWeaponMesh(weaponId));
    m_botWeaponMeshes[weaponId] = mesh;
    return mesh;
}

float GameApp::botWeaponReach(const std::string& weaponId) {
    const auto found = m_botWeaponReach.find(weaponId);
    if (found != m_botWeaponReach.end()) return found->second;
    WeaponGeometry geometry;
    buildWeaponMesh(weaponId, &geometry);
    const float reach = std::max(-geometry.muzzleZ, 0.15f);
    m_botWeaponReach[weaponId] = reach;
    return reach;
}

void GameApp::assignBotWeapons() {
    if (m_botMoney.size() != m_bots.size()) {
        m_botMoney.assign(m_bots.size(), m_economy.rules().startingMoney);
    }
    const int startingMoney = m_economy.rules().startingMoney;
    for (std::size_t i = 0; i < m_bots.size(); ++i) {
        int& wallet = m_botMoney[i];
        if (wallet < 0) wallet = startingMoney;
        const std::string weaponId = selectBotWeapon(m_weaponDatabase, m_difficulty, wallet,
                                                     static_cast<unsigned>(i) * 2654435761u);
        const WeaponDefinition* weapon = m_weaponDatabase.find(weaponId);
        if (!weapon) continue;
        // A bot pays for its gun out of its own wallet, the same way the player
        // does at the buy menu.
        wallet = m_economy.clampMoney(wallet - weapon->price);
        m_bots[i].setWeapon(*weapon);
        if (i < m_botCharacters.size() && m_botCharacters[i].weapon != kInvalidEntity) {
            m_botCharacters[i].weaponReach = botWeaponReach(weapon->id);
            Entity& entity = m_scene.entity(m_botCharacters[i].weapon);
            entity.renderer.mesh = botWeaponMesh(weapon->id);
            entity.renderer.material = m_arenaHandles.weaponMaterial;
            entity.renderer.visible = true;
        }
        SF_INFO("Bot %zu buys %s ($%d left, level %s)", i, weapon->id.c_str(), wallet,
                difficultyName(m_difficulty));
    }
}

void GameApp::resolveBotShots(float stepSeconds) {
    (void)stepSeconds;
    for (const BotShot& shot : m_botShots) {
        ++m_botShotsFired;

        // A bot's shot goes through the same resolver the player's does: same
        // raycast, same head and body hitboxes, same friendly-fire rule. Only the
        // numbers differ, because a bot's aim error already stands in for spread.
        std::vector<HitTarget> bodies;
        bodies.reserve(m_bots.size() + 1);
        if (m_playerAlive) {
            bodies.push_back(HitTarget::humanoid(kPlayerHitHandle, playerRole(), true,
                                                 m_player.feetPosition(),
                                                 m_player.capsule().radius,
                                                 m_player.capsule().height));
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            if (!m_bots[i].alive()) continue;
            // The muzzle sits inside the shooter's own capsule, so the shooter
            // must not be a body its own shot can reach.
            if (static_cast<int>(i) == shot.shooter) continue;
            bodies.push_back(HitTarget::humanoid(static_cast<int>(i), m_bots[i].team(), true,
                                                 m_bots[i].feetPosition(),
                                                 m_bots[i].config().bodyRadius,
                                                 m_bots[i].config().bodyHeight));
        }

        ShotRequest request;
        request.fired = true;
        request.pellets = shot.pellets;
        request.spreadDegrees = shot.spreadDegrees;
        request.damage = shot.damage;
        request.headshotMultiplier = shot.headshotMultiplier;
        request.range = shot.range;
        request.falloffStart = shot.falloffStart;
        request.falloffEnd = shot.falloffEnd;
        request.falloffMin = shot.falloffMin;

        const ShotOutcome outcome = m_combat.resolveShot(request, shot.origin, shot.direction,
                                                         m_world, nullptr, bodies, shot.team, false);

        for (const TargetHit& hit : outcome.targetHits) {
            if (hit.handle == kPlayerHitHandle) {
                ++m_botShotsOnPlayer;
                m_botDamageToPlayer += hit.damage;
                const bool wasAlive = m_playerAlive;
                damagePlayer(hit.damage, shot.origin);
                if (wasAlive && !m_playerAlive && m_round.deathmatch()) {
                    m_round.registerKill(shot.shooter + 1);
                }
                continue;
            }
            if (hit.handle < 0 || static_cast<size_t>(hit.handle) >= m_bots.size()) continue;
            Bot& bot = m_bots[static_cast<size_t>(hit.handle)];
            if (!bot.alive()) continue;
            const bool killed = bot.applyDamage(hit.damage);
            if (killed) {
                if (m_round.deathmatch()) m_round.registerKill(shot.shooter + 1);
                SF_INFO("Bot %d down (%s), dropped %s", hit.handle,
                        bot.team() != playerRole() ? "enemy" : "ally", bot.weaponId().c_str());
                // What it was carrying is what it leaves on the floor.
                if (!bot.weaponId().empty()) {
                    dropWeapon(bot.weaponId(), bot.feetPosition(), bot.magazineAmmo());
                }
            }
        }

        // The shot comes from the bot's muzzle, so it is quieter and panned to
        // the side it was fired from.
        m_audio.playAt(weaponShotSound(shot.weaponId), shot.origin,
                       std::clamp(0.85f - glm::length(shot.origin - m_player.eyePosition()) * 0.008f,
                                  0.08f, 0.85f),
                       0.92f + 0.1f * static_cast<float>(m_randomState % 5) / 5.0f);

        if (m_showDebugOverlay) {
            m_lines.addLine(shot.origin, outcome.impactPoint, glm::vec4(1.0f, 0.72f, 0.36f, 0.5f));
        }
    }
}

void GameApp::damagePlayer(float amount, const glm::vec3& fromPosition) {
    (void)fromPosition;
    if (!m_playerAlive) return;
    if (m_playerArmour > 0.0f) {
        const float absorbed = std::min(m_playerArmour, amount * 0.5f);
        m_playerArmour -= absorbed;
        amount -= absorbed;
    }
    m_playerHealth -= amount;
    if (m_playerHealth > 0.0f) return;
    m_playerHealth = 0.0f;
    m_playerAlive = false;
    if (m_bombCarrier == -1) dropBombAt(m_player.feetPosition());
    SF_INFO("Player killed");
}

void GameApp::syncBotEntities(float stepSeconds) {
    const auto profPoseStart = std::chrono::steady_clock::now();
    struct PoseGuard {
        double* target;
        std::chrono::steady_clock::time_point start;
        ~PoseGuard() {
            *target += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        }
    } profPose{&m_profPoseMs, profPoseStart};
    for (size_t i = 0; i < m_bots.size() && i < m_botRigs.size(); ++i) {
        const Bot& bot = m_bots[i];
        const bool imported = m_useImportedCharacter && i < m_botCharacters.size();
        CharacterInstance* instance = imported ? &m_botCharacters[i] : nullptr;
        if (!bot.alive()) {
            // Fall over where they died, then stay down until the round resets.
            m_botFall[i] = std::min(1.0f, m_botFall[i] + 0.06f);
        } else {
            m_botFall[i] = 0.0f;
            const glm::vec3 delta = bot.feetPosition() - m_botLastFeet[i];
            m_botWalkPhase[i] += std::sqrt(delta.x * delta.x + delta.z * delta.z) * 4.2f;
            m_botLastFeet[i] = bot.feetPosition();
        }
        if (!instance) {
            CharacterModel::pose(m_scene, m_botRigs[i], bot.feetPosition(), bot.yawDegrees(),
                                 m_botWalkPhase[i], m_botFall[i]);
            continue;
        }
        if (m_characterLineup && i < m_lineupMotions.size()) {
            m_importedCharacter.pose(m_scene, *instance, bot.feetPosition(), bot.yawDegrees(),
                                     m_lineupMotions[i], m_lineupTime);
            continue;
        }
        // The pose follows what the bot actually did this step: its speed, its
        // reload state, the shots it fired, and whether it is still alive.
        const glm::vec3 velocity = bot.velocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        CharacterMotion motion = CharacterMotion::Idle;
        if (!bot.alive()) {
            motion = CharacterMotion::Death;
        } else if (bot.shotsFired() > static_cast<int>(instance->shots)) {
            instance->shots = static_cast<unsigned>(bot.shotsFired());
            instance->time = 0.0f;
            motion = CharacterMotion::Shoot;
        } else if (instance->motion == CharacterMotion::Shoot && instance->time < 0.13f) {
            motion = CharacterMotion::Shoot;
        } else if (bot.state() == BotState::Reload) {
            motion = CharacterMotion::Reload;
        } else if (speed > 2.8f) {
            motion = CharacterMotion::Run;
        } else if (speed > 0.25f) {
            motion = CharacterMotion::Walk;
        }
        if (motion != instance->motion) {
            instance->motion = motion;
            instance->time = 0.0f;
        } else {
            instance->time += stepSeconds;
        }
        // A body that has finished falling is not going to move again until the
        // round resets, so its skeleton stops being recomputed: the corpse keeps
        // the pose and the transform it fell into.
        if (motion == CharacterMotion::Death && m_botFall[i] >= 1.0f) continue;
        m_importedCharacter.pose(m_scene, *instance, bot.feetPosition(), bot.yawDegrees(),
                                 motion, instance->time);
    }
}


} // namespace sf
