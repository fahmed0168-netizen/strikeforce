#include "AI/NavMesh.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>

#include "Core/Log.h"

namespace sf {
namespace {

constexpr int kMaxCells = 400000;
constexpr float kCellEpsilon = 0.02f;

struct OpenNode {
    float score = 0.0f;
    int index = -1;
};

struct WorseFirst {
    bool operator()(const OpenNode& a, const OpenNode& b) const { return a.score > b.score; }
};

unsigned int nextRandom(unsigned int* state) {
    *state = *state * 1664525u + 1013904223u;
    return *state;
}

} // namespace

bool NavMesh::build(const CollisionWorld& world, float cellSize, const CapsuleShape& shape,
                    float stepHeight, float maxSlopeY) {
    m_cells.clear();
    m_width = 0;
    m_depth = 0;
    m_walkableCount = 0;
    m_cellSize = std::max(cellSize, 0.1f);
    m_stepHeight = std::max(stepHeight, 0.05f);

    if (world.boxes().empty()) {
        SF_WARN("NavMesh: no collision boxes, nothing to bake");
        return false;
    }

    glm::vec3 boundsMin(std::numeric_limits<float>::max());
    glm::vec3 boundsMax(-std::numeric_limits<float>::max());
    for (const Obb& box : world.boxes()) {
        const Aabb bounds = box.bounds();
        boundsMin = glm::min(boundsMin, bounds.min);
        boundsMax = glm::max(boundsMax, bounds.max);
    }
    boundsMin -= glm::vec3(1.0f);
    boundsMax += glm::vec3(1.0f);
    m_origin = glm::vec3(boundsMin.x, boundsMin.y, boundsMin.z);

    m_width = static_cast<int>(std::ceil((boundsMax.x - boundsMin.x) / m_cellSize));
    m_depth = static_cast<int>(std::ceil((boundsMax.z - boundsMin.z) / m_cellSize));
    if (m_width <= 0 || m_depth <= 0) return false;
    if (static_cast<long long>(m_width) * static_cast<long long>(m_depth) > kMaxCells) {
        SF_WARN("NavMesh: %.1f m grid at %.2f m cells is too large, refusing to bake",
                static_cast<double>(m_width), static_cast<double>(m_cellSize));
        return false;
    }

    m_cells.assign(static_cast<size_t>(m_width) * static_cast<size_t>(m_depth), Cell{});

    const float rayTop = boundsMax.y + 1.0f;
    const float rayLength = (boundsMax.y - boundsMin.y) + 2.0f;
    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            const glm::vec3 center = cellCenter(x, z);
            RayHit hit;
            if (!world.raycast(glm::vec3(center.x, rayTop, center.z), glm::vec3(0.0f, -1.0f, 0.0f),
                               rayLength, &hit)) {
                continue;
            }
            if (hit.normal.y < maxSlopeY) continue;
            // A stair riser that falls inside a cell used to make that cell a
            // hole: the centre ray hit the lower tread, and the capsule standing
            // there overlapped the riser. On a flight of stairs that left a
            // walkable cell, a hole, a walkable cell, and A* moves one cell at a
            // time, so the stair could not be climbed at all. Sample the cell at
            // its corners and stand on the highest floor-like surface found,
            // never one more than a step above the centre's floor, so a wall top
            // inside the cell does not become standing room.
            float surfaceY = hit.point.y;
            const float quarter = m_cellSize * 0.25f;
            for (int sz = -1; sz <= 1; sz += 2) {
                for (int sx = -1; sx <= 1; sx += 2) {
                    const glm::vec3 sample(center.x + quarter * static_cast<float>(sx), 0.0f,
                                           center.z + quarter * static_cast<float>(sz));
                    RayHit corner;
                    if (!world.raycast(glm::vec3(sample.x, rayTop, sample.z),
                                       glm::vec3(0.0f, -1.0f, 0.0f), rayLength, &corner)) {
                        continue;
                    }
                    if (corner.normal.y < maxSlopeY) continue;
                    if (corner.point.y <= hit.point.y + m_stepHeight) {
                        surfaceY = std::max(surfaceY, corner.point.y);
                    }
                }
            }
            const glm::vec3 feet(center.x, surfaceY + kCellEpsilon, center.z);
            if (world.overlaps(feet, shape)) {
                // A cell beside a stair riser is refused by the strict fit: the
                // capsule standing on the tread still touches the next riser,
                // which is a step a body walks over, not a wall. Retry with the
                // capsule lifted most of a step, and keep the cell only if that
                // is clear, so a knee-high ledge no longer cuts the mesh in two.
                const glm::vec3 lifted(center.x, surfaceY + stepHeight * 0.6f, center.z);
                if (world.overlaps(lifted, shape)) continue;
            }
            Cell& cell = m_cells[static_cast<size_t>(indexOf(x, z))];
            cell.walkable = true;
            cell.groundY = surfaceY;
            ++m_walkableCount;
        }
    }

    SF_INFO("NavMesh: %dx%d cells at %.2f m, %d walkable (%.0f%% of the level)",
            m_width, m_depth, static_cast<double>(m_cellSize), m_walkableCount,
            100.0 * static_cast<double>(m_walkableCount) /
                static_cast<double>(std::max(1, m_width * m_depth)));
    return m_walkableCount > 0;
}

