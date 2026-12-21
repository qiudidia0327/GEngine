#include "scripting/LuaVMInternal.h"

#include "audio/AudioSystem.h"
#include "components/Collider2D.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteAnimationComponent.h"
#include "components/SpriteComponent.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "log/Logger.h"
#include "physics/Physics2D.h"
#include "physics/Raycast3D.h"
#include "particles/ParticleSystem.h"
#include "platform/Input.h"
#include "render/HudDrawList.h"
#include "render/RuntimeTextFont.h"
#include "render/WorldDrawList.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Prefab.h"
#include "scene/Scene.h"
#include "scripting/LuaApiRegistry.h"

// GEngine 4.1 optional module bindings (each module exposes RegisterXxxBindings(ge, vm)).
#if __has_include("physics/Physics3DBindings.h")
#include "physics/Physics3DBindings.h"
#define GE_HAS_PHYSICS3D_BINDINGS 1
#endif
#if __has_include("animation/AnimationBindings.h")
#include "animation/AnimationBindings.h"
#define GE_HAS_ANIMATION_BINDINGS 1
#endif
#if __has_include("tilemap/TileMapBindings.h")
#include "tilemap/TileMapBindings.h"
#define GE_HAS_TILEMAP_BINDINGS 1
#endif
#if __has_include("gui/GuiBindings.h")
#include "gui/GuiBindings.h"
#define GE_HAS_GUI_BINDINGS 1
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <tuple>
#include <utility>

