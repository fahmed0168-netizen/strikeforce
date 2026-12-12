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
    uint32_t sandbag = 0;
    uint32_t hazard = 0;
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

/// Decoration only: creates the visible piece without a collider, so the
/// building detail changes what the map looks like without moving a single
/// wall, cover box or navigation cell.
EntityId addDecor(Scene& scene, ArenaMeshes meshes, uint32_t material,
                  const glm::vec3& position, const glm::vec3& scale, float yawDegrees = 0.0f,
                  bool castsShadow = true, const char* name = "decor") {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.position = position;
    entity.transform.scale = scale;
    entity.transform.rotationDegrees = glm::vec3(0.0f, yawDegrees, 0.0f);
    scene.setMesh(id, meshes.box, material, castsShadow);
    const float maxScale = std::max({std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z)});
    entity.worldBoundsCenter = position;
    entity.worldBoundsRadius = maxScale * 0.8660254f + 0.01f;
    return id;
}

/// Decoration cylinder, used for overhead pipe runs.
EntityId addDecorCylinder(Scene& scene, ArenaMeshes meshes, uint32_t material,
                          const glm::vec3& position, const glm::vec3& scale,
                          bool castsShadow = true, const char* name = "pipe") {
    const EntityId id = scene.createEntity(name);
    Entity& entity = scene.entity(id);
    entity.transform.position = position;
    entity.transform.scale = scale;
    scene.setMesh(id, meshes.cylinder, material, castsShadow);
    const float maxScale = std::max({std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z)});
    entity.worldBoundsCenter = position;
    entity.worldBoundsRadius = maxScale * 1.1f;
    return id;
}

/// Skirting at the foot of a wall and a cornice at its head. These two bands
/// are most of what makes a flat slab read as architecture at close range.
void addWallBands(Scene& scene, ArenaMeshes meshes, const ArenaMaterials& materials,
                  const glm::vec3& centre, const glm::vec3& span, float yawDegrees) {
    addDecor(scene, meshes, materials.metal,
             glm::vec3(centre.x, 0.16f, centre.z),
             glm::vec3(span.x + 0.10f, 0.32f, span.z + 0.10f), yawDegrees, false, "skirting");
    addDecor(scene, meshes, materials.metal,
             glm::vec3(centre.x, 4.74f, centre.z),
             glm::vec3(span.x + 0.14f, 0.40f, span.z + 0.14f), yawDegrees, false, "cornice");
}

/// A doorway with jambs and a lintel around an opening in a wall running along
/// X. Purely visual: the opening stays exactly as wide as the collision gap.
void addDoorFrame(Scene& scene, ArenaMeshes meshes, const ArenaMaterials& materials,
                  float x0, float x1, float z, float wallHeight) {
    const float jamb = 0.22f;
    for (int side = 0; side < 2; ++side) {
        const float x = (side == 0) ? x0 + jamb * 0.5f : x1 - jamb * 0.5f;
        addDecor(scene, meshes, materials.hazard, glm::vec3(x, 1.65f, z),
                 glm::vec3(jamb, 3.30f, 0.92f), 0.0f, false, "door-jamb");
    }
    addDecor(scene, meshes, materials.hazard,
             glm::vec3((x0 + x1) * 0.5f, wallHeight - 0.72f, z),
             glm::vec3(x1 - x0, 0.55f, 0.92f), 0.0f, false, "door-lintel");
}

/// Loads a real texture set: the colour map plus its matching normal and
/// roughness maps from the same source. Falls back to the procedural surface
/// only when none of the files or baked copies are available.
struct SurfaceSet {
    uint32_t albedo = 0;
    uint32_t normal = 0;
    uint32_t roughness = 0;
    bool usedRealTextures = false;
};

SurfaceSet loadSurface(GpuResources& resources, const std::string& name, bool useAnisotropy,
                       const TextureData& proceduralAlbedo) {
    SurfaceSet set;
    const TextureData albedo = loadTextureAsset(name + "_diff");
    if (albedo.valid()) {
        set.albedo = resources.addTexture(albedo, useAnisotropy);
        const TextureData normal = loadTextureAsset(name + "_nor");
        if (normal.valid()) set.normal = resources.addTexture(normal, useAnisotropy);
        const TextureData roughness = loadTextureAsset(name + "_rough");
        if (roughness.valid()) set.roughness = resources.addTexture(roughness, useAnisotropy);
        set.usedRealTextures = true;
    } else {
        set.albedo = resources.addTexture(proceduralAlbedo, useAnisotropy);
    }
    return set;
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
    light.intensity = 0.55f;
    light.radius = 9.0f;
    scene.addPointLight(light);
}

} // namespace

void makeArenaAssets(Scene& scene, GpuResources& resources, bool useAnisotropy,
                     ArenaMeshes* meshes, ArenaMaterials* materials) {
meshes->box = resources.addMesh(makeBoxMesh(glm::vec3(1.0f)));
meshes->plane = resources.addMesh(makePlaneMesh(1.0f, 1.0f));
meshes->cylinder = resources.addMesh(makeCylinderMesh(0.5f, 1.0f, 24));

{
    Material floor;
    {
        const SurfaceSet surface = loadSurface(
            resources, "asphalt_02", useAnisotropy,
            textures::asphalt(1024, 1337u, glm::vec3(0.125f, 0.124f, 0.130f)));
        floor.albedoTexture = surface.albedo;
        floor.albedoSrgb = surface.usedRealTextures;
        floor.normalTexture = surface.normal;
        floor.roughnessTexture = surface.roughness;
        floor.normalStrength = 0.85f;
    }
    floor.tint = glm::vec3(0.60f, 0.61f, 0.64f);
    floor.roughness = 0.96f;
    floor.specular = 0.015f;
    floor.uvScale = 8.0f;
    materials->floor = scene.addMaterial(floor);
}
{
    Material wall;
    {
        const SurfaceSet surface = loadSurface(
            resources, "brick_4", useAnisotropy,
            textures::brick(1024, 90210u, glm::vec3(0.42f, 0.29f, 0.23f)));
        wall.albedoTexture = surface.albedo;
        wall.albedoSrgb = surface.usedRealTextures;
        wall.normalTexture = surface.normal;
        wall.roughnessTexture = surface.roughness;
        wall.normalStrength = 1.0f;
    }
    wall.roughness = 0.88f;
    wall.specular = 0.08f;
    wall.uvScale = 2.2f;
    materials->wall = scene.addMaterial(wall);
}
{
    Material metal;
    {
        const SurfaceSet surface = loadSurface(
            resources, "corrugated_iron_02", useAnisotropy,
            textures::corrugatedMetal(512, 4242u, glm::vec3(0.20f, 0.215f, 0.235f)));
        metal.albedoTexture = surface.albedo;
        metal.albedoSrgb = surface.usedRealTextures;
        metal.normalTexture = surface.normal;
        metal.roughnessTexture = surface.roughness;
        metal.normalStrength = 1.0f;
    }
    metal.roughness = 0.62f;
    metal.specular = 0.16f;
    metal.uvScale = 1.4f;
    materials->metal = scene.addMaterial(metal);
}
{
    Material crate;
    {
        const SurfaceSet surface = loadSurface(
            resources, "wood_planks_dirt", useAnisotropy,
            textures::planks(512, 777u, glm::vec3(0.46f, 0.31f, 0.17f)));
        crate.albedoTexture = surface.albedo;
        crate.albedoSrgb = surface.usedRealTextures;
        crate.normalTexture = surface.normal;
        crate.roughnessTexture = surface.roughness;
        crate.normalStrength = 1.0f;
    }
    crate.roughness = 0.80f;
    crate.specular = 0.10f;
    crate.uvScale = 1.2f;
    materials->crate = scene.addMaterial(crate);
}
{
    Material sandbag;
    sandbag.albedoTexture = resources.addTexture(
        textures::sandbag(512, 5150u, glm::vec3(0.50f, 0.44f, 0.31f)), useAnisotropy);
    sandbag.roughness = 0.94f;
    sandbag.specular = 0.06f;
    sandbag.uvScale = 1.4f;
    materials->sandbag = scene.addMaterial(sandbag);
}
{
    Material hazard;
    hazard.albedoTexture = resources.addTexture(
        textures::hazardStripes(256, glm::vec3(0.72f, 0.55f, 0.06f), glm::vec3(0.08f, 0.08f, 0.08f)),
        useAnisotropy);
    hazard.roughness = 0.70f;
    hazard.specular = 0.18f;
    hazard.uvScale = 1.0f;
    materials->hazard = scene.addMaterial(hazard);
}
{
    Material lamp;
    lamp.albedoTexture = resources.addTexture(
        textures::emissive(128, glm::vec3(1.0f, 0.92f, 0.72f)), useAnisotropy);
    lamp.tint = glm::vec3(1.0f);
    lamp.emissive = glm::vec3(2.2f, 1.9f, 1.3f);
    lamp.roughness = 0.3f;
    lamp.specular = 0.6f;
    materials->lamp = scene.addMaterial(lamp);
}
}

