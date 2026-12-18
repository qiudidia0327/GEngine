#pragma once

#include "math/Math.h"

#include <array>
#include <cstdint>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace ge {

enum class Key : int {
    Unknown = 0,
    A = 1, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Escape, Enter, Tab, Backspace, Delete, Insert,
    Space, Minus, Equals, LeftBracket, RightBracket, Backslash,
    Semicolon, Apostrophe, Grave, Comma, Period, Slash,
    Left, Right, Up, Down, Home, End, PageUp, PageDown,
    LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Count
};

enum class MouseButton : int {
    Left = 0,
    Right = 1,
    Middle = 2,
    Count
};

// Unified input state with three states per key/button: down (held), pressed (this frame), released (this frame).
class Input {
public:
    static Input& Get();

    // Call at the start of each frame: clears transient pressed/released state and resets wheel/delta.
    void BeginFrame();
    void Reset();

    // Feed events (Window polls SDL events and forwards here; tests may inject directly).
    void OnKeyDown(Key key);
    void OnKeyUp(Key key);
    void OnMouseButton(MouseButton button, bool down);
    void OnMouseMove(float x, float y);
    void OnMouseWheel(float delta);
    void OnTextInput(unsigned int codepoint);

    bool KeyDown(Key key) const;
    bool KeyPressed(Key key) const;
    bool KeyReleased(Key key) const;

    bool MouseDown(MouseButton button) const;
    bool MousePressed(MouseButton button) const;
    bool MouseReleased(MouseButton button) const;
    Vec2 MousePosition() const { return m_mousePos; }
    Vec2 MouseDelta() const { return m_mouseDelta; }
    float MouseWheel() const { return m_wheel; }
    const std::string& TextInput() const { return m_text; }

    // Bridge from raw SDL event (implemented in Input.cpp; only compiled with SDL).
    void ProcessSdlEvent(const SDL_Event& event);

    static Key FromScancode(int sdlScancode);

private:
    Input() = default;
    struct ButtonState {
        bool down = false;
        bool pressed = false;
        bool released = false;
    };
    std::array<ButtonState, static_cast<size_t>(Key::Count)> m_keys{};
    std::array<ButtonState, static_cast<size_t>(MouseButton::Count)> m_mouse{};
    Vec2 m_mousePos{};
    Vec2 m_mouseDelta{};
    float m_wheel = 0.0f;
    std::string m_text;
    bool m_hasLastPos = false;
};

} // namespace ge
