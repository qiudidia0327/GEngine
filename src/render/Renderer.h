#pragma once

#include "platform/Window.h"

#include <string>

namespace ge {

// Abstract renderer. Headless tests use NullRenderer; the editor uses GLRenderer.
class IRenderer {
public:
    virtual ~IRenderer() = default;
    virtual bool Init(Window* window) = 0;
    virtual void Shutdown() = 0;
    virtual void BeginFrame(int fbWidth, int fbHeight) = 0;
    virtual void SetClearColor(float r, float g, float b, float a) = 0;
    virtual void Clear() = 0;
    virtual void EndFrame() = 0;
    virtual const char* Name() const = 0;
    virtual bool IsNull() const { return false; }

    // Optional frame capture (--offscreen --capture-dir): when enabled, every `everyFrames`-th
    // frame starting at `startFrame` is read back from the GPU and saved as
    // <dir>/frame_NNNNN.png. Renderers that do not support capture keep the default no-op.
    virtual void SetFrameCapture(bool enabled, const std::string& dir, int everyFrames,
                                 int startFrame) {
        (void)enabled;
        (void)dir;
        (void)everyFrames;
        (void)startFrame;
    }
};

} // namespace ge