bool NavMesh::inBounds(int x, int z) const {
    return x >= 0 && z >= 0 && x < m_width && z < m_depth;
}

bool NavMesh::walkable(int x, int z) const {
    if (!inBounds(x, z)) return false;
    return m_cells[static_cast<size_t>(indexOf(x, z))].walkable;
}

float NavMesh::groundAt(int x, int z) const {
    if (!inBounds(x, z)) return 0.0f;
    return m_cells[static_cast<size_t>(indexOf(x, z))].groundY;
}

bool NavMesh::worldToCell(const glm::vec3& position, int* x, int* z) const {
    if (m_width <= 0 || m_depth <= 0) return false;
    const int cx = static_cast<int>(std::floor((position.x - m_origin.x) / m_cellSize));
    const int cz = static_cast<int>(std::floor((position.z - m_origin.z) / m_cellSize));
    if (x) *x = cx;
    if (z) *z = cz;
    return inBounds(cx, cz);
}

glm::vec3 NavMesh::cellCenter(int x, int z) const {
    return glm::vec3(m_origin.x + (static_cast<float>(x) + 0.5f) * m_cellSize, 0.0f,
                     m_origin.z + (static_cast<float>(z) + 0.5f) * m_cellSize);
}

glm::vec3 NavMesh::nearestWalkable(const glm::vec3& position) const {
    int cx = 0;
    int cz = 0;
    if (worldToCell(position, &cx, &cz) && walkable(cx, cz)) {
        return glm::vec3(cellCenter(cx, cz).x, groundAt(cx, cz), cellCenter(cx, cz).z);
    }
    // Spiral outwards until a walkable cell turns up.
    const int maxRing = std::max(m_width, m_depth);
    for (int ring = 1; ring < maxRing; ++ring) {
        for (int dz = -ring; dz <= ring; ++dz) {
            for (int dx = -ring; dx <= ring; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;
                const int nx = cx + dx;
                const int nz = cz + dz;
                if (!walkable(nx, nz)) continue;
                const glm::vec3 center = cellCenter(nx, nz);
                return glm::vec3(center.x, groundAt(nx, nz), center.z);
            }
        }
    }
    return position;
}

glm::vec3 NavMesh::randomWalkablePoint(unsigned int* state) const {
    if (m_walkableCount == 0 || !state) return glm::vec3(0.0f);
    for (int attempt = 0; attempt < 64; ++attempt) {
        const int x = static_cast<int>(nextRandom(state) % static_cast<unsigned int>(m_width));
        const int z = static_cast<int>(nextRandom(state) % static_cast<unsigned int>(m_depth));
        if (!walkable(x, z)) continue;
        const glm::vec3 center = cellCenter(x, z);
        return glm::vec3(center.x, groundAt(x, z), center.z);
    }
    return glm::vec3(0.0f);
}

bool NavMesh::lineOfWalk(const glm::vec3& from, const glm::vec3& to) const {
    const glm::vec3 delta = to - from;
    const float distance = std::sqrt(delta.x * delta.x + delta.z * delta.z);
    if (distance < 1e-4f) return true;
    const float stride = std::max(m_cellSize * 0.45f, 0.1f);
    const int samples = std::max(1, static_cast<int>(std::ceil(distance / stride)));

    float previousGround = from.y;
    for (int i = 1; i <= samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(samples);
        const glm::vec3 point = from + delta * t;
        int cx = 0;
        int cz = 0;
        if (!worldToCell(point, &cx, &cz)) return false;
        if (!walkable(cx, cz)) return false;
        const float ground = groundAt(cx, cz);
        if (std::fabs(ground - previousGround) > m_stepHeight) return false;
        previousGround = ground;
    }
    return true;
}

