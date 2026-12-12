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

    double frameMilliseconds() const { return m_smoothedFrameMs; }
    double framesPerSecond() const;
    double cpuMilliseconds() const { return m_smoothedCpuMs; }
    int drawCalls() const { return m_drawCalls; }
    int triangles() const { return m_triangles; }
    int entitiesDrawn() const { return m_entitiesDrawn; }
    int entitiesCulled() const { return m_entitiesCulled; }
    int shadowDrawCalls() const { return m_shadowDrawCalls; }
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
    uint64_t m_frameCount = 0;
};

} // namespace sf
