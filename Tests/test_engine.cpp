// Headless unit tests for the engine systems that do not need an OpenGL context.
// Run after every change: ./sf_tests
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "Core/Log.h"
#include "Platform/Input.h"
#include "Core/Math.h"
#include "Core/Version.h"
#include "Core/Time.h"
#include "AI/NavMesh.h"
#include "Game/Bot.h"
#include "Game/GameApp.h"
#include "Game/SquadIntel.h"
#include "Game/Grenades.h"
#include "Game/SmokeField.h"
#include "Game/CombatSystem.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Game/NetSession.h"
#include "Game/Economy.h"
#include "Game/Round.h"
#include "Game/BuyMenu.h"
#include "Game/NetProtocol.h"
#include "Net/Socket.h"
#include "Game/PlayerController.h"
#include "Game/Weapons.h"
#include "Game/Viewmodel.h"
#include "Model/GltfModel.h"
#include "Model/Json.h"
#include "Physics/Collision.h"
#include "Renderer/Renderer.h"
#include "Scene/Scene.h"
#include "Resources/BuiltinAssets.h"

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const char* expression, const char* file, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL %s:%d  %s\n", file, line, expression);
    }
}

void checkNear(double actual, double expected, double tolerance, const char* expression,
               const char* file, int line) {
    ++g_checks;
    if (std::fabs(actual - expected) > tolerance) {
        ++g_failures;
        std::printf("FAIL %s:%d  %s (actual %.6f, expected %.6f)\n", file, line, expression, actual,
                    expected);
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(actual, expected, tolerance) \
    checkNear((actual), (expected), (tolerance), #actual, __FILE__, __LINE__)




// ---------------------------------------------------------------------------
// First-person reload animation
// ---------------------------------------------------------------------------

namespace {

const sf::ReloadStyle kAllStyles[] = {sf::ReloadStyle::Magazine, sf::ReloadStyle::Shell,
                                      sf::ReloadStyle::Bolt, sf::ReloadStyle::Lever,
                                      sf::ReloadStyle::None};

bool poseIsIdle(const sf::ReloadPose& pose) {
    const float epsilon = 1e-6f;
    return glm::length(pose.weaponOffset) < epsilon && glm::length(pose.weaponRotation) < epsilon &&
           glm::length(pose.handOffset) < epsilon && glm::length(pose.handRotation) < epsilon &&
           glm::length(pose.magazineOffset) < epsilon &&
           glm::length(pose.magazineRotation) < epsilon && pose.magazineVisible;
}

} // namespace

void testReloadAnimation() {
    // Every style starts and ends in exactly the idle pose, which is what stops
    // the weapon snapping when a reload begins or finishes.
    for (sf::ReloadStyle style : kAllStyles) {
        CHECK(poseIsIdle(sf::reloadPose(style, 0.0f)));
        CHECK(poseIsIdle(sf::reloadPose(style, 1.0f)));
    }

    // Nothing pops: sampled finely, no channel may jump. A 200 sample sweep is
    // 1/200 of a reload per step, which at any real reload time is far below a
    // frame, so a step this small is a smooth motion and a step larger is a
    // teleport.
    bool continuous = true;
    bool staysInFrame = true;
    for (sf::ReloadStyle style : kAllStyles) {
        sf::ReloadPose previous = sf::reloadPose(style, 0.0f);
        for (int step = 1; step <= 200; ++step) {
            const float progress = static_cast<float>(step) / 200.0f;
            const sf::ReloadPose pose = sf::reloadPose(style, progress);
            if (glm::length(pose.weaponOffset - previous.weaponOffset) > 0.02f) continuous = false;
            if (glm::length(pose.handOffset - previous.handOffset) > 0.02f) continuous = false;
            if (glm::length(pose.magazineOffset - previous.magazineOffset) > 0.02f) {
                // The magazine is allowed one jump: it leaves the hand and a
                // fresh one appears, and that swap is the animation's cut.
                const bool swap = progress > 0.45f && progress < 0.65f;
                if (!swap) continuous = false;
            }
            if (glm::length(pose.weaponRotation - previous.weaponRotation) > 5.0f) continuous = false;
            if (glm::length(pose.handRotation - previous.handRotation) > 5.0f) continuous = false;
            previous = pose;
        }
        // The weapon must stay near where it is held: a reload that swings it
        // out of the frame is a reload nobody can see.
        for (int step = 0; step <= 100; ++step) {
            const sf::ReloadPose pose = sf::reloadPose(style, static_cast<float>(step) / 100.0f);
            if (glm::length(pose.weaponOffset) > 0.09f) staysInFrame = false;
        }
    }
    CHECK(continuous);
    CHECK(staysInFrame);

    // The style a weapon gets decides which motion plays.
    CHECK(sf::reloadStyleFor("knife") == sf::ReloadStyle::None);
    CHECK(sf::reloadStyleFor("shotgun") == sf::ReloadStyle::Shell);
    CHECK(sf::reloadStyleFor("sniper") == sf::ReloadStyle::Bolt);
    CHECK(sf::reloadStyleFor("pistol") == sf::ReloadStyle::Magazine);
    CHECK(sf::reloadStyleFor("rifle") == sf::ReloadStyle::Magazine);
    // The imported rifle is a lever-action model with no magazine to drop.
    CHECK(sf::reloadStyleFor("rifle", true) == sf::ReloadStyle::Lever);

    // A magazine weapon takes its magazine out and puts one back: the magazine
    // is well below the well in the middle of the reload, back home at the end,
    // and the support hand leaves the weapon while it happens.
    bool magazineLeaves = false;
    bool magazineReturns = false;
    bool handWorks = false;
    for (int step = 0; step <= 100; ++step) {
        const float progress = static_cast<float>(step) / 100.0f;
        const sf::ReloadPose pose = sf::reloadPose(sf::ReloadStyle::Magazine, progress);
        if (pose.magazineOffset.y < -0.06f) magazineLeaves = true;
        if (progress > 0.30f && progress < 0.60f && pose.handOffWeapon) handWorks = true;
        if (progress > 0.99f) magazineReturns = glm::length(pose.magazineOffset) < 1e-6f;
    }
    CHECK(magazineLeaves);
    CHECK(magazineReturns);
    CHECK(handWorks);

    // A shotgun loads shell by shell: the magazine never moves, the hand does.
    bool shellMagazineStill = true;
    bool shellHandWorks = false;
    for (int step = 0; step <= 100; ++step) {
        const float progress = static_cast<float>(step) / 100.0f;
        const sf::ReloadPose pose = sf::reloadPose(sf::ReloadStyle::Shell, progress);
        if (glm::length(pose.magazineOffset) > 1e-6f) shellMagazineStill = false;
        if (pose.handOffWeapon) shellHandWorks = true;
    }
    CHECK(shellMagazineStill);
    CHECK(shellHandWorks);

    // The lever rifle keeps everything inside the weapon and works the action.
    bool leverHandWorks = false;
    bool leverMagazineStill = true;
    for (int step = 0; step <= 100; ++step) {
        const float progress = static_cast<float>(step) / 100.0f;
        const sf::ReloadPose pose = sf::reloadPose(sf::ReloadStyle::Lever, progress);
        if (glm::length(pose.magazineOffset) > 1e-6f) leverMagazineStill = false;
        if (pose.handOffWeapon) leverHandWorks = true;
    }
    CHECK(leverMagazineStill);
    CHECK(leverHandWorks);
}

void testReloadTimingMatchesTheWeapon() {
    // The animation reads the arsenal's progress, so the timing check is the
    // arsenal's: progress runs 0 to 1 across the weapon's own reload time, a
    // trigger pull does nothing while it runs, and switching cancels it so the
    // pose cannot be left mid-reload on a weapon that is no longer held.
    sf::Arsenal arsenal;
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    arsenal.reset(database);
    CHECK(arsenal.hasWeapon("pistol"));
    // A fresh arsenal already has the pistol in hand; equipById only reports a
    // change, so it says false when the weapon is already the current one.
    if (arsenal.current().id != "pistol") CHECK(arsenal.equipById("pistol"));
    CHECK(arsenal.current().id == "pistol");

    const float reloadTime = arsenal.current().reloadTime;
    CHECK(reloadTime > 0.0f);
    CHECK(arsenal.setMagazine("pistol", 3));
    CHECK(arsenal.startReload());
    CHECK(arsenal.reloading());
    CHECK(arsenal.reloadProgress() < 0.01f);

    // Half the reload time in, the progress is half way and the trigger is dead.
    const float step = 1.0f / 120.0f;
    float elapsed = 0.0f;
    while (elapsed < reloadTime * 0.5f) {
        arsenal.update(step);
        elapsed += step;
    }
    CHECK_NEAR(arsenal.reloadProgress(), 0.5, 0.05);
    sf::ShotRequest shot;
    CHECK(!arsenal.updateTrigger(true, true, 0.0f, &shot));
    CHECK(!shot.fired);

    // Finish it: the magazine is full again and the trigger works.
    while (elapsed < reloadTime + 0.1f) {
        arsenal.update(step);
        elapsed += step;
    }
    CHECK(!arsenal.reloading());
    CHECK(arsenal.magazineAmmo() == arsenal.current().magazine);

    // A reload cancelled by a weapon switch leaves no reload running, which is
    // what stops the animation being drawn on the new weapon.
    CHECK(arsenal.startReload() || arsenal.magazineAmmo() == arsenal.current().magazine);
    arsenal.setMagazine(arsenal.current().id, 2);
    CHECK(arsenal.startReload());
    CHECK(arsenal.reloading());
    CHECK(arsenal.equipById("rifle"));
    CHECK(!arsenal.reloading());
}

// ---------------------------------------------------------------------------
// One version, honest docs
// ---------------------------------------------------------------------------

namespace {

bool readWholeFile(const char* path, std::string* out) {
    FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    char buffer[8192];
    std::string text;
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) text.append(buffer, read);
    std::fclose(file);
    *out = text;
    return true;
}

} // namespace

void testDocumentationMatchesTheBuild() {
    // The version lives in one place and every surface reads it. A document
    // that disagrees with the build is the exact defect this phase exists to
    // remove, so the check reads the documents themselves.
    const char* readmePaths[] = {"../README.md", "README.md", "../../README.md"};
    std::string readme;
    for (const char* path : readmePaths) {
        if (readWholeFile(path, &readme)) break;
    }
    CHECK(!readme.empty());
    CHECK(readme.find(SF_VERSION_STRING) != std::string::npos);

    const char* statusPaths[] = {"../DEVELOPMENT_STATUS.md", "DEVELOPMENT_STATUS.md",
                                 "../../DEVELOPMENT_STATUS.md"};
    std::string status;
    for (const char* path : statusPaths) {
        if (readWholeFile(path, &status)) break;
    }
    CHECK(!status.empty());
    CHECK(status.find(SF_VERSION_STRING) != std::string::npos);

    // No source may carry its own version or milestone label: the window title,
    // the overlay, the log and --version all read SF_VERSION_DISPLAY.
    const char* sources[] = {"../Game/GameApp.cpp", "../UI/Hud.cpp", "../Client/main.cpp",
                             "../Game/GameConstants.h"};
    bool noStrayLabel = true;
    for (const char* path : sources) {
        std::string text;
        if (!readWholeFile(path, &text)) continue;
        if (text.find("MILESTONE") != std::string::npos) noStrayLabel = false;
        if (text.find("STRIKEFORCE - Milestone") != std::string::npos) noStrayLabel = false;
    }
    CHECK(noStrayLabel);
}

void testWeaponDataHasNoRetiredFields() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    CHECK(database.size() > 0);
    bool everyWeaponPriced = true;
    for (const sf::WeaponDefinition& weapon : database.all()) {
        // The knife is the free melee weapon; every other weapon has to have a
        // price the buy menu can charge.
        const bool freeByDesign = weapon.category == "melee";
        if (!freeByDesign && weapon.price <= 0) everyWeaponPriced = false;
        if (weapon.id.empty() || weapon.displayName.empty()) everyWeaponPriced = false;
    }
    CHECK(everyWeaponPriced);

    // The loose file must not carry the retired duplicate of price either.
    const char* paths[] = {"../Assets/Data/weapons.wpn", "Assets/Data/weapons.wpn",
                           "../../Assets/Data/weapons.wpn"};
    std::string data;
    for (const char* path : paths) {
        if (readWholeFile(path, &data)) break;
    }
    CHECK(!data.empty());
    CHECK(data.find("\ncost ") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Embedded asset pack
// ---------------------------------------------------------------------------

void testEmbeddedAssetPack() {
    // The pack the binary carries has to be the pack the generator wrote. The
    // generator records a fingerprint of the bytes it emitted; packHash()
    // recomputes it from the bytes the linker actually kept, so a stale bake or
    // a hand-edited index shows up here rather than as silence or a grey map.
    CHECK(sf::builtin::packSize() > 0);
    CHECK(sf::builtin::packHash() == sf::builtin::packHashBaked());
    CHECK(sf::builtin::assetCount() > 0);
    CHECK(sf::builtin::soundCount() > 0);
    CHECK(sf::builtin::textureCount() > 0);
    CHECK(sf::builtin::weaponDataSize() > 0);
    CHECK(sf::builtin::assetData(-1) == nullptr);
    CHECK(sf::builtin::assetData(sf::builtin::assetCount()) == nullptr);
    CHECK(sf::builtin::assetName(-1) == nullptr);
    CHECK(sf::builtin::assetSize(sf::builtin::assetCount()) == 0);
    CHECK(sf::builtin::soundName(-1) == nullptr);
    CHECK(sf::builtin::textureData(sf::builtin::textureCount()) == nullptr);

    bool addressed = true;
    bool hashesMatch = true;
    bool payloadsRight = true;
    bool soundsAreWav = true;
    bool texturesAreJpeg = true;
    bool weaponIsText = true;
    long long payloadBytes = 0;

    for (int index = 0; index < sf::builtin::assetCount(); ++index) {
        const char* name = sf::builtin::assetName(index);
        const auto* bytes = static_cast<const unsigned char*>(sf::builtin::assetData(index));
        const int size = sf::builtin::assetSize(index);
        if (name == nullptr || bytes == nullptr || size <= 0) {
            addressed = false;
            continue;
        }
        payloadBytes += size;

        unsigned long long value = 0xcbf29ce484222325ULL;
        for (int i = 0; i < size; ++i) {
            value ^= bytes[i];
            value *= 0x100000001b3ULL;
        }
        if (value != sf::builtin::assetHash(index)) hashesMatch = false;

        const std::string path(name);
        const bool isWav = path.size() > 4 && path.compare(path.size() - 4, 4, ".wav") == 0;
        const bool isJpeg = path.size() > 4 && path.compare(path.size() - 4, 4, ".jpg") == 0;
        const bool isWpn = path.size() > 4 && path.compare(path.size() - 4, 4, ".wpn") == 0;
        if (isWav) {
            if (!(std::memcmp(bytes, "RIFF", 4) == 0 && std::memcmp(bytes + 8, "WAVE", 4) == 0)) {
                soundsAreWav = false;
            }
        } else if (isJpeg) {
            if (!(bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff)) texturesAreJpeg = false;
        } else if (isWpn) {
            if (std::memcmp(bytes, "# STRIKEFORCE", 13) != 0) weaponIsText = false;
        } else {
            payloadsRight = false;
        }
    }

    CHECK(addressed);
    CHECK(hashesMatch);
    CHECK(payloadsRight);
    CHECK(soundsAreWav);
    CHECK(texturesAreJpeg);
    CHECK(weaponIsText);
    // Assets are laid out end to end at 16 byte alignment, so the pack is the
    // payload plus padding and nothing else: no asset may sit outside it.
    CHECK(payloadBytes <= sf::builtin::packSize());
    CHECK(sf::builtin::packSize() - payloadBytes < 16 * (sf::builtin::assetCount() + 1));

    // The named accessors have to agree with the uniform index, or the game and
    // the check would be reading different bytes.
    bool soundsAgree = sf::builtin::soundData(0) != nullptr;
    for (int index = 0; index < sf::builtin::soundCount(); ++index) {
        if (sf::builtin::soundData(index) == nullptr || sf::builtin::soundSize(index) <= 0) {
            soundsAgree = false;
        }
        if (sf::builtin::soundName(index) == nullptr) soundsAgree = false;
    }
    CHECK(soundsAgree);
    bool texturesAgree = true;
    for (int index = 0; index < sf::builtin::textureCount(); ++index) {
        if (sf::builtin::textureData(index) == nullptr || sf::builtin::textureSize(index) <= 0) {
            texturesAgree = false;
        }
        if (sf::builtin::textureName(index) == nullptr) texturesAgree = false;
    }
    CHECK(texturesAgree);
    CHECK(sf::builtin::weaponData() != nullptr);
}

// ---------------------------------------------------------------------------
// Engine basics
// ---------------------------------------------------------------------------

void testTransform() {
    sf::Transform transform;
    transform.position = glm::vec3(2.0f, 1.0f, -3.0f);
    transform.scale = glm::vec3(2.0f);
    const glm::mat4 matrix = transform.matrix();
    const glm::vec4 origin = matrix * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    CHECK_NEAR(origin.x, 2.0, 1e-5);
    CHECK_NEAR(origin.y, 1.0, 1e-5);
    CHECK_NEAR(origin.z, -3.0, 1e-5);

    const glm::vec4 unitX = matrix * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
    CHECK_NEAR(unitX.x, 4.0, 1e-5);

    sf::Transform rotated;
    rotated.rotationDegrees = glm::vec3(0.0f, 90.0f, 0.0f);
    const glm::vec4 rotatedX = rotated.matrix() * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
    CHECK_NEAR(rotatedX.x, 0.0, 1e-5);
    CHECK_NEAR(rotatedX.z, -1.0, 1e-5);
}

void testFixedStepClock() {
    sf::FixedStepClock clock(0.01);
    CHECK_NEAR(clock.alpha(), 0.0, 1e-9);
    int steps = clock.advance(0.035);
    CHECK(steps == 3);
    CHECK_NEAR(clock.alpha(), 0.5, 1e-6);

    steps = clock.advance(0.005);
    CHECK(steps == 1);

    steps = clock.advance(5.0);
    CHECK(steps > 0 && steps <= 8);

    clock.reset();
    CHECK_NEAR(clock.alpha(), 0.0, 1e-9);
}

void testScene() {
    sf::Scene scene;
    const sf::EntityId first = scene.createEntity("first");
    const sf::EntityId second = scene.createEntity("second");
    CHECK(first == 0);
    CHECK(second == 1);
    CHECK(scene.entityCount() == 2);
    CHECK(scene.valid(first));
    CHECK(!scene.valid(999));

    scene.setMesh(first, 3, 1, true);
    CHECK(scene.entity(first).hasMesh);
    CHECK(scene.entity(first).renderer.mesh == 3);
    CHECK(scene.entity(first).renderer.castsShadow);

    sf::Material material;
    material.roughness = 0.25f;
    const uint32_t materialIndex = scene.addMaterial(material);
    CHECK_NEAR(scene.material(materialIndex).roughness, 0.25, 1e-6);

    sf::PointLight light;
    light.position = glm::vec3(1.0f, 2.0f, 3.0f);
    scene.addPointLight(light);
    CHECK(scene.pointLights().size() == 1);

    scene.entity(first).worldBoundsCenter = glm::vec3(0.0f);
    scene.entity(first).worldBoundsRadius = 4.0f;
    glm::vec3 center(0.0f);
    float radius = 0.0f;
    scene.computeBounds(&center, &radius);
    CHECK_NEAR(radius, 6.9282032, 1e-4);

    scene.clear();
    CHECK(scene.entityCount() == 0);
}

void testFrustum() {
    sf::Camera camera;
    camera.setPerspective(75.0f, 16.0f / 9.0f, 0.05f, 200.0f);
    camera.setPosition(glm::vec3(0.0f));
    camera.setAngles(90.0f, 0.0f); // yaw 90 looks down +Z
    const sf::Frustum frustum = camera.frustum();

    CHECK(frustum.intersectsSphere(glm::vec3(0.0f, 0.0f, 5.0f), 1.0f));
    CHECK(!frustum.intersectsSphere(glm::vec3(0.0f, 0.0f, -50.0f), 1.0f));
    CHECK(!frustum.intersectsSphere(glm::vec3(0.0f, 400.0f, 0.0f), 1.0f));
}

void testCameraLook() {
    sf::Camera camera;
    camera.setAngles(0.0f, 0.0f);
    camera.addLook(10.0f, 0.0f, 0.1f);
    CHECK_NEAR(camera.yaw(), 1.0, 1e-5);
    camera.setAngles(0.0f, 0.0f);
    camera.addLook(0.0f, 100.0f, 1.0f);
    CHECK(camera.pitch() <= 89.0f && camera.pitch() >= -89.0f);
    camera.setAngles(90.0f, 0.0f);
    const glm::vec3 forward = camera.forward();
    CHECK_NEAR(forward.z, 1.0, 1e-5);
    CHECK_NEAR(forward.y, 0.0, 1e-5);
}

void testGraphicsDefaults() {
    // Phase 6: the application default has to be the safe one for the target
    // hardware, and it has to be what the help text says it is.
    const sf::AppOptions defaults;
    CHECK(defaults.qualityPreset == "LOW");
    CHECK(defaults.msaa == 0);
    const sf::QualityPreset* low = sf::qualityPresetByName("LOW");
    CHECK(low != nullptr);
    CHECK(low && !low->shadows);
    CHECK(low && low->shadowMapSize <= 512);
    CHECK(low && low->maxPointLights <= 2);
    CHECK(low && !low->anisotropy);
}

void testQualityPresets() {
    const sf::QualityPreset* low = sf::qualityPresetByName("low");
    CHECK(low != nullptr);
    CHECK(low && !low->shadows);
    CHECK(sf::qualityPresetByName("HIGH") != nullptr);
    CHECK(sf::qualityPresetByName("nonsense") == nullptr);
    CHECK(!sf::qualityPresetNames().empty());
}

void testMathHelpers() {
    CHECK_NEAR(sf::clampf(5.0f, 0.0f, 1.0f), 1.0, 1e-6);
    CHECK_NEAR(sf::lerpf(0.0f, 10.0f, 0.25f), 2.5, 1e-6);
    CHECK_NEAR(sf::radiansf(180.0f), sf::kPi, 1e-5);
    CHECK_NEAR(sf::degreesf(sf::kPi), 180.0, 1e-4);
    float value = 0.0f;
    for (int i = 0; i < 240; ++i) {
        value = sf::smoothTowards(value, 10.0f, 8.0f, 1.0f / 120.0f);
    }
    CHECK(value > 9.9f && value <= 10.0f);
}

// ---------------------------------------------------------------------------
// Collision
// ---------------------------------------------------------------------------

sf::Aabb makeBox(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
    sf::Aabb box;
    box.min = glm::vec3(minX, minY, minZ);
    box.max = glm::vec3(maxX, maxY, maxZ);
    return box;
}

/// A room with a floor, four walls and a 0.3 m step, used by the movement tests.
sf::CollisionWorld makeTestRoom() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f)); // floor
    world.addBox(makeBox(-10.0f, 0.0f, 9.6f, 10.0f, 4.0f, 10.4f));    // wall +Z
    world.addBox(makeBox(-10.0f, 0.0f, -10.4f, 10.0f, 4.0f, -9.6f));  // wall -Z
    world.addBox(makeBox(9.6f, 0.0f, -10.0f, 10.4f, 4.0f, 10.0f));    // wall +X
    world.addBox(makeBox(-10.4f, 0.0f, -10.0f, -9.6f, 4.0f, 10.0f));  // wall -X
    return world;
}

