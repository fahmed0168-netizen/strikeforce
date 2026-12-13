#pragma once

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Game/Weapons.h"
#include "Physics/Collision.h"
#include "Renderer/LineRenderer.h"
#include "Scene/Scene.h"

namespace sf {

/// A practice target: a body box with a smaller head box on top. Targets take
/// damage, die, and respawn a few seconds later so the player can keep testing.
struct TestTarget {
    glm::vec3 feetPosition{0.0f};
    float yawDegrees = 0.0f;
    float health = 100.0f;
    float maxHealth = 100.0f;
    bool alive = true;
    float respawnTimer = 0.0f;
    float hitFlash = 0.0f;
    EntityId bodyEntity = kInvalidEntity;
    EntityId headEntity = kInvalidEntity;

    Aabb bodyBox() const;
    Aabb headBox() const;
};

/// A team value no shot treats as friendly. Practice targets are neutral, so
/// every shot can damage them whoever fires.
constexpr int kNeutralTeam = -1;

/// One body a shot can hit, described the same way whatever it belongs to: a
/// practice target, a bot, the player, or a networked player later on. Every
/// body goes through the same raycast, spread, falloff and head/body rules, so
/// a bot cannot take different damage from a target standing next to it.
struct HitTarget {
    int handle = -1;
    int team = kNeutralTeam;
    bool alive = true;
    glm::vec3 feetPosition{0.0f};
    /// Body capsule. It stops at the shoulders so a head hit can never also read
    /// as a body hit.
    CapsuleShape body;
    glm::vec3 headCentre{0.0f};
    float headRadius = 0.15f;

    /// Builds a humanoid from a feet position and a total height. The head sphere
    /// sits at the top of the body, which is where an eye line and a headshot
    /// have to agree.
    static HitTarget humanoid(int handle, int team, bool alive, const glm::vec3& feet, float radius,
                              float totalHeight, float headRadius = 0.15f);
};

/// One body struck by one pellet, with the damage the shared rules produced.
struct TargetHit {
    int handle = -1;
    bool headshot = false;
    float damage = 0.0f;
    float distance = 0.0f;
    glm::vec3 point{0.0f};
};

/// What one trigger pull produced.
struct ShotOutcome {
    bool fired = false;
    bool hitTarget = false;
    bool headshot = false;
    bool killed = false;
    float damage = 0.0f;
    glm::vec3 impactPoint{0.0f};
    int targetIndex = -1;
    /// Every external body (bot, player, networked player) this trigger pull hit,
    /// one entry per pellet. The caller applies these to its own entities; the
    /// damage was already worked out here.
    std::vector<TargetHit> targetHits;
    /// A teammate's body stopped at least one pellet, which does no damage.
    bool friendlyBlocked = false;
};

/// Central combat system: resolves hitscan shots against the world and the
/// targets, applies damage, and owns the tracers, impacts and kill feed.
class CombatSystem {
public:
    void buildTargets(Scene& scene, uint32_t boxMesh, uint32_t targetMaterial,
                      const std::vector<glm::vec3>& positions);
    void update(float deltaSeconds, Scene& scene);

    /// Resolves one trigger pull. Called once per shot, pellets are handled here.
    /// targets holds every body outside the practice range (bots, players); the
    /// practice targets are added by this call. A body on the shooter's team
    /// blocks the pellet and takes no damage. lines may be null (the unit tests
    /// run without an OpenGL context).
    ShotOutcome resolveShot(const ShotRequest& shot, const glm::vec3& origin,
                            const glm::vec3& direction, const CollisionWorld& world,
                            LineRenderer* lines, const std::vector<HitTarget>& targets = {},
                            int shooterTeam = kNeutralTeam, bool includePracticeTargets = true);

    const std::vector<TestTarget>& targets() const { return m_targets; }
    int kills() const { return m_kills; }
    int shotsFired() const { return m_shotsFired; }
    int hits() const { return m_hits; }
    int headshots() const { return m_headshots; }
    float totalDamage() const { return m_totalDamage; }
    const std::vector<std::string>& killFeed() const { return m_killFeed; }

    /// Records a hit that came from outside the practice targets (a bot), so
    /// the hit marker, the damage total and the kill feed stay in one place.
    void registerExternalHit(float damage, bool killed, const std::string& label,
                             bool headshot = false);
    float hitMarkerTimer() const { return m_hitMarker; }
    bool lastHitWasHeadshot() const { return m_lastHitHeadshot; }
    int aliveTargetCount() const;

    /// Muzzle position in world space for the tracer origin.
    static glm::vec3 muzzleOffsetFromEye();

private:
    static float randomSigned(unsigned int* state);
    std::vector<TestTarget> m_targets;
    std::vector<std::string> m_killFeed;
    unsigned int m_randomState = 0x9E3779B9u;
    int m_kills = 0;
    int m_shotsFired = 0;
    int m_hits = 0;
    int m_headshots = 0;
    float m_totalDamage = 0.0f;
    float m_hitMarker = 0.0f;
    bool m_lastHitHeadshot = false;
};

} // namespace sf
