#include "render/GLRenderer.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/ImageWrite.h"

#define GL_GLEXT_PROTOTYPES
#include "platform/GLHeaders.h"

#include <cstdio>
#include <vector>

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

void GLRenderer::SetFrameCapture(bool enabled, const std::string& dir, int everyFrames,
                                 int startFrame) {
    m_captureEnabled = enabled && !dir.empty();
    m_captureDir = dir;
    m_captureEvery = everyFrames < 1 ? 1 : everyFrames;
    m_captureStart = startFrame < 0 ? 0 : startFrame;
    m_captureFrame = 0;
    if (m_captureEnabled) {
        fs::CreateDirectories(m_captureDir);
        GE_INFOF("render", ErrorCode::Ok, "GL frame capture enabled -> %s (every=%d start=%d)",
                 m_captureDir.c_str(), m_captureEvery, m_captureStart);
    }
}

void GLRenderer::EndFrame() {
    if (m_captureEnabled && m_window != nullptr && m_width > 0 && m_height > 0) {
        const int frame = m_captureFrame;
        if (frame >= m_captureStart && ((frame - m_captureStart) % m_captureEvery) == 0) {
            std::vector<unsigned char> pixels(static_cast<size_t>(m_width) * m_height * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadBuffer(GL_BACK);
            glReadPixels(0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            char name[64];
            std::snprintf(name, sizeof(name), "frame_%05d.png", frame);
            const std::string path = fs::JoinPath(m_captureDir, name);
            if (!WritePngRGBA(path, m_width, m_height, pixels.data(), true)) {
                GE_WARNF("render", ErrorCode::Unknown, "Failed to write capture frame '%s'",
                         path.c_str());
            }
        }
    }
    ++m_captureFrame;
    if (m_window != nullptr) m_window->SwapBuffers();
}

} // namespace ge