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
} // namespace textures

/// Loads an image from disk (PNG/JPG/TGA) through stb_image.
TextureData loadTextureFile(const std::string& path);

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

} // namespace sf