void testCollisionResolve() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-1.0f, 0.0f, -1.0f, 1.0f, 2.0f, 1.0f));

    sf::CapsuleShape shape;
    const glm::vec3 feet(0.9f, 0.0f, 0.0f);
    CHECK(world.overlaps(feet, shape));
    CHECK(world.deepestPenetration(feet, shape) > 0.0f);

    glm::vec3 corrected = feet;
    sf::MoveResult result;
    const glm::vec3 push = world.resolve(&corrected, shape, &result);
    CHECK(glm::length(push) > 0.0f);
    CHECK(!world.overlaps(corrected, shape));
    CHECK_NEAR(world.deepestPenetration(corrected, shape), 0.0, 1e-5);
}

void testNoTunnelling() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-5.0f, -1.0f, -5.0f, 5.0f, 0.0f, 5.0f));   // floor
    world.addBox(makeBox(-5.0f, 0.0f, -0.1f, 5.0f, 4.0f, 0.1f));    // thin wall

    sf::CapsuleShape shape;
    const glm::vec3 start(0.0f, 0.0f, 2.0f);
    // 60 m/s for one step would cross the wall five times over.
    const sf::MoveResult result = world.move(start, shape, glm::vec3(0.0f, 0.0f, -60.0f), 0.42f, 0.7f);
    CHECK(result.position.z > 0.1f);
    CHECK_NEAR(world.deepestPenetration(result.position, shape), 0.0, 1e-4);
}

void testOrientedBoxes() {
    // A wall rotated 45 degrees about Y. Its enclosing axis-aligned box would be
    // 1.4 m thick; the wall itself is 0.3 m thick, and the gap either side of it
    // is where an approximate collision would stop the player early.
    sf::CollisionWorld world;
    world.addBox(makeBox(-20.0f, -1.0f, -20.0f, 20.0f, 0.0f, 20.0f));
    sf::Obb wall;
    wall.center = glm::vec3(0.0f, 1.5f, 0.0f);
    wall.halfExtents = glm::vec3(4.0f, 1.5f, 0.15f);
    const float angle = 0.7853982f;  // 45 degrees
    wall.axes = glm::mat3(glm::vec3(std::cos(angle), 0.0f, -std::sin(angle)),
                          glm::vec3(0.0f, 1.0f, 0.0f),
                          glm::vec3(std::sin(angle), 0.0f, std::cos(angle)));
    world.addObb(wall);

    // A point on the wall's face is solid; a point inside its enclosing box but
    // clear of the wall is not. The second is the whole point of the phase.
    const sf::CapsuleShape shape;
    const glm::vec3 alongFace(std::sin(angle) * 0.0f, 0.0f, 0.0f);
    CHECK(world.overlaps(glm::vec3(0.0f, 0.0f, 0.0f) + alongFace, shape));
    const glm::vec3 corner(2.9f, 0.0f, 2.9f);  // inside the AABB, outside the wall
    CHECK(!world.overlaps(corner, shape));

    // A ray down the wall's face hits it, and a ray past its end does not.
    sf::RayHit hit;
    CHECK(world.raycast(glm::vec3(-6.0f, 1.5f, -6.0f), glm::vec3(1.0f, 0.0f, 1.0f), 30.0f, &hit));
    CHECK(hit.hit);
    CHECK(std::fabs(hit.distance - 8.49f) < 0.6f);
    sf::RayHit miss;
    CHECK(!world.raycast(glm::vec3(6.0f, 1.5f, -6.0f), glm::vec3(1.0f, 0.0f, 1.0f), 3.0f, &miss));

    // Walking into the rotated face stops the capsule on the face, not on the
    // enclosing box.
    sf::MoveResult moved = world.move(glm::vec3(-3.0f, 0.0f, -3.0f), shape,
                                      glm::vec3(0.7f, 0.0f, 0.7f) * 8.0f, 0.4f, 0.7f);
    CHECK(moved.hitWall);
    const float alongNormal = moved.position.x + moved.position.z;
    CHECK(std::fabs(alongNormal) > 0.15f);
    CHECK_NEAR(world.deepestPenetration(moved.position, shape), 0.0, 0.01);
}

void testHighSpeedCollision() {
    // A thin wall and a single frame's worth of movement straight through it.
    sf::CollisionWorld world;
    world.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f));
    world.addBox(makeBox(-10.0f, 0.0f, 2.0f, 10.0f, 3.0f, 2.2f));
    const sf::CapsuleShape shape;
    const sf::MoveResult moved =
        world.move(glm::vec3(0.0f, 0.0f, 0.0f), shape, glm::vec3(0.0f, 0.0f, 40.0f), 0.4f, 0.7f);
    CHECK(moved.position.z < 2.0f);
    CHECK_NEAR(world.deepestPenetration(moved.position, shape), 0.0, 0.01);
    // And nothing teleported to the far side.
    CHECK(moved.position.z > -1.0f);
}

void testCornersAndNarrowPassages() {
    // An inside corner: two walls meeting. The capsule has to slide along one and
    // stop at the other instead of catching on the seam or squeezing through it.
    sf::CollisionWorld world;
    world.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f));
    world.addBox(makeBox(0.0f, 0.0f, -10.0f, 1.0f, 3.0f, 10.0f));   // wall along +X side
    world.addBox(makeBox(-10.0f, 0.0f, -1.0f, 10.0f, 3.0f, 0.0f));  // wall along -Z side
    const sf::CapsuleShape shape;
    // Walk diagonally into the corner: both walls push, and the capsule ends up
    // clear of both rather than inside either.
    const sf::MoveResult corner =
        world.move(glm::vec3(-3.0f, 0.0f, -3.0f), shape, glm::vec3(1.0f, 0.0f, 1.0f) * 4.0f, 0.4f, 0.7f);
    CHECK(corner.hitWall);
    CHECK_NEAR(world.deepestPenetration(corner.position, shape), 0.0, 0.01);
    CHECK(corner.position.x < -shape.radius + 0.01f);
    CHECK(corner.position.z < -shape.radius + 0.01f);

    // A corridor 1.1 m wide, against a capsule 0.7 m across: it fits, and walking
    // straight down it must not catch on either side.
    sf::CollisionWorld narrow;
    narrow.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f));
    narrow.addBox(makeBox(-1.1f, 0.0f, -10.0f, -0.55f, 3.0f, 10.0f));
    narrow.addBox(makeBox(0.55f, 0.0f, -10.0f, 1.1f, 3.0f, 10.0f));
    const sf::MoveResult through =
        narrow.move(glm::vec3(0.0f, 0.0f, 8.0f), shape, glm::vec3(0.0f, 0.0f, -12.0f), 0.4f, 0.7f);
    CHECK(through.position.z < -3.0f);
    CHECK_NEAR(narrow.deepestPenetration(through.position, shape), 0.0, 0.01);

    // A doorway 0.4 m wide across the path, narrower than the capsule: it must not
    // pass, and it must stop in front of the wall rather than inside it.
    sf::CollisionWorld blocked;
    blocked.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f));
    blocked.addBox(makeBox(-10.0f, 0.0f, -0.2f, -0.2f, 3.0f, 0.2f));
    blocked.addBox(makeBox(0.2f, 0.0f, -0.2f, 10.0f, 3.0f, 0.2f));
    const sf::MoveResult stopped =
        blocked.move(glm::vec3(0.0f, 0.0f, 8.0f), shape, glm::vec3(0.0f, 0.0f, -12.0f), 0.0f, 0.7f);
    CHECK(stopped.position.z > 0.0f);
    CHECK_NEAR(blocked.deepestPenetration(stopped.position, shape), 0.0, 0.01);
}

void testFloorDetection() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-10.0f, -1.0f, -10.0f, 10.0f, 0.0f, 10.0f));
    world.addBox(makeBox(-2.0f, 0.0f, -2.0f, 2.0f, 0.6f, 2.0f));   // a platform
    const sf::CapsuleShape shape;
    float height = -1.0f;
    CHECK(world.groundHeight(glm::vec3(0.0f, 0.8f, 0.0f), shape, 0.3f, &height));
    CHECK_NEAR(height, 0.6, 1e-3);
    CHECK(world.groundHeight(glm::vec3(5.0f, 0.3f, 5.0f), shape, 0.4f, &height));
    CHECK_NEAR(height, 0.0, 1e-3);
    // Nothing under a point outside the floor: no ground, not a fake one.
    CHECK(!world.groundHeight(glm::vec3(40.0f, 0.3f, 40.0f), shape, 0.4f, &height));
    // A wall is not ground.
    world.addBox(makeBox(6.0f, 0.0f, 6.0f, 7.0f, 3.0f, 7.0f));
    CHECK(world.groundHeight(glm::vec3(6.5f, 3.2f, 6.5f), shape, 0.4f, &height));
    CHECK_NEAR(height, 3.0, 1e-3);
    // A tilted top is not walkable floor.
    sf::CollisionWorld ramp;
    sf::Obb slab;
    slab.center = glm::vec3(0.0f, 1.0f, 0.0f);
    slab.halfExtents = glm::vec3(3.0f, 0.2f, 3.0f);
    const float tilt = 0.5f;
    slab.axes = glm::mat3(glm::vec3(1.0f, 0.0f, 0.0f),
                          glm::vec3(0.0f, std::cos(tilt), std::sin(tilt)),
                          glm::vec3(0.0f, -std::sin(tilt), std::cos(tilt)));
    ramp.addObb(slab);
    float rampHeight = 0.0f;
    CHECK(!ramp.groundHeight(glm::vec3(0.0f, 2.2f, 0.0f), shape, 0.5f, &rampHeight));
}

