#include "components/ComponentRegistry.h"

#include "components/AudioSourceComponent.h"
#include "components/BehaviorComponent.h"
#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/EventSheetComponent.h"
#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteAnimationComponent.h"
#include "components/SpriteComponent.h"
#include "components/TileMapComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"

// GEngine 4.1 optional modules: each module owns a RegisterXxxComponents(ComponentRegistry&)
// entry point and self-registers its components (factory + JSON round-trip).
#if __has_include("animation/AnimationComponents.h")
#include "animation/AnimationComponents.h"
#define GE_HAS_ANIMATION_COMPONENTS 1
#endif
#if __has_include("physics/Physics3DComponents.h")
#include "physics/Physics3DComponents.h"
#define GE_HAS_PHYSICS3D_COMPONENTS 1
#endif
#if __has_include("tilemap/TileMapComponents.h")
#include "tilemap/TileMapComponents.h"
#define GE_HAS_TILEMAP_COMPONENTS 1
#endif

#include <algorithm>
#include <exception>

namespace ge {

using json = nlohmann::json;

namespace {

json Vec2Json(const Vec2& v) { return json::array({v.x, v.y}); }
json Vec4Json(const Vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }

Vec2 Vec2From(const json& j, const Vec2& fallback) {
    if (!j.is_array() || j.size() < 2) return fallback;
    Vec2 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    return v;
}

Vec4 Vec4From(const json& j, const Vec4& fallback) {
    if (!j.is_array() || j.size() < 4) return fallback;
    Vec4 v = fallback;
    if (j[0].is_number()) v.x = j[0].get<float>();
    if (j[1].is_number()) v.y = j[1].get<float>();
    if (j[2].is_number()) v.z = j[2].get<float>();
    if (j[3].is_number()) v.w = j[3].get<float>();
    return v;
}

} // namespace

ComponentRegistry& ComponentRegistry::Get() {
    static ComponentRegistry instance;
    // Static local `instance` is accessible without capture (static storage duration).
    static const bool builtinsOnce = []() {
        instance.RegisterBuiltins();
        return true;
    }();
    (void)builtinsOnce;
    return instance;
}

void EnsureBuiltinComponentsRegistered() {
    static bool done = false;
    if (done) return;
    done = true;
    ComponentRegistry::Get().RegisterBuiltins();
}

void ComponentRegistry::Register(const std::string& className, Factory factory, ToJsonFn toJson,
                                 FromJsonFn fromJson) {
    m_entries[className] = Entry{std::move(factory), std::move(toJson), std::move(fromJson)};
}

bool ComponentRegistry::Has(const std::string& className) const {
    return m_entries.find(className) != m_entries.end();
}

std::unique_ptr<Component> ComponentRegistry::Create(const std::string& className) const {
    auto it = m_entries.find(className);
    if (it == m_entries.end() || !it->second.factory) return nullptr;
    return it->second.factory();
}

std::vector<std::string> ComponentRegistry::Names() const {
    std::vector<std::string> names;
    names.reserve(m_entries.size());
    for (const auto& kv : m_entries) names.push_back(kv.first);
    std::sort(names.begin(), names.end());
    return names;
}

json ComponentRegistry::ToJson(const Component& component) const {
    json j = json::object();
    j["type"] = component.ClassName();
    auto it = m_entries.find(component.ClassName());
    if (it != m_entries.end() && it->second.toJson) {
        it->second.toJson(component, j);
    }
    return j;
}

bool ComponentRegistry::ApplyJson(Component& component, const json& j) const {
    if (!j.is_object()) return false;
    auto it = m_entries.find(component.ClassName());
    if (it == m_entries.end() || !it->second.fromJson) return false;
    try {
        it->second.fromJson(component, j);
    } catch (const std::exception& e) {
        GE_WARNF("components", ErrorCode::SceneParseFailed,
                 "Component '%s' JSON has an invalid field type (%s); fields with bad types keep "
                 "their previous values",
                 component.ClassName().c_str(), e.what());
        return false;
    }
    return true;
}

std::unique_ptr<Component> ComponentRegistry::FromJson(const json& j) const {
    if (!j.is_object() || !j.contains("type") || !j["type"].is_string()) return nullptr;
    const std::string className = j["type"].get<std::string>();
    auto it = m_entries.find(className);
    if (it == m_entries.end()) {
        GE_WARNF("components", ErrorCode::SceneParseFailed,
                 "Unknown component type '%s' in JSON; skipped", className.c_str());
        return nullptr;
    }
    std::unique_ptr<Component> comp = it->second.factory();
    if (comp && it->second.fromJson) {
        try {
            it->second.fromJson(*comp, j);
        } catch (const std::exception& e) {
            GE_WARNF("components", ErrorCode::SceneParseFailed,
                     "Component '%s' JSON has an invalid field type (%s); component skipped",
                     className.c_str(), e.what());
            return nullptr;
        }
    }
    return comp;
}

void ComponentRegistry::RegisterBuiltins() {
    // ---- SpriteComponent ----
    Register(
        "SpriteComponent", [] { return std::make_unique<SpriteComponent>(); },
        [](const Component& c, json& j) {
            const auto& s = static_cast<const SpriteComponent&>(c);
            j["texture"] = s.texturePath;
            j["color"] = Vec4Json(s.color);
            j["size"] = Vec2Json(s.size);
            j["flipX"] = s.flipX;
            j["flipY"] = s.flipY;
            j["visible"] = s.visible;
        },
        [](Component& c, const json& j) {
            auto& s = static_cast<SpriteComponent&>(c);
            s.texturePath = j.value("texture", std::string());
            if (j.contains("color")) s.color = Vec4From(j["color"], s.color);
            if (j.contains("size")) s.size = Vec2From(j["size"], s.size);
            s.flipX = j.value("flipX", false);
            s.flipY = j.value("flipY", false);
            s.visible = j.value("visible", true);
        });

    // ---- TileMapComponent ----
#ifdef GE_TILEMAP_COMPONENT_V2
    // GEngine 4.1 tile map module: TileMapComponent.cpp owns the full JSON (map project
    // reference, layers, collision flags, legacy rows/cols/tiles round-trip).
    Register(
        "TileMapComponent", [] { return std::make_unique<TileMapComponent>(); },
        [](const Component& c, json& j) {
            WriteTileMapComponentFields(static_cast<const TileMapComponent&>(c), j);
        },
        [](Component& c, const json& j) {
            ReadTileMapComponentFields(static_cast<TileMapComponent&>(c), j);
        });
#else
    Register(
        "TileMapComponent", [] { return std::make_unique<TileMapComponent>(); },
        [](const Component& c, json& j) {
            const auto& t = static_cast<const TileMapComponent&>(c);
            j["columns"] = t.columns;
            j["rows"] = t.rows;
            j["cellSize"] = Vec2Json(t.cellSize);
            j["color"] = Vec4Json(t.color);
            j["visible"] = t.visible;
            j["tiles"] = t.tiles;
        },
        [](Component& c, const json& j) {
            auto& t = static_cast<TileMapComponent&>(c);
            t.columns = j.value("columns", t.columns);
            t.rows = j.value("rows", t.rows);
            if (j.contains("cellSize")) t.cellSize = Vec2From(j["cellSize"], t.cellSize);
            if (j.contains("color")) t.color = Vec4From(j["color"], t.color);
            t.visible = j.value("visible", t.visible);
            if (j.contains("tiles") && j["tiles"].is_array()) {
                t.tiles.clear();
                for (const auto& cell : j["tiles"]) {
                    t.tiles.push_back(cell.is_string() ? cell.get<std::string>() : std::string());
                }
                t.Resize(t.columns, t.rows);
            }
        });
#endif

    // ---- SpriteAnimationComponent ----
    Register(
        "SpriteAnimationComponent", [] { return std::make_unique<SpriteAnimationComponent>(); },
        [](const Component& c, json& j) {
            const auto& a = static_cast<const SpriteAnimationComponent&>(c);
            j["frames"] = a.frames;
            j["fps"] = a.fps;
            j["loop"] = a.loop;
            j["playing"] = a.playing;
            j["startFrame"] = a.startFrame;
        },
        [](Component& c, const json& j) {
            auto& a = static_cast<SpriteAnimationComponent&>(c);
            if (j.contains("frames") && j["frames"].is_array()) {
                a.frames.clear();
                for (const auto& f : j["frames"]) {
                    if (f.is_string()) a.frames.push_back(f.get<std::string>());
                }
            }
            a.fps = j.value("fps", a.fps);
            a.loop = j.value("loop", a.loop);
            a.playing = j.value("playing", a.playing);
            a.startFrame = j.value("startFrame", a.startFrame);
        });

    // ---- MeshComponent ----
    Register(
        "MeshComponent", [] { return std::make_unique<MeshComponent>(); },
        [](const Component& c, json& j) {
            const auto& m = static_cast<const MeshComponent&>(c);
            j["mesh"] = m.meshPath;
            j["color"] = Vec4Json(m.color);
            j["visible"] = m.visible;
        },
        [](Component& c, const json& j) {
            auto& m = static_cast<MeshComponent&>(c);
            m.meshPath = j.value("mesh", std::string());
            if (j.contains("color")) m.color = Vec4From(j["color"], m.color);
            m.visible = j.value("visible", true);
        });

    // ---- MaterialComponent ----
    Register(
        "MaterialComponent", [] { return std::make_unique<MaterialComponent>(); },
        [](const Component& c, json& j) {
            const auto& m = static_cast<const MaterialComponent&>(c);
            j["material"] = m.materialPath;
            j["shader"] = m.shaderPath;
            j["albedoTexture"] = m.albedoTexture;
            j["albedoTint"] = Vec4Json(m.albedoTint);
            j["tiling"] = Vec2Json(m.tiling);
            j["uvOffset"] = Vec2Json(m.uvOffset);
            j["metallic"] = m.metallic;
            j["roughness"] = m.roughness;
            j["emissive"] = m.emissive;
        },
        [](Component& c, const json& j) {
            auto& m = static_cast<MaterialComponent&>(c);
            m.materialPath = j.value("material", std::string());
            m.shaderPath = j.value("shader", std::string());
            m.albedoTexture = j.value("albedoTexture", std::string());
            if (j.contains("albedoTint")) m.albedoTint = Vec4From(j["albedoTint"], m.albedoTint);
            if (j.contains("tiling")) m.tiling = Vec2From(j["tiling"], m.tiling);
            if (j.contains("uvOffset")) m.uvOffset = Vec2From(j["uvOffset"], m.uvOffset);
            m.metallic = j.value("metallic", m.metallic);
            m.roughness = j.value("roughness", m.roughness);
            m.emissive = j.value("emissive", m.emissive);
        });

    // ---- LightComponent ----
#ifdef GE_LIGHT_COMPONENT_V2
    // GEngine 4.1 lighting module: LightComponent.cpp owns the extended JSON (spot lights,
    // shadows, range/attenuation, ambient/exposure presets).
    Register(
        "LightComponent", [] { return std::make_unique<LightComponent>(); },
        [](const Component& c, json& j) {
            WriteLightComponentFields(static_cast<const LightComponent&>(c), j);
        },
        [](Component& c, const json& j) {
            ReadLightComponentFields(static_cast<LightComponent&>(c), j);
        });
#else
    Register(
        "LightComponent", [] { return std::make_unique<LightComponent>(); },
        [](const Component& c, json& j) {
            const auto& l = static_cast<const LightComponent&>(c);
            j["lightType"] = static_cast<int>(l.type);
            j["color"] = json::array({l.color.x, l.color.y, l.color.z});
            j["intensity"] = l.intensity;
            j["radius"] = l.radius;
        },
        [](Component& c, const json& j) {
            auto& l = static_cast<LightComponent&>(c);
            l.type = static_cast<LightType>(j.value("lightType", static_cast<int>(l.type)));
            if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) {
                l.color.x = j["color"][0].get<float>();
                l.color.y = j["color"][1].get<float>();
                l.color.z = j["color"][2].get<float>();
            }
            l.intensity = j.value("intensity", l.intensity);
            l.radius = j.value("radius", l.radius);
        });
#endif

