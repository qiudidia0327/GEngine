#include "GE_Test.h"

#include "components/CharacterController3D.h"
#include "components/Collider3DComponent.h"
#include "components/ComponentRegistry.h"
#include "components/RigidBody3DComponent.h"
#include "physics/Physics3D.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaVM.h"

#include <cmath>
#include <memory>
#include <string>

using namespace ge;

namespace {

void ResetPhysics() { Physics3D::Get().Clear(); }

Node* AddStaticBox(Scene& scene, const std::string& name, const Vec3& pos, const Vec3& half) {
    Node* node = scene.CreateNode(name);
    node->SetPosition(pos);
    auto* col = node->AddComponent(std::make_unique<BoxCollider3D>());
    col->halfExtents = half;
    return node;
}

Node* AddDynamicSphere(Scene& scene, const std::string& name, const Vec3& pos, float radius,
                       float mass = 1.0f) {
    Node* node = scene.CreateNode(name);
    node->SetPosition(pos);
    auto* rb = node->AddComponent(std::make_unique<RigidBody3DComponent>());
    rb->bodyType = BodyType3D::Dynamic;
    rb->mass = mass;
    rb->fixedRotation = true;
    auto* col = node->AddComponent(std::make_unique<SphereCollider3D>());
    col->radius = radius;
    return node;
}

Node* AddDynamicBox(Scene& scene, const std::string& name, const Vec3& pos, const Vec3& half,
                    float mass = 1.0f) {
    Node* node = scene.CreateNode(name);
    node->SetPosition(pos);
    auto* rb = node->AddComponent(std::make_unique<RigidBody3DComponent>());
    rb->bodyType = BodyType3D::Dynamic;
    rb->mass = mass;
    rb->fixedRotation = true;
    auto* col = node->AddComponent(std::make_unique<BoxCollider3D>());
    col->halfExtents = half;
    return node;
}

} // namespace

