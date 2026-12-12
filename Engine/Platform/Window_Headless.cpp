// Verification backend: an OpenGL 3.3 core context with no OS window, created
// through EGL's surfaceless platform. Used by the automated render checks so
// the shipping renderer can be exercised on a build machine.
#include "Platform/Window.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <glad/gl.h>
#include "stb_image_write.h"

#include "Core/Log.h"

#if defined(_WIN32)
#error "Window_Headless is only built for the verification platform"
#endif

#include <dlfcn.h>

namespace sf {
namespace {

using EGLDisplay = void*;
using EGLConfig = void*;
using EGLSurface = void*;
using EGLContext = void*;
using EGLint = int32_t;
using EGLBoolean = uint32_t;
using EGLenum = uint32_t;

constexpr EGLint EGL_NO_CONTEXT_VALUE = 0;
constexpr EGLint EGL_TRUE_VALUE = 1;
constexpr EGLint EGL_PLATFORM_SURFACELESS_MESA = 0x31DD;
constexpr EGLint EGL_OPENGL_API_VALUE = 0x30A2;
constexpr EGLint EGL_CONTEXT_MAJOR_VERSION_VALUE = 0x3098;
constexpr EGLint EGL_CONTEXT_MINOR_VERSION_VALUE = 0x30FB;
constexpr EGLint EGL_CONTEXT_OPENGL_PROFILE_MASK_VALUE = 0x30FD;
constexpr EGLint EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_VALUE = 0x00000001;
constexpr EGLint EGL_SURFACE_TYPE_VALUE = 0x3033;
constexpr EGLint EGL_PBUFFER_BIT_VALUE = 0x0001;
constexpr EGLint EGL_RENDERABLE_TYPE_VALUE = 0x3040;
constexpr EGLint EGL_OPENGL_BIT_VALUE = 0x0008;
constexpr EGLint EGL_NONE_VALUE = 0x3038;
constexpr EGLint EGL_WIDTH_VALUE = 0x3057;
constexpr EGLint EGL_HEIGHT_VALUE = 0x3056;
constexpr EGLint EGL_RED_SIZE_VALUE = 0x3024;
constexpr EGLint EGL_GREEN_SIZE_VALUE = 0x3023;
constexpr EGLint EGL_BLUE_SIZE_VALUE = 0x3022;
constexpr EGLint EGL_DEPTH_SIZE_VALUE = 0x3025;

struct EglApi {
    void* library = nullptr;
    EGLDisplay (*getPlatformDisplay)(EGLenum, void*, const EGLint*) = nullptr;
    EGLDisplay (*getDisplay)(void*) = nullptr;
    EGLBoolean (*initialize)(EGLDisplay, EGLint*, EGLint*) = nullptr;
    EGLBoolean (*chooseConfig)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*) = nullptr;
    EGLSurface (*createPbufferSurface)(EGLDisplay, EGLConfig, const EGLint*) = nullptr;
    EGLContext (*createContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint*) = nullptr;
    EGLBoolean (*makeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext) = nullptr;
    EGLBoolean (*bindApi)(EGLenum) = nullptr;
    void* (*getProcAddress)(const char*) = nullptr;
    EGLBoolean (*terminate)(EGLDisplay) = nullptr;
};

void* (*g_glProcAddress)(const char*) = nullptr;

void* headlessLoader(const char* name) {
    return g_glProcAddress ? reinterpret_cast<void*>(g_glProcAddress(name)) : nullptr;
}

template <typename T>
bool bindSymbol(EglApi& api, const char* name, T& target) {
    target = reinterpret_cast<T>(dlsym(api.library, name));
    return target != nullptr;
}

} // namespace

struct Window::Impl {
    EglApi egl;
    EGLDisplay display = nullptr;
    EGLSurface surface = nullptr;
    EGLContext context = nullptr;
    Input input;
    int width = 1280;
    int height = 720;
    bool vsync = true;
    bool cursorCaptured = false;
    std::string error;
};

