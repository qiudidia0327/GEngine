#include "platform/Input.h"

#include <SDL.h>

#include <cstdlib>
#include <string>

namespace ge {

Input& Input::Get() {
    static Input instance;
    return instance;
}

void Input::BeginFrame() {
    for (auto& k : m_keys) {
        k.pressed = false;
        k.released = false;
    }
    for (auto& b : m_mouse) {
        b.pressed = false;
        b.released = false;
    }
    m_wheel = 0.0f;
    m_text.clear();
    m_mouseDelta = Vec2{};
}

void Input::Reset() {
    if (m_mouseCaptured) {
        m_mouseCaptured = false;
        SDL_SetRelativeMouseMode(SDL_FALSE);
    }
    for (auto& k : m_keys) k = ButtonState{};
    for (auto& b : m_mouse) b = ButtonState{};
    m_mousePos = Vec2{};
    m_mouseDelta = Vec2{};
    m_wheel = 0.0f;
    m_text.clear();
    m_hasLastPos = false;
}

void Input::ReleaseHeld() {
    for (auto& k : m_keys) k.down = false;
    for (auto& b : m_mouse) b.down = false;
}

void Input::OnKeyDown(Key key) {
    const auto idx = static_cast<size_t>(key);
    if (idx >= m_keys.size()) return;
    ButtonState& s = m_keys[idx];
    if (!s.down) s.pressed = true;
    s.down = true;
}

void Input::OnKeyUp(Key key) {
    const auto idx = static_cast<size_t>(key);
    if (idx >= m_keys.size()) return;
    ButtonState& s = m_keys[idx];
    s.down = false;
    s.released = true;
}

void Input::OnMouseButton(MouseButton button, bool down) {
    const auto idx = static_cast<size_t>(button);
    if (idx >= m_mouse.size()) return;
    ButtonState& s = m_mouse[idx];
    if (down) {
        if (!s.down) s.pressed = true;
        s.down = true;
    } else {
        s.down = false;
        s.released = true;
    }
}

void Input::OnMouseMove(float x, float y) {
    const Vec2 newPos{x, y};
    if (m_hasLastPos) {
        m_mouseDelta = newPos - m_mousePos;
    } else {
        m_mouseDelta = Vec2{};
        m_hasLastPos = true;
    }
    m_mousePos = newPos;
}

void Input::SetMouseCaptured(bool captured) {
    if (m_mouseCaptured == captured) return;
    m_mouseCaptured = captured;
    m_hasLastPos = false;
    // SDL relative mode: safe no-op when no window/context exists (e.g. headless tests).
    SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE);
}

void Input::OnMouseWheel(float delta) { m_wheel += delta; }