SpawnPoint buildTestArena(Scene& scene, GpuResources& resources, CollisionWorld& world,
                          bool useAnisotropy, ArenaHandles* handles) {
    scene.clear();
    world.clear();

    ArenaMeshes meshes;
    ArenaMaterials materials;
    makeArenaAssets(scene, resources, useAnisotropy, &meshes, &materials);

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
            textures::gunmetal(512, 31337u), useAnisotropy);
        weapon.roughness = 0.54f;
        weapon.specular = 0.28f;
        weapon.tint = glm::vec3(0.45f, 0.46f, 0.50f);
        weapon.uvScale = 6.0f;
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
    sun.direction = glm::normalize(glm::vec3(-0.62f, -0.46f, -0.34f));
    sun.color = glm::vec3(1.0f, 0.93f, 0.80f);
    sun.intensity = 1.80f;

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


SpawnPoint buildBombMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                        bool useAnisotropy, ArenaHandles* handles, BombSites* sites) {
    scene.clear();
    world.clear();

    ArenaMeshes meshes;
    ArenaMaterials materials;
    makeArenaAssets(scene, resources, useAnisotropy, &meshes, &materials);

    // The held weapon gets its own worn gunmetal material, not the corrugated
    // steel the map props use: the weapon is the surface closest to the eye.
    Material heldWeaponMaterial;
    heldWeaponMaterial.albedoTexture = resources.addTexture(textures::gunmetal(512, 31337u),
                                                            useAnisotropy);
    heldWeaponMaterial.bumpStrength = 0.18f;
    heldWeaponMaterial.roughness = 0.54f;
    heldWeaponMaterial.specular = 0.28f;
    heldWeaponMaterial.tint = glm::vec3(1.00f, 1.01f, 1.04f);
    heldWeaponMaterial.uvScale = 6.0f;
    heldWeaponMaterial.bumpStrength = 0.18f;
    if (handles) {
        handles->boxMesh = meshes.box;
        handles->weaponMaterial = scene.addMaterial(heldWeaponMaterial);
        handles->targetMaterial = materials.crate;
    }

    // Ground.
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

    const float halfX = 28.0f;
    const float halfZ = 22.0f;
    const float wallHeight = 5.0f;
    const float wallThickness = 0.7f;

    // Perimeter.
    addBox(scene, world, meshes, materials.wall, glm::vec3(0.0f, wallHeight * 0.5f, -halfZ),
           glm::vec3(halfX * 2.0f, wallHeight, wallThickness), 0.0f, true, "wall-north");
    addBox(scene, world, meshes, materials.wall, glm::vec3(0.0f, wallHeight * 0.5f, halfZ),
           glm::vec3(halfX * 2.0f, wallHeight, wallThickness), 0.0f, true, "wall-south");
    addBox(scene, world, meshes, materials.wall, glm::vec3(-halfX, wallHeight * 0.5f, 0.0f),
           glm::vec3(wallThickness, wallHeight, halfZ * 2.0f), 0.0f, true, "wall-west");
    addBox(scene, world, meshes, materials.wall, glm::vec3(halfX, wallHeight * 0.5f, 0.0f),
           glm::vec3(wallThickness, wallHeight, halfZ * 2.0f), 0.0f, true, "wall-east");

    // Mid wall across the map with three openings: a wide mid door and a lane
    // door on each side. Every gap is at least 6 m wide so bots path through
    // without squeezing.
    auto midWall = [&](float x0, float x1, const char* name) {
        const float width = x1 - x0;
        addBox(scene, world, meshes, materials.wall,
               glm::vec3((x0 + x1) * 0.5f, wallHeight * 0.5f, 0.0f),
               glm::vec3(width, wallHeight, wallThickness), 0.0f, true, name);
    };
    midWall(-28.0f, -22.0f, "mid-wall-w");
    midWall(-16.0f, -8.0f, "mid-wall-wm");
    midWall(8.0f, 16.0f, "mid-wall-em");
    midWall(22.0f, 28.0f, "mid-wall-e");

    // Site rooms at the north end. Each is a box of walls open towards the mid.
    auto siteRoom = [&](float centreX, const char* prefix) {
        addBox(scene, world, meshes, materials.wall,
               glm::vec3(centreX, wallHeight * 0.5f, -18.5f),
               glm::vec3(9.0f, wallHeight, wallThickness), 0.0f, true, prefix);
        addBox(scene, world, meshes, materials.wall,
               glm::vec3(centreX - 4.5f, wallHeight * 0.5f, -13.0f),
               glm::vec3(wallThickness, wallHeight, 11.0f), 0.0f, true, prefix);
        addBox(scene, world, meshes, materials.wall,
               glm::vec3(centreX + 4.5f, wallHeight * 0.5f, -13.0f),
               glm::vec3(wallThickness, wallHeight, 11.0f), 0.0f, true, prefix);
        // Low cover inside the site.
        addBox(scene, world, meshes, materials.crate,
               glm::vec3(centreX - 1.8f, 0.55f, -15.0f), glm::vec3(1.6f, 1.1f, 1.2f), 0.0f, true,
               prefix);
        addBox(scene, world, meshes, materials.crate,
               glm::vec3(centreX + 2.0f, 0.75f, -16.5f), glm::vec3(1.2f, 1.5f, 1.2f), 0.0f, true,
               prefix);
    };
    siteRoom(-18.0f, "site-b-wall");
    siteRoom(18.0f, "site-a-wall");

    // Site markers: flat plates on the floor, one per site.
    BombSites local;
    local.siteA = glm::vec3(18.0f, 0.0f, -15.5f);
    local.siteB = glm::vec3(-18.0f, 0.0f, -15.5f);
    if (sites) *sites = local;
    auto sitePlate = [&](const glm::vec3& position, const char* name) {
        const EntityId id = scene.createEntity(name);
        Entity& entity = scene.entity(id);
        entity.transform.position = position + glm::vec3(0.0f, 0.03f, 0.0f);
        entity.transform.scale = glm::vec3(3.6f, 0.06f, 3.6f);
        entity.worldBoundsCenter = entity.transform.position;
        entity.worldBoundsRadius = 2.6f;
        scene.setMesh(id, meshes.box, materials.metal, false);
    };
    sitePlate(local.siteA, "site-a-plate");
    sitePlate(local.siteB, "site-b-plate");

    // Cover through the mid and both lanes, so the approach is not a shooting
    // gallery: alternating crates and barriers with gaps to path through.
    struct Cover {
        glm::vec3 position;
        glm::vec3 scale;
        bool crate;
    };
    const Cover covers[] = {
        {{0.0f, 0.7f, 8.0f}, {3.2f, 1.4f, 0.8f}, false},
        {{0.0f, 0.7f, -8.0f}, {3.2f, 1.4f, 0.8f}, false},
        {{-12.0f, 0.7f, 6.0f}, {0.8f, 1.4f, 4.0f}, false},
        {{12.0f, 0.7f, 6.0f}, {0.8f, 1.4f, 4.0f}, false},
        {{-12.0f, 0.7f, -6.0f}, {0.8f, 1.4f, 4.0f}, false},
        {{12.0f, 0.7f, -6.0f}, {0.8f, 1.4f, 4.0f}, false},
        {{-22.0f, 0.7f, 12.0f}, {1.4f, 1.4f, 1.4f}, true},
        {{22.0f, 0.7f, 12.0f}, {1.4f, 1.4f, 1.4f}, true},
        {{-22.0f, 0.7f, -12.0f}, {1.4f, 1.4f, 1.4f}, true},
        {{22.0f, 0.7f, -12.0f}, {1.4f, 1.4f, 1.4f}, true},
        {{-6.0f, 0.55f, 15.0f}, {2.0f, 1.1f, 1.0f}, true},
        {{6.0f, 0.55f, 15.0f}, {2.0f, 1.1f, 1.0f}, true},
        {{-6.0f, 0.55f, -15.0f}, {2.0f, 1.1f, 1.0f}, true},
        {{6.0f, 0.55f, -15.0f}, {2.0f, 1.1f, 1.0f}, true},
    };
    for (const Cover& cover : covers) {
        addBox(scene, world, meshes, cover.crate ? materials.crate : materials.wall,
               cover.position, cover.scale, 0.0f, true, "cover");
    }

    // Barrels in the corners for silhouette variety.
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(-25.0f, 0.65f, 18.0f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(25.0f, 0.65f, 18.0f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");
    addCylinder(scene, world, meshes, materials.metal, glm::vec3(-25.0f, 0.65f, -3.0f),
                glm::vec3(0.75f, 1.3f, 0.75f), true, "barrel");


    // ---------------------------------------------------------------------
    // The building itself. Everything below is decoration: ceilings, beams,
    // skirting, cornices, door frames, pipe runs and sandbags. None of it adds
    // a collider, so the walls, cover and navigation are exactly as they were.
    // ---------------------------------------------------------------------
    {
        // Site rooms get a ceiling, so a site is a room rather than a patch of
        // ground behind three walls.
        for (int site = 0; site < 2; ++site) {
            const float centreX = (site == 0) ? -18.0f : 18.0f;
            addDecor(scene, meshes, materials.wall, glm::vec3(centreX, wallHeight + 0.18f, -13.6f),
                     glm::vec3(9.7f, 0.36f, 11.2f), 0.0f, true, "site-ceiling");
            // Ceiling beams across the room.
            for (int beam = 0; beam < 5; ++beam) {
                const float z = -18.4f + 2.3f * static_cast<float>(beam);
                addDecor(scene, meshes, materials.metal, glm::vec3(centreX, wallHeight - 0.16f, z),
                         glm::vec3(9.4f, 0.32f, 0.26f), 0.0f, false, "site-beam");
            }
            // Skirting and cornice on the three walls of the room.
            addWallBands(scene, meshes, materials,
                         glm::vec3(centreX, 0.0f, -18.5f), glm::vec3(9.0f, 0.0f, 0.7f), 0.0f);
            for (int side = -1; side <= 1; side += 2) {
                addWallBands(scene, meshes, materials,
                             glm::vec3(centreX + 4.5f * static_cast<float>(side), 0.0f, -13.0f),
                             glm::vec3(0.7f, 0.0f, 11.0f), 0.0f);
            }
            // Sandbag emplacement guarding the open side of the site.
            for (int bag = 0; bag < 4; ++bag) {
                const float x = centreX - 2.4f + 1.6f * static_cast<float>(bag);
                addDecor(scene, meshes, materials.sandbag,
                         glm::vec3(x, 0.30f, -8.4f), glm::vec3(1.55f, 0.60f, 0.85f), 0.0f, false,
                         "sandbags");
                if (bag < 3) {
                    addDecor(scene, meshes, materials.sandbag,
                             glm::vec3(x + 0.8f, 0.85f, -8.4f), glm::vec3(1.55f, 0.55f, 0.80f),
                             0.0f, false, "sandbags");
                }
            }
        }

        // A soffit band around the inside of the perimeter, so the yard reads as
        // the inside of a hall with a high roof rather than as open ground.
        const float soffitY = wallHeight - 0.35f;
        addDecor(scene, meshes, materials.wall, glm::vec3(0.0f, soffitY, -halfZ + 1.6f),
                 glm::vec3(halfX * 2.0f, 0.50f, 3.2f), 0.0f, false, "soffit-north");
        addDecor(scene, meshes, materials.wall, glm::vec3(0.0f, soffitY, halfZ - 1.6f),
                 glm::vec3(halfX * 2.0f, 0.50f, 3.2f), 0.0f, false, "soffit-south");
        addDecor(scene, meshes, materials.wall, glm::vec3(-halfX + 1.6f, soffitY, 0.0f),
                 glm::vec3(3.2f, 0.50f, halfZ * 2.0f), 0.0f, false, "soffit-west");
        addDecor(scene, meshes, materials.wall, glm::vec3(halfX - 1.6f, soffitY, 0.0f),
                 glm::vec3(3.2f, 0.50f, halfZ * 2.0f), 0.0f, false, "soffit-east");

        // Roof beams spanning the hall, high enough to walk under.
        for (int beam = 0; beam < 6; ++beam) {
            const float z = -17.0f + 7.0f * static_cast<float>(beam);
            addDecor(scene, meshes, materials.metal, glm::vec3(0.0f, wallHeight - 0.22f, z),
                     glm::vec3(halfX * 2.0f, 0.34f, 0.30f), 0.0f, false, "roof-beam");
        }

        // Pipe runs along both sides and across the roof, with brackets.
        for (int side = -1; side <= 1; side += 2) {
            const float x = side * (halfX - 3.4f);
            addDecor(scene, meshes, materials.metal, glm::vec3(x, wallHeight - 0.75f, 0.0f),
                     glm::vec3(0.46f, 0.46f, halfZ * 1.85f), 0.0f, false, "duct-run");
            addDecor(scene, meshes, materials.hazard,
                     glm::vec3(x + side * 0.40f, wallHeight - 1.20f, 0.0f),
                     glm::vec3(0.24f, 0.24f, halfZ * 1.85f), 0.0f, false, "duct-run");
        }
        for (int run = 0; run < 3; ++run) {
            const float z = -14.0f + 14.0f * static_cast<float>(run);
            addDecor(scene, meshes, materials.metal, glm::vec3(0.0f, wallHeight - 0.62f, z),
                     glm::vec3(halfX * 1.9f, 0.34f, 0.34f), 0.0f, false, "duct-cross");
        }

        // Skirting and cornice along the perimeter and the mid wall.
        addWallBands(scene, meshes, materials, glm::vec3(0.0f, 0.0f, -halfZ),
                     glm::vec3(halfX * 2.0f, 0.0f, wallThickness), 0.0f);
        addWallBands(scene, meshes, materials, glm::vec3(0.0f, 0.0f, halfZ),
                     glm::vec3(halfX * 2.0f, 0.0f, wallThickness), 0.0f);
        addWallBands(scene, meshes, materials, glm::vec3(-halfX, 0.0f, 0.0f),
                     glm::vec3(wallThickness, 0.0f, halfZ * 2.0f), 0.0f);
        addWallBands(scene, meshes, materials, glm::vec3(halfX, 0.0f, 0.0f),
                     glm::vec3(wallThickness, 0.0f, halfZ * 2.0f), 0.0f);

        // Door frames around the three mid wall openings.
        addDoorFrame(scene, meshes, materials, -22.0f, -16.0f, 0.0f, wallHeight);
        addDoorFrame(scene, meshes, materials, -8.0f, 8.0f, 0.0f, wallHeight);
        addDoorFrame(scene, meshes, materials, 16.0f, 22.0f, 0.0f, wallHeight);

        // Crates get banded edges, and the barrier walls a cap, so no surface is
        // a bare slab.
        for (const Cover& cover : covers) {
            if (!cover.crate) {
                addDecor(scene, meshes, materials.metal,
                         cover.position + glm::vec3(0.0f, cover.scale.y * 0.5f + 0.03f, 0.0f),
                         glm::vec3(cover.scale.x + 0.08f, 0.10f, cover.scale.z + 0.08f), 0.0f,
                         true, "barrier-cap");
            } else {
                for (int band = -1; band <= 1; band += 2) {
                    addDecor(scene, meshes, materials.metal,
                             cover.position + glm::vec3(0.0f, band * cover.scale.y * 0.28f, 0.0f),
                             glm::vec3(cover.scale.x + 0.04f, 0.09f, cover.scale.z + 0.04f),
                             0.0f, false, "crate-band");
                }
            }
        }
    }


        // Covered arcades along both perimeter lanes: pillars carrying a roof,
        // so the side routes are corridors rather than open ground. Decoration,
        // so the lane keeps the width it always had.
        for (int side = -1; side <= 1; side += 2) {
            const float x = side * (halfX - 3.2f);
            for (int pillar = 0; pillar < 6; ++pillar) {
                const float z = -17.5f + 7.0f * static_cast<float>(pillar);
                addDecor(scene, meshes, materials.metal, glm::vec3(x, 1.85f, z),
                         glm::vec3(0.44f, 3.70f, 0.44f), 0.0f, false, "arcade-pillar");
                addDecor(scene, meshes, materials.metal, glm::vec3(x, 3.72f, z),
                         glm::vec3(0.70f, 0.26f, 0.70f), 0.0f, false, "arcade-capital");
            }
            addDecor(scene, meshes, materials.wall,
                     glm::vec3(x, 3.98f, 0.0f), glm::vec3(3.0f, 0.28f, halfZ * 1.9f), 0.0f, false,
                     "arcade-roof");
            // A low parapet on the open side of the arcade.
            addDecor(scene, meshes, materials.wall,
                     glm::vec3(x - side * 1.35f, 0.52f, 0.0f),
                     glm::vec3(0.30f, 1.04f, halfZ * 1.9f), 0.0f, false, "arcade-parapet");
        }

        // A catwalk over the mid doorway, on four legs, which gives the middle
        // of the map something above eye level to read.
        addDecor(scene, meshes, materials.metal, glm::vec3(0.0f, 3.55f, 0.0f),
                 glm::vec3(14.0f, 0.30f, 2.6f), 0.0f, false, "catwalk");
        for (int leg = 0; leg < 4; ++leg) {
            const float x = (leg < 2) ? -6.2f : 6.2f;
            const float z = (leg % 2 == 0) ? -1.0f : 1.0f;
            addDecor(scene, meshes, materials.metal, glm::vec3(x, 1.7f, z),
                     glm::vec3(0.26f, 3.4f, 0.26f), 0.0f, false, "catwalk-leg");
        }
        for (int rail = -1; rail <= 1; rail += 2) {
            addDecor(scene, meshes, materials.hazard, glm::vec3(0.0f, 4.30f, rail * 1.28f),
                     glm::vec3(14.0f, 0.10f, 0.10f), 0.0f, false, "catwalk-rail");
            addDecor(scene, meshes, materials.hazard, glm::vec3(0.0f, 3.95f, rail * 1.28f),
                     glm::vec3(14.0f, 0.08f, 0.08f), 0.0f, false, "catwalk-rail");
        }

    // Lamps light the two sites and the mid.
    addLampPost(scene, world, meshes, materials, glm::vec3(-18.0f, 0.0f, -10.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(18.0f, 0.0f, -10.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(-10.5f, 0.0f, 11.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(9.5f, 0.0f, -4.0f));

    SpawnPoint spawn;
    spawn.feetPosition = glm::vec3(0.0f, 0.0f, 18.0f);
    spawn.yawDegrees = -90.0f;  // facing north, towards the sites
    spawn.pitchDegrees = 0.0f;

    SF_INFO("Map: %zu collision boxes, sites at (%.1f, %.1f) and (%.1f, %.1f)", world.boxCount(),
            static_cast<double>(local.siteA.x), static_cast<double>(local.siteA.z),
            static_cast<double>(local.siteB.x), static_cast<double>(local.siteB.z));
    return spawn;
}

} // namespace sf
