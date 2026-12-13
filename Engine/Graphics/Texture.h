#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

namespace sf {

/// CPU side RGBA8 image.
struct TextureData {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels;

    bool valid() const { return width > 0 && height > 0 && !pixels.empty(); }
};

/// Procedural texture generators. The Milestone 1 test arena ships its
/// materials as generated images so the build has no external art dependency.
namespace textures {
TextureData concrete(int size, uint32_t seed, const glm::vec3& baseColor, float tileCount,
                     float tileLineStrength);
TextureData paintedMetal(int size, uint32_t seed, const glm::vec3& baseColor);
TextureData crate(int size, uint32_t seed, const glm::vec3& baseColor);
TextureData emissive(int size, const glm::vec3& color);

/// Brick courses, with mortar lines and per-brick colour variation.
TextureData brick(int size, uint32_t seed, const glm::vec3& baseColor);
/// Wooden planks running horizontally, with grain and nail heads.
TextureData planks(int size, uint32_t seed, const glm::vec3& baseColor);
/// Corrugated sheet metal: vertical ribs with rust streaks.
TextureData corrugatedMetal(int size, uint32_t seed, const glm::vec3& baseColor);
/// Asphalt: dark, coarse aggregate, patched.
TextureData asphalt(int size, uint32_t seed, const glm::vec3& baseColor);
/// Woven sandbag fabric.
TextureData sandbag(int size, uint32_t seed, const glm::vec3& baseColor);
/// Worn gunmetal: dark steel with brushed streaks, bright wear on the high
/// points and grime in the recesses.
TextureData gunmetal(int size, uint32_t seed);
/// Painted hazard stripes, diagonal.
TextureData hazardStripes(int size, const glm::vec3& first, const glm::vec3& second);
} // namespace textures

/// Loads an image from disk (PNG/JPG/TGA) through stb_image.
TextureData loadTextureFile(const std::string& path);

/// Decodes an in-memory JPEG or PNG, used for the copies baked into the exe.
TextureData loadTextureFromMemory(const void* data, int size);

/// Loads `name` (no extension) from the asset root's Textures folder, falling
/// back to the copy baked into the executable. Returns an empty TextureData
/// only when neither exists, so a caller can keep a procedural fallback.
TextureData loadTextureAsset(const std::string& name);

/// GPU texture with mipmaps.
class Texture {
public:
    Texture() = default;
    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    bool upload(const TextureData& data, bool generateMips, bool useAnisotropy);
    void destroy();
    void bind(int unit) const;

    GLuint id() const { return m_texture; }
    bool valid() const { return m_texture != 0; }

private:
    GLuint m_texture = 0;
};

/// A stack of same-sized images sampled as one texture, so a model whose parts
/// each need their own map can still be one mesh and one draw call. Tiling and
/// filtering behave exactly as they do for a single texture.
class TextureArray {
public:
    TextureArray() = default;
    ~TextureArray();

    TextureArray(const TextureArray&) = delete;
    TextureArray& operator=(const TextureArray&) = delete;

    bool upload(const std::vector<TextureData>& layers, bool generateMips, bool useAnisotropy);
    void destroy();
    void bind(int unit) const;

    GLuint id() const { return m_texture; }
    bool valid() const { return m_texture != 0; }
    int layerCount() const { return m_layers; }

private:
    GLuint m_texture = 0;
    int m_layers = 0;
};

} // namespace sf
