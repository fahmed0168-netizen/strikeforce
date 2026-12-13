#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "AI/NavMesh.h"
#include "Game/SmokeField.h"
#include "Game/Weapons.h"
#include "Physics/Collision.h"

namespace sf {

enum class BotState { Idle, Patrol, Engage, Search, Reload, Retreat, Dead };

const char* botStateName(BotState state);

/// One body in the level, as the game reports it to the bots. Every actor is
/// described the same way whether it is the player or another bot, which is what
/// keeps friendly fire and team perception in one piece of code.
struct ActorView {
    glm::vec3 feet{0.0f};
    glm::vec3 eye{0.0f};
    int team = 0;
    bool alive = true;
    bool isPlayer = false;
    /// This actor made a noise a bot could hear this step (a shot, a sprint).
    bool madeNoise = false;
    glm::vec3 noisePosition{0.0f};
};

/// One shot a bot wants to take, carrying its weapon's own numbers. The caller
/// turns it into the same ShotRequest the player's trigger produces, so bots and
/// the player go through one hitscan resolver and one set of weapon rules.
struct BotShot {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
    float damage = 14.0f;
    float range = 90.0f;
    float headshotMultiplier = 1.0f;
    int pellets = 1;
    float spreadDegrees = 0.0f;
    float falloffStart = 90.0f;
    float falloffEnd = 90.0f;
    float falloffMin = 1.0f;
    /// The weapon this shot came from, so the caller can play the right sound and
    /// drop the right gun.
    std::string weaponId;
    /// The shooter's team. The game resolves the shot and decides who it hurts,
    /// so a bot can never damage its own side.
    int team = 0;
    /// The shooter's own body index, so a shot cannot land on the body it left.
    /// The muzzle sits inside the shooter's own capsule.
    int shooter = -1;
};

struct BotConfig {
    float maxHealth = 100.0f;
    float moveSpeed = 4.2f;
    float eyeHeight = 1.62f;
    float bodyRadius = 0.35f;
    float bodyHeight = 1.80f;
    float viewDistance = 70.0f;
    float fieldOfViewDegrees = 130.0f;
    float reactionTime = 0.45f;
    /// How wide a bot's aim wanders. This is the difficulty lever; damage, rate
    /// of fire, magazine and reload come from the weapon it carries.
    float accuracyDegrees = 2.6f;
    float respawnTime = 4.0f;
    float hearingRadius = 28.0f;
    float loseSightTime = 1.4f;
    float repathInterval = 0.45f;
    /// Distance the bot tries to keep from the player while shooting.
    float preferredRange = 14.0f;
    float turnRateDegrees = 260.0f;
    /// How far a teammate's callout carries. Zero means this bot does not act on
    /// what its side knows, only on what it can see: a recruit fights alone.
    float calloutRange = 30.0f;
    /// Whether this bot weighs a grenade before throwing one at all.
    bool grenadeJudgement = true;
    /// Below this share of health a bot breaks contact instead of trading shots.
    float retreatHealthFraction = 0.30f;
    float retreatSeconds = 2.5f;
    /// How long before a bot that has broken contact once will do it again.
    float retreatCooldownSeconds = 6.0f;
};

/// One enemy. Pure logic: no OpenGL, no scene, so the whole thing runs in the
/// unit tests at full speed.
class Bot {
public:
    void configure(const BotConfig& config) { m_config = config; }
    const BotConfig& config() const { return m_config; }

    void spawn(const glm::vec3& feet, float yawDegrees);

    /// The weapon this bot carries. Everything about how it shoots - damage,
    /// rate of fire, magazine, reload, range, falloff, pellets, spread - is read
    /// from this one definition, so the gun it holds, the bullets it fires, the
    /// sound it makes and the gun it drops cannot disagree.
    void setWeapon(const WeaponDefinition& weapon);
    const WeaponDefinition& weapon() const { return m_weapon; }
    const std::string& weaponId() const { return m_weapon.id; }
    int reserveAmmo() const { return m_reserve; }

    void setTeam(int team) { m_team = team; }

    /// Some objectives outrank the fight: a carrier walking to a bomb site, an
    /// attacker going to a dropped bomb, a defender going to a planted one. While
    /// this is set the bot keeps walking to its objective even with a target in
    /// view, and still fires on the way.
    void setObjectiveIsUrgent(bool urgent) { m_urgentObjective = urgent; }
    bool objectiveIsUrgent() const { return m_urgentObjective; }
    int team() const { return m_team; }

