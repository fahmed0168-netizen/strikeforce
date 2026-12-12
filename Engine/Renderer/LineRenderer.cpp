#include "Renderer/LineRenderer.h"

#include <cmath>

#include "Core/Log.h"

namespace sf {

bool LineRenderer::init(std::string* error) {
    if (!ShaderLibrary::load("line", m_program, error)) return false;

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, color)));
    glBindVertexArray(0);
    m_vertices.reserve(4096);
    return true;
}

void LineRenderer::shutdown() {
    m_program.destroy();
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    m_vao = m_vbo = 0;
}

void LineRenderer::beginFrame() { m_vertices.clear(); }

void LineRenderer::addLine(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color) {
    m_vertices.push_back({from, color});
    m_vertices.push_back({to, color});
}

void LineRenderer::addCross(const glm::vec3& point, const glm::vec3& normal, float size,
                            const glm::vec4& color) {
    const glm::vec3 up = std::fabs(normal.y) > 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f)
                                                    : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 tangent = glm::normalize(glm::cross(up, normal));
    const glm::vec3 bitangent = glm::normalize(glm::cross(normal, tangent));
    const glm::vec3 offset = point + normal * 0.01f;
    addLine(offset - tangent * size, offset + tangent * size, color);
    addLine(offset - bitangent * size, offset + bitangent * size, color);
}

void LineRenderer::render(const Camera& camera) {
    if (m_vertices.empty()) return;

    m_program.use();
    m_program.setMat4("u_viewProj", camera.projectionMatrix() * camera.viewMatrix());

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    const size_t bytes = m_vertices.size() * sizeof(Vertex);
    if (bytes > m_capacity) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), m_vertices.data(),
                     GL_STREAM_DRAW);
        m_capacity = bytes;
    } else {
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), m_vertices.data());
    }
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(m_vertices.size()));
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

} // namespace sf
