#include "Game/GameApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <thread>

#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/FileSystem.h"
#include "Core/Version.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Game/GameConstants.h"
#include "Game/MapBuilder.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {

// The player's own hands: buying, grenades, dropping and picking up weapons, the
// ground-weapon highlight and the weapon models the player sees.

bool GameApp::buyItem(std::size_t index) {
    if (index >= m_buyMenu.itemCount()) return false;
    const BuyItem& chosen = m_buyMenu.item(index);
    if (chosen.isGrenade) {
        const int max = chosen.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        int& carried = chosen.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                : m_flashGrenades;
        if (carried >= max) {
            SF_INFO("Buy refused: already carrying %d %s", carried,
                    grenadeKindName(chosen.grenadeKind));
            return false;
        }
        if (m_playerMoney < chosen.price) {
            SF_INFO("Buy refused: %s", chosen.label.c_str());
            return false;
        }
        m_playerMoney -= chosen.price;
        ++carried;
        m_audio.play(SoundId::Purchase, 0.6f);
        SF_INFO("Bought %s, %d carried, $%d left", chosen.label.c_str(), carried, m_playerMoney);
        return true;
    }
    if (m_buyMenu.item(index).isArmour && m_playerArmour > 0.0f) {
        // Already wearing kevlar: buying it again would take his money for
        // nothing, and the card already says WORN.
        SF_INFO("Buy refused: kevlar is already on");
        return false;
    }
    const std::string bought = m_buyMenu.purchase(index, &m_playerMoney);
    if (bought.empty()) {
        SF_INFO("Buy refused: %s", m_buyMenu.item(index).label.c_str());
        return false;
    }
    if (bought == "armour") {
        m_playerArmour = 100.0f;
    } else {
        m_arsenal.refillWeapon(bought);
        m_arsenal.equipById(bought);
    }
    m_audio.play(SoundId::Purchase, 0.6f);
    SF_INFO("Bought %s, $%d left", bought.c_str(), m_playerMoney);
    return true;
}

void GameApp::throwGrenade(GrenadeKind kind) {
    if (!m_playerAlive || m_round.phase() != RoundPhase::Live) return;
    int& carried = kind == GrenadeKind::Smoke ? m_smokeGrenades : m_flashGrenades;
    if (carried <= 0) {
        SF_INFO("No %s carried", grenadeKindName(kind));
        return;
    }
    const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
    const glm::vec3 origin = m_player.eyePosition() + forward * 0.45f;
    // A throw leaves the hand with a little lift so it arcs instead of firing
    // flat at the crosshair.
    const glm::vec3 direction = forward + glm::vec3(0.0f, 0.10f, 0.0f);
    if (!m_grenades.throwGrenade(kind, origin, direction, playerRole(), true)) return;
    --carried;
    m_audio.play(SoundId::KnifeSwing, 0.5f);
    SF_INFO("%s thrown, %d left", grenadeKindName(kind), carried);
}

void GameApp::dropWeapon(const std::string& id, const glm::vec3& position, int magazine) {
    const HeldWeapon* held = heldWeaponFor(id);
    if (held == nullptr || held->bodyMesh == 0) return;
    const EntityId entity = m_scene.createEntity("ground-" + id);
    Entity& weapon = m_scene.entity(entity);
    // Rest pose: down on its side and laid across the lane at an angle, the way
    // a rifle is dropped. Across the view the whole length of it is on screen;
    // along the view it foreshortens to a stick, and stood upright it is a
    // vertical line. True scale, the same mesh the man is carrying.
    const float acrossLane = -m_player.yaw() + 28.0f;
    weapon.transform.position = position + glm::vec3(0.0f, 0.09f, 0.0f);
    weapon.transform.scale = glm::vec3(1.0f);
    weapon.transform.rotationDegrees = glm::vec3(0.0f, acrossLane, 90.0f);
    weapon.worldBoundsCenter = weapon.transform.position;
    weapon.worldBoundsRadius = 0.6f;
    // Its own copy of the material, so the highlight on the one he can reach
    // does not light up every gun in the level.
    const uint32_t source = held->material != 0 ? held->material : m_arenaHandles.weaponMaterial;
    Material dropped = m_scene.material(source);
    // A gun lying in the shade of a wall came out black: the albedo is dark
    // metal and in shadow there is nothing to catch. The dropped weapon takes a
    // plain mid tone with a faint self lit floor, which is what makes it read as
    // a gun on the pavement instead of a smudge. One material on one small
    // object, no extra pass.
    dropped.albedoTexture = 0;
    dropped.tint = glm::vec3(0.95f, 0.89f, 0.74f);
    dropped.roughness = 0.42f;
    const glm::vec3 baseEmissive(0.34f, 0.30f, 0.22f);
    dropped.emissive = baseEmissive;
    const uint32_t dropMaterial = m_scene.addMaterial(dropped);
    m_scene.setMesh(entity, held->bodyMesh, dropMaterial, true);
    m_groundWeapons.push_back({id, weapon.transform.position, magazine, entity, dropMaterial,
                               baseEmissive});
    SF_INFO("Weapon on the ground: %s at %.1f %.1f %.1f", id.c_str(), position.x, position.y,
            position.z);
}