namespace ge {

namespace {

Key ParseKeyName(const std::string& rawName) { return Input::KeyFromName(rawName); }

float ParticleNum(const sol::table& t, const char* key, float fallback) {
    sol::object value = t[key];
    if (value.valid() && value.get_type() == sol::type::number) {
        return static_cast<float>(value.as<double>());
    }
    return fallback;
}

bool ParticleBool(const sol::table& t, const char* key, bool fallback) {
    sol::object value = t[key];
    if (value.valid() && value.get_type() == sol::type::boolean) {
        return value.as<bool>();
    }
    return fallback;
}

ParticleShape ParseParticleShape(const std::string& value) {
    if (value == "rect" || value == "rectangle") return ParticleShape::Rect;
    if (value == "ring" || value == "circle") return ParticleShape::Ring;
    return ParticleShape::Point;
}

void FillParticleOptions(ParticleBurstOptions& options, const sol::table& t) {
    options.count = static_cast<int>(ParticleNum(t, "count", options.count));
    options.speed = ParticleNum(t, "speed", options.speed);
    options.speedJitter = ParticleNum(t, "speed_jitter", options.speedJitter);
    options.angle = ParticleNum(t, "angle", options.angle);
    options.spread = ParticleNum(t, "spread", options.spread);
    options.life = ParticleNum(t, "life", options.life);
    options.lifeJitter = ParticleNum(t, "life_jitter", options.lifeJitter);
    options.size = ParticleNum(t, "size", options.size);
    options.endSize = ParticleNum(t, "end_size", options.endSize);
    options.gravity = ParticleNum(t, "gravity", options.gravity);
    options.damping = ParticleNum(t, "damping", options.damping);
    options.angularVelocity = ParticleNum(t, "angular_velocity", options.angularVelocity);
    options.additive = ParticleBool(t, "additive", options.additive);
    options.width = ParticleNum(t, "width", options.width);
    options.height = ParticleNum(t, "height", options.height);
    options.radius = ParticleNum(t, "radius", options.radius);

    if (t["vx"].valid() && t["vy"].valid()) {
        options.hasVelocity = true;
        options.vx = ParticleNum(t, "vx", 0.0f);
        options.vy = ParticleNum(t, "vy", 0.0f);
    }

    options.color = {ParticleNum(t, "r", options.color.x), ParticleNum(t, "g", options.color.y),
                     ParticleNum(t, "b", options.color.z), ParticleNum(t, "a", options.color.w)};
    if (t["end_r"].valid() || t["end_g"].valid() || t["end_b"].valid() || t["end_a"].valid()) {
        options.endColor = {ParticleNum(t, "end_r", options.color.x),
                             ParticleNum(t, "end_g", options.color.y),
                             ParticleNum(t, "end_b", options.color.z),
                             t["end_a"].valid() ? ParticleNum(t, "end_a", 0.0f) : 0.0f};
    }

    sol::object shape = t["shape"];
    if (shape.valid() && shape.get_type() == sol::type::string) {
        options.shape = ParseParticleShape(shape.as<std::string>());
    }
}

// Returns true when a Node* received from Lua still points at a live node. Stale handles (the
// node was destroyed via ge.destroy_node / remove_child / scene reload) are rejected with a
// warning instead of dereferencing freed memory and crashing the whole engine.
bool LuaNodeAlive(Node* node, const char* where) {
    if (node == nullptr) return false;
    if (Node::IsAlive(node)) return true;
    GE_WARNF("lua", ErrorCode::Ok,
             "%s: node was already destroyed; call ignored (check for nil / destroyed nodes)",
             where);
    return false;
}

MouseButton ParseMouseButton(const std::string& rawName) {
    return Input::MouseButtonFromName(rawName);
}

uint64_t AddLuaTimer(LuaVM::Impl& impl, double seconds, sol::function fn, bool repeat) {
    LuaTimer timer;
    timer.id = impl.nextTimerId++;
    timer.interval = seconds > 0.0 ? seconds : 0.0;
    timer.remaining = timer.interval;
    timer.repeat = repeat;
    timer.fn = std::move(fn);
    const uint64_t id = timer.id;
    impl.timers.push_back(std::move(timer));
    return id;
}

void CancelLuaTimer(LuaVM::Impl& impl, uint64_t id) {
    for (auto& t : impl.timers) {
        if (t.id == id) {
            t.cancelled = true;
            break;
        }
    }
}

Vec4 ParseOptionalColor(sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                        sol::optional<float> a) {
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    if (r) color.x = *r;
    if (g) color.y = *g;
    if (b) color.z = *b;
    if (a) color.w = *a;
    return color;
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
    AddApi("ge.clock_ms", "time", "ge.clock_ms()",
           "Monotonic high-resolution clock in milliseconds (for Lua-side profiling and cooldowns).",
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
           "Schedules a direct child node (and its subtree) for destruction at the end of the "
           "frame.", {"child: Node"}, "boolean");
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
    AddApi("ge.set_sound_volume", "audio", "ge.set_sound_volume(handle, volume)",
           "Sets the volume (0..1) of a playing sound.", {"handle: integer", "volume: number"}, "");
    AddApi("ge.is_sound_playing", "audio", "ge.is_sound_playing(handle)",
           "Whether the sound with the given handle is still playing.", {"handle: integer"},
           "boolean");
    AddApi("ge.pause_sound", "audio", "ge.pause_sound(handle)",
           "Pauses a playing sound (Resume continues from the same position).",
           {"handle: integer"}, "");
    AddApi("ge.resume_sound", "audio", "ge.resume_sound(handle)", "Resumes a paused sound.",
           {"handle: integer"}, "");
    AddApi("ge.is_sound_paused", "audio", "ge.is_sound_paused(handle)",
           "Whether the sound with the given handle is paused.", {"handle: integer"}, "boolean");
    AddApi("ge.set_master_volume", "audio", "ge.set_master_volume(volume)",
           "Sets the master volume for all sounds (0..1).", {"volume: number"}, "");
    AddApi("ge.get_master_volume", "audio", "ge.get_master_volume()",
           "Returns the current master volume.", {}, "number");

    // ---- node component access ----
    AddApi("Node:get_sprite", "component", "node:get_sprite()",
           "Returns the node's SpriteComponent or nil.", {}, "SpriteComponent|nil");
    AddApi("Node:get_rigidbody", "component", "node:get_rigidbody()",
           "Returns the node's RigidBody2DComponent or nil.", {}, "RigidBody2D|nil");
    AddApi("Node:get_collider", "component", "node:get_collider()",
           "Returns the node's 2D collider (BoxCollider2D / CircleCollider2D) or nil.", {},
           "Collider2D|nil");
    AddApi("Node:get_animation", "component", "node:get_animation()",
           "Returns the node's SpriteAnimationComponent or nil.", {}, "SpriteAnimation|nil");
    AddApi("Animation:play", "component", "anim:play()",
           "Restarts the sprite animation from its start frame.", {}, "");
    AddApi("Animation:stop", "component", "anim:stop()",
           "Stops the animation and resets to its start frame.", {}, "");
    AddApi("Animation:pause", "component", "anim:pause()", "Freezes the animation on its current frame.",
           {}, "");
    AddApi("Animation:resume", "component", "anim:resume()", "Resumes a paused animation.", {}, "");
    AddApi("Animation:set_frame", "component", "anim:set_frame(index)",
           "Jumps to a specific frame and applies it to the sprite.", {"index: integer"}, "");
    AddApi("Animation:set_frames", "component", "anim:set_frames(frames)",
           "Replaces the frame texture list (array of asset paths) and restarts playback.",
           {"frames: table"}, "");
    AddApi("Animation:frame", "component", "anim:frame()", "Current frame index.", {}, "integer");
    AddApi("Animation:frame_count", "component", "anim:frame_count()", "Number of frames.", {},
           "integer");
    AddApi("Animation:is_playing", "component", "anim:is_playing()",
           "Whether the animation is playing.", {}, "boolean");
    AddApi("Animation:is_finished", "component", "anim:is_finished()",
           "Whether a non-looping animation reached its last frame.", {}, "boolean");
    AddApi("Animation:set_fps", "component", "anim:set_fps(fps)", "Sets playback speed (frames/s).",
           {"fps: number"}, "");
    AddApi("Animation:set_loop", "component", "anim:set_loop(loop)",
           "Enables or disables looping.", {"loop: boolean"}, "");
    AddApi("Node:world_position", "node", "node:world_position()",
           "Returns the world position (x, y, z).", {}, "number, number, number");
    AddApi("Node:set_world_position", "node", "node:set_world_position(x, y, z?)",
           "Sets the world position (z is optional).", {"x: number", "y: number", "z?: number"},
           "");

    // ---- SpriteComponent ----
    AddApi("Sprite:set_color", "component", "sprite:set_color(r, g, b, a?)",
           "Sets the sprite RGBA tint (components 0..1).",
           {"r: number", "g: number", "b: number", "a?: number"}, "");
    AddApi("Sprite:color", "component", "sprite:color()", "Returns the sprite RGBA tint.",
           {}, "number, number, number, number");
    AddApi("Sprite:set_size", "component", "sprite:set_size(w, h)",
           "Sets the sprite size in world units.", {"w: number", "h: number"}, "");
    AddApi("Sprite:size", "component", "sprite:size()", "Returns the sprite size in world units.",
           {}, "number, number");
    AddApi("Sprite:set_flip", "component", "sprite:set_flip(flipX, flipY)",
           "Flips the sprite horizontally / vertically.", {"flipX: boolean", "flipY: boolean"}, "");
    AddApi("Sprite:set_visible", "component", "sprite:set_visible(visible)",
           "Shows or hides the sprite.", {"visible: boolean"}, "");
    AddApi("Sprite:set_texture", "component", "sprite:set_texture(path)",
           "Switches the sprite texture (project-relative path).", {"path: string"}, "");

    // ---- RigidBody2DComponent ----
    AddApi("RigidBody2D:velocity", "component", "rb:velocity()", "Returns the linear velocity (vx, vy).",
           {}, "number, number");
    AddApi("RigidBody2D:set_velocity", "component", "rb:set_velocity(vx, vy)",
           "Sets the linear velocity.", {"vx: number", "vy: number"}, "");
    AddApi("RigidBody2D:angular_velocity", "component", "rb:angular_velocity()",
           "Returns the angular velocity (degrees per second).", {}, "number");
    AddApi("RigidBody2D:set_angular_velocity", "component", "rb:set_angular_velocity(omega)",
           "Sets the angular velocity (degrees per second).", {"omega: number"}, "");
    AddApi("RigidBody2D:apply_force", "component", "rb:apply_force(fx, fy)",
           "Applies a force at the body center for this physics step.", {"fx: number", "fy: number"},
           "");
    AddApi("RigidBody2D:apply_impulse", "component", "rb:apply_impulse(ix, iy)",
           "Applies an instantaneous linear impulse.", {"ix: number", "iy: number"}, "");
    AddApi("RigidBody2D:mass", "component", "rb:mass()", "Returns the body mass.", {}, "number");

    // ---- Collider2D ----
    AddApi("Collider2D:is_trigger", "component", "collider:is_trigger()",
           "Whether the collider is a sensor (trigger).", {}, "boolean");
    AddApi("Collider2D:set_trigger", "component", "collider:set_trigger(trigger)",
           "Makes the collider a sensor or a solid collider.", {"trigger: boolean"}, "");
    AddApi("Collider2D:set_offset", "component", "collider:set_offset(x, y)",
           "Sets the collider shape offset relative to the node.", {"x: number", "y: number"}, "");
    AddApi("Collider2D:set_category", "component", "collider:set_category(bits)",
           "Sets the collision layer bit mask (1..65535).", {"bits: integer"}, "");
    AddApi("Collider2D:set_mask", "component", "collider:set_mask(bits)",
           "Sets which collision layers this collider collides with.", {"bits: integer"}, "");
    AddApi("Collider2D:category", "component", "collider:category()",
           "Returns the collision layer bit mask.", {}, "integer");
    AddApi("Collider2D:mask", "component", "collider:mask()",
           "Returns the collision mask.", {}, "integer");

    // ---- physics queries ----
    AddApi("ge.raycast", "physics", "ge.raycast(x1, y1, x2, y2, ignoreName?)",
           "Casts a 2D ray against colliders; returns (hitNode, hitX, hitY) or (nil, 0, 0).",
           {"x1: number", "y1: number", "x2: number", "y2: number", "ignoreName?: string"},
           "Node|nil, number, number");
    AddApi("ge.raycast3d", "physics",
           "ge.raycast3d(ox, oy, oz, dx, dy, dz, maxDist?, ignoreName?)",
           "Casts a 3D ray against active mesh nodes (oriented bounding boxes); returns "
           "(hitNode, distance, hitX, hitY, hitZ) or (nil, 0, 0, 0, 0).",
           {"ox: number", "oy: number", "oz: number", "dx: number", "dy: number", "dz: number",
            "maxDist?: number", "ignoreName?: string"},
           "Node|nil, number, number, number, number");
    AddApi("Node:set_mesh_color", "node", "node:set_mesh_color(r, g, b, a?)",
           "Tints the node's MeshComponent (hit flashes, damage feedback). Warns if the node has "
           "no MeshComponent.", {"r: number", "g: number", "b: number", "a?: number"}, "");
    AddApi("Node:set_emissive", "node", "node:set_emissive(value)",
           "Sets the MaterialComponent emissive boost (0..4). Warns if the node has no "
           "MaterialComponent or the value is invalid.", {"value: number"}, "");

    // ---- input (extended) ----
    AddApi("ge.mouse_delta", "input", "ge.mouse_delta()",
           "Mouse movement since the last frame (dx, dy); unbounded while captured.", {},
           "number, number");
    AddApi("ge.mouse_wheel", "input", "ge.mouse_wheel()", "Mouse wheel delta for this frame.", {},
           "number");
    AddApi("ge.is_mouse_pressed", "input", "ge.is_mouse_pressed(button?)",
           "Whether a mouse button was pressed this frame (\"left\", \"right\", \"middle\").",
           {"button?: string"}, "boolean");
    AddApi("ge.set_mouse_captured", "input", "ge.set_mouse_captured(captured)",
           "Enables/disables FPS-style relative mouse capture (hides the cursor).",
           {"captured: boolean"}, "");
    AddApi("ge.mouse_captured", "input", "ge.mouse_captured()",
           "Whether relative mouse capture is active.", {}, "boolean");
    AddApi("ge.text_input", "input", "ge.text_input()",
           "UTF-8 text typed this frame (from SDL text input events).", {}, "string");

    // ---- HUD drawing (runtime) ----
    AddApi("ge.draw_text", "hud", "ge.draw_text(text, x, y, size?, r?, g?, b?, a?)",
           "Draws HUD text in screen pixels (origin top-left, y down). Call every frame to keep "
           "it visible; default size 24, white. CJK glyphs are rendered from a system font.",
           {"text: string", "x: number", "y: number", "size?: number", "r?: number", "g?: number",
            "b?: number", "a?: number"}, "");
    AddApi("ge.text_width", "hud", "ge.text_width(text, size?)",
           "Returns the measured HUD text width in pixels. ASCII uses the built-in font metrics; "
           "CJK uses the runtime font.",
           {"text: string", "size?: number"}, "number");
    AddApi("ge.load_sprite", "2d", "ge.load_sprite(path)",
           "Loads (and caches) a texture as a sprite handle for ge.draw_sprite/ge.draw_sheet; -1 on failure, 0 = white quad.",
           {"path: string"}, "number");
    AddApi("ge.draw_sheet", "2d", "ge.draw_sheet(handle, x, y, w, h, cols, rows, frame, r, g, b, a?, rot?, flipX?, flipY?)",
           "Draws one frame of a regular sprite-sheet atlas at world (x, y). Call every frame. Very fast: same-texture draws batch into one call.",
           {"handle: number", "x: number", "y: number", "w: number", "h: number", "cols: number", "rows: number", "frame: number", "r: number", "g: number", "b: number", "a?: number", "rot?: number", "flipX?: boolean", "flipY?: boolean"}, "");
    AddApi("ge.draw_sprite_uv", "2d", "ge.draw_sprite_uv(handle, x, y, w, h, u0, v0, u1, v1, r, g, b, a?, rot?, flipX?, flipY?)",
           "Draws a world-space sprite sampling the given UV rect (0..1, v=0 is top row).",
           {"handle: number", "x: number", "y: number", "w: number", "h: number", "u0: number", "v0: number", "u1: number", "v1: number", "r: number", "g: number", "b: number", "a?: number", "rot?: number", "flipX?: boolean", "flipY?: boolean"}, "");
    AddApi("ge.draw_sprite", "2d", "ge.draw_sprite(handle, x, y, w, h, r, g, b, a?, rot?, flipX?, flipY?)",
           "Draws a whole texture as a world-space sprite centered at (x, y).",
           {"handle: number", "x: number", "y: number", "w: number", "h: number", "r: number", "g: number", "b: number", "a?: number", "rot?: number", "flipX?: boolean", "flipY?: boolean"}, "");
    AddApi("ge.draw_quad", "2d", "ge.draw_quad(x, y, w, h, r, g, b, a?, rot?)",
           "Draws an untextured colored world-space rectangle (shadows, bars, particles).",
           {"x: number", "y: number", "w: number", "h: number", "r: number", "g: number", "b: number", "a?: number", "rot?: number"}, "");
    AddApi("ge.particle_burst", "particles",
           "ge.particle_burst(x, y, {count?, speed?, angle?, spread?, vx?, vy?, life?, life_jitter?, "
           "size?, end_size?, r?, g?, b?, a?, end_r?, end_g?, end_b?, end_a?, gravity?, damping?, "
           "angular_velocity?, additive?, shape?, width?, height?, radius?})",
           "Spawns a fixed-pool CPU particle burst. shape can be point, rect or ring. Returns spawned count.",
           {"x: number", "y: number", "options?: table"}, "number");
    AddApi("ge.particle_add_emitter", "particles",
           "ge.particle_add_emitter(x, y, {rate?, speed?, angle?, spread?, life?, size?, ...})",
           "Adds a continuous emitter. Returns emitter id; use ge.particle_remove_emitter(id) to stop it.",
           {"x: number", "y: number", "options: table"}, "number");
    AddApi("ge.particle_remove_emitter", "particles", "ge.particle_remove_emitter(id)",
           "Stops and removes an emitter.", {"id: number"}, "boolean");
    AddApi("ge.particle_update", "particles", "ge.particle_update(dt)",
           "Advances emitters and particles. Call once per frame before drawing.", {"dt: number"}, "");
    AddApi("ge.particle_draw", "particles", "ge.particle_draw(ox?, oy?)",
           "Queues active particles for this frame; ox/oy are camera shake offsets.",
           {"ox?: number", "oy?: number"}, "");
    AddApi("ge.particle_clear", "particles", "ge.particle_clear()",
           "Clears active particles and emitters.", {}, "");
    AddApi("ge.particle_count", "particles", "ge.particle_count()",
           "Returns active particle count.", {}, "number");
    AddApi("ge.draw_sheet_batch", "2d", "ge.draw_sheet_batch(handle, cols, rows, packed)",
           "Bulk version of ge.draw_sheet: `packed` is a Lua string of little-endian float32 records (12 floats each: x, y, w, h, frame, rot, r, g, b, a, flipX, flipY), e.g. built with string.pack(\"<ffffffffffff\", ...). Returns the number of sprites queued. One call replaces thousands of per-sprite calls in horde scenes.",
           {"handle: number", "cols: number", "rows: number", "packed: string"}, "number");
    AddApi("ge.clear_sprite_cache", "2d", "ge.clear_sprite_cache()",
           "Drops cached sprite texture handles (call after switching project or reloading atlases).", {}, "");
    AddApi("ge.viewport_size", "2d", "ge.viewport_size()",
           "Returns the runtime viewport size (width, height) in pixels; 1280x720 before the first frame.",
           {}, "number, number");
    AddApi("ge.sprite_command_count", "2d", "ge.sprite_command_count()",
           "Number of immediate-mode world sprites queued for the current frame.", {}, "number");
    AddApi("ge.getenv", "core", "ge.getenv(name)",
           "Reads an environment variable (empty string if unset). Handy for launch options, demos and benchmarks.",
           {"name: string"}, "string");
    AddApi("ge.draw_rect", "hud", "ge.draw_rect(x, y, w, h, r?, g?, b?, a?)",
           "Draws a filled HUD rectangle in screen pixels (origin top-left). Call every frame; "
           "default color white.",
           {"x: number", "y: number", "w: number", "h: number", "r?: number", "g?: number",
            "b?: number", "a?: number"}, "");
    AddApi("ge.draw_line", "hud", "ge.draw_line(x1, y1, x2, y2, thickness?, r?, g?, b?, a?)",
           "Draws a rotated thick HUD line in screen pixels (origin top-left). Call every frame; "
           "default thickness 2, white. Used for crosshairs, hit markers and reticles.",
           {"x1: number", "y1: number", "x2: number", "y2: number", "thickness?: number",
            "r?: number", "g?: number", "b?: number", "a?: number"}, "");

    // ---- timers ----
    AddApi("ge.after", "time", "ge.after(seconds, fn)",
           "Runs fn once after the given delay (game time); returns a timer id.",
           {"seconds: number", "fn: function"}, "integer");
    AddApi("ge.every", "time", "ge.every(seconds, fn)",
           "Runs fn repeatedly every interval until cancelled; returns a timer id.",
           {"seconds: number", "fn: function"}, "integer");
    AddApi("ge.cancel_timer", "time", "ge.cancel_timer(id)", "Cancels a pending or repeating timer.",
           {"id: integer"}, "");

    // ---- prefabs & scene switching ----
    AddApi("ge.spawn_prefab", "scene", "ge.spawn_prefab(path, x?, y?, z?, parent?)",
           "Instantiates a .geprefab under parent (default scene root) and optionally places it; "
           "returns the new instance root or nil.", {"path: string", "x?: number", "y?: number",
           "z?: number", "parent?: Node"}, "Node|nil");
    AddApi("ge.load_scene", "scene", "ge.load_scene(path)",
           "Requests loading another scene file (applied at the start of the next frame).", 
           {"path: string"}, "boolean");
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
        "name",
        [](Node* n) { return LuaNodeAlive(n, "Node:name") ? n->Name() : std::string(); },
        "set_name",
        [](Node* n, const std::string& name) {
            if (LuaNodeAlive(n, "Node:set_name")) n->SetName(name);
        },
        "uid", [](Node* n) { return LuaNodeAlive(n, "Node:uid") ? n->Id().ToString() : std::string(); },
        "position",
        [](Node* n) {
            if (!LuaNodeAlive(n, "Node:position")) return std::make_tuple(0.0f, 0.0f, 0.0f);
            const Vec3 p = n->Position();
            return std::make_tuple(p.x, p.y, p.z);
        },
        "set_position",
        [](Node* n, float x, float y, sol::optional<float> z) {
            if (!LuaNodeAlive(n, "Node:set_position")) return;
            Vec3 p = n->Position();
            p.x = x;
            p.y = y;
            if (z) p.z = *z;
            n->SetPosition(p);
        },
        "rotation",
        [](Node* n) {
            if (!LuaNodeAlive(n, "Node:rotation")) return std::make_tuple(0.0f, 0.0f, 0.0f);
            const Vec3 r = n->RotationEuler();
            return std::make_tuple(r.x, r.y, r.z);
        },
        "set_rotation",
        [](Node* n, float rx, float ry, sol::optional<float> rz) {
            if (!LuaNodeAlive(n, "Node:set_rotation")) return;
            Vec3 r = n->RotationEuler();
            r.x = rx;
            r.y = ry;
            if (rz) r.z = *rz;
            n->SetRotationEuler(r);
        },
        "scale",
        [](Node* n) {
            if (!LuaNodeAlive(n, "Node:scale")) return std::make_tuple(0.0f, 0.0f, 0.0f);
            const Vec3 s = n->Scale();
            return std::make_tuple(s.x, s.y, s.z);
        },
        "set_scale",
        [](Node* n, float sx, float sy, sol::optional<float> sz) {
            if (!LuaNodeAlive(n, "Node:set_scale")) return;
            Vec3 s = n->Scale();
            s.x = sx;
            s.y = sy;
            if (sz) s.z = *sz;
            n->SetScale(s);
        },
        "active", [](Node* n) { return LuaNodeAlive(n, "Node:active") && n->IsActiveSelf(); },
        "set_active",
        [](Node* n, bool active) {
            if (LuaNodeAlive(n, "Node:set_active")) n->SetActive(active);
        },
        "find_child",
        [](Node* n, const std::string& name) -> Node* {
            if (!LuaNodeAlive(n, "Node:find_child")) return nullptr;
            return n->FindDescendant(name);
        },
        "add_child",
        [](Node* n, Node* child) -> bool {
            if (!LuaNodeAlive(n, "Node:add_child")) return false;
            if (!LuaNodeAlive(child, "Node:add_child")) return false;
            if (child == n) return false;
            if (child->Parent() == nullptr) return false; // must be attached to a scene tree
            if (child->IsAncestorOf(n)) return false;
            if (child->Parent() == n) return true;
            std::unique_ptr<Node> owned = child->Parent()->DetachChild(child);
            if (!owned) return false;
            return n->AddChild(std::move(owned)) != nullptr;
        },
        "remove_child",
        [&vm](Node* n, Node* child) -> bool {
            if (!LuaNodeAlive(n, "Node:remove_child")) return false;
            if (!LuaNodeAlive(child, "Node:remove_child")) return false;
            if (child->Parent() != n) return false;
            Scene* scene = vm.GetScene();
            if (scene == nullptr) return false;
            // Deferred to the end of the frame so a script may safely remove its own node.
            return scene->DestroyNode(child);
        },
        "is_active_in_hierarchy",
        [](Node* n) {
            return LuaNodeAlive(n, "Node:is_active_in_hierarchy") && n->IsActiveInHierarchy();
        },
        "get_sprite",
        [](Node* n) -> SpriteComponent* {
            return LuaNodeAlive(n, "Node:get_sprite") ? n->GetComponent<SpriteComponent>() : nullptr;
        },
        "get_rigidbody",
        [](Node* n) -> RigidBody2DComponent* {
            return LuaNodeAlive(n, "Node:get_rigidbody")
                       ? n->GetComponent<RigidBody2DComponent>()
                       : nullptr;
        },
        "get_collider",
        [](Node* n) -> Collider2D* {
            if (!LuaNodeAlive(n, "Node:get_collider")) return nullptr;
            if (auto* box = n->GetComponent<BoxCollider2D>()) return box;
            return n->GetComponent<CircleCollider2D>();
        },
        "get_animation",
        [](Node* n) -> SpriteAnimationComponent* {
            return LuaNodeAlive(n, "Node:get_animation")
                       ? n->GetComponent<SpriteAnimationComponent>()
                       : nullptr;
        },
        "set_mesh_color",
        [](Node* n, float r, float g, float b, sol::optional<float> a) {
            if (!LuaNodeAlive(n, "Node:set_mesh_color")) return;
            MeshComponent* mesh = n->GetComponent<MeshComponent>();
            if (mesh == nullptr) {
                GE_WARNF("lua", ErrorCode::Ok,
                         "Node:set_mesh_color: node '%s' has no MeshComponent", n->Name().c_str());
                return;
            }
            mesh->color = Vec4{r, g, b, a ? *a : mesh->color.w};
        },
        "set_emissive",
        [](Node* n, float value) {
            if (!LuaNodeAlive(n, "Node:set_emissive")) return;
            MaterialComponent* mat = n->GetComponent<MaterialComponent>();
            if (mat == nullptr) {
                GE_WARNF("lua", ErrorCode::Ok,
                         "Node:set_emissive: node '%s' has no MaterialComponent",
                         n->Name().c_str());
                return;
            }
            if (!std::isfinite(value) || value < 0.0f) {
                GE_WARNF("lua", ErrorCode::Ok,
                         "Node:set_emissive: invalid value %.3f (expected >= 0)", value);
                return;
            }
            mat->emissive = std::min(value, 4.0f);
        },
        "world_position",
        [](Node* n) {
            if (!LuaNodeAlive(n, "Node:world_position")) return std::make_tuple(0.0f, 0.0f, 0.0f);
            const Vec3 p = n->WorldPosition();
            return std::make_tuple(p.x, p.y, p.z);
        },
        "set_world_position",
        [](Node* n, float x, float y, sol::optional<float> z) {
            if (!LuaNodeAlive(n, "Node:set_world_position")) return;
            const Vec3 world{x, y, z ? *z : n->WorldPosition().z};
            Node* parent = n->Parent();
            if (parent == nullptr) {
                n->SetPosition(world);
                return;
            }
            n->SetPosition(parent->WorldMatrix().Inverse().TransformPoint(world));
        });

