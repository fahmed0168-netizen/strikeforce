#include "Graphics/Mesh.h"

#include <cmath>

#include "Core/Log.h"

namespace sf {
namespace {

void computeBounds(MeshData& data) {
    if (data.vertices.empty()) return;
    glm::vec3 min = data.vertices.front().position;
    glm::vec3 max = min;
    for (const Vertex& vertex : data.vertices) {
        min = glm::min(min, vertex.position);
        max = glm::max(max, vertex.position);
    }
    data.boundsCenter = (min + max) * 0.5f;
    float radiusSquared = 0.0f;
    for (const Vertex& vertex : data.vertices) {
        const glm::vec3 delta = vertex.position - data.boundsCenter;
        radiusSquared = std::max(radiusSquared, glm::dot(delta, delta));
    }
    data.boundsRadius = std::sqrt(radiusSquared);
}

void addQuad(MeshData& data, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
             const glm::vec3& d, const glm::vec3& normal, const glm::vec2& uvScale) {
    const uint32_t base = static_cast<uint32_t>(data.vertices.size());
    data.vertices.push_back({a, normal, {0.0f, 0.0f}});
    data.vertices.push_back({b, normal, {uvScale.x, 0.0f}});
    data.vertices.push_back({c, normal, {uvScale.x, uvScale.y}});
    data.vertices.push_back({d, normal, {0.0f, uvScale.y}});
    data.indices.insert(data.indices.end(),
                        {base, base + 1, base + 2, base, base + 2, base + 3});
}

} // namespace

MeshData makeBoxMesh(const glm::vec3& size) {
    MeshData data;
    const glm::vec3 half = size * 0.5f;
    const glm::vec2 uvScale(1.0f, 1.0f);

    // +X
    addQuad(data, {half.x, -half.y, half.z}, {half.x, -half.y, -half.z},
            {half.x, half.y, -half.z}, {half.x, half.y, half.z}, {1, 0, 0}, uvScale);
    // -X
    addQuad(data, {-half.x, -half.y, -half.z}, {-half.x, -half.y, half.z},
            {-half.x, half.y, half.z}, {-half.x, half.y, -half.z}, {-1, 0, 0}, uvScale);
    // +Y
    addQuad(data, {-half.x, half.y, half.z}, {half.x, half.y, half.z},
            {half.x, half.y, -half.z}, {-half.x, half.y, -half.z}, {0, 1, 0}, uvScale);
    // -Y
    addQuad(data, {-half.x, -half.y, -half.z}, {half.x, -half.y, -half.z},
            {half.x, -half.y, half.z}, {-half.x, -half.y, half.z}, {0, -1, 0}, uvScale);
    // +Z
    addQuad(data, {-half.x, -half.y, half.z}, {half.x, -half.y, half.z},
            {half.x, half.y, half.z}, {-half.x, half.y, half.z}, {0, 0, 1}, uvScale);
    // -Z
    addQuad(data, {half.x, -half.y, -half.z}, {-half.x, -half.y, -half.z},
            {-half.x, half.y, -half.z}, {half.x, half.y, -half.z}, {0, 0, -1}, uvScale);

    computeBounds(data);
    return data;
}

MeshData makePlaneMesh(float size, float uvTiles) {
    MeshData data;
    const float half = size * 0.5f;
    addQuad(data, {-half, 0.0f, half}, {half, 0.0f, half}, {half, 0.0f, -half},
            {-half, 0.0f, -half}, {0, 1, 0}, {uvTiles, uvTiles});
    computeBounds(data);
    return data;
}

MeshData makeCylinderMesh(float radius, float height, int segments) {
    MeshData data;
    const float halfHeight = height * 0.5f;
    const float step = 6.2831853f / static_cast<float>(segments);
    for (int i = 0; i < segments; ++i) {
        const float angle0 = step * static_cast<float>(i);
        const float angle1 = step * static_cast<float>(i + 1);
        const glm::vec3 n0(std::cos(angle0), 0.0f, std::sin(angle0));
        const glm::vec3 n1(std::cos(angle1), 0.0f, std::sin(angle1));
        const glm::vec3 p0 = n0 * radius;
        const glm::vec3 p1 = n1 * radius;

        // Side quad, wound counter-clockwise when seen from outside the
        // cylinder so back-face culling keeps the outer surface.
        const uint32_t base = static_cast<uint32_t>(data.vertices.size());
        data.vertices.push_back({{p0.x, -halfHeight, p0.z}, n0, {static_cast<float>(i) / segments, 0.0f}});
        data.vertices.push_back({{p0.x, halfHeight, p0.z}, n0, {static_cast<float>(i) / segments, 1.0f}});
        data.vertices.push_back({{p1.x, halfHeight, p1.z}, n1, {static_cast<float>(i + 1) / segments, 1.0f}});
        data.vertices.push_back({{p1.x, -halfHeight, p1.z}, n1, {static_cast<float>(i + 1) / segments, 0.0f}});
        data.indices.insert(data.indices.end(),
                            {base, base + 1, base + 2, base, base + 2, base + 3});

        // Top cap, wound so the normal points up.
        const uint32_t topBase = static_cast<uint32_t>(data.vertices.size());
        data.vertices.push_back({{0.0f, halfHeight, 0.0f}, {0, 1, 0}, {0.5f, 0.5f}});
        data.vertices.push_back({{p1.x, halfHeight, p1.z}, {0, 1, 0}, {0.5f, 0.5f}});
        data.vertices.push_back({{p0.x, halfHeight, p0.z}, {0, 1, 0}, {0.5f, 0.5f}});
        data.indices.insert(data.indices.end(), {topBase, topBase + 1, topBase + 2});

        // Bottom cap, wound so the normal points down.
        const uint32_t bottomBase = static_cast<uint32_t>(data.vertices.size());
        data.vertices.push_back({{0.0f, -halfHeight, 0.0f}, {0, -1, 0}, {0.5f, 0.5f}});
        data.vertices.push_back({{p0.x, -halfHeight, p0.z}, {0, -1, 0}, {0.5f, 0.5f}});
        data.vertices.push_back({{p1.x, -halfHeight, p1.z}, {0, -1, 0}, {0.5f, 0.5f}});
        data.indices.insert(data.indices.end(), {bottomBase, bottomBase + 1, bottomBase + 2});
    }
    computeBounds(data);
    return data;
}

Mesh::~Mesh() { destroy(); }

bool Mesh::upload(const MeshData& data) {
    destroy();
    if (data.vertices.empty() || data.indices.empty()) {
        SF_ERROR("Refusing to upload an empty mesh");
        return false;
    }
    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glGenBuffers(1, &m_ebo);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(data.vertices.size() * sizeof(Vertex)),
                 data.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint32_t)),
                 data.indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, uv)));
    glBindVertexArray(0);

    m_indexCount = static_cast<GLuint>(data.indices.size());
    return true;
}

void Mesh::destroy() {
    if (m_ebo) glDeleteBuffers(1, &m_ebo);
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    m_vao = m_vbo = m_ebo = 0;
    m_indexCount = 0;
}

void Mesh::draw() const {
    if (m_vao == 0) return;
    glBindVertexArray(m_vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_indexCount), GL_UNSIGNED_INT, nullptr);
}

} // namespace sf
