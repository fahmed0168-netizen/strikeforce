#include "Renderer/SmokeRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Core/Log.h"

namespace sf {
namespace {

constexpr int kPuffTextureSize = 128;

float valueNoise(int x, int y, int seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(y) * 668265263u +
                      static_cast<std::uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
}

float smoothNoise(float x, float y, int seed) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sy = fy * fy * (3.0f - 2.0f * fy);
    const float a = valueNoise(ix, iy, seed);
    const float b = valueNoise(ix + 1, iy, seed);
    const float c = valueNoise(ix, iy + 1, seed);
    const float d = valueNoise(ix + 1, iy + 1, seed);
    const float top = a + (b - a) * sx;
    const float bottom = c + (d - c) * sx;
    return top + (bottom - top) * sy;
}

/// A round puff of layered noise. The alpha comes from the noise times a radial
/// falloff, so the quad's edge is invisible and puffs stack into a volume
/// instead of reading as flat discs.
std::vector<unsigned char> buildPuffTexture() {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(kPuffTextureSize) *
                                          kPuffTextureSize * 4,
                                      0);
    const float half = static_cast<float>(kPuffTextureSize) * 0.5f;
    for (int y = 0; y < kPuffTextureSize; ++y) {
        for (int x = 0; x < kPuffTextureSize; ++x) {
            const float nx = (static_cast<float>(x) + 0.5f - half) / half;
            const float ny = (static_cast<float>(y) + 0.5f - half) / half;
            const float radius = std::sqrt(nx * nx + ny * ny);
            // Solid through the middle and soft only at the rim. A puff that
            // fades from its centre never stacks up to more than a haze, which
            // is what makes smoke you can see straight through.
            const float rim = std::clamp((radius - 0.55f) / 0.45f, 0.0f, 1.0f);
            const float solid = 1.0f - rim * rim * (3.0f - 2.0f * rim);
            float noise = 0.0f;
            noise += smoothNoise(nx * 3.1f + 8.0f, ny * 3.1f + 3.0f, 11) * 0.55f;
            noise += smoothNoise(nx * 6.7f + 21.0f, ny * 6.7f + 5.0f, 29) * 0.30f;
            noise += smoothNoise(nx * 13.3f + 4.0f, ny * 13.3f + 17.0f, 47) * 0.15f;
            const float alpha = std::clamp(solid * (0.80f + noise * 0.30f), 0.0f, 1.0f);
            const std::size_t index =
                (static_cast<std::size_t>(y) * kPuffTextureSize + static_cast<std::size_t>(x)) * 4;
            pixels[index + 0] = static_cast<unsigned char>(255.0f * alpha);
            pixels[index + 1] = static_cast<unsigned char>(255.0f * alpha);
            pixels[index + 2] = static_cast<unsigned char>(255.0f * alpha);
            pixels[index + 3] = 255;
        }
    }
    return pixels;
}

} // namespace

bool SmokeRenderer::init(std::string* error) {
    if (!ShaderLibrary::load("smoke", m_program, error)) return false;

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(offsetof(Vertex, color)));
    glBindVertexArray(0);

    const std::vector<unsigned char> pixels = buildPuffTexture();
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kPuffTextureSize, kPuffTextureSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_puffs.reserve(512);
    m_vertices.reserve(2048);
    return true;
}

void SmokeRenderer::shutdown() {
    m_program.destroy();
    if (m_texture) glDeleteTextures(1, &m_texture);
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    m_texture = m_vao = m_vbo = 0;
}

void SmokeRenderer::beginFrame() {
    m_puffs.clear();
    m_vertices.clear();
}

void SmokeRenderer::addPuff(const glm::vec3& center, float size, const glm::vec4& color) {
    if (size <= 0.0f || color.a <= 0.0f) return;
    m_puffs.push_back({center, size, color});
}

void SmokeRenderer::render(const Camera& camera) {
    if (m_puffs.empty()) return;

    const glm::vec3 eye = camera.position();
    std::sort(m_puffs.begin(), m_puffs.end(), [&eye](const Puff& a, const Puff& b) {
        const float da = glm::dot(a.center - eye, a.center - eye);
        const float db = glm::dot(b.center - eye, b.center - eye);
        return da > db;
    });

    const glm::vec3 right = camera.right();
    const glm::vec3 up = camera.up();
    m_vertices.clear();
    m_vertices.reserve(m_puffs.size() * 6);
    for (const Puff& puff : m_puffs) {
        const glm::vec3 r = right * (puff.size * 0.5f);
        const glm::vec3 u = up * (puff.size * 0.5f);
        const glm::vec3 corners[4] = {puff.center - r - u, puff.center + r - u,
                                      puff.center + r + u, puff.center - r + u};
        const glm::vec2 uvs[4] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
        for (int index : {0, 1, 2, 0, 2, 3}) {
            m_vertices.push_back({corners[index], uvs[index], puff.color});
        }
    }

    m_program.use();
    m_program.setMat4("u_viewProj", camera.projectionMatrix() * camera.viewMatrix());
    m_program.setInt("u_texture", 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // Smoke writes no depth: puffs blend into each other instead of the nearest
    // one punching a hole in the cloud, and it still hides behind walls.
    glDepthMask(GL_FALSE);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    const std::size_t bytes = m_vertices.size() * sizeof(Vertex);
    if (bytes > m_capacity) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), m_vertices.data(),
                     GL_STREAM_DRAW);
        m_capacity = bytes;
    } else {
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), m_vertices.data());
    }
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindTexture(GL_TEXTURE_2D, 0);
}

} // namespace sf
