#include "Graphics/Texture.h"

#include "Core/FileSystem.h"
#include "Resources/BuiltinAssets.h"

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

TextureData loadTextureFromMemory(const void* data, int size) {
    TextureData texture;
    int width = 0, height = 0, channels = 0;
    stbi_set_flip_vertically_on_load(0);
    unsigned char* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(data), size, &width,
                                                  &height, &channels, 4);
    if (!pixels) {
        SF_WARN("Could not decode a baked texture: %s", stbi_failure_reason());
        return texture;
    }
    texture.width = width;
    texture.height = height;
    texture.pixels.assign(pixels,
                          pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    stbi_image_free(pixels);
    return texture;
}

TextureData loadTextureAsset(const std::string& name) {
    const std::string path = fsutil::joinPath(
        fsutil::joinPath(fsutil::assetRoot(), "Textures"), name + ".jpg");
    TextureData texture = loadTextureFile(path);
    if (texture.valid()) return texture;

    for (int index = 0; index < builtin::textureCount(); ++index) {
        const char* baked = builtin::textureName(index);
        if (baked == nullptr || name != baked) continue;
        return loadTextureFromMemory(builtin::textureData(index), builtin::textureSize(index));
    }
    return texture;
}

Texture::~Texture() { destroy(); }

TextureArray::~TextureArray() { destroy(); }

bool TextureArray::upload(const std::vector<TextureData>& layers, bool generateMips, bool useAnisotropy) {
    destroy();
    if (layers.empty()) {
        SF_ERROR("Refusing to upload an empty texture array");
        return false;
    }
    const int width = layers.front().width, height = layers.front().height;
    std::vector<unsigned char> stacked;
    stacked.reserve(layers.size() * std::size_t(width) * std::size_t(height) * 4u);
    for (const TextureData& layer : layers) {
        if (!layer.valid() || layer.width != width || layer.height != height) {
            SF_ERROR("Texture array layers must all be the same size");
            return false;
        }
        stacked.insert(stacked.end(), layer.pixels.begin(), layer.pixels.end());
    }
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, m_texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, width, height, GLsizei(layers.size()), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, stacked.data());
    if (generateMips) {
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    } else {
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // The character's UVs tile well past one, so every layer has to repeat.
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if (useAnisotropy) {
        GLfloat maximum = 1.0f;
        glGetFloatv(kMaxAnisotropyQuery, &maximum);
        if (maximum > 1.0f)
            glTexParameterf(GL_TEXTURE_2D_ARRAY, kMaxAnisotropyToken, std::min(maximum, 4.0f));
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    m_layers = int(layers.size());
    return true;
}

void TextureArray::destroy() {
    if (m_texture) glDeleteTextures(1, &m_texture);
    m_texture = 0;
    m_layers = 0;
}

void TextureArray::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D_ARRAY, m_texture);
}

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


