#include "Graphics/Texture.h"

#include <algorithm>
#include <cmath>

#include "Core/Log.h"
#include "stb_image.h"

namespace sf {
namespace {

constexpr GLfloat kMaxAnisotropyToken = 0x84FF; // GL_TEXTURE_MAX_ANISOTROPY_EXT
constexpr GLfloat kMaxAnisotropyQuery = 0x84FF; // GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT

uint32_t hash2D(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float valueNoise(float x, float y, uint32_t seed) {
    const int xi = static_cast<int>(std::floor(x));
    const int yi = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sy = fy * fy * (3.0f - 2.0f * fy);

    auto at = [&](int ix, int iy) {
        return static_cast<float>(hash2D(ix, iy, seed) & 0xFFFFu) / 65535.0f;
    };
    const float n00 = at(xi, yi);
    const float n10 = at(xi + 1, yi);
    const float n01 = at(xi, yi + 1);
    const float n11 = at(xi + 1, yi + 1);
    const float nx0 = n00 + (n10 - n00) * sx;
    const float nx1 = n01 + (n11 - n01) * sx;
    return nx0 + (nx1 - nx0) * sy;
}

float fbm(float x, float y, uint32_t seed, int octaves) {
    float sum = 0.0f;
    float amplitude = 0.5f;
    float frequency = 1.0f;
    float normalizer = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * valueNoise(x * frequency, y * frequency, seed + static_cast<uint32_t>(i) * 977u);
        normalizer += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return normalizer > 0.0f ? sum / normalizer : 0.0f;
}

unsigned char toByte(float value) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    return static_cast<unsigned char>(clamped * 255.0f + 0.5f);
}

} // namespace

namespace textures {

TextureData concrete(int size, uint32_t seed, const glm::vec3& baseColor, float tileCount,
                     float tileLineStrength) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float coarse = fbm(u * 8.0f, v * 8.0f, seed, 4);
            const float fine = fbm(u * 64.0f, v * 64.0f, seed + 31u, 3);
            float shade = 0.78f + coarse * 0.30f + fine * 0.14f;

            // Tile seams: two lines per axis, softly antialiased.
            float seam = 0.0f;
            if (tileCount > 0.0f) {
                const float tx = std::fabs(std::fmod(u * tileCount, 1.0f) - 0.5f) * 2.0f;
                const float ty = std::fabs(std::fmod(v * tileCount, 1.0f) - 0.5f) * 2.0f;
                const float edge = std::max(tx, ty);
                seam = std::clamp((edge - 0.96f) / 0.04f, 0.0f, 1.0f) * tileLineStrength;
            }
            shade *= (1.0f - seam * 0.55f);

            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(baseColor.r * shade);
            data.pixels[index + 1] = toByte(baseColor.g * shade);
            data.pixels[index + 2] = toByte(baseColor.b * shade);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData paintedMetal(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float grain = fbm(u * 220.0f, v * 12.0f, seed, 3);
            const float blotch = fbm(u * 6.0f, v * 6.0f, seed + 7u, 4);
            float shade = 0.80f + grain * 0.16f + blotch * 0.20f;

            // Panel border and rivet dots.
            const float border = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            if (border < 0.012f) shade *= 0.55f;
            const float rivetU = std::fabs(std::fmod(u * 4.0f, 1.0f) - 0.5f);
            const float rivetV = std::fabs(std::fmod(v * 4.0f, 1.0f) - 0.5f);
            if (rivetU > 0.40f && rivetV > 0.40f) shade *= 1.22f;

            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(baseColor.r * shade);
            data.pixels[index + 1] = toByte(baseColor.g * shade);
            data.pixels[index + 2] = toByte(baseColor.b * shade);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData crate(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float planks = 6.0f;
            const float plankIndex = std::floor(v * planks);
            const float plankShade = 0.85f + 0.15f * (static_cast<float>(hash2D(0, static_cast<int>(plankIndex), seed) & 0xFFu) / 255.0f);
            const float grain = fbm(u * 30.0f + plankIndex * 5.0f, v * 120.0f, seed + 3u, 3);
            float shade = plankShade * (0.80f + grain * 0.32f);

            const float plankEdge = std::fabs(std::fmod(v * planks, 1.0f) - 0.5f) * 2.0f;
            if (plankEdge > 0.94f) shade *= 0.5f;

            // Metal frame around the crate face.
            const float border = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            if (border < 0.06f) shade *= 0.62f;

            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(baseColor.r * shade);
            data.pixels[index + 1] = toByte(baseColor.g * shade);
            data.pixels[index + 2] = toByte(baseColor.b * shade);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData emissive(int size, const glm::vec3& color) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size) - 0.5f;
            const float v = static_cast<float>(y) / static_cast<float>(size) - 0.5f;
            const float falloff = std::clamp(1.0f - std::sqrt(u * u + v * v) * 1.8f, 0.0f, 1.0f);
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(color.r * falloff);
            data.pixels[index + 1] = toByte(color.g * falloff);
            data.pixels[index + 2] = toByte(color.b * falloff);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

} // namespace textures

TextureData loadTextureFile(const std::string& path) {
    TextureData data;
    int width = 0, height = 0, channels = 0;
    stbi_set_flip_vertically_on_load(0);
    unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!pixels) {
        SF_WARN("Could not load texture '%s': %s", path.c_str(), stbi_failure_reason());
        return data;
    }
    data.width = width;
    data.height = height;
    data.pixels.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    stbi_image_free(pixels);
    return data;
}

Texture::~Texture() { destroy(); }

bool Texture::upload(const TextureData& data, bool generateMips, bool useAnisotropy) {
    destroy();
    if (!data.valid()) {
        SF_ERROR("Refusing to upload an empty texture");
        return false;
    }
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, data.width, data.height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, data.pixels.data());
    if (generateMips) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    if (useAnisotropy) {
        GLfloat maximum = 1.0f;
        glGetFloatv(kMaxAnisotropyQuery, &maximum);
        if (maximum > 1.0f) {
            glTexParameterf(GL_TEXTURE_2D, kMaxAnisotropyToken, std::min(maximum, 4.0f));
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return true;
}

void Texture::destroy() {
    if (m_texture) {
        glDeleteTextures(1, &m_texture);
        m_texture = 0;
    }
}

void Texture::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, m_texture);
}

} // namespace sf
