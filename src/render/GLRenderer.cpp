#include "render/GLRenderer.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"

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

bool GLRenderer::Init(Window* window) {
    m_window = window;
    if (window == nullptr || !window->HasGL()) {
        GE_ERROR("render", ErrorCode::GLContextFailed, "GLRenderer requires a window with a GL context");
        return false;
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    return true;
}

void GLRenderer::Shutdown() { m_window = nullptr; }

void GLRenderer::BeginFrame(int fbWidth, int fbHeight) {
    m_width = fbWidth;
    m_height = fbHeight;
    if (m_window != nullptr && m_window->HasGL()) {
        glViewport(0, 0, fbWidth, fbHeight);
    }
}

void GLRenderer::SetClearColor(float r, float g, float b, float a) {
    m_clear[0] = r;
    m_clear[1] = g;
    m_clear[2] = b;
    m_clear[3] = a;
}

void GLRenderer::Clear() { glClearColor(m_clear[0], m_clear[1], m_clear[2], m_clear[3]); glClear(GL_COLOR_BUFFER_BIT); }

void GLRenderer::EndFrame() {
    if (m_window != nullptr) m_window->SwapBuffers();
}

} // namespace ge
