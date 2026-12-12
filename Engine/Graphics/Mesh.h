#pragma once

#include <cstdint>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

namespace sf {

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
};

/// CPU side mesh data with a bounding sphere used for culling.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    glm::vec3 boundsCenter{0.0f};
    float boundsRadius = 0.0f;
};

MeshData makeBoxMesh(const glm::vec3& size);
MeshData makePlaneMesh(float size, float uvTiles);
MeshData makeCylinderMesh(float radius, float height, int segments);

/// GPU side mesh: one VAO with position/normal/uv interleaved and an index buffer.
class Mesh {
public:
    Mesh() = default;
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    bool upload(const MeshData& data);
    void destroy();
    void draw() const;

    GLuint indexCount() const { return m_indexCount; }
    bool valid() const { return m_vao != 0; }

private:
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_ebo = 0;
    GLuint m_indexCount = 0;
};

} // namespace sf