    /// Offsets this bot's repath timer so a group of bots does not run the path
    /// search on the same simulation step.
    void setRepathPhase(float seconds) { m_repathTimer = seconds; }

    /// Makes this bot's own random choices reproducible. Zero is not a seed: it
    /// leaves the default in place.
    void setRandomSeed(unsigned int seed) {
        if (seed != 0u) m_randomState = seed;
    }

    /// A teammate saw an enemy here. The bot turns to cover that spot and holds
    /// the angle, without being told to walk anywhere: what it does with its feet
    /// is still its own decision.
    void noteTeammateContact(const glm::vec3& position, float age);
    bool hasTeammateContact() const { return m_teammateContactTimer > 0.0f; }

    /// Sends the bot to a point it has been told about, without it having to see
    /// anything there. Used for the bomb: defenders know where it is.
    void investigate(const glm::vec3& position);
    void clearObjective() { m_hasObjective = false; }
    bool hasObjective() const { return m_hasObjective; }
    const glm::vec3& objective() const { return m_objective; }
    void goToObjective(const glm::vec3& position);

    /// actors holds every body in the level, the bot itself included, and
    /// selfIndex is this bot's own entry so it does not aim at itself.
    void update(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                const std::vector<ActorView>& actors, int selfIndex,
                std::vector<BotShot>* shots);

    /// The smoke that is in the air this step. The bot cannot see through it,
    /// so a cloud dropped between it and the player breaks its line of sight
    /// the same way a wall does.
    void setSmokeField(const std::vector<SmokeCloud>* clouds) { m_smokeField = clouds; }

    /// A flash went off in this bot's face: it is blind for this many seconds.
    void applyFlash(float seconds) { m_blindTimer = std::max(m_blindTimer, seconds); }
    float blindTimer() const { return m_blindTimer; }
    bool blinded() const { return m_blindTimer > 0.0f; }

    /// Returns true when the damage killed the bot.
    bool applyDamage(float amount);

    CapsuleShape capsule() const;
    glm::vec3 eyePosition() const;
    glm::vec3 feetPosition() const { return m_feet; }
    glm::vec3 velocity() const { return m_velocity; }
    glm::vec3 forward() const;
    float yawDegrees() const { return m_yawDegrees; }
    float pitchDegrees() const { return m_pitchDegrees; }
    float health() const { return m_health; }
    bool alive() const { return m_state != BotState::Dead; }
    BotState state() const { return m_state; }
    bool canSeeTarget() const { return m_canSeeTarget; }
    bool retreating() const { return m_state == BotState::Retreat; }

    /// A smoke worth throwing right now: a sighted enemy at fighting range while
    /// this bot is breaking contact or reloading. Any other time it is a grenade
    /// thrown for the sake of throwing one.
    bool wantsSmoke() const;
    int smokesLeft() const { return m_smokesLeft; }
    void noteSmokeThrown() { m_smokesLeft = std::max(0, m_smokesLeft - 1); }

    /// A flash worth throwing right now. It needs an enemy this bot knows about
    /// but cannot see, close enough for a burst to matter, standing on the way to
    /// where the bot is going, and nobody of its own side inside the burst. A bot
    /// that can see the enemy should be shooting it, and a bot that knows of
    /// nobody has nothing to throw at.
    bool wantsFlash(bool allyInBurst) const;
    int flashesLeft() const { return m_flashesLeft; }
    /// Throws one and turns its eyes away from where it will pop: a flash that
    /// blinds the thrower is a grenade thrown at yourself.
    void noteFlashThrown(const glm::vec3& aimPoint);
    bool avertingFlash() const { return m_avertTimer > 0.0f; }
    bool hasTarget() const { return m_targetIndex >= 0; }
    /// True while the bot is moving off the spot it was just shooting from.
    bool repositioning() const { return m_repositionTimer > 0.0f; }
    /// True while the bot is moving into a spot it can shoot from and be less seen.
    bool takingCover() const { return m_coverTimer > 0.0f; }
    bool targetIsPlayer() const { return m_targetIsPlayer; }
    float distanceToTarget() const { return m_distanceToTarget; }
    bool holdingFireForAlly() const { return m_holdingFireForAlly; }
    int magazineAmmo() const { return m_magazine; }
    int shotsFired() const { return m_shotsFired; }
    /// Shots taken while giving ground. They are the ones most likely to miss,
    /// because the target is free to move while the shooter is walking away.
    int shotsWhileRetreating() const { return m_retreatShots; }
    int hitsLanded() const { return m_hitsLanded; }
    void noteHitLanded() { ++m_hitsLanded; }
    float respawnTimer() const { return m_respawnTimer; }
    std::size_t pathPointCount() const { return m_path.size(); }
    bool hasDestination() const { return m_hasDestination; }
    const glm::vec3& destination() const { return m_destination; }
    const glm::vec3& lastKnownTargetPosition() const { return m_lastKnownTargetPosition; }

private:
    void updatePerception(const NavMesh& nav, const CollisionWorld& world,
                          const std::vector<ActorView>& actors, int selfIndex);
    void updateState(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                     const std::vector<ActorView>& actors);
    void updateMovement(float deltaSeconds, const CollisionWorld& world);
    void updateWeapon(float deltaSeconds, const std::vector<ActorView>& actors,
                      std::vector<BotShot>* shots);
    /// True when a teammate is in the line of fire, closer than the target.
    bool allyInTheWay(const std::vector<ActorView>& actors) const;
    void setDestination(const NavMesh& nav, const glm::vec3& destination, bool forceRepath);
    bool withinFov(const glm::vec3& target) const;
    float nextRandom();

