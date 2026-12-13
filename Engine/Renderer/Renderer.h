#pragma once

#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "Debug/FrameStats.h"
#include "Graphics/Camera.h"
#include "Graphics/Shader.h"
#include "Renderer/DebugOverlay.h"
#include "Resources/GpuResources.h"
#include "Scene/Scene.h"

namespace sf {

class Window;

/// Scalable quality settings. LOW is tuned for OpenGL 3.3 class cards with
/// very little fill rate, which is the primary compatibility target.
struct QualityPreset {
    std::string name;
    bool shadows = true;
    int shadowMapSize = 1024;
    bool fog = true;
    int maxPointLights = 4;
    bool anisotropy = true;
    /// Render scale, particle and effects quality belong to a preset too: LOW has
    /// to be the safe configuration for a card with no fill rate, not just the one
    /// with the smallest shadow map.
    float renderScale = 1.0f;
    int particleQuality = 1;
    int effectsQuality = 1;
};

const QualityPreset* qualityPresetByName(const std::string& name);
std::string qualityPresetNames();

/// Forward renderer: sun shadow map, procedural sky, forward lit geometry and a
/// 2D overlay for the HUD and developer console.
class Renderer {
public:
    bool init(Window& window, std::string* error);
    void shutdown();

    bool applyPreset(const QualityPreset& preset, std::string* error);

    /// Renders the scene into an offscreen target this fraction of the window's
    /// size and blits it up, so a fill-rate-bound card can trade sharpness for
    /// frame time. 1.0 renders straight to the window. The HUD and menus are
    /// drawn after the blit, so they stay at full resolution either way.
    bool setRenderScale(float scale, std::string* error);
    float renderScale() const { return m_renderScale; }
    const QualityPreset& preset() const { return m_preset; }

    /// Draws the scene. The caller builds and draws the overlay afterwards so
    /// the HUD shows the counters of the frame it appears on.
    void renderFrame(const Scene& scene, const Camera& camera, FrameStats& stats);

    GpuResources& resources() { return m_resources; }

    /// Draws the held weapon: the geometry is placed relative to the camera and
    /// the depth buffer is cleared first so it never clips into the world.
    void renderViewModel(const Scene& scene, const Camera& camera, uint32_t mesh,
                         uint32_t material, const glm::mat4& viewSpaceTransform,
                         bool clearDepth = true);

    /// Pixel size of the drawable area; set once per frame from the window.
    void setViewport(int width, int height) {
        if (width == m_viewportWidth && height == m_viewportHeight) return;
        m_viewportWidth = width > 0 ? width : 1;
        m_viewportHeight = height > 0 ? height : 1;
        // The offscreen target is sized from the window, so it is rebuilt on the
        // next frame rather than left at the old size.
        m_sceneTargetDirty = true;
    }
    int viewportWidth() const { return m_viewportWidth; }
    int viewportHeight() const { return m_viewportHeight; }

private:
    bool createShadowResources(int size, std::string* error);
    void destroyShadowResources();
    void updateLightMatrices(const Scene& scene, const Camera& camera);
    void renderShadowPass(const Scene& scene, FrameStats& stats);
    void renderSkyPass(const Camera& camera);
    void renderGeometryPass(const Scene& scene, const Camera& camera, FrameStats& stats);

    ShaderProgram m_litProgram;
    ShaderProgram m_shadowProgram;
    ShaderProgram m_skyProgram;
    GpuResources m_resources;

    QualityPreset m_preset;

    bool ensureSceneTarget(std::string* error);
    void destroySceneTarget();

    GLuint m_sceneFramebuffer = 0;
    GLuint m_sceneColor = 0;
    GLuint m_sceneDepth = 0;
    int m_sceneWidth = 0;
    int m_sceneHeight = 0;
    float m_renderScale = 1.0f;
    bool m_sceneTargetDirty = true;

    GLuint m_shadowFramebuffer = 0;
    GLuint m_shadowTexture = 0;
    int m_shadowSize = 0;
    glm::mat4 m_lightViewProj{1.0f};

    GLuint m_skyVao = 0;
    GLuint m_skyVbo = 0;

    glm::vec3 m_ambientColor{0.21f, 0.26f, 0.38f};
    float m_ambientIntensity = 0.34f;
    glm::vec3 m_fogColor{0.42f, 0.50f, 0.62f};
    float m_fogDensity = 0.0032f;
    float m_gamma = 2.2f;
    int m_lastDrawCalls = 0;
    int m_viewportWidth = 1280;
    int m_viewportHeight = 720;
    glm::vec3 m_sunDirectionForSky{0.0f, -1.0f, 0.0f};
};

} // namespace sf