    // ---- component usertypes ----
    L.new_usertype<SpriteComponent>(
        "SpriteComponent", sol::no_constructor,
        "set_color",
        [](SpriteComponent* s, float r, float g, float b, sol::optional<float> a) {
            if (s == nullptr) return;
            s->color.x = r;
            s->color.y = g;
            s->color.z = b;
            if (a) s->color.w = *a;
        },
        "color",
        [](SpriteComponent* s) {
            if (s == nullptr) return std::make_tuple(0.0f, 0.0f, 0.0f, 0.0f);
            return std::make_tuple(s->color.x, s->color.y, s->color.z, s->color.w);
        },
        "set_size", [](SpriteComponent* s, float w, float h) { if (s != nullptr) s->size = Vec2{w, h}; },
        "size",
        [](SpriteComponent* s) {
            if (s == nullptr) return std::make_tuple(0.0f, 0.0f);
            return std::make_tuple(s->size.x, s->size.y);
        },
        "set_flip",
        [](SpriteComponent* s, bool fx, bool fy) {
            if (s == nullptr) return;
            s->flipX = fx;
            s->flipY = fy;
        },
        "set_visible", [](SpriteComponent* s, bool v) { if (s != nullptr) s->visible = v; },
        "set_texture",
        [](SpriteComponent* s, const std::string& path) { if (s != nullptr) s->SetTexture(path); });