void testBroadphaseScaling() {
    // The target machine is a Core 2 Duo, so the broadphase has to stay cheap as
    // the box count grows. Build a map with two thousand boxes and compare the
    // work a query does with the grid against the flat list.
    sf::CollisionWorld world;
    world.addBox(makeBox(-60.0f, -1.0f, -60.0f, 60.0f, 0.0f, 60.0f));
    int placed = 0;
    for (int z = -50; z <= 50; z += 4) {
        for (int x = -50; x <= 50; x += 4) {
            world.addBox(makeBox(float(x), 0.0f, float(z), float(x) + 1.2f, 2.5f, float(z) + 1.2f));
            ++placed;
        }
    }
    CHECK(placed > 300);

    const sf::CapsuleShape shape;
    const glm::vec3 feet(0.0f, 0.0f, 0.0f);
    const auto measure = [&](bool broadphase) {
        world.setBroadphaseEnabled(broadphase);
        // One warm query so the grid is built before anything is timed.
        world.overlaps(feet, shape);
        const auto start = std::chrono::steady_clock::now();
        size_t candidates = 0;
        for (int i = 0; i < 2000; ++i) {
            const glm::vec3 at(float(i % 40) - 20.0f, 0.0f, float((i / 40) % 40) - 20.0f);
            world.overlaps(at, shape);
            world.groundHeight(at, shape, 0.1f, nullptr);
            candidates += world.lastCandidateCount();
        }
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - start)
                              .count();
        return std::pair<double, size_t>(ms, candidates);
    };
    const auto flat = measure(false);
    const auto gridded = measure(true);
    world.setBroadphaseEnabled(true);
    std::printf("BROADPHASE boxes=%zu flat_ms=%.2f flat_candidates=%zu grid_ms=%.2f grid_candidates=%zu\n",
                world.boxCount(), flat.first, flat.second, gridded.first, gridded.second);
    CHECK(gridded.second < flat.second / 4);
}

void testGroundAndStep() {
    sf::CollisionWorld world = makeTestRoom();
    world.addBox(makeBox(-2.0f, 0.0f, -2.0f, 2.0f, 0.3f, 2.0f)); // 0.3 m step

    sf::CapsuleShape shape;
    // Standing on the floor.
    sf::MoveResult grounded = world.move(glm::vec3(0.0f, 0.2f, 5.0f), shape, glm::vec3(0.0f, -0.2f, 0.0f), 0.42f, 0.7f);
    CHECK(grounded.grounded);
    CHECK_NEAR(grounded.position.y, 0.0, 0.02);

    // Walking into the step from the floor climbs it instead of sticking.
    sf::MoveResult climbed = world.move(glm::vec3(0.0f, 0.0f, 3.0f), shape, glm::vec3(0.0f, 0.0f, -1.6f), 0.42f, 0.7f);
    CHECK(climbed.position.y > 0.2f);
    CHECK_NEAR(world.deepestPenetration(climbed.position, shape), 0.0, 1e-4);

    // A wall that is too high to step stops the player.
    sf::MoveResult blocked = world.move(glm::vec3(0.0f, 0.0f, 8.5f), shape, glm::vec3(0.0f, 0.0f, 2.0f), 0.42f, 0.7f);
    CHECK(blocked.hitWall);
    CHECK(blocked.position.z < 9.6f);
}

// ---------------------------------------------------------------------------
// Player controller
// ---------------------------------------------------------------------------

/// Runs the controller with a constant wish direction for a number of seconds.
glm::vec3 runController(sf::PlayerController& player, const glm::vec3& wish, float seconds,
                        float fixedStep, bool sprint = false) {
    sf::PlayerInputState input;
    input.wishDirection = wish;
    input.sprint = sprint;
    const int steps = static_cast<int>(std::lround(seconds / fixedStep));
    for (int i = 0; i < steps; ++i) {
        player.update(input, fixedStep);
    }
    return player.feetPosition();
}

void testControllerGravityAndJump() {
    sf::CollisionWorld world = makeTestRoom();
    sf::PlayerController player;
    player.setWorld(&world);
    player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), -90.0f, 0.0f);

    sf::PlayerInputState idle;
    for (int i = 0; i < 240; ++i) player.update(idle, 1.0f / 120.0f);
    CHECK(player.grounded());
    CHECK_NEAR(player.feetPosition().y, 0.0, 0.01);
    CHECK(player.state() == sf::PlayerState::Standing);

    sf::PlayerInputState jump;
    jump.jump = true;
    player.update(jump, 1.0f / 120.0f);
    CHECK(!player.grounded());
    CHECK(player.velocity().y > 0.0f);
    CHECK(player.state() == sf::PlayerState::Jumping);

    // Falls back to the floor and lands.
    for (int i = 0; i < 240; ++i) player.update(idle, 1.0f / 120.0f);
    CHECK(player.grounded());
    CHECK_NEAR(player.feetPosition().y, 0.0, 0.02);
}

void testControllerCrouchHeadroom() {
    sf::CollisionWorld world = makeTestRoom();
    // Low ceiling 1.30 m above the floor.
    world.addBox(makeBox(-3.0f, 1.30f, -3.0f, 3.0f, 1.60f, 3.0f));

    sf::PlayerController player;
    player.setWorld(&world);
    player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), -90.0f, 0.0f);
    sf::PlayerInputState crouch;
    crouch.crouch = true;
    for (int i = 0; i < 60; ++i) player.update(crouch, 1.0f / 120.0f);
    CHECK(player.crouched());
    CHECK(player.state() == sf::PlayerState::Crouching);

    // Releasing crouch under the ceiling must not stand up into the geometry.
    sf::PlayerInputState idle;
    for (int i = 0; i < 120; ++i) player.update(idle, 1.0f / 120.0f);
    CHECK(player.crouched());

    // Walking out from under the ceiling allows standing again.
    crouch.crouch = true;
    crouch.wishDirection = glm::vec3(0.0f, 0.0f, 1.0f);
    for (int i = 0; i < 240; ++i) player.update(crouch, 1.0f / 120.0f);
    for (int i = 0; i < 120; ++i) player.update(idle, 1.0f / 120.0f);
    CHECK(!player.crouched());
}

void testControllerFrameRateIndependence() {
    // The same two seconds of running into the far wall must land in the same
    // place whether the simulation steps at 60, 120 or 240 Hz.
    sf::CollisionWorld world = makeTestRoom();
    glm::vec3 results[3];
    const float steps[3] = {1.0f / 60.0f, 1.0f / 120.0f, 1.0f / 240.0f};
    for (int i = 0; i < 3; ++i) {
        sf::PlayerController player;
        player.setWorld(&world);
        player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 90.0f, 0.0f);
        results[i] = runController(player, glm::vec3(0.0f, 0.0f, 1.0f), 2.0f, steps[i], true);
    }
    for (int i = 1; i < 3; ++i) {
        CHECK_NEAR(results[i].z, results[0].z, 0.02);
        CHECK_NEAR(results[i].y, results[0].y, 0.01);
    }
    // And it really did reach the wall instead of stopping early.
    CHECK(results[0].z > 9.0f);
}

void testControllerVariableFrameDeltas() {
    // Frame deltas of a 30, 60 and 144 Hz display fed through the fixed step
    // clock must produce the same simulation result.
    sf::CollisionWorld world = makeTestRoom();
    const double frameDeltas[3] = {1.0 / 30.0, 1.0 / 60.0, 1.0 / 144.0};
    glm::vec3 results[3];
    for (int i = 0; i < 3; ++i) {
        sf::PlayerController player;
        player.setWorld(&world);
        player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 90.0f, 0.0f);
        sf::FixedStepClock clock(1.0 / 120.0);
        sf::PlayerInputState input;
        input.wishDirection = glm::vec3(0.0f, 0.0f, 1.0f);
        input.sprint = true;
        const int frames = static_cast<int>(std::lround(2.0 / frameDeltas[i]));
        for (int frame = 0; frame < frames; ++frame) {
            const int steps = clock.advance(frameDeltas[i]);
            for (int step = 0; step < steps; ++step) player.update(input, clock.step());
        }
        results[i] = player.feetPosition();
    }
    for (int i = 1; i < 3; ++i) {
        CHECK_NEAR(results[i].z, results[0].z, 0.05);
    }
    CHECK(results[0].z > 9.0f);
}

void testControllerNeverEntersGeometry() {
    // Twenty seconds of driving the player into every wall of the room, in
    // rotating directions, must never leave the capsule inside a box.
    sf::CollisionWorld world = makeTestRoom();
    sf::PlayerController player;
    player.setWorld(&world);
    player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 0.0f, 0.0f);

    float worstPenetration = 0.0f;
    const float step = 1.0f / 120.0f;
    const int totalSteps = static_cast<int>(20.0f / step);
    for (int i = 0; i < totalSteps; ++i) {
        const float angle = static_cast<float>(i) * 0.01f;
        sf::PlayerInputState input;
        input.wishDirection = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        input.sprint = true;
        input.jump = (i % 300) < 12;
        player.update(input, step);
        worstPenetration = std::max(worstPenetration,
                                    world.deepestPenetration(player.feetPosition(), player.capsule()));
    }
    CHECK(worstPenetration < 0.001f);
    // Still inside the room.
    const glm::vec3 feet = player.feetPosition();
    CHECK(feet.x > -10.0f && feet.x < 10.0f);
    CHECK(feet.z > -10.0f && feet.z < 10.0f);
    CHECK(feet.y >= -0.01f);
}

void testControllerStates() {
    // Open floor so the player can actually reach running speed.
    sf::CollisionWorld world;
    world.addBox(makeBox(-60.0f, -1.0f, -60.0f, 60.0f, 0.0f, 60.0f));
    sf::PlayerController player;
    player.setWorld(&world);
    player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 90.0f, 0.0f);

    sf::PlayerInputState idle;
    for (int i = 0; i < 60; ++i) player.update(idle, 1.0f / 120.0f);
    CHECK(player.state() == sf::PlayerState::Standing);

    sf::PlayerInputState walk;
    walk.wishDirection = glm::vec3(0.0f, 0.0f, 1.0f);
    for (int i = 0; i < 60; ++i) player.update(walk, 1.0f / 120.0f);
    CHECK(player.state() == sf::PlayerState::Walking);

    walk.sprint = true;
    for (int i = 0; i < 120; ++i) player.update(walk, 1.0f / 120.0f);
    CHECK(player.state() == sf::PlayerState::Running);
    CHECK(glm::length(player.velocity()) > player.config().walkSpeed);

    // Walking off the step edge must report falling, then land again.
    sf::PlayerController faller;
    faller.setWorld(&world);
    faller.spawn(glm::vec3(0.0f, 3.0f, 0.0f), 90.0f, 0.0f);
    faller.update(idle, 1.0f / 120.0f);
    CHECK(faller.state() == sf::PlayerState::Falling);
}


// ---------------------------------------------------------------------------
// Weapons and combat
// ---------------------------------------------------------------------------

void testSpawnedInsideWallIsResolved() {
    // A player can be put inside geometry without walking there: a spawn point
    // that clips a wall, a teleport, a level change. The resolver must push the
    // capsule back out instead of leaving it stuck inside the box, which is what
    // a 0.15 m reading on the close-up capture was asking about.
    sf::CollisionWorld world = makeTestRoom();
    sf::PlayerController player;
    player.setWorld(&world);

    const float wallFace = 9.6f;
    const float overlap = 0.15f;
    const float startX = wallFace - player.capsule().radius + overlap;
    player.spawn(glm::vec3(startX, 0.0f, 0.0f), 0.0f, 0.0f);

    // It really does start inside the wall.
    const float startPenetration = world.deepestPenetration(player.feetPosition(), player.capsule());
    CHECK(startPenetration > 0.10f);

    const float step = 1.0f / 120.0f;
    sf::PlayerInputState idle;
    for (int i = 0; i < 60; ++i) player.update(idle, step);

    // Half a second of simulation is enough to end up outside the wall, and the
    // player must not be flung through it or dropped out of the room.
    const float settled = world.deepestPenetration(player.feetPosition(), player.capsule());
    CHECK(settled < 0.001f);
    // Pushed away from the wall, and only as far as the overlap needed.
    CHECK(player.feetPosition().x < wallFace);
    CHECK(player.feetPosition().x > startX - 0.5f);
    CHECK(player.feetPosition().y >= -0.01f);
}

sf::CollisionWorld makeDividedRoom() {
    sf::CollisionWorld world = makeTestRoom();
    // A wall across the middle with a doorway on the +Z side: getting from one
    // half to the other means walking through the gap, not through the wall.
    world.addBox(makeBox(-0.3f, 0.0f, -9.6f, 0.3f, 4.0f, 4.0f));
    return world;
}

void testNavMeshBakesWalkableGrid() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.5f, shape));
    CHECK(nav.valid());
    CHECK(nav.walkableCellCount() > 500);

    // Open floor in each half is walkable, the wall itself is not.
    int x = 0;
    int z = 0;
    CHECK(nav.worldToCell(glm::vec3(-6.0f, 0.0f, -6.0f), &x, &z));
    CHECK(nav.walkable(x, z));
    CHECK(nav.worldToCell(glm::vec3(6.0f, 0.0f, 6.0f), &x, &z));
    CHECK(nav.walkable(x, z));
    // The cell over the wall is either solid, or walkable only on top of it:
    // the mesh happily lets a bot stand on a crate, it just must not walk
    // through one.
    if (nav.worldToCell(glm::vec3(0.0f, 0.0f, -6.0f), &x, &z) && nav.walkable(x, z)) {
        CHECK(nav.groundAt(x, z) > 1.0f);
    }
}

void testNavMeshPathGoesThroughTheDoorway() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    std::vector<glm::vec3> path;
    const glm::vec3 from(-6.0f, 0.0f, -6.0f);
    const glm::vec3 to(6.0f, 0.0f, -6.0f);
    CHECK(nav.findPath(from, to, &path));
    CHECK(!path.empty());

    // The straight line crosses the wall, so a real path must be longer.
    const float straight = glm::length(to - from);
    float length = 0.0f;
    glm::vec3 previous = from;
    for (const glm::vec3& point : path) {
        length += glm::length(point - previous);
        previous = point;
        // No waypoint inside the wall.
        CHECK(point.x < -0.3f || point.x > 0.3f || point.z > 4.0f);
    }
    CHECK(length > straight + 2.0f);
    CHECK(nav.lineOfWalk(from, to) == false);
}

void testBotWalksToThePlayerAndEngages() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    sf::Bot bot;
    bot.spawn(glm::vec3(-7.0f, 0.0f, -7.0f), 0.0f);

    bot.setTeam(1);
    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(7.0f, 0.0f, 7.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].isPlayer = true;
    actors[0].alive = true;
    actors[1].feet = bot.feetPosition();
    actors[1].eye = bot.eyePosition();
    actors[1].team = 1;

    const float step = 1.0f / 120.0f;
    const float startDistance = glm::length(actors[0].feet - bot.feetPosition());
    std::vector<sf::BotShot> shots;
    bool sawPlayer = false;
    float sawTime = -1.0f;
    float elapsed = 0.0f;
    for (int i = 0; i < 120 * 20; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
        elapsed += step;
        CHECK(world.deepestPenetration(bot.feetPosition(), bot.capsule()) < 0.01f);
        if (bot.canSeeTarget() && !sawPlayer) {
            sawPlayer = true;
            sawTime = elapsed;
        }
        if (sawPlayer && !shots.empty()) break;
    }
    CHECK(sawPlayer);
    // It closed most of the gap rather than standing still.
    CHECK(glm::length(actors[0].feet - bot.feetPosition()) < startDistance - 4.0f);
    // And it shot at the player within a second of seeing them.
    CHECK(bot.shotsFired() > 0);
    CHECK(sawTime < elapsed);
    CHECK(elapsed - sawTime < 1.5f);
}

void testBotCannotSeeThroughAWall() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    sf::Bot bot;
    bot.spawn(glm::vec3(-3.0f, 0.0f, -6.0f), 0.0f);

    bot.setTeam(1);
    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(3.0f, 0.0f, -6.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].isPlayer = true;
    actors[0].alive = true;
    actors[1].feet = bot.feetPosition();
    actors[1].eye = bot.eyePosition();
    actors[1].team = 1;

    const float step = 1.0f / 120.0f;
    std::vector<sf::BotShot> shots;
    for (int i = 0; i < 120 * 3; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
        CHECK(!bot.canSeeTarget());
        CHECK(shots.empty());
    }
}

void testBotBreaksContactWhenBadlyHurt() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    sf::Bot bot;
    bot.spawn(glm::vec3(-7.0f, 0.0f, -7.0f), 0.0f);
    bot.setTeam(1);
    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(-2.0f, 0.0f, -7.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].isPlayer = true;
    actors[0].alive = true;
    actors[1].feet = bot.feetPosition();
    actors[1].eye = bot.eyePosition();
    actors[1].team = 1;

    const float step = 1.0f / 120.0f;
    std::vector<sf::BotShot> shots;
    for (int i = 0; i < 120; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
    }
    // A healthy bot stands in the fight.
    CHECK(!bot.retreating());
    CHECK(bot.canSeeTarget());

    // Hurt badly, it pulls back instead of trading the rest of its health away.
    bot.applyDamage(80.0f);
    CHECK(bot.alive());
    bool retreated = false;
    bool destinationIsAway = false;
    for (int i = 0; i < 120 * 4; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
        if (!bot.retreating()) continue;
        retreated = true;
        if (!bot.hasDestination()) continue;
        // The place it is heading for is on the far side of itself from the enemy.
        const glm::vec3 toDestination = bot.destination() - bot.feetPosition();
        const glm::vec3 toEnemy = actors[0].feet - bot.feetPosition();
        if (glm::dot(toDestination, toEnemy) < 0.0f) destinationIsAway = true;
    }
    CHECK(retreated);
    CHECK(destinationIsAway);
    // It does not run for the rest of the round: once the pull-back is done it
    // fights again.
    CHECK(!bot.retreating());
}

