#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Graphics/Mesh.h"
#include "Graphics/Texture.h"

namespace sf {

/// Owns every GPU mesh and texture the scene refers to by index.
class GpuResources {
public:
    GpuResources() = default;
    ~GpuResources();

    GpuResources(const GpuResources&) = delete;
    GpuResources& operator=(const GpuResources&) = delete;

    uint32_t addMesh(const MeshData& data);
    uint32_t addTexture(const TextureData& data, bool useAnisotropy);

    const Mesh& mesh(uint32_t index) const;
    const Texture& texture(uint32_t index) const;
    size_t meshCount() const { return m_meshes.size(); }
    size_t textureCount() const { return m_textures.size(); }
    void clear();

private:
    std::vector<std::unique_ptr<Mesh>> m_meshes;
    std::vector<std::unique_ptr<Texture>> m_textures;
};

} // namespace sf
