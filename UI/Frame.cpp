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

// Assembling a frame: the camera the player sees through, the smoke pass and the
// order everything is drawn in. The simulation lives in GameApp; this is what it
// looks like once a step is done.

void GameApp::applyCameraInterpolation(double alpha) {
    const float t = static_cast<float>(clampf(static_cast<float>(alpha), 0.0f, 1.0f));
    const glm::vec3 eye = m_previousEyePosition + (m_player.eyePosition() - m_previousEyePosition) * t;
    const float yaw = m_previousYawDegrees + (m_player.yaw() - m_previousYawDegrees) * t;
    const float pitch = m_previousPitchDegrees + (m_player.pitch() - m_previousPitchDegrees) * t;

    m_camera.setPosition(eye);
    m_camera.setAngles(yaw, pitch);
    m_camera.setAspect(m_window.aspect());
    m_camera.setFieldOfView(m_fieldOfView);
}

void GameApp::drawSmoke() {
    m_smoke.beginFrame();
    // Each cloud is a stack of puffs on a fixed spiral, so it reads as a volume
    // with a lit side and a soft edge instead of one flat card.
    // Particle quality scales how many puffs a cloud is built from. The puff count
    // is the whole cost of a smoke cloud, so this is the knob that matters on a
    // card with no fill rate to spare.
    const int kPuffsPerCloud = m_graphics.particleQuality == 0   ? 14
                              : m_graphics.particleQuality == 1 ? 40
                                                                : 64;
    // A cheap deterministic hash, so a cloud's shape is irregular but the same
    // every time it is drawn.
    const auto hash01 = [](int index, int salt) {
        unsigned int h = static_cast<unsigned int>(index) * 2654435761u ^
                         (static_cast<unsigned int>(salt) * 40503u);
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
    };
    for (const SmokeCloud& cloud : m_grenades.clouds()) {
        const float radius = cloud.currentRadius();
        if (radius <= 0.05f) continue;
        const float fullness = cloud.fullness();
        for (int index = 0; index < kPuffsPerCloud; ++index) {
            const float t = (static_cast<float>(index) + 0.5f) / static_cast<float>(kPuffsPerCloud);
            const float height = 1.0f - 2.0f * t;
            const float ring = std::sqrt(std::max(0.0f, 1.0f - height * height));
            const float angle = static_cast<float>(index) * 2.39996f;
            const glm::vec3 direction(std::cos(angle) * ring, height, std::sin(angle) * ring);
            // Filled through the volume, not laid on its surface: a line of sight
            // then crosses a dozen puffs instead of two, which is what makes the
            // middle of the cloud actually hide what is behind it.
            const float spread = std::cbrt(t) * 0.85f;
            const glm::vec3 jitter((hash01(index, 1) - 0.5f) * 0.30f,
                                   (hash01(index, 2) - 0.5f) * 0.26f,
                                   (hash01(index, 3) - 0.5f) * 0.30f);
            const glm::vec3 center = cloud.center + (direction * spread + jitter) * radius;
            const float size = radius * (0.60f + 0.22f * hash01(index, 4));
            // Puffs low in the cloud are a shade darker, which is what gives the
            // volume a top and a bottom instead of reading as one flat sheet.
            const float shade = 0.58f + 0.26f * (0.5f + 0.5f * height);
            const float alpha = 0.50f * fullness;
            m_smoke.addPuff(center, size, glm::vec4(shade, shade + 0.01f, shade + 0.04f, alpha));
        }
        // Billows over the top, so the cloud's outline is lumpy rather than the
        // flat lid a sphere of puffs gives on its own.
        const int billows =
            m_graphics.particleQuality == 0 ? 4 : m_graphics.particleQuality == 1 ? 10 : 16;
        for (int billow = 0; billow < billows; ++billow) {
            const float angle = static_cast<float>(billow) * 2.39996f;
            const float height = 0.35f + 0.75f * hash01(billow, 7);
            const float ring = std::sqrt(std::max(0.0f, 1.0f - height * height));
            const glm::vec3 offset(std::cos(angle) * ring * 0.85f, height,
                                   std::sin(angle) * ring * 0.85f);
            const float size = radius * (0.70f + 0.30f * hash01(billow, 8));
            const float shade = 0.72f + 0.14f * hash01(billow, 9);
            m_smoke.addPuff(cloud.center + offset * radius, size,
                            glm::vec4(shade, shade + 0.01f, shade + 0.04f, 0.42f * fullness));
        }
        // A dense core so the middle of the cloud is properly blind.
        for (int core = 0; core < 6; ++core) {
            const float angle = static_cast<float>(core) * 1.7f;
            const glm::vec3 offset(std::cos(angle) * radius * 0.22f,
                                   0.10f * radius * static_cast<float>(core - 2),
                                   std::sin(angle) * radius * 0.22f);
            m_smoke.addPuff(cloud.center + offset, radius * 1.25f,
                            glm::vec4(0.70f, 0.71f, 0.75f, 0.44f * fullness));
        }
        // A wider, flatter skirt where the canister vented, so the cloud meets
        // the ground instead of floating.
        m_smoke.addPuff(cloud.center + glm::vec3(0.0f, 0.15f, 0.0f), radius * 1.45f,
                        glm::vec4(0.60f, 0.61f, 0.65f, 0.16f * fullness));
    }

    for (const FlashVisual& visual : m_flashVisuals) {
        const float t = std::clamp(visual.age / 0.35f, 0.0f, 1.0f);
        const float alpha = (1.0f - t) * 0.95f;
        const float size = 1.2f + 3.4f * t;
        m_smoke.addPuff(visual.position, size, glm::vec4(1.0f, 0.97f, 0.88f, alpha));
        m_smoke.addPuff(visual.position, size * 1.6f, glm::vec4(1.0f, 0.92f, 0.75f, alpha * 0.45f));
    }
    m_smoke.render(m_camera);
}

