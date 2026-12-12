#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Scene/Scene.h"

namespace sf {

/// Entity handles for one humanoid built from boxes: head, torso, hips, two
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
class CharacterModel {
public:
    static void build(Scene& scene, uint32_t mesh, uint32_t material, const std::string& prefix,
                      CharacterRig* rig);

    /// Places every part. walkPhase advances with distance travelled, fall is
    /// 0 standing to 1 lying flat on the ground.
    static void pose(Scene& scene, const CharacterRig& rig, const glm::vec3& feet,
                     float yawDegrees, float walkPhase, float fall);
};

} // namespace sf
