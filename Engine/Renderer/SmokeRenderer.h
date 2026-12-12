#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "Graphics/Camera.h"
#include "Graphics/Shader.h"

namespace sf {

/// Soft camera-facing puffs for smoke clouds and flash bursts. Everything for a
/// frame goes out in one draw call, sorted back to front, and the puff shape is
/// generated in code so the release build carries no extra image file.
class SmokeRenderer {
public:
    bool init(std::string* error);
    void shutdown();

    void beginFrame();
    /// One puff at a world position. size is the quad's world width, color.a the
    /// peak opacity at the middle of the puff.
    void addPuff(const glm::vec3& center, float size, const glm::vec4& color);
    void render(const Camera& camera);

    std::size_t puffCount() const { return m_puffs.size(); }

private:
    struct Puff {
        glm::vec3 center{0.0f};
        float size = 1.0f;
        glm::vec4 color{1.0f};
    };

    struct Vertex {
        glm::vec3 position;
        glm::vec2 uv;
        glm::vec4 color;
    };

    ShaderProgram m_program;
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_texture = 0;
    std::size_t m_capacity = 0;
    std::vector<Puff> m_puffs;
    std::vector<Vertex> m_vertices;
};

} // namespace sf
