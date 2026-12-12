// Windows platform backend: GLFW window plus an OpenGL 3.3 core context.
#include "Platform/Window.h"

#include <cstdio>
#include <vector>

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION_DISABLED 1
#include "stb_image_write.h"

#include "Core/Log.h"

namespace sf {
namespace {

Key translateKey(int glfwKey) {
    switch (glfwKey) {
    case GLFW_KEY_W: return Key::W;
    case GLFW_KEY_A: return Key::A;
    case GLFW_KEY_S: return Key::S;
    case GLFW_KEY_D: return Key::D;
    case GLFW_KEY_Q: return Key::Q;
    case GLFW_KEY_E: return Key::E;
    case GLFW_KEY_R: return Key::R;
    case GLFW_KEY_F: return Key::F;
    case GLFW_KEY_G: return Key::G;
    case GLFW_KEY_C: return Key::C;
    case GLFW_KEY_V: return Key::V;
    case GLFW_KEY_Z: return Key::Z;
    case GLFW_KEY_X: return Key::X;
    case GLFW_KEY_SPACE: return Key::Space;
    case GLFW_KEY_LEFT_SHIFT: return Key::LeftShift;
    case GLFW_KEY_LEFT_CONTROL: return Key::LeftControl;
    case GLFW_KEY_LEFT_ALT: return Key::LeftAlt;
    case GLFW_KEY_TAB: return Key::Tab;
    case GLFW_KEY_ESCAPE: return Key::Escape;
    case GLFW_KEY_ENTER: return Key::Enter;
    case GLFW_KEY_KP_ENTER: return Key::Enter;
    case GLFW_KEY_BACKSPACE: return Key::Backspace;
    case GLFW_KEY_GRAVE_ACCENT: return Key::Grave;
    case GLFW_KEY_1: return Key::Digit1;
    case GLFW_KEY_2: return Key::Digit2;
    case GLFW_KEY_3: return Key::Digit3;
    case GLFW_KEY_4: return Key::Digit4;
    case GLFW_KEY_5: return Key::Digit5;
    case GLFW_KEY_6: return Key::Digit6;
    case GLFW_KEY_7: return Key::Digit7;
    case GLFW_KEY_8: return Key::Digit8;
    case GLFW_KEY_9: return Key::Digit9;
    case GLFW_KEY_UP: return Key::Up;
    case GLFW_KEY_DOWN: return Key::Down;
    case GLFW_KEY_LEFT: return Key::Left;
    case GLFW_KEY_RIGHT: return Key::Right;
    case GLFW_KEY_F1: return Key::F1;
    case GLFW_KEY_F2: return Key::F2;
    case GLFW_KEY_F3: return Key::F3;
    case GLFW_KEY_F4: return Key::F4;
    case GLFW_KEY_F5: return Key::F5;
    case GLFW_KEY_F11: return Key::F11;
    case GLFW_KEY_F12: return Key::F12;
    default: return Key::Unknown;
    }
}

} // namespace

struct Window::Impl {
    GLFWwindow* handle = nullptr;
    Input input;
    bool vsync = true;
    bool cursorCaptured = false;
    bool fullscreen = false;
    std::string error;
    int windowedX = 0;
    int windowedY = 0;
    int windowedWidth = 1280;
    int windowedHeight = 720;
};

namespace {
Window::Impl* g_activeImpl = nullptr;

void keyCallback(GLFWwindow*, int key, int, int action, int) {
    if (!g_activeImpl) return;
    const Key translated = translateKey(key);
    if (translated == Key::Unknown) return;
    if (action == GLFW_PRESS) g_activeImpl->input.onKey(translated, true);
    if (action == GLFW_RELEASE) g_activeImpl->input.onKey(translated, false);
}

void cursorCallback(GLFWwindow*, double x, double y) {
    if (g_activeImpl) g_activeImpl->input.onMouseMove(x, y);
}

void mouseButtonCallback(GLFWwindow*, int button, int action, int) {
    if (!g_activeImpl) return;
    if (action == GLFW_PRESS) g_activeImpl->input.onMouseButton(button, true);
    if (action == GLFW_RELEASE) g_activeImpl->input.onMouseButton(button, false);
}

void focusCallback(GLFWwindow*, int focused) {
    if (!g_activeImpl) return;
    // Re-entering the window must not turn the cursor jump into view motion.
    if (focused) g_activeImpl->input.resetMouseTracking();
}

void cursorEnterCallback(GLFWwindow*, int entered) {
    if (!g_activeImpl) return;
    if (entered) g_activeImpl->input.resetMouseTracking();
}

void scrollCallback(GLFWwindow*, double, double yOffset) {
    if (g_activeImpl) g_activeImpl->input.onScroll(yOffset);
}

void charCallback(GLFWwindow*, unsigned int codepoint) {
    if (g_activeImpl) g_activeImpl->input.onChar(codepoint);
}

void errorCallback(int code, const char* description) {
    SF_ERROR("GLFW error %d: %s", code, description ? description : "(null)");
}
} // namespace

Window::Window() : m_impl(new Impl()) {}
Window::~Window() { destroy(); }

bool Window::create(const WindowConfig& config, std::string* error) {
    Impl& impl = *m_impl;
    impl.error.clear();

    glfwSetErrorCallback(errorCallback);
    if (!glfwInit()) {
        impl.error = "glfwInit failed";
        if (error) *error = impl.error;
        return false;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_FALSE);
    glfwWindowHint(GLFW_SAMPLES, config.msaaSamples);
    glfwWindowHint(GLFW_RESIZABLE, config.resizable ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(config.width, config.height, config.title.c_str(),
                                         nullptr, nullptr);
    if (!window) {
        // Retry once with a plain 3.3 request and no MSAA: some drivers refuse
        // multisampled core contexts on old hardware.
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_SAMPLES, 0);
        window = glfwCreateWindow(config.width, config.height, config.title.c_str(), nullptr,
                                  nullptr);
        if (window) {
            SF_WARN("Created the window without multisampling; the driver rejected MSAA x%d",
                    config.msaaSamples);
        }
    }
    if (!window) {
        impl.error = "Could not create an OpenGL 3.3 core window. The graphics driver may be "
                     "older than OpenGL 3.3.";
        if (error) *error = impl.error;
        glfwTerminate();
        return false;
    }

    impl.handle = window;
    impl.windowedWidth = config.width;
    impl.windowedHeight = config.height;
    g_activeImpl = &impl;

    glfwSetKeyCallback(window, keyCallback);
    glfwSetCursorPosCallback(window, cursorCallback);
    glfwSetMouseButtonCallback(window, mouseButtonCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetCharCallback(window, charCallback);
    glfwSetWindowFocusCallback(window, focusCallback);
    glfwSetCursorEnterCallback(window, cursorEnterCallback);

    glfwMakeContextCurrent(window);
    setVsync(config.vsync);

    const int version = gladLoadGL(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress));
    if (version == 0) {
        impl.error = "Failed to load OpenGL entry points (GLAD).";
        if (error) *error = impl.error;
        return false;
    }
    SF_INFO("OpenGL %s | %s | %s", glGetString(GL_VERSION), glGetString(GL_RENDERER),
            glGetString(GL_VENDOR));

    if (config.fullscreen) {
        setFullscreen(true);
    }
    return true;
}

void Window::destroy() {
    if (!m_impl) return;
    if (m_impl->handle) {
        glfwDestroyWindow(m_impl->handle);
        m_impl->handle = nullptr;
        glfwTerminate();
    }
    g_activeImpl = nullptr;
}

bool Window::shouldClose() const { return !m_impl->handle || glfwWindowShouldClose(m_impl->handle); }

void Window::requestClose() {
    if (m_impl->handle) glfwSetWindowShouldClose(m_impl->handle, GLFW_TRUE);
}

void Window::pollEvents() {
    m_impl->input.beginFrame();
    glfwPollEvents();
}

void Window::swapBuffers() {
    if (m_impl->handle) glfwSwapBuffers(m_impl->handle);
}

int Window::width() const {
    int w = 0, h = 0;
    if (m_impl->handle) glfwGetFramebufferSize(m_impl->handle, &w, &h);
    return w;
}

int Window::height() const {
    int w = 0, h = 0;
    if (m_impl->handle) glfwGetFramebufferSize(m_impl->handle, &w, &h);
    return h;
}

float Window::aspect() const {
    const int h = height();
    return h > 0 ? static_cast<float>(width()) / static_cast<float>(h) : 16.0f / 9.0f;
}

Input& Window::input() { return m_impl->input; }
const Input& Window::input() const { return m_impl->input; }

void Window::setVsync(bool enabled) {
    m_impl->vsync = enabled;
    if (m_impl->handle) {
        glfwSwapInterval(enabled ? 1 : 0);
    }
}

bool Window::vsyncEnabled() const { return m_impl->vsync; }

void Window::setTitle(const std::string& title) {
    if (m_impl->handle) glfwSetWindowTitle(m_impl->handle, title.c_str());
}

void Window::setFullscreen(bool enabled) {
    if (!m_impl->handle || m_impl->fullscreen == enabled) return;
    if (enabled) {
        glfwGetWindowPos(m_impl->handle, &m_impl->windowedX, &m_impl->windowedY);
        glfwGetWindowSize(m_impl->handle, &m_impl->windowedWidth, &m_impl->windowedHeight);
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (mode) {
            glfwSetWindowMonitor(m_impl->handle, monitor, 0, 0, mode->width, mode->height,
                                 mode->refreshRate);
            m_impl->fullscreen = true;
            SF_INFO("Switched to fullscreen %dx%d", mode->width, mode->height);
        }
    } else {
        glfwSetWindowMonitor(m_impl->handle, nullptr, m_impl->windowedX, m_impl->windowedY,
                             m_impl->windowedWidth, m_impl->windowedHeight, GLFW_DONT_CARE);
        m_impl->fullscreen = false;
        SF_INFO("Switched to windowed %dx%d", m_impl->windowedWidth, m_impl->windowedHeight);
    }
}

bool Window::fullscreen() const { return m_impl->fullscreen; }

void Window::setCursorCaptured(bool captured) {
    if (!m_impl->handle) return;
    m_impl->cursorCaptured = captured;
    glfwSetInputMode(m_impl->handle, GLFW_CURSOR,
                     captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (captured && glfwRawMouseMotionSupported()) {
        glfwSetInputMode(m_impl->handle, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
    // Changing the cursor mode changes the coordinate space of the position
    // callback, so the next event is only a baseline.
    m_impl->input.setMouseRelative(captured);
    m_impl->input.resetMouseTracking();
}

bool Window::cursorCaptured() const { return m_impl->cursorCaptured; }

void* Window::getProcAddress(const char* name) {
    return reinterpret_cast<void*>(glfwGetProcAddress(name));
}

bool Window::saveScreenshot(const std::string& path) {
    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) return false;
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3u);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    // OpenGL returns the image bottom-up; PNG wants it top-down.
    std::vector<unsigned char> flipped(pixels.size());
    const size_t rowBytes = static_cast<size_t>(w) * 3u;
    for (int y = 0; y < h; ++y) {
        const unsigned char* src = pixels.data() + static_cast<size_t>(h - 1 - y) * rowBytes;
        std::copy(src, src + rowBytes, flipped.data() + static_cast<size_t>(y) * rowBytes);
    }
    return stbi_write_png(path.c_str(), w, h, 3, flipped.data(), static_cast<int>(rowBytes)) != 0;
}

bool Window::isHeadless() const { return false; }

const std::string& Window::lastError() const { return m_impl->error; }

} // namespace sf