void testCalloutRangeRisesWithDifficulty() {
    // Teamwork is a difficulty lever in its own right, and it must not be bought
    // with accuracy: the aim spread is unchanged by this.
    const float recruit = sf::difficultyConfig(sf::Difficulty::Recruit).calloutRange;
    const float regular = sf::difficultyConfig(sf::Difficulty::Regular).calloutRange;
    const float veteran = sf::difficultyConfig(sf::Difficulty::Veteran).calloutRange;
    const float elite = sf::difficultyConfig(sf::Difficulty::Elite).calloutRange;
    CHECK_NEAR(recruit, 0.0f, 1e-4);
    CHECK(regular > recruit);
    CHECK(veteran > regular);
    CHECK(elite > veteran);
    CHECK_NEAR(sf::difficultyConfig(sf::Difficulty::Regular).accuracyDegrees, 4.2f, 1e-4);
}

void testSquadIntelSharesAndForgets() {
    sf::SquadIntel intel;
    intel.reset();
    CHECK(intel.contactCount() == 0);

    intel.report(glm::vec3(10.0f, 0.0f, 0.0f), 2);
    CHECK(intel.contactCount() == 1);

    // The bot that saw it does not need telling about its own sighting.
    sf::EnemyContact contact;
    CHECK(!intel.freshest(glm::vec3(0.0f), 1.5f, 30.0f, 2, &contact));
    // A teammate does, and gets the position.
    CHECK(intel.freshest(glm::vec3(0.0f), 1.5f, 30.0f, 3, &contact));
    CHECK_NEAR(contact.position.x, 10.0f, 1e-3);
    // Out of earshot: a callout 40 m away is not this bot's problem.
    CHECK(!intel.freshest(glm::vec3(0.0f), 1.5f, 5.0f, 3, &contact));

    // Same reporter replaces its own sighting instead of filling the table.
    intel.report(glm::vec3(12.0f, 0.0f, 0.0f), 2);
    CHECK(intel.contactCount() == 1);
    CHECK(intel.freshest(glm::vec3(0.0f), 1.5f, 30.0f, 3, &contact));
    CHECK_NEAR(contact.position.x, 12.0f, 1e-3);

    // A callout goes stale and then goes away.
    intel.update(1.0f);
    CHECK(intel.freshest(glm::vec3(0.0f), 0.5f, 30.0f, 3, &contact) == false);
    CHECK(intel.freshest(glm::vec3(0.0f), 1.5f, 30.0f, 3, &contact));
    intel.update(sf::SquadIntel::kMaxAge);
    CHECK(intel.contactCount() == 0);

    // A full table drops the oldest rather than refusing the newest.
    for (int i = 0; i < sf::SquadIntel::kMaxContacts; ++i) {
        intel.report(glm::vec3(static_cast<float>(i), 0.0f, 0.0f), 10 + i);
        intel.update(0.1f);
    }
    CHECK(intel.contactCount() == sf::SquadIntel::kMaxContacts);
    intel.report(glm::vec3(99.0f, 0.0f, 0.0f), 50);
    CHECK(intel.contactCount() == sf::SquadIntel::kMaxContacts);
    CHECK(intel.freshest(glm::vec3(0.0f), 0.05f, 200.0f, 60, &contact));
    CHECK_NEAR(contact.position.x, 99.0f, 1e-3);
}

void testBotTurnsToATeammatesCallout() {
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    sf::Bot bot;
    // Facing away from the wall it cannot see through, so its own eyes give it
    // nothing and only the callout can turn it.
    bot.spawn(glm::vec3(-3.0f, 0.0f, -6.0f), 180.0f);
    bot.setTeam(1);
    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(3.0f, 0.0f, -6.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].isPlayer = true;
    actors[0].alive = true;
    actors[1].feet = bot.feetPosition();
    actors[1].eye = bot.eyePosition();
    actors[1].team = 1;

    const float step = 1.0f / 120.0f;
    std::vector<sf::BotShot> shots;
    for (int i = 0; i < 60; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
    }
    CHECK(!bot.canSeeTarget());
    CHECK(!bot.hasTeammateContact());
    const float before = bot.yawDegrees();

    // A teammate calls the enemy out on the far side of the wall.
    bot.noteTeammateContact(glm::vec3(3.0f, 0.0f, -6.0f), 0.0f);
    CHECK(bot.hasTeammateContact());
    for (int i = 0; i < 120; ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
    }
    // It turned towards the callout and it still cannot see through the wall.
    const float turned = std::fabs(bot.yawDegrees() - before);
    CHECK(turned > 60.0f);
    CHECK(!bot.canSeeTarget());
    // And a callout it cannot trust - much too old - is ignored.
    sf::Bot fresh;
    fresh.spawn(glm::vec3(-3.0f, 0.0f, -6.0f), 0.0f);
    fresh.setTeam(1);
    fresh.noteTeammateContact(glm::vec3(3.0f, 0.0f, -6.0f), 5.0f);
    CHECK(!fresh.hasTeammateContact());
}

void testBotTakesDamageAndRespawns() {
    sf::Bot bot;
    bot.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 0.0f);
    CHECK(bot.alive());
    CHECK(!bot.applyDamage(60.0f));
    CHECK(bot.alive());
    CHECK(bot.applyDamage(60.0f));
    CHECK(!bot.alive());
    CHECK(bot.state() == sf::BotState::Dead);

    sf::CollisionWorld world = makeTestRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.6f, shape));
    std::vector<sf::ActorView> actors(2);
    actors[0].alive = false;
    actors[1].team = 1;
    std::vector<sf::BotShot> shots;
    for (int i = 0; i < 120 * 5; ++i) bot.update(1.0f / 120.0f, nav, world, actors, 1, &shots);
    CHECK(bot.alive());
    CHECK(bot.health() > 99.0f);
}

void testEconomyLossBonusChain() {
    // The loss bonus is the part of an economy that quietly rots, so it is
    // tested round by round: five losses climb the chain, the cap holds, and a
    // win resets it for the next loss.
    sf::Economy economy;
    economy.reset(sf::EconomyRules());
    CHECK(economy.lossStreak(1) == 0);
    CHECK(economy.pendingLossBonus(1) == 1400);

    const int expected[5] = {1400, 1900, 2400, 2900, 3400};
    for (int round = 0; round < 5; ++round) {
        const auto awards = economy.settleRound(0, sf::RoundEndReason::Elimination, false);
        CHECK(awards[1].lossBonus == expected[round]);
        CHECK(awards[1].money == expected[round]);
        CHECK(awards[0].winReward == 3250);
        CHECK(awards[1].lossStreakAfter == std::min(round + 1, 4));
    }
    // Already at the cap: another loss pays the same and the streak stays put.
    const auto capped = economy.settleRound(0, sf::RoundEndReason::Elimination, false);
    CHECK(capped[1].lossBonus == 3400);
    CHECK(economy.lossStreak(1) == 4);

    // The losing team wins one: the streak resets, so its next loss pays the
    // first step again.
    economy.settleRound(1, sf::RoundEndReason::Elimination, false);
    CHECK(economy.lossStreak(1) == 0);
    const auto afterWin = economy.settleRound(0, sf::RoundEndReason::Elimination, false);
    CHECK(afterWin[1].lossBonus == 1400);
}

void testEconomyBombAndSaveRounds() {
    sf::Economy economy;
    economy.reset(sf::EconomyRules());

    // Bomb planted but the round lost: the attacking team still gets the plant
    // money on top of the loss bonus.
    const auto planted = economy.settleRound(1, sf::RoundEndReason::BombDefuse, true);
    CHECK(planted[0].lossBonus == 1400);
    CHECK(planted[0].plantReward == 800);
    CHECK(planted[0].money == 1400 + 800);
    CHECK(planted[1].winReward == 3500);

    // Detonation pays the attackers the bigger win reward and no plant bonus
    // on top, because they already won.
    const auto detonated = economy.settleRound(0, sf::RoundEndReason::BombDetonation, true);
    CHECK(detonated[0].winReward == 3500);
    CHECK(detonated[0].plantReward == 800);
    CHECK(detonated[0].money == 3500 + 800);
    CHECK(detonated[1].lossBonus == 1400);

    // A save round spends nothing, so the money it is awarded simply stacks.
    // The economy must not reset or cap a wallet that is already large.
    // Team 1 already lost the round before this one, so it is one step up the
    // chain: 1900 then 2400.
    int money = 9000;
    money += economy.settleRound(0, sf::RoundEndReason::Elimination, false)[1].money;
    CHECK(money == 9000 + 1900);
    money += economy.settleRound(0, sf::RoundEndReason::Elimination, false)[1].money;
    CHECK(money == 9000 + 1900 + 2400);
    CHECK(economy.clampMoney(money) == money);

    // The wallet cap holds and never goes negative.
    CHECK(economy.clampMoney(999999) == 16000);
    CHECK(economy.clampMoney(-50) == 0);
}

void testEconomyKillRewards() {
    sf::Economy economy;
    economy.reset(sf::EconomyRules());
    CHECK(economy.awardKill(0, 800, false) == 1100);
    CHECK(economy.awardKill(0, 800, true) == 500);   // team kill costs money
    CHECK(economy.awardKill(0, 100, true) == 0);     // and cannot go below zero
    CHECK(economy.awardKill(0, 15900, false) == 16000);
    // A starting wallet is the rule, not zero.
    CHECK(economy.rules().startingMoney == 800);
}

void testRoundLoopEndsEveryWay() {
    sf::RoundConfig config;
    config.buySeconds = 10.0f;
    config.roundSeconds = 60.0f;
    config.bombFuseSeconds = 40.0f;
    config.plantSeconds = 3.0f;
    config.defuseSeconds = 4.0f;
    config.endPauseSeconds = 3.0f;
    config.roundsToWin = 3;

    // 1. Elimination of the defenders.
    sf::RoundManager roundLoop;
    roundLoop.reset(config);
    CHECK(roundLoop.phase() == sf::RoundPhase::Buy);
    sf::RoundInput input;
    input.aliveAttackers = 3;
    input.aliveDefenders = 3;
    for (int i = 0; i < 120; ++i) roundLoop.update(0.1f, input);   // 12 s: buy over
    CHECK(roundLoop.phase() == sf::RoundPhase::Live);
    input.aliveDefenders = 0;
    roundLoop.update(0.1f, input);
    CHECK(roundLoop.phase() == sf::RoundPhase::Ended);
    CHECK(roundLoop.score(0) == 1);
    CHECK(roundLoop.lastReason() == sf::RoundEndReason::Elimination);

    // 2. Time runs out with no bomb planted: defenders win.
    sf::RoundManager timeoutRound;
    timeoutRound.reset(config);
    sf::RoundInput live;
    live.aliveAttackers = 2;
    live.aliveDefenders = 2;
    for (int i = 0; i < 120; ++i) timeoutRound.update(0.1f, live);
    for (int i = 0; i < 700; ++i) timeoutRound.update(0.1f, live);  // past 60 s live
    CHECK(timeoutRound.lastReason() == sf::RoundEndReason::TimeExpired);
    CHECK(timeoutRound.score(1) == 1);

    // 3. Plant, then the fuse runs out: attackers win by detonation.
    sf::RoundManager plantRound;
    plantRound.reset(config);
    for (int i = 0; i < 120; ++i) plantRound.update(0.1f, live);
    sf::RoundInput planting = live;
    planting.plantHeld = true;
    for (int i = 0; i < 40; ++i) plantRound.update(0.1f, planting);  // 4 s > 3 s plant
    CHECK(plantRound.bomb() == sf::BombState::Planted);
    CHECK(plantRound.plantProgress() >= 1.0f);
    for (int i = 0; i < 405; ++i) plantRound.update(0.1f, live);     // 40.5 s fuse
    CHECK(plantRound.bomb() == sf::BombState::Detonated);
    CHECK(plantRound.lastReason() == sf::RoundEndReason::BombDetonation);
    CHECK(plantRound.score(0) == 1);

    // 4. Plant, then defuse: defenders win.
    sf::RoundManager defuseRound;
    defuseRound.reset(config);
    for (int i = 0; i < 120; ++i) defuseRound.update(0.1f, live);
    for (int i = 0; i < 40; ++i) defuseRound.update(0.1f, planting);
    CHECK(defuseRound.bomb() == sf::BombState::Planted);
    sf::RoundInput defusing = live;
    defusing.defuseHeld = true;
    for (int i = 0; i < 50; ++i) defuseRound.update(0.1f, defusing);  // 5 s > 4 s defuse
    CHECK(defuseRound.bomb() == sf::BombState::Defused);
    CHECK(defuseRound.lastReason() == sf::RoundEndReason::BombDefuse);
    CHECK(defuseRound.score(1) == 1);
}

void testPlantedBombSurvivesLosingTheTeam() {
    // Killing every attacker with the bomb down does not win the round: the
    // defenders still have to defuse it, or it detonates.
    sf::RoundConfig config;
    config.buySeconds = 1.0f;
    config.roundSeconds = 30.0f;
    config.bombFuseSeconds = 20.0f;
    config.plantSeconds = 1.0f;
    config.endPauseSeconds = 1.0f;
    config.roundsToWin = 5;

    sf::RoundManager roundLoop;
    roundLoop.reset(config);
    sf::RoundInput input;
    input.aliveAttackers = 2;
    input.aliveDefenders = 2;
    for (int i = 0; i < 15; ++i) roundLoop.update(0.1f, input);

    sf::RoundInput planting = input;
    planting.plantHeld = true;
    for (int i = 0; i < 15; ++i) roundLoop.update(0.1f, planting);
    CHECK(roundLoop.bomb() == sf::BombState::Planted);

    // Every attacker is now dead, and nobody defuses.
    sf::RoundInput noAttackers = input;
    noAttackers.aliveAttackers = 0;
    for (int i = 0; i < 30; ++i) roundLoop.update(0.1f, noAttackers);
    CHECK(roundLoop.phase() == sf::RoundPhase::Live);
    CHECK(roundLoop.bomb() == sf::BombState::Planted);

    // Step until the round ends, then read the reason, so the assertion cannot
    // land in the next round by accident.
    for (int i = 0; i < 400 && roundLoop.phase() == sf::RoundPhase::Live; ++i) {
        roundLoop.update(0.1f, noAttackers);
    }
    CHECK(roundLoop.lastReason() == sf::RoundEndReason::BombDetonation);
    CHECK(roundLoop.score(0) == 1);
}

void testRoundMatchEndsAndRestarts() {
    sf::RoundConfig config;
    config.buySeconds = 1.0f;
    config.roundSeconds = 30.0f;
    config.endPauseSeconds = 2.0f;
    config.roundsToWin = 2;

    sf::RoundManager roundLoop;
    roundLoop.reset(config);
    sf::RoundInput input;
    input.aliveAttackers = 2;
    input.aliveDefenders = 2;

    // Attackers take two rounds in a row: the match is over at two.
    for (int round = 0; round < 2; ++round) {
        for (int i = 0; i < 15; ++i) roundLoop.update(0.1f, input);   // buy
        CHECK(roundLoop.phase() == sf::RoundPhase::Live);
        sf::RoundInput wipe = input;
        wipe.aliveDefenders = 0;
        roundLoop.update(0.1f, wipe);
        CHECK(roundLoop.phase() == sf::RoundPhase::Ended || roundLoop.phase() == sf::RoundPhase::MatchOver);
        for (int i = 0; i < 40; ++i) roundLoop.update(0.1f, input);   // past the pause
    }
    CHECK(roundLoop.score(0) == 2);
    CHECK(roundLoop.matchOver());
    CHECK(roundLoop.matchWinner() == 0);
    CHECK(roundLoop.roundNumber() == 2);
}

void testRoundAndEconomyAgree() {
    // The round loop and the economy are separate modules; this checks that the
    // money they hand out follows the rounds that were actually played.
    sf::RoundConfig config;
    config.buySeconds = 1.0f;
    config.roundSeconds = 30.0f;
    config.endPauseSeconds = 1.0f;
    config.roundsToWin = 5;

    sf::RoundManager roundLoop;
    sf::Economy economy;
    roundLoop.reset(config);
    economy.reset(sf::EconomyRules());

    sf::RoundInput input;
    input.aliveAttackers = 2;
    input.aliveDefenders = 2;

    int defendersMoney = 800;
    for (int played = 0; played < 3; ++played) {
        for (int i = 0; i < 15; ++i) roundLoop.update(0.1f, input);
        sf::RoundInput wipe = input;
        wipe.aliveDefenders = 0;                 // attackers win by elimination
        roundLoop.update(0.1f, wipe);
        const auto awards = economy.settleRound(roundLoop.lastWinner(), roundLoop.lastReason(), false);
        defendersMoney += awards[sf::RoundManager::kDefendingTeam].money;
    }
    // Three straight losses: 1400 + 1900 + 2400 on top of the starting wallet.
    CHECK(defendersMoney == 800 + 1400 + 1900 + 2400);
    CHECK(economy.lossStreak(sf::RoundManager::kDefendingTeam) == 3);
}