    L.new_usertype<SpriteAnimationComponent>(
        "SpriteAnimation", sol::no_constructor,
        "play", [](SpriteAnimationComponent* a) { if (a != nullptr) a->Play(); },
        "stop", [](SpriteAnimationComponent* a) { if (a != nullptr) a->Stop(); },
        "pause", [](SpriteAnimationComponent* a) { if (a != nullptr) a->Pause(); },
        "resume", [](SpriteAnimationComponent* a) { if (a != nullptr) a->Resume(); },
        "set_frame",
        [](SpriteAnimationComponent* a, int index) { if (a != nullptr) a->SetFrame(index); },
        "set_frames",
        [](SpriteAnimationComponent* a, const std::vector<std::string>& frames) {
            if (a == nullptr) return;
            a->frames = frames;
            a->Play();
        },
        "frame", [](SpriteAnimationComponent* a) { return a != nullptr ? a->CurrentFrame() : -1; },
        "frame_count", [](SpriteAnimationComponent* a) { return a != nullptr ? a->FrameCount() : 0; },
        "is_playing", [](SpriteAnimationComponent* a) { return a != nullptr && a->IsPlaying(); },
        "is_finished", [](SpriteAnimationComponent* a) { return a != nullptr && a->IsFinished(); },
        "set_fps", [](SpriteAnimationComponent* a, float fps) {
            if (a != nullptr && fps > 0.0f) a->fps = fps;
        },
        "set_loop", [](SpriteAnimationComponent* a, bool loop) { if (a != nullptr) a->loop = loop; });

