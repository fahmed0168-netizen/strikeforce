#pragma once

#include <cstdint>

namespace sf {

/// Rolling performance counters shown by the debug overlay and the profiler.
class FrameStats {
public:
    void beginFrame(double nowSeconds);
    void endFrame();

    void setDrawCalls(int value) { m_drawCalls = value; }
    void setTriangles(int value) { m_triangles = value; }
    void setEntitiesDrawn(int value) { m_entitiesDrawn = value; }
    void setEntitiesCulled(int value) { m_entitiesCulled = value; }
    void setShadowDrawCalls(int value) { m_shadowDrawCalls = value; }
    /// Casters the shadow pass rejected against the sun's frustum.
    void setShadowCulled(int value) { m_shadowCulled = value; }
    /// Draw calls split by source, so optimization work goes where the draws are.
    void setDrawBreakdown(int world, int characters, int viewModel, int smoke) {
        m_worldDraws = world;
        m_characterDraws = characters;
        m_viewModelDraws = viewModel;
        m_smokeDraws = smoke;
    }

    double frameMilliseconds() const { return m_smoothedFrameMs; }
    double framesPerSecond() const;
    double cpuMilliseconds() const { return m_smoothedCpuMs; }
    int drawCalls() const { return m_drawCalls; }
    int triangles() const { return m_triangles; }
    int entitiesDrawn() const { return m_entitiesDrawn; }
    int entitiesCulled() const { return m_entitiesCulled; }
    int shadowDrawCalls() const { return m_shadowDrawCalls; }
    int shadowCulled() const { return m_shadowCulled; }
    int worldDraws() const { return m_worldDraws; }
    int characterDraws() const { return m_characterDraws; }
    int viewModelDraws() const { return m_viewModelDraws; }
    int smokeDraws() const { return m_smokeDraws; }
    uint64_t frameCount() const { return m_frameCount; }

private:
    double m_lastFrameStart = 0.0;
    double m_cpuTimerStart = 0.0;
    double m_currentFrameStart = 0.0;
    double m_smoothedFrameMs = 16.0;
    double m_smoothedCpuMs = 0.0;
    int m_drawCalls = 0;
    int m_triangles = 0;
    int m_entitiesDrawn = 0;
    int m_entitiesCulled = 0;
    int m_shadowDrawCalls = 0;
    int m_shadowCulled = 0;
    int m_worldDraws = 0;
    int m_characterDraws = 0;
    int m_viewModelDraws = 0;
    int m_smokeDraws = 0;
    uint64_t m_frameCount = 0;
};

} // namespace sf
