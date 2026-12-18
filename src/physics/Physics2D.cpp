#include "physics/Physics2D.h"

#include "components/Collider2D.h"
#include "components/RigidBody2DComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scene/Node.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace ge {

namespace {
struct ContactEvent {
    enum class Kind { Enter, Stay, Exit } kind;
    Collider2D* a = nullptr;
    Collider2D* b = nullptr;
};

Collider2D* ColliderFromFixture(b2Fixture* fixture) {
    if (fixture == nullptr) return nullptr;
    return reinterpret_cast<Collider2D*>(fixture->GetUserData().pointer);
}

b2BodyType ToBox2DType(BodyType2D type) {
    switch (type) {
        case BodyType2D::Static: return b2_staticBody;
        case BodyType2D::Kinematic: return b2_kinematicBody;
        case BodyType2D::Dynamic:
        default: return b2_dynamicBody;
    }
}
} // namespace

struct Physics2D::Impl {
    struct Listener : b2ContactListener {
        Impl* owner = nullptr;

        struct ActiveContact {
            Collider2D* a = nullptr;
            Collider2D* b = nullptr;
        };

        std::unordered_map<b2Contact*, ActiveContact> active;
        std::vector<ContactEvent> events;

        void BeginContact(b2Contact* contact) override {
            Collider2D* a = ColliderFromFixture(contact->GetFixtureA());
            Collider2D* b = ColliderFromFixture(contact->GetFixtureB());
            if (a == nullptr || b == nullptr) return;
            active[contact] = ActiveContact{a, b};
            events.push_back({ContactEvent::Kind::Enter, a, b});
        }

        void EndContact(b2Contact* contact) override {
            auto it = active.find(contact);
            Collider2D* a = ColliderFromFixture(contact->GetFixtureA());
            Collider2D* b = ColliderFromFixture(contact->GetFixtureB());
            if (it != active.end()) {
                a = it->second.a;
                b = it->second.b;
                active.erase(it);
            }
            if (a == nullptr || b == nullptr) return;
            events.push_back({ContactEvent::Kind::Exit, a, b});
        }

        void PreSolve(b2Contact*, const b2Manifold*) override {}

        void PostSolve(b2Contact*, const b2ContactImpulse*) override {}
    };

    b2World* world = nullptr;
    Vec2 gravity{0.0f, -9.81f};
    uint64_t stepCount = 0;
    std::unordered_map<Node*, b2Body*> bodies; // node -> owned body
    Listener listener;

    void DispatchContact(Collider2D* a, Collider2D* b) {
        if (a == nullptr || b == nullptr) return;
        Node* nodeA = a->GetNode();
        Node* nodeB = b->GetNode();
        const bool isTrigger = a->IsTrigger() || b->IsTrigger();
        if (isTrigger) {
            if (a->onTriggerEnter) a->onTriggerEnter(nodeB);
            if (b->onTriggerEnter) b->onTriggerEnter(nodeA);
        } else {
            if (a->onCollisionEnter) a->onCollisionEnter(nodeB);
            if (b->onCollisionEnter) b->onCollisionEnter(nodeA);
        }
    }

    void DispatchStay(Collider2D* a, Collider2D* b) {
        if (a == nullptr || b == nullptr) return;
        Node* nodeA = a->GetNode();
        Node* nodeB = b->GetNode();
        const bool isTrigger = a->IsTrigger() || b->IsTrigger();
        if (isTrigger) {
            if (a->onTriggerStay) a->onTriggerStay(nodeB);
            if (b->onTriggerStay) b->onTriggerStay(nodeA);
        } else {
            if (a->onCollisionStay) a->onCollisionStay(nodeB);
            if (b->onCollisionStay) b->onCollisionStay(nodeA);
        }
    }

    void DispatchExit(Collider2D* a, Collider2D* b) {
        if (a == nullptr || b == nullptr) return;
        Node* nodeA = a->GetNode();
        Node* nodeB = b->GetNode();
        const bool isTrigger = a->IsTrigger() || b->IsTrigger();
        if (isTrigger) {
            if (a->onTriggerExit) a->onTriggerExit(nodeB);
            if (b->onTriggerExit) b->onTriggerExit(nodeA);
        } else {
            if (a->onCollisionExit) a->onCollisionExit(nodeB);
            if (b->onCollisionExit) b->onCollisionExit(nodeA);
        }
    }
};

Physics2D& Physics2D::Get() {
    static Physics2D instance;
    return instance;
}

Physics2D::Physics2D() : m_impl(std::make_unique<Impl>()) {}
Physics2D::~Physics2D() { Shutdown(); }

void Physics2D::Initialize(const Vec2& gravity) {
    if (m_impl->world != nullptr) {
        Shutdown();
    }
    m_impl->gravity = gravity;
    m_impl->world = new b2World(b2Vec2(gravity.x, gravity.y));
    m_impl->listener.owner = m_impl.get();
    m_impl->world->SetContactListener(&m_impl->listener);
    m_impl->stepCount = 0;
}

