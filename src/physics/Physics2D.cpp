#include "physics/Physics2D.h"

#include "components/Collider2D.h"
#include "components/RigidBody2DComponent.h"
#include "components/TileMapComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scene/Node.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ge {

namespace {
struct ContactEvent {
    enum class Kind { Enter, Stay, Exit } kind;
    Collider2D* a = nullptr;
    Collider2D* b = nullptr;
};

// Tile static fixtures carry this sentinel (not a Collider2D*) so contact/raycast
// code can distinguish them from real collider fixtures.
constexpr uintptr_t kTileFixtureUserData = 0x544D41504658544Cu; // "TMAPFXTC"

Collider2D* ColliderFromFixture(b2Fixture* fixture) {
    if (fixture == nullptr) return nullptr;
    const uintptr_t ud = fixture->GetUserData().pointer;
    if (ud == kTileFixtureUserData) return nullptr;
    return reinterpret_cast<Collider2D*>(ud);
}

b2BodyType ToBox2DType(BodyType2D type) {
    switch (type) {
        case BodyType2D::Static: return b2_staticBody;
        case BodyType2D::Kinematic: return b2_kinematicBody;
        case BodyType2D::Dynamic:
        default: return b2_dynamicBody;
    }
}

// Collects the nearest non-ignored fixture along a ray (Box2D clips the ray at each hit).
class RayCastCallbackImpl : public b2RayCastCallback {
public:
    Node* ignoreNode = nullptr;
    uint16_t categoryMask = 0xFFFF;
    Collider2D* hitCollider = nullptr;
    Node* hitNode = nullptr; // fixtures without a Collider2D userData (tile boxes)
    b2Vec2 hitPoint{0.0f, 0.0f};
    b2Vec2 hitNormal{1.0f, 0.0f};

    float ReportFixture(b2Fixture* fixture, const b2Vec2& point, const b2Vec2& normal,
                        float fraction) override {
        if (fixture == nullptr ||
            (fixture->GetType() != b2Shape::e_polygon &&
             fixture->GetType() != b2Shape::e_circle &&
             fixture->GetType() != b2Shape::e_edge)) {
            return -1.0f; // continue
        }
        const b2Filter filter = fixture->GetFilterData();
        if ((filter.categoryBits & categoryMask) == 0) return -1.0f;
        Collider2D* col = ColliderFromFixture(fixture);
        if (col != nullptr) {
            if (ignoreNode != nullptr && col->GetNode() == ignoreNode) return -1.0f;
            hitCollider = col;
        } else {
            // Tile static boxes carry the TileMapComponent* as userData; the owning node is
            // stored on the body userData.
            b2Body* body = fixture->GetBody();
            Node* bodyNode = body != nullptr
                                 ? reinterpret_cast<Node*>(body->GetUserData().pointer)
                                 : nullptr;
            if (ignoreNode != nullptr && bodyNode == ignoreNode) return -1.0f;
            hitNode = bodyNode;
        }
        hitPoint = point;
        hitNormal = normal;
        return fraction; // clip the ray so only nearer hits are reported afterwards
    }
};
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
        // Set while a body is being destroyed: Box2D fires EndContact synchronously from
        // DestroyBody, but the collider that owns that fixture may already be going away.
        bool suppressEvents = false;

        void BeginContact(b2Contact* contact) override {
            if (suppressEvents) return;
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
            if (suppressEvents) return;
            if (a == nullptr || b == nullptr) return;
            events.push_back({ContactEvent::Kind::Exit, a, b});
        }

