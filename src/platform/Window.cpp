#include "platform/Window.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "render/VulkanContext.h"
#include "stb/stb_image.h"

#include <SDL.h>
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
#include <SDL_vulkan.h>
#endif

#include <algorithm>
#include <cmath>

#define GL_GLEXT_PROTOTYPES
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

namespace ge {

Window::Window() = default;

Window::~Window() { Destroy(); }

bool Window::Create(const WindowDesc& desc) {
    if (m_window != nullptr) return true;

    // Opt into per-monitor DPI awareness BEFORE SDL video init so Windows does not bitmap-
    // stretch the window (which made the whole UI blurry on scaled displays).
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");

    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            GE_ERRORF("platform", ErrorCode::WindowInitFailed, "SDL_InitSubSystem(VIDEO) failed: %s",
                      SDL_GetError());
            return false;
        }
    }

    // Detect display DPI scale and size the window in physical pixels.
    float dpiScale = 1.0f;
    float ddpi = 0.0f, hdpi = 0.0f, vdpi = 0.0f;
    if (SDL_GetDisplayDPI(0, &ddpi, &hdpi, &vdpi) == 0 && hdpi > 0.0f) {
        dpiScale = hdpi / 96.0f;
    }
    dpiScale = std::clamp(dpiScale, 1.0f, 3.0f);
    m_dpiScale = dpiScale;
    int windowW = static_cast<int>(std::lround(desc.width * dpiScale));
    int windowH = static_cast<int>(std::lround(desc.height * dpiScale));
    if (desc.hidden) {
        // Hidden/offline window: exact requested pixel size, independent of desktop DPI or the
        // usable display bounds (a 1920x1080 capture must not be clamped to the monitor).
        dpiScale = 1.0f;
        m_dpiScale = 1.0f;
        windowW = std::max(64, desc.width);
        windowH = std::max(64, desc.height);
    } else {
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
            windowW = std::min(windowW, std::max(640, usable.w - 80));
            windowH = std::min(windowH, std::max(480, usable.h - 80));
        }
    }

    Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI;
    if (desc.resizable && !desc.hidden) flags |= SDL_WINDOW_RESIZABLE;
    const Uint32 shownFlag = desc.hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN;
    if (desc.hidden) flags &= ~SDL_WINDOW_ALLOW_HIGHDPI;
    if (desc.createGLContext) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        flags |= SDL_WINDOW_OPENGL | shownFlag;
    } else if (desc.useVulkan) {
        flags |= SDL_WINDOW_VULKAN | shownFlag;
    }

    const int pos = desc.hidden ? 0 : SDL_WINDOWPOS_CENTERED;
    m_window = SDL_CreateWindow(desc.title.c_str(), pos, pos, windowW, windowH, flags);
    if (m_window == nullptr) {
        GE_ERRORF("platform", ErrorCode::WindowInitFailed, "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }

    // Apply the brand icon to the title bar / taskbar when the asset is present.
    const std::string iconPath =
        fs::JoinPath(paths::AssetsDir(), "branding/ge-icon.png");
    if (fs::Exists(iconPath)) {
        int iconW = 0, iconH = 0, iconChannels = 0;
        unsigned char* iconPixels = stbi_load(iconPath.c_str(), &iconW, &iconH,
                                             &iconChannels, 4);
        if (iconPixels != nullptr && iconW > 0 && iconH > 0) {
            SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(
                iconPixels, iconW, iconH, 32, iconW * 4, 0x000000FFu, 0x0000FF00u,
                0x00FF0000u, 0xFF000000u);
            if (icon != nullptr) {
                SDL_SetWindowIcon(m_window, icon);
                SDL_FreeSurface(icon);
            }
            stbi_image_free(iconPixels);
        } else {
            GE_WARNF("platform", ErrorCode::ResourceLoadFailed,
                     "Failed to load window icon: %s", iconPath.c_str());
        }
    }

    if (desc.hidden) SDL_HideWindow(m_window); // belt & braces: never visible even momentarily
    m_width = windowW;
    m_height = windowH;
    m_vulkan = desc.useVulkan && !desc.createGLContext;

    if (m_vulkan) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
        int drawableW = 0;
        int drawableH = 0;
        SDL_Vulkan_GetDrawableSize(m_window, &drawableW, &drawableH);
        if (drawableW > 0 && drawableH > 0) {
            m_width = drawableW;
            m_height = drawableH;
        }
#endif
        GE_INFOF("platform", ErrorCode::Ok, "Vulkan-capable window created (dpi=%.2fx, drawable=%dx%d)",
                 dpiScale, m_width, m_height);
    }

    if (desc.createGLContext) {
        m_glContext = SDL_GL_CreateContext(m_window);
        if (m_glContext == nullptr) {
            GE_ERRORF("platform", ErrorCode::GLContextFailed, "SDL_GL_CreateContext failed: %s",
                      SDL_GetError());
            SDL_DestroyWindow(m_window);
            m_window = nullptr;
            return false;
        }
        SDL_GL_MakeCurrent(m_window, static_cast<SDL_GLContext>(m_glContext));
        SDL_GL_SetSwapInterval(desc.vsync ? 1 : 0);
        int drawableW = 0;
        int drawableH = 0;
        SDL_GL_GetDrawableSize(m_window, &drawableW, &drawableH);
        if (drawableW > 0 && drawableH > 0) {
            m_width = drawableW;
            m_height = drawableH;
        }
        const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        GE_INFOF("platform", ErrorCode::Ok,
                 "OpenGL context created: %s | %s (dpi=%.2fx, drawable=%dx%d)",
                 version != nullptr ? version : "?", renderer != nullptr ? renderer : "?",
                 dpiScale, m_width, m_height);
    }
    m_shouldClose = false;
    return true;
}