const GameApp::GroundWeapon* GameApp::weaponInReach() const {
    if (!m_playerAlive) return nullptr;
    const glm::vec3 eye = m_player.eyePosition();
    const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
    const GroundWeapon* best = nullptr;
    // Measured from the eye, so this is roughly arm's length plus a step: he
    // should not have to stand on it for the prompt to appear.
    float bestDistance = 3.2f;
    for (const GroundWeapon& weapon : m_groundWeapons) {
        const glm::vec3 toWeapon = weapon.position - eye;
        const float distance = glm::length(toWeapon);
        if (distance > bestDistance) continue;
        if (distance > 1e-3f && glm::dot(toWeapon / distance, forward) < 0.35f) continue;
        best = &weapon;
        bestDistance = distance;
    }
    return best;
}

bool GameApp::pickUpWeapon() {
    const GroundWeapon* weapon = weaponInReach();
    if (weapon == nullptr) return false;
    const std::string id = weapon->id;
    const EntityId entityId = weapon->entity;
    const int groundMagazine = weapon->magazine;
    // What is in his hands goes down where he is standing, carrying its own
    // magazine. Taking a gun off the floor is a swap, not a second gun.
    const std::string previousId = m_arsenal.current().id;
    const int previousMagazine = m_arsenal.magazineAmmo();
    // Park the entity out of the world: the scene has no removal, and a weapon
    // under the level is invisible and costs nothing.
    Entity& entity = m_scene.entity(entityId);
    entity.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
    entity.worldBoundsCenter = entity.transform.position;
    m_groundWeapons.erase(
        std::remove_if(m_groundWeapons.begin(), m_groundWeapons.end(),
                       [entityId](const GroundWeapon& candidate) {
                           return candidate.entity == entityId;
                       }),
        m_groundWeapons.end());
    // He gets the rounds the gun was carrying, not a fresh magazine out of
    // nowhere. A weapon he already owned keeps the reserve he had for it.
    const bool owned = m_arsenal.hasWeapon(id);
    if (owned) {
        m_arsenal.setMagazine(id, groundMagazine);
    } else {
        m_arsenal.refillWeapon(id);
        m_arsenal.setMagazine(id, groundMagazine);
    }
    m_arsenal.equipById(id);
    if (!previousId.empty() && previousId != id) {
        dropWeapon(previousId, m_nav.nearestWalkable(m_player.feetPosition()), previousMagazine);
    }
    m_audio.play(SoundId::Reload, 0.5f);
    SF_INFO("Picked up %s (%d in the magazine), %s put down", id.c_str(), groundMagazine,
            previousId.c_str());
    return true;
}

void GameApp::updateGroundWeaponHighlight(float stepSeconds) {
    m_pickupPulse += stepSeconds;
    const GroundWeapon* reachable = weaponInReach();
    // A slow warm pulse, about a beat and a half a second, so the eye catches it
    // while he is moving past. Everything out of reach stays exactly as it was.
    const float wave = 0.5f + 0.5f * std::sin(m_pickupPulse * 4.4f);
    const glm::vec3 glow(0.46f, 0.36f, 0.16f);
    for (const GroundWeapon& weapon : m_groundWeapons) {
        if (weapon.material == 0) continue;
        Material& material = m_scene.materialForEdit(weapon.material);
        const bool lit = reachable != nullptr && reachable->entity == weapon.entity;
        material.emissive = lit ? weapon.baseEmissive + glow * (0.45f + 0.55f * wave)
                                : weapon.baseEmissive;
    }
}

void GameApp::clearGroundWeapons() {
    for (const GroundWeapon& weapon : m_groundWeapons) {
        if (weapon.entity == kInvalidEntity) continue;
        Entity& entity = m_scene.entity(weapon.entity);
        entity.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
        entity.worldBoundsCenter = entity.transform.position;
    }
    m_groundWeapons.clear();
}

