#include "Game/CharacterModel.h"

#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/Math.h"

namespace sf {
namespace {

// Proportions, in metres, for a 1.8 m body.
constexpr float kHipHeight = 0.90f;
constexpr float kThighLength = 0.42f;
constexpr float kShinLength = 0.42f;
constexpr float kTorsoHeight = 0.52f;
constexpr float kShoulderHeight = 1.44f;
constexpr float kShoulderWidth = 0.254f;
constexpr float kUpperArmLength = 0.28f;
constexpr float kForeArmLength = 0.28f;
constexpr float kHeadSize = 0.215f;

struct Placement {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
    glm::vec3 scale{1.0f};
};

glm::vec3 rotateYaw(const glm::vec3& local, float yawDegrees) {
    const float yaw = radiansf(yawDegrees);
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return glm::vec3(local.x * c - local.z * s, local.y, local.x * s + local.z * c);
}

/// Applies a forward fall around the feet, then the yaw, then the position.
Placement place(const glm::vec3& feet, float yawDegrees, float fall, const glm::vec3& local,
                const glm::vec3& scale) {
    const float fallAngle = radiansf(fall * 82.0f);
    const float c = std::cos(fallAngle);
    const float s = std::sin(fallAngle);
    // Rotate the local point forward around the feet (X axis), then yaw.
    const glm::vec3 fallen(local.x, local.y * c - local.z * s, local.y * s + local.z * c);
    Placement result;
    result.position = feet + rotateYaw(fallen, yawDegrees);
    result.rotation = glm::vec3(fall * 82.0f, yawDegrees, 0.0f);
    result.scale = scale;
    return result;
}

void setEntity(Scene& scene, EntityId id, const Placement& placement) {
    if (id == kInvalidEntity) return;
    Entity& entity = scene.entity(id);
    entity.transform.position = placement.position;
    entity.transform.rotationDegrees = placement.rotation;
    entity.transform.scale = placement.scale;
    entity.worldBoundsCenter = placement.position;
    entity.worldBoundsRadius = glm::length(placement.scale) * 0.6f;
}

EntityId addBoxNoShadow(Scene& scene, uint32_t mesh, uint32_t material, const std::string& name,
                        const glm::vec3& scale) {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.scale = scale;
    scene.setMesh(id, mesh, material, false);
    return id;
}

EntityId addBox(Scene& scene, uint32_t mesh, uint32_t material, const std::string& name,
                const glm::vec3& scale, bool castsShadow) {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.scale = scale;
    scene.setMesh(id, mesh, material, castsShadow);
    return id;
}

} // namespace

CharacterMeshes CharacterModel::makeMeshes(GpuResources& resources) {
    auto axial = [](glm::vec3 centre, glm::vec3 scale = glm::vec3(1.0f)) {
        return glm::scale(glm::translate(glm::mat4(1.0f), centre), scale);
    };
    auto upright = [&](glm::vec3 centre, glm::vec3 scale = glm::vec3(1.0f)) {
        return glm::rotate(axial(centre, scale), glm::radians(-90.0f), glm::vec3(1, 0, 0));
    };
    MeshBuilder helmet, vest, hips, limb, boot;
    helmet.addCylinder(upright({0, -0.42f, 0}), 0.36f, 0.43f, 0.72f, 8);
    helmet.addCylinder(upright({0, -0.04f, 0}), 0.54f, 0.42f, 0.55f, 10);
    vest.addCylinder(upright({0, -0.5f, 0}, {1.25f, 1, 1.28f}), 0.37f, 0.49f, 1.0f, 8);
    vest.addTaperedBox(axial({0, 0.02f, 0.28f}), {0.76f, 0.70f, 0.50f}, {0.87f, 0.80f, 0.50f});
    hips.addCylinder(upright({0, -0.50f, 0}, {1.15f, 1, 1.10f}), 0.39f, 0.46f, 1.0f, 8);
    limb.addCylinder(upright({0, -0.51f, 0}), 0.42f, 0.57f, 1.04f, 7);
    boot.addCylinder(upright({0, -0.49f, 0}), 0.43f, 0.51f, 1.0f, 7);
    boot.addTaperedBox(axial({0, -0.46f, 0.22f}), {0.84f, 0.25f, 1.03f}, {0.70f, 0.19f, 1.03f});
    return {resources.addMesh(helmet.build()), resources.addMesh(vest.build()), resources.addMesh(hips.build()),
            resources.addMesh(limb.build()), resources.addMesh(boot.build())};
}

void CharacterModel::build(Scene& scene, const CharacterMeshes& mesh, uint32_t material, uint32_t gear,
                           const std::string& prefix, CharacterRig* rig) {
    if (!rig) return;
    rig->head = addBox(scene, mesh.helmet, gear, prefix + "-head", glm::vec3(kHeadSize), true);
    rig->torso = addBox(scene, mesh.vest, material, prefix + "-torso",
                        glm::vec3(0.38f, kTorsoHeight, 0.25f), true);
    rig->hips = addBox(scene, mesh.hips, gear, prefix + "-hips", glm::vec3(0.36f, 0.22f, 0.24f), true);
    rig->upperArmLeft = addBoxNoShadow(scene, mesh.limb, material, prefix + "-upperarm-l",
                               glm::vec3(0.12f, kUpperArmLength, 0.13f));
    rig->upperArmRight = addBoxNoShadow(scene, mesh.limb, material, prefix + "-upperarm-r",
                                glm::vec3(0.12f, kUpperArmLength, 0.13f));
    rig->foreArmLeft = addBoxNoShadow(scene, mesh.limb, gear, prefix + "-forearm-l",
                              glm::vec3(0.11f, kForeArmLength, 0.12f));
    rig->foreArmRight = addBoxNoShadow(scene, mesh.limb, gear, prefix + "-forearm-r",
                               glm::vec3(0.11f, kForeArmLength, 0.12f));
    rig->thighLeft = addBox(scene, mesh.limb, material, prefix + "-thigh-l",
                            glm::vec3(0.16f, kThighLength, 0.18f), true);
    rig->thighRight = addBox(scene, mesh.limb, material, prefix + "-thigh-r",
                             glm::vec3(0.16f, kThighLength, 0.18f), true);
    rig->shinLeft = addBoxNoShadow(scene, mesh.boot, gear, prefix + "-shin-l",
                           glm::vec3(0.14f, kShinLength, 0.16f));
    rig->shinRight = addBoxNoShadow(scene, mesh.boot, gear, prefix + "-shin-r",
                            glm::vec3(0.14f, kShinLength, 0.16f));
}

void CharacterModel::pose(Scene& scene, const CharacterRig& rig, const glm::vec3& feet,
                          float yawDegrees, float walkPhase, float fall) {
    // Legs swing from the hip; the knee bends on the forward half of the stride.
    const float thighAngleLeft = std::sin(walkPhase) * 0.55f;
    const float thighAngleRight = std::sin(walkPhase + 3.14159265f) * 0.55f;
    const float kneeLeft = std::max(0.0f, -std::sin(walkPhase + 0.6f)) * 0.9f;
    const float kneeRight = std::max(0.0f, -std::sin(walkPhase + 3.74159265f)) * 0.9f;

    auto legParts = [&](float thighAngle, float knee, float side, EntityId thighId,
                        EntityId shinId) {
        const glm::vec3 hip(side * 0.11f, kHipHeight, 0.0f);
        const float sinT = std::sin(thighAngle);
        const float cosT = std::cos(thighAngle);
        const glm::vec3 kneePoint = hip + glm::vec3(0.0f, -cosT * kThighLength, sinT * kThighLength);
        const glm::vec3 thighCenter = (hip + kneePoint) * 0.5f;
        Placement thigh = place(feet, yawDegrees, fall, thighCenter, glm::vec3(0.16f, kThighLength, 0.18f));
        thigh.rotation.x += thighAngle * 57.29578f;
        setEntity(scene, thighId, thigh);

        const float shinAngle = thighAngle - knee;
        const glm::vec3 ankle =
            kneePoint + glm::vec3(0.0f, -std::cos(shinAngle) * kShinLength,
                                  std::sin(shinAngle) * kShinLength);
        const glm::vec3 shinCenter = (kneePoint + ankle) * 0.5f;
        Placement shin = place(feet, yawDegrees, fall, shinCenter, glm::vec3(0.14f, kShinLength, 0.16f));
        shin.rotation.x += shinAngle * 57.29578f;
        setEntity(scene, shinId, shin);
    };

    legParts(thighAngleLeft, kneeLeft, 1.0f, rig.thighLeft, rig.shinLeft);
    legParts(thighAngleRight, kneeRight, -1.0f, rig.thighRight, rig.shinRight);

    setEntity(scene, rig.hips,
              place(feet, yawDegrees, fall, glm::vec3(0.0f, kHipHeight + 0.06f, 0.0f),
                    glm::vec3(0.36f, 0.22f, 0.24f)));
    setEntity(scene, rig.torso,
              place(feet, yawDegrees, fall,
                    glm::vec3(0.0f, kHipHeight + 0.06f + kTorsoHeight * 0.5f, 0.0f),
                    glm::vec3(0.38f, kTorsoHeight, 0.25f)));
    setEntity(scene, rig.head,
              place(feet, yawDegrees, fall,
                    glm::vec3(0.0f, kShoulderHeight + 0.19f, 0.0f), glm::vec3(kHeadSize)));

    // Arms counter-swing against the legs, and drop to the sides when falling.
    const float armSwingLeft = -std::sin(walkPhase) * 0.4f;
    const float armSwingRight = -std::sin(walkPhase + 3.14159265f) * 0.4f;
    auto armParts = [&](float swing, float side, EntityId upperId, EntityId foreId) {
        const glm::vec3 shoulder(side * kShoulderWidth, kShoulderHeight, 0.0f);
        const glm::vec3 elbow =
            shoulder + glm::vec3(0.0f, -std::cos(swing) * kUpperArmLength,
                                 std::sin(swing) * kUpperArmLength);
        const glm::vec3 upperCenter = (shoulder + elbow) * 0.5f;
        Placement upper = place(feet, yawDegrees, fall, upperCenter, glm::vec3(0.12f, kUpperArmLength, 0.13f));
        upper.rotation.x += swing * 57.29578f;
        setEntity(scene, upperId, upper);

        const float foreSwing = swing * 0.5f - 0.15f;
        const glm::vec3 wrist =
            elbow + glm::vec3(0.0f, -std::cos(foreSwing) * kForeArmLength,
                              std::sin(foreSwing) * kForeArmLength);
        const glm::vec3 foreCenter = (elbow + wrist) * 0.5f;
        Placement fore = place(feet, yawDegrees, fall, foreCenter, glm::vec3(0.11f, kForeArmLength, 0.12f));
        fore.rotation.x += foreSwing * 57.29578f;
        setEntity(scene, foreId, fore);
    };
    armParts(armSwingLeft, 1.0f, rig.upperArmLeft, rig.foreArmLeft);
    armParts(armSwingRight, -1.0f, rig.upperArmRight, rig.foreArmRight);
}

} // namespace sf
