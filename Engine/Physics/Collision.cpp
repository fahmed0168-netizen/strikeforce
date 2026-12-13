#include "Physics/Collision.h"

#include <algorithm>
#include <cmath>
#include <limits>


namespace sf {
namespace {

constexpr float kEpsilon = 1e-4f;

/// World point to the box's local frame, where the box is centred on the origin
/// and axis aligned. Everything below works there, so a rotated box costs three
/// dot products instead of a special case in every test.
glm::vec3 toLocal(const Obb& box, const glm::vec3& point) {
    return glm::transpose(box.axes) * (point - box.center);
}

glm::vec3 toWorldDirection(const Obb& box, const glm::vec3& direction) {
    return box.axes * direction;
}

glm::vec3 clampToBox(const glm::vec3& point, const glm::vec3& halfExtents) {
    return glm::clamp(point, -halfExtents, halfExtents);
}

/// Push and depth for a sphere at a known local point, against the box centred on
/// the origin. The push comes back in world space.
bool sphereLocal(const glm::vec3& localCenter, float radius, const Obb& box, glm::vec3* push,
                 float* depth) {
    const glm::vec3 closest = clampToBox(localCenter, box.halfExtents);
    const glm::vec3 delta = localCenter - closest;
    const float distanceSquared = glm::dot(delta, delta);
    if (distanceSquared > radius * radius) return false;

    if (distanceSquared > 1e-10f) {
        const float distance = std::sqrt(distanceSquared);
        *push = toWorldDirection(box, delta / distance);
        *depth = radius - distance;
        return true;
    }

    // Centre inside the box: leave by the nearest face.
    const glm::vec3 toMin = localCenter + box.halfExtents;
    const glm::vec3 toMax = box.halfExtents - localCenter;
    float best = toMin.x;
    glm::vec3 normal(-1.0f, 0.0f, 0.0f);
    if (toMax.x < best) { best = toMax.x; normal = glm::vec3(1.0f, 0.0f, 0.0f); }
    if (toMin.y < best) { best = toMin.y; normal = glm::vec3(0.0f, -1.0f, 0.0f); }
    if (toMax.y < best) { best = toMax.y; normal = glm::vec3(0.0f, 1.0f, 0.0f); }
    if (toMin.z < best) { best = toMin.z; normal = glm::vec3(0.0f, 0.0f, -1.0f); }
    if (toMax.z < best) { best = toMax.z; normal = glm::vec3(0.0f, 0.0f, 1.0f); }
    *push = toWorldDirection(box, normal);
    *depth = best + radius;
    return true;
}

bool sphereObb(const glm::vec3& center, float radius, const Obb& box, glm::vec3* push,
               float* depth) {
    return sphereLocal(toLocal(box, center), radius, box, push, depth);
}

/// The point on the segment closest to the box, found by repeatedly clamping to
/// the box and re-projecting onto the segment. It converges in a few passes for a
/// convex box and needs no case analysis for a rotated one.
glm::vec3 closestSegmentToBox(const glm::vec3& localA, const glm::vec3& localB,
                             const glm::vec3& halfExtents, float* outT) {
    const glm::vec3 direction = localB - localA;
    const float lengthSquared = glm::dot(direction, direction);
    float t = 0.5f;
    glm::vec3 point = localA + direction * t;
    for (int iteration = 0; iteration < 6; ++iteration) {
        const glm::vec3 clamped = clampToBox(point, halfExtents);
        if (lengthSquared < 1e-12f) { t = 0.0f; break; }
        const float next = glm::dot(clamped - localA, direction) / lengthSquared;
        t = std::clamp(next, 0.0f, 1.0f);
        point = localA + direction * t;
    }
    if (outT) *outT = t;
    return point;
}

bool capsuleObb(const glm::vec3& feet, const CapsuleShape& shape, const Obb& box,
                glm::vec3* push, float* depth) {
    // An axis-aligned box keeps the tuned path it always had: one sphere at the
    // box's own height, clamped into the capsule's segment. Every piece of level
    // geometry is axis-aligned, so this is the path the game actually runs, and
    // keeping it exact is what stops the oriented-box work from changing how the
    // map plays.
    if (box.axisAligned()) {
        const float segmentMin = shape.segmentMinY(feet.y);
        const float segmentMax = shape.segmentMaxY(feet.y);
        const float boxMiddle = box.center.y;
        const float sampleY = std::clamp(boxMiddle, segmentMin, segmentMax);
        return sphereLocal(toLocal(box, glm::vec3(feet.x, sampleY, feet.z)), shape.radius, box, push,
                           depth);
    }
    // A rotated box: the capsule is a vertical segment in world space, which is a
    // slanted segment in the box's frame. Find the closest point on it and test a
    // sphere there.
    const glm::vec3 worldA(feet.x, shape.segmentMinY(feet.y), feet.z);
    const glm::vec3 worldB(feet.x, shape.segmentMaxY(feet.y), feet.z);
    const glm::vec3 localA = toLocal(box, worldA);
    const glm::vec3 localB = toLocal(box, worldB);
    const glm::vec3 onSegment = closestSegmentToBox(localA, localB, box.halfExtents, nullptr);
    return sphereLocal(onSegment, shape.radius, box, push, depth);
}

/// Ray against an oriented box, as a slab test in the box's own frame.
bool rayObb(const glm::vec3& origin, const glm::vec3& direction, float maxDistance, const Obb& box,
            float* outDistance, glm::vec3* outNormal) {
    const glm::vec3 localOrigin = toLocal(box, origin);
    const glm::vec3 localDirection = glm::transpose(box.axes) * direction;
    float tMin = 0.0f;
    float tMax = maxDistance;
    glm::vec3 normal(0.0f, 1.0f, 0.0f);
    for (int axis = 0; axis < 3; ++axis) {
        const float originAxis = localOrigin[axis];
        const float dirAxis = localDirection[axis];
        const float extent = box.halfExtents[axis];
        if (std::fabs(dirAxis) < 1e-8f) {
            if (originAxis < -extent || originAxis > extent) return false;
            continue;
        }
        float t1 = (-extent - originAxis) / dirAxis;
        float t2 = (extent - originAxis) / dirAxis;
        glm::vec3 axisNormal(0.0f);
        axisNormal[axis] = dirAxis > 0.0f ? -1.0f : 1.0f;
        if (t1 > t2) std::swap(t1, t2);
        if (t1 > tMin) {
            tMin = t1;
            normal = axisNormal;
        }
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return false;
    }
    if (tMin <= 0.0f) return false;
    if (outDistance) *outDistance = tMin;
    if (outNormal) *outNormal = toWorldDirection(box, normal);
    return true;
}

} // namespace

float rayToCapsuleDistance(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                           const glm::vec3& feet, const CapsuleShape& shape, float* outRayT) {
    const glm::vec3 s0(feet.x, shape.segmentMinY(feet.y), feet.z);
    const glm::vec3 s1(feet.x, shape.segmentMaxY(feet.y), feet.z);
    const glm::vec3 u = direction * maxDistance;
    const glm::vec3 v = s1 - s0;
    const glm::vec3 w = origin - s0;
    const float a = glm::dot(u, u);
    const float b = glm::dot(u, v);
    const float c = glm::dot(v, v);
    const float d = glm::dot(u, w);
    const float e = glm::dot(v, w);
    const float denominator = a * c - b * b;
    float sNumerator = 0.0f;
    float sDenominator = denominator;
    float tNumerator = 0.0f;
    float tDenominator = denominator;
    if (denominator < 1e-6f) {
        sNumerator = 0.0f;
        sDenominator = 1.0f;
        tNumerator = e;
        tDenominator = c;
    } else {
        sNumerator = b * e - c * d;
        tNumerator = a * e - b * d;
        if (sNumerator < 0.0f) {
            sNumerator = 0.0f;
            tNumerator = e;
            tDenominator = c;
        } else if (sNumerator > sDenominator) {
            sNumerator = sDenominator;
            tNumerator = e + b;
            tDenominator = c;
        }
    }
    if (tNumerator < 0.0f) {
        tNumerator = 0.0f;
        if (-d < 0.0f) {
            sNumerator = 0.0f;
        } else if (-d > a) {
            sNumerator = sDenominator;
        } else {
            sNumerator = -d;
            sDenominator = a;
        }
    } else if (tNumerator > tDenominator) {
        tNumerator = tDenominator;
        if (-d + b < 0.0f) {
            sNumerator = 0.0f;
        } else if (-d + b > a) {
            sNumerator = sDenominator;
        } else {
            sNumerator = -d + b;
            sDenominator = a;
        }
    }
    const float sClosest = std::fabs(sNumerator) < 1e-6f ? 0.0f : sNumerator / sDenominator;
    const float tClosest = std::fabs(tNumerator) < 1e-6f ? 0.0f : tNumerator / tDenominator;
    const glm::vec3 pointOnRay = origin + u * sClosest;
    const glm::vec3 pointOnSegment = s0 + v * tClosest;
    const float axisDistance = glm::length(pointOnRay - pointOnSegment);
    if (outRayT) {
        // Report where the ray enters the capsule, not where it comes closest to
        // the axis: hitscan damage falls off with the distance the bullet
        // travelled, and a point inside the body is not where it landed.
        float distance = sClosest * maxDistance;
        if (axisDistance <= shape.radius) {
            distance -= std::sqrt(std::max(shape.radius * shape.radius - axisDistance * axisDistance,
                                           0.0f));
        }
        *outRayT = std::max(distance, 0.0f);
    }
    return axisDistance;
}

bool raySphere(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
               const glm::vec3& centre, float radius, float* outDistance) {
    const glm::vec3 dir = glm::normalize(direction);
    const glm::vec3 offset = origin - centre;
    const float b = glm::dot(offset, dir);
    const float c = glm::dot(offset, offset) - radius * radius;
    if (c > 0.0f && b > 0.0f) return false;
    const float discriminant = b * b - c;
    if (discriminant < 0.0f) return false;
    float distance = -b - std::sqrt(discriminant);
    if (distance < 0.0f) distance = 0.0f;
    if (distance > maxDistance) return false;
    if (outDistance) *outDistance = distance;
    return true;
}

bool rayBox(const glm::vec3& origin, const glm::vec3& direction, float maxDistance, const Aabb& box,
            float* outDistance) {
    float tMin = 0.0f;
    float tMax = maxDistance;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(direction[axis]) < 1e-8f) {
            if (origin[axis] < box.min[axis] || origin[axis] > box.max[axis]) return false;
            continue;
        }
        float t1 = (box.min[axis] - origin[axis]) / direction[axis];
        float t2 = (box.max[axis] - origin[axis]) / direction[axis];
        if (t1 > t2) std::swap(t1, t2);
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return false;
    }
    if (outDistance) *outDistance = tMin;
    return true;
}

