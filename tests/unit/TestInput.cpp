#include "GE_Test.h"

#include "platform/Input.h"

#include <string>

using namespace ge;

GE_TEST(input, key_three_states) {
    Input& in = Input::Get();
    in.Reset();
    in.BeginFrame();

    in.OnKeyDown(Key::W);
    GE_CHECK(in.KeyDown(Key::W));
    GE_CHECK(in.KeyPressed(Key::W));
    GE_CHECK_FALSE(in.KeyReleased(Key::W));
    GE_CHECK_FALSE(in.KeyDown(Key::A));

    // Next frame: still held, no longer "pressed".
    in.BeginFrame();
    GE_CHECK(in.KeyDown(Key::W));
    GE_CHECK_FALSE(in.KeyPressed(Key::W));
    GE_CHECK_FALSE(in.KeyReleased(Key::W));

    // Release: released flag for this frame, not down.
    in.OnKeyUp(Key::W);
    GE_CHECK_FALSE(in.KeyDown(Key::W));
    GE_CHECK(in.KeyReleased(Key::W));
    in.BeginFrame();
    GE_CHECK_FALSE(in.KeyReleased(Key::W));
    in.Reset();
}

GE_TEST(input, mouse_and_text) {
    Input& in = Input::Get();
    in.Reset();
    in.BeginFrame();
    in.OnMouseMove(10.0f, 20.0f);
    GE_CHECK_NEAR(in.MousePosition().x, 10.0f, 1e-6f);
    GE_CHECK_NEAR(in.MousePosition().y, 20.0f, 1e-6f);
    in.OnMouseMove(15.0f, 18.0f);
    GE_CHECK_NEAR(in.MouseDelta().x, 5.0f, 1e-6f);
    GE_CHECK_NEAR(in.MouseDelta().y, -2.0f, 1e-6f);

    in.OnMouseButton(MouseButton::Left, true);
    GE_CHECK(in.MouseDown(MouseButton::Left));
    GE_CHECK(in.MousePressed(MouseButton::Left));
    GE_CHECK_FALSE(in.MouseDown(MouseButton::Right));
    in.OnMouseButton(MouseButton::Left, false);
    GE_CHECK(in.MouseReleased(MouseButton::Left));

    in.OnMouseWheel(2.0f);
    GE_CHECK_NEAR(in.MouseWheel(), 2.0f, 1e-6f);
    in.BeginFrame();
    GE_CHECK_NEAR(in.MouseWheel(), 0.0f, 1e-6f);
    GE_CHECK_NEAR(in.MouseDelta().x, 0.0f, 1e-6f);

    in.OnTextInput('A');
    in.OnTextInput(0x4E2D); // 中
    GE_CHECK_EQ(in.TextInput(), std::string("A\xE4\xB8\xAD"));
    in.BeginFrame();
    GE_CHECK(in.TextInput().empty());
    in.Reset();
}

GE_TEST(input, key_names_cover_punctuation) {
    GE_CHECK(Input::KeyFromName("leftbracket") == Key::LeftBracket);
    GE_CHECK(Input::KeyFromName("[") == Key::LeftBracket);
    GE_CHECK(Input::KeyFromName("RightBracket") == Key::RightBracket);
    GE_CHECK(Input::KeyFromName("]") == Key::RightBracket);
    GE_CHECK(Input::KeyFromName("backslash") == Key::Backslash);
    GE_CHECK(Input::KeyFromName("semicolon") == Key::Semicolon);
    GE_CHECK(Input::KeyFromName(";") == Key::Semicolon);
    GE_CHECK(Input::KeyFromName("apostrophe") == Key::Apostrophe);
    GE_CHECK(Input::KeyFromName("grave") == Key::Grave);
    GE_CHECK(Input::KeyFromName("`") == Key::Grave);
    GE_CHECK(Input::KeyFromName("f12") == Key::F12);
    GE_CHECK(Input::KeyFromName("nope") == Key::Unknown);
}
