#pragma once

#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "Graphics/Camera.h"
#include "Graphics/Shader.h"

namespace sf {

/// Dynamic unlit line batch used for tracers, impact marks and debug geometry.
class LineRenderer {
public:
    bool init(std::string* error);
    void shutdown();

    void beginFrame();
    void addLine(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color);
    /// Adds a small 3D cross at a surface point, aligned to the surface normal.
    void addCross(const glm::vec3& point, const glm::vec3& normal, float size,
                  const glm::vec4& color);
    void render(const Camera& camera);

    size_t lineCount() const { return m_vertices.size() / 2; }

private:
    struct Vertex {
        glm::vec3 position;
        glm::vec4 color;
    };

    ShaderProgram m_program;
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    std::vector<Vertex> m_vertices;
    size_t m_capacity = 0;
};

} // namespace sf
