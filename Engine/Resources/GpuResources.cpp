#include "Resources/GpuResources.h"

#include "Core/Log.h"

namespace sf {

GpuResources::~GpuResources() { clear(); }

uint32_t GpuResources::addMesh(const MeshData& data) {
    auto mesh = std::make_unique<Mesh>();
    if (!mesh->upload(data)) {
        SF_ERROR("Failed to upload mesh");
    }
    m_meshes.push_back(std::move(mesh));
    m_meshSources.push_back(data);
    return static_cast<uint32_t>(m_meshes.size() - 1);
}

uint32_t GpuResources::addTexture(const TextureData& data, bool useAnisotropy) {
    auto texture = std::make_unique<Texture>();
    if (!texture->upload(data, true, useAnisotropy)) {
        SF_ERROR("Failed to upload texture");
    }
    m_textures.push_back(std::move(texture));
    return static_cast<uint32_t>(m_textures.size() - 1);
}

uint32_t GpuResources::addTextureArray(const std::vector<TextureData>& layers, bool useAnisotropy) {
    auto array = std::make_unique<TextureArray>();
    if (!array->upload(layers, true, useAnisotropy)) SF_ERROR("Failed to upload texture array");
    m_textureArrays.push_back(std::move(array));
    return static_cast<uint32_t>(m_textureArrays.size() - 1);
}

const TextureArray& GpuResources::textureArray(uint32_t index) const {
    static const TextureArray empty;
    return index < m_textureArrays.size() ? *m_textureArrays[index] : empty;
}

const Mesh& GpuResources::mesh(uint32_t index) const {
    static const Mesh empty;
    return index < m_meshes.size() ? *m_meshes[index] : empty;
}

const MeshData& GpuResources::meshSource(uint32_t index) const {
    static const MeshData empty;
    return index < m_meshSources.size() ? m_meshSources[index] : empty;
}

const Texture& GpuResources::texture(uint32_t index) const {
    static const Texture empty;
    return index < m_textures.size() ? *m_textures[index] : empty;
}

void GpuResources::clear() {
    m_meshes.clear();
    m_meshSources.clear();
    m_textures.clear();
    m_textureArrays.clear();
}

} // namespace sf
