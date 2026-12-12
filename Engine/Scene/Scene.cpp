#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Core/Math.h"
#include "Core/Log.h"

namespace sf {

glm::mat4 Transform::matrix() const {
    return composeTransform(position, rotationDegrees, scale);
}

EntityId Scene::createEntity(const std::string& name) {
    Entity entity;
    entity.name = name;
    m_entities.push_back(std::move(entity));
    return static_cast<EntityId>(m_entities.size() - 1);
}

bool Scene::valid(EntityId id) const { return id < m_entities.size(); }

Entity& Scene::entity(EntityId id) {
    if (!valid(id)) {
        SF_ERROR("Scene::entity called with an invalid id %u", id);
        static Entity fallback;
        fallback = Entity();
        return fallback;
    }
    return m_entities[id];
}

const Entity& Scene::entity(EntityId id) const {
    static const Entity fallback;
    return valid(id) ? m_entities[id] : fallback;
}

void Scene::setMesh(EntityId id, uint32_t mesh, uint32_t material, bool castsShadow) {
    if (!valid(id)) return;
    Entity& target = m_entities[id];
    target.hasMesh = true;
    target.renderer.mesh = mesh;
    target.renderer.material = material;
    target.renderer.castsShadow = castsShadow;
}

uint32_t Scene::addMaterial(const Material& material) {
    m_materials.push_back(material);
    return static_cast<uint32_t>(m_materials.size() - 1);
}

const Material& Scene::material(uint32_t index) const {
    static const Material fallback;
    return index < m_materials.size() ? m_materials[index] : fallback;
}

Material& Scene::materialForEdit(uint32_t index) {
    if (index >= m_materials.size()) {
        SF_ERROR("Scene::materialForEdit called with an invalid index %u", index);
        m_materials.push_back(Material{});
        index = static_cast<uint32_t>(m_materials.size() - 1);
    }
    return m_materials[index];
}

void Scene::addPointLight(const PointLight& light) { m_pointLights.push_back(light); }

void Scene::computeBounds(glm::vec3* center, float* radius) const {
    glm::vec3 min(std::numeric_limits<float>::max());
    glm::vec3 max(-std::numeric_limits<float>::max());
    bool any = false;
    for (const Entity& entity : m_entities) {
        if (!entity.hasMesh || !entity.renderer.visible) continue;
        const glm::vec3& c = entity.worldBoundsCenter;
        const float r = entity.worldBoundsRadius;
        min = glm::min(min, c - glm::vec3(r));
        max = glm::max(max, c + glm::vec3(r));
        any = true;
    }
    if (!any) {
        if (center) *center = glm::vec3(0.0f);
        if (radius) *radius = 10.0f;
        return;
    }
    if (center) *center = (min + max) * 0.5f;
    if (radius) *radius = glm::length(max - min) * 0.5f;
}

void Scene::clear() {
    m_entities.clear();
    m_materials.clear();
    m_pointLights.clear();
    m_sun = DirectionalLight();
}

} // namespace sf
