#include "MapBuilder.h"

#include <algorithm>
#include <cmath>

#include "Core/Log.h"
#include "Graphics/Mesh.h"

namespace sf {
namespace {

struct ArenaMaterials {
    uint32_t floor = 0;
    uint32_t wall = 0;
    uint32_t metal = 0;
    uint32_t crate = 0;
    uint32_t lamp = 0;
};

struct ArenaMeshes {
    uint32_t box = 0;
    uint32_t plane = 0;
    uint32_t cylinder = 0;
};

/// Adds the axis aligned collider that matches a placed box. Rotated boxes are
/// collided as their enclosing axis aligned box; the movement course uses
/// unrotated boxes so the collision stays exact where it matters.
void addCollider(CollisionWorld& world, const glm::vec3& position, const glm::vec3& scale,
                 float yawDegrees) {
    const float radians = yawDegrees * 3.14159265f / 180.0f;
    const float c = std::fabs(std::cos(radians));
    const float s = std::fabs(std::sin(radians));
    const glm::vec3 half = scale * 0.5f;
    const glm::vec3 extent(half.x * c + half.z * s, half.y, half.x * s + half.z * c);
    Aabb box;
    box.min = position - extent;
    box.max = position + extent;
    world.addBox(box);
}

EntityId addBox(Scene& scene, CollisionWorld& world, ArenaMeshes meshes, uint32_t material,
                const glm::vec3& position, const glm::vec3& scale, float yawDegrees = 0.0f,
                bool castsShadow = true, const char* name = "box") {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.position = position;
    entity.transform.scale = scale;
    entity.transform.rotationDegrees = glm::vec3(0.0f, yawDegrees, 0.0f);
    scene.setMesh(id, meshes.box, material, castsShadow);

    const float maxScale = std::max({std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z)});
    entity.worldBoundsCenter = position;
    entity.worldBoundsRadius = maxScale * 0.8660254f + 0.01f;
    addCollider(world, position, scale, yawDegrees);
    return id;
}

EntityId addCylinder(Scene& scene, CollisionWorld& world, ArenaMeshes meshes, uint32_t material,
                     const glm::vec3& position, const glm::vec3& scale,
                     bool castsShadow = true, const char* name = "cylinder") {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.position = position;
    entity.transform.scale = scale;
    scene.setMesh(id, meshes.cylinder, material, castsShadow);
    const float maxScale = std::max({std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z)});
    entity.worldBoundsCenter = position;
    entity.worldBoundsRadius = maxScale * 1.1f;
    addCollider(world, position, scale, 0.0f);
    return id;
}

void addLampPost(Scene& scene, CollisionWorld& world, ArenaMeshes meshes,
                 const ArenaMaterials& materials, const glm::vec3& base) {
    const float postHeight = 4.4f;
    addCylinder(scene, world, meshes, materials.metal,
                base + glm::vec3(0.0f, postHeight * 0.5f, 0.0f),
                glm::vec3(0.16f, postHeight, 0.16f), true, "lamp-post");
    addBox(scene, world, meshes, materials.metal, base + glm::vec3(0.0f, postHeight, 0.0f),
           glm::vec3(0.9f, 0.14f, 0.5f), 0.0f, true, "lamp-arm");
    addBox(scene, world, meshes, materials.lamp, base + glm::vec3(0.0f, postHeight - 0.2f, 0.0f),
           glm::vec3(0.62f, 0.1f, 0.34f), 0.0f, false, "lamp-head");

    PointLight light;
    light.position = base + glm::vec3(0.0f, postHeight - 0.35f, 0.0f);
    light.color = glm::vec3(1.0f, 0.82f, 0.55f);
    light.intensity = 2.6f;
    light.radius = 16.0f;
    scene.addPointLight(light);
}

} // namespace

