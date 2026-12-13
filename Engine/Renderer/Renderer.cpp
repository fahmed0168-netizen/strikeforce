#include "Renderer/Renderer.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <cstring>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/Log.h"
#include "Platform/Window.h"

namespace sf {
namespace {

const QualityPreset kPresets[] = {
    // shadows, shadow map, fog, point lights, anisotropy, render scale, particles,
    // effects. LOW is the safe configuration for the GT 210 target: no shadow pass,
    // two lights, no anisotropy, fewest smoke puffs, no full-screen effect wash.
    {"LOW", false, 512, true, 2, false, 1.0f, 0, 0},
    {"MEDIUM", true, 1024, true, 4, true, 1.0f, 1, 1},
    {"HIGH", true, 2048, true, 8, true, 1.0f, 2, 2},
};

bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

const QualityPreset* qualityPresetByName(const std::string& name) {
    for (const QualityPreset& preset : kPresets) {
        if (equalsIgnoreCase(preset.name, name)) return &preset;
    }
    return nullptr;
}

std::string qualityPresetNames() {
    std::string names;
    for (const QualityPreset& preset : kPresets) {
        if (!names.empty()) names += ", ";
        names += preset.name;
    }
    return names;
}

bool Renderer::init(Window& window, std::string* error) {
    if (!ShaderLibrary::load("lit", m_litProgram, error)) return false;
    if (!ShaderLibrary::load("shadow", m_shadowProgram, error)) return false;
    if (!ShaderLibrary::load("sky", m_skyProgram, error)) return false;

    // Full screen triangle for the sky pass.
    const float skyVertices[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
    glGenVertexArrays(1, &m_skyVao);
    glGenBuffers(1, &m_skyVbo);
    glBindVertexArray(m_skyVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_skyVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(skyVertices), skyVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glBindVertexArray(0);

    // LOW until the application says otherwise: it is the safe default for the
    // compatibility target.
    const QualityPreset* fallback = qualityPresetByName("LOW");
    m_preset = fallback ? *fallback : kPresets[0];
    if (!createShadowResources(m_preset.shadowMapSize, error)) return false;

    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_MULTISAMPLE);

    SF_INFO("Renderer ready: preset %s, shadow map %d, max point lights %d", m_preset.name.c_str(),
            m_preset.shadowMapSize, m_preset.maxPointLights);
    (void)window;
    return true;
}

void Renderer::shutdown() {
    destroyShadowResources();
    m_resources.clear();
    m_litProgram.destroy();
    m_shadowProgram.destroy();
    m_skyProgram.destroy();
    if (m_skyVbo) glDeleteBuffers(1, &m_skyVbo);
    if (m_skyVao) glDeleteVertexArrays(1, &m_skyVao);
    m_skyVao = m_skyVbo = 0;
}

bool Renderer::createShadowResources(int size, std::string* error) {
    destroyShadowResources();
    m_shadowSize = std::max(256, size);
    glGenTextures(1, &m_shadowTexture);
    glBindTexture(GL_TEXTURE_2D, m_shadowTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, m_shadowSize, m_shadowSize, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &m_shadowFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadowTexture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        if (error) *error = "Shadow framebuffer is incomplete";
        SF_ERROR("Shadow framebuffer is incomplete (status 0x%X)", status);
        return false;
    }
    return true;
}

void Renderer::destroyShadowResources() {
    if (m_shadowFramebuffer) glDeleteFramebuffers(1, &m_shadowFramebuffer);
    if (m_shadowTexture) glDeleteTextures(1, &m_shadowTexture);
    m_shadowFramebuffer = m_shadowTexture = 0;
    m_shadowSize = 0;
}

bool Renderer::applyPreset(const QualityPreset& preset, std::string* error) {
    const bool needsShadowRebuild = preset.shadowMapSize != m_shadowSize;
    m_preset = preset;
    if (needsShadowRebuild) {
        if (!createShadowResources(preset.shadowMapSize, error)) return false;
    }
    SF_INFO("Quality preset: %s (shadows %s, fog %s, point lights %d)", preset.name.c_str(),
            preset.shadows ? "on" : "off", preset.fog ? "on" : "off", preset.maxPointLights);
    return true;
}

void Renderer::updateLightMatrices(const Scene& scene, const Camera& camera) {
    glm::vec3 center(0.0f);
    float radius = 40.0f;
    scene.computeBounds(&center, &radius);
    radius = std::max(radius, 12.0f);

    const glm::vec3 direction = glm::normalize(scene.sun().direction);
    const glm::vec3 lightPosition = center - direction * (radius * 1.8f);
    const glm::mat4 lightView =
        glm::lookAt(lightPosition, center, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 lightProjection =
        glm::ortho(-radius, radius, -radius, radius, 0.5f, radius * 2.6f);
    m_lightViewProj = lightProjection * lightView;
    (void)camera;
}

void Renderer::renderShadowPass(const Scene& scene, FrameStats& stats) {
    if (!m_preset.shadows) {
        stats.setShadowDrawCalls(0);
        stats.setShadowCulled(0);
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFramebuffer);
    glViewport(0, 0, m_shadowSize, m_shadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glCullFace(GL_FRONT);

    m_shadowProgram.use();
    m_shadowProgram.setMat4("u_lightViewProj", m_lightViewProj);

    int drawCalls = 0;
    int culled = 0;
    // The shadow pass looks down one narrow cone from the sun, so most of the map
    // is outside it. Culling against that frustum costs one sphere test per caster
    // and saves the draw, the vertex work and the depth fill behind it. Note that
    // the LOW preset has shadows off entirely, so on the target hardware this pass
    // does not run and this saves nothing there; it matters at MEDIUM and HIGH.
    Frustum lightFrustum;
    lightFrustum.fromViewProjection(m_lightViewProj);
    const std::vector<glm::mat4>* boundPalette = nullptr;
    m_shadowProgram.setInt("u_skinned", 0);
    for (const Entity& entity : scene.entities()) {
        if (!entity.hasMesh || !entity.renderer.visible || !entity.renderer.castsShadow) continue;
        if (!lightFrustum.intersectsSphere(entity.worldBoundsCenter, entity.worldBoundsRadius)) {
            ++culled;
            continue;
        }
        if (entity.jointPalette != boundPalette) {
            boundPalette = entity.jointPalette;
            m_shadowProgram.setInt("u_skinned", boundPalette ? 1 : 0);
            if (boundPalette) m_shadowProgram.setMat4Array("u_joints[0]", boundPalette->data(), int(boundPalette->size()));
        }
        m_shadowProgram.setMat4("u_model", entity.transform.matrix());
        m_resources.mesh(entity.renderer.mesh).draw();
        ++drawCalls;
    }
    glCullFace(GL_BACK);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    stats.setShadowDrawCalls(drawCalls);
    stats.setShadowCulled(culled);
}

void Renderer::renderSkyPass(const Camera& camera) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    m_skyProgram.use();
    const glm::mat4 viewProj = camera.projectionMatrix() * camera.viewMatrix();
    m_skyProgram.setMat4("u_inverseViewProj", glm::inverse(viewProj));
    m_skyProgram.setVec3("u_cameraPosition", camera.position());
    m_skyProgram.setVec3("u_sunDirection", glm::normalize(m_sunDirectionForSky));
    m_skyProgram.setVec3("u_horizonColor", m_fogColor);
    m_skyProgram.setVec3("u_zenithColor", glm::vec3(0.30f, 0.45f, 0.68f));
    m_skyProgram.setVec3("u_groundColor", glm::vec3(0.26f, 0.25f, 0.24f));
    m_skyProgram.setFloat("u_gamma", m_gamma);

    glBindVertexArray(m_skyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::renderGeometryPass(const Scene& scene, const Camera& camera, FrameStats& stats) {
    m_litProgram.use();
    const glm::mat4 viewProj = camera.projectionMatrix() * camera.viewMatrix();
    m_litProgram.setMat4("u_viewProj", viewProj);
    m_litProgram.setMat4("u_lightViewProj", m_lightViewProj);
    m_litProgram.setVec3("u_cameraPosition", camera.position());

    const glm::vec3 sunDirection = glm::normalize(scene.sun().direction);
    m_litProgram.setVec3("u_sunDirection", sunDirection);
    m_litProgram.setVec3("u_sunColor", scene.sun().color);
    m_litProgram.setFloat("u_sunIntensity", scene.sun().intensity);
    m_litProgram.setVec3("u_ambientColor", m_ambientColor);
    m_litProgram.setFloat("u_ambientIntensity", m_ambientIntensity);
    m_litProgram.setFloat("u_gamma", m_gamma);
    m_litProgram.setFloat("u_fogDensity", m_fogDensity);
    m_litProgram.setVec3("u_fogColor", m_fogColor);
    m_litProgram.setInt("u_fogEnabled", m_preset.fog ? 1 : 0);
    m_litProgram.setInt("u_shadowsEnabled", m_preset.shadows ? 1 : 0);
    m_litProgram.setFloat("u_shadowTexelSize",
                          m_shadowSize > 0 ? 1.0f / static_cast<float>(m_shadowSize) : 0.0f);

    // Point lights: nearest to the camera first so a reduced budget keeps the
    // lights the player can actually see.
    std::vector<const PointLight*> lights;
    for (const PointLight& light : scene.pointLights()) {
        lights.push_back(&light);
    }
    std::sort(lights.begin(), lights.end(), [&camera](const PointLight* a, const PointLight* b) {
        const float da = glm::dot(a->position - camera.position(), a->position - camera.position());
        const float db = glm::dot(b->position - camera.position(), b->position - camera.position());
        return da < db;
    });
    const int lightCount =
        std::min<int>(static_cast<int>(lights.size()), m_preset.maxPointLights);
    m_litProgram.setInt("u_pointLightCount", lightCount);
    for (int i = 0; i < lightCount; ++i) {
        char name[64];
        std::snprintf(name, sizeof(name), "u_pointLightPosition[%d]", i);
        m_litProgram.setVec3(name, lights[static_cast<size_t>(i)]->position);
        std::snprintf(name, sizeof(name), "u_pointLightColor[%d]", i);
        m_litProgram.setVec3(name, lights[static_cast<size_t>(i)]->color *
                                       lights[static_cast<size_t>(i)]->intensity);
        std::snprintf(name, sizeof(name), "u_pointLightRadius[%d]", i);
        m_litProgram.setFloat(name, lights[static_cast<size_t>(i)]->radius);
    }

    // Every sampler needs its own unit. The shadow map used to share unit 1
    // with the normal map, so each entity's normal map was bound over the
    // shadow map and the shader compared depth against normal-map bytes: a
    // flat lit floor came out blotchy and no bias value could fix it.
    m_litProgram.setInt("u_albedo", 0);
    m_litProgram.setInt("u_albedoArray", 4);
    m_litProgram.setInt("u_normalMap", 1);
    m_litProgram.setInt("u_roughnessMap", 2);
    m_litProgram.setInt("u_shadowMap", 3);

    if (m_shadowTexture) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, m_shadowTexture);
        glActiveTexture(GL_TEXTURE0);
    }

    const Frustum frustum = camera.frustum();
    int drawCalls = 0;
    int triangles = 0;
    int culled = 0;
    int characterDraws = 0;
    int worldDraws = 0;

    // Material grouping: opaque geometry is order independent, so the visible
    // entities are drawn grouped by material and mesh. Everything that depends
    // only on the material is then set once per group instead of once per entity,
    // and the textures stay bound across the group.
    struct DrawItem {
        const Entity* entity;
        uint32_t material;
        uint32_t mesh;
    };
    std::vector<DrawItem> items;
    items.reserve(scene.entities().size());
    for (const Entity& entity : scene.entities()) {
        if (!entity.hasMesh || !entity.renderer.visible) continue;
        if (!frustum.intersectsSphere(entity.worldBoundsCenter, entity.worldBoundsRadius)) {
            ++culled;
            continue;
        }
        items.push_back({&entity, entity.renderer.material, entity.renderer.mesh});
    }
    std::sort(items.begin(), items.end(), [](const DrawItem& a, const DrawItem& b) {
        if (a.material != b.material) return a.material < b.material;
        if (a.mesh != b.mesh) return a.mesh < b.mesh;
        return a.entity->jointPalette < b.entity->jointPalette;
    });

    const std::vector<glm::mat4>* boundPalette = nullptr;
    m_litProgram.setInt("u_skinned", 0);
    uint32_t lastMaterial = 0xFFFFFFFFu;
    uint32_t lastAlbedo = 0xFFFFFFFFu;
    uint32_t lastAlbedoArray = 0xFFFFFFFFu;
    uint32_t lastNormal = 0xFFFFFFFFu;
    uint32_t lastRoughness = 0xFFFFFFFFu;
    for (const DrawItem& item : items) {
        const Entity& entity = *item.entity;
        if (entity.jointPalette != boundPalette) {
            boundPalette = entity.jointPalette;
            m_litProgram.setInt("u_skinned", boundPalette ? 1 : 0);
            if (boundPalette) m_litProgram.setMat4Array("u_joints[0]", boundPalette->data(), int(boundPalette->size()));
        }
        const Material& material = scene.material(entity.renderer.material);
        if (item.material != lastMaterial) {
            lastMaterial = item.material;
            m_litProgram.setVec3("u_tint", material.tint);
            m_litProgram.setVec3("u_emissive", material.emissive);
            m_litProgram.setFloat("u_roughness", material.roughness);
            m_litProgram.setFloat("u_specular", material.specular);
            m_litProgram.setFloat("u_uvScale", material.uvScale);
            m_litProgram.setFloat("u_bumpStrength", material.bumpStrength);
            m_litProgram.setInt("u_viewModelLight", 0);
            m_litProgram.setInt("u_useAlbedoArray", material.albedoArray != 0 ? 1 : 0);
            m_litProgram.setInt("u_hasNormalMap", material.normalTexture != 0 ? 1 : 0);
            m_litProgram.setInt("u_hasRoughnessMap", material.roughnessTexture != 0 ? 1 : 0);
            m_litProgram.setFloat("u_normalStrength", material.normalStrength);
        }
        // A texture already on its unit is not bound again: on a driver with no
        // real GPU a redundant bind is still a state change to look at.
        if (material.normalTexture != lastNormal) {
            lastNormal = material.normalTexture;
            m_resources.texture(material.normalTexture).bind(1);
        }
        if (material.roughnessTexture != lastRoughness) {
            lastRoughness = material.roughnessTexture;
            m_resources.texture(material.roughnessTexture).bind(2);
        }
        if (material.albedoArray != 0) {
            if (material.albedoArray != lastAlbedoArray) {
                lastAlbedoArray = material.albedoArray;
                m_resources.textureArray(material.albedoArray).bind(4);
            }
        } else if (material.albedoTexture != lastAlbedo) {
            lastAlbedo = material.albedoTexture;
            m_resources.texture(material.albedoTexture).bind(0);
        }
        m_litProgram.setMat4("u_model", entity.transform.matrix());
        m_litProgram.setMat3(
            "u_normalMatrix",
            glm::inverseTranspose(glm::mat3(entity.transform.matrix())));
        const Mesh& mesh = m_resources.mesh(entity.renderer.mesh);
        mesh.draw();
        ++drawCalls;
        // A skinned entity is a character: nine bots are the stated target, so
        // their share of the draws has to be visible.
        if (entity.jointPalette != nullptr) {
            ++characterDraws;
        } else {
            ++worldDraws;
        }
        triangles += static_cast<int>(mesh.indexCount() / 3);
    }

    stats.setDrawCalls(drawCalls);
    stats.setTriangles(triangles);
    stats.setEntitiesDrawn(drawCalls);
    stats.setEntitiesCulled(culled);
    stats.setDrawBreakdown(worldDraws, characterDraws, 0, 0);
}

void Renderer::renderViewModel(const Scene& scene, const Camera& camera, uint32_t mesh,
                               uint32_t material, const glm::mat4& viewSpaceTransform,
                               bool clearDepth) {
    const Mesh& weaponMesh = m_resources.mesh(mesh);
    if (!weaponMesh.valid()) return;

    if (clearDepth) glClear(GL_DEPTH_BUFFER_BIT);
    m_litProgram.use();
    const glm::mat4 view = camera.viewMatrix();
    m_litProgram.setMat4("u_viewProj", camera.projectionMatrix() * view);
    m_litProgram.setMat4("u_lightViewProj", m_lightViewProj);
    m_litProgram.setVec3("u_cameraPosition", camera.position());
    m_litProgram.setVec3("u_sunDirection", glm::normalize(scene.sun().direction));
    m_litProgram.setVec3("u_sunColor", scene.sun().color);
    m_litProgram.setFloat("u_sunIntensity", scene.sun().intensity);
    m_litProgram.setVec3("u_ambientColor", m_ambientColor);
    m_litProgram.setFloat("u_ambientIntensity", m_ambientIntensity * 0.75f);
    m_litProgram.setFloat("u_gamma", m_gamma);
    m_litProgram.setInt("u_fogEnabled", 0);
    m_litProgram.setInt("u_shadowsEnabled", 0);
    m_litProgram.setInt("u_pointLightCount", 0);

    const Material& weaponMaterial = scene.material(material);
    const glm::mat4 model = glm::inverse(view) * viewSpaceTransform;
    m_litProgram.setMat4("u_model", model);
    m_litProgram.setMat3("u_normalMatrix", glm::inverseTranspose(glm::mat3(model)));
    m_litProgram.setVec3("u_tint", weaponMaterial.tint);
    m_litProgram.setVec3("u_emissive", weaponMaterial.emissive);
    m_litProgram.setFloat("u_roughness", weaponMaterial.roughness);
    m_litProgram.setFloat("u_specular", weaponMaterial.specular);
    m_litProgram.setFloat("u_uvScale", weaponMaterial.uvScale);
    m_litProgram.setFloat("u_bumpStrength", weaponMaterial.bumpStrength);
    m_litProgram.setInt("u_viewModelLight", 1);
    m_litProgram.setInt("u_skinned", 0);
    m_litProgram.setInt("u_useAlbedoArray", 0);
    m_litProgram.setInt("u_hasNormalMap", weaponMaterial.normalTexture != 0 ? 1 : 0);
    m_litProgram.setInt("u_hasRoughnessMap", weaponMaterial.roughnessTexture != 0 ? 1 : 0);
    m_litProgram.setFloat("u_normalStrength", weaponMaterial.normalStrength);
    m_resources.texture(weaponMaterial.normalTexture).bind(1);
    m_resources.texture(weaponMaterial.roughnessTexture).bind(2);
    // The key light is fixed in camera space, so it travels with the view.
    m_litProgram.setVec3("u_viewKeyDirection",
                         glm::normalize(glm::mat3(glm::inverse(view)) *
                                        glm::vec3(-0.42f, 0.68f, 0.58f)));
    m_resources.texture(weaponMaterial.albedoTexture).bind(0);
    weaponMesh.draw();
}

void Renderer::destroySceneTarget() {
    if (m_sceneDepth) glDeleteRenderbuffers(1, &m_sceneDepth);
    if (m_sceneColor) glDeleteTextures(1, &m_sceneColor);
    if (m_sceneFramebuffer) glDeleteFramebuffers(1, &m_sceneFramebuffer);
    m_sceneDepth = 0;
    m_sceneColor = 0;
    m_sceneFramebuffer = 0;
    m_sceneWidth = 0;
    m_sceneHeight = 0;
}

bool Renderer::ensureSceneTarget(std::string* error) {
    const int width = std::max(1, static_cast<int>(static_cast<float>(m_viewportWidth) *
                                                   m_renderScale + 0.5f));
    const int height = std::max(1, static_cast<int>(static_cast<float>(m_viewportHeight) *
                                                    m_renderScale + 0.5f));
    if (m_sceneFramebuffer != 0 && width == m_sceneWidth && height == m_sceneHeight) {
        return true;
    }
    destroySceneTarget();
    m_sceneWidth = width;
    m_sceneHeight = height;
    glGenTextures(1, &m_sceneColor);
    glBindTexture(GL_TEXTURE_2D, m_sceneColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenRenderbuffers(1, &m_sceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_sceneDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glGenFramebuffers(1, &m_sceneFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_sceneFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_sceneColor, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_sceneDepth);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        if (error) *error = "render-scale target is incomplete";
        destroySceneTarget();
        return false;
    }
    SF_INFO("Render scale target: %dx%d for a %dx%d window", width, height, m_viewportWidth,
            m_viewportHeight);
    return true;
}

bool Renderer::setRenderScale(float scale, std::string* error) {
    const float clamped = std::clamp(scale, 0.5f, 1.0f);
    if (std::fabs(clamped - m_renderScale) < 0.001f && !m_sceneTargetDirty) return true;
    m_renderScale = clamped;
    m_sceneTargetDirty = true;
    if (m_renderScale >= 0.999f) {
        destroySceneTarget();
        return true;
    }
    m_sceneTargetDirty = false;
    return ensureSceneTarget(error);
}

void Renderer::renderFrame(const Scene& scene, const Camera& camera, FrameStats& stats) {
    m_sunDirectionForSky = scene.sun().direction;
    updateLightMatrices(scene, camera);
    renderShadowPass(scene, stats);

    // The scene goes to the offscreen target when the render scale is below 1,
    // then gets blitted up to the window. The HUD is drawn by the caller after
    // this, straight to the window, so it never loses resolution.
    const bool scaled = m_renderScale < 0.999f;
    if (scaled) {
        if (m_sceneTargetDirty) {
            m_sceneTargetDirty = false;
            std::string error;
            if (!ensureSceneTarget(&error)) {
                SF_WARN("Render scale disabled: %s", error.c_str());
                m_renderScale = 1.0f;
            }
        }
    }
    const bool offscreen = m_renderScale < 0.999f && m_sceneFramebuffer != 0;
    glBindFramebuffer(GL_FRAMEBUFFER, offscreen ? m_sceneFramebuffer : 0);
    glViewport(0, 0, offscreen ? m_sceneWidth : m_viewportWidth,
               offscreen ? m_sceneHeight : m_viewportHeight);
    glClearColor(m_fogColor.r, m_fogColor.g, m_fogColor.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    renderSkyPass(camera);
    renderGeometryPass(scene, camera, stats);

    if (offscreen) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sceneFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glViewport(0, 0, m_viewportWidth, m_viewportHeight);
        glBlitFramebuffer(0, 0, m_sceneWidth, m_sceneHeight, 0, 0, m_viewportWidth,
                          m_viewportHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, m_viewportWidth, m_viewportHeight);
    }

    m_lastDrawCalls = stats.drawCalls();
}

} // namespace sf
