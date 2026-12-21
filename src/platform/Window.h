#pragma once

#include <functional>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace ge {

struct WindowDesc {
    std::string title = "GEngine Editor";
    int width = 1280;
    int height = 720;
    bool resizable = true;
    bool vsync = true;
    bool createGLContext = true; // OpenGL 3.3 Core context
    bool useVulkan = false;      // create a VK_KHR_surface-compatible window instead of a GL context
    // Create the window hidden (never shown, no taskbar entry, never takes focus). Used by
    // --offscreen rendering/capture so unattended runs never disturb the desktop.
    bool hidden = false;
};

// SDL2 window + OpenGL context wrapper. Never created in headless mode.
class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Creates the SDL window and (optionally) an OpenGL 3.3 core context.
    bool Create(const WindowDesc& desc);
    void Destroy();

    bool IsValid() const { return m_window != nullptr; }
    bool ShouldClose() const { return m_shouldClose; }
    void RequestClose() { m_shouldClose = true; }

    // Pumps SDL events into Input state.
    void PollEvents();
    // Pumps SDL events and discards them (e.g. for --smoke without window).
    void SwapBuffers();

    int Width() const { return m_width; }
    int Height() const { return m_height; }
    // Display DPI scale used when the window was created (1.0 = 96 dpi, 1.5 = 150% scaling).
    float DpiScale() const { return m_dpiScale; }
    void* NativeHandle() const;   // SDL_Window*
    void* GLContext() const { return m_glContext; }
    bool HasGL() const { return m_glContext != nullptr; }
    bool HasVulkan() const { return m_vulkan; }

    void SetTitle(const std::string& title);
    void SetVSync(bool enabled);

    // Optional hook invoked for every raw SDL event (used by the ImGui SDL2 backend).
    void SetEventHook(std::function<void(const SDL_Event&)> hook) { m_eventHook = std::move(hook); }

private:
    SDL_Window* m_window = nullptr;
    void* m_glContext = nullptr;
    bool m_vulkan = false;
    bool m_shouldClose = false;
    int m_width = 0;
    int m_height = 0;
    float m_dpiScale = 1.0f;
    std::function<void(const SDL_Event&)> m_eventHook;
};

} // namespace ge