void Physics2D::Shutdown() {
    if (m_impl->world != nullptr) {
        Clear();
        delete m_impl->world;
        m_impl->world = nullptr;
    }
    m_impl->listener.active.clear();
    m_impl->listener.events.clear();
}

bool Physics2D::IsInitialized() const { return m_impl->world != nullptr; }

b2World* Physics2D::World() const { return m_impl->world; }

void Physics2D::SetGravity(const Vec2& gravity) {
    m_impl->gravity = gravity;
    if (m_impl->world != nullptr) m_impl->world->SetGravity(b2Vec2(gravity.x, gravity.y));
}

Vec2 Physics2D::Gravity() const { return m_impl->gravity; }

b2Body* Physics2D::GetBody(const Node* node) const {
    if (node == nullptr) return nullptr;
    auto it = m_impl->bodies.find(const_cast<Node*>(node));
    return it == m_impl->bodies.end() ? nullptr : it->second;
}

void Physics2D::DestroyBodyForNode(Node* node) {
    if (node == nullptr || m_impl->world == nullptr) return;
    auto it = m_impl->bodies.find(node);
    if (it == m_impl->bodies.end()) return;
    b2Body* body = it->second;
    m_impl->bodies.erase(it);
    m_impl->world->DestroyBody(body);
}

b2Body* Physics2D::RebuildBodyForNode(Node* node) {
    if (node == nullptr || m_impl->world == nullptr) return nullptr;
    DestroyBodyForNode(node);

    RigidBody2DComponent* rb = node->GetComponent<RigidBody2DComponent>();
    std::vector<Collider2D*> colliders;
    for (const auto& comp : node->Components()) {
        if (comp && comp->IsEnabled() && dynamic_cast<Collider2D*>(comp.get()) != nullptr) {
            Collider2D* c = static_cast<Collider2D*>(comp.get());
            colliders.push_back(c);
        }
    }
    if (rb == nullptr && colliders.empty()) return nullptr;

    b2BodyDef def;
    def.type = rb != nullptr ? ToBox2DType(rb->bodyType) : b2_staticBody;
    const Vec3 worldPos = node->WorldPosition();
    def.position.Set(worldPos.x, worldPos.y);
    def.angle = node->RotationEuler().z * kDegToRad;
    if (rb != nullptr) {
        def.gravityScale = rb->gravityScale;
        def.linearDamping = rb->linearDamping;
        def.angularDamping = rb->angularDamping;
        def.fixedRotation = rb->fixedRotation;
        def.bullet = rb->bullet;
    }
    def.userData.pointer = reinterpret_cast<uintptr_t>(node);
    b2Body* body = m_impl->world->CreateBody(&def);
    for (Collider2D* c : colliders) {
        c->CreateFixture(body);
    }
    m_impl->bodies[node] = body;
    return body;
}

void Physics2D::Step(float fixedDt) {
    if (m_impl->world == nullptr) return;
    if (fixedDt <= 0.0f) return;

    m_impl->world->Step(fixedDt, 8, 3);
    ++m_impl->stepCount;

    // Stay events: every contact still active after the step is still touching. This works for
    // both solid contacts and sensors (sensors do not receive PreSolve callbacks with manifolds).
    for (auto& kv : m_impl->listener.active) {
        m_impl->listener.events.push_back(
            {ContactEvent::Kind::Stay, kv.second.a, kv.second.b});
    }
    // Dispatch queued contact events after the step (Box2D forbids world mutation in callbacks).
    std::vector<ContactEvent> events;
    events.swap(m_impl->listener.events);
    for (const ContactEvent& ev : events) {
        switch (ev.kind) {
            case ContactEvent::Kind::Enter: m_impl->DispatchContact(ev.a, ev.b); break;
            case ContactEvent::Kind::Stay: m_impl->DispatchStay(ev.a, ev.b); break;
            case ContactEvent::Kind::Exit: m_impl->DispatchExit(ev.a, ev.b); break;
        }
    }

    // Sync dynamic/kinematic bodies back to node transforms.
    for (auto& kv : m_impl->bodies) {
        Node* node = kv.first;
        b2Body* body = kv.second;
        if (node == nullptr || body == nullptr) continue;
        if (body->GetType() == b2_staticBody) continue;
        const b2Vec2 pos = body->GetPosition();
        const float angleDeg = body->GetAngle() * kRadToDeg;
        Vec3 p = node->Position();
        p.x = pos.x;
        p.y = pos.y;
        node->SetPosition(p);
        Vec3 r = node->RotationEuler();
        r.z = angleDeg;
        node->SetRotationEuler(r);
    }
}

uint64_t Physics2D::StepCount() const { return m_impl->stepCount; }

int Physics2D::BodyCount() const { return static_cast<int>(m_impl->bodies.size()); }

void Physics2D::Clear() {
    if (m_impl->world == nullptr) return;
    for (auto& kv : m_impl->bodies) {
        if (kv.second != nullptr) m_impl->world->DestroyBody(kv.second);
    }
    m_impl->bodies.clear();
    m_impl->listener.active.clear();
    m_impl->listener.events.clear();
}

} // namespace ge
