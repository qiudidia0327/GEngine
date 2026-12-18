#pragma once

#include <string>

struct SDL_Window;

namespace ge {

struct WindowDesc {
    std::string title = "GEngine Editor";
    int width = 1280;
    int height = 720;
    bool resizable = true;
    bool vsync = true;
    bool createGLContext = true; // OpenGL 3.3 Core context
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
    void* NativeHandle() const;   // SDL_Window*
    void* GLContext() const { return m_glContext; }
    bool HasGL() const { return m_glContext != nullptr; }

    void SetTitle(const std::string& title);
    void SetVSync(bool enabled);

private:
    SDL_Window* m_window = nullptr;
    void* m_glContext = nullptr;
    bool m_shouldClose = false;
    int m_width = 0;
    int m_height = 0;
};

} // namespace ge