Aabb Obb::bounds() const {
    // Half the sum of the absolute axes, scaled by the half extents.
    const glm::vec3 extent = glm::abs(axes[0]) * halfExtents.x + glm::abs(axes[1]) * halfExtents.y +
                             glm::abs(axes[2]) * halfExtents.z;
    Aabb result;
    result.min = center - extent;
    result.max = center + extent;
    return result;
}

bool Obb::axisAligned() const {
    return axes[0].x > 0.999f && axes[1].y > 0.999f && axes[2].z > 0.999f;
}

void CollisionWorld::clear() {
    m_boxes.clear();
    m_cells.clear();
    m_candidates.clear();
    m_candidateStamp.clear();
    m_gridDirty = true;
}

void CollisionWorld::addBox(const Aabb& box) {
    m_boxes.push_back(Obb::fromAabb(box));
    m_gridDirty = true;
}

void CollisionWorld::addObb(const Obb& box) {
    m_boxes.push_back(box);
    m_gridDirty = true;
}

void CollisionWorld::ensureGrid() const {
    if (!m_gridDirty) return;
    m_gridDirty = false;
    m_cells.clear();
    m_candidateStamp.assign(m_boxes.size(), 0);
    m_stamp = 0;
    if (m_boxes.empty()) return;
    glm::vec3 min(std::numeric_limits<float>::max());
    glm::vec3 max(-std::numeric_limits<float>::max());
    for (const Obb& box : m_boxes) {
        const Aabb bounds = box.bounds();
        min = glm::min(min, bounds.min);
        max = glm::max(max, bounds.max);
    }
    m_gridMin = min;
    m_gridWidth = std::max(1, static_cast<int>(std::ceil((max.x - min.x) / m_cellSize)) + 1);
    m_gridDepth = std::max(1, static_cast<int>(std::ceil((max.z - min.z) / m_cellSize)) + 1);
    m_cells.resize(static_cast<std::size_t>(m_gridWidth) * static_cast<std::size_t>(m_gridDepth));
    for (std::size_t index = 0; index < m_boxes.size(); ++index) {
        const Aabb bounds = m_boxes[index].bounds();
        const int x0 = std::clamp(static_cast<int>((bounds.min.x - min.x) / m_cellSize), 0, m_gridWidth - 1);
        const int x1 = std::clamp(static_cast<int>((bounds.max.x - min.x) / m_cellSize), 0, m_gridWidth - 1);
        const int z0 = std::clamp(static_cast<int>((bounds.min.z - min.z) / m_cellSize), 0, m_gridDepth - 1);
        const int z1 = std::clamp(static_cast<int>((bounds.max.z - min.z) / m_cellSize), 0, m_gridDepth - 1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x)
                m_cells[static_cast<std::size_t>(z) * static_cast<std::size_t>(m_gridWidth) +
                        static_cast<std::size_t>(x)]
                    .push_back(index);
    }
}

