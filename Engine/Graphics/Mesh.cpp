#include "Graphics/Mesh.h"

#include <algorithm>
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
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 4, GL_UNSIGNED_INT, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, joints)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, weights)));
    glEnableVertexAttribArray(5);
    glVertexAttribIPointer(5, 1, GL_UNSIGNED_INT, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, layer)));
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


void MeshBuilder::clear() {
    m_vertices.clear();
    m_indices.clear();
}

void MeshBuilder::addQuad(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2,
                          const glm::vec3& p3, const glm::vec2& uv0, const glm::vec2& uv1,
                          const glm::vec2& uv2, const glm::vec2& uv3) {
    glm::vec3 normal = glm::cross(p1 - p0, p2 - p0);
    if (glm::length(normal) < 1e-9f) {
        normal = glm::cross(p2 - p0, p3 - p0);
    }
    normal = glm::length(normal) > 1e-9f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);

    const uint32_t base = static_cast<uint32_t>(m_vertices.size());
    m_vertices.push_back({p0, normal, uv0});
    m_vertices.push_back({p1, normal, uv1});
    m_vertices.push_back({p2, normal, uv2});
    m_vertices.push_back({p3, normal, uv3});
    m_indices.push_back(base + 0);
    m_indices.push_back(base + 1);
    m_indices.push_back(base + 2);
    m_indices.push_back(base + 0);
    m_indices.push_back(base + 2);
    m_indices.push_back(base + 3);
}

void MeshBuilder::addBox(const glm::mat4& transform, const glm::vec3& size, float uvTiles) {
    addTaperedBox(transform, size, size, uvTiles);
}

void MeshBuilder::addWedge(const glm::mat4& transform, const glm::vec3& sizeBack,
                           const glm::vec3& sizeFront, float uvTiles) {
    addTaperedBox(transform, sizeBack, sizeFront, uvTiles);
}

void MeshBuilder::addTaperedBox(const glm::mat4& transform, const glm::vec3& sizeBack,
                                const glm::vec3& sizeFront, float uvTiles) {
    const glm::vec3 backHalf = sizeBack * 0.5f;
    const glm::vec3 frontHalf = sizeFront * 0.5f;
    // Corner order: -x -y, +x -y, +x +y, -x +y, back then front.
    const glm::vec3 corners[8] = {
        {-backHalf.x, -backHalf.y, backHalf.z},  {backHalf.x, -backHalf.y, backHalf.z},
        {backHalf.x, backHalf.y, backHalf.z},    {-backHalf.x, backHalf.y, backHalf.z},
        {-frontHalf.x, -frontHalf.y, -frontHalf.z}, {frontHalf.x, -frontHalf.y, -frontHalf.z},
        {frontHalf.x, frontHalf.y, -frontHalf.z},   {-frontHalf.x, frontHalf.y, -frontHalf.z}};
    glm::vec3 placed[8];
    for (int i = 0; i < 8; ++i) {
        placed[i] = glm::vec3(transform * glm::vec4(corners[i], 1.0f));
    }

    const float uz = uvTiles * std::max(0.05f, sizeBack.z);
    const float ux = uvTiles * std::max(0.05f, sizeBack.x);
    const float uy = uvTiles * std::max(0.05f, sizeBack.y);
    const glm::vec2 uv00(0.0f, 0.0f);

    // +Z back cap.
    addQuad(placed[0], placed[1], placed[2], placed[3], uv00, {ux, 0.0f}, {ux, uy}, {0.0f, uy});
    // -Z front cap.
    addQuad(placed[5], placed[4], placed[7], placed[6], uv00, {ux, 0.0f}, {ux, uy}, {0.0f, uy});
    // -Y bottom, +Y top.
    addQuad(placed[4], placed[5], placed[1], placed[0], uv00, {ux, 0.0f}, {ux, uz}, {0.0f, uz});
    addQuad(placed[3], placed[2], placed[6], placed[7], uv00, {ux, 0.0f}, {ux, uz}, {0.0f, uz});
    // -X left, +X right.
    addQuad(placed[0], placed[3], placed[7], placed[4], uv00, {uz, 0.0f}, {uz, uy}, {0.0f, uy});
    addQuad(placed[1], placed[5], placed[6], placed[2], uv00, {uz, 0.0f}, {uz, uy}, {0.0f, uy});
}

void MeshBuilder::addCylinder(const glm::mat4& transform, float radiusBack, float radiusFront,
                              float height, int segments) {
    const int count = std::max(3, segments);
    std::vector<glm::vec3> backRing;
    std::vector<glm::vec3> frontRing;
    backRing.reserve(static_cast<size_t>(count));
    frontRing.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const float angle = static_cast<float>(i) / static_cast<float>(count) * 2.0f * 3.14159265f;
        const float cx = std::cos(angle);
        const float cy = std::sin(angle);
        backRing.push_back(glm::vec3(transform * glm::vec4(cx * radiusBack, cy * radiusBack, 0.0f, 1.0f)));
        frontRing.push_back(glm::vec3(
            transform * glm::vec4(cx * radiusFront, cy * radiusFront, -height, 1.0f)));
    }
    const float circumference = 6.28318f * std::max(radiusBack, radiusFront);
    for (int i = 0; i < count; ++i) {
        const int next = (i + 1) % count;
        const float u0 = static_cast<float>(i) / static_cast<float>(count) * circumference;
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(count) * circumference;
        addQuad(backRing[i], frontRing[i], frontRing[next], backRing[next], {u0, 0.0f},
                {u0, height}, {u1, height}, {u1, 0.0f});
    }
    // Caps, as fans from the centre.
    const glm::vec3 backCentre(transform * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    const glm::vec3 frontCentre(transform * glm::vec4(0.0f, 0.0f, -height, 1.0f));
    for (int i = 0; i < count; ++i) {
        const int next = (i + 1) % count;
        addQuad(backCentre, backRing[i], backRing[next], backRing[next],
                {0.5f, 0.5f}, {0.5f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f});
        addQuad(frontCentre, frontRing[next], frontRing[i], frontRing[i],
                {0.5f, 0.5f}, {0.5f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f});
    }
}

MeshData MeshBuilder::build() const {
    MeshData data;
    data.vertices = m_vertices;
    data.indices = m_indices;
    if (!m_vertices.empty()) {
        glm::vec3 minimum = m_vertices[0].position;
        glm::vec3 maximum = m_vertices[0].position;
        for (const Vertex& vertex : m_vertices) {
            minimum = glm::min(minimum, vertex.position);
            maximum = glm::max(maximum, vertex.position);
        }
        data.boundsCenter = (minimum + maximum) * 0.5f;
        data.boundsRadius = glm::length(maximum - data.boundsCenter);
    }
    return data;
}

} // namespace sf