SpawnPoint buildTestArena(Scene& scene, GpuResources& resources, CollisionWorld& world,
                          bool useAnisotropy, ArenaHandles* handles) {
    scene.clear();
    world.clear();

    ArenaMeshes meshes;
    meshes.box = resources.addMesh(makeBoxMesh(glm::vec3(1.0f)));
    meshes.plane = resources.addMesh(makePlaneMesh(1.0f, 1.0f));
    meshes.cylinder = resources.addMesh(makeCylinderMesh(0.5f, 1.0f, 24));

    ArenaMaterials materials;
    {
        Material floor;
        floor.albedoTexture = resources.addTexture(
            textures::concrete(512, 1337u, glm::vec3(0.25f, 0.245f, 0.23f), 3.0f, 0.85f),
            useAnisotropy);
        floor.roughness = 0.92f;
        floor.specular = 0.08f;
        floor.uvScale = 14.0f;
        materials.floor = scene.addMaterial(floor);
    }
    {
        Material wall;
        wall.albedoTexture = resources.addTexture(
            textures::concrete(512, 90210u, glm::vec3(0.29f, 0.28f, 0.26f), 2.0f, 0.45f),
            useAnisotropy);
        wall.roughness = 0.85f;
        wall.specular = 0.12f;
        wall.uvScale = 2.0f;
        materials.wall = scene.addMaterial(wall);
    }
    {
        Material metal;
        metal.albedoTexture = resources.addTexture(
            textures::paintedMetal(512, 4242u, glm::vec3(0.28f, 0.31f, 0.36f)), useAnisotropy);
        metal.roughness = 0.62f;
        metal.specular = 0.22f;
        metal.uvScale = 1.0f;
        materials.metal = scene.addMaterial(metal);
    }
    {
        Material crate;
        crate.albedoTexture =
            resources.addTexture(textures::crate(512, 777u, glm::vec3(0.44f, 0.30f, 0.16f)),
                                 useAnisotropy);
        crate.roughness = 0.75f;
        crate.specular = 0.15f;
        crate.uvScale = 1.0f;
        materials.crate = scene.addMaterial(crate);
    }
    {
        Material lamp;
        lamp.albedoTexture = resources.addTexture(
            textures::emissive(128, glm::vec3(1.0f, 0.92f, 0.72f)), useAnisotropy);
        lamp.tint = glm::vec3(1.0f);
        lamp.emissive = glm::vec3(2.2f, 1.9f, 1.3f);
        lamp.roughness = 0.3f;
        lamp.specular = 0.6f;
        materials.lamp = scene.addMaterial(lamp);
    }

    // Ground slab.
    {
        const EntityId id = scene.createEntity("ground");
        Entity& entity = scene.entity(id);
        entity.transform.position = glm::vec3(0.0f, -0.5f, 0.0f);
        entity.transform.scale = glm::vec3(64.0f, 1.0f, 64.0f);
        scene.setMesh(id, meshes.box, materials.floor, false);
        entity.worldBoundsCenter = glm::vec3(0.0f, -0.5f, 0.0f);
        entity.worldBoundsRadius = 46.0f;
        Aabb ground;
        ground.min = glm::vec3(-32.0f, -1.0f, -32.0f);
        ground.max = glm::vec3(32.0f, 0.0f, 32.0f);
        world.addBox(ground);
    }

    // Perimeter walls.
    const float half = 32.0f;
    addBox(scene, world, meshes, materials.wall, glm::vec3(0.0f, 3.0f, -half),
           glm::vec3(64.0f, 6.0f, 0.8f), 0.0f, true, "wall-north");
    addBox(scene, world, meshes, materials.wall, glm::vec3(0.0f, 3.0f, half),
           glm::vec3(64.0f, 6.0f, 0.8f), 0.0f, true, "wall-south");
    addBox(scene, world, meshes, materials.wall, glm::vec3(-half, 3.0f, 0.0f),
           glm::vec3(0.8f, 6.0f, 64.0f), 0.0f, true, "wall-west");
    addBox(scene, world, meshes, materials.wall, glm::vec3(half, 3.0f, 0.0f),
           glm::vec3(0.8f, 6.0f, 64.0f), 0.0f, true, "wall-east");

    // Central raised platform with stairs on both sides.
    addBox(scene, world, meshes, materials.metal, glm::vec3(0.0f, 0.75f, -6.0f),
           glm::vec3(14.0f, 1.5f, 10.0f), 0.0f, true, "platform");
    for (int step = 0; step < 4; ++step) {
        const float height = 0.3f * static_cast<float>(step + 1);
        const float depth = 0.9f * static_cast<float>(step + 1);
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(-9.0f + depth * 0.5f, height * 0.5f, -6.0f),
               glm::vec3(depth, height, 6.0f), 0.0f, true, "stairs-west");
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(9.0f - depth * 0.5f, height * 0.5f, -6.0f),
               glm::vec3(depth, height, 6.0f), 0.0f, true, "stairs-east");
    }

    // Cover crates and containers.
    addBox(scene, world, meshes, materials.crate, glm::vec3(-14.0f, 0.8f, 6.0f),
           glm::vec3(1.6f), 12.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(-13.2f, 2.3f, 6.4f),
           glm::vec3(1.2f), -6.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(13.5f, 0.8f, 7.5f),
           glm::vec3(1.6f), -18.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(14.4f, 0.8f, 9.0f),
           glm::vec3(1.4f), 30.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(2.0f, 0.7f, 9.5f),
           glm::vec3(1.4f), 45.0f, true, "crate");
    addBox(scene, world, meshes, materials.metal, glm::vec3(-20.0f, 1.4f, -12.0f),
           glm::vec3(6.0f, 2.8f, 2.4f), 8.0f, true, "container");
    addBox(scene, world, meshes, materials.metal, glm::vec3(19.0f, 1.4f, -14.0f),
           glm::vec3(6.0f, 2.8f, 2.4f), -12.0f, true, "container");

    // Pillars that break up the sightlines.
    for (int i = 0; i < 4; ++i) {
        const float x = -18.0f + 12.0f * static_cast<float>(i);
        addBox(scene, world, meshes, materials.wall, glm::vec3(x, 2.6f, -20.0f),
               glm::vec3(1.2f, 5.2f, 1.2f), 0.0f, true, "pillar");
    }

    // A short tower on the east side for vertical interest.
    addBox(scene, world, meshes, materials.metal, glm::vec3(22.0f, 2.0f, 2.0f),
           glm::vec3(6.0f, 4.0f, 6.0f), 0.0f, true, "tower-base");
    addBox(scene, world, meshes, materials.metal, glm::vec3(22.0f, 4.4f, 2.0f),
           glm::vec3(6.6f, 0.4f, 6.6f), 0.0f, true, "tower-deck");
    addBox(scene, world, meshes, materials.metal, glm::vec3(24.4f, 6.0f, 2.0f),
           glm::vec3(0.4f, 2.8f, 6.0f), 0.0f, true, "tower-rail");

    // Foreground cover near the spawn side.
    addBox(scene, world, meshes, materials.wall, glm::vec3(-5.0f, 0.6f, 10.0f),
           glm::vec3(7.0f, 1.2f, 0.7f), 0.0f, true, "barrier");
    addBox(scene, world, meshes, materials.wall, glm::vec3(6.5f, 0.6f, 12.0f),
           glm::vec3(6.0f, 1.2f, 0.7f), -8.0f, true, "barrier");
    addBox(scene, world, meshes, materials.crate, glm::vec3(-4.0f, 0.7f, 14.5f),
           glm::vec3(1.4f), 24.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(-2.6f, 0.55f, 13.4f),
           glm::vec3(1.1f), -12.0f, true, "crate");
    addBox(scene, world, meshes, materials.crate, glm::vec3(4.2f, 0.7f, 15.5f),
           glm::vec3(1.4f), 8.0f, true, "crate");
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(-17.0f, 0.65f, -9.0f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(-16.2f, 0.65f, -7.6f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(16.5f, 0.65f, -10.5f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");

    // Lamp posts.
    addLampPost(scene, world, meshes, materials, glm::vec3(-8.0f, 0.0f, 10.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(9.0f, 0.0f, -16.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(-16.0f, 0.0f, -2.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(17.0f, 0.0f, 12.0f));

    // ---------------------------------------------------------------------
    // Milestone 2 movement course, directly in front of the spawn:
    // three steps up to a raised deck with a solid back wall, and a low tunnel
    // that only fits a crouched player.
    // ---------------------------------------------------------------------
    for (int step = 0; step < 3; ++step) {
        const float height = 0.32f * static_cast<float>(step + 1);
        const float z = 13.0f - 0.7f * static_cast<float>(step);
        addBox(scene, world, meshes, materials.metal, glm::vec3(0.0f, height * 0.5f, z),
               glm::vec3(4.0f, height, 0.7f), 0.0f, true, "course-step");
    }
    addBox(scene, world, meshes, materials.metal, glm::vec3(0.0f, 0.48f, 9.5f),
           glm::vec3(4.0f, 0.96f, 5.4f), 0.0f, true, "course-deck");
    addBox(scene, world, meshes, materials.wall, glm::vec3(0.0f, 1.6f, 6.5f),
           glm::vec3(4.6f, 3.2f, 0.4f), 0.0f, true, "course-back-wall");

    // Low tunnel: 3.2 m wide inside, ceiling underside at 1.30 m.
    addBox(scene, world, meshes, materials.wall, glm::vec3(6.0f, 1.5f, 12.0f),
           glm::vec3(0.4f, 3.0f, 8.0f), 0.0f, true, "tunnel-side");
    addBox(scene, world, meshes, materials.wall, glm::vec3(9.6f, 1.5f, 12.0f),
           glm::vec3(0.4f, 3.0f, 8.0f), 0.0f, true, "tunnel-side");
    addBox(scene, world, meshes, materials.metal, glm::vec3(7.8f, 1.42f, 12.0f),
           glm::vec3(4.0f, 0.25f, 8.0f), 0.0f, true, "tunnel-ceiling");

    {
        // Weapon and target materials.
        Material weapon;
        weapon.albedoTexture = resources.addTexture(
            textures::paintedMetal(256, 31337u, glm::vec3(0.18f, 0.19f, 0.21f)), useAnisotropy);
        weapon.roughness = 0.5f;
        weapon.specular = 0.35f;
        const uint32_t weaponMaterial = scene.addMaterial(weapon);

        Material target;
        target.albedoTexture = resources.addTexture(
            textures::paintedMetal(256, 555u, glm::vec3(0.55f, 0.16f, 0.12f)), useAnisotropy);
        target.roughness = 0.6f;
        target.specular = 0.25f;
        const uint32_t targetMaterial = scene.addMaterial(target);

        if (handles) {
            handles->boxMesh = meshes.box;
            handles->weaponMaterial = weaponMaterial;
            handles->targetMaterial = targetMaterial;
        }
    }

    // Sun and atmosphere.
    DirectionalLight& sun = scene.sun();
    sun.direction = glm::normalize(glm::vec3(-0.55f, -0.62f, -0.35f));
    sun.color = glm::vec3(1.0f, 0.94f, 0.84f);
    sun.intensity = 1.45f;

    SpawnPoint spawn;
    spawn.feetPosition = glm::vec3(0.0f, 0.0f, 18.0f);
    spawn.yawDegrees = -90.0f;
    spawn.pitchDegrees = -4.0f;

    SF_INFO("Test arena built: %zu entities, %zu point lights, %zu meshes, %zu textures, "
            "%zu collision boxes",
            scene.entityCount(), scene.pointLights().size(), resources.meshCount(),
            resources.textureCount(), world.boxCount());
    return spawn;
}

} // namespace sf
