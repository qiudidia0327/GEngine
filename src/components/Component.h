#pragma once

#include <memory>
#include <string>

namespace ge {

class Node;

enum class ComponentType : int {
    Unknown = 0,
    Sprite = 1,
    Mesh = 2,
    Camera = 3,
    RigidBody = 4,
    BoxCollider = 5,
    CircleCollider = 6,
    AudioSource = 7,
    Script = 8,
    Material = 9,
    Light = 10,
};

// Base class for all components attached to a Node.
class Component {
public:
    virtual ~Component() = default;

    ComponentType Type() const { return m_type; }
    // Stable class name used by serialization / editor (e.g. "SpriteComponent").
    const std::string& ClassName() const { return m_className; }
    Node* GetNode() const { return m_node; }
    bool IsEnabled() const { return m_enabled; }
    void SetEnabled(bool enabled) { m_enabled = enabled; }

    // Called by Node when attached/detached.
    void AttachTo(Node* node);
    void Detach();

    virtual void OnAttach() {}
    virtual void OnDetach() {}
    virtual void OnFixedUpdate(float fixedDt) { (void)fixedDt; }
    virtual void OnUpdate(float dt) { (void)dt; }

protected:
    ComponentType m_type = ComponentType::Unknown;
    std::string m_className = "Component";
    Node* m_node = nullptr;
    bool m_enabled = true;
};

} // namespace ge
