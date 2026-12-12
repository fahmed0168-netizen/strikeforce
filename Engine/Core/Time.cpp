#include "Core/Time.h"

#include <algorithm>
#include <chrono>

namespace sf {

Seconds nowSeconds() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<Seconds>(steady_clock::now() - start).count();
}

void FixedStepClock::setStep(Seconds step) {
    if (step > 0.0) {
        m_step = step;
    }
}

void FixedStepClock::reset() {
    m_accumulator = 0.0;
    m_alpha = 0.0;
    m_dropped = 0;
}

int FixedStepClock::advance(Seconds frameDelta) {
    // A huge delta (window drag, breakpoint, alt-tab) must not produce a
    // thousand simulation steps.
    const Seconds maxFrameDelta = 0.25;
    frameDelta = std::clamp(frameDelta, 0.0, maxFrameDelta);
    m_accumulator += frameDelta;

    int steps = 0;
    while (m_accumulator >= m_step) {
        m_accumulator -= m_step;
        ++steps;
        if (steps >= 8) {
            // Drop the remainder rather than spiral: correctness of the
            // simulation is kept, the lost time is only wall clock time.
            m_dropped += static_cast<int>(m_accumulator / m_step);
            m_accumulator = 0.0;
            break;
        }
    }
    m_alpha = m_accumulator / m_step;
    return steps;
}

} // namespace sf
