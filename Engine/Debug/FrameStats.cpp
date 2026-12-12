#include "Debug/FrameStats.h"

#include "Core/Time.h"

namespace sf {

void FrameStats::beginFrame(double nowSeconds) {
    m_lastFrameStart = m_currentFrameStart;
    m_currentFrameStart = nowSeconds;
    m_cpuTimerStart = nowSeconds;
}

void FrameStats::endFrame() {
    ++m_frameCount;
    if (m_lastFrameStart > 0.0) {
        const double frameMs = (m_currentFrameStart - m_lastFrameStart) * 1000.0;
        // Exponential smoothing keeps the on-screen number readable.
        m_smoothedFrameMs += (frameMs - m_smoothedFrameMs) * 0.1;
    }
    const double cpuMs = (nowSeconds() - m_cpuTimerStart) * 1000.0;
    m_smoothedCpuMs += (cpuMs - m_smoothedCpuMs) * 0.1;
}

double FrameStats::framesPerSecond() const {
    return m_smoothedFrameMs > 0.0001 ? 1000.0 / m_smoothedFrameMs : 0.0;
}

} // namespace sf
