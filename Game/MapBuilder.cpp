#include "MapBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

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
/// collided as its own rotated box, so a prop turned on an angle blocks only the
/// floor it stands on.
void addCollider(CollisionWorld& world, const glm::vec3& position, const glm::vec3& scale,
                 float yawDegrees) {
    // The collider is the prop's own box, rotated with it. This used to be the
    // enclosing axis-aligned box, which for a prop turned 45 degrees blocked
    // almost twice the floor area it occupies and stopped the player short of a
    // corner that looked clear.
    const float radians = yawDegrees * 3.14159265f / 180.0f;
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    Obb box;
    box.center = position;
    box.halfExtents = scale * 0.5f;
    box.axes = glm::mat3(glm::vec3(c, 0.0f, -s), glm::vec3(0.0f, 1.0f, 0.0f),
                         glm::vec3(s, 0.0f, c));
    world.addObb(box);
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


namespace {

/// Merges the static props that share a material into one mesh each, so a map
/// made of hundreds of boxes is drawn in a handful of calls instead of one per
/// box. The collision world is built separately and is untouched: this changes
/// only what the renderer sees. Skinned entities are skipped, which is why the
/// joint palette is the test.
void mergeStaticGeometry(Scene& scene, GpuResources& resources) {
    // A merged batch has one bounding sphere, so props that used to be culled
    // individually are drawn whenever any of their group is on screen. Batching
    // within a spatial cell restores that granularity at the price of a few more
    // draws; SF_BATCH_CELL sets the cell size in metres and 0 keeps one batch per
    // material, which is what the frame count prefers.
    const char* cellSetting = std::getenv("SF_BATCH_CELL");
    const float cellSize = cellSetting != nullptr ? std::max(0.0f, float(std::atof(cellSetting))) : 0.0f;
    struct Group {
        uint32_t material = 0;
        long long cell = 0;
        MeshData merged;
        std::vector<EntityId> members;
    };
    std::vector<Group> groups;
    std::vector<EntityId> candidates;
    for (EntityId id = 0; id < scene.entityCount(); ++id) {
        const Entity& entity = scene.entity(id);
        if (!entity.hasMesh || !entity.renderer.visible) continue;
        if (entity.jointPalette != nullptr) continue;
        candidates.push_back(id);
    }
    if (candidates.size() < 2) return;

    for (EntityId id : candidates) {
        const Entity& entity = scene.entity(id);
        const MeshData& source = resources.meshSource(entity.renderer.mesh);
        if (source.vertices.empty()) continue;
        long long cell = 0;
        if (cellSize > 0.0f) {
            const glm::vec3 at = entity.transform.position;
            cell = static_cast<long long>(std::floor(at.x / cellSize)) * 100000 +
                   static_cast<long long>(std::floor(at.z / cellSize));
        }
        Group* group = nullptr;
        for (Group& existing : groups) {
            if (existing.material == entity.renderer.material && existing.cell == cell) {
                group = &existing;
                break;
            }
        }
        if (group == nullptr) {
            groups.push_back(Group{});
            group = &groups.back();
            group->material = entity.renderer.material;
            group->cell = cell;
        }
        const glm::mat4 model = entity.transform.matrix();
        const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));
        const uint32_t base = static_cast<uint32_t>(group->merged.vertices.size());
        for (const Vertex& vertex : source.vertices) {
            Vertex moved = vertex;
            moved.position = glm::vec3(model * glm::vec4(vertex.position, 1.0f));
            moved.normal = glm::normalize(normalMatrix * vertex.normal);
            group->merged.vertices.push_back(moved);
        }
        for (uint32_t index : source.indices) {
            group->merged.indices.push_back(base + index);
        }
        group->members.push_back(id);
    }

    int batches = 0;
    for (Group& group : groups) {
        if (group.members.size() < 2) continue;
        glm::vec3 min(std::numeric_limits<float>::max());
        glm::vec3 max(-std::numeric_limits<float>::max());
        for (const Vertex& vertex : group.merged.vertices) {
            min = glm::min(min, vertex.position);
            max = glm::max(max, vertex.position);
        }
        group.merged.boundsCenter = (min + max) * 0.5f;
        group.merged.boundsRadius = glm::length(max - min) * 0.5f;
        const uint32_t mesh = resources.addMesh(group.merged);
        const EntityId id = scene.createEntity("static-batch");
        Entity& batch = scene.entity(id);
        batch.hasMesh = true;
        batch.renderer.mesh = mesh;
        batch.renderer.material = group.material;
        batch.worldBoundsCenter = group.merged.boundsCenter;
        batch.worldBoundsRadius = group.merged.boundsRadius;
        for (EntityId member : group.members) {
            scene.entity(member).renderer.visible = false;
        }
        ++batches;
        SF_INFO("Static batch: %zu props into one mesh, %zu triangles", group.members.size(),
                group.merged.indices.size() / 3);
    }
    SF_INFO("Static batching: %d batches from %zu props", batches, candidates.size());
}

} // namespace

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

    const float wallHeight = 5.0f;
    const float wallThickness = 0.6f;

    Material concrete = scene.material(materials.floor);
    concrete.albedoTexture = resources.addTexture(
        textures::concrete(512, 9017u, glm::vec3(0.53f, 0.55f, 0.57f), 2.0f, 0.24f), useAnisotropy);
    concrete.normalTexture = concrete.roughnessTexture = 0;
    concrete.tint = glm::vec3(1.0f);
    concrete.bumpStrength = 0.12f;
    concrete.uvScale = 1.1f;
    const uint32_t concreteId = scene.addMaterial(concrete);
    Material paint = concrete;
    paint.albedoTexture = resources.addTexture(
        textures::concrete(512, 1736u, glm::vec3(0.37f, 0.51f, 0.47f), 1.0f, 0.04f), useAnisotropy);
    paint.uvScale = 0.72f;
    const uint32_t paintId = scene.addMaterial(paint);
    Material steel = scene.material(materials.metal);
    steel.tint = glm::vec3(0.72f, 0.83f, 1.0f);
    const uint32_t steelId = scene.addMaterial(steel);

    // Floor patches share the wall concrete texture. No additional collision
    // or shadow passes: the walkable plane still defines the whole yard.
    addDecor(scene, meshes, concreteId, {0.0f, 0.001f, 5.0f}, {9.3f, 0.012f, 12.9f}, 0.0f, false, "mid-floor");
    addDecor(scene, meshes, concreteId, {-18.5f, 0.001f, -13.3f}, {9.0f, 0.012f, 10.2f}, 0.0f, false, "loading-floor");
    addDecor(scene, meshes, paintId, {17.0f, 0.001f, 5.1f}, {10.0f, 0.012f, 10.0f}, 0.0f, false, "office-floor");

    // ---------------------------------------------------------------------
    // Yard: the layout from Docs/MAP_DESIGN.md. Walls are axis aligned runs in
    // world metres; a run becomes one box and one collider. The gaps between
    // runs are the doors, so a door is the absence of a wall rather than a
    // special case.
    // ---------------------------------------------------------------------
    struct WallRun {
        float x0, z0, x1, z1;
        const char* name;
    };
    const WallRun wallRuns[] = {
        // perimeter
        {-32.0f, -30.0f, 32.0f, -29.4f, "wall-north"},
        {-32.0f, 29.4f, 32.0f, 30.0f, "wall-south"},
        {-32.0f, -30.0f, -31.4f, 30.0f, "wall-west"},
        {31.4f, -30.0f, 32.0f, 30.0f, "wall-east"},

        // Returns corridor: both defenders exit east, then turn west for B.
        {-32.0f, -23.4f, 9.5f, -22.8f, "returns-wall"},

        // the wall across the attacker half: a west gap to B Long, an east gap
        // to A Short and mid. Neither gap looks into the middle of the map.
        {-32.0f, 17.7f, -22.0f, 18.3f, "spawn-wall-w"},
        {-12.0f, 17.7f, 6.0f, 18.3f, "spawn-wall-c"},
        {16.0f, 17.7f, 32.0f, 18.3f, "spawn-wall-e"},

        // mid corridor: doors to B Tunnel and A Connector at z -2..2, a door to
        // the attacker side at z 12
        {-5.6f, -6.0f, -5.0f, -2.0f, "mid-wall-w1"},
        {-5.6f, 2.0f, -5.0f, 12.0f, "mid-wall-w2"},
        {5.0f, -6.0f, 5.6f, -2.0f, "mid-wall-e1"},
        {5.0f, 2.0f, 5.6f, 12.0f, "mid-wall-e2"},
        {-6.0f, 11.4f, -2.0f, 12.0f, "mid-door-w"},
        {2.0f, 11.4f, 6.0f, 12.0f, "mid-door-e"},

        // A site: open to the south, a door in the west wall from A Connector
        {11.0f, -1.0f, 16.0f, -0.4f, "a-wall-n1"},
        {19.4f, -1.0f, 23.0f, -0.4f, "a-wall-n2"},
        {22.4f, -1.0f, 23.0f, 12.0f, "a-wall-e"},
        {11.0f, -1.0f, 11.6f, -0.6f, "a-wall-w1"},
        {11.0f, 2.4f, 11.6f, 12.0f, "a-wall-w2"},

        // A Short: from the east gap in the spawn wall to the south of A
        {12.0f, 12.0f, 12.6f, 18.0f, "a-short-w"},
        {16.0f, 12.0f, 16.6f, 18.0f, "a-short-e"},

        // B site: open to the south, a door in the east wall from B Tunnel
        {-24.0f, -20.0f, -19.4f, -19.4f, "b-wall-n1"},
        {-16.2f, -20.0f, -12.0f, -19.4f, "b-wall-n2"},
        {-24.0f, -20.0f, -23.4f, -8.0f, "b-wall-w"},
        {-12.6f, -20.0f, -12.0f, -16.0f, "b-wall-e1"},
        {-12.6f, -12.0f, -12.0f, -8.0f, "b-wall-e2"},
        {-24.0f, -8.0f, -19.6f, -7.4f, "b-door-w"},
        {-16.4f, -8.0f, -12.0f, -7.4f, "b-door-e"},

        // B Long: from the west gap in the spawn wall to the south of B
        {-24.0f, 4.0f, -23.4f, 18.0f, "b-long-w"},
        {-16.6f, 4.0f, -16.0f, 18.0f, "b-long-e"},

        // B Tunnel: west out of mid, then north into the east side of B
        {-8.6f, -2.0f, -5.6f, -1.4f, "b-tunnel-n"},
        {-10.6f, 2.0f, -5.6f, 2.6f, "b-tunnel-s"},
        {-12.6f, -12.0f, -12.0f, -2.0f, "b-tunnel-w"},
        {-8.6f, -16.0f, -8.0f, -2.0f, "b-tunnel-e"},
    };
    for (const WallRun& run : wallRuns) {
        const float sizeX = std::max(run.x1 - run.x0, wallThickness);
        const float sizeZ = std::max(run.z1 - run.z0, wallThickness);
        const glm::vec3 pos((run.x0 + run.x1) * 0.5f, wallHeight * 0.5f, (run.z0 + run.z1) * 0.5f);
        const glm::vec3 size(sizeX, wallHeight, sizeZ);
        const EntityId id = scene.createEntity(run.name);
        Entity& entity = scene.entity(id);
        entity.transform.position = pos;
        entity.worldBoundsCenter = pos;
        entity.worldBoundsRadius = glm::length(size) * 0.5f;
        MeshData wallMesh = makeBoxMesh(size);
        for (Vertex& vertex : wallMesh.vertices) {
            const glm::vec3 worldPos = vertex.position + pos;
            if (std::abs(vertex.normal.x) > 0.5f) vertex.uv = {worldPos.z, worldPos.y};
            else if (std::abs(vertex.normal.z) > 0.5f) vertex.uv = {worldPos.x, worldPos.y};
            else vertex.uv = {worldPos.x, worldPos.z};
            vertex.uv *= 0.23f;
        }
        const std::string name(run.name);
        uint32_t surface = materials.wall;
        if (name.rfind("mid-", 0) == 0) surface = concreteId;
        if (name.rfind("a-", 0) == 0) surface = paintId;
        if (name.rfind("b-wall-", 0) == 0 || name.rfind("b-long-", 0) == 0) surface = steelId;
        if (name.rfind("b-tunnel-", 0) == 0 || name == "returns-wall") surface = concreteId;
        scene.setMesh(id, resources.addMesh(wallMesh), surface, true);
        addCollider(world, pos, size, 0.0f);
    }

    // Bomb sites.
    BombSites local;
    local.siteA = glm::vec3(17.0f, 0.0f, 5.0f);
    local.siteB = glm::vec3(-18.0f, 0.0f, -14.0f);
    if (sites) *sites = local;
    auto sitePlate = [&](const glm::vec3& position, const char* name) {
        const EntityId id = scene.createEntity(name);
        Entity& entity = scene.entity(id);
        entity.transform.position = position + glm::vec3(0.0f, 0.03f, 0.0f);
        entity.transform.scale = glm::vec3(3.4f, 0.06f, 3.4f);
        entity.worldBoundsCenter = entity.transform.position;
        entity.worldBoundsRadius = 2.4f;
        scene.setMesh(id, meshes.box, materials.metal, false);
    };
    sitePlate(local.siteA, "site-a-plate");
    sitePlate(local.siteB, "site-b-plate");

    // Cover, placed by what it protects: 0.9 m sandbags hide a crouch, 1.1 m
    // crates hide a crouch and expose a head, 1.4 m barriers leave the chest
    // exposed, pillars block sight entirely.
    struct Cover {
        glm::vec3 position;
        glm::vec3 scale;
        bool crate;
    };
    const Cover covers[] = {
        // mid doors approach: a barrier on the near side of the chokepoint
        {{-4.0f, 0.70f, 9.4f}, {2.6f, 1.4f, 0.7f}, false},
        {{4.0f, 0.70f, 9.4f}, {2.6f, 1.4f, 0.7f}, false},
        // mid cross: two pillars that break the long sightline
        {{-2.6f, 1.60f, -3.2f}, {0.9f, 3.2f, 0.9f}, false},
        {{1.7f, 1.60f, -3.2f}, {0.9f, 3.2f, 0.9f}, false},
        // A Short: crates on the approach, nothing inside the corridor
        {{13.0f, 0.55f, 14.6f}, {1.5f, 1.1f, 1.1f}, true},
        {{15.4f, 0.55f, 13.4f}, {1.3f, 1.1f, 1.1f}, true},
        // A site: cover for a post-plant hold
        {{14.4f, 0.55f, 2.2f}, {1.6f, 1.1f, 1.2f}, true},
        {{20.0f, 0.70f, 7.6f}, {2.4f, 1.4f, 0.7f}, false},
        {{17.4f, 0.55f, 9.0f}, {1.4f, 1.1f, 1.1f}, true},
        // B Long: sandbags either side of the doors, pillars down the lane
        {{-22.6f, 0.45f, 6.0f}, {1.6f, 0.9f, 0.8f}, false},
        {{-22.6f, 0.45f, 1.0f}, {1.6f, 0.9f, 0.8f}, false},
        {{-19.4f, 1.60f, -2.0f}, {0.9f, 3.2f, 0.9f}, false},
        // B site: more cover than A, better for a retake
        {{-20.4f, 0.55f, -16.6f}, {1.6f, 1.1f, 1.2f}, true},
        {{-16.2f, 0.55f, -12.2f}, {1.6f, 1.1f, 1.2f}, true},
        {{-21.6f, 0.70f, -10.0f}, {2.2f, 1.4f, 0.7f}, false},
        {{-13.6f, 0.45f, -12.6f}, {1.8f, 0.9f, 0.8f}, false},
        // B Tunnel: one crate at the corner
        {{-11.6f, 0.55f, 1.2f}, {1.0f, 1.1f, 1.1f}, true},
    };
    for (const Cover& cover : covers) {
        addBox(scene, world, meshes, cover.crate ? materials.crate : materials.wall,
               cover.position, cover.scale, 0.0f, true, "cover");
    }

    // ---------------------------------------------------------------------
    // The catwalk: the only high ground. A platform over the mid crossing,
    // reached by six steps from the south, open on three sides so holding it
    // costs the player their attention.
    // ---------------------------------------------------------------------
    const float catwalkTop = 2.4f;
    addBox(scene, world, meshes, materials.metal,
           glm::vec3(0.0f, catwalkTop - 0.15f, -9.0f), glm::vec3(12.0f, 0.30f, 6.0f), 0.0f, true,
           "catwalk-deck");
    for (int step = 0; step < 6; ++step) {
        const float height = catwalkTop * static_cast<float>(step + 1) / 6.0f;
        const float z = -1.875f - 0.75f * static_cast<float>(step);
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(3.8f, height * 0.5f, z), glm::vec3(2.3f, height, 0.75f), 0.0f, false,
               "catwalk-step");
    }
    // Rails along the two open sides, at knee and chest height.
    for (int side = -1; side <= 1; side += 2) {
        addBox(scene, world, meshes, materials.hazard,
               glm::vec3(side * 5.9f, catwalkTop + 0.55f, -9.0f),
               glm::vec3(0.12f, 0.12f, 6.0f), 0.0f, false, "catwalk-rail");
        addBox(scene, world, meshes, materials.hazard,
               glm::vec3(side * 5.9f, catwalkTop + 1.05f, -9.0f),
               glm::vec3(0.12f, 0.12f, 6.0f), 0.0f, false, "catwalk-rail");
    }
    // Support legs, so the deck does not float.
    for (int leg = 0; leg < 4; ++leg) {
        const float x = (leg < 2) ? -5.4f : 5.4f;
        const float z = (leg % 2 == 0) ? -6.4f : -11.6f;
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(x, catwalkTop * 0.5f, z), glm::vec3(0.30f, catwalkTop, 0.30f), 0.0f, false,
               "catwalk-leg");
    }

    // High overhead dressing stays clear of both the walkable ground and
    // the catwalk. These roofs do not change the baked ground routes.
    addDecor(scene, meshes, steelId, {0.0f, 5.13f, 4.0f}, {10.6f, 0.24f, 15.0f}, 0.0f, false, "mid-roof");
    addDecor(scene, meshes, steelId, {-10.4f, 5.12f, -6.6f}, {4.9f, 0.24f, 16.0f}, 0.0f, false, "tunnel-roof");
    addDecor(scene, meshes, steelId, {8.1f, 5.12f, 0.6f}, {6.4f, 0.24f, 4.0f}, 0.0f, false, "connector-roof");
    addDecor(scene, meshes, steelId, {-18.0f, 5.12f, -14.0f}, {12.0f, 0.24f, 12.0f}, 0.0f, false, "loading-roof");
    addDecor(scene, meshes, concreteId, {16.9f, 5.12f, 1.4f}, {12.1f, 0.24f, 4.8f}, 0.0f, false, "office-canopy");
    addDoorFrame(scene, meshes, materials, -2.0f, 2.0f, 11.7f, 5.0f);
    addDoorFrame(scene, meshes, materials, -19.6f, -16.4f, -7.7f, 5.0f);
    addDoorFrame(scene, meshes, materials, 16.0f, 19.4f, -0.7f, 5.0f);
    addDecor(scene, meshes, materials.metal, {-4.78f, 3.45f, 6.7f}, {0.16f, 0.19f, 9.0f}, 0.0f, false, "mid-conduit");
    addDecor(scene, meshes, materials.lamp, {0.0f, 4.89f, 4.0f}, {2.2f, 0.06f, 0.18f}, 0.0f, false, "mid-fixture");
    addDecor(scene, meshes, materials.lamp, {-10.4f, 4.89f, -7.0f}, {0.18f, 0.06f, 2.0f}, 0.0f, false, "tunnel-fixture");
    addDecor(scene, meshes, materials.crate, {-18.0f, 3.94f, -19.38f}, {11.5f, 0.65f, 0.08f}, 0.0f, false, "loading-timber-band");

    // Lamps light the two sites and the mid.
    addLampPost(scene, world, meshes, materials, glm::vec3(-22.8f, 0.0f, -10.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(18.0f, 0.0f, -10.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(-10.5f, 0.0f, 11.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(9.5f, 0.0f, -4.0f));

    SpawnPoint spawn;
    spawn.feetPosition = glm::vec3(0.0f, 0.0f, 26.0f);
    spawn.yawDegrees = -24.0f;  // face the exit toward A Short
    spawn.pitchDegrees = 0.0f;

    // One draw per material for the static world instead of one per prop.
    mergeStaticGeometry(scene, resources);

    SF_INFO("Map: %zu collision boxes, sites at (%.1f, %.1f) and (%.1f, %.1f)", world.boxCount(),
            static_cast<double>(local.siteA.x), static_cast<double>(local.siteA.z),
            static_cast<double>(local.siteB.x), static_cast<double>(local.siteB.z));
    return spawn;
}


// ---------------------------------------------------------------------------
// Foundry: the second match map. An original layout, not a Yard variant: a
// furnace block in the middle forces both sides around it, the two lanes are
// joined by a walkway along the east wall, and each site has one tight entrance
// and one wide one.
// ---------------------------------------------------------------------------
SpawnPoint buildFoundryMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                           bool useAnisotropy, ArenaHandles* handles, BombSites* sites) {
    scene.clear();
    world.clear();

    ArenaMeshes meshes;
    ArenaMaterials materials;
    makeArenaAssets(scene, resources, useAnisotropy, &meshes, &materials);

    Material heldWeaponMaterial;
    heldWeaponMaterial.albedoTexture = resources.addTexture(textures::gunmetal(512, 31337u),
                                                            useAnisotropy);
    heldWeaponMaterial.bumpStrength = 0.18f;
    heldWeaponMaterial.roughness = 0.54f;
    heldWeaponMaterial.specular = 0.28f;
    heldWeaponMaterial.tint = glm::vec3(1.00f, 1.01f, 1.04f);
    heldWeaponMaterial.uvScale = 6.0f;
    if (handles) {
        handles->boxMesh = meshes.box;
        handles->weaponMaterial = scene.addMaterial(heldWeaponMaterial);
        handles->targetMaterial = materials.crate;
    }

    // Ground: 72 by 56 metres, so the lanes are longer than Yard's and the
    // furnace block in the middle is the only thing between the two spawns.
    {
        const EntityId id = scene.createEntity("ground");
        Entity& entity = scene.entity(id);
        entity.transform.position = glm::vec3(0.0f, -0.5f, 0.0f);
        entity.transform.scale = glm::vec3(72.0f, 1.0f, 56.0f);
        scene.setMesh(id, meshes.box, materials.floor, false);
        entity.worldBoundsCenter = glm::vec3(0.0f, -0.5f, 0.0f);
        entity.worldBoundsRadius = 46.0f;
        Aabb ground;
        ground.min = glm::vec3(-36.0f, -1.0f, -28.0f);
        ground.max = glm::vec3(36.0f, 0.0f, 28.0f);
        world.addBox(ground);
    }

    Material concrete = scene.material(materials.floor);
    concrete.albedoTexture = resources.addTexture(
        textures::concrete(512, 4411u, glm::vec3(0.46f, 0.45f, 0.44f), 2.0f, 0.30f), useAnisotropy);
    concrete.normalTexture = concrete.roughnessTexture = 0;
    concrete.tint = glm::vec3(1.0f);
    concrete.bumpStrength = 0.14f;
    concrete.uvScale = 1.2f;
    const uint32_t concreteId = scene.addMaterial(concrete);
    Material rust = concrete;
    rust.albedoTexture = resources.addTexture(
        textures::concrete(512, 8823u, glm::vec3(0.52f, 0.33f, 0.22f), 1.0f, 0.06f), useAnisotropy);
    rust.uvScale = 0.8f;
    const uint32_t rustId = scene.addMaterial(rust);
    Material steel = scene.material(materials.metal);
    steel.tint = glm::vec3(0.74f, 0.78f, 0.86f);
    const uint32_t steelId = scene.addMaterial(steel);

    const float wallHeight = 5.4f;
    const float wallThickness = 0.6f;

    // Outer shell, then the furnace block and the two lane walls. A gap between
    // runs is a door, the same rule Yard uses.
    struct WallRun {
        float x0, z0, x1, z1;
        const char* name;
    };
    const WallRun runs[] = {
        {-36.0f, -28.0f, 36.0f, -27.4f, "north-wall"},
        {-36.0f, 27.4f, 36.0f, 28.0f, "south-wall"},
        {-36.0f, -28.0f, -35.4f, 28.0f, "west-wall"},
        {35.4f, -28.0f, 36.0f, 28.0f, "east-wall"},
        // The furnace block: 18 by 14 in the middle, with a four metre gap on
        // each side that is the mid route, and a walled face to the north.
        {-9.0f, -7.0f, 9.0f, -6.4f, "furnace-north"},
        {-9.0f, 6.4f, 9.0f, 7.0f, "furnace-south"},
        {-9.0f, -7.0f, -8.4f, 7.0f, "furnace-west"},
        {8.4f, -7.0f, 9.0f, 7.0f, "furnace-east"},
        // Lane dividers, so the west and east routes are corridors rather than
        // open ground, with a door in each.
        {-24.0f, -14.0f, -23.4f, -2.0f, "west-lane-wall-s"},
        {-24.0f, 4.0f, -23.4f, 18.0f, "west-lane-wall-n"},
        {23.4f, -18.0f, 24.0f, -6.0f, "east-lane-wall-s"},
        {23.4f, 0.0f, 24.0f, 14.0f, "east-lane-wall-n"},
    };
    for (const WallRun& run : runs) {
        const glm::vec3 size(std::abs(run.x1 - run.x0), wallHeight,
                             std::abs(run.z1 - run.z0));
        const glm::vec3 pos((run.x0 + run.x1) * 0.5f, wallHeight * 0.5f,
                            (run.z0 + run.z1) * 0.5f);
        const EntityId id = scene.createEntity(run.name);
        Entity& entity = scene.entity(id);
        entity.transform.position = pos;
        entity.worldBoundsCenter = pos;
        entity.worldBoundsRadius = glm::length(size) * 0.5f;
        MeshData wallMesh = makeBoxMesh(size);
        for (Vertex& vertex : wallMesh.vertices) {
            const glm::vec3 worldPos = vertex.position + pos;
            if (std::abs(vertex.normal.x) > 0.5f) vertex.uv = {worldPos.z, worldPos.y};
            else if (std::abs(vertex.normal.z) > 0.5f) vertex.uv = {worldPos.x, worldPos.y};
            else vertex.uv = {worldPos.x, worldPos.z};
            vertex.uv *= 0.24f;
        }
        const std::string name(run.name);
        uint32_t surface = materials.wall;
        if (name.rfind("furnace-", 0) == 0) surface = rustId;
        else if (name.rfind("east-", 0) == 0) surface = steelId;
        else if (name.rfind("west-", 0) == 0) surface = concreteId;
        scene.setMesh(id, resources.addMesh(wallMesh), surface, true);
        addCollider(world, pos, size, 0.0f);
    }

    // Sites: A on the casting floor east of the furnace, B in the loading bay
    // west of it, so a defence that stacks one side leaves the other open.
    BombSites local;
    local.siteA = glm::vec3(17.0f, 0.0f, 0.0f);
    local.siteB = glm::vec3(-17.0f, 0.0f, 0.0f);
    if (sites) *sites = local;
    const auto sitePlate = [&](const glm::vec3& position, const char* name) {
        const EntityId id = scene.createEntity(name);
        Entity& entity = scene.entity(id);
        entity.transform.position = position + glm::vec3(0.0f, 0.03f, 0.0f);
        entity.transform.scale = glm::vec3(3.4f, 0.06f, 3.4f);
        entity.worldBoundsCenter = entity.transform.position;
        entity.worldBoundsRadius = 2.4f;
        scene.setMesh(id, meshes.box, materials.metal, false);
    };
    sitePlate(local.siteA, "site-a-plate");
    sitePlate(local.siteB, "site-b-plate");

    // Cover, placed by what it protects and where the routes meet.
    struct Cover {
        glm::vec3 position;
        glm::vec3 scale;
        bool crate;
    };
    const Cover covers[] = {
        // south approach into the furnace gap
        {{-4.6f, 0.70f, 12.0f}, {2.6f, 1.4f, 0.7f}, false},
        {{4.6f, 0.70f, 12.0f}, {2.6f, 1.4f, 0.7f}, false},
        {{0.0f, 1.60f, 9.6f}, {0.9f, 3.2f, 0.9f}, false},
        // the furnace gap itself: one crate each side of the opening
        {{-3.0f, 0.55f, 0.0f}, {1.4f, 1.1f, 1.1f}, true},
        {{3.0f, 0.55f, 0.0f}, {1.4f, 1.1f, 1.1f}, true},
        // north approach
        {{-5.2f, 0.70f, -12.0f}, {2.4f, 1.4f, 0.7f}, false},
        {{5.2f, 0.70f, -12.0f}, {2.4f, 1.4f, 0.7f}, false},
        // west lane: sandbags at the door, a pillar in the middle
        {{-24.0f, 0.45f, -3.0f}, {1.8f, 0.9f, 0.8f}, false},
        {{-28.0f, 1.60f, 4.0f}, {0.9f, 3.2f, 0.9f}, false},
        // east lane
        {{24.0f, 0.45f, -4.0f}, {1.8f, 0.9f, 0.8f}, false},
        {{29.0f, 1.60f, 6.0f}, {0.9f, 3.2f, 0.9f}, false},
        // A site: cover for the post-plant hold and for the retake
        {{14.0f, 0.55f, -3.4f}, {1.6f, 1.1f, 1.2f}, true},
        {{19.6f, 0.70f, 3.6f}, {2.4f, 1.4f, 0.7f}, false},
        {{17.0f, 0.55f, 4.6f}, {1.4f, 1.1f, 1.1f}, true},
        // B site
        {{-14.0f, 0.55f, 3.4f}, {1.6f, 1.1f, 1.2f}, true},
        {{-19.6f, 0.70f, -3.6f}, {2.4f, 1.4f, 0.7f}, false},
        {{-17.0f, 0.55f, -4.6f}, {1.4f, 1.1f, 1.1f}, true},
    };
    for (const Cover& cover : covers) {
        addBox(scene, world, meshes, cover.crate ? materials.crate : materials.wall,
               cover.position, cover.scale, 0.0f, true, "cover");
    }

    // The walkway along the east wall: high ground that sees both lanes, reached
    // by steps at the south end, open on the west side so holding it is exposed.
    const float walkwayTop = 2.2f;
    addBox(scene, world, meshes, materials.metal,
           glm::vec3(31.0f, walkwayTop - 0.15f, -2.0f), glm::vec3(4.0f, 0.30f, 26.0f), 0.0f,
           true, "walkway-deck");
    // The steps climb north onto the deck's south edge, so the top tread is the
    // one you step off onto the walkway, centred on the deck. Nine treads 0.9 m
    // deep: the navmesh bakes at 0.75 m cells, so a cell then sits inside a tread
    // instead of astride a riser, which is what gives bots a path up it, and the
    // capsule (0.72 m across) fits on a tread with 9 cm either side.
    for (int step = 0; step < 9; ++step) {
        const float height = walkwayTop * static_cast<float>(step + 1) / 9.0f;
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(31.0f, height * 0.5f, 11.45f + 0.9f * static_cast<float>(8 - step)),
               glm::vec3(2.4f, height, 0.9f), 0.0f, false, "walkway-step");
    }
    for (int leg = 0; leg < 4; ++leg) {
        const float z = (leg < 2) ? -13.0f : 9.0f;
        const float x = (leg % 2 == 0) ? 29.4f : 32.6f;
        addBox(scene, world, meshes, materials.metal,
               glm::vec3(x, walkwayTop * 0.5f, z), glm::vec3(0.30f, walkwayTop, 0.30f), 0.0f,
               false, "walkway-leg");
    }

    // The furnace block is eighteen metres of flat wall on each face, and from
    // the spawn it read as one orange slab. Buttresses break it into bays, a
    // plinth and a lintel give it a base and a top, and a pipe run with drops
    // gives the eye something at eye height. All boxes, all in the same batch.
    for (int face = 0; face < 4; ++face) {
        const bool alongX = face < 2;
        const float sign = (face % 2 == 0) ? 1.0f : -1.0f;
        for (int bay = 0; bay < 6; ++bay) {
            const float along = -7.5f + 3.0f * static_cast<float>(bay);
            const glm::vec3 position = alongX ? glm::vec3(along, 2.7f, sign * 7.25f)
                                              : glm::vec3(sign * 9.25f, 2.7f, along * 0.78f);
            addBox(scene, world, meshes, steelId, position,
                   alongX ? glm::vec3(0.45f, 5.4f, 0.5f) : glm::vec3(0.5f, 5.4f, 0.45f), 0.0f,
                   false, "furnace-buttress");
        }
        const glm::vec3 plinth = alongX ? glm::vec3(0.0f, 0.22f, sign * 7.35f)
                                        : glm::vec3(sign * 9.35f, 0.22f, 0.0f);
        addBox(scene, world, meshes, concreteId, plinth,
               alongX ? glm::vec3(18.8f, 0.45f, 0.7f) : glm::vec3(0.7f, 0.45f, 14.8f), 0.0f,
               false, "furnace-plinth");
        const glm::vec3 lintel = alongX ? glm::vec3(0.0f, 4.55f, sign * 7.3f)
                                        : glm::vec3(sign * 9.3f, 4.55f, 0.0f);
        addBox(scene, world, meshes, steelId, lintel,
               alongX ? glm::vec3(18.8f, 0.5f, 0.6f) : glm::vec3(0.6f, 0.5f, 14.8f), 0.0f,
               false, "furnace-lintel");
    }
    // Pipe run along the south face with three drops to the floor.
    addBox(scene, world, meshes, steelId, glm::vec3(0.0f, 3.2f, 7.55f),
           glm::vec3(16.0f, 0.26f, 0.26f), 0.0f, false, "furnace-pipe");
    for (int drop = -1; drop <= 1; ++drop) {
        addBox(scene, world, meshes, steelId,
               glm::vec3(static_cast<float>(drop) * 6.0f, 1.6f, 7.55f),
               glm::vec3(0.2f, 3.2f, 0.2f), 0.0f, false, "furnace-pipe-drop");
    }

    // Overhead dressing, clear of the walkable ground and of the walkway.
    // A roof seen from underneath is a black band when it is bare steel. Concrete
    // catches the lamps, and beams under it give the ceiling structure.
    addDecor(scene, meshes, concreteId, {0.0f, 5.5f, 0.0f}, {18.0f, 0.26f, 14.0f}, 0.0f, false, "furnace-roof");
    for (int beam = -1; beam <= 1; ++beam) {
        addDecor(scene, meshes, steelId, {0.0f, 5.2f, static_cast<float>(beam) * 3.6f},
                 {18.0f, 0.3f, 0.4f}, 0.0f, false, "furnace-beam");
    }
    addDecor(scene, meshes, rustId, {0.0f, 4.9f, 0.0f}, {6.0f, 0.5f, 4.0f}, 0.0f, false, "furnace-stack");
    addDecor(scene, meshes, concreteId, {17.0f, 5.5f, 0.0f}, {14.0f, 0.24f, 12.0f}, 0.0f, false, "casting-roof");
    addDecor(scene, meshes, concreteId, {-17.0f, 5.5f, 0.0f}, {14.0f, 0.24f, 12.0f}, 0.0f, false, "loading-roof");
    addDecor(scene, meshes, materials.lamp, {0.0f, 5.2f, 0.0f}, {2.4f, 0.06f, 0.18f}, 0.0f, false, "furnace-fixture");

    addLampPost(scene, world, meshes, materials, glm::vec3(-27.0f, 0.0f, 0.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(27.0f, 0.0f, 0.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(0.0f, 0.0f, 14.0f));
    addLampPost(scene, world, meshes, materials, glm::vec3(0.0f, 0.0f, -14.0f));

    SpawnPoint spawn;
    spawn.feetPosition = glm::vec3(0.0f, 0.0f, 24.0f);
    spawn.yawDegrees = -90.0f;  // face north up the furnace gap
    spawn.pitchDegrees = 0.0f;

    mergeStaticGeometry(scene, resources);

    SF_INFO("Map: %zu collision boxes, sites at (%.1f, %.1f) and (%.1f, %.1f)", world.boxCount(),
            static_cast<double>(local.siteA.x), static_cast<double>(local.siteA.z),
            static_cast<double>(local.siteB.x), static_cast<double>(local.siteB.z));
    return spawn;
}

} // namespace sf