    L.new_usertype<RigidBody2DComponent>(
        "RigidBody2D", sol::no_constructor,
        "velocity",
        [](RigidBody2DComponent* rb) {
            if (rb == nullptr) return std::make_tuple(0.0f, 0.0f);
            const Vec2 v = rb->LinearVelocity();
            return std::make_tuple(v.x, v.y);
        },
        "set_velocity",
        [](RigidBody2DComponent* rb, float vx, float vy) {
            if (rb != nullptr) rb->SetLinearVelocity(Vec2{vx, vy});
        },
        "angular_velocity",
        [](RigidBody2DComponent* rb) { return rb != nullptr ? rb->AngularVelocity() : 0.0f; },
        "set_angular_velocity",
        [](RigidBody2DComponent* rb, float omega) {
            if (rb != nullptr) rb->SetAngularVelocity(omega);
        },
        "apply_force",
        [](RigidBody2DComponent* rb, float fx, float fy) {
            if (rb != nullptr) rb->ApplyForce(Vec2{fx, fy});
        },
        "apply_impulse",
        [](RigidBody2DComponent* rb, float ix, float iy) {
            if (rb != nullptr) rb->ApplyLinearImpulse(Vec2{ix, iy});
        },
        "mass", [](RigidBody2DComponent* rb) { return rb != nullptr ? rb->Mass() : 0.0f; });

