#include "Physics/Collision.h"

#include <algorithm>
#include <cmath>

namespace sf {
namespace {

constexpr float kEpsilon = 1e-4f;

bool sphereBox(const glm::vec3& center, float radius, const Aabb& box, glm::vec3* push,
               float* depth) {
    const glm::vec3 closest = glm::clamp(center, box.min, box.max);
    const glm::vec3 delta = center - closest;
    const float distanceSquared = glm::dot(delta, delta);
    if (distanceSquared > radius * radius) return false;

    if (distanceSquared > 1e-10f) {
        const float distance = std::sqrt(distanceSquared);
        *push = delta / distance;
        *depth = radius - distance;
        return true;
    }

    const glm::vec3 toMin = center - box.min;
    const glm::vec3 toMax = box.max - center;
    float best = toMin.x;
    glm::vec3 normal(-1.0f, 0.0f, 0.0f);
    if (toMax.x < best) { best = toMax.x; normal = glm::vec3(1.0f, 0.0f, 0.0f); }
    if (toMin.y < best) { best = toMin.y; normal = glm::vec3(0.0f, -1.0f, 0.0f); }
    if (toMax.y < best) { best = toMax.y; normal = glm::vec3(0.0f, 1.0f, 0.0f); }
    if (toMin.z < best) { best = toMin.z; normal = glm::vec3(0.0f, 0.0f, -1.0f); }
    if (toMax.z < best) { best = toMax.z; normal = glm::vec3(0.0f, 0.0f, 1.0f); }
    *push = normal;
    *depth = best + radius;
    return true;
}

bool capsuleBox(const glm::vec3& feet, const CapsuleShape& shape, const Aabb& box,
                glm::vec3* push, float* depth) {
    const float segmentMin = shape.segmentMinY(feet.y);
    const float segmentMax = shape.segmentMaxY(feet.y);
    const float boxMiddle = (box.min.y + box.max.y) * 0.5f;
    const float sampleY = std::clamp(boxMiddle, segmentMin, segmentMax);
    const glm::vec3 sphereCenter(feet.x, sampleY, feet.z);
    return sphereBox(sphereCenter, shape.radius, box, push, depth);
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

void CollisionWorld::clear() { m_boxes.clear(); }

void CollisionWorld::addBox(const Aabb& box) { m_boxes.push_back(box); }

bool CollisionWorld::overlaps(const glm::vec3& feet, const CapsuleShape& shape) const {
    for (const Aabb& box : m_boxes) {
        glm::vec3 push(0.0f);
        float depth = 0.0f;
        if (capsuleBox(feet, shape, box, &push, &depth)) return true;
    }
    return false;
}

glm::vec3 CollisionWorld::resolve(glm::vec3* feet, const CapsuleShape& shape,
                                  MoveResult* result) const {
    glm::vec3 position = *feet;
    glm::vec3 totalPush(0.0f);
    for (int pass = 0; pass < 2; ++pass) {
        bool any = false;
        for (const Aabb& box : m_boxes) {
            glm::vec3 push(0.0f);
            float depth = 0.0f;
            if (!capsuleBox(position, shape, box, &push, &depth)) continue;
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
            const glm::vec3 lifted = before + glm::vec3(0.0f, stepHeight, 0.0f);
            if (!overlaps(lifted, shape)) {
                glm::vec3 raised = lifted + glm::vec3(increment.x, 0.0f, increment.z);
                resolve(&raised, shape, nullptr);
                // Drop onto the highest surface within one step of the lifted
                // position, instead of dropping a fixed distance.
                float surfaceY = 0.0f;
                if (!overlaps(raised, shape) &&
                    groundHeight(raised, shape, stepHeight, &surfaceY)) {
                    const glm::vec3 onSurface(raised.x, surfaceY, raised.z);
                    if (!overlaps(onSurface, shape) && surfaceY <= before.y + stepHeight + 0.02f) {
                        result.position = onSurface;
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
    for (const Aabb& box : m_boxes) {
        glm::vec3 push(0.0f);
        float depth = 0.0f;
        if (capsuleBox(feet, shape, box, &push, &depth)) {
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

    for (const Aabb& box : m_boxes) {
        // Slab test.
        float tMin = 0.0f;
        float tMax = nearest;
        glm::vec3 normal(0.0f);
        bool miss = false;
        for (int axis = 0; axis < 3; ++axis) {
            const float originAxis = origin[axis];
            const float dirAxis = dir[axis];
            if (std::fabs(dirAxis) < 1e-8f) {
                if (originAxis < box.min[axis] || originAxis > box.max[axis]) {
                    miss = true;
                    break;
                }
                continue;
            }
            float t1 = (box.min[axis] - originAxis) / dirAxis;
            float t2 = (box.max[axis] - originAxis) / dirAxis;
            glm::vec3 axisNormal(0.0f);
            axisNormal[axis] = dirAxis > 0.0f ? -1.0f : 1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
            }
            if (t1 > tMin) {
                tMin = t1;
                normal = axisNormal;
            }
            tMax = std::min(tMax, t2);
            if (tMin > tMax) {
                miss = true;
                break;
            }
        }
        if (miss || tMin <= 0.0f || tMin >= nearest) continue;
        nearest = tMin;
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
    for (const Aabb& box : m_boxes) {
        const float top = box.max.y;
        const float gap = feet.y - top;
        if (gap < -0.02f || gap > maxDistance) continue;
        const float closestX = std::clamp(feet.x, box.min.x, box.max.x);
        const float closestZ = std::clamp(feet.z, box.min.z, box.max.z);
        const float dx = feet.x - closestX;
        const float dz = feet.z - closestZ;
        if (std::sqrt(dx * dx + dz * dz) > shape.radius) continue;
        if (!found || top > best) {
            best = top;
            found = true;
        }
    }
    if (found && outHeight) *outHeight = best;
    return found;
}

} // namespace sf
