#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace sf {

using EntityId = uint32_t;
constexpr EntityId kInvalidEntity = 0xFFFFFFFFu;

struct Transform {
    glm::vec3 position{0.0f};
    glm::vec3 rotationDegrees{0.0f};
    glm::vec3 scale{1.0f};

    glm::mat4 matrix() const;
};

/// Component describing how an entity is drawn.
struct MeshRenderer {
    uint32_t mesh = 0;
    uint32_t material = 0;
    bool castsShadow = true;
    bool visible = true;
};

struct Material {
    uint32_t albedoTexture = 0;
    /// When set, the albedo comes from this texture array instead, sampled by the
    /// per-vertex layer index. This is how a model with one map per part stays a
    /// single mesh and a single draw.
    uint32_t albedoArray = 0;
    /// Tangent-space normal map (OpenGL convention, +Y up). 0 means none.
    uint32_t normalTexture = 0;
    /// Roughness map, sampled in the red channel. 0 means use the scalar.
    uint32_t roughnessTexture = 0;
    float normalStrength = 1.0f;
    glm::vec3 tint{1.0f};
    float roughness = 0.65f;
    float specular = 0.25f;
    float uvScale = 1.0f;
    /// Strength of the relief derived from the albedo's own detail. Zero means
    /// a flat surface; 0.3 to 0.5 gives a floor or wall something for the light
    /// to catch without a normal map or tangents.
    float bumpStrength = 0.0f;
    glm::vec3 emissive{0.0f};
};

struct PointLight {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    float radius = 8.0f;
};

struct DirectionalLight {
    glm::vec3 direction{-0.4f, -0.8f, -0.45f};
    glm::vec3 color{1.0f, 0.96f, 0.9f};
    float intensity = 1.15f;
};

struct Entity {
    std::string name;
    Transform transform;
    bool hasMesh = false;
    MeshRenderer renderer;
    // Shared by primitives of one animated actor; owned by its visual instance.
    const std::vector<glm::mat4>* jointPalette = nullptr;
    /// World space bounding sphere, maintained by the code that places the entity.
    glm::vec3 worldBoundsCenter{0.0f};
    float worldBoundsRadius = 0.0f;
};

/// The scene graph. Milestone 1 uses a compact entity table with the components
/// it needs; the layout is deliberately simple so later milestones can grow the
/// component set without touching callers.
class Scene {
public:
    EntityId createEntity(const std::string& name);
    Entity& entity(EntityId id);
    const Entity& entity(EntityId id) const;
    bool valid(EntityId id) const;
    size_t entityCount() const { return m_entities.size(); }
    const std::vector<Entity>& entities() const { return m_entities; }

    void setMesh(EntityId id, uint32_t mesh, uint32_t material, bool castsShadow);

    uint32_t addMaterial(const Material& material);
    const Material& material(uint32_t index) const;
    /// Writable material, for the one thing that changes while the level runs:
    /// the highlight on a weapon he can pick up.
    Material& materialForEdit(uint32_t index);

    void addPointLight(const PointLight& light);
    const std::vector<PointLight>& pointLights() const { return m_pointLights; }
    DirectionalLight& sun() { return m_sun; }
    const DirectionalLight& sun() const { return m_sun; }

    /// World bounds of every mesh entity, used to fit the shadow projection.
    void computeBounds(glm::vec3* center, float* radius) const;

    void clear();

private:
    std::vector<Entity> m_entities;
    std::vector<Material> m_materials;
    std::vector<PointLight> m_pointLights;
    DirectionalLight m_sun;
};

} // namespace sf