    // ---- CameraComponent ----
    Register(
        "CameraComponent", [] { return std::make_unique<CameraComponent>(); },
        [](const Component& c, json& j) {
            const auto& cam = static_cast<const CameraComponent&>(c);
            j["orthographic"] = cam.orthographic;
            j["orthoSize"] = cam.orthoSize;
            j["fovY"] = cam.fovY;
            j["near"] = cam.nearZ;
            j["far"] = cam.farZ;
            j["clearColor"] = Vec4Json(cam.clearColor);
            j["primary"] = cam.primary;
        },
        [](Component& c, const json& j) {
            auto& cam = static_cast<CameraComponent&>(c);
            cam.orthographic = j.value("orthographic", cam.orthographic);
            cam.orthoSize = j.value("orthoSize", cam.orthoSize);
            cam.fovY = j.value("fovY", cam.fovY);
            cam.nearZ = j.value("near", cam.nearZ);
            cam.farZ = j.value("far", cam.farZ);
            if (j.contains("clearColor")) cam.clearColor = Vec4From(j["clearColor"], cam.clearColor);
            cam.primary = j.value("primary", cam.primary);
        });

    // ---- RigidBody2DComponent ----
    Register(
        "RigidBody2DComponent", [] { return std::make_unique<RigidBody2DComponent>(); },
        [](const Component& c, json& j) {
            const auto& rb = static_cast<const RigidBody2DComponent&>(c);
            j["bodyType"] = static_cast<int>(rb.bodyType);
            j["gravityScale"] = rb.gravityScale;
            j["linearDamping"] = rb.linearDamping;
            j["angularDamping"] = rb.angularDamping;
            j["fixedRotation"] = rb.fixedRotation;
            j["bullet"] = rb.bullet;
        },
        [](Component& c, const json& j) {
            auto& rb = static_cast<RigidBody2DComponent&>(c);
            rb.bodyType = static_cast<BodyType2D>(j.value("bodyType", static_cast<int>(rb.bodyType)));
            rb.gravityScale = j.value("gravityScale", rb.gravityScale);
            rb.linearDamping = j.value("linearDamping", rb.linearDamping);
            rb.angularDamping = j.value("angularDamping", rb.angularDamping);
            rb.fixedRotation = j.value("fixedRotation", rb.fixedRotation);
            rb.bullet = j.value("bullet", rb.bullet);
        });

