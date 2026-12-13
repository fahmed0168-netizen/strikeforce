#pragma once

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>

namespace sf {

/// Axis aligned solid box. Every piece of Milestone 2 level geometry is built
/// from these, which keeps the collision query exact instead of approximate.
struct Aabb {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};

    glm::vec3 center() const { return (min + max) * 0.5f; }
    glm::vec3 size() const { return max - min; }
};

/// Oriented solid box: centre, half extents and three orthonormal axes. Every
/// axis-aligned box is one of these with the identity basis, so the whole world
/// is stored one way and rotated geometry needs no special case.
struct Obb {
    glm::vec3 center{0.0f};
    glm::vec3 halfExtents{0.0f};
    glm::mat3 axes{1.0f};

    static Obb fromAabb(const Aabb& box) {
        Obb result;
        result.center = box.center();
        result.halfExtents = box.size() * 0.5f;
        return result;
    }
    /// Axis-aligned bounds that enclose the box, for broadphase cells.
    Aabb bounds() const;
    bool axisAligned() const;
};

/// Vertical capsule used for the player: feet position plus radius and height.
struct CapsuleShape {
    float radius = 0.35f;
    float height = 1.80f;

    float segmentMinY(float feetY) const { return feetY + radius; }
    float segmentMaxY(float feetY) const { return feetY + height - radius; }
};

/// Closest distance between a ray and a vertical capsule, plus where along the
/// ray that happens. Bots, the player and the combat system share this one test,
/// so a hit means the same thing whichever direction a shot travels.
float rayToCapsuleDistance(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                           const glm::vec3& feet, const CapsuleShape& shape, float* outRayT);

/// Ray against a sphere. outDistance is the distance along direction to the
/// nearest intersection, in metres.
bool raySphere(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
               const glm::vec3& centre, float radius, float* outDistance);

/// Ray against an axis aligned box. outDistance is the distance along direction
/// to the entry point, in metres.
bool rayBox(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
            const Aabb& box, float* outDistance);

/// Result of a ray query.
struct RayHit {
    bool hit = false;
    float distance = 0.0f;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
};

/// Result of one capsule move.
struct MoveResult {
    glm::vec3 position{0.0f};
    bool grounded = false;
    bool hitWall = false;
    bool hitCeiling = false;
    glm::vec3 groundNormal{0.0f, 1.0f, 0.0f};
    int contacts = 0;
};

/// Static collision world: a flat list of solid boxes queried by a vertical
/// capsule. A move is run in substeps so a fast move can never tunnel.
class CollisionWorld {
public:
    void clear();
    void addBox(const Aabb& box);
    void addObb(const Obb& box);
    size_t boxCount() const { return m_boxes.size(); }
    const std::vector<Obb>& boxes() const { return m_boxes; }

    bool overlaps(const glm::vec3& feet, const CapsuleShape& shape) const;

    /// Pushes the capsule out of every box it overlaps, writing the corrected
    /// feet position back through the pointer. Returns the total correction.
    glm::vec3 resolve(glm::vec3* feet, const CapsuleShape& shape, MoveResult* result) const;

    /// Moves the capsule by delta with wall sliding, step-up over low ledges and
    /// ground detection.
    MoveResult move(const glm::vec3& feet, const CapsuleShape& shape, const glm::vec3& delta,
                    float stepHeight, float walkableNormalY) const;

    /// Deepest penetration of the capsule into any box, in metres.
    float deepestPenetration(const glm::vec3& feet, const CapsuleShape& shape) const;

    bool groundHeight(const glm::vec3& feet, const CapsuleShape& shape, float maxDistance,
                      float* outHeight) const;

    /// Nearest solid box along a ray. Used for hitscan fire.
    bool lineOfSight(const glm::vec3& origin, const glm::vec3& target) const;
    bool raycast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                 RayHit* hit) const;

    /// Boxes a query actually tested against, and how many exist. The pair is the
    /// number that says whether the broadphase is doing its job as the map grows.
    size_t lastCandidateCount() const { return m_lastCandidates; }

    /// Turns the grid off, which is only useful for measuring what it buys.
    void setBroadphaseEnabled(bool enabled) {
        m_broadphaseEnabled = enabled;
        m_gridDirty = true;
    }

private:
    void ensureGrid() const;
    /// Fills m_candidates with the boxes whose cells overlap the given XZ region.
    void gatherCandidates(float minX, float minZ, float maxX, float maxZ) const;

    std::vector<Obb> m_boxes;
    // A uniform grid over XZ, rebuilt when the box list changes. Level geometry
    // is mostly long and thin, so a cell list per box is cheap and a query only
    // ever touches the handful of cells it stands in.
    mutable std::vector<std::vector<size_t>> m_cells;
    mutable std::vector<size_t> m_candidates;
    mutable std::vector<unsigned> m_candidateStamp;
    mutable unsigned m_stamp = 0;
    mutable float m_cellSize = 4.0f;
    mutable glm::vec3 m_gridMin{0.0f};
    mutable int m_gridWidth = 0;
    mutable int m_gridDepth = 0;
    mutable bool m_gridDirty = true;
    mutable size_t m_lastCandidates = 0;
    mutable bool m_broadphaseEnabled = true;
};

} // namespace sf
