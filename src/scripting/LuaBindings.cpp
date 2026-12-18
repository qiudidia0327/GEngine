#include "scripting/LuaVMInternal.h"

#include "audio/AudioSystem.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <tuple>

namespace ge {

namespace {

std::string Upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

Key ParseKeyName(const std::string& rawName) {
    const std::string name = Upper(rawName);
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'A' && c <= 'Z') {
            return static_cast<Key>(static_cast<int>(Key::A) + (c - 'A'));
        }
        if (c >= '0' && c <= '9') {
            return static_cast<Key>(static_cast<int>(Key::Num0) + (c - '0'));
        }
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
    if (name == "CTRL" || name == "LEFTCTRL" || name == "CONTROL") return Key::LeftCtrl;
    if (name == "ALT" || name == "LEFTALT") return Key::LeftAlt;
    if (name == "COMMA") return Key::Comma;
    if (name == "PERIOD") return Key::Period;
    if (name == "SLASH") return Key::Slash;
    if (name == "MINUS") return Key::Minus;
    if (name == "EQUALS") return Key::Equals;
    if (name.size() >= 2 && name[0] == 'F') {
        const int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 12) {
            return static_cast<Key>(static_cast<int>(Key::F1) + (n - 1));
        }
    }
    return Key::Unknown;
}

MouseButton ParseMouseButton(const std::string& rawName) {
    const std::string name = Upper(rawName);
    if (name == "RIGHT") return MouseButton::Right;
    if (name == "MIDDLE") return MouseButton::Middle;
    return MouseButton::Left;
}

void AddApi(const char* name, const char* category, const char* signature, const char* description,
            std::vector<std::string> params, const char* returns, bool deprecated = false,
            const char* deprecation = "") {
    LuaApiFunction fn;
    fn.name = name;
    fn.category = category;
    fn.signature = signature;
    fn.description = description;
    fn.params = std::move(params);
    fn.returns = returns;
    fn.deprecated = deprecated;
    fn.deprecation = deprecation;
    LuaApiRegistry::Get().Add(std::move(fn));
}