        // Drops every queued/active contact that references a collider which is about to die.
        void PurgeCollider(Collider2D* c) {
            if (c == nullptr) return;
            for (auto it = active.begin(); it != active.end();) {
                if (it->second.a == c || it->second.b == c) {
                    it = active.erase(it);
                } else {
                    ++it;
                }
            }
            events.erase(std::remove_if(events.begin(), events.end(),
                                        [c](const ContactEvent& e) { return e.a == c || e.b == c; }),
                         events.end());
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
    // Remember the node's colliders: queued contact events and active-contact pairs keep raw
    // Collider2D* pointers that would dangle once the component is destroyed (e.g. a node that
    // was touching something when it got removed, or a deferred destroy from Lua).
    std::vector<Collider2D*> colliders;
    for (const auto& comp : node->Components()) {
        if (auto* c = dynamic_cast<Collider2D*>(comp.get())) colliders.push_back(c);
    }
    m_impl->bodies.erase(it);
    m_impl->listener.suppressEvents = true;
    m_impl->world->DestroyBody(body);
    m_impl->listener.suppressEvents = false;
    for (Collider2D* c : colliders) m_impl->listener.PurgeCollider(c);
}

b2Body* Physics2D::RebuildBodyForNode(Node* node) {
    if (node == nullptr || m_impl->world == nullptr) return nullptr;
    DestroyBodyForNode(node);

    RigidBody2DComponent* rb = node->GetComponent<RigidBody2DComponent>();
    TileMapComponent* tileMap = node->GetComponent<TileMapComponent>();
    std::vector<Collider2D*> colliders;
    for (const auto& comp : node->Components()) {
        if (comp && comp->IsEnabled() && dynamic_cast<Collider2D*>(comp.get()) != nullptr) {
            Collider2D* c = static_cast<Collider2D*>(comp.get());
            colliders.push_back(c);
        }
    }
    // A tile map with collision enabled also needs a body even without RigidBody2D/colliders.
    const bool wantsTileBody = tileMap != nullptr && tileMap->collisionEnabled;
    if (rb == nullptr && colliders.empty() && !wantsTileBody) return nullptr;

    b2BodyDef def;
    def.type = rb != nullptr ? ToBox2DType(rb->bodyType) : b2_staticBody;
    const Vec3 worldPos = node->WorldPosition();
    def.position.Set(worldPos.x, worldPos.y);
    // World rotation (includes parent rotation), not the node's local Euler z.
    const Mat4& worldMatrix = node->WorldMatrix();
    def.angle = std::atan2(worldMatrix.At(1, 0), worldMatrix.At(0, 0));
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
    // Re-attach tile static fixtures after the body was rebuilt (DestroyBodyForNode removed
    // them together with the old body). RebuildCollision is a no-op when collision is off.
    if (tileMap != nullptr) tileMap->RebuildCollision();
    return body;
}

b2Body* Physics2D::EnsureBodyForNode(Node* node) {
    if (node == nullptr || m_impl->world == nullptr) return nullptr;
    if (b2Body* existing = GetBody(node)) return existing;
    b2BodyDef def;
    def.type = b2_staticBody;
    const Vec3 worldPos = node->WorldPosition();
    def.position.Set(worldPos.x, worldPos.y);
    const Mat4& worldMatrix = node->WorldMatrix();
    def.angle = std::atan2(worldMatrix.At(1, 0), worldMatrix.At(0, 0));
    def.userData.pointer = reinterpret_cast<uintptr_t>(node);
    b2Body* body = m_impl->world->CreateBody(&def);
    m_impl->bodies[node] = body;
    return body;
}

void Physics2D::RemoveNodeFixtures(Node* node, void* marker) {
    if (node == nullptr || m_impl->world == nullptr) return;
    b2Body* body = GetBody(node);
    if (body == nullptr) return;
    for (b2Fixture* fixture = body->GetFixtureList(); fixture != nullptr;) {
        b2Fixture* next = fixture->GetNext();
        const uintptr_t ud = fixture->GetUserData().pointer;
        if (ud == kTileFixtureUserData ||
            (marker != nullptr && ud == reinterpret_cast<uintptr_t>(marker))) {
            body->DestroyFixture(fixture);
        }
        fixture = next;
    }
}

void Physics2D::SetNodeStaticBoxes(Node* node, void* marker,
                                   const std::vector<StaticBoxRect>& boxes,
                                   uint16_t categoryBits) {
    if (node == nullptr || marker == nullptr || m_impl->world == nullptr) return;
    b2Body* body = EnsureBodyForNode(node);
    if (body == nullptr) return;
    RemoveNodeFixtures(node, marker);
    for (const StaticBoxRect& box : boxes) {
        if (box.halfSize.x <= 0.0f || box.halfSize.y <= 0.0f) continue;
        b2PolygonShape shape;
        shape.SetAsBox(box.halfSize.x, box.halfSize.y,
                       b2Vec2(box.center.x, box.center.y), 0.0f);
        b2FixtureDef def;
        def.shape = &shape;
        def.density = 0.0f;
        def.friction = 0.6f;
        def.restitution = 0.0f;
        def.filter.categoryBits = categoryBits;
        def.filter.maskBits = 0xFFFF;
        def.userData.pointer = kTileFixtureUserData;
        body->CreateFixture(&def);
    }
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

    // Sync dynamic/kinematic bodies back to node transforms (world -> local when parented).
    for (auto& kv : m_impl->bodies) {
        Node* node = kv.first;
        b2Body* body = kv.second;
        if (node == nullptr || body == nullptr) continue;
        if (body->GetType() == b2_staticBody) continue;
        const b2Vec2 pos = body->GetPosition();
        const float worldAngleDeg = body->GetAngle() * kRadToDeg;
        Node* parent = node->Parent();
        if (parent == nullptr) {
            Vec3 p = node->Position();
            p.x = pos.x;
            p.y = pos.y;
            node->SetPosition(p);
            Vec3 r = node->RotationEuler();
            r.z = worldAngleDeg;
            node->SetRotationEuler(r);
        } else {
            const Mat4& parentWorld = parent->WorldMatrix();
            const Vec3 worldPos{pos.x, pos.y, node->WorldPosition().z};
            node->SetPosition(parentWorld.Inverse().TransformPoint(worldPos));
            const float parentAngleDeg = std::atan2(parentWorld.At(1, 0), parentWorld.At(0, 0)) * kRadToDeg;
            Vec3 r = node->RotationEuler();
            r.z = worldAngleDeg - parentAngleDeg;
            node->SetRotationEuler(r);
        }
    }
}

Node* Physics2D::Raycast(const Vec2& from, const Vec2& to, Node* ignore, Vec2* outHitPoint,
                         Vec2* outNormal, uint16_t categoryMask) const {
    if (!m_impl || m_impl->world == nullptr) return nullptr;
    RayCastCallbackImpl cb;
    cb.ignoreNode = ignore;
    cb.categoryMask = categoryMask;
    m_impl->world->RayCast(&cb, b2Vec2(from.x, from.y), b2Vec2(to.x, to.y));
    Node* hitNode = cb.hitCollider != nullptr ? cb.hitCollider->GetNode() : cb.hitNode;
    if (hitNode == nullptr) return nullptr;
    if (outHitPoint != nullptr) *outHitPoint = Vec2{cb.hitPoint.x, cb.hitPoint.y};
    if (outNormal != nullptr) *outNormal = Vec2{cb.hitNormal.x, cb.hitNormal.y};
    return hitNode;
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