    // ---- BoxCollider2D ----
    Register(
        "BoxCollider2D", [] { return std::make_unique<BoxCollider2D>(); },
        [](const Component& c, json& j) {
            const auto& col = static_cast<const BoxCollider2D&>(c);
            j["size"] = Vec2Json(col.size);
            j["offset"] = Vec2Json(col.offset);
            j["trigger"] = col.trigger;
            j["density"] = col.density;
            j["friction"] = col.friction;
            j["restitution"] = col.restitution;
            j["category"] = static_cast<int>(col.category);
            j["mask"] = static_cast<int>(col.mask);
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<BoxCollider2D&>(c);
            if (j.contains("size")) col.size = Vec2From(j["size"], col.size);
            if (j.contains("offset")) col.offset = Vec2From(j["offset"], col.offset);
            col.trigger = j.value("trigger", col.trigger);
            col.density = j.value("density", col.density);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
            col.category = static_cast<uint16_t>(j.value("category", static_cast<int>(col.category)));
            col.mask = static_cast<uint16_t>(j.value("mask", static_cast<int>(col.mask)));
        });

    // ---- CircleCollider2D ----
    Register(
        "CircleCollider2D", [] { return std::make_unique<CircleCollider2D>(); },
        [](const Component& c, json& j) {
            const auto& col = static_cast<const CircleCollider2D&>(c);
            j["radius"] = col.radius;
            j["offset"] = Vec2Json(col.offset);
            j["trigger"] = col.trigger;
            j["density"] = col.density;
            j["friction"] = col.friction;
            j["restitution"] = col.restitution;
            j["category"] = static_cast<int>(col.category);
            j["mask"] = static_cast<int>(col.mask);
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<CircleCollider2D&>(c);
            col.radius = j.value("radius", col.radius);
            if (j.contains("offset")) col.offset = Vec2From(j["offset"], col.offset);
            col.trigger = j.value("trigger", col.trigger);
            col.density = j.value("density", col.density);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
            col.category = static_cast<uint16_t>(j.value("category", static_cast<int>(col.category)));
            col.mask = static_cast<uint16_t>(j.value("mask", static_cast<int>(col.mask)));
        });