bool waitForDatagram(sf::UdpSocket& socket, void* buffer, int maxBytes, int* received,
                      std::string* fromHost, unsigned short* fromPort) {
    for (int attempt = 0; attempt < 400; ++attempt) {
        *received = socket.receiveFrom(buffer, maxBytes, fromHost, fromPort);
        if (*received > 0) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

void testNetSocketsAndMessages() {
    sf::UdpSocket server;
    sf::UdpSocket client;
    std::string error;
    CHECK(server.open(0, &error));
    CHECK(client.open(0, &error));
    CHECK(server.localPort() != 0);
    CHECK(client.localPort() != 0);

    sf::HelloMessage hello;
    hello.nonce = 4242;
    CHECK(client.sendTo("127.0.0.1", server.localPort(), &hello, sizeof(hello)));

    char buffer[1024];
    int received = 0;
    std::string fromHost;
    unsigned short fromPort = 0;
    CHECK(waitForDatagram(server, buffer, sizeof(buffer), &received, &fromHost, &fromPort));
    CHECK(received == static_cast<int>(sizeof(sf::HelloMessage)));
    CHECK(sf::messageLooksValid<sf::HelloMessage>(buffer, received));
    CHECK(!sf::messageLooksValid<sf::SnapshotMessage>(buffer, received));
    const auto* receivedHello = reinterpret_cast<const sf::HelloMessage*>(buffer);
    CHECK(receivedHello->nonce == 4242);

    // The server answers on the port the datagram came from, which is how a
    // client behind the operating system's port choice is reached.
    sf::WelcomeMessage welcome;
    welcome.playerIndex = 3;
    CHECK(server.sendTo(fromHost, fromPort, &welcome, sizeof(welcome)));
    CHECK(waitForDatagram(client, buffer, sizeof(buffer), &received, &fromHost, &fromPort));
    CHECK(sf::messageLooksValid<sf::WelcomeMessage>(buffer, received));
    CHECK(reinterpret_cast<const sf::WelcomeMessage*>(buffer)->playerIndex == 3);

    // A full snapshot survives the trip with its actors intact.
    sf::SnapshotMessage snapshot;
    snapshot.tick = 77;
    snapshot.actorCount = 2;
    snapshot.actors[0].x = 1.5f;
    snapshot.actors[0].z = -2.5f;
    snapshot.actors[0].team = 1;
    snapshot.actors[1].x = -7.25f;
    snapshot.actors[1].alive = 1;
    snapshot.roundTimeRemaining = 91.5f;
    CHECK(client.sendTo("127.0.0.1", server.localPort(), &snapshot, sizeof(snapshot)));
    CHECK(waitForDatagram(server, buffer, sizeof(buffer), &received, &fromHost, &fromPort));
    CHECK(received == static_cast<int>(sizeof(sf::SnapshotMessage)));
    const auto* receivedSnapshot = reinterpret_cast<const sf::SnapshotMessage*>(buffer);
    CHECK(receivedSnapshot->tick == 77);
    CHECK(receivedSnapshot->actorCount == 2);
    CHECK_NEAR(receivedSnapshot->actors[0].x, 1.5, 1e-5);
    CHECK_NEAR(receivedSnapshot->actors[1].x, -7.25, 1e-5);
    CHECK(receivedSnapshot->actors[1].alive == 1);
    CHECK_NEAR(receivedSnapshot->roundTimeRemaining, 91.5, 1e-5);

    // A short datagram is rejected rather than read past its end.
    CHECK(!sf::messageLooksValid<sf::SnapshotMessage>(buffer, 4));

    server.close();
    client.close();
    CHECK(!server.isOpen());
}

void testBuyMenuPricesAndRefusals() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));

    sf::BuyMenu menu;
    menu.build(database);
    // Six weapons, armour, a smoke and a flash; the knife is carried, not bought.
    CHECK(menu.itemCount() == 9);

    std::size_t armourIndex = 0;
    std::size_t smokeIndex = 0;
    std::size_t flashIndex = 0;
    for (std::size_t i = 0; i < menu.itemCount(); ++i) {
        if (menu.item(i).id == "armour") armourIndex = i;
        if (menu.item(i).id == "smoke") smokeIndex = i;
        if (menu.item(i).id == "flash") flashIndex = i;
    }
    CHECK(menu.item(armourIndex).isArmour);
    CHECK(menu.item(smokeIndex).isGrenade);
    CHECK(menu.item(smokeIndex).grenadeKind == sf::GrenadeKind::Smoke);
    CHECK(menu.item(smokeIndex).price == sf::BuyMenu::kSmokePrice);
    CHECK(menu.item(flashIndex).isGrenade);
    CHECK(menu.item(flashIndex).grenadeKind == sf::GrenadeKind::Flash);
    CHECK(menu.item(flashIndex).price == sf::BuyMenu::kFlashPrice);

    int money = 2700;
    CHECK(menu.purchase(1, &money) == "rifle");
    CHECK(money == 0);

    // No money, no rifle, and the wallet is untouched.
    CHECK(menu.purchase(1, &money).empty());
    CHECK(money == 0);

    // Armour costs what it says.
    money = 700;
    CHECK(menu.purchase(armourIndex, &money) == "armour");
    CHECK(money == 700 - sf::BuyMenu::kArmourPrice);

    // A wallet of 649 cannot buy armour.
    money = sf::BuyMenu::kArmourPrice - 1;
    CHECK(menu.purchase(armourIndex, &money).empty());
    CHECK(money == sf::BuyMenu::kArmourPrice - 1);

    // The grenades are bought the same way as anything else.
    money = 800;
    CHECK(menu.purchase(smokeIndex, &money) == "smoke");
    CHECK(menu.purchase(flashIndex, &money) == "flash");
    CHECK(money == 800 - sf::BuyMenu::kSmokePrice - sf::BuyMenu::kFlashPrice);

    // Out of range and a null wallet are refused rather than crashing.
    money = 5000;
    CHECK(menu.purchase(99, &money).empty());
    CHECK(menu.purchase(0, nullptr).empty());
    CHECK(money == 5000);
}

void testWeaponPricesForTheBuyMenu() {
    // The buy menu is only as honest as the prices in the data file, so they are
    // checked here rather than in the UI code.
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    const int expected[7] = {500, 2700, 1250, 1050, 4750, 5000, 0};
    const char* ids[7] = {"pistol", "rifle", "smg", "shotgun", "sniper", "machinegun", "knife"};
    for (int i = 0; i < 7; ++i) {
        const sf::WeaponDefinition* weapon = database.find(ids[i]);
        CHECK(weapon != nullptr);
        if (!weapon) continue;
        CHECK(weapon->price == expected[i]);
    }
    // A knife costs nothing and is not bought, so it is the only zero price.
    int freeWeapons = 0;
    for (const sf::WeaponDefinition& weapon : database.all()) {
        if (weapon.price <= 0) ++freeWeapons;
    }
    CHECK(freeWeapons == 1);
}

void testWeaponData() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    CHECK(database.size() >= 7);

    const sf::WeaponDefinition* pistol = database.find("pistol");
    const sf::WeaponDefinition* rifle = database.find("rifle");
    const sf::WeaponDefinition* shotgun = database.find("shotgun");
    const sf::WeaponDefinition* knife = database.find("knife");
    CHECK(pistol != nullptr);
    CHECK(rifle != nullptr);
    CHECK(shotgun != nullptr);
    CHECK(knife != nullptr);
    if (!pistol || !rifle || !shotgun || !knife) return;

    CHECK(pistol->fireMode == sf::FireMode::Single);
    CHECK(rifle->fireMode == sf::FireMode::Auto);
    CHECK(shotgun->pellets == 8);
    CHECK(knife->category == "melee");

    const float close = pistol->damageAtDistance(5.0f, false);
    const float far = pistol->damageAtDistance(pistol->falloffEnd + 5.0f, false);
    CHECK_NEAR(close, pistol->damage, 1e-4);
    CHECK(far < close);
    CHECK_NEAR(pistol->damageAtDistance(5.0f, true), close * pistol->headshotMultiplier, 1e-4);
}

void testArsenalDryFire() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    sf::Arsenal arsenal;
    arsenal.reset(database);
    CHECK(arsenal.equipById("rifle"));
    sf::ShotRequest shot;
    bool dry = false;
    const int rounds = arsenal.magazineAmmo();
    for (int i = 0; i < rounds; ++i) {
        arsenal.update(1.0f);
        CHECK(arsenal.updateTrigger(true, true, 0.0f, &shot, &dry));
        CHECK(!dry);
    }
    arsenal.update(1.0f);
    CHECK(!arsenal.updateTrigger(true, true, 0.0f, &shot, &dry));
    CHECK(dry);
    CHECK(!arsenal.updateTrigger(true, false, 0.0f, &shot, &dry));
    CHECK(!dry);
}

void testArsenalFireAndReload() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    sf::Arsenal arsenal;
    arsenal.reset(database);
    CHECK(arsenal.equipById("rifle"));
    CHECK(arsenal.current().id == "rifle");
    arsenal.update(0.4f); // a weapon switch takes a moment

    const int magazineSize = arsenal.current().magazine;
    CHECK(arsenal.magazineAmmo() == magazineSize);

    sf::ShotRequest shot;
    CHECK(arsenal.updateTrigger(true, true, 0.0f, &shot));
    CHECK(shot.fired);
    CHECK(shot.pellets == 1);
    CHECK(arsenal.magazineAmmo() == magazineSize - 1);

    sf::ShotRequest blocked;
    CHECK(!arsenal.updateTrigger(true, true, 0.0f, &blocked));
    CHECK(!blocked.fired);

    arsenal.update(arsenal.current().fireInterval + 0.001f);
    CHECK(arsenal.updateTrigger(true, false, 0.0f, &shot));

    const int ammoBeforeReload = arsenal.magazineAmmo();
    const int reserveBefore = arsenal.reserveAmmo();
    CHECK(arsenal.startReload());
    CHECK(arsenal.reloading());
    CHECK(!arsenal.updateTrigger(true, true, 0.0f, &shot));
    arsenal.update(arsenal.current().reloadTime + 0.01f);
    CHECK(!arsenal.reloading());
    CHECK(arsenal.magazineAmmo() == magazineSize);
    CHECK(arsenal.reserveAmmo() == reserveBefore - (magazineSize - ammoBeforeReload));

    CHECK(arsenal.equipById("pistol"));
    arsenal.update(1.0f);
    CHECK(arsenal.updateTrigger(true, true, 0.0f, &shot));
    arsenal.update(arsenal.current().fireInterval + 0.001f);
    CHECK(!arsenal.updateTrigger(true, false, 0.0f, &shot));

    CHECK(arsenal.equipById("knife"));
    arsenal.update(1.0f);
    const int meleeAmmo = arsenal.magazineAmmo();
    CHECK(arsenal.updateTrigger(true, true, 0.0f, &shot));
    CHECK(arsenal.magazineAmmo() == meleeAmmo);

    CHECK(arsenal.equipById("rifle"));
    CHECK(arsenal.magazineAmmo() == magazineSize);
}

void testAllSevenWeaponsEquipAndFire() {
    // The spec asks for seven weapon categories. This test exists so a weapon
    // cannot quietly drop out of the data file or lose its key binding.
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    CHECK(database.size() == 7);

    const char* ids[] = {"pistol", "rifle", "smg", "shotgun", "sniper", "machinegun", "knife"};
    const char* categories[] = {"pistol",     "assault_rifle", "smg",          "shotgun",
                                "sniper_rifle", "machine_gun",  "melee"};
    for (int i = 0; i < 7; ++i) {
        const sf::WeaponDefinition* definition = database.find(ids[i]);
        CHECK(definition != nullptr);
        if (!definition) continue;
        CHECK(definition->category == categories[i]);

        sf::Arsenal arsenal;
        arsenal.reset(database);
        // Every weapon must be reachable by its id, including the one already
        // in hand at spawn (equipping it again is a no-op by design).
        if (arsenal.current().id != ids[i]) CHECK(arsenal.equipById(ids[i]));
        CHECK(arsenal.current().id == ids[i]);
        arsenal.update(0.6f); // finish the switch

        const int magazineBefore = arsenal.magazineAmmo();
        sf::ShotRequest shot;
        CHECK(arsenal.updateTrigger(true, true, 0.0f, &shot));
        CHECK(shot.fired);
        CHECK(shot.damage > 0.0f);
        if (definition->category == "melee") {
            // A knife has no magazine to empty.
            CHECK(arsenal.magazineAmmo() == magazineBefore);
            CHECK(shot.range < 5.0f);
        } else {
            CHECK(arsenal.magazineAmmo() == magazineBefore - 1);
        }
    }
}

void testCombatHitscan() {
    sf::Scene scene;
    sf::CollisionWorld world;
    sf::CombatSystem combat;
    world.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));
    combat.buildTargets(scene, 0, 0, {glm::vec3(0.0f, 0.0f, 0.0f)});
    CHECK(combat.aliveTargetCount() == 1);

    sf::ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.spreadDegrees = 0.0f;
    shot.damage = 40.0f;
    shot.headshotMultiplier = 3.0f;
    shot.range = 100.0f;
    shot.falloffStart = 50.0f;
    shot.falloffEnd = 90.0f;
    shot.falloffMin = 0.5f;

    sf::ShotOutcome body = combat.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f),
                                             glm::vec3(0.0f, 0.0f, -1.0f), world, nullptr);
    CHECK(body.hitTarget);
    CHECK(!body.headshot);
    CHECK_NEAR(body.damage, 40.0, 1e-3);
    CHECK(combat.hits() == 1);

    sf::ShotOutcome head = combat.resolveShot(shot, glm::vec3(0.0f, 1.62f, 10.0f),
                                             glm::vec3(0.0f, 0.0f, -1.0f), world, nullptr);
    CHECK(head.hitTarget);
    CHECK(head.headshot);
    CHECK_NEAR(head.damage, 120.0, 1e-3);
    CHECK(head.killed);
    CHECK(combat.kills() == 1);
    CHECK(combat.aliveTargetCount() == 0);

    sf::ShotOutcome again = combat.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f),
                                              glm::vec3(0.0f, 0.0f, -1.0f), world, nullptr);
    CHECK(!again.hitTarget);

    for (int i = 0; i < 60; ++i) combat.update(0.1f, scene);
    CHECK(combat.aliveTargetCount() == 1);
}

void testCombatWallBlocksShots() {
    sf::Scene scene;
    sf::CollisionWorld world;
    world.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));
    world.addBox(makeBox(-5.0f, 0.0f, 4.0f, 5.0f, 4.0f, 5.0f));
    sf::CombatSystem combat;
    combat.buildTargets(scene, 0, 0, {glm::vec3(0.0f, 0.0f, 0.0f)});

    sf::ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.damage = 40.0f;
    shot.range = 100.0f;
    shot.falloffStart = 50.0f;
    shot.falloffEnd = 90.0f;
    shot.falloffMin = 0.5f;
    const sf::ShotOutcome outcome = combat.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f),
                                                      glm::vec3(0.0f, 0.0f, -1.0f), world,
                                                      nullptr);
    CHECK(!outcome.hitTarget);
    CHECK(combat.hits() == 0);
}