void RegisterApiMetadata() {
    // ---- core ----
    AddApi("ge.log", "core", "ge.log(msg)", "Log an info message to the engine console/log.",
           {"msg: string"}, "");
    AddApi("ge.warn", "core", "ge.warn(msg)", "Log a warning message.", {"msg: string"}, "");
    AddApi("ge.error", "core", "ge.error(msg)", "Log an error message.", {"msg: string"}, "");
    AddApi("ge.version", "core", "ge.version()", "Returns the engine version string.", {},
           "string");

    // ---- time ----
    AddApi("ge.delta_time", "time", "ge.delta_time()", "Frame delta time in seconds.", {},
           "number");
    AddApi("ge.elapsed_time", "time", "ge.elapsed_time()", "Seconds elapsed since the scene started.",
           {}, "number");

    // ---- scene ----
    AddApi("ge.create_node", "scene", "ge.create_node(name, parent?)",
           "Creates a new node in the current scene, optionally parented to `parent`.",
           {"name: string", "parent?: Node"}, "Node");
    AddApi("ge.destroy_node", "scene", "ge.destroy_node(node)",
           "Schedules a node (and its children) for destruction at the end of the frame.",
           {"node: Node"}, "boolean");
    AddApi("ge.find_node", "scene", "ge.find_node(name)",
           "Finds the first descendant node with the given name (nil if not found).",
           {"name: string"}, "Node|nil");
    AddApi("ge.get_root", "scene", "ge.get_root()", "Returns the scene root node.", {}, "Node");
    AddApi("ge.node_count", "scene", "ge.node_count()", "Returns the total node count in the scene.",
           {}, "integer");

    // ---- node ----
    AddApi("Node:name", "node", "node:name()", "Returns the node name.", {}, "string");
    AddApi("Node:set_name", "node", "node:set_name(name)", "Renames the node.", {"name: string"},
           "");
    AddApi("Node:uid", "node", "node:uid()", "Returns the node UUID string.", {}, "string");
    AddApi("Node:position", "node", "node:position()",
           "Returns the local position components (x, y, z).", {}, "number, number, number");
    AddApi("Node:set_position", "node", "node:set_position(x, y, z?)",
           "Sets the local position (z is optional).", {"x: number", "y: number", "z?: number"}, "");
    AddApi("Node:rotation", "node", "node:rotation()",
           "Returns the local Euler rotation in degrees (x, y, z).", {},
           "number, number, number");
    AddApi("Node:set_rotation", "node", "node:set_rotation(rx, ry, rz?)",
           "Sets the local Euler rotation in degrees (rz is optional).",
           {"rx: number", "ry: number", "rz?: number"}, "");
    AddApi("Node:scale", "node", "node:scale()", "Returns the local scale components (x, y, z).",
           {}, "number, number, number");
    AddApi("Node:set_scale", "node", "node:set_scale(sx, sy, sz?)",
           "Sets the local scale (sz is optional).", {"sx: number", "sy: number", "sz?: number"},
           "");
    AddApi("Node:active", "node", "node:active()", "Returns whether the node is active.", {},
           "boolean");
    AddApi("Node:set_active", "node", "node:set_active(active)", "Activates or deactivates the node.",
           {"active: boolean"}, "");
    AddApi("Node:find_child", "node", "node:find_child(name)",
           "Finds a descendant child by name (nil if not found).", {"name: string"}, "Node|nil");
    AddApi("Node:add_child", "node", "node:add_child(child)",
           "Reparents an existing scene node under this node.", {"child: Node"}, "boolean");
    AddApi("Node:remove_child", "node", "node:remove_child(child)",
           "Detaches and destroys a direct child node.", {"child: Node"}, "boolean");
    AddApi("Node:is_active_in_hierarchy", "node", "node:is_active_in_hierarchy()",
           "Whether the node and all its ancestors are active.", {}, "boolean");

    // ---- input ----
    AddApi("ge.is_key_down", "input", "ge.is_key_down(keyName)",
           "Whether a key is currently held (e.g. \"W\", \"Space\", \"Shift\").",
           {"keyName: string"}, "boolean");
    AddApi("ge.is_key_pressed", "input", "ge.is_key_pressed(keyName)",
           "Whether a key was pressed this frame.", {"keyName: string"}, "boolean");
    AddApi("ge.is_key_released", "input", "ge.is_key_released(keyName)",
           "Whether a key was released this frame.", {"keyName: string"}, "boolean");
    AddApi("ge.isKeyDown", "input", "ge.isKeyDown(keyName)", "Deprecated alias of ge.is_key_down.",
           {"keyName: string"}, "boolean", true,
           "ge.isKeyDown is deprecated; use ge.is_key_down instead");
    AddApi("ge.mouse_position", "input", "ge.mouse_position()",
           "Returns the mouse position in window pixels (x, y).", {}, "number, number");
    AddApi("ge.is_mouse_down", "input", "ge.is_mouse_down(button?)",
           "Whether a mouse button is held (\"left\", \"right\", \"middle\"; default left).",
           {"button?: string"}, "boolean");

    // ---- audio ----
    AddApi("ge.play_sound", "audio", "ge.play_sound(path, loop?, volume?)",
           "Loads and plays an audio file (.ogg/.wav); returns a sound handle (0 on failure).",
           {"path: string", "loop?: boolean", "volume?: number"}, "integer");
    AddApi("ge.stop_sound", "audio", "ge.stop_sound(handle)", "Stops a playing sound by handle.",
           {"handle: integer"}, "");
    AddApi("ge.stop_all_sounds", "audio", "ge.stop_all_sounds()", "Stops all playing sounds.", {},
           "");
}

} // namespace

