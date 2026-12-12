#include "Platform/Input.h"

namespace sf {
namespace {
constexpr size_t indexOf(Key key) { return static_cast<size_t>(key); }
constexpr size_t kKeyCount = static_cast<size_t>(Key::Count);
static_assert(kKeyCount > 0, "the key table must not be empty");
} // namespace

const char* keyName(Key key) {
    switch (key) {
    case Key::W: return "W";
    case Key::A: return "A";
    case Key::S: return "S";
    case Key::D: return "D";
    case Key::Q: return "Q";
    case Key::E: return "E";
    case Key::R: return "R";
    case Key::F: return "F";
    case Key::G: return "G";
    case Key::C: return "C";
    case Key::V: return "V";
    case Key::Z: return "Z";
    case Key::X: return "X";
    case Key::Space: return "Space";
    case Key::LeftShift: return "LeftShift";
    case Key::LeftControl: return "LeftControl";
    case Key::LeftAlt: return "LeftAlt";
    case Key::Tab: return "Tab";
    case Key::Escape: return "Escape";
    case Key::Enter: return "Enter";
    case Key::Backspace: return "Backspace";
    case Key::Grave: return "Grave";
    case Key::Digit1: return "1";
    case Key::Digit2: return "2";
    case Key::Digit3: return "3";
    case Key::Digit4: return "4";
    case Key::Digit5: return "5";
    case Key::Digit6: return "6";
    case Key::Digit7: return "7";
    case Key::Digit8: return "8";
    case Key::Digit9: return "9";
    case Key::B: return "b";
    case Key::Up: return "Up";
    case Key::Down: return "Down";
    case Key::Left: return "Left";
    case Key::Right: return "Right";
    case Key::F1: return "F1";
    case Key::F2: return "F2";
    case Key::F3: return "F3";
    case Key::F4: return "F4";
    case Key::F5: return "F5";
    case Key::F11: return "F11";
    case Key::F12: return "F12";
    default: return "Unknown";
    }
}

Input::Input() {
    m_down.fill(false);
    m_previous.fill(false);
    m_mouseDown.fill(false);
    m_mousePrevious.fill(false);
}

void Input::beginFrame() {
    m_previous = m_down;
    m_mousePrevious = m_mouseDown;
    m_mouseDeltaX = 0.0;
    m_mouseDeltaY = 0.0;
    m_scrollDelta = 0.0;
    m_typed.clear();
}

void Input::onKey(Key key, bool down) {
    const size_t index = indexOf(key);
    if (index < kKeyCount) {
        m_down[index] = down;
    }
}

void Input::setMouseRelative(bool relative) {
    if (m_mouseRelative == relative) return;
    m_mouseRelative = relative;
    // The next position belongs to a different coordinate space (or a new
    // capture), so it must only establish a baseline.
    resetMouseTracking();
}

void Input::resetMouseTracking() {
    m_hasMousePosition = false;
    m_mouseDeltaX = 0.0;
    m_mouseDeltaY = 0.0;
}

void Input::onMouseMove(double x, double y) {
    // The platform reports a cursor position, never a motion delta. The first
    // position after a capture or a focus change is a baseline only: treating
    // it as motion is what used to slam the view to the ground.
    if (!m_hasMousePosition) {
        m_mouseX = x;
        m_mouseY = y;
        m_hasMousePosition = true;
        return;
    }
    m_mouseDeltaX += x - m_mouseX;
    m_mouseDeltaY += y - m_mouseY;
    m_mouseX = x;
    m_mouseY = y;
}

void Input::onMouseButton(int button, bool down) {
    if (button >= 0 && button < static_cast<int>(m_mouseDown.size())) {
        m_mouseDown[static_cast<size_t>(button)] = down;
    }
}

void Input::onScroll(double offset) { m_scrollDelta += offset; }

void Input::onChar(unsigned int codepoint) { m_typed.push_back(codepoint); }

bool Input::keyDown(Key key) const {
    const size_t index = indexOf(key);
    return index < kKeyCount && m_down[index];
}

bool Input::keyPressed(Key key) const {
    const size_t index = indexOf(key);
    return index < kKeyCount && m_down[index] && !m_previous[index];
}

bool Input::keyReleased(Key key) const {
    const size_t index = indexOf(key);
    return index < kKeyCount && !m_down[index] && m_previous[index];
}

bool Input::mouseDown(int button) const {
    if (button < 0 || button >= static_cast<int>(m_mouseDown.size())) return false;
    return m_mouseDown[static_cast<size_t>(button)];
}

bool Input::mousePressed(int button) const {
    if (button < 0 || button >= static_cast<int>(m_mouseDown.size())) return false;
    const size_t index = static_cast<size_t>(button);
    return m_mouseDown[index] && !m_mousePrevious[index];
}

void Input::injectMouseDelta(double dx, double dy) {
    m_mouseDeltaX += dx;
    m_mouseDeltaY += dy;
}

} // namespace sf