GE_TEST(physics3d, p3d_freefall_sphere_rests_on_ground) {
    ResetPhysics();
    Scene scene("T");
    AddStaticBox(scene, "Ground", Vec3{0.0f, -1.0f, 0.0f}, Vec3{10.0f, 0.5f, 10.0f}); // top y=-0.5
    Node* ball = AddDynamicSphere(scene, "Ball", Vec3{0.0f, 5.0f, 0.0f}, 0.5f);
    scene.Start();

    for (int i = 0; i < 300; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);

    GE_CHECK(std::isfinite(ball->Position().x));
    GE_CHECK(std::isfinite(ball->Position().y));
    GE_CHECK_NEAR(ball->Position().y, 0.0f, 0.15f); // ground top -0.5 + radius 0.5
    GE_CHECK_NEAR(Physics3D::Get().LinearVelocity(ball).y, 0.0f, 0.25f);
    GE_CHECK_NEAR(ball->Position().x, 0.0f, 0.05f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_freefall_box_rests_on_ground) {
    ResetPhysics();
    Scene scene("T");
    AddStaticBox(scene, "Ground", Vec3{0.0f, -1.0f, 0.0f}, Vec3{10.0f, 0.5f, 10.0f});
    Node* box = AddDynamicBox(scene, "Box", Vec3{0.0f, 5.0f, 0.0f}, Vec3{0.5f, 0.5f, 0.5f});
    scene.Start();

    for (int i = 0; i < 300; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);

    GE_CHECK_NEAR(box->Position().y, 0.0f, 0.15f);
    GE_CHECK_NEAR(Physics3D::Get().LinearVelocity(box).y, 0.0f, 0.25f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_gravity_acceleration) {
    ResetPhysics();
    Scene scene("T");
    Node* ball = AddDynamicSphere(scene, "Ball", Vec3{0.0f, 10.0f, 0.0f}, 0.5f);
    scene.Start();

    for (int i = 0; i < 30; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f); // 0.6s
    const float vy = Physics3D::Get().LinearVelocity(ball).y;
    GE_CHECK_LT(vy, -4.5f);
    GE_CHECK_NEAR(vy, -9.81f * 0.6f, 0.4f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_impulse_force_and_velocity) {
    ResetPhysics();
    Scene scene("T");
    Node* ball = AddDynamicSphere(scene, "Ball", Vec3{0.0f, 10.0f, 0.0f}, 0.5f, 1.0f);
    scene.Start();

    Physics3D::Get().ApplyImpulse(ball, Vec3{5.0f, 0.0f, 0.0f});
    Physics3D::Get().Step(scene, 1.0f / 50.0f);
    GE_CHECK_NEAR(Physics3D::Get().LinearVelocity(ball).x, 5.0f, 0.05f);

    Physics3D::Get().SetLinearVelocity(ball, Vec3{0.0f, 3.0f, 0.0f});
    Physics3D::Get().Step(scene, 1.0f / 50.0f);
    GE_CHECK_GT(Physics3D::Get().LinearVelocity(ball).y, 2.5f);

    Physics3D::Get().ApplyForce(ball, Vec3{0.0f, 100.0f, 0.0f});
    Physics3D::Get().Step(scene, 1.0f / 50.0f); // +2.0 m/s from force, gravity -0.196
    GE_CHECK_GT(Physics3D::Get().LinearVelocity(ball).y, 1.5f);

    Physics3D::Get().SetAngularVelocity(ball, Vec3{0.0f, 0.0f, 4.0f});
    GE_CHECK_NEAR(Physics3D::Get().AngularVelocity(ball).z, 4.0f, 1e-4f);
    GE_CHECK_NEAR(Physics3D::Get().Mass(ball), 1.0f, 1e-4f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_static_body_does_not_move) {
    ResetPhysics();
    Scene scene("T");
    Node* ground = AddStaticBox(scene, "Ground", Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 1.0f, 1.0f});
    scene.Start();

    for (int i = 0; i < 100; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);
    GE_CHECK_NEAR(ground->Position().x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(ground->Position().y, 0.0f, 1e-5f);
    GE_CHECK_NEAR(ground->Position().z, 0.0f, 1e-5f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_kinematic_body_pushes_dynamic) {
    ResetPhysics();
    Scene scene("T");
    Node* mover = scene.CreateNode("Mover");
    mover->SetPosition(Vec3{0.0f, 0.0f, 0.0f});
    auto* rb = mover->AddComponent(std::make_unique<RigidBody3DComponent>());
    rb->bodyType = BodyType3D::Kinematic;
    auto* moverCol = mover->AddComponent(std::make_unique<BoxCollider3D>());
    moverCol->halfExtents = Vec3{1.0f, 1.0f, 1.0f};

    Node* ball = AddDynamicSphere(scene, "Ball", Vec3{1.55f, 0.0f, 0.0f}, 0.5f);
    scene.Start();

    for (int i = 0; i < 60; ++i) {
        mover->SetPosition(Vec3{static_cast<float>(i) * 0.05f + 0.05f, 0.0f, 0.0f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
    }
    GE_CHECK_GT(ball->Position().x, 2.5f);
    GE_CHECK(std::isfinite(ball->Position().x));
    ResetPhysics();
}

GE_TEST(physics3d, p3d_sphere_sphere_collision_exchanges_momentum) {
    ResetPhysics();
    Scene scene("T");
    Node* a = AddDynamicSphere(scene, "A", Vec3{-3.0f, 0.0f, 0.0f}, 0.5f);
    Node* b = AddDynamicSphere(scene, "B", Vec3{0.0f, 0.0f, 0.0f}, 0.5f);
    scene.Start();

    Physics3D::Get().ApplyImpulse(a, Vec3{6.0f, 0.0f, 0.0f});
    for (int i = 0; i < 120; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);

    GE_CHECK_GT(b->Position().x, 0.2f);
    GE_CHECK_LT(a->Position().x, b->Position().x - 0.8f);
    GE_CHECK(std::isfinite(a->Position().x) && std::isfinite(b->Position().x));
    ResetPhysics();
}

GE_TEST(physics3d, p3d_trigger_enter_stay_exit_events) {
    ResetPhysics();
    Scene scene("T");
    Node* trigger = AddStaticBox(scene, "Trigger", Vec3{0.0f, -1.0f, 0.0f},
                                 Vec3{10.0f, 0.5f, 10.0f});
    auto* triggerCol = trigger->GetComponent<BoxCollider3D>();
    triggerCol->trigger = true;

    Node* ball = AddDynamicSphere(scene, "Ball", Vec3{0.0f, 5.0f, 0.0f}, 0.5f);
    auto* ballCol = ball->GetComponent<SphereCollider3D>();

    int enter = 0;
    int stay = 0;
    int exit = 0;
    Node* enterOther = nullptr;
    ballCol->onTriggerEnter = [&](Node* other) {
        ++enter;
        enterOther = other;
    };
    ballCol->onTriggerStay = [&](Node*) { ++stay; };
    ballCol->onTriggerExit = [&](Node*) { ++exit; };

    scene.Start();
    for (int i = 0; i < 250; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);

    GE_CHECK_GE(enter, 1);
    GE_CHECK_EQ(enter, 1);
    GE_CHECK_GT(stay, 5);
    GE_CHECK_EQ(exit, 1);
    GE_CHECK(enterOther == trigger);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_raycast_hit_normal_distance_ignore_miss) {
    ResetPhysics();
    Scene scene("T");
    Node* box = AddStaticBox(scene, "Box", Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 1.0f, 1.0f});
    scene.Start();

    Physics3DRayHit hit;
    GE_CHECK(Physics3D::Get().Raycast(scene, Vec3{0.0f, 0.0f, 5.0f}, Vec3{0.0f, 0.0f, -1.0f}, 0.0f,
                                      &hit));
    GE_CHECK(hit.node == box);
    GE_CHECK_NEAR(hit.distance, 4.0f, 1e-3f);
    GE_CHECK_NEAR(hit.point.z, 1.0f, 1e-3f);
    GE_CHECK_NEAR(hit.normal.z, 1.0f, 1e-3f);

    // maxDistance too short -> miss.
    GE_CHECK_FALSE(Physics3D::Get().Raycast(scene, Vec3{0.0f, 0.0f, 5.0f}, Vec3{0.0f, 0.0f, -1.0f},
                                            3.0f, &hit));
    // ignore node -> miss.
    GE_CHECK_FALSE(Physics3D::Get().Raycast(scene, Vec3{0.0f, 0.0f, 5.0f}, Vec3{0.0f, 0.0f, -1.0f},
                                              0.0f, &hit, box));
    // Side ray misses.
    GE_CHECK_FALSE(Physics3D::Get().Raycast(scene, Vec3{5.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f},
                                            0.0f, &hit));
    // Zero direction misses.
    GE_CHECK_FALSE(Physics3D::Get().Raycast(scene, Vec3{0.0f, 0.0f, 5.0f}, Vec3{0.0f, 0.0f, 0.0f},
                                            0.0f, &hit));

    // Sphere ray.
    ResetPhysics();
    Scene scene2("S");
    Node* sphere = AddDynamicSphere(scene2, "Sphere", Vec3{0.0f, 0.0f, -5.0f}, 0.5f);
    sphere->GetComponent<RigidBody3DComponent>()->bodyType = BodyType3D::Static;
    scene2.Start();
    Physics3DRayHit sphereHit;
    GE_CHECK(Physics3D::Get().Raycast(scene2, Vec3{0.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f}, 0.0f,
                                     &sphereHit));
    GE_CHECK(sphereHit.node == sphere);
    GE_CHECK_NEAR(sphereHit.distance, 4.5f, 1e-3f);
    GE_CHECK_NEAR(sphereHit.point.z, -4.5f, 1e-3f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_character_ground_wall_slide_jump) {
    ResetPhysics();
    Scene scene("T");
    AddStaticBox(scene, "Ground", Vec3{0.0f, -1.0f, 0.0f}, Vec3{10.0f, 0.5f, 10.0f});
    AddStaticBox(scene, "Wall", Vec3{2.0f, 0.3f, 0.0f}, Vec3{0.5f, 1.5f, 10.0f});

    Node* player = scene.CreateNode("Player");
    player->SetPosition(Vec3{0.0f, 0.5f, 0.0f});
    auto* cap = player->AddComponent(std::make_unique<CapsuleCollider3D>());
    cap->radius = 0.3f;
    cap->height = 1.0f;
    auto* cc = player->AddComponent(std::make_unique<CharacterController3D>());
    cc->radius = 0.3f;
    cc->height = 1.0f;
    scene.Start();

    for (int i = 0; i < 80; ++i) {
        cc->Move(Vec3{0.0f, 0.0f, 0.0f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
    }
    GE_CHECK(cc->grounded);
    GE_CHECK_NEAR(player->Position().y, 0.3f, 0.15f);
    GE_CHECK_GE(player->Position().y, 0.22f); // no ground penetration

    // Horizontal move.
    cc->Move(Vec3{0.1f, 0.0f, 0.0f});
    Physics3D::Get().Step(scene, 1.0f / 50.0f);
    GE_CHECK_GT(player->Position().x, 0.05f);

    // Walk into the wall: x stops at wall face minus capsule radius (1.5 - 0.3 = 1.2).
    for (int i = 0; i < 80; ++i) {
        cc->Move(Vec3{0.1f, 0.0f, 0.0f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
    }
    GE_CHECK_LE(player->Position().x, 1.28f);

    // Diagonal move: x blocked, z slides along the wall.
    const float zBefore = player->Position().z;
    for (int i = 0; i < 40; ++i) {
        cc->Move(Vec3{0.05f, 0.0f, 0.1f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
    }
    GE_CHECK_GT(player->Position().z, zBefore + 0.2f);
    GE_CHECK_LE(player->Position().x, 1.32f);

    // Jump.
    const float yBefore = player->Position().y;
    cc->Jump();
    float maxY = yBefore;
    for (int i = 0; i < 40; ++i) {
        cc->Move(Vec3{0.0f, 0.0f, 0.0f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
        maxY = std::max(maxY, player->Position().y);
    }
    GE_CHECK_GT(maxY, yBefore + 0.25f);

    // Settle back on the ground.
    for (int i = 0; i < 150; ++i) {
        cc->Move(Vec3{0.0f, 0.0f, 0.0f});
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
    }
    GE_CHECK(cc->grounded);
    GE_CHECK_NEAR(player->Position().y, 0.3f, 0.15f);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_component_registry_and_json_roundtrip) {
    ComponentRegistry& registry = ComponentRegistry::Get();
    GE_CHECK(registry.Has("RigidBody3DComponent"));
    GE_CHECK(registry.Has("BoxCollider3D"));
    GE_CHECK(registry.Has("SphereCollider3D"));
    GE_CHECK(registry.Has("CapsuleCollider3D"));
    GE_CHECK(registry.Has("CharacterController3D"));

    auto rb = registry.Create("RigidBody3DComponent");
    GE_CHECK_NOT_NULL(rb);
    auto* rbPtr = static_cast<RigidBody3DComponent*>(rb.get());
    rbPtr->mass = 2.5f;
    rbPtr->bodyType = BodyType3D::Kinematic;
    rbPtr->fixedRotation = true;
    rbPtr->useGravity = false;
    nlohmann::json rbJson = registry.ToJson(*rb);
    GE_CHECK_EQ(rbJson["mass"].get<float>(), 2.5f);
    GE_CHECK_EQ(rbJson["bodyType"].get<int>(), static_cast<int>(BodyType3D::Kinematic));

    auto rb2 = registry.Create("RigidBody3DComponent");
    GE_CHECK(registry.ApplyJson(*rb2, rbJson));
    auto* rb2Ptr = static_cast<RigidBody3DComponent*>(rb2.get());
    GE_CHECK_NEAR(rb2Ptr->mass, 2.5f, 1e-5f);
    GE_CHECK_EQ(static_cast<int>(rb2Ptr->bodyType), static_cast<int>(BodyType3D::Kinematic));
    GE_CHECK(rb2Ptr->fixedRotation);
    GE_CHECK_FALSE(rb2Ptr->useGravity);

    auto box = registry.Create("BoxCollider3D");
    auto* boxPtr = static_cast<BoxCollider3D*>(box.get());
    boxPtr->halfExtents = Vec3{1.5f, 2.5f, 3.5f};
    boxPtr->trigger = true;
    boxPtr->friction = 0.7f;
    nlohmann::json boxJson = registry.ToJson(*box);
    auto box2 = registry.Create("BoxCollider3D");
    GE_CHECK(registry.ApplyJson(*box2, boxJson));
    auto* box2Ptr = static_cast<BoxCollider3D*>(box2.get());
    GE_CHECK_NEAR(box2Ptr->halfExtents.y, 2.5f, 1e-5f);
    GE_CHECK(box2Ptr->trigger);
    GE_CHECK_NEAR(box2Ptr->friction, 0.7f, 1e-5f);

    auto sphere = registry.Create("SphereCollider3D");
    auto* spherePtr = static_cast<SphereCollider3D*>(sphere.get());
    spherePtr->radius = 1.25f;
    nlohmann::json sphereJson = registry.ToJson(*sphere);
    auto sphere2 = registry.Create("SphereCollider3D");
    GE_CHECK(registry.ApplyJson(*sphere2, sphereJson));
    GE_CHECK_NEAR(static_cast<SphereCollider3D*>(sphere2.get())->radius, 1.25f, 1e-5f);

    auto capsule = registry.Create("CapsuleCollider3D");
    auto* capPtr = static_cast<CapsuleCollider3D*>(capsule.get());
    capPtr->radius = 0.4f;
    capPtr->height = 2.0f;
    nlohmann::json capJson = registry.ToJson(*capsule);
    auto capsule2 = registry.Create("CapsuleCollider3D");
    GE_CHECK(registry.ApplyJson(*capsule2, capJson));
    auto* cap2Ptr = static_cast<CapsuleCollider3D*>(capsule2.get());
    GE_CHECK_NEAR(cap2Ptr->radius, 0.4f, 1e-5f);
    GE_CHECK_NEAR(cap2Ptr->height, 2.0f, 1e-5f);

    auto cc = registry.Create("CharacterController3D");
    auto* ccPtr = static_cast<CharacterController3D*>(cc.get());
    ccPtr->jumpSpeed = 7.5f;
    ccPtr->gravity = 20.0f;
    nlohmann::json ccJson = registry.ToJson(*cc);
    auto cc2 = registry.Create("CharacterController3D");
    GE_CHECK(registry.ApplyJson(*cc2, ccJson));
    auto* cc2Ptr = static_cast<CharacterController3D*>(cc2.get());
    GE_CHECK_NEAR(cc2Ptr->jumpSpeed, 7.5f, 1e-5f);
    GE_CHECK_NEAR(cc2Ptr->gravity, 20.0f, 1e-5f);
}

GE_TEST(physics3d, p3d_clear_resets_body_count) {
    ResetPhysics();
    Scene scene("T");
    AddStaticBox(scene, "Ground", Vec3{0.0f, -1.0f, 0.0f}, Vec3{10.0f, 0.5f, 10.0f});
    AddDynamicSphere(scene, "Ball", Vec3{0.0f, 5.0f, 0.0f}, 0.5f);
    scene.Start();
    for (int i = 0; i < 10; ++i) Physics3D::Get().Step(scene, 1.0f / 50.0f);
    GE_CHECK_GT(Physics3D::Get().BodyCount(), 0);
    Physics3D::Get().Clear();
    GE_CHECK_EQ(Physics3D::Get().BodyCount(), 0);
    ResetPhysics();
}

GE_TEST(physics3d, p3d_many_steps_stable_no_nan) {
    ResetPhysics();
    Scene scene("T");
    AddStaticBox(scene, "Ground", Vec3{0.0f, -1.0f, 0.0f}, Vec3{20.0f, 0.5f, 20.0f});
    const Vec3 starts[5] = {Vec3{-2.0f, 4.0f, 0.0f}, Vec3{0.0f, 6.0f, 1.0f},
                            Vec3{2.0f, 5.0f, -1.0f}, Vec3{-1.0f, 7.0f, 2.0f},
                            Vec3{1.0f, 8.0f, -2.0f}};
    std::vector<Node*> balls;
    for (int i = 0; i < 5; ++i) {
        balls.push_back(AddDynamicSphere(scene, "Ball" + std::to_string(i), starts[i], 0.4f));
    }
    scene.Start();
    for (int i = 0; i < 600; ++i) {
        Physics3D::Get().Step(scene, 1.0f / 50.0f);
        for (Node* b : balls) {
            GE_CHECK(std::isfinite(b->Position().x));
            GE_CHECK(std::isfinite(b->Position().y));
            GE_CHECK(std::isfinite(b->Position().z));
            const Vec3 v = Physics3D::Get().LinearVelocity(b);
            GE_CHECK(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z));
        }
    }
    ResetPhysics();
}

GE_TEST(physics3d, p3d_lua_binding_smoke) {
    ResetPhysics();
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    Scene scene("Lua");
    vm.SetScene(&scene);
    GE_CHECK(vm.RunString(R"(
        local n = ge.physics3d.body_count()
        assert(n == 0, 'body_count should be 0')
        ge.physics3d.set_gravity(0, -9.81, 0)
        local gx, gy, gz = ge.physics3d.gravity()
        assert(math.abs(gy + 9.81) < 0.01, 'gravity y wrong')
        local miss, d = ge.physics3d.raycast(0, 0, 0, 0, 0, -1, 10)
        assert(miss == nil, 'raycast should miss empty scene')
        local grounded = ge.physics3d.is_grounded(nil)
        assert(grounded == false)
        ge.physics3d.clear()
    )"));
    GE_CHECK_MSG(vm.LastError().empty(), vm.LastError().c_str());
    vm.Shutdown();
    ResetPhysics();
}