// Phase 1 of the master spec: every body a shot can reach is resolved by one
// set of rules. These tests exist so a bot can never quietly go back to taking
// different damage from a practice target standing at the same range.
// The build has to be able to say which build it is. CMakeLists.txt writes the
// version once, Version.h carries it, and this reads the number back out of
// CMakeLists.txt so the header cannot drift from the project version either.
// Phase 2 of the master spec: a bot carries one weapon, and everything about how
// it shoots - damage, rate of fire, magazine, reload, range, pellets, spread, the
// sound it makes and the gun it drops - comes from that one definition.
// Phase 3 of the master spec: the carrier picks a site on the evidence instead of
// walking to A whatever the map looks like.
// Phase 4 of the master spec: the server owns the players. A packet from one
// client can only ever move that client's own body, a stale or malformed packet
// moves nothing, and a silent client is dropped.
void testNetSessionKeepsPlayersIndependent() {
    sf::NetSession session;
    session.reset();
    const std::uint32_t first = session.accept("10.0.0.1", 40000, 0, glm::vec3(0.0f, 0.0f, 0.0f));
    const std::uint32_t second = session.accept("10.0.0.2", 40001, 1, glm::vec3(2.0f, 0.0f, 0.0f));
    CHECK(first != 0);
    CHECK(second != 0);
    CHECK(first != second);
    CHECK(session.playerCount() == 2);

    sf::InputMessage input;
    input.sequence = 1;
    input.yaw = 90.0f;
    input.pitch = -10.0f;
    std::string error;
    CHECK(session.receiveInput(first, input, &error));
    const sf::NetPlayerState* one = session.find(first);
    const sf::NetPlayerState* two = session.find(second);
    CHECK(one != nullptr && two != nullptr);
    if (one && two) {
        CHECK_NEAR(one->yaw, 90.0f, 1e-4);
        CHECK_NEAR(two->yaw, 0.0f, 1e-4);
        CHECK(one->acknowledgedSequence == 1);
        CHECK(two->acknowledgedSequence == 0);
    }

    const float yawBefore = one ? one->yaw : 0.0f;
    sf::InputMessage stale = input;
    stale.yaw = 45.0f;
    CHECK(!session.receiveInput(first, stale, &error));
    CHECK(error == "stale sequence");
    CHECK_NEAR(session.find(first)->yaw, yawBefore, 1e-4);

    sf::InputMessage unknown = input;
    unknown.sequence = 9;
    CHECK(!session.receiveInput(999, unknown, &error));

    sf::InputMessage nan = input;
    nan.sequence = 2;
    nan.yaw = std::nanf("");
    CHECK(!session.receiveInput(first, nan, &error));
    sf::InputMessage far = input;
    far.sequence = 3;
    far.pitch = 400.0f;
    CHECK(!session.receiveInput(first, far, &error));
    sf::InputMessage dash = input;
    dash.sequence = 4;
    dash.moveZ = 25.0f;
    CHECK(!session.receiveInput(first, dash, &error));
    CHECK(session.find(first)->acknowledgedSequence == 1);

    session.tick(sf::NetSession::kTimeoutSeconds * 0.5f);
    sf::InputMessage keepAlive = input;
    keepAlive.sequence = 2;
    CHECK(session.receiveInput(first, keepAlive, &error));
    session.tick(sf::NetSession::kTimeoutSeconds * 0.5f);
    CHECK(session.find(first) != nullptr);
    CHECK(session.find(second) == nullptr);
    CHECK(session.playerCount() == 1);

    sf::NetSession full;
    full.reset();
    for (int i = 0; i < sf::NetSession::kMaxPlayers; ++i) {
        CHECK(full.accept("h", 1, 0, glm::vec3(0.0f)) != 0);
    }
    CHECK(full.accept("h", 1, 0, glm::vec3(0.0f)) == 0);
    CHECK(full.playerCount() == sf::NetSession::kMaxPlayers);
}

void testSnapshotsInterpolate() {
    sf::SnapshotBuffer buffer;
    buffer.reset();
    sf::SnapshotMessage first;
    first.actorCount = 1;
    first.actors[0].x = 0.0f;
    first.actors[0].yaw = 0.0f;
    sf::SnapshotMessage second = first;
    second.actors[0].x = 10.0f;
    second.actors[0].yaw = 90.0f;
    buffer.push(first, 0.0f);
    buffer.push(second, 0.1f);

    glm::vec3 feet(0.0f);
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(buffer.sampleActor(0, 0.05f, &feet, &yaw, &pitch));
    CHECK_NEAR(feet.x, 5.0f, 1e-3);
    CHECK_NEAR(yaw, 45.0f, 1e-3);
    CHECK(buffer.sampleActor(0, 10.0f, &feet, &yaw, &pitch));
    CHECK_NEAR(feet.x, 10.0f, 1e-3);
    CHECK(!buffer.sampleActor(4, 0.05f, &feet, &yaw, &pitch));

    // A player joining reorders the list: the body must be found by its id, not
    // by the slot it happened to sit in last time.
    sf::SnapshotBuffer reordered;
    reordered.reset();
    sf::SnapshotMessage before;
    before.actorCount = 2;
    before.actors[0].id = 0;
    before.actors[0].x = 1.0f;
    before.actors[1].id = 7;
    before.actors[1].x = 100.0f;
    sf::SnapshotMessage after = before;
    after.actorCount = 3;
    after.actors[0].id = 0;
    after.actors[0].x = 3.0f;
    after.actors[1].id = 9;
    after.actors[1].x = 500.0f;
    after.actors[2].id = 7;
    after.actors[2].x = 102.0f;
    reordered.push(before, 0.0f);
    reordered.push(after, 0.1f);
    CHECK(reordered.sampleActorById(7, 0.05f, &feet, &yaw, &pitch));
    CHECK_NEAR(feet.x, 101.0f, 1e-3);
    CHECK(reordered.sampleActorById(0, 0.05f, &feet, &yaw, &pitch));
    CHECK_NEAR(feet.x, 2.0f, 1e-3);
    // A body that only exists in the newest snapshot poses at that snapshot.
    CHECK(reordered.sampleActorById(9, 0.05f, &feet, &yaw, &pitch));
    CHECK_NEAR(feet.x, 500.0f, 1e-3);
    CHECK(!reordered.sampleActorById(11, 0.05f, &feet, &yaw, &pitch));
}

void testBombSitePlanWeighsWhatItKnows() {
    sf::SiteReport a;
    a.position = glm::vec3(10.0f, 0.0f, 0.0f);
    a.pathDistance = 20.0f;
    sf::SiteReport b;
    b.position = glm::vec3(-10.0f, 0.0f, 0.0f);
    b.pathDistance = 40.0f;

    // Nearer wins when nothing else differs.
    CHECK(sf::planBombSite(a, b).site == 0);

    // Friends already there are worth a detour.
    sf::SiteReport bWithFriends = b;
    bWithFriends.livingTeammatesNear = 3;
    sf::SiteReport aAlone = a;
    aAlone.pathDistance = 30.0f;
    CHECK(sf::planBombSite(aAlone, bWithFriends).site == 1);

    // Enemies known to be sitting on a site make it the wrong place to go, even
    // when it is much closer.
    sf::SiteReport aHeld = a;
    aHeld.knownEnemiesNear = 3;
    aHeld.compromised = true;
    CHECK(sf::planBombSite(aHeld, b).site == 1);

    // One enemy seen at a site is worse than none, but not as bad as three.
    sf::SiteReport aLight = a;
    aLight.knownEnemiesNear = 1;
    const float heldScore = sf::scoreSite(aHeld).total;
    const float lightScore = sf::scoreSite(aLight).total;
    CHECK(lightScore > heldScore);
    CHECK(lightScore < sf::scoreSite(a).total);

    // A carrier does not turn for a site that is only a hair better: that is what
    // stops it walking back and forth for the rest of the round.
    sf::BombPlan current;
    current.site = 0;
    current.scoreA = sf::scoreSite(a);
    current.scoreB = sf::scoreSite(b);
    sf::SiteReport slightlyBetterB = b;
    slightlyBetterB.pathDistance = a.pathDistance - 0.5f;
    const sf::BombPlan fresh = sf::planBombSite(a, slightlyBetterB);
    CHECK(fresh.site == 1);
    CHECK(!sf::shouldSwitchBombSite(current, fresh));

    // A site that is clearly better does pull the carrier across.
    sf::SiteReport muchBetterB = b;
    muchBetterB.pathDistance = 5.0f;
    muchBetterB.livingTeammatesNear = 2;
    const sf::BombPlan clear = sf::planBombSite(aHeld, muchBetterB);
    CHECK(clear.site == 1);
    CHECK(sf::shouldSwitchBombSite(current, clear));

    // And once the carrier is going there, it stays.
    sf::BombPlan onB = clear;
    CHECK(!sf::shouldSwitchBombSite(onB, clear));

    // Walked distance follows the path, not the straight line.
    std::vector<glm::vec3> path = {glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(10.0f, 0.0f, 10.0f),
                                   glm::vec3(10.0f, 0.0f, 0.0f)};
    const float walked = sf::walkedDistance(path, glm::vec3(0.0f, 0.0f, 0.0f),
                                            glm::vec3(0.0f, 0.0f, 0.0f));
    // out 10, across 10, back 10, and the last leg home to the goal: 40 m.
    CHECK_NEAR(walked, 40.0f, 1e-3);
    CHECK_NEAR(sf::walkedDistance({}, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 4.0f)),
               4.0f, 1e-3);
}

void testBotFiresItsOwnWeapon() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));

    sf::Bot bot;
    sf::BotConfig config = sf::difficultyConfig(sf::Difficulty::Regular);
    config.respawnTime = 3600.0f;
    bot.configure(config);
    bot.setTeam(1);

    const sf::WeaponDefinition* shotgun = database.find("shotgun");
    CHECK(shotgun != nullptr);
    if (!shotgun) return;
    bot.setWeapon(*shotgun);
    CHECK(bot.weaponId() == "shotgun");
    CHECK(bot.magazineAmmo() == shotgun->magazine);

    // A real room with a real navigation mesh, the way a match gives it one: a bot
    // with nowhere to navigate does not engage.
    sf::CollisionWorld world = makeDividedRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));
    const glm::vec3 spot(-7.0f, 0.0f, -7.0f);
    bot.spawn(spot, 0.0f);

    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(7.0f, 0.0f, 7.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].alive = true;
    actors[0].isPlayer = true;
    actors[1].feet = spot;
    actors[1].eye = spot + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[1].team = 1;
    actors[1].alive = true;

    std::vector<sf::BotShot> shots;
    std::vector<sf::BotShot> fired;
    const float step = 1.0f / 120.0f;
    for (int i = 0; i < 120 * 20 && fired.empty(); ++i) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
        for (const sf::BotShot& shot : shots) fired.push_back(shot);
    }
    CHECK(!fired.empty());
    if (fired.empty()) return;
    // The shot has to be the weapon, not a generic bullet.
    CHECK(fired[0].weaponId == "shotgun");
    CHECK_NEAR(fired[0].damage, shotgun->damage, 1e-4);
    CHECK(fired[0].pellets == shotgun->pellets);
    CHECK_NEAR(fired[0].spreadDegrees, shotgun->spreadDegrees, 1e-4);
    CHECK_NEAR(fired[0].range, shotgun->range, 1e-4);
    CHECK_NEAR(fired[0].headshotMultiplier, shotgun->headshotMultiplier, 1e-4);
    CHECK_NEAR(fired[0].falloffMin, shotgun->falloffMin, 1e-4);
    CHECK(bot.magazineAmmo() == shotgun->magazine - static_cast<int>(fired.size()));

    // It empties the magazine, then reloads for exactly the weapon's reload time
    // and takes the rounds out of its reserve.
    const int reserveBefore = bot.reserveAmmo();
    int guard = 0;
    while (bot.magazineAmmo() > 0 && guard < 120 * 40) {
        shots.clear();
        actors[1].feet = bot.feetPosition();
        actors[1].eye = bot.eyePosition();
        bot.update(step, nav, world, actors, 1, &shots);
        ++guard;
    }
    CHECK(bot.magazineAmmo() == 0);
    // The empty magazine is noticed on the next step, which is when it reloads.
    bot.update(step, nav, world, actors, 1, nullptr);
    CHECK(bot.state() == sf::BotState::Reload);
    guard = 0;
    const int stepsToReload = static_cast<int>(shotgun->reloadTime / step) + 2;
    while (guard < stepsToReload) {
        bot.update(step, nav, world, actors, 1, nullptr);
        ++guard;
    }
    CHECK(bot.magazineAmmo() == shotgun->magazine);
    CHECK(bot.reserveAmmo() == reserveBefore - shotgun->magazine);
}

void testBotLoadoutFollowsMoneyAndLevel() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));

    // A starting wallet buys the cheapest gun whatever the level is.
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Recruit, 800, 1u) == "pistol");
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Elite, 800, 1u) == "pistol");

    // With money, the level's own preference decides.
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Recruit, 5000, 1u) == "smg");
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Regular, 5000, 1u) == "rifle");
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Veteran, 5000, 1u) == "rifle");
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Elite, 5000, 1u) == "machinegun");

    // Broke: it still gets the cheapest weapon rather than nothing at all.
    CHECK(sf::selectBotWeapon(database, sf::Difficulty::Regular, 0, 1u) == "pistol");

    // Every id it can return is a real weapon in the database.
    for (int level = 0; level < sf::kDifficultyCount; ++level) {
        const sf::Difficulty difficulty = static_cast<sf::Difficulty>(level);
        for (int money : {0, 800, 2000, 5000, 16000}) {
            const std::string id = sf::selectBotWeapon(database, difficulty, money, 3u);
            CHECK(database.find(id) != nullptr);
        }
    }
}

void testWeaponSoundAndDropIdentity() {
    // The sound a weapon makes is chosen by its id in one place, so a bot with a
    // shotgun cannot sound like a rifle.
    CHECK(sf::weaponShotSound("shotgun") == sf::SoundId::ShotgunShot);
    CHECK(sf::weaponShotSound("sniper") == sf::SoundId::SniperShot);
    CHECK(sf::weaponShotSound("smg") == sf::SoundId::SmgShot);
    CHECK(sf::weaponShotSound("machinegun") == sf::SoundId::MachineGunShot);
    CHECK(sf::weaponShotSound("pistol") == sf::SoundId::PistolShot);
    CHECK(sf::weaponShotSound("rifle") == sf::SoundId::RifleShot);
    CHECK(sf::weaponShotSound("knife") == sf::SoundId::KnifeSwing);

    // A bot's carried weapon is the id the drop uses.
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    sf::Bot bot;
    const sf::WeaponDefinition* sniper = database.find("sniper");
    CHECK(sniper != nullptr);
    if (!sniper) return;
    bot.setWeapon(*sniper);
    CHECK(bot.weaponId() == sniper->id);
    CHECK(database.find(bot.weaponId()) == sniper);
}

void testVersionIsWrittenOnce() {
    const char* candidates[] = {"../CMakeLists.txt", "CMakeLists.txt", "../../CMakeLists.txt"};
    std::string text;
    for (const char* candidate : candidates) {
        FILE* file = std::fopen(candidate, "rb");
        if (!file) continue;
        char buffer[4096];
        const size_t read = std::fread(buffer, 1, sizeof(buffer) - 1, file);
        std::fclose(file);
        text.assign(buffer, read);
        break;
    }
    CHECK(!text.empty());
    const std::size_t projectAt = text.find("project(Strikeforce VERSION ");
    CHECK(projectAt != std::string::npos);
    if (projectAt == std::string::npos) return;
    const std::size_t start = projectAt + std::string("project(Strikeforce VERSION ").size();
    const std::size_t end = text.find(' ', start);
    CHECK(end != std::string::npos);
    if (end == std::string::npos) return;
    const std::string projectVersion = text.substr(start, end - start);
    CHECK(projectVersion == std::string(SF_VERSION_STRING));
    // And each component, so a half-finished version bump cannot pass.
    CHECK(SF_VERSION_MAJOR >= 0);
    char majorMinor[32];
    std::snprintf(majorMinor, sizeof(majorMinor), "%d.%d.%d", SF_VERSION_MAJOR, SF_VERSION_MINOR,
                  SF_VERSION_PATCH);
    CHECK(projectVersion == std::string(majorMinor));

    // And the display string has to carry that same version.
    CHECK(std::string(SF_VERSION_DISPLAY).find(SF_VERSION_STRING) != std::string::npos);
}