    /// This bot's own body index, taken from the actor index the game passes in
    /// minus the player's slot. A shot carries it so it cannot land on itself.
    int m_shotIndex = -1;
    bool m_urgentObjective = false;
    glm::vec3 m_objective{0};
    bool m_hasObjective = false;
    BotConfig m_config;
    BotState m_state = BotState::Idle;
    glm::vec3 m_spawnFeet{0.0f};
    glm::vec3 m_feet{0.0f};
    glm::vec3 m_velocity{0.0f};
    float m_yawDegrees = 0.0f;
    float m_pitchDegrees = 0.0f;
    float m_health = 100.0f;
    bool m_grounded = false;
    float m_blindTimer = 0.0f;
    const std::vector<SmokeCloud>* m_smokeField = nullptr;

    int m_team = 1;
    bool m_canSeeTarget = false;
    float m_distanceToTarget = 0.0f;
    float m_timeSinceSeen = 999.0f;
    bool m_hasTarget = false;
    int m_targetIndex = -1;
    bool m_targetIsPlayer = false;
    bool m_holdingFireForAlly = false;
    glm::vec3 m_lastKnownTargetPosition{0.0f};

    std::vector<glm::vec3> m_path;
    std::size_t m_pathIndex = 0;
    glm::vec3 m_destination{0.0f};
    bool m_hasDestination = false;
    float m_repathTimer = 0.0f;
    float m_idleTimer = 0.0f;

    float m_reactionTimer = 0.0f;
    /// How long a teammate's callout stays worth aiming at.
    float m_teammateContactTimer = 0.0f;
    int m_smokesLeft = 1;
    int m_flashesLeft = 1;
    /// Seconds since this bot last fired, so losing a target right after a trade
    /// can be told apart from losing one it never shot at.
    float m_firedTimer = 0.0f;
    int m_shotsSeen = 0;
    /// Stepping off the line it was seen on after an engagement.
    float m_repositionTimer = 0.0f;
    float m_repositionCooldown = 0.0f;
    glm::vec3 m_repositionPoint{0.0f};
    /// How far it steps off that line, and how long it walks for.
    float m_repositionDistance = 2.5f;
    float m_repositionSeconds = 1.2f;
    /// Seconds since this bot was last shot at, which is the honest signal that
    /// something knows where it is.
    float m_underFireTimer = 0.0f;
    /// Moving to a spot where the body is behind something and the head is not.
    float m_coverTimer = 0.0f;
    float m_coverCooldown = 0.0f;
    glm::vec3 m_coverPoint{0.0f};
    /// Seconds left looking away from this bot's own flash, and where it will pop.
    float m_avertTimer = 0.0f;
    glm::vec3 m_avertPoint{0.0f};
    float m_retreatTimer = 0.0f;
    float m_retreatCooldown = 0.0f;
    float m_fireCooldown = 0.0f;
    int m_magazine = 30;
    float m_reloadTimer = 0.0f;
    WeaponDefinition m_weapon = fallbackBotWeapon();
    int m_reserve = 90;
    float m_respawnTimer = 0.0f;
    int m_shotsFired = 0;
    int m_retreatShots = 0;
    int m_hitsLanded = 0;
    unsigned int m_randomState = 0x1234567u;
};

} // namespace sf