void CollisionWorld::gatherCandidates(float minX, float minZ, float maxX, float maxZ) const {
    ensureGrid();
    m_candidates.clear();
    m_lastCandidates = 0;
    if (m_boxes.empty()) return;
    if (!m_broadphaseEnabled) {
        for (std::size_t index = 0; index < m_boxes.size(); ++index) m_candidates.push_back(index);
        m_lastCandidates = m_candidates.size();
        return;
    }
    if (m_cells.empty()) {
        // No grid (should not happen once built), so fall back to everything.
        for (std::size_t index = 0; index < m_boxes.size(); ++index) m_candidates.push_back(index);
        m_lastCandidates = m_candidates.size();
        return;
    }
    const int x0 = std::clamp(static_cast<int>((minX - m_gridMin.x) / m_cellSize), 0, m_gridWidth - 1);
    const int x1 = std::clamp(static_cast<int>((maxX - m_gridMin.x) / m_cellSize), 0, m_gridWidth - 1);
    const int z0 = std::clamp(static_cast<int>((minZ - m_gridMin.z) / m_cellSize), 0, m_gridDepth - 1);
    const int z1 = std::clamp(static_cast<int>((maxZ - m_gridMin.z) / m_cellSize), 0, m_gridDepth - 1);
    ++m_stamp;
    if (m_candidateStamp.size() != m_boxes.size()) m_candidateStamp.assign(m_boxes.size(), 0);
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            for (const std::size_t index :
                 m_cells[static_cast<std::size_t>(z) * static_cast<std::size_t>(m_gridWidth) +
                         static_cast<std::size_t>(x)]) {
                if (index >= m_candidateStamp.size() || m_candidateStamp[index] == m_stamp) continue;
                m_candidateStamp[index] = m_stamp;
                m_candidates.push_back(index);
            }
        }
    }
    m_lastCandidates = m_candidates.size();
}