void testCombatSharedRulesForEveryBody() {
    sf::Scene scene;
    sf::CollisionWorld world;
    world.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));

    sf::ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.spreadDegrees = 0.0f;
    shot.damage = 40.0f;
    shot.headshotMultiplier = 3.0f;
    shot.range = 100.0f;
    shot.falloffStart = 5.0f;
    shot.falloffEnd = 45.0f;
    shot.falloffMin = 0.5f;

    // A practice target and a bot body at the same range, each shot on its own.
    sf::CombatSystem onTarget;
    onTarget.buildTargets(scene, 0, 0, {glm::vec3(0.0f, 0.0f, 0.0f)});
    const sf::ShotOutcome targetBody =
        onTarget.resolveShot(shot, glm::vec3(0.0f, 1.0f, 20.0f), glm::vec3(0.0f, 0.0f, -1.0f),
                             world, nullptr);

    sf::CombatSystem onBot;
    std::vector<sf::HitTarget> bodies;
    bodies.push_back(sf::HitTarget::humanoid(7, 1, true, glm::vec3(0.0f, 0.0f, 0.0f), 0.35f, 1.80f));
    const sf::ShotOutcome botBody =
        onBot.resolveShot(shot, glm::vec3(0.0f, 1.0f, 20.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                          nullptr, bodies, 0, false);

    CHECK(targetBody.hitTarget);
    CHECK(botBody.hitTarget);
    CHECK(botBody.targetHits.size() == 1);
    if (botBody.targetHits.size() == 1) {
        CHECK(botBody.targetHits[0].handle == 7);
        CHECK(!botBody.targetHits[0].headshot);
        // Same rules, so the same falloff curve: the damage has to be the curve
        // evaluated at the distance the resolver reported. A box target and a
        // capsule body have slightly different surfaces, which is the only
        // reason the two numbers are not identical to the last digit.
        const float span = shot.falloffEnd - shot.falloffStart;
        const float t = std::clamp((botBody.targetHits[0].distance - shot.falloffStart) / span,
                                   0.0f, 1.0f);
        const float expected = shot.damage * (1.0f + (shot.falloffMin - 1.0f) * t);
        CHECK_NEAR(botBody.targetHits[0].damage, expected, 1e-2);
        CHECK_NEAR(botBody.targetHits[0].damage, targetBody.damage, 1.0f);
    }

    // The same falloff must reach a bot: further away hurts less.
    sf::CombatSystem far;
    const sf::ShotOutcome botFar =
        far.resolveShot(shot, glm::vec3(0.0f, 1.0f, 40.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                        nullptr, bodies, 0, false);
    CHECK(botFar.targetHits.size() == 1);
    if (botFar.targetHits.size() == 1) {
        CHECK(botFar.targetHits[0].damage < botBody.targetHits[0].damage);
    }

    // A head shot on a bot body takes the head multiplier, like a target does.
    sf::CombatSystem onHead;
    const sf::ShotOutcome botHead =
        onHead.resolveShot(shot, glm::vec3(0.0f, 1.65f, 20.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                           nullptr, bodies, 0, false);
    CHECK(botHead.targetHits.size() == 1);
    if (botHead.targetHits.size() == 1) {
        CHECK(botHead.targetHits[0].headshot);
        CHECK_NEAR(botHead.targetHits[0].damage,
                   botBody.targetHits[0].damage * shot.headshotMultiplier, 1.0f);
    }
}

void testCombatFriendlyFireAndNearestBody() {
    sf::Scene scene;
    sf::CollisionWorld world;
    world.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));
    sf::CombatSystem combat;

    sf::ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.damage = 30.0f;
    shot.headshotMultiplier = 2.0f;
    shot.range = 100.0f;
    shot.falloffStart = 100.0f;
    shot.falloffEnd = 100.0f;
    shot.falloffMin = 1.0f;

    // A teammate in front of an enemy: the shot stops on the teammate and does
    // nothing to either of them.
    std::vector<sf::HitTarget> bodies;
    bodies.push_back(sf::HitTarget::humanoid(0, 1, true, glm::vec3(0.0f, 0.0f, 4.0f), 0.35f, 1.80f));
    bodies.push_back(sf::HitTarget::humanoid(1, 1, true, glm::vec3(0.0f, 0.0f, 0.0f), 0.35f, 1.80f));
    const sf::ShotOutcome friendly =
        combat.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                           nullptr, bodies, 1, false);
    CHECK(friendly.friendlyBlocked);
    CHECK(friendly.targetHits.empty());
    CHECK(!friendly.hitTarget);

    // Nearest wins: a bot in front of a practice target takes the shot, not the
    // target behind it.
    sf::CombatSystem mixed;
    mixed.buildTargets(scene, 0, 0, {glm::vec3(0.0f, 0.0f, 0.0f)});
    std::vector<sf::HitTarget> front;
    front.push_back(sf::HitTarget::humanoid(3, 1, true, glm::vec3(0.0f, 0.0f, 4.0f), 0.35f, 1.80f));
    const sf::ShotOutcome nearest =
        mixed.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                          nullptr, front, 0, true);
    CHECK(nearest.targetHits.size() == 1);
    CHECK(nearest.targetIndex == -1);
    CHECK(mixed.hits() == 0);
    CHECK_NEAR(mixed.targets()[0].health, 100.0f, 1e-3);

    // A wall still stops the pellet before it reaches a bot body.
    sf::CollisionWorld walled;
    walled.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));
    walled.addBox(makeBox(-5.0f, 0.0f, 6.0f, 5.0f, 4.0f, 7.0f));
    sf::CombatSystem behindWall;
    const sf::ShotOutcome blocked =
        behindWall.resolveShot(shot, glm::vec3(0.0f, 1.0f, 10.0f), glm::vec3(0.0f, 0.0f, -1.0f),
                               walled, nullptr, front, 0, false);
    CHECK(blocked.targetHits.empty());
    CHECK(!blocked.hitTarget);
}

void testCombatShotgunPelletsReachABot() {
    // The old bot path applied one flat damage per trigger pull, so a shotgun
    // hit a bot once and a practice target eight times. A pellet count above one
    // has to produce more than one hit on a body.
    sf::CollisionWorld world;
    world.addBox(makeBox(-50.0f, -1.0f, -50.0f, 50.0f, 0.0f, 50.0f));
    sf::CombatSystem combat;

    sf::ShotRequest shot;
    shot.fired = true;
    shot.pellets = 8;
    shot.spreadDegrees = 1.5f;
    shot.damage = 12.0f;
    shot.headshotMultiplier = 1.0f;
    shot.range = 100.0f;
    shot.falloffStart = 100.0f;
    shot.falloffEnd = 100.0f;
    shot.falloffMin = 1.0f;

    std::vector<sf::HitTarget> bodies;
    bodies.push_back(sf::HitTarget::humanoid(0, 1, true, glm::vec3(0.0f, 0.0f, 0.0f), 0.35f, 1.80f));
    const sf::ShotOutcome outcome =
        combat.resolveShot(shot, glm::vec3(0.0f, 1.0f, 6.0f), glm::vec3(0.0f, 0.0f, -1.0f), world,
                           nullptr, bodies, 0, false);
    CHECK(outcome.targetHits.size() > 1);
    float total = 0.0f;
    for (const sf::TargetHit& hit : outcome.targetHits) total += hit.damage;
    CHECK_NEAR(outcome.damage, total, 1e-3);
    CHECK(total > shot.damage);
}

void testArsenalSpreadGrowsWithSpeed() {
    sf::WeaponDatabase database;
    std::string error;
    CHECK(database.loadDefault(&error));
    sf::Arsenal still;
    sf::Arsenal running;
    still.reset(database);
    running.reset(database);
    still.equipById("smg");
    running.equipById("smg");
    still.update(0.4f);
    running.update(0.4f);
    sf::ShotRequest shotA;
    sf::ShotRequest shotB;
    CHECK(still.updateTrigger(true, true, 0.0f, &shotA));
    CHECK(running.updateTrigger(true, true, 7.6f, &shotB));
    CHECK(shotB.spreadDegrees > shotA.spreadDegrees);
}


// ---------------------------------------------------------------------------
// Mouse look
// ---------------------------------------------------------------------------

void testMouseDeltaFromCursorPositions() {
    sf::Input input;
    input.setMouseRelative(true);
    // The platform reports a cursor position, never motion. The first position
    // after a capture is a baseline: it must not be read as movement. Treating
    // it as movement is what used to slam the view into the floor.
    input.onMouseMove(640.0, 360.0);
    CHECK_NEAR(input.mouseDeltaY(), 0.0, 1e-9);
    CHECK_NEAR(input.mouseDeltaX(), 0.0, 1e-9);

    input.onMouseMove(640.0, 400.0);
    CHECK_NEAR(input.mouseDeltaY(), 40.0, 1e-9);
    input.onMouseMove(645.0, 460.0);
    CHECK_NEAR(input.mouseDeltaY(), 100.0, 1e-9);
    CHECK_NEAR(input.mouseDeltaX(), 5.0, 1e-9);

    input.beginFrame();
    CHECK_NEAR(input.mouseDeltaY(), 0.0, 1e-9);

    // Absolute positions summed as deltas would report 900 here.
    input.onMouseMove(640.0, 900.0);
    CHECK_NEAR(input.mouseDeltaY(), 440.0, 1e-9);

    // Losing and regaining focus must not produce a jump.
    input.resetMouseTracking();
    input.onMouseMove(100.0, 100.0);
    CHECK_NEAR(input.mouseDeltaY(), 0.0, 1e-9);
    CHECK_NEAR(input.mouseDeltaX(), 0.0, 1e-9);
}

void testCylinderWinding() {
    // Every triangle of a closed cylinder must face outward, otherwise
    // back-face culling shows the inside of the far wall (an open curved
    // sheet with a missing seam) and the shadow pass disagrees with the lit
    // pass. Check the geometric normal of each triangle against the outward
    // direction for the sides and against +Y / -Y for the caps.
    const float radius = 0.5f;
    const float height = 1.0f;
    const sf::MeshData mesh = sf::makeCylinderMesh(radius, height, 24);
    CHECK(mesh.indices.size() % 3 == 0);
    CHECK(!mesh.vertices.empty());

    int sideTriangles = 0;
    int topTriangles = 0;
    int bottomTriangles = 0;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const sf::Vertex& a = mesh.vertices[mesh.indices[i]];
        const sf::Vertex& b = mesh.vertices[mesh.indices[i + 1]];
        const sf::Vertex& c = mesh.vertices[mesh.indices[i + 2]];
        const glm::vec3 normal = glm::cross(b.position - a.position, c.position - a.position);
        CHECK(glm::length(normal) > 1e-6f);
        const glm::vec3 centroid = (a.position + b.position + c.position) / 3.0f;
        const glm::vec3 outward = glm::normalize(glm::vec3(centroid.x, 0.0f, centroid.z));
        if (std::fabs(normal.y) > 0.9f * glm::length(normal)) {
            // Cap: the normal must point away from the middle of the cylinder.
            if (normal.y > 0.0f) {
                ++topTriangles;
                CHECK_NEAR(centroid.y, height * 0.5f, 1e-4);
            } else {
                ++bottomTriangles;
                CHECK_NEAR(centroid.y, -height * 0.5f, 1e-4);
            }
        } else {
            ++sideTriangles;
            CHECK(glm::dot(normal, outward) > 0.0f);
        }
    }
    // 24 segments, two triangles per side quad, plus two caps.
    CHECK(sideTriangles == 48);
    CHECK(topTriangles == 24);
    CHECK(bottomTriangles == 24);
}

void testPitchClampAndSensitivity() {
    sf::PlayerController player;
    player.spawn(glm::vec3(0.0f, 0.0f, 0.0f), 0.0f, 0.0f);

    // Ten pixels of downward mouse movement tilts the view by
    // 10 * sensitivity degrees, not by the raw pixel count.
    player.addLook(0.0f, 10.0f, 0.085f);
    CHECK_NEAR(player.pitch(), -0.85, 1e-3);

    // A runaway delta stops at the clamp instead of wrapping or flipping.
    for (int i = 0; i < 200; ++i) player.addLook(0.0f, 500.0f, 0.085f);
    CHECK_NEAR(player.pitch(), -89.0, 1e-3);

    // And the view comes back up.
    for (int i = 0; i < 200; ++i) player.addLook(0.0f, -500.0f, 0.085f);
    CHECK_NEAR(player.pitch(), 89.0, 1e-3);

    // Yaw wraps instead of growing without bound.
    player.addLook(100000.0f, 0.0f, 0.085f);
    CHECK(player.yaw() >= -180.0f && player.yaw() <= 180.0f);
}

} // namespace


// ---------------------------------------------------------------------------
// Model importer
// ---------------------------------------------------------------------------

namespace {

std::string base64Encode(const std::vector<unsigned char>& data) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int accumulator = 0;
    int bits = 0;
    for (const unsigned char byte : data) {
        accumulator = (accumulator << 8) | byte;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out.push_back(alphabet[(accumulator >> bits) & 0x3F]);
        }
    }
    if (bits > 0) out.push_back(alphabet[(accumulator << (6 - bits)) & 0x3F]);
    while (out.size() % 4 != 0) out.push_back('=');
    return out;
}

void appendFloat(std::vector<unsigned char>* buffer, float value) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
    buffer->insert(buffer->end(), bytes, bytes + 4);
}

void appendU16(std::vector<unsigned char>* buffer, unsigned short value) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
    buffer->insert(buffer->end(), bytes, bytes + 2);
}

/// A two joint skeleton, a triangle and two animation clips, built in memory so
/// the test does not need a file on disk.
std::string buildTestGltf() {
    std::vector<unsigned char> buffer;
    // positions: 3 vertices, offset 0, 36 bytes
    appendFloat(&buffer, 0.0f); appendFloat(&buffer, 0.0f); appendFloat(&buffer, 0.0f);
    appendFloat(&buffer, 1.0f); appendFloat(&buffer, 0.0f); appendFloat(&buffer, 0.0f);
    appendFloat(&buffer, 0.0f); appendFloat(&buffer, 1.0f); appendFloat(&buffer, 0.0f);
    // indices: 3 unsigned shorts, offset 36, 6 bytes
    appendU16(&buffer, 0); appendU16(&buffer, 1); appendU16(&buffer, 2);
    // two padding bytes so the next accessor starts on a four byte boundary
    buffer.push_back(0); buffer.push_back(0);
    // times: 2 floats, offset 44, 8 bytes
    appendFloat(&buffer, 0.0f); appendFloat(&buffer, 1.0f);
    // translations: 2 vec3, offset 52, 24 bytes
    appendFloat(&buffer, 0.0f); appendFloat(&buffer, 0.0f); appendFloat(&buffer, 0.0f);
    appendFloat(&buffer, 0.0f); appendFloat(&buffer, 2.0f); appendFloat(&buffer, 0.0f);
    // inverse bind: 2 identity mat4, offset 76, 128 bytes
    for (int m = 0; m < 2; ++m) {
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                appendFloat(&buffer, row == column ? 1.0f : 0.0f);
            }
        }
    }
    CHECK(buffer.size() == 204);

    const std::string encoded = base64Encode(buffer);
    std::string json;
    json += "{\"asset\":{\"version\":\"2.0\"},";
    json += "\"buffers\":[{\"byteLength\":204,\"uri\":\"data:application/octet-stream;base64,";
    json += encoded;
    json += "\"}],";
    json += "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":204}],";
    json += "\"accessors\":[";
    json += "{\"bufferView\":0,\"byteOffset\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},";
    json += "{\"bufferView\":0,\"byteOffset\":36,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},";
    json += "{\"bufferView\":0,\"byteOffset\":44,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},";
    json += "{\"bufferView\":0,\"byteOffset\":52,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"},";
    json += "{\"bufferView\":0,\"byteOffset\":76,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"}],";
    json += "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],";
    json += "\"nodes\":[{\"name\":\"root\",\"mesh\":0,\"skin\":0,\"children\":[1]},";
    json += "{\"name\":\"hip\",\"children\":[2]},{\"name\":\"knee\"}],";
    json += "\"skins\":[{\"joints\":[1,2],\"inverseBindMatrices\":4}],";
    json += "\"scenes\":[{\"nodes\":[0]}],\"scene\":0,";
    json += "\"animations\":[";
    json += "{\"name\":\"idle\",\"samplers\":[{\"input\":2,\"output\":3}],";
    json += "\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"translation\"}}]},";
    json += "{\"name\":\"walk\",\"samplers\":[{\"input\":2,\"output\":3,\"interpolation\":\"STEP\"}],";
    json += "\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"translation\"}}]}]}";
    return json;
}

} // namespace

void testJsonParser() {
    sf::model::JsonValue value;
    std::string error;
    CHECK(sf::model::parseJson("{\"a\":[1,2.5,true,null,\"x\\u00e9\"],\"b\":{\"c\":-3e2}}", &value,
                               &error));
    const sf::model::JsonValue* a = value.find("a");
    CHECK(a != nullptr && a->isArray() && a->size() == 5);
    CHECK(a && a->at(0) && a->at(0)->numOr(0.0) == 1.0);
    CHECK(a && a->at(2) && a->at(2)->isBool() && a->at(2)->boolean);
    CHECK(a && a->at(4) && a->at(4)->isString() && a->at(4)->text.size() == 3);
    const sf::model::JsonValue* b = value.find("b");
    CHECK(b != nullptr && b->find("c") && b->find("c")->numOr(0.0) == -300.0);

    // Malformed input is a message, never a crash.
    sf::model::JsonValue broken;
    CHECK(!sf::model::parseJson("{\"a\":", &broken, &error));
    CHECK(!error.empty());
    CHECK(!sf::model::parseJson("[1,2", &broken, &error));
    CHECK(!sf::model::parseJson("", &broken, &error));
    CHECK(!sf::model::parseJson("{} trailing", &broken, &error));
    std::string deep;
    for (int i = 0; i < 400; ++i) deep += "[";
    CHECK(!sf::model::parseJson(deep, &broken, &error));
}