    L.new_usertype<Collider2D>(
        "Collider2D", sol::no_constructor,
        "is_trigger", [](Collider2D* c) { return c != nullptr && c->trigger; },
        "set_trigger",
        [](Collider2D* c, bool v) {
            if (c == nullptr) return;
            c->trigger = v;
            c->Rebuild();
        },
        "set_offset",
        [](Collider2D* c, float x, float y) {
            if (c == nullptr) return;
            c->offset = Vec2{x, y};
            c->Rebuild();
        },
        "set_category",
        [](Collider2D* c, int bits) {
            if (c == nullptr) return;
            c->category = static_cast<uint16_t>(std::clamp(bits, 0, 0xFFFF));
            c->Rebuild();
        },
        "set_mask",
        [](Collider2D* c, int bits) {
            if (c == nullptr) return;
            c->mask = static_cast<uint16_t>(std::clamp(bits, 0, 0xFFFF));
            c->Rebuild();
        },
        "category", [](Collider2D* c) { return c != nullptr ? static_cast<int>(c->category) : 0; },
        "mask", [](Collider2D* c) { return c != nullptr ? static_cast<int>(c->mask) : 0; });

    // ---- ge core ----
    ge.set_function("log", [](const std::string& msg) { GE_INFO("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("warn", [](const std::string& msg) { GE_WARN("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("error", [](const std::string& msg) { GE_ERROR("lua", ErrorCode::Ok, msg.c_str()); });
    ge.set_function("version", []() { return std::string(kEngineVersion); });
    ge.set_function("getenv", [](const std::string& name) -> std::string {
        const char* v = std::getenv(name.c_str());
        return v != nullptr ? std::string(v) : std::string();
    });

    // ---- time ----
    ge.set_function("delta_time", [&vm]() { return vm.LastDeltaTime(); });
    ge.set_function("elapsed_time", [&vm]() { return vm.ElapsedTime(); });
    ge.set_function("clock_ms", []() -> double {
        using Ms = std::chrono::duration<double, std::milli>;
        return Ms(std::chrono::steady_clock::now().time_since_epoch()).count();
    });

    // ---- scene ----
    ge.set_function("get_root", [&vm]() -> Node* {
        Scene* scene = vm.GetScene();
        if (scene == nullptr) return nullptr;
        return scene->Root();
    });
    ge.set_function("create_node", [&vm](const std::string& name, sol::optional<Node*> parent) -> Node* {
        Scene* scene = vm.GetScene();
        if (scene == nullptr) {
            GE_WARN("lua", ErrorCode::SceneParseFailed, "ge.create_node called with no active scene");
            return nullptr;
        }
        Node* parentNode = scene->Root();
        if (parent) {
            parentNode = *parent;
            if (!LuaNodeAlive(parentNode, "ge.create_node")) {
                if (parentNode == nullptr) {
                    GE_WARN("lua", ErrorCode::InvalidArgument,
                            "ge.create_node: parent is nil");
                }
                return nullptr;
            }
        }
        if (parentNode == nullptr || parentNode->GetScene() != scene) {
            GE_WARN("lua", ErrorCode::InvalidArgument,
                    "ge.create_node: parent does not belong to the active scene");
            return nullptr;
        }
        return scene->CreateNode(name, parentNode);
    });
    ge.set_function("destroy_node", [&vm](Node* node) -> bool {
        Scene* scene = vm.GetScene();
        if (scene == nullptr || !LuaNodeAlive(node, "ge.destroy_node")) return false;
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
                            audio.PlayShared(path, *clip.Get(), loop ? *loop : false,
                                             volume ? static_cast<float>(*volume) : 1.0f);
                        return static_cast<int64_t>(handle);
                    });
    ge.set_function("stop_sound", [](int64_t handle) {
        if (handle > 0) AudioSystem::Get().Stop(static_cast<uint64_t>(handle));
    });
    ge.set_function("stop_all_sounds", []() { AudioSystem::Get().StopAll(); });
    ge.set_function("pause_sound", [](int64_t handle) {
        if (handle > 0) AudioSystem::Get().Pause(static_cast<uint64_t>(handle));
    });
    ge.set_function("resume_sound", [](int64_t handle) {
        if (handle > 0) AudioSystem::Get().Resume(static_cast<uint64_t>(handle));
    });
    ge.set_function("is_sound_paused", [](int64_t handle) -> bool {
        return handle > 0 && AudioSystem::Get().IsPaused(static_cast<uint64_t>(handle));
    });
    ge.set_function("set_master_volume", [](double volume) {
        AudioSystem::Get().SetMasterVolume(static_cast<float>(volume));
    });
    ge.set_function("get_master_volume", []() -> double {
        return static_cast<double>(AudioSystem::Get().MasterVolume());
    });
    ge.set_function("set_sound_volume", [](int64_t handle, double volume) {
        if (handle > 0) {
            AudioSystem::Get().SetVolume(static_cast<uint64_t>(handle), static_cast<float>(volume));
        }
    });
    ge.set_function("is_sound_playing", [](int64_t handle) -> bool {
        return handle > 0 && AudioSystem::Get().IsPlaying(static_cast<uint64_t>(handle));
    });

    // ---- 2D physics queries ----
    ge.set_function("raycast", [&vm](float x1, float y1, float x2, float y2,
                                     sol::optional<std::string> ignoreName) {
        Node* ignore = nullptr;
        if (ignoreName) {
            Scene* scene = vm.GetScene();
            if (scene != nullptr) ignore = scene->FindNodeByName(*ignoreName);
        }
        Vec2 hit{0.0f, 0.0f};
        Node* hitNode = Physics2D::Get().Raycast(Vec2{x1, y1}, Vec2{x2, y2}, ignore, &hit, nullptr);
        return std::make_tuple(hitNode, hit.x, hit.y);
    });

    // ---- 3D ray query (hitscan weapons, triggers, editor tools) ----
    ge.set_function("raycast3d",
                    [&vm](float ox, float oy, float oz, float dx, float dy, float dz,
                          sol::optional<float> maxDist, sol::optional<std::string> ignoreName) {
                        auto miss = std::make_tuple(static_cast<Node*>(nullptr), 0.0f, 0.0f, 0.0f,
                                                    0.0f);
                        Scene* scene = vm.GetScene();
                        if (scene == nullptr) return miss;
                        if (!std::isfinite(ox) || !std::isfinite(oy) || !std::isfinite(oz) ||
                            !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz)) {
                            GE_WARNF("lua", ErrorCode::Ok, "ge.raycast3d: non-finite ray arguments");
                            return miss;
                        }
                        const Vec3 dir{dx, dy, dz};
                        if (!(dir.Length() > 1.0e-6f)) {
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.raycast3d: zero-length direction (%.3f, %.3f, %.3f)", dx,
                                     dy, dz);
                            return miss;
                        }
                        float limit = maxDist ? *maxDist : 0.0f;
                        if (!std::isfinite(limit) || limit < 0.0f) {
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.raycast3d: invalid maxDist %.3f (using 0 = unbounded)",
                                     limit);
                            limit = 0.0f;
                        }
                        const Node* ignore = nullptr;
                        if (ignoreName && !ignoreName->empty()) {
                            ignore = scene->FindNodeByName(*ignoreName);
                        }
                        const Raycast3DHit hit =
                            RaycastScene3D(*scene, Vec3{ox, oy, oz}, dir, limit, ignore);
                        if (hit.node == nullptr) return miss;
                        return std::make_tuple(hit.node, hit.distance, hit.point.x, hit.point.y,
                                               hit.point.z);
                    });

