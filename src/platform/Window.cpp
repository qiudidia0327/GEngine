#include "platform/Window.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Input.h"

#include <SDL.h>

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

    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            GE_ERRORF("platform", ErrorCode::WindowInitFailed, "SDL_InitSubSystem(VIDEO) failed: %s",
                      SDL_GetError());
            return false;
        }
    }

    Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI;
    if (desc.resizable) flags |= SDL_WINDOW_RESIZABLE;
    if (desc.createGLContext) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        flags |= SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN;
    }

    m_window = SDL_CreateWindow(desc.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                desc.width, desc.height, flags);
    if (m_window == nullptr) {
        GE_ERRORF("platform", ErrorCode::WindowInitFailed, "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    m_width = desc.width;
    m_height = desc.height;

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
        const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        GE_INFOF("platform", ErrorCode::Ok, "OpenGL context created: %s | %s",
                 version != nullptr ? version : "?", renderer != nullptr ? renderer : "?");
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
                m_width = event.window.data1;
                m_height = event.window.data2;
            } else if (event.window.event == SDL_WINDOWEVENT_CLOSE) {
                m_shouldClose = true;
            }
        }
    }
}

void Window::SwapBuffers() {
    if (m_window != nullptr) {
        SDL_GL_SwapWindow(m_window);
    }
}

void* Window::NativeHandle() const { return m_window; }

void Window::SetTitle(const std::string& title) {
    if (m_window != nullptr) SDL_SetWindowTitle(m_window, title.c_str());
}

void Window::SetVSync(bool enabled) {
    if (m_glContext != nullptr) SDL_GL_SetSwapInterval(enabled ? 1 : 0);
}

} // namespace ge