Window::Window() : m_impl(new Impl()) {}
Window::~Window() { destroy(); }

bool Window::create(const WindowConfig& config, std::string* error) {
    Impl& impl = *m_impl;
    impl.width = config.width > 0 ? config.width : 1280;
    impl.height = config.height > 0 ? config.height : 720;

    const char* candidates[] = {"libEGL.so.1", "libEGL.so"};
    for (const char* candidate : candidates) {
        impl.egl.library = dlopen(candidate, RTLD_NOW | RTLD_GLOBAL);
        if (impl.egl.library) break;
    }
    if (!impl.egl.library) {
        impl.error = "libEGL could not be loaded";
        if (error) *error = impl.error;
        return false;
    }

    EglApi& egl = impl.egl;
    // Extension entry points must be resolved through eglGetProcAddress, not
    // dlsym: eglGetPlatformDisplayEXT is not an exported core symbol.
    bindSymbol(egl, "eglGetProcAddress", egl.getProcAddress);
    const bool bound = bindSymbol(egl, "eglGetDisplay", egl.getDisplay);
    bindSymbol(egl, "eglInitialize", egl.initialize);
    bindSymbol(egl, "eglChooseConfig", egl.chooseConfig);
    bindSymbol(egl, "eglCreatePbufferSurface", egl.createPbufferSurface);
    bindSymbol(egl, "eglCreateContext", egl.createContext);
    bindSymbol(egl, "eglMakeCurrent", egl.makeCurrent);
    bindSymbol(egl, "eglBindAPI", egl.bindApi);
    bindSymbol(egl, "eglTerminate", egl.terminate);
    if (egl.getProcAddress) {
        egl.getPlatformDisplay = reinterpret_cast<EGLDisplay (*)(EGLenum, void*, const EGLint*)>(
            egl.getProcAddress("eglGetPlatformDisplayEXT"));
        if (!egl.getPlatformDisplay) {
            egl.getPlatformDisplay = reinterpret_cast<EGLDisplay (*)(EGLenum, void*, const EGLint*)>(
                egl.getProcAddress("eglGetPlatformDisplay"));
        }
    }
    if (!bound || !egl.initialize || !egl.chooseConfig || !egl.createPbufferSurface ||
        !egl.createContext || !egl.makeCurrent) {
        impl.error = "EGL entry points are incomplete";
        if (error) *error = impl.error;
        return false;
    }

    if (egl.getPlatformDisplay) {
        impl.display = egl.getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, nullptr, nullptr);
    }
    if (!impl.display && egl.getDisplay) {
        impl.display = egl.getDisplay(nullptr);
    }
    if (!impl.display) {
        impl.error = "No EGL display available";
        if (error) *error = impl.error;
        return false;
    }

    EGLint major = 0, minor = 0;
    if (!egl.initialize(impl.display, &major, &minor)) {
        impl.error = "eglInitialize failed";
        if (error) *error = impl.error;
        return false;
    }
    if (egl.bindApi) egl.bindApi(EGL_OPENGL_API_VALUE);

    const EGLint configAttributes[] = {
        EGL_SURFACE_TYPE_VALUE, EGL_PBUFFER_BIT_VALUE,
        EGL_RENDERABLE_TYPE_VALUE, EGL_OPENGL_BIT_VALUE,
        EGL_RED_SIZE_VALUE, 8,
        EGL_GREEN_SIZE_VALUE, 8,
        EGL_BLUE_SIZE_VALUE, 8,
        EGL_DEPTH_SIZE_VALUE, 24,
        EGL_NONE_VALUE,
    };
    EGLConfig configHandle = nullptr;
    EGLint configCount = 0;
    if (!egl.chooseConfig(impl.display, configAttributes, &configHandle, 1, &configCount) ||
        configCount < 1) {
        impl.error = "eglChooseConfig found no usable configuration";
        if (error) *error = impl.error;
        return false;
    }

    const EGLint surfaceAttributes[] = {
        EGL_WIDTH_VALUE, impl.width,
        EGL_HEIGHT_VALUE, impl.height,
        EGL_NONE_VALUE,
    };
    impl.surface = egl.createPbufferSurface(impl.display, configHandle, surfaceAttributes);
    if (!impl.surface) {
        impl.error = "eglCreatePbufferSurface failed";
        if (error) *error = impl.error;
        return false;
    }

    const EGLint contextAttributes[] = {
        EGL_CONTEXT_MAJOR_VERSION_VALUE, 3,
        EGL_CONTEXT_MINOR_VERSION_VALUE, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK_VALUE, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_VALUE,
        EGL_NONE_VALUE,
    };
    impl.context = egl.createContext(impl.display, configHandle, nullptr, contextAttributes);
    if (!impl.context) {
        impl.error = "eglCreateContext for OpenGL 3.3 core failed";
        if (error) *error = impl.error;
        return false;
    }
    if (!egl.makeCurrent(impl.display, impl.surface, impl.surface, impl.context)) {
        impl.error = "eglMakeCurrent failed";
        if (error) *error = impl.error;
        return false;
    }

    g_glProcAddress = impl.egl.getProcAddress;
    const int version = gladLoadGL(reinterpret_cast<GLADloadfunc>(headlessLoader));
    if (version == 0) {
        impl.error = "Failed to load OpenGL entry points (GLAD).";
        if (error) *error = impl.error;
        return false;
    }
    SF_INFO("Headless OpenGL %s | %s | %s", glGetString(GL_VERSION), glGetString(GL_RENDERER),
            glGetString(GL_VENDOR));
    return true;
}