void Input::OnTextInput(unsigned int codepoint) {
    // UTF-8 encode
    if (codepoint < 0x80) {
        m_text.push_back(static_cast<char>(codepoint));
    } else if (codepoint < 0x800) {
        m_text.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
        m_text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint < 0x10000) {
        m_text.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
        m_text.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        m_text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
        m_text.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
        m_text.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
        m_text.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        m_text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
}

void Input::OnTextInputUtf8(const char* text) {
    if (text == nullptr) return;
    const unsigned char* s = reinterpret_cast<const unsigned char*>(text);
    while (*s != 0) {
        const unsigned char c = *s;
        unsigned int cp = 0;
        int len = 1;
        if (c < 0x80) {
            cp = c;
            len = 1;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            len = 4;
        } else {
            ++s; // stray continuation/invalid lead byte: skip and resync
            continue;
        }
        int k = 1;
        for (; k < len; ++k) {
            if (s[k] == 0 || (s[k] & 0xC0) != 0x80) break; // truncated or malformed sequence
            cp = (cp << 6) | (s[k] & 0x3F);
        }
        if (k == len) {
            if (cp != 0) OnTextInput(cp);
            s += len;
        } else {
            ++s; // skip the bad lead byte and retry from the next byte
        }
    }
}

bool Input::KeyDown(Key key) const {
    const auto idx = static_cast<size_t>(key);
    return idx < m_keys.size() && m_keys[idx].down;
}
bool Input::KeyPressed(Key key) const {
    const auto idx = static_cast<size_t>(key);
    return idx < m_keys.size() && m_keys[idx].pressed;
}
bool Input::KeyReleased(Key key) const {
    const auto idx = static_cast<size_t>(key);
    return idx < m_keys.size() && m_keys[idx].released;
}
bool Input::MouseDown(MouseButton button) const {
    const auto idx = static_cast<size_t>(button);
    return idx < m_mouse.size() && m_mouse[idx].down;
}
bool Input::MousePressed(MouseButton button) const {
    const auto idx = static_cast<size_t>(button);
    return idx < m_mouse.size() && m_mouse[idx].pressed;
}
bool Input::MouseReleased(MouseButton button) const {
    const auto idx = static_cast<size_t>(button);
    return idx < m_mouse.size() && m_mouse[idx].released;
}

Key Input::FromScancode(int sdlScancode) {
    // SDL scancode values (SDL_scancode.h, stable across platforms).
    switch (sdlScancode) {
        case 4: return Key::A;   case 5: return Key::B;   case 6: return Key::C;
        case 7: return Key::D;   case 8: return Key::E;   case 9: return Key::F;
        case 10: return Key::G;  case 11: return Key::H;  case 12: return Key::I;
        case 13: return Key::J;  case 14: return Key::K;  case 15: return Key::L;
        case 16: return Key::M;  case 17: return Key::N;  case 18: return Key::O;
        case 19: return Key::P;  case 20: return Key::Q;  case 21: return Key::R;
        case 22: return Key::S;  case 23: return Key::T;  case 24: return Key::U;
        case 25: return Key::V;  case 26: return Key::W;  case 27: return Key::X;
        case 28: return Key::Y;  case 29: return Key::Z;
        case 30: return Key::Num1; case 31: return Key::Num2; case 32: return Key::Num3;
        case 33: return Key::Num4; case 34: return Key::Num5; case 35: return Key::Num6;
        case 36: return Key::Num7; case 37: return Key::Num8; case 38: return Key::Num9;
        case 39: return Key::Num0;
        case 40: return Key::Enter;     case 41: return Key::Escape;   case 42: return Key::Backspace;
        case 43: return Key::Tab;       case 44: return Key::Space;    case 45: return Key::Minus;
        case 46: return Key::Equals;    case 47: return Key::LeftBracket; case 48: return Key::RightBracket;
        case 49: return Key::Backslash; case 51: return Key::Semicolon; case 52: return Key::Apostrophe;
        case 53: return Key::Grave;     case 54: return Key::Comma;    case 55: return Key::Period;
        case 56: return Key::Slash;
        case 58: return Key::F1;  case 59: return Key::F2;  case 60: return Key::F3;  case 61: return Key::F4;
        case 62: return Key::F5;  case 63: return Key::F6;  case 64: return Key::F7;  case 65: return Key::F8;
        case 66: return Key::F9;  case 67: return Key::F10; case 68: return Key::F11; case 69: return Key::F12;
        case 73: return Key::Insert; case 74: return Key::Home; case 75: return Key::PageUp;
        case 76: return Key::Delete; case 77: return Key::End;  case 78: return Key::PageDown;
        case 79: return Key::Right;  case 80: return Key::Left; case 81: return Key::Down; case 82: return Key::Up;
        case 224: return Key::LeftCtrl;
        case 225: return Key::LeftShift;
        case 226: return Key::LeftAlt;
        case 228: return Key::RightCtrl;
        case 229: return Key::RightShift;
        case 230: return Key::RightAlt;
        default: return Key::Unknown;
    }
}

Key Input::KeyFromName(const std::string& rawName) {
    std::string name = rawName;
    for (char& c : name) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'A' && c <= 'Z') return static_cast<Key>(static_cast<int>(Key::A) + (c - 'A'));
        if (c >= '0' && c <= '9') return static_cast<Key>(static_cast<int>(Key::Num0) + (c - '0'));
    }
    if (name == "SPACE") return Key::Space;
    if (name == "ESCAPE" || name == "ESC") return Key::Escape;
    if (name == "ENTER" || name == "RETURN") return Key::Enter;
    if (name == "TAB") return Key::Tab;
    if (name == "BACKSPACE") return Key::Backspace;
    if (name == "DELETE") return Key::Delete;
    if (name == "INSERT") return Key::Insert;
    if (name == "UP") return Key::Up;
    if (name == "DOWN") return Key::Down;
    if (name == "LEFT") return Key::Left;
    if (name == "RIGHT") return Key::Right;
    if (name == "HOME") return Key::Home;
    if (name == "END") return Key::End;
    if (name == "PAGEUP") return Key::PageUp;
    if (name == "PAGEDOWN") return Key::PageDown;
    if (name == "SHIFT" || name == "LEFTSHIFT") return Key::LeftShift;
    if (name == "RIGHTSHIFT") return Key::RightShift;
    if (name == "CTRL" || name == "LEFTCTRL" || name == "CONTROL") return Key::LeftCtrl;
    if (name == "RIGHTCTRL") return Key::RightCtrl;
    if (name == "ALT" || name == "LEFTALT") return Key::LeftAlt;
    if (name == "RIGHTALT") return Key::RightAlt;
    if (name == "COMMA") return Key::Comma;
    if (name == "PERIOD") return Key::Period;
    if (name == "SLASH") return Key::Slash;
    if (name == "MINUS") return Key::Minus;
    if (name == "EQUALS") return Key::Equals;
    if (name == "LEFTBRACKET" || name == "LBRACKET" || name == "[") return Key::LeftBracket;
    if (name == "RIGHTBRACKET" || name == "RBRACKET" || name == "]") return Key::RightBracket;
    if (name == "BACKSLASH" || name == "\\") return Key::Backslash;
    if (name == "SEMICOLON" || name == ";") return Key::Semicolon;
    if (name == "APOSTROPHE" || name == "QUOTE" || name == "'") return Key::Apostrophe;
    if (name == "GRAVE" || name == "BACKTICK" || name == "`") return Key::Grave;
    if (name.size() >= 2 && name[0] == 'F') {
        const int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 12) return static_cast<Key>(static_cast<int>(Key::F1) + (n - 1));
    }
    return Key::Unknown;
}

