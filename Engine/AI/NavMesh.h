#pragma once

#include <vector>

#include <glm/glm.hpp>

#include "Physics/Collision.h"

namespace sf {

/// Uniform grid navigation mesh baked from the static collision boxes.
///
/// One cell per ground sample. A cell is walkable when a standing capsule fits
/// there without touching geometry and the ground under it is flat enough to
/// stand on. Paths are found with A* over the grid and then pulled straight
/// with a walkable line test, so a bot walks in a straight line where it can
/// instead of following the grid staircase.
class NavMesh {
public:
    struct Cell {
        bool walkable = false;
        float groundY = 0.0f;
    };

    /// Bakes the grid. Bounds come from the collision boxes themselves, so the
    /// mesh always matches the level. Returns false when the level is empty or
    /// the grid would be absurdly large.
    bool build(const CollisionWorld& world, float cellSize, const CapsuleShape& shape,
               float stepHeight = 0.5f, float maxSlopeY = 0.7f);

    bool valid() const { return m_width > 0 && m_depth > 0; }
    int width() const { return m_width; }
    int depth() const { return m_depth; }
    float cellSize() const { return m_cellSize; }
    int walkableCellCount() const { return m_walkableCount; }
    const glm::vec3& origin() const { return m_origin; }

    bool inBounds(int x, int z) const;
    bool walkable(int x, int z) const;
    float groundAt(int x, int z) const;
    bool worldToCell(const glm::vec3& position, int* x, int* z) const;
    glm::vec3 cellCenter(int x, int z) const;

    /// Closest walkable cell centre to a position, or the position itself when
    /// the mesh has nothing nearby.
    glm::vec3 nearestWalkable(const glm::vec3& position) const;

    /// A random walkable cell centre, for patrol targets. Deterministic for a
    /// given seed so tests reproduce.
    glm::vec3 randomWalkablePoint(unsigned int* state) const;

    /// True when a straight walk between two points stays on walkable ground
    /// and never needs a step taller than the mesh allows.
    bool lineOfWalk(const glm::vec3& from, const glm::vec3& to) const;

    /// A* path from one point to another, smoothed. Returns false and leaves
    /// path empty when the goal is unreachable.
    bool findPath(const glm::vec3& from, const glm::vec3& to, std::vector<glm::vec3>* path) const;

private:
    int indexOf(int x, int z) const { return z * m_width + x; }

    std::vector<Cell> m_cells;
    int m_width = 0;
    int m_depth = 0;
    float m_cellSize = 0.5f;
    float m_stepHeight = 0.5f;
    glm::vec3 m_origin{0.0f};
    int m_walkableCount = 0;
};

} // namespace sf