void GameApp::updateGrenades(float stepSeconds) {
    m_grenades.update(stepSeconds, m_world);

    // A flash that went off this step blinds whoever was looking at it. The
    // player and the bots go through the same rule, so a bot is never blinded by
    // a burst the player could not see.
    for (const FlashBurst& burst : m_grenades.bursts()) {
        m_flashVisuals.push_back({burst.position, 0.0f});
        m_audio.playAt(SoundId::FlashBang, burst.position, 0.95f);
        const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
        const float seconds = GrenadeSystem::flashSeconds(burst, m_player.eyePosition(), forward,
                                                          m_world);
        if (seconds > m_flashBlind) {
            m_flashBlind = seconds;
            m_flashPeak = std::max(m_flashPeak, seconds);
        }
        for (Bot& bot : m_bots) {
            if (!bot.alive()) continue;
            const float botSeconds = GrenadeSystem::flashSeconds(burst, bot.eyePosition(),
                                                                 bot.forward(), m_world);
            if (botSeconds > 0.0f) {
                bot.applyFlash(botSeconds);
                SF_INFO("Flash blinded bot team=%d burst_team=%d for %.2fs", bot.team(),
                        burst.team, botSeconds);
            }
        }
    }
    m_grenades.clearBursts();

    // A smoke canister landing starts venting: the sound plays where it pops.
    const std::size_t cloudsBefore = m_grenades.clouds().size();
    if (cloudsBefore > m_cloudsSeen) {
        m_audio.playAt(SoundId::SmokePop, m_grenades.clouds().back().center, 0.8f);
        SF_INFO("Smoke cloud up at %.1f %.1f %.1f", m_grenades.clouds().back().center.x,
                m_grenades.clouds().back().center.y, m_grenades.clouds().back().center.z);
    }
    m_cloudsSeen = cloudsBefore;

    if (m_flashBlind > 0.0f) m_flashBlind = std::max(0.0f, m_flashBlind - stepSeconds);
    if (m_flashBlind <= 0.0f) m_flashPeak = 0.0f;
    for (FlashVisual& visual : m_flashVisuals) visual.age += stepSeconds;
    m_flashVisuals.erase(std::remove_if(m_flashVisuals.begin(), m_flashVisuals.end(),
                                        [](const FlashVisual& visual) { return visual.age > 0.35f; }),
                         m_flashVisuals.end());
}


