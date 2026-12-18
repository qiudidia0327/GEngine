#include "components/ComponentRegistry.h"

#include "components/AudioSourceComponent.h"
#include "components/CameraComponent.h"
#include "components/Collider2D.h"
#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"

#include <algorithm>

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
    it->second.fromJson(component, j);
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
    if (comp && it->second.fromJson) it->second.fromJson(*comp, j);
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
            if (j.contains("albedoTint")) m.albedoTint = Vec4From(j["albedoTint"], m.albedoTint);
            if (j.contains("tiling")) m.tiling = Vec2From(j["tiling"], m.tiling);
            if (j.contains("uvOffset")) m.uvOffset = Vec2From(j["uvOffset"], m.uvOffset);
            m.metallic = j.value("metallic", m.metallic);
            m.roughness = j.value("roughness", m.roughness);
            m.emissive = j.value("emissive", m.emissive);
        });

    // ---- LightComponent ----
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
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<BoxCollider2D&>(c);
            if (j.contains("size")) col.size = Vec2From(j["size"], col.size);
            if (j.contains("offset")) col.offset = Vec2From(j["offset"], col.offset);
            col.trigger = j.value("trigger", col.trigger);
            col.density = j.value("density", col.density);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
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
        },
        [](Component& c, const json& j) {
            auto& col = static_cast<CircleCollider2D&>(c);
            col.radius = j.value("radius", col.radius);
            if (j.contains("offset")) col.offset = Vec2From(j["offset"], col.offset);
            col.trigger = j.value("trigger", col.trigger);
            col.density = j.value("density", col.density);
            col.friction = j.value("friction", col.friction);
            col.restitution = j.value("restitution", col.restitution);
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
}

} // namespace ge