MouseButton Input::MouseButtonFromName(const std::string& rawName) {
    std::string name = rawName;
    for (char& c : name) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    if (name == "RIGHT") return MouseButton::Right;
    if (name == "MIDDLE") return MouseButton::Middle;
    return MouseButton::Left;
}

void Input::ProcessSdlEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_KEYDOWN: {
            if (event.key.repeat == 0) {
                OnKeyDown(FromScancode(event.key.keysym.scancode));
            }
            break;
        }
        case SDL_KEYUP: {
            OnKeyUp(FromScancode(event.key.keysym.scancode));
            break;
        }
        case SDL_MOUSEMOTION: {
            if (m_mouseCaptured) {
                // Captured: cursor stays put, motion arrives as relative deltas.
                m_mousePos = Vec2{static_cast<float>(event.motion.x),
                                  static_cast<float>(event.motion.y)};
                m_mouseDelta.x += static_cast<float>(event.motion.xrel);
                m_mouseDelta.y += static_cast<float>(event.motion.yrel);
            } else {
                OnMouseMove(static_cast<float>(event.motion.x), static_cast<float>(event.motion.y));
            }
            break;
        }
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            MouseButton btn = MouseButton::Left;
            if (event.button.button == SDL_BUTTON_RIGHT) btn = MouseButton::Right;
            else if (event.button.button == SDL_BUTTON_MIDDLE) btn = MouseButton::Middle;
            else if (event.button.button != SDL_BUTTON_LEFT) break;
            OnMouseButton(btn, event.type == SDL_MOUSEBUTTONDOWN);
            break;
        }
        case SDL_MOUSEWHEEL: {
            OnMouseWheel(static_cast<float>(event.wheel.y));
            break;
        }
        case SDL_TEXTINPUT: {
            // SDL may deliver several UTF-8 codepoints in one event (IME commit / paste).
            OnTextInputUtf8(event.text.text);
            break;
        }
        default: break;
    }
}

} // namespace ge