bool CollisionWorld::overlaps(const glm::vec3& feet, const CapsuleShape& shape) const {
    gatherCandidates(feet.x - shape.radius, feet.z - shape.radius, feet.x + shape.radius,
                     feet.z + shape.radius);
    for (const std::size_t index : m_candidates) {
        glm::vec3 push(0.0f);
        float depth = 0.0f;
        if (capsuleObb(feet, shape, m_boxes[index], &push, &depth)) return true;
    }
    return false;
}

glm::vec3 CollisionWorld::resolve(glm::vec3* feet, const CapsuleShape& shape,
                                  MoveResult* result) const {
    glm::vec3 position = *feet;
    glm::vec3 totalPush(0.0f);
    for (int pass = 0; pass < 2; ++pass) {
        bool any = false;
        gatherCandidates(position.x - shape.radius, position.z - shape.radius,
                         position.x + shape.radius, position.z + shape.radius);
        for (const std::size_t index : m_candidates) {
            const Obb& box = m_boxes[index];
            glm::vec3 push(0.0f);
            float depth = 0.0f;
            if (!capsuleObb(position, shape, box, &push, &depth)) continue;
            const glm::vec3 correction = push * (depth + kEpsilon);
            position += correction;
            totalPush += correction;
            any = true;
            if (result) {
                ++result->contacts;
                if (push.y > 0.6f) {
                    result->grounded = true;
                    result->groundNormal = push;
                }
                if (std::fabs(push.y) < 0.6f) result->hitWall = true;
                if (push.y < -0.6f) result->hitCeiling = true;
            }
        }
        if (!any) break;
    }
    if (feet) *feet = position;
    if (result) result->position = position;
    return totalPush;
}