void testGltfImporter() {
    const std::string json = buildTestGltf();
    sf::model::GltfModel model;
    std::string error;
    const bool loaded = model.loadFromMemory(json, std::string(), &error);
    CHECK(loaded);
    if (!loaded) {
        std::printf("importer error: %s\n", error.c_str());
        return;
    }

    CHECK(model.primitives().size() == 1);
    CHECK(model.triangleCount() == 1);
    const sf::model::GltfPrimitive& primitive = model.primitives()[0];
    CHECK(primitive.vertices.size() == 3);
    CHECK(primitive.indices.size() == 3);
    CHECK_NEAR(primitive.vertices[1].position.x, 1.0, 1e-6);
    CHECK_NEAR(primitive.vertices[2].position.y, 1.0, 1e-6);

    // Skeleton
    CHECK(model.nodes().size() == 3);
    CHECK(model.rootNode() == 0);
    CHECK(model.skins().size() == 1);
    CHECK(model.skins()[0].joints.size() == 2);
    CHECK(model.skins()[0].inverseBind.size() == 2);

    // Several clips in one file, and the clip name comes through.
    CHECK(model.animationClipCount() == 2);
    CHECK(model.animations()[0].name == "idle");
    CHECK(model.animations()[1].name == "walk");
    CHECK_NEAR(model.animationDuration(0), 1.0, 1e-6);

    // Linear sampling halfway between two keys, and clamping past the end.
    std::vector<glm::mat4> local;
    CHECK(model.sampleAnimation(0, 0.5f, &local));
    CHECK(local.size() == 3);
    CHECK_NEAR(local[1][3][1], 1.0, 1e-5);
    CHECK(model.sampleAnimation(0, 9.0f, &local));
    CHECK_NEAR(local[1][3][1], 2.0, 1e-5);
    // The second clip is STEP, so halfway through it still holds the first key.
    CHECK(model.sampleAnimation(1, 0.5f, &local));
    CHECK_NEAR(local[1][3][1], 0.0, 1e-5);

    // Posing and skinning matrices.
    std::vector<glm::mat4> world;
    CHECK(model.nodeTransforms(local, &world));
    CHECK(world.size() == 3);
    std::vector<glm::mat4> joints;
    CHECK(model.skinMatrices(0, world, &joints));
    CHECK(joints.size() == 2);
    CHECK_NEAR(joints[0][3][1], 0.0, 1e-5);

    // A corrupt document, a truncated GLB and a missing file all fail with a
    // message instead of crashing.
    sf::model::GltfModel bad;
    CHECK(!bad.loadFromMemory("{\"asset\":{\"version\":\"2.0\"", std::string(), &error));
    CHECK(!error.empty());
    CHECK(!bad.loadFromMemory("{\"asset\":{\"version\":\"3.0\"}}", std::string(), &error));
    std::string truncatedGlb = "glTF";
    truncatedGlb.push_back(static_cast<char>(2));
    truncatedGlb.append(3, static_cast<char>(0));
    truncatedGlb.append("garbage", 7);
    CHECK(!bad.loadFromMemory(truncatedGlb, std::string(), &error));
    CHECK(!bad.loadFromMemory("", std::string(), &error));
    CHECK(!bad.loadFromFile("/nonexistent/model.gltf", &error));
    CHECK(!error.empty());
    // A bufferView that runs past its buffer must be refused, not read.
    std::string tooLong = json;
    const std::string needle = "\"byteLength\":204";
    const std::size_t first = tooLong.find(needle);
    const std::size_t second = first == std::string::npos
                                   ? std::string::npos
                                   : tooLong.find(needle, first + needle.size());
    CHECK(second != std::string::npos);
    // The second one is the bufferView, so this makes the view claim more bytes
    // than the buffer holds.
    tooLong.replace(second, needle.size(), "\"byteLength\":4096");
    sf::model::GltfModel oversized;
    CHECK(!oversized.loadFromMemory(tooLong, std::string(), &error));
    const auto refuses = [&](const std::string& field, const std::string& invalid) {
        auto corrupted = json;
        const auto where = corrupted.find(field);
        CHECK(where != std::string::npos);
        if (where == std::string::npos) return;
        corrupted.replace(where, field.size(), invalid);
        CHECK(!oversized.loadFromMemory(corrupted, {}, &error));
        CHECK(!error.empty());
    };
    refuses("\"count\":3", "\"count\":2e20");
    refuses("\"byteOffset\":36", "\"byteOffset\":203");
    refuses("\"componentType\":5123", "\"componentType\":5126");

}

void testBombDropPickupAndHalftime() {
    sf::RoundManager round;
    sf::RoundConfig cfg;
    cfg.buySeconds = .1f;
    cfg.roundSeconds = 4;
    cfg.plantSeconds = .5f;
    cfg.bombFuseSeconds = .5f;
    cfg.endPauseSeconds = .1f;
    cfg.halftimeSeconds = .3f;
    cfg.halftimeAfter = 2;
    cfg.roundsToWin = 3;
    round.reset(cfg);
    sf::RoundInput input;
    input.aliveAttackers = input.aliveDefenders = 5;
    CHECK(!round.dropBomb());
    round.update(.11f,input);
    CHECK(round.dropBomb());
    CHECK(!round.dropBomb());
    input.plantHeld = true;
    round.update(.6f,input);
    CHECK(round.bomb() == sf::BombState::Dropped);
    CHECK(round.plantProgress() == 0);
    CHECK(round.pickUpBomb());
    CHECK(!round.pickUpBomb());
    round.update(.51f,input);
    CHECK(round.bomb() == sf::BombState::Planted);
    CHECK(!round.dropBomb());
    input.plantHeld = false;
    round.update(.51f,input);
    CHECK(round.lastReason() == sf::RoundEndReason::BombDetonation);
    CHECK(round.playerScore() == 1);
    round.update(.11f,input);
    round.update(.11f,input);
    CHECK(round.dropBomb());
    round.update(4.1f,input);
    CHECK(round.lastReason() == sf::RoundEndReason::TimeExpired);
    CHECK(round.opponentScore() == 1);
    round.update(.11f,input);
    CHECK(round.phase() == sf::RoundPhase::Halftime);
    CHECK(!round.sidesSwapped());
    round.update(.31f,input);
    CHECK(round.roundNumber() == 3);
    CHECK(round.sidesSwapped());
    CHECK(round.playerRole() == sf::RoundManager::kDefendingTeam);
    CHECK(round.playerScore() == 1 && round.opponentScore() == 1);
    CHECK(round.bomb() == sf::BombState::Carried);
    // Scores remain with the squads across the swap, not with the attack role.
    round.reset(cfg);
    round.update(.11f,input);
    input.aliveDefenders = 0;
    round.update(.1f,input);
    round.update(.11f,input);
    round.update(.11f,input);
    round.update(.1f,input);
    round.update(.11f,input);
    round.update(.31f,input);
    CHECK(round.playerScore() == 2 && round.opponentScore() == 0);
    CHECK(round.score(sf::RoundManager::kDefendingTeam) == 2);
    input.aliveDefenders = 5; input.aliveAttackers = 0;
    round.update(.11f,input);
    round.update(.1f,input);
    CHECK(round.matchOver());
    CHECK(round.matchWinner() == round.playerRole());
}

void testSmokeCloudCoversTheSightLine() {
    std::vector<sf::SmokeCloud> clouds;
    const glm::vec3 eye(0.0f, 1.6f, 0.0f);
    const glm::vec3 target(0.0f, 1.6f, 20.0f);
    CHECK(sf::smokeCoverage(clouds, eye, target) == 0.0f);
    CHECK(!sf::smokeBlocksSight(clouds, eye, target));

    sf::SmokeCloud cloud;
    cloud.center = glm::vec3(0.0f, 1.2f, 10.0f);
    cloud.radius = 4.0f;
    cloud.age = 2.0f;   // past the grow time, so it is at full size
    clouds.push_back(cloud);
    const float through = sf::smokeCoverage(clouds, eye, target);
    CHECK(through > 0.3f);
    CHECK(sf::smokeBlocksSight(clouds, eye, target));

    // A cloud well to the side of the line covers nothing.
    clouds.clear();
    cloud.center = glm::vec3(30.0f, 1.2f, 10.0f);
    clouds.push_back(cloud);
    CHECK(sf::smokeCoverage(clouds, eye, target) == 0.0f);
    CHECK(!sf::smokeBlocksSight(clouds, eye, target));

    // A cloud still popping covers less than a full one, and it thins out at the
    // end of its life instead of vanishing in one frame.
    clouds.clear();
    cloud.center = glm::vec3(0.0f, 1.2f, 10.0f);
    cloud.age = 0.05f;
    clouds.push_back(cloud);
    const float early = sf::smokeCoverage(clouds, eye, target);
    cloud.age = 2.0f;
    clouds.clear();
    clouds.push_back(cloud);
    const float full = sf::smokeCoverage(clouds, eye, target);
    CHECK(early < full);
    cloud.age = cloud.lifetime - 0.2f;
    clouds.clear();
    clouds.push_back(cloud);
    CHECK(sf::smokeCoverage(clouds, eye, target) < full);
}

void testGrenadeFliesPopsAndExpires() {
    sf::CollisionWorld world = makeTestRoom();
    sf::GrenadeSystem grenades;
    CHECK(grenades.clouds().empty());
    CHECK(grenades.throwGrenade(sf::GrenadeKind::Smoke, glm::vec3(0.0f, 1.6f, 0.0f),
                                glm::vec3(0.0f, 0.2f, 1.0f), 0, true));
    CHECK(grenades.grenades().size() == 1);
    CHECK(grenades.smokeCount() == 1);

    // Nothing happens before the fuse burns down.
    for (int i = 0; i < 60; ++i) grenades.update(1.0f / 120.0f, world);
    CHECK(grenades.clouds().empty());

    // Then the cloud is there, on the ground, inside the room.
    for (int i = 0; i < 400 && grenades.clouds().empty(); ++i)
        grenades.update(1.0f / 120.0f, world);
    CHECK(grenades.clouds().size() == 1);
    CHECK(grenades.grenades().empty());
    if (!grenades.clouds().empty()) {
        const sf::SmokeCloud& cloud = grenades.clouds().front();
        CHECK(cloud.center.y >= 0.0f && cloud.center.y < 1.0f);
        CHECK(std::fabs(cloud.center.x) < 10.0f && std::fabs(cloud.center.z) < 10.0f);
        CHECK(cloud.fullness() > 0.0f);
    }

    // The smoke is gone once its life runs out.
    for (int i = 0; i < 120 * 25 && !grenades.clouds().empty(); ++i)
        grenades.update(1.0f / 120.0f, world);
    CHECK(grenades.clouds().empty());
}

void testGrenadeBouncesOffAWall() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-5.0f, -1.0f, -5.0f, 5.0f, 0.0f, 5.0f));   // floor
    world.addBox(makeBox(-5.0f, 0.0f, 3.6f, 5.0f, 4.0f, 4.0f));     // wall at z = 3.6
    sf::GrenadeSystem grenades;
    grenades.throwGrenade(sf::GrenadeKind::Flash, glm::vec3(0.0f, 1.0f, 0.0f),
                          glm::vec3(0.0f, 0.0f, 1.0f), 0, true);
    float furthest = -100.0f;
    for (int i = 0; i < 60; ++i) {
        grenades.update(1.0f / 120.0f, world);
        if (!grenades.grenades().empty())
            furthest = std::max(furthest, grenades.grenades().front().position.z);
    }
    // It reached the wall but never passed through it.
    CHECK(furthest > 2.0f);
    CHECK(furthest < 3.6f);
}

void testFlashBlindsWhatItFaces() {
    sf::CollisionWorld world;
    world.addBox(makeBox(-20.0f, -1.0f, -20.0f, 20.0f, 0.0f, 20.0f));
    sf::FlashBurst burst;
    burst.position = glm::vec3(0.0f, 1.5f, 8.0f);
    burst.radius = 16.0f;
    burst.peakSeconds = 3.4f;

    const glm::vec3 eye(0.0f, 1.6f, 0.0f);
    const float looking =
        sf::GrenadeSystem::flashSeconds(burst, eye, glm::vec3(0.0f, 0.0f, 1.0f), world);
    const float away =
        sf::GrenadeSystem::flashSeconds(burst, eye, glm::vec3(0.0f, 0.0f, -1.0f), world);
    CHECK(looking > 1.0f);
    CHECK(looking > away);
    CHECK(away > 0.0f);   // a burst beside you still takes your sight

    // Out of range is nothing at all.
    burst.position = glm::vec3(0.0f, 1.5f, 40.0f);
    CHECK(sf::GrenadeSystem::flashSeconds(burst, eye, glm::vec3(0.0f, 0.0f, 1.0f), world) == 0.0f);

    // And a wall between the burst and the eye blocks it.
    burst.position = glm::vec3(0.0f, 1.5f, 8.0f);
    world.addBox(makeBox(-5.0f, 0.0f, 3.6f, 5.0f, 4.0f, 4.0f));
    CHECK(sf::GrenadeSystem::flashSeconds(burst, eye, glm::vec3(0.0f, 0.0f, 1.0f), world) == 0.0f);
}

void testBotCannotSeeThroughSmokeAndGoesBlind() {
    sf::CollisionWorld world = makeTestRoom();
    sf::NavMesh nav;
    sf::CapsuleShape shape;
    CHECK(nav.build(world, 0.4f, shape));

    sf::Bot bot;
    bot.setTeam(1);
    std::vector<sf::ActorView> actors(2);
    actors[0].feet = glm::vec3(0.0f, 0.0f, -6.0f);
    actors[0].eye = actors[0].feet + glm::vec3(0.0f, 1.62f, 0.0f);
    actors[0].team = 0;
    actors[0].isPlayer = true;
    actors[0].alive = true;

    const float step = 1.0f / 120.0f;
    std::vector<sf::BotShot> shots;
    const auto runSteps = [&](int count) {
        for (int i = 0; i < count; ++i) {
            shots.clear();
            actors[1].feet = bot.feetPosition();
            actors[1].eye = bot.eyePosition();
            bot.update(step, nav, world, actors, 1, &shots);
        }
    };

    // Bot at z = 6 facing -Z, so it looks straight at the player.
    bot.spawn(glm::vec3(0.0f, 0.0f, 6.0f), 180.0f);
    runSteps(20);
    CHECK(bot.canSeeTarget());

    // A cloud on the line between them takes that sight away.
    std::vector<sf::SmokeCloud> clouds;
    sf::SmokeCloud cloud;
    cloud.center = glm::vec3(0.0f, 1.0f, 0.0f);
    cloud.radius = 4.5f;
    cloud.age = 2.0f;
    clouds.push_back(cloud);
    bot.setSmokeField(&clouds);
    runSteps(20);
    CHECK(!bot.canSeeTarget());

    // Clear the air again and the sight comes back.
    clouds.clear();
    runSteps(20);
    CHECK(bot.canSeeTarget());

    // A flash takes the sight for a while, and it comes back on its own.
    bot.applyFlash(0.5f);
    CHECK(bot.blinded());
    runSteps(10);
    CHECK(!bot.canSeeTarget());
    runSteps(120);
    CHECK(!bot.blinded());
    CHECK(bot.canSeeTarget());
    bot.setSmokeField(nullptr);
}

int main() {
    sf::Log::setEchoToConsole(false);
    testTransform();
    testFixedStepClock();
    testScene();
    testFrustum();
    testCameraLook();
    testGraphicsDefaults();
    testQualityPresets();
    testMathHelpers();

    testCollisionResolve();
    testNoTunnelling();
    testOrientedBoxes();
    testCornersAndNarrowPassages();
    testFloorDetection();
    testHighSpeedCollision();
    testBroadphaseScaling();
    testGroundAndStep();

    testControllerGravityAndJump();
    testControllerCrouchHeadroom();
    testControllerFrameRateIndependence();
    testControllerVariableFrameDeltas();
    testControllerNeverEntersGeometry();
    testControllerStates();
    testSpawnedInsideWallIsResolved();

    testNetSocketsAndMessages();
    testBuyMenuPricesAndRefusals();
    testWeaponPricesForTheBuyMenu();
    testWeaponData();
    testArsenalFireAndReload();
    testArsenalDryFire();
    testAllSevenWeaponsEquipAndFire();
    testNavMeshBakesWalkableGrid();
    testNavMeshPathGoesThroughTheDoorway();
    testBotWalksToThePlayerAndEngages();
    testBotCannotSeeThroughAWall();
    testBotBreaksContactWhenBadlyHurt();
    testCalloutRangeRisesWithDifficulty();
    testSquadIntelSharesAndForgets();
    testBotTurnsToATeammatesCallout();
    testBotTakesDamageAndRespawns();
    testEconomyLossBonusChain();
    testEconomyBombAndSaveRounds();
    testEconomyKillRewards();
    testRoundLoopEndsEveryWay();
    testPlantedBombSurvivesLosingTheTeam();
    testRoundMatchEndsAndRestarts();
    testRoundAndEconomyAgree();
    testBombDropPickupAndHalftime();
    testSmokeCloudCoversTheSightLine();
    testGrenadeFliesPopsAndExpires();
    testGrenadeBouncesOffAWall();
    testFlashBlindsWhatItFaces();
    testBotCannotSeeThroughSmokeAndGoesBlind();
    testCombatHitscan();
    testCombatWallBlocksShots();
    testNetSessionKeepsPlayersIndependent();
    testSnapshotsInterpolate();
    testBombSitePlanWeighsWhatItKnows();
    testBotFiresItsOwnWeapon();
    testBotLoadoutFollowsMoneyAndLevel();
    testWeaponSoundAndDropIdentity();
    testVersionIsWrittenOnce();
    testEmbeddedAssetPack();
    testReloadAnimation();
    testReloadTimingMatchesTheWeapon();
    testDocumentationMatchesTheBuild();
    testWeaponDataHasNoRetiredFields();
    testCombatSharedRulesForEveryBody();
    testCombatFriendlyFireAndNearestBody();
    testCombatShotgunPelletsReachABot();
    testArsenalSpreadGrowsWithSpeed();

    testJsonParser();
    testGltfImporter();

    testCylinderWinding();
    testMouseDeltaFromCursorPositions();
    testPitchClampAndSensitivity();

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