void RegisterLuaBindings(LuaVM& vm) {
    RegisterApiMetadata();
    LuaVM::Impl& impl = *vm.GetImpl();
    sol::state& L = impl.lua;
    sol::table ge = impl.geTable;

    // ---- Node usertype ----
    L.new_usertype<Node>(
        "Node", sol::no_constructor,
        "name", [](Node* n) { return n->Name(); },
        "set_name", [](Node* n, const std::string& name) { n->SetName(name); },
        "uid", [](Node* n) { return n->Id().ToString(); },
        "position",
        [](Node* n) {
            const Vec3 p = n->Position();
            return std::make_tuple(p.x, p.y, p.z);
        },
        "set_position",
        [](Node* n, float x, float y, sol::optional<float> z) {
            Vec3 p = n->Position();
            p.x = x;
            p.y = y;
            if (z) p.z = *z;
            n->SetPosition(p);
        },
        "rotation",
        [](Node* n) {
            const Vec3 r = n->RotationEuler();
            return std::make_tuple(r.x, r.y, r.z);
        },
        "set_rotation",
        [](Node* n, float rx, float ry, sol::optional<float> rz) {
            Vec3 r = n->RotationEuler();
            r.x = rx;
            r.y = ry;
            if (rz) r.z = *rz;
            n->SetRotationEuler(r);
        },
        "scale",
        [](Node* n) {
            const Vec3 s = n->Scale();
            return std::make_tuple(s.x, s.y, s.z);
        },
        "set_scale",
        [](Node* n, float sx, float sy, sol::optional<float> sz) {
            Vec3 s = n->Scale();
            s.x = sx;
            s.y = sy;
            if (sz) s.z = *sz;
            n->SetScale(s);
        },
        "active", [](Node* n) { return n->IsActiveSelf(); },
        "set_active", [](Node* n, bool active) { n->SetActive(active); },
        "find_child", [](Node* n, const std::string& name) -> Node* { return n->FindDescendant(name); },
        "add_child",
        [](Node* n, Node* child) -> bool {
            if (n == nullptr || child == nullptr || child == n) return false;
            if (child->Parent() == nullptr) return false; // must be attached to a scene tree
            if (child->IsAncestorOf(n)) return false;
            if (child->Parent() == n) return true;
            std::unique_ptr<Node> owned = child->Parent()->DetachChild(child);
            if (!owned) return false;
            return n->AddChild(std::move(owned)) != nullptr;
        },
        "remove_child", [](Node* n, Node* child) -> bool { return n != nullptr && child != nullptr && n->RemoveChild(child); },
        "is_active_in_hierarchy", [](Node* n) { return n->IsActiveInHierarchy(); });

    // ---- ge core ----
    ge.set_function("log", [](const std::string& msg) { GE_INFO("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("warn", [](const std::string& msg) { GE_WARN("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("error", [](const std::string& msg) { GE_ERROR("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("version", []() { return std::string("0.1.0"); });

    // ---- time ----
    ge.set_function("delta_time", [&vm]() { return vm.LastDeltaTime(); });
    ge.set_function("elapsed_time", [&vm]() { return vm.ElapsedTime(); });

    // ---- scene ----
    ge.set_function("get_root", [&vm]() -> Node* {
        Scene* scene = vm.GetScene();
        return scene != nullptr ? scene->Root() : nullptr;
    });
    ge.set_function("create_node", [&vm](const std::string& name, sol::optional<Node*> parent) -> Node* {
        Scene* scene = vm.GetScene();
        if (scene == nullptr) {
            GE_WARN("lua", ErrorCode::SceneParseFailed, "ge.create_node called with no active scene");
            return nullptr;
        }
        Node* parentNode = parent ? *parent : scene->Root();
        if (parentNode == nullptr || parentNode->GetScene() != scene) {
            GE_WARN("lua", ErrorCode::InvalidArgument,
                    "ge.create_node: parent does not belong to the active scene");
            return nullptr;
        }
        return scene->CreateNode(name, parentNode);
    });
    ge.set_function("destroy_node", [&vm](Node* node) -> bool {
        Scene* scene = vm.GetScene();
        if (scene == nullptr || node == nullptr) return false;
        return scene->DestroyNode(node);
    });
    ge.set_function("find_node", [&vm](const std::string& name) -> Node* {
        Scene* scene = vm.GetScene();
        return scene != nullptr ? scene->FindNodeByName(name) : nullptr;
    });
    ge.set_function("node_count", [&vm]() -> int {
        Scene* scene = vm.GetScene();
        return scene != nullptr ? static_cast<int>(scene->NodeCount()) : 0;
    });

    // ---- input ----
    ge.set_function("is_key_down", [](const std::string& keyName) -> bool {
        const Key key = ParseKeyName(keyName);
        if (key == Key::Unknown) {
            GE_WARNF("lua", ErrorCode::InvalidArgument, "Unknown key name '%s'", keyName.c_str());
            return false;
        }
        return Input::Get().KeyDown(key);
    });
    ge.set_function("is_key_pressed", [](const std::string& keyName) -> bool {
        const Key key = ParseKeyName(keyName);
        if (key == Key::Unknown) {
            GE_WARNF("lua", ErrorCode::InvalidArgument, "Unknown key name '%s'", keyName.c_str());
            return false;
        }
        return Input::Get().KeyPressed(key);
    });
    ge.set_function("is_key_released", [](const std::string& keyName) -> bool {
        const Key key = ParseKeyName(keyName);
        if (key == Key::Unknown) {
            GE_WARNF("lua", ErrorCode::InvalidArgument, "Unknown key name '%s'", keyName.c_str());
            return false;
        }
        return Input::Get().KeyReleased(key);
    });
    // Deprecated alias: kept for one minor version and warns when called.
    ge.set_function("isKeyDown", [](const std::string& keyName) -> bool {
        GE_WARN("lua", ErrorCode::Ok,
                "ge.isKeyDown is deprecated; use ge.is_key_down instead");
        const Key key = ParseKeyName(keyName);
        if (key == Key::Unknown) {
            GE_WARNF("lua", ErrorCode::InvalidArgument, "Unknown key name '%s'", keyName.c_str());
            return false;
        }
        return Input::Get().KeyDown(key);
    });
    ge.set_function("mouse_position", []() {
        const Vec2 p = Input::Get().MousePosition();
        return std::make_tuple(p.x, p.y);
    });
    ge.set_function("is_mouse_down", [](sol::optional<std::string> button) -> bool {
        const std::string name = button ? *button : std::string("left");
        return Input::Get().MouseDown(ParseMouseButton(name));
    });

    // ---- audio ----
    ge.set_function("play_sound",
                    [](const std::string& path, sol::optional<bool> loop,
                       sol::optional<double> volume) -> int64_t {
                        AudioSystem& audio = AudioSystem::Get();
                        if (!audio.IsInitialized()) {
                            GE_WARN("lua", ErrorCode::AudioInitFailed,
                                    "ge.play_sound called but AudioSystem is not initialized");
                            return 0;
                        }
                        ResourceHandle<AudioData> clip = ResourceManager::Get().Load<AudioData>(path);
                        if (!clip.IsValid()) return 0;
                        const uint64_t handle =
                            audio.Play(*clip.Get(), loop ? *loop : false,
                                       volume ? static_cast<float>(*volume) : 1.0f);
                        return static_cast<int64_t>(handle);
                    });
    ge.set_function("stop_sound", [](int64_t handle) {
        if (handle > 0) AudioSystem::Get().Stop(static_cast<uint64_t>(handle));
    });
    ge.set_function("stop_all_sounds", []() { AudioSystem::Get().StopAll(); });
}

} // namespace ge