    // ---- input (extended) ----
    ge.set_function("mouse_delta", []() {
        const Vec2 d = Input::Get().MouseDelta();
        return std::make_tuple(d.x, d.y);
    });
    ge.set_function("mouse_wheel", []() { return Input::Get().MouseWheel(); });
    ge.set_function("is_mouse_pressed", [](sol::optional<std::string> button) -> bool {
        const std::string name = button ? *button : std::string("left");
        return Input::Get().MousePressed(ParseMouseButton(name));
    });
    ge.set_function("set_mouse_captured", [](bool captured) { Input::Get().SetMouseCaptured(captured); });
    ge.set_function("mouse_captured", []() { return Input::Get().MouseCaptured(); });
    ge.set_function("text_input", []() -> std::string { return Input::Get().TextInput(); });

    // ---- HUD (runtime immediate-mode 2D overlay) ----
    ge.set_function("draw_text",
                    [](const std::string& text, float x, float y, sol::optional<float> size,
                       sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                       sol::optional<float> a) {
                        HudDrawList::Get().DrawText(text, x, y, size ? *size : 24.0f,
                                                    ParseOptionalColor(r, g, b, a));
                    });
    ge.set_function("text_width",
                    [](const std::string& text, sol::optional<float> size) {
                        return RuntimeTextFont::Get().Measure(text, size ? *size : 24.0f);
                    });
    ge.set_function("draw_rect",
                    [](float x, float y, float w, float h, sol::optional<float> r,
                       sol::optional<float> g, sol::optional<float> b, sol::optional<float> a) {
                        HudDrawList::Get().DrawRect(x, y, w, h, ParseOptionalColor(r, g, b, a));
                    });
    ge.set_function("draw_line",
                    [](float x1, float y1, float x2, float y2, sol::optional<float> thickness,
                       sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                       sol::optional<float> a) {
                        float t = thickness ? *thickness : 2.0f;
                        if (!std::isfinite(t) || !(t > 0.0f)) {
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.draw_line: invalid thickness %.3f (using 2)", t);
                            t = 2.0f;
                        }
                        HudDrawList::Get().DrawLine(x1, y1, x2, y2, t,
                                                    ParseOptionalColor(r, g, b, a));
                    });

