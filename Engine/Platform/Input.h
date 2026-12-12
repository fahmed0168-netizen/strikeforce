#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace sf {

/// Keys STRIKEFORCE binds in Milestone 1. Extended as later milestones add
/// bindings; the enum is the single place that names a physical key.
enum class Key : int {
    Unknown = 0,
    W, A, S, D, Q, E, R, F, G, C, V, Z, X, B,
    Space, LeftShift, LeftControl, LeftAlt, Tab, Escape, Enter, Backspace, Grave,
    Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
    Up, Down, Left, Right,
    F1, F2, F3, F4, F5, F11, F12,
    Count
};

const char* keyName(Key key);

/// Per-frame input snapshot. beginFrame() is called before the platform pumps
/// events; queries after polling report both held state and one-frame edges.
class Input {
public:
    Input();

    void beginFrame();
    void onKey(Key key, bool down);
    void onMouseMove(double x, double y);
    void onMouseButton(int button, bool down);
    void onScroll(double offset);
    void onChar(unsigned int codepoint);

    bool keyDown(Key key) const;
    bool keyPressed(Key key) const;
    bool keyReleased(Key key) const;

    /// Absolute cursor position in window pixels, for menus.
    double mouseX() const { return m_mouseX; }
    double mouseY() const { return m_mouseY; }

    double mouseDeltaX() const { return m_mouseDeltaX; }
    double mouseDeltaY() const { return m_mouseDeltaY; }
    double scrollDelta() const { return m_scrollDelta; }
    bool mouseDown(int button) const;
    bool mousePressed(int button) const;
    const std::vector<unsigned int>& typedCharacters() const { return m_typed; }

    void setMouseRelative(bool relative);
    bool mouseRelative() const { return m_mouseRelative; }

    /// Drops the stored cursor position so the next mouse event establishes a
    /// new baseline instead of producing one huge delta. Called whenever the
    /// cursor mode changes, the window regains focus or the cursor re-enters.
    void resetMouseTracking();

    // Scripted input for automated verification runs (no OS window).
    void injectKey(Key key, bool down) { onKey(key, down); }
    void injectMouseDelta(double dx, double dy);
    void injectChar(unsigned int codepoint) { m_typed.push_back(codepoint); }

private:
    static constexpr size_t kKeyCount = static_cast<size_t>(Key::Count);
    std::array<bool, kKeyCount> m_down{};
    std::array<bool, kKeyCount> m_previous{};
    std::array<bool, 3> m_mouseDown{};
    std::array<bool, 3> m_mousePrevious{};
    double m_mouseDeltaX = 0.0;
    double m_mouseDeltaY = 0.0;
    double m_scrollDelta = 0.0;
    double m_mouseX = 0.0;
    double m_mouseY = 0.0;
    bool m_hasMousePosition = false;
    std::vector<unsigned int> m_typed;
    bool m_mouseRelative = true;
};

} // namespace sf