void GameApp::drawFrame() {
    const auto profRenderStart = std::chrono::steady_clock::now();
    struct RenderGuard {
        double* target;
        std::chrono::steady_clock::time_point start;
        ~RenderGuard() {
            *target += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        }
    } profRender{&m_profRenderMs, profRenderStart};
    // A client does not run the simulation, so the other players' bodies are
    // posed here, from the snapshot history, once per drawn frame.
    if (m_isClient) syncRemotePlayerEntities();
    m_renderer.setViewport(m_window.width(), m_window.height());
    m_stats.beginFrame(nowSeconds());
    m_viewModelDraws = 0;
    m_renderer.renderFrame(m_scene, m_camera, m_stats);
    if (!kCombatEnabled) {
        buildOverlay();
        m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
        m_stats.endFrame();
        return;
    }
    if (m_walkRouteName == "tour") {
        buildOverlay();
        m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
        m_stats.endFrame();
        return;
    }
    // Tracers are a debugging aid, not part of the clean HUD: they follow the
    // same setting as the rest of the overlay.
    if (m_showDebugOverlay) m_lines.render(m_camera);

    // Smoke and flash bursts sit in the world with the depth buffer still live,
    // so a cloud reads as a volume in the level and still hides behind walls.
    drawSmoke();
    m_smokeDrawsThisFrame = m_smoke.puffCount() > 0 ? 1 : 0;

    // Held weapon, built from parts in view space after the depth buffer is
    // cleared so it never clips into the world. The proportions come from the
    // weapon class, so a sniper does not look like a pistol with a long barrel.
    {
        const std::string& weaponId = m_arsenal.current().id;
        const HeldWeapon* held = heldWeaponFor(weaponId);

        const float kick = m_weaponKick * 0.035f;
        // The reload pose is read from the arsenal's own progress, so the hands
        // and the magazine can never be out of step with the ammo state, and a
        // weapon switched mid-reload simply stops being drawn in a reload pose.
        const bool reloadingNow = m_arsenal.reloading() && held != nullptr;
        const ReloadPose reload =
            reloadingNow ? reloadPose(held->reloadStyle, m_arsenal.reloadProgress()) : idlePose();
        const glm::vec3 velocity = m_player.velocity();
        const float bob = std::sin(m_footstepTimer * 18.0f) * 0.004f *
                          std::min(1.0f, std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) / 6.0f);
        const float importedWeapon = held != nullptr && held->material != 0 ? 1.0f : 0.0f;
        const glm::vec3 proceduralBase(0.135f + bob + reload.weaponOffset.x,
                                       -0.165f + kick * 0.4f + bob * 0.6f + reload.weaponOffset.y,
                                       -0.68f + kick + reload.weaponOffset.z);
        const glm::vec3 importedBase(0.240f + bob + reload.weaponOffset.x,
                                     -0.200f + kick * 0.4f + bob * 0.6f + reload.weaponOffset.y,
                                     -0.26f + kick + reload.weaponOffset.z);
        const bool gripOrigin = held && held->gripOrigin;
        glm::vec3 base = glm::mix(proceduralBase, importedBase, importedWeapon);
        if (gripOrigin) base += held->heldBase - glm::vec3(.240f, -.200f, -.26f);
        const float tilt = reload.weaponRotation.z;

        glm::mat4 model(1.0f);
        if (held != nullptr && held->bodyMesh != 0) {
            model = glm::translate(model, base);
            model = glm::rotate(model, glm::radians(tilt), glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::rotate(model, glm::radians(gripOrigin ? held->heldAngles.x : -5.0f + importedWeapon * 3.0f),
                                glm::vec3(1.0f, 0.0f, 0.0f));
            model = glm::rotate(model, glm::radians(gripOrigin ? held->heldAngles.y : 11.0f - importedWeapon * 9.0f),
                                glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::rotate(model, glm::radians(reload.weaponRotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
            model = glm::rotate(model, glm::radians(reload.weaponRotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
            if (gripOrigin && weaponId == "knife")
                model = glm::rotate(model, glm::radians(27.0f), glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::scale(model, glm::vec3(0.82f));

            // While a reload runs, the weapon is drawn with its magazine as a
            // separate piece and its hands split apart, so the support hand and
            // the magazine can move. The rest of the time the combined meshes
            // are drawn and the view-model costs the same two draws as before.
            const bool animatedReload =
                reloadingNow && held->reloadStyle != ReloadStyle::None && held->bodyNoMagMesh != 0;
            if (animatedReload) {
                const uint32_t bodyMaterial =
                    held->material != 0 ? held->material : m_arenaHandles.weaponMaterial;
                // An imported weapon is one glTF mesh with no magazine to take
                // out, so its whole body is drawn; a procedural one is drawn
                // without its magazine so the magazine can move on its own.
                const uint32_t reloadBody =
                    held->material != 0 ? held->bodyMesh : held->bodyNoMagMesh;
                ++m_viewModelDraws;
                m_renderer.renderViewModel(m_scene, m_camera, reloadBody, bodyMaterial, model, true);
                if (held->rightHandMesh != 0) {
                    ++m_viewModelDraws;
                    m_renderer.renderViewModel(m_scene, m_camera, held->rightHandMesh,
                                               m_gloveMaterial, model, false);
                }
                if (held->leftHandMesh != 0) {
                    glm::mat4 hand = model;
                    hand = glm::translate(hand, held->supportHandAnchor + reload.handOffset);
                    hand = glm::rotate(hand, glm::radians(reload.handRotation.z),
                                       glm::vec3(0.0f, 0.0f, 1.0f));
                    hand = glm::rotate(hand, glm::radians(reload.handRotation.x),
                                       glm::vec3(1.0f, 0.0f, 0.0f));
                    hand = glm::translate(hand, -held->supportHandAnchor);
                    ++m_viewModelDraws;
                    m_renderer.renderViewModel(m_scene, m_camera, held->leftHandMesh,
                                               m_gloveMaterial, hand, false);
                }
                if (held->magazineMesh != 0 && reload.magazineVisible) {
                    glm::mat4 magazine = model;
                    magazine = glm::translate(magazine, held->magazineAnchor + reload.magazineOffset);
                    magazine = glm::rotate(magazine, glm::radians(reload.magazineRotation.x),
                                           glm::vec3(1.0f, 0.0f, 0.0f));
                    magazine = glm::translate(magazine, -held->magazineAnchor);
                    ++m_viewModelDraws;
                    m_renderer.renderViewModel(m_scene, m_camera, held->magazineMesh,
                                               m_gloveMaterial, magazine, false);
                }
            } else {
                const uint32_t bodyMaterial =
                    held->material != 0 ? held->material : m_arenaHandles.weaponMaterial;
                ++m_viewModelDraws;
                m_renderer.renderViewModel(m_scene, m_camera, held->bodyMesh, bodyMaterial, model,
                                           true);
                if (held->handsMesh != 0) {
                    ++m_viewModelDraws;
                    m_renderer.renderViewModel(m_scene, m_camera, held->handsMesh, m_gloveMaterial,
                                               model, false);
                }
            }
        }

        // Diagnostic markers: SF_VIEWMODEL_MARKERS=1 draws a small box at the
        // magazine well, the support hand and the muzzle in the view-model's own
        // space, so a pose can be tuned against where things actually land on
        // screen instead of by eye. Off unless the variable is set.
        if (held != nullptr && held->bodyMesh != 0 && std::getenv("SF_VIEWMODEL_MARKERS") != nullptr) {
            glm::vec3 basePosition = glm::mix(proceduralBase, importedBase, importedWeapon);
            if (gripOrigin) basePosition += held->heldBase - glm::vec3(.240f, -.200f, -.26f);
            glm::mat4 base(1.0f);
            base = glm::translate(base, basePosition);
            base = glm::rotate(base, glm::radians(tilt), glm::vec3(0.0f, 0.0f, 1.0f));
            base = glm::rotate(base, glm::radians(gripOrigin ? held->heldAngles.x : -5.0f + importedWeapon * 3.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            base = glm::rotate(base, glm::radians(gripOrigin ? held->heldAngles.y : 11.0f - importedWeapon * 9.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            base = glm::rotate(base, glm::radians(reload.weaponRotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
            base = glm::rotate(base, glm::radians(reload.weaponRotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
            base = glm::scale(base, glm::vec3(0.82f));
            const glm::vec3 well = glm::vec3(base * glm::vec4(held->magazineAnchor + reload.magazineOffset, 1.0f));
            const glm::vec3 hand = glm::vec3(base * glm::vec4(held->supportHandAnchor + reload.handOffset, 1.0f));
            const glm::vec3 muzzle = glm::vec3(base * glm::vec4(glm::vec3(0.0f, 0.0f, held->geometry.muzzleZ), 1.0f));
            const glm::vec3 marks[3] = {well, hand, muzzle};
            for (int marker = 0; marker < 3; ++marker) {
                glm::mat4 box(1.0f);
                box = glm::translate(box, marks[marker]);
                box = glm::scale(box, glm::vec3(0.012f));
                m_renderer.renderViewModel(m_scene, m_camera, m_arenaHandles.boxMesh,
                                           m_arenaHandles.targetMaterial, box, false);
            }
            SF_INFO("VIEWMODEL anchors: well %.3f %.3f %.3f  hand %.3f %.3f %.3f  muzzle %.3f %.3f %.3f",
                    well.x, well.y, well.z, hand.x, hand.y, hand.z, muzzle.x, muzzle.y, muzzle.z);
        }

        if (m_muzzleFlash > 0.0f && weaponId != "knife" && m_graphics.effectsQuality > 0) {
            const float muzzleZ = held != nullptr ? held->geometry.muzzleZ * 0.82f : -0.55f;
            glm::mat4 flash(1.0f);
            const glm::vec3 muzzle = gripOrigin ? glm::vec3(model * glm::vec4(held->muzzle + glm::vec3(0, 0, -.018f), 1))
                                                : base + glm::vec3(0.0f, 0.0f, muzzleZ - 0.02f);
            flash = glm::translate(flash, muzzle);
            flash = glm::rotate(flash, glm::radians(tilt), glm::vec3(0.0f, 0.0f, 1.0f));
            flash = glm::scale(flash, glm::vec3(0.07f, 0.07f, 0.10f));
            ++m_viewModelDraws;
            m_renderer.renderViewModel(m_scene, m_camera, m_arenaHandles.boxMesh,
                                       m_arenaHandles.targetMaterial, flash, false);
        }
    }

    buildOverlay();
    m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
    m_stats.endFrame();
}



} // namespace sf