    // ---- world-space immediate 2D sprites (batched; built for horde-scale scenes) ----
    ge.set_function("load_sprite", [](const std::string& path) -> int {
        return WorldDrawList::Get().LoadSprite(path);
    });
    ge.set_function("clear_sprite_cache", []() { WorldDrawList::Get().ClearTextureCache(); });
    ge.set_function("sprite_command_count", []() -> int64_t {
        return static_cast<int64_t>(WorldDrawList::Get().CommandCount());
    });
    ge.set_function("viewport_size", []() {
        int w = HudDrawList::Get().ViewportWidth();
        int h = HudDrawList::Get().ViewportHeight();
        if (w <= 0 || h <= 0) {
            w = 1280;
            h = 720;
        }
        return std::make_tuple(w, h);
    });
    ge.set_function("draw_sheet",
                    [](int handle, float x, float y, float w, float h, int cols, int rows,
                       int frame, float r, float g, float b, sol::optional<float> a,
                       sol::optional<float> rot, sol::optional<bool> flipX,
                       sol::optional<bool> flipY) {
                        WorldDrawList::Get().DrawSheet(handle, x, y, w, h, cols, rows, frame,
                                                       rot ? *rot : 0.0f,
                                                       Vec4{r, g, b, a ? *a : 1.0f},
                                                       flipX ? *flipX : false,
                                                       flipY ? *flipY : false);
                    });
    ge.set_function("draw_sheet_batch",
                    [](int handle, int cols, int rows, sol::string_view packed) -> int {
                        if (cols <= 0 || rows <= 0) {
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.draw_sheet_batch: cols and rows must be > 0 (got %d x %d)",
                                     cols, rows);
                            return 0;
                        }
                        if (handle >= WorldDrawList::Get().TextureCount()) {
                            // Negative handles draw an untextured white quad (same as ge.draw_sheet).
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.draw_sheet_batch: invalid sprite handle %d", handle);
                            return 0;
                        }
                        constexpr size_t kRecordBytes = 12 * sizeof(float);
                        if ((packed.size() % kRecordBytes) != 0) {
                            GE_WARNF("lua", ErrorCode::Ok,
                                     "ge.draw_sheet_batch: packed buffer is %zu bytes; expected a "
                                     "multiple of %zu (trailing %zu bytes ignored)",
                                     packed.size(), kRecordBytes, packed.size() % kRecordBytes);
                        }
                        return WorldDrawList::Get().DrawSheetBatch(handle, cols, rows, packed.data(),
                                                                   packed.size());
                    });
    ge.set_function("draw_sprite_uv",
                    [](int handle, float x, float y, float w, float h, float u0, float v0,
                       float u1, float v1, float r, float g, float b, sol::optional<float> a,
                       sol::optional<float> rot, sol::optional<bool> flipX,
                       sol::optional<bool> flipY) {
                        WorldDrawList::Get().DrawSpriteUV(handle, x, y, w, h, u0, v0, u1, v1,
                                                          rot ? *rot : 0.0f,
                                                          Vec4{r, g, b, a ? *a : 1.0f},
                                                          flipX ? *flipX : false,
                                                          flipY ? *flipY : false);
                    });
    ge.set_function("draw_sprite",
                    [](int handle, float x, float y, float w, float h, float r, float g, float b,
                       sol::optional<float> a, sol::optional<float> rot,
                       sol::optional<bool> flipX, sol::optional<bool> flipY) {
                        WorldDrawList::Get().DrawSpriteUV(handle, x, y, w, h, 0.0f, 0.0f, 1.0f,
                                                          1.0f, rot ? *rot : 0.0f,
                                                          Vec4{r, g, b, a ? *a : 1.0f},
                                                          flipX ? *flipX : false,
                                                          flipY ? *flipY : false);
                    });
    ge.set_function("draw_quad", [](float x, float y, float w, float h, float r, float g, float b,
                                    sol::optional<float> a, sol::optional<float> rot) {
        WorldDrawList::Get().DrawQuad(x, y, w, h, rot ? *rot : 0.0f,
                                      Vec4{r, g, b, a ? *a : 1.0f});
    });

    ge.set_function("particle_burst", [](float x, float y, sol::optional<sol::table> options) {
        ParticleBurstOptions o;
        if (options) FillParticleOptions(o, *options);
        return ParticleSystem::Get().Burst(x, y, o);
    });
    ge.set_function("particle_add_emitter",
                    [](float x, float y, sol::optional<sol::table> options) -> int {
                        ParticleEmitterConfig config;
                        if (options) FillParticleOptions(config, *options);
                        config.x = x;
                        config.y = y;
                        if (options) {
                            config.rate = ParticleNum(*options, "rate", config.rate);
                        }
                        return ParticleSystem::Get().AddEmitter(config);
                    });
    ge.set_function("particle_remove_emitter", [](int id) {
        return ParticleSystem::Get().RemoveEmitter(id);
    });
    ge.set_function("particle_update", [](float dt) {
        ParticleSystem::Get().Update(dt);
    });
    ge.set_function("particle_draw", [](sol::optional<float> ox, sol::optional<float> oy) {
        ParticleSystem::Get().Draw(WorldDrawList::Get(), ox ? *ox : 0.0f, oy ? *oy : 0.0f);
    });
    ge.set_function("particle_clear", []() { ParticleSystem::Get().Clear(); });
    ge.set_function("particle_count", []() {
        return static_cast<int>(ParticleSystem::Get().ActiveCount());
    });

    // ---- timers ----
    ge.set_function("after", [&vm](double seconds, sol::function fn) -> int64_t {
        return static_cast<int64_t>(AddLuaTimer(*vm.GetImpl(), seconds, fn, false));
    });
    ge.set_function("every", [&vm](double seconds, sol::function fn) -> int64_t {
        return static_cast<int64_t>(AddLuaTimer(*vm.GetImpl(), seconds, fn, true));
    });
    ge.set_function("cancel_timer", [&vm](int64_t id) {
        if (id > 0) CancelLuaTimer(*vm.GetImpl(), static_cast<uint64_t>(id));
    });

    // ---- prefabs & scene switching ----
    ge.set_function("spawn_prefab",
                    [&vm](const std::string& path, sol::optional<double> x,
                          sol::optional<double> y, sol::optional<double> z,
                          sol::optional<Node*> parent) -> Node* {
                        Scene* scene = vm.GetScene();
                        if (scene == nullptr) return nullptr;
                        Node* parentNode = scene->Root();
                        if (parent) {
                            parentNode = *parent;
                            if (!LuaNodeAlive(parentNode, "ge.spawn_prefab")) return nullptr;
                        }
                        if (parentNode == nullptr || parentNode->GetScene() != scene) {
                            GE_WARN("lua", ErrorCode::InvalidArgument,
                                    "ge.spawn_prefab: parent is not part of the active scene");
                            return nullptr;
                        }
                        ErrorCode err = ErrorCode::Ok;
                        Node* node = Prefab::Instantiate(*scene, path, parentNode, "", &err);
                        if (node == nullptr) {
                            GE_WARNF("lua", ErrorCode::PrefabParseFailed,
                                     "ge.spawn_prefab failed for '%s' (code %d)", path.c_str(),
                                     ToInt(err));
                            return nullptr;
                        }
                        Vec3 p = node->Position();
                        if (x) p.x = static_cast<float>(*x);
                        if (y) p.y = static_cast<float>(*y);
                        if (z) p.z = static_cast<float>(*z);
                        node->SetPosition(p);
                        return node;
                    });
    ge.set_function("load_scene", [&vm](const std::string& path) -> bool { return vm.LoadScene(path); });

    // ---- GEngine 4.1 module Lua APIs ----
#if defined(GE_HAS_PHYSICS3D_BINDINGS) && GE_HAS_PHYSICS3D_BINDINGS
    RegisterPhysics3DBindings(ge, vm);
#endif
#if defined(GE_HAS_ANIMATION_BINDINGS) && GE_HAS_ANIMATION_BINDINGS
    RegisterAnimationBindings(ge, vm);
#endif
#if defined(GE_HAS_TILEMAP_BINDINGS) && GE_HAS_TILEMAP_BINDINGS
    RegisterTileMapBindings(ge, vm);
#endif
#if defined(GE_HAS_GUI_BINDINGS) && GE_HAS_GUI_BINDINGS
    RegisterGuiBindings(ge, vm);
#endif
}

} // namespace ge
