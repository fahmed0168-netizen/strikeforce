#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Scene/Scene.h"
#include "Resources/GpuResources.h"

namespace sf {

/// Entity handles for one humanoid: head, torso, hips, two
/// arms in two segments each, and two legs in two segments each.
struct CharacterRig {
    EntityId head = kInvalidEntity;
    EntityId torso = kInvalidEntity;
    EntityId hips = kInvalidEntity;
    EntityId upperArmLeft = kInvalidEntity;
    EntityId upperArmRight = kInvalidEntity;
    EntityId foreArmLeft = kInvalidEntity;
    EntityId foreArmRight = kInvalidEntity;
    EntityId thighLeft = kInvalidEntity;
    EntityId thighRight = kInvalidEntity;
    EntityId shinLeft = kInvalidEntity;
    EntityId shinRight = kInvalidEntity;
};

/// Builds and poses a humanoid. The parts are ordinary box entities, posed from
/// a walk cycle and a fall, which is enough to read as a person at the distance
/// these fights happen at without a skeletal animation system.
struct CharacterMeshes {
    uint32_t helmet = 0, vest = 0, hips = 0, limb = 0, boot = 0;
};

class CharacterModel {
public:
    static CharacterMeshes makeMeshes(GpuResources& resources);
    static void build(Scene& scene, const CharacterMeshes& mesh, uint32_t material, uint32_t gear,
                      const std::string& prefix,
                      CharacterRig* rig);

    /// Places every part. walkPhase advances with distance travelled, fall is
    /// 0 standing to 1 lying flat on the ground.
    static void pose(Scene& scene, const CharacterRig& rig, const glm::vec3& feet,
                     float yawDegrees, float walkPhase, float fall);
};

} // namespace sf
