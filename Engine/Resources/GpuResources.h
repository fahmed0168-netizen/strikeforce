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
    uint32_t addTextureArray(const std::vector<TextureData>& layers, bool useAnisotropy);

    const Mesh& mesh(uint32_t index) const;
    /// The CPU-side data a mesh was built from, kept so static geometry can be
    /// merged into fewer meshes after the scene has been assembled.
    const MeshData& meshSource(uint32_t index) const;
    const Texture& texture(uint32_t index) const;
    const TextureArray& textureArray(uint32_t index) const;
    size_t meshCount() const { return m_meshes.size(); }
    size_t textureCount() const { return m_textures.size(); }
    void clear();

private:
    std::vector<std::unique_ptr<Mesh>> m_meshes;
    std::vector<MeshData> m_meshSources;
    std::vector<std::unique_ptr<Texture>> m_textures;
    std::vector<std::unique_ptr<TextureArray>> m_textureArrays;
};

} // namespace sf
