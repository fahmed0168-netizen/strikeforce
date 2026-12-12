#include "Graphics/Frustum.h"

namespace sf {

void Frustum::fromViewProjection(const glm::mat4& m) {
    // Gribb/Hartmann plane extraction from the combined matrix.
    const glm::vec4 row0(m[0][0], m[1][0], m[2][0], m[3][0]);
    const glm::vec4 row1(m[0][1], m[1][1], m[2][1], m[3][1]);
    const glm::vec4 row2(m[0][2], m[1][2], m[2][2], m[3][2]);
    const glm::vec4 row3(m[0][3], m[1][3], m[2][3], m[3][3]);

    m_planes[0] = row3 + row0; // left
    m_planes[1] = row3 - row0; // right
    m_planes[2] = row3 + row1; // bottom
    m_planes[3] = row3 - row1; // top
    m_planes[4] = row3 + row2; // near
    m_planes[5] = row3 - row2; // far
    for (glm::vec4& plane : m_planes) {
        const float length = glm::length(glm::vec3(plane));
        if (length > 0.0f) plane /= length;
    }
}

bool Frustum::intersectsSphere(const glm::vec3& center, float radius) const {
    for (const glm::vec4& plane : m_planes) {
        const float distance = plane.x * center.x + plane.y * center.y + plane.z * center.z + plane.w;
        if (distance < -radius) return false;
    }
    return true;
}

} // namespace sf