void Window::destroy() {
    if (!m_impl) return;
    if (m_impl->egl.library) {
        if (m_impl->egl.terminate && m_impl->display) {
            m_impl->egl.terminate(m_impl->display);
        }
        dlclose(m_impl->egl.library);
        m_impl->egl.library = nullptr;
    }
}

bool Window::shouldClose() const { return false; }
void Window::requestClose() {}

void Window::pollEvents() { m_impl->input.beginFrame(); }
void Window::swapBuffers() { glFinish(); }

int Window::width() const { return m_impl->width; }
int Window::height() const { return m_impl->height; }

float Window::aspect() const {
    return m_impl->height > 0 ? static_cast<float>(m_impl->width) / static_cast<float>(m_impl->height)
                              : 16.0f / 9.0f;
}

Input& Window::input() { return m_impl->input; }
const Input& Window::input() const { return m_impl->input; }

void Window::setVsync(bool enabled) { m_impl->vsync = enabled; }
bool Window::vsyncEnabled() const { return m_impl->vsync; }
void Window::setTitle(const std::string&) {}
void Window::setFullscreen(bool) {}
bool Window::fullscreen() const { return false; }
void Window::setCursorCaptured(bool captured) { m_impl->cursorCaptured = captured; }
bool Window::cursorCaptured() const { return m_impl->cursorCaptured; }

void* Window::getProcAddress(const char* name) {
    return m_impl->egl.getProcAddress ? reinterpret_cast<void*>(m_impl->egl.getProcAddress(name))
                                      : nullptr;
}

bool Window::saveScreenshot(const std::string& path) {
    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) return false;
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3u);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::vector<unsigned char> flipped(pixels.size());
    const size_t rowBytes = static_cast<size_t>(w) * 3u;
    for (int y = 0; y < h; ++y) {
        const unsigned char* src = pixels.data() + static_cast<size_t>(h - 1 - y) * rowBytes;
        std::copy(src, src + rowBytes, flipped.data() + static_cast<size_t>(y) * rowBytes);
    }
    return stbi_write_png(path.c_str(), w, h, 3, flipped.data(), static_cast<int>(rowBytes)) != 0;
}

bool Window::isHeadless() const { return true; }

const std::string& Window::lastError() const { return m_impl->error; }

} // namespace sf
