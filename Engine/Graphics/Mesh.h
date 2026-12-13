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
    glm::uvec4 joints{0u};
    glm::vec4 weights{0.0f};
    /// Which layer of the material's albedo texture array this vertex samples.
    /// Only used when the material names an array; every other mesh leaves it 0.
    uint32_t layer = 0;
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

/// Accumulates many shaped pieces into a single mesh, so a detailed prop such
/// as a weapon costs one draw call instead of one per piece. Faces are given
/// flat normals computed from the geometry, which is what makes a chamfer or a
/// taper read as a different surface rather than as a smooth smear.
class MeshBuilder {
public:
    void clear();

    /// An axis aligned box of `size`, placed by `transform`.
    void addBox(const glm::mat4& transform, const glm::vec3& size, float uvTiles = 1.0f);

    /// A box whose two ends differ: `sizeBack` at +Z, `sizeFront` at -Z. This is
    /// how a stock, a grip or a magazine gets a taper instead of a slab.
    void addTaperedBox(const glm::mat4& transform, const glm::vec3& sizeBack,
                       const glm::vec3& sizeFront, float uvTiles = 1.0f);

    /// A tube along -Z, from z = 0 to z = -height, optionally tapered.
    void addCylinder(const glm::mat4& transform, float radiusBack, float radiusFront, float height,
                     int segments);

    /// A flat plate, useful for blades, guards and rails.
    void addWedge(const glm::mat4& transform, const glm::vec3& sizeBack,
                  const glm::vec3& sizeFront, float uvTiles = 1.0f);

    MeshData build() const;

    std::size_t triangleCount() const { return m_indices.size() / 3; }

private:
    void addQuad(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3,
                 const glm::vec2& uv0, const glm::vec2& uv1, const glm::vec2& uv2,
                 const glm::vec2& uv3);

    std::vector<Vertex> m_vertices;
    std::vector<uint32_t> m_indices;
};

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