MoveResult CollisionWorld::move(const glm::vec3& feet, const CapsuleShape& shape,
                                const glm::vec3& delta, float stepHeight,
                                float walkableNormalY) const {
    MoveResult result;
    result.position = feet;

    // Substep the move so a fast player can never tunnel through a thin brush.
    const float maxSubstep = std::max(shape.radius * 0.4f, 0.02f);
    const float distance = glm::length(delta);
    const int substeps = std::max(1, static_cast<int>(std::ceil(distance / maxSubstep)));
    const glm::vec3 increment = delta / static_cast<float>(substeps);
    const float wantedHorizontal = glm::length(glm::vec3(increment.x, 0.0f, increment.z));

    for (int step = 0; step < substeps; ++step) {
        const glm::vec3 before = result.position;

        MoveResult sub;
        sub.position = before + increment;
        resolve(&sub.position, shape, &sub);

        const glm::vec3 achieved = sub.position - before;
        const float gotHorizontal = glm::length(glm::vec3(achieved.x, 0.0f, achieved.z));
        const bool blocked = wantedHorizontal > 1e-4f && gotHorizontal < wantedHorizontal * 0.5f;

        result.contacts += sub.contacts;
        if (sub.grounded) {
            result.grounded = true;
            result.groundNormal = sub.groundNormal;
        }
        if (sub.hitCeiling) result.hitCeiling = true;

        bool stepped = false;
        if (blocked && stepHeight > 0.0f) {
            // Walk up a low ledge: lift, move horizontally, drop back down. Only
            // this substep's horizontal move is retried, never the whole delta.
            // The clearance checks use a capsule a centimetre fatter, and the
            // landing is probed a centimetre above the surface: a body exactly
            // touching a wall or a floor is on the edge of the contact test, and
            // without the skin the step-up would read a wall it is touching as
            // clear and climb nothing.
            CapsuleShape probe = shape;
            probe.radius = shape.radius + 0.01f;
            const glm::vec3 lifted = before + glm::vec3(0.0f, stepHeight, 0.0f);
            if (!overlaps(lifted, probe)) {
                // Step forward far enough to put the body over the ledge: a
                // substep's own increment is a couple of centimetres at walking
                // speed, which leaves the capsule hanging over the riser it is
                // trying to climb, so the drop finds the floor it started on.
                const glm::vec3 horizontal(increment.x, 0.0f, increment.z);
                const float horizontalLength = glm::length(horizontal);
                const glm::vec3 direction =
                    horizontalLength > 1e-5f ? horizontal / horizontalLength : glm::vec3(0.0f);
                glm::vec3 raised =
                    lifted + direction * std::max(horizontalLength, shape.radius + 0.05f);
                resolve(&raised, shape, nullptr);
                // Drop onto the highest surface within one step of the lifted
                // position, instead of dropping a fixed distance.
                float surfaceY = 0.0f;
                const bool foundGround = groundHeight(raised, shape, stepHeight, &surfaceY);
                if (!overlaps(raised, probe) && foundGround) {
                    const glm::vec3 onSurface(raised.x, surfaceY + 0.01f, raised.z);
                    // A step that lands on the height it started from is not a
                    // step. It used to count as one, and because a step replaces
                    // the resolved position with the lifted one, a body pressed
                    // against a low obstacle froze there instead of sliding along
                    // it: a bot walking into the side of a stair tread stopped
                    // dead for the whole round. Demand a real rise.
                    if (!overlaps(onSurface, probe) && surfaceY > before.y + 0.02f &&
                        surfaceY <= before.y + stepHeight + 0.02f) {
                        result.position = glm::vec3(raised.x, surfaceY, raised.z);
                        stepped = true;
                    }
                }
            }
        }
        if (!stepped) {
            if (blocked) result.hitWall = true;
            result.position = sub.position;
        }
    }

    // Ground probe, only while not moving upwards, and snap the feet onto the
    // surface so a landing does not leave the player hovering above it.
    if (!result.grounded && delta.y <= 1e-4f) {
        float groundY = 0.0f;
        if (groundHeight(result.position, shape, 0.08f, &groundY)) {
            result.grounded = true;
            result.groundNormal = glm::vec3(0.0f, 1.0f, 0.0f);
            result.position.y = groundY;
        }
    }
    if (result.grounded && result.groundNormal.y < walkableNormalY) {
        result.grounded = false;
    }
    return result;
}