    // ---- AudioSourceComponent ----
    Register(
        "AudioSourceComponent", [] { return std::make_unique<AudioSourceComponent>(); },
        [](const Component& c, json& j) {
            const auto& a = static_cast<const AudioSourceComponent&>(c);
            j["clip"] = a.clipPath;
            j["loop"] = a.loop;
            j["volume"] = a.volume;
            j["playOnStart"] = a.playOnStart;
        },
        [](Component& c, const json& j) {
            auto& a = static_cast<AudioSourceComponent&>(c);
            a.clipPath = j.value("clip", std::string());
            a.loop = j.value("loop", a.loop);
            a.volume = j.value("volume", a.volume);
            a.playOnStart = j.value("playOnStart", a.playOnStart);
        });

    // ---- BehaviorComponent (GEBehavior 预设行为：旋转 / 悬浮 / 巡逻 / 追逐 / 键盘移动…) ----
    Register(
        "BehaviorComponent", [] { return std::make_unique<BehaviorComponent>(); },
        [](const Component& c, json& j) {
            const auto& b = static_cast<const BehaviorComponent&>(c);
            j["behavior"] = b.behavior;
            j["axis"] = json::array({b.axis.x, b.axis.y, b.axis.z});
            j["speed"] = b.speed;
            j["amplitude"] = b.amplitude;
            j["frequency"] = b.frequency;
            j["distance"] = b.distance;
            j["stopDistance"] = b.stopDistance;
            j["lifetime"] = b.lifetime;
            j["targetName"] = b.targetName;
        },
        [](Component& c, const json& j) {
            auto& b = static_cast<BehaviorComponent&>(c);
            b.behavior = j.value("behavior", b.behavior);
            if (j.contains("axis") && j["axis"].is_array() && j["axis"].size() >= 3) {
                b.axis.x = j["axis"][0].get<float>();
                b.axis.y = j["axis"][1].get<float>();
                b.axis.z = j["axis"][2].get<float>();
            }
            b.speed = j.value("speed", b.speed);
            b.amplitude = j.value("amplitude", b.amplitude);
            b.frequency = j.value("frequency", b.frequency);
            b.distance = j.value("distance", b.distance);
            b.stopDistance = j.value("stopDistance", b.stopDistance);
            b.lifetime = j.value("lifetime", b.lifetime);
            b.targetName = j.value("targetName", b.targetName);
        });