void Window::Destroy() {
    if (m_glContext != nullptr) {
        SDL_GL_DeleteContext(static_cast<SDL_GLContext>(m_glContext));
        m_glContext = nullptr;
    }
    if (m_window != nullptr) {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }
    m_vulkan = false;
}

void Window::PollEvents() {
    if (m_window == nullptr) return;
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
        if (m_eventHook) m_eventHook(event);
        Input::Get().ProcessSdlEvent(event);
        if (event.type == SDL_QUIT) {
            m_shouldClose = true;
        } else if (event.type == SDL_WINDOWEVENT) {
            if (event.window.event == SDL_WINDOWEVENT_RESIZED ||
                event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                int w = event.window.data1;
                int h = event.window.data2;
                if (m_glContext != nullptr) {
                    int dw = 0;
                    int dh = 0;
                    SDL_GL_GetDrawableSize(m_window, &dw, &dh);
                    if (dw > 0 && dh > 0) {
                        w = dw;
                        h = dh;
                    }
                }
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
                else if (m_vulkan) {
                    int dw = 0;
                    int dh = 0;
                    SDL_Vulkan_GetDrawableSize(m_window, &dw, &dh);
                    if (dw > 0 && dh > 0) {
                        w = dw;
                        h = dh;
                    }
                }
#endif
                m_width = w;
                m_height = h;
            } else if (event.window.event == SDL_WINDOWEVENT_CLOSE) {
                m_shouldClose = true;
            } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                // Alt-tab / clicking another window: key-up events are delivered elsewhere, so
                // drop held state or a held movement key stays "down" forever (stuck player).
                Input::Get().ReleaseHeld();
            }
        }
    }
}

void Window::SwapBuffers() {
    if (m_window != nullptr && m_glContext != nullptr) {
        SDL_GL_SwapWindow(m_window);
    }
    // Vulkan presentation is handled by VulkanRenderer (VulkanContext::EndFrame).
}

void* Window::NativeHandle() const { return m_window; }

void Window::SetTitle(const std::string& title) {
    if (m_window != nullptr) SDL_SetWindowTitle(m_window, title.c_str());
}

void Window::SetVSync(bool enabled) {
    if (m_glContext != nullptr) SDL_GL_SetSwapInterval(enabled ? 1 : 0);
    else if (m_vulkan) VulkanContext::Get().SetVsync(enabled);
}

} // namespace ge