float CollisionWorld::deepestPenetration(const glm::vec3& feet, const CapsuleShape& shape) const {
    float deepest = 0.0f;
    gatherCandidates(feet.x - shape.radius, feet.z - shape.radius, feet.x + shape.radius,
                     feet.z + shape.radius);
    for (const std::size_t index : m_candidates) {
        glm::vec3 push(0.0f);
        float depth = 0.0f;
        if (capsuleObb(feet, shape, m_boxes[index], &push, &depth)) {
            deepest = std::max(deepest, depth);
        }
    }
    return deepest;
}

bool CollisionWorld::lineOfSight(const glm::vec3& origin, const glm::vec3& target) const {
    const glm::vec3 delta = target-origin;
    const float length = glm::length(delta);
    RayHit hit;
    return length <= 1e-4f || !raycast(origin,delta/length,length,&hit);
}

bool CollisionWorld::raycast(const glm::vec3& origin, const glm::vec3& direction,
                             float maxDistance, RayHit* hit) const {
    const glm::vec3 dir = glm::normalize(direction);
    float nearest = maxDistance;
    bool found = false;
    glm::vec3 nearestNormal(0.0f, 1.0f, 0.0f);

    // Only the cells the ray passes over can hold a hit, so gather those rather
    // than walking the whole map for every shot and line-of-sight check.
    const glm::vec3 end = origin + dir * maxDistance;
    gatherCandidates(std::min(origin.x, end.x), std::min(origin.z, end.z),
                     std::max(origin.x, end.x), std::max(origin.z, end.z));
    for (const std::size_t index : m_candidates) {
        const Obb& box = m_boxes[index];
        float distance = 0.0f;
        glm::vec3 normal(0.0f, 1.0f, 0.0f);
        if (!rayObb(origin, dir, nearest, box, &distance, &normal)) continue;
        if (distance >= nearest) continue;
        nearest = distance;
        nearestNormal = normal;
        found = true;
    }

    if (found && hit) {
        hit->hit = true;
        hit->distance = nearest;
        hit->point = origin + dir * nearest;
        hit->normal = nearestNormal;
    }
    return found;
}

bool CollisionWorld::groundHeight(const glm::vec3& feet, const CapsuleShape& shape,
                                  float maxDistance, float* outHeight) const {
    bool found = false;
    float best = feet.y;
    // Straight down from just above the feet. The first face a downward ray meets
    // is the floor under the capsule, and requiring an upward normal keeps walls
    // and sloped faces from being reported as ground. For a rotated box this also
    // means a tilted top is not walkable, which is the honest answer.
    const glm::vec3 origin(feet.x, feet.y + 0.02f, feet.z);
    gatherCandidates(feet.x - shape.radius, feet.z - shape.radius, feet.x + shape.radius,
                     feet.z + shape.radius);
    for (const std::size_t index : m_candidates) {
        const Obb& box = m_boxes[index];
        float distance = 0.0f;
        glm::vec3 normal(0.0f, 1.0f, 0.0f);
        if (!rayObb(origin, glm::vec3(0.0f, -1.0f, 0.0f), maxDistance + 0.03f, box, &distance,
                    &normal))
            continue;
        if (normal.y < 0.7f) continue;
        const float surface = origin.y - distance;
        if (!found || surface > best) {
            best = surface;
            found = true;
        }
    }
    if (found && outHeight) *outHeight = best;
    return found;
}

} // namespace sf