    // ---- EventSheetComponent (GESheet 事件表：规则 + 动作) ----
    Register(
        "EventSheetComponent", [] { return std::make_unique<EventSheetComponent>(); },
        [](const Component& c, json& j) {
            const auto& s = static_cast<const EventSheetComponent&>(c);
            json rulesJson = json::array();
            for (const auto& r : s.rules) {
                json rj = json::object();
                rj["event"] = r.event;
                rj["param"] = r.param;
                rj["value"] = r.value;
                rj["enabled"] = r.enabled;
                json acts = json::array();
                for (const auto& a : r.actions) {
                    acts.push_back(json{{"type", a.type}, {"target", a.target}, {"x", a.x},
                                        {"y", a.y}, {"z", a.z}, {"text", a.text}});
                }
                rj["actions"] = acts;
                rulesJson.push_back(rj);
            }
            j["rules"] = rulesJson;
        },
        [](Component& c, const json& j) {
            auto& s = static_cast<EventSheetComponent&>(c);
            s.rules.clear();
            if (j.contains("rules") && j["rules"].is_array()) {
                for (const auto& rj : j["rules"]) {
                    if (!rj.is_object()) continue;
                    SheetRule r;
                    r.event = rj.value("event", r.event);
                    r.param = rj.value("param", r.param);
                    r.value = rj.value("value", r.value);
                    r.enabled = rj.value("enabled", r.enabled);
                    if (rj.contains("actions") && rj["actions"].is_array()) {
                        for (const auto& aj : rj["actions"]) {
                            if (!aj.is_object()) continue;
                            SheetAction a;
                            a.type = aj.value("type", a.type);
                            a.target = aj.value("target", a.target);
                            a.x = aj.value("x", a.x);
                            a.y = aj.value("y", a.y);
                            a.z = aj.value("z", a.z);
                            a.text = aj.value("text", a.text);
                            r.actions.push_back(a);
                        }
                    }
                    s.rules.push_back(r);
                }
            }
        });

    // ---- GEngine 4.1 module components ----
#if defined(GE_HAS_ANIMATION_COMPONENTS) && GE_HAS_ANIMATION_COMPONENTS
    RegisterAnimationComponents(*this);
#endif
#if defined(GE_HAS_PHYSICS3D_COMPONENTS) && GE_HAS_PHYSICS3D_COMPONENTS
    RegisterPhysics3DComponents(*this);
#endif
#if defined(GE_HAS_TILEMAP_COMPONENTS) && GE_HAS_TILEMAP_COMPONENTS
    RegisterTileMapComponents(*this);
#endif
}

} // namespace ge