namespace {

float hashCell(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

} // namespace

namespace textures {

TextureData brick(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    const float rows = 8.0f;
    const float columns = 4.0f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float row = v * rows;
            const int rowIndex = static_cast<int>(row);
            // Every other course is offset by half a brick.
            const float offset = (rowIndex % 2 == 0) ? 0.0f : 0.5f;
            const float column = (u + offset / columns) * columns;
            const int columnIndex = static_cast<int>(column);

            const float mortarX = std::fabs(std::fmod(column, 1.0f) - 0.5f) * 2.0f;
            const float mortarY = std::fabs(std::fmod(row, 1.0f) - 0.5f) * 2.0f;
            const float mortar = std::max(mortarX, mortarY);
            const float isMortar = std::clamp((mortar - 0.80f) / 0.20f, 0.0f, 1.0f);

            const float grain = fbm(u * 90.0f, v * 90.0f, seed + 7u, 3);
            const float shade = 0.75f + grain * 0.35f;
            // Each brick a slightly different colour, as real bricks are.
            const float brickVariation =
                0.86f + 0.28f * hashCell(columnIndex, rowIndex, seed);
            glm::vec3 colour = baseColor * shade * brickVariation;
            const glm::vec3 mortarColour(0.40f, 0.395f, 0.375f);
            colour = colour * (1.0f - isMortar) + mortarColour * (0.9f + grain * 0.2f) * isMortar;

            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData planks(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    const float plankRows = 6.0f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float row = v * plankRows;
            const int rowIndex = static_cast<int>(row);
            const float within = std::fmod(row, 1.0f);
            // Long grain along the plank, ring streaks across it.
            const float grain = fbm(u * 6.0f + static_cast<float>(rowIndex) * 3.1f, within * 26.0f,
                                    seed + static_cast<uint32_t>(rowIndex) * 17u, 4);
            const float rings = std::sin((within * 9.0f + grain * 3.0f) * 3.14159f) * 0.5f + 0.5f;
            float shade = 0.72f + grain * 0.34f + rings * 0.10f;
            // Dark seam between planks.
            const float seam = std::clamp((std::fabs(within - 0.5f) * 2.0f - 0.94f) / 0.06f, 0.0f, 1.0f);
            shade *= (1.0f - seam * 0.6f);
            const float plankTone = 0.88f + 0.24f * hashCell(0, rowIndex, seed);
            const glm::vec3 colour = baseColor * shade * plankTone;
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData corrugatedMetal(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    const float ribs = 10.0f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            // A rib is a lit and shaded pair of bands, which is what sells the
            // corrugation without any geometry.
            const float rib = std::sin(u * ribs * 2.0f * 3.14159f);
            const float ribShade = 0.78f + rib * 0.22f;
            const float grime = fbm(u * 12.0f, v * 5.0f, seed, 4);
            const float rust = std::clamp(fbm(u * 26.0f, v * 26.0f, seed + 5u, 3) - 0.62f, 0.0f, 1.0f) * 2.4f;
            glm::vec3 colour = baseColor * ribShade * (0.80f + grime * 0.34f);
            const glm::vec3 rustColour(0.42f, 0.22f, 0.12f);
            colour = colour * (1.0f - rust) + rustColour * rust;
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData asphalt(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            // Aggregate: many tiny cells, each a slightly different stone.
            // Aggregate from overlapping noise, not a grid of cells, so no
            // repeating tile pattern shows on a large floor.
            const float cell = fbm(u * 260.0f, v * 260.0f, seed, 2) * 0.6f +
                               fbm(u * 90.0f, v * 90.0f, seed + 9u, 2) * 0.4f;
            const float speckle = hashCell(x, y, seed + 13u);
            const float patch = fbm(u * 5.0f, v * 5.0f, seed + 3u, 4);
            float shade = 0.58f + cell * 0.30f + patch * 0.46f;
            if (speckle > 0.965f) shade += 0.35f;   // a bright stone
            if (speckle < 0.02f) shade -= 0.18f;    // a dark stone
            const glm::vec3 colour = baseColor * shade;
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData sandbag(int size, uint32_t seed, const glm::vec3& baseColor) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            // Woven weave plus a bulge per bag, which reads as fabric.
            const float weave = (std::sin(u * 220.0f * 3.14159f) * std::sin(v * 220.0f * 3.14159f)) * 0.5f + 0.5f;
            const float bulge = std::sin(v * 4.0f * 3.14159f) * 0.12f;
            const float dirt = fbm(u * 18.0f, v * 18.0f, seed, 3);
            const float shade = 0.72f + weave * 0.10f + bulge + dirt * 0.26f;
            const glm::vec3 colour = baseColor * shade;
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}


TextureData gunmetal(int size, uint32_t seed) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            // Brushed streaks running along the part, plus blotches of wear.
            const float brushed = fbm(u * 220.0f, v * 6.0f, seed, 3);
            const float blotch = fbm(u * 9.0f, v * 9.0f, seed + 41u, 4);
            const float pits = fbm(u * 70.0f, v * 70.0f, seed + 77u, 2);
            // Steel is dark, and only the worn patches are bright. These values
            // are sRGB, and the renderer decodes them to linear before lighting:
            // a base of 0.46 lands near 0.09 linear, which is a dark steel that
            // still reads as a solid object under the weapon's key light.
            float shade = 0.70f + brushed * 0.10f + blotch * 0.13f + pits * 0.06f;
            const float worn = std::clamp((blotch - 0.58f) * 3.2f, 0.0f, 1.0f);
            shade += worn * 0.26f;
            // Faint warm grime in the pits, so it is not a flat grey.
            glm::vec3 colour(0.27f, 0.275f, 0.29f);
            colour *= shade;
            const glm::vec3 grime(0.52f, 0.44f, 0.36f);
            colour = colour * (1.0f - worn * 0.35f) + grime * (worn * 0.10f);
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

TextureData hazardStripes(int size, const glm::vec3& first, const glm::vec3& second) {
    TextureData data;
    data.width = size;
    data.height = size;
    data.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float stripe = std::fmod((u + v) * 6.0f, 1.0f);
            const float wear = fbm(u * 40.0f, v * 40.0f, 991u, 3);
            const glm::vec3 colour = (stripe < 0.5f ? first : second) * (0.80f + wear * 0.30f);
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x)) * 4u;
            data.pixels[index + 0] = toByte(colour.r);
            data.pixels[index + 1] = toByte(colour.g);
            data.pixels[index + 2] = toByte(colour.b);
            data.pixels[index + 3] = 255;
        }
    }
    return data;
}

} // namespace textures

} // namespace sf
