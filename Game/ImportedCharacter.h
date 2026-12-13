#pragma once

#include <array>
#include <vector>
#include "Model/GltfModel.h"
#include "Resources/GpuResources.h"
#include "Scene/Scene.h"

namespace sf {
enum class CharacterMotion { Idle, Walk, Run, Crouch, Shoot, Reload, Death };
struct CharacterInstance {
    std::vector<EntityId> parts;
    std::vector<glm::mat4> palette;
    EntityId weapon = kInvalidEntity;
    /// How far forward the support hand reaches for the weapon it is holding.
    /// A rifle is held out at the fore-end; a pistol brings both hands together.
    float weaponReach = 0.55f;
    CharacterMotion motion = CharacterMotion::Idle;
    float time = 0;
    unsigned shots = 0;
};
class ImportedCharacter {
public:
    bool load(Scene& scene, GpuResources& resources, const std::string& path, std::string* error);
    bool ready() const { return !m_parts.empty(); }
    void spawn(Scene& scene, CharacterInstance& instance, bool defender, uint32_t weaponMesh,
               uint32_t weaponMaterial) const;
    void hide(Scene& scene, CharacterInstance& instance) const;
    bool pose(Scene& scene, CharacterInstance& instance, const glm::vec3& feet, float yaw,
              CharacterMotion motion, float seconds) const;
private:
    struct Part { uint32_t mesh, ally, defender, defenderMesh = 0; };
    std::vector<Part> m_parts;
    model::GltfModel m_model;
    std::array<std::size_t, 3> m_clips{};
    std::array<int, 9> m_bones{};
    /// Per bone: the local axis that swings it towards the character front.
    std::array<glm::vec3, 9> m_swingAxis{};
    uint32_t m_defenderKit = 0;
    uint32_t m_defenderKitMaterial = 0;
    /// Reused every frame by pose(): nine bots are posed per frame and neither
    /// buffer changes size after the first one, so they are kept rather than
    /// allocated again per bot.
    mutable std::vector<glm::mat4> m_localScratch;
    mutable std::vector<glm::mat4> m_worldScratch;
};
} // namespace sf