bool NavMesh::findPath(const glm::vec3& from, const glm::vec3& to,
                       std::vector<glm::vec3>* path) const {
    if (!path) return false;
    path->clear();
    if (m_walkableCount == 0) return false;

    int startX = 0;
    int startZ = 0;
    int goalX = 0;
    int goalZ = 0;
    if (!worldToCell(from, &startX, &startZ)) return false;
    if (!worldToCell(to, &goalX, &goalZ)) return false;

    const glm::vec3 startPoint = nearestWalkable(from);
    const glm::vec3 goalPoint = nearestWalkable(to);
    worldToCell(startPoint, &startX, &startZ);
    worldToCell(goalPoint, &goalX, &goalZ);
    if (!walkable(startX, startZ) || !walkable(goalX, goalZ)) return false;

    const int startIndex = indexOf(startX, startZ);
    const int goalIndex = indexOf(goalX, goalZ);
    if (startIndex == goalIndex) {
        path->push_back(goalPoint);
        return true;
    }

    const size_t cellCount = m_cells.size();
    std::vector<float> cost(cellCount, std::numeric_limits<float>::max());
    std::vector<int> cameFrom(cellCount, -1);
    std::vector<char> closed(cellCount, 0);

    auto heuristic = [&](int x, int z) {
        const float dx = static_cast<float>(std::abs(x - goalX));
        const float dz = static_cast<float>(std::abs(z - goalZ));
        // Octile distance: straight plus diagonal steps.
        return (dx + dz) + (1.41421356f - 2.0f) * std::min(dx, dz);
    };

    std::priority_queue<OpenNode, std::vector<OpenNode>, WorseFirst> open;
    cost[static_cast<size_t>(startIndex)] = 0.0f;
    open.push({heuristic(startX, startZ), startIndex});

    const int offsets[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    // Bounded search: a path that needs more than this many expansions is not
    // worth a frame hitch, and the caller keeps the path it already had.
    constexpr int kMaxExpansions = 4000;
    int expansions = 0;
    bool found = false;
    while (!open.empty() && expansions < kMaxExpansions) {
        ++expansions;
        const OpenNode node = open.top();
        open.pop();
        if (closed[static_cast<size_t>(node.index)]) continue;
        closed[static_cast<size_t>(node.index)] = 1;
        if (node.index == goalIndex) {
            found = true;
            break;
        }
        const int cx = node.index % m_width;
        const int cz = node.index / m_width;
        const float currentGround = groundAt(cx, cz);
        for (const auto& offset : offsets) {
            const int nx = cx + offset[0];
            const int nz = cz + offset[1];
            if (!walkable(nx, nz)) continue;
            // No cutting corners: a diagonal step needs both orthogonal
            // neighbours walkable too.
            if (offset[0] != 0 && offset[1] != 0) {
                if (!walkable(cx + offset[0], cz) || !walkable(cx, cz + offset[1])) continue;
            }
            if (std::fabs(groundAt(nx, nz) - currentGround) > m_stepHeight) continue;
            const int neighbor = indexOf(nx, nz);
            if (closed[static_cast<size_t>(neighbor)]) continue;
            const float stepCost = (offset[0] != 0 && offset[1] != 0) ? 1.41421356f : 1.0f;
            const float tentative = cost[static_cast<size_t>(node.index)] + stepCost;
            if (tentative >= cost[static_cast<size_t>(neighbor)]) continue;
            cost[static_cast<size_t>(neighbor)] = tentative;
            cameFrom[static_cast<size_t>(neighbor)] = node.index;
            open.push({tentative + heuristic(nx, nz), neighbor});
        }
    }

    if (!found) return false;

    std::vector<glm::vec3> raw;
    int index = goalIndex;
    while (index != -1) {
        const int cx = index % m_width;
        const int cz = index / m_width;
        const glm::vec3 center = cellCenter(cx, cz);
        raw.push_back(glm::vec3(center.x, groundAt(cx, cz), center.z));
        if (index == startIndex) break;
        index = cameFrom[static_cast<size_t>(index)];
    }
    std::reverse(raw.begin(), raw.end());

    // Pull the path straight: from each waypoint, jump to the furthest later
    // waypoint that is still a straight walk away.
    path->clear();
    size_t current = 0;
    while (current + 1 < raw.size()) {
        size_t furthest = current + 1;
        for (size_t candidate = raw.size() - 1; candidate > current; --candidate) {
            if (lineOfWalk(raw[current], raw[candidate])) {
                furthest = candidate;
                break;
            }
        }
        path->push_back(raw[furthest]);
        current = furthest;
    }
    if (path->empty()) path->push_back(goalPoint);
    return true;
}

} // namespace sf
