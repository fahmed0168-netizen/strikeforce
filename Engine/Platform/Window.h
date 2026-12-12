#pragma once

#include <memory>
#include <string>

#include "Platform/Input.h"

namespace sf {

struct WindowConfig {
    int width = 1280;
    int height = 720;
    std::string title = "STRIKEFORCE";
    bool vsync = true;
    int msaaSamples = 4;
    bool resizable = true;
    bool fullscreen = false;
};

/// Owns the operating system window and the OpenGL context. The implementation
/// is a pimpl so the engine headers stay free of platform and GLFW types.
class Window {
public:
    Window();
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /// Creates the window and an OpenGL 3.3 core context.
    bool create(const WindowConfig& config, std::string* error);
    void destroy();

    bool shouldClose() const;
    void requestClose();
    void pollEvents();
    void swapBuffers();

    int width() const;
    int height() const;
    float aspect() const;

    Input& input();
    const Input& input() const;

    void setVsync(bool enabled);
    bool vsyncEnabled() const;
    void setTitle(const std::string& title);
    void setFullscreen(bool enabled);
    bool fullscreen() const;

    /// Captures or releases the mouse cursor for mouse look.
    void setCursorCaptured(bool captured);
    bool cursorCaptured() const;

    /// OpenGL entry point loader used by the GLAD loader.
    void* getProcAddress(const char* name);

    /// Reads the current back buffer and writes a PNG. Returns false on failure.
    bool saveScreenshot(const std::string& path);

    /// True for the offscreen verification backend (no OS window).
    bool isHeadless() const;

    const std::string& lastError() const;

    /// Platform implementation detail; public only so the platform translation
    /// unit can define it.
    struct Impl;

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace sf
