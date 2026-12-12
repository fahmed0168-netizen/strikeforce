#pragma once

#include <cstdint>

namespace sf {

using Seconds = double;

/// Monotonic wall clock seconds.
Seconds nowSeconds();

/// Accumulates variable frame deltas into fixed simulation steps so gameplay
/// runs at a constant rate independent of the frame rate.
class FixedStepClock {
public:
    explicit FixedStepClock(Seconds step = 1.0 / 120.0) : m_step(step) {}

    void setStep(Seconds step);
    Seconds step() const { return m_step; }

    /// Feeds one variable frame delta and returns how many fixed steps to run.
    int advance(Seconds frameDelta);

    /// Blend factor (0..1) between the previous and the current fixed state,
    /// used by the renderer to interpolate the camera.
    Seconds alpha() const { return m_alpha; }

    /// Steps discarded because the frame delta exceeded the catch-up budget.
    int droppedSteps() const { return m_dropped; }

    void reset();

private:
    Seconds m_step;
    Seconds m_accumulator = 0.0;
    Seconds m_alpha = 0.0;
    int m_dropped = 0;
};

} // namespace sf