void GameApp::buildHeldWeapons() {
    m_heldWeapons.clear();
    static const char* kWeaponIds[] = {"rifle", "pistol", "smg", "shotgun",
                                       "sniper", "machinegun", "knife"};
    GpuResources& resources = m_renderer.resources();
    const bool useAnisotropy = m_renderer.preset().anisotropy;
    std::size_t totalTriangles = 0;
    for (const char* id : kWeaponIds) {
        HeldWeapon held;
        held.id = id;
        held.bodyMesh = resources.addMesh(buildWeaponMesh(held.id, &held.geometry));
        held.handsMesh = resources.addMesh(buildWeaponHandsMesh(held.id));
        held.reloadStyle = reloadStyleFor(held.id);
        if (held.reloadStyle != ReloadStyle::None) {
            held.bodyNoMagMesh = resources.addMesh(buildWeaponMesh(held.id, nullptr, false));
            held.leftHandMesh = resources.addMesh(buildWeaponHandsMesh(held.id, true, false));
            held.rightHandMesh = resources.addMesh(buildWeaponHandsMesh(held.id, false, true));
            held.magazineAnchor = weaponMagazineAnchor(held.id);
            held.supportHandAnchor = weaponSupportHandAnchor(held.id);
            if (weaponHasMagazine(held.id)) {
                held.magazineMesh = resources.addMesh(buildWeaponMagazineMesh(held.id));
            }
        }
        totalTriangles += static_cast<std::size_t>(held.geometry.triangleCount);
        m_heldWeapons.push_back(held);
    }

    // A real weapon mesh replaces the procedural rifle when the file is there.
    // A missing or broken file leaves the procedural rifle in place and says so
    // in the log; it never leaves the player holding nothing.
    const std::string importedPath = fsutil::assetPath("Models/rifle.glb");
    ImportedWeapon imported;
    std::string importError;
    if (fsutil::fileExists(importedPath)) {
        if (loadImportedWeapon(resources, m_scene, importedPath, 0.85f, useAnisotropy, &imported,
                               &importError)) {
            for (HeldWeapon& held : m_heldWeapons) {
                if (held.id == "rifle") {
                    held.bodyMesh = imported.mesh;
                    held.material = imported.material;
                    // The procedural hands were built around the box rifle, so
                    // the imported mesh gets its own set in its own space.
                    held.handsMesh = resources.addMesh(buildImportedRifleHands());
                    // The imported model is a lever rifle: no magazine to take
                    // out, so the reload is the lever throw and there is no
                    // separate magazine mesh to draw.
                    held.reloadStyle = reloadStyleFor(held.id, true);
                    held.magazineMesh = 0;
                    // Split hands in the imported model's own space, so the
                    // support hand can work the lever while the grip hand stays
                    // on the wrist of the stock.
                    held.leftHandMesh = resources.addMesh(buildImportedRifleHands(true, false));
                    held.rightHandMesh = resources.addMesh(buildImportedRifleHands(false, true));
                    held.supportHandAnchor = glm::vec3(-0.005f, 0.004f, -0.430f);
                    held.bodyNoMagMesh = held.bodyMesh;
                }
            }
            SF_INFO("Imported weapon '%s': %zu triangles, long axis %s, source length %.3f",
                    importedPath.c_str(), imported.triangles, imported.sourceAxis.c_str(),
                    imported.sourceLength);
            SF_INFO("Imported weapon bore %.2f %.2f %.2f, muzzle %.2f %.2f %.2f, stock %.2f %.2f %.2f",
                    imported.boreDirection.x, imported.boreDirection.y, imported.boreDirection.z,
                    imported.muzzlePoint.x, imported.muzzlePoint.y, imported.muzzlePoint.z,
                    imported.stockPoint.x, imported.stockPoint.y, imported.stockPoint.z);
        } else {
            SF_WARN("Imported weapon '%s' not used: %s", importedPath.c_str(), importError.c_str());
        }
    }

    struct GripAsset {
        const char* id;
        float length;
        glm::vec3 muzzle, support, base;
        glm::vec2 angles;
        bool useSupport;
    };
    const GripAsset staged[] = {
        {"pistol", 0.23f, {0, .063f, -.192f}, {-.018f, -.040f, -.028f}, {.17f, -.205f, -.49f}, {-4, 9}, true},
        {"shotgun", .67f, {0, .080f, -.551f}, {-.009f, .028f, -.255f}, {.21f, -.235f, -.42f}, {-3, 4}, true},
        {"sniper", 1.03f, {-.003f, .245f, -.752f}, {-.005f, .073f, -.34f}, {.25f, -.31f, -.46f}, {-3, 4}, true},
        {"smg", .69f, {0, .079f, -.459f}, {-.008f, .043f, -.235f}, {.22f, -.232f, -.43f}, {-3, 6}, true},
        {"machinegun", 1.12f, {0, .070f, -.838f}, {-.020f, .032f, -.305f}, {.25f, -.280f, -.45f}, {-3, 5}, true},
        {"knife", .40f, {0, 0, -.336f}, {}, {.22f, -.205f, -.47f}, {-12, 19}, false},
    };
    for (const auto& asset : staged) {
        for (auto& held : m_heldWeapons) {
            if (held.id != asset.id) continue;
            const auto path = fsutil::assetPath(std::string("Models/") + asset.id + ".glb");
            ImportedWeapon importedAsset;
            std::string why;
            if (!loadImportedWeapon(resources, m_scene, path, asset.length, useAnisotropy,
                                    &importedAsset, &why, &asset.muzzle)) {
                SF_WARN("Weapon %s: keeping fallback (%s)", asset.id, why.c_str());
                break;
            }
            held.bodyMesh = importedAsset.mesh;
            held.material = importedAsset.material;
            held.handsMesh = resources.addMesh(buildGripHands(asset.support, asset.useSupport));
            held.gripOrigin = true;
            held.muzzle = importedAsset.muzzlePoint;
            held.heldBase = asset.base;
            held.heldAngles = asset.angles;
            SF_INFO("Weapon %s: textured mesh, %zu triangles", asset.id, importedAsset.triangles);
        }
    }

    // Gloves and sleeves: dark fabric, so the hands read as cloth rather than
    // as more gunmetal.
    Material gloves;
    gloves.albedoTexture = resources.addTexture(
        textures::sandbag(256, 4801u, glm::vec3(0.26f, 0.29f, 0.25f)), useAnisotropy);
    gloves.roughness = 0.95f;
    gloves.specular = 0.04f;
    gloves.uvScale = 1.4f;
    gloves.bumpStrength = .38f;
    m_gloveMaterial = m_scene.addMaterial(gloves);

    SF_INFO("Held weapons built: %zu weapons, %zu fallback triangles total, glove material %u",
            m_heldWeapons.size(), totalTriangles, m_gloveMaterial);
}

const GameApp::HeldWeapon* GameApp::heldWeaponFor(const std::string& id) const {
    for (const HeldWeapon& held : m_heldWeapons) {
        if (held.id == id) return &held;
    }
    return nullptr;
}


} // namespace sf
