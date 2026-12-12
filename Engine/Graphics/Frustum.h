#pragma once

#include <glm/glm.hpp>

namespace sf {

/// Six plane view frustum used for coarse object culling.
class Frustum {
public:
    void fromViewProjection(const glm::mat4& viewProjection);
    bool intersectsSphere(const glm::vec3& center, float radius) const;

private:
    glm::vec4 m_planes[6];
};

} // namespace sf
