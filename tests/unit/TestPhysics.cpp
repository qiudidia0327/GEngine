#include "GE_Test.h"

#include "components/Collider2D.h"
#include "components/RigidBody2DComponent.h"
#include "physics/Physics2D.h"
#include "scene/Scene.h"

using namespace ge;

GE_TEST(physics, fixed_timestep_accumulator) {
    FixedTimestep ts(0.02f);
    int steps = 0;
    auto count = [&](float) { ++steps; };

    GE_CHECK_EQ(ts.Advance(0.01f, count), 0);
    GE_CHECK_EQ(steps, 0);
    GE_CHECK_EQ(ts.Advance(0.015f, count), 1); // acc = 0.025 -> 1 step, remainder 0.005
    GE_CHECK_EQ(steps, 1);
    // Frame-rate independence: 50 small frames of 0.002s (0.1s total) -> exactly 5 steps.
    steps = 0;
    for (int i = 0; i < 50; ++i) ts.Advance(0.002f, count);
    GE_CHECK_EQ(steps, 5);
    // Spiral-of-death guard: a huge frame runs at most maxSteps.
    steps = 0;
    const int huge = ts.Advance(5.0f, count, 4);
    GE_CHECK_EQ(huge, 4);
    GE_CHECK_EQ(steps, 4);
}

GE_TEST(physics, dynamic_body_falls_and_rests_on_static_ground) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("Main");
    Node* ground = scene.CreateNode("Ground");
    ground->SetPosition({0.0f, -2.0f, 0.0f});
    auto* groundCol = ground->AddComponent(std::make_unique<BoxCollider2D>());
    groundCol->size = {20.0f, 1.0f}; // top surface at y = -1.5

    Node* box = scene.CreateNode("Box");
    box->SetPosition({0.0f, 5.0f, 0.0f});
    auto* rb = box->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Dynamic;
    rb->fixedRotation = true;
    auto* boxCol = box->AddComponent(std::make_unique<BoxCollider2D>());
    boxCol->size = {1.0f, 1.0f};

    GE_CHECK_EQ(physics.BodyCount(), 0); // bodies are created when the scene starts
    scene.Start();
    GE_CHECK_EQ(physics.BodyCount(), 2);
    GE_CHECK(rb->IsBodyValid());
    GE_CHECK_GT(rb->Mass(), 0.0f);

    const float startY = box->Position().y;
    for (int i = 0; i < 250; ++i) physics.Step(1.0f / 50.0f); // 5 seconds
    GE_CHECK_LT(box->Position().y, startY - 3.0f);
    // Box half-height 0.5 resting on ground top (-1.5) => center ~ -1.0.
    GE_CHECK_NEAR(box->Position().y, -1.0f, 0.12f);
    GE_CHECK_NEAR(rb->LinearVelocity().y, 0.0f, 0.2f);
    GE_CHECK_NEAR(box->Position().x, 0.0f, 0.05f);

    // Impulse moves the body horizontally.
    rb->ApplyLinearImpulse({4.0f, 0.0f});
    for (int i = 0; i < 50; ++i) physics.Step(1.0f / 50.0f);
    GE_CHECK_GT(box->Position().x, 0.5f);

    // Removing nodes / clearing the scene destroys all bodies.
    scene.Clear();
    GE_CHECK_EQ(physics.BodyCount(), 0);
    physics.Shutdown();
    GE_CHECK_FALSE(physics.IsInitialized());
}

GE_TEST(physics, collision_callbacks_enter_stay_exit) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("Main");
    Node* ground = scene.CreateNode("Ground");
    ground->SetPosition({0.0f, -1.0f, 0.0f});
    auto* groundCol = ground->AddComponent(std::make_unique<BoxCollider2D>());
    groundCol->size = {10.0f, 1.0f}; // top at -0.5

    Node* box = scene.CreateNode("Box");
    box->SetPosition({0.0f, 1.6f, 0.0f});
    auto* rb = box->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Dynamic;
    rb->fixedRotation = true;
    auto* boxCol = box->AddComponent(std::make_unique<BoxCollider2D>());
    boxCol->size = {1.0f, 1.0f};

    int enter = 0;
    int stay = 0;
    int exit = 0;
    Node* enterOther = nullptr;
    boxCol->onCollisionEnter = [&](Node* other) {
        ++enter;
        enterOther = other;
    };
    boxCol->onCollisionStay = [&](Node*) { ++stay; };
    boxCol->onCollisionExit = [&](Node*) { ++exit; };

    scene.Start();
    for (int i = 0; i < 100; ++i) physics.Step(1.0f / 50.0f);
    GE_CHECK_GT(enter, 0);
    GE_CHECK_EQ(enter, 1);
    GE_CHECK_EQ(enterOther, ground);
    GE_CHECK_GT(stay, 10);
    GE_CHECK_EQ(exit, 0);

    // Teleport the box far above: contact ends => exit callback fires (Box2D reports EndContact
    // during a subsequent step once the broadphase no longer overlaps).
    b2Body* body = physics.GetBody(box);
    GE_CHECK_NOT_NULL(body);
    body->SetAwake(true); // sleeping bodies do not sync proxies, so wake before teleporting
    body->SetTransform(b2Vec2(0.0f, 20.0f), 0.0f);
    for (int i = 0; i < 3; ++i) physics.Step(1.0f / 50.0f);
    GE_CHECK_EQ(exit, 1);

    scene.Clear();
    physics.Shutdown();
}

GE_TEST(physics, trigger_sensor_callbacks) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("Main");
    // Static sensor zone.
    Node* zone = scene.CreateNode("Zone");
    zone->SetPosition({0.0f, 0.0f, 0.0f});
    auto* zoneCol = zone->AddComponent(std::make_unique<BoxCollider2D>());
    zoneCol->size = {4.0f, 2.0f};
    zoneCol->trigger = true;

    // Dynamic body falling through the sensor.
    Node* player = scene.CreateNode("Player");
    player->SetPosition({0.0f, 3.0f, 0.0f});
    auto* rb = player->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Dynamic;
    rb->fixedRotation = true;
    auto* playerCol = player->AddComponent(std::make_unique<CircleCollider2D>());
    playerCol->radius = 0.4f;

    int triggerEnter = 0;
    int triggerStay = 0;
    int triggerExit = 0;
    int collisions = 0;
    playerCol->onTriggerEnter = [&](Node* other) {
        ++triggerEnter;
        GE_CHECK_EQ(other, zone);
    };
    playerCol->onTriggerStay = [&](Node*) { ++triggerStay; };
    playerCol->onTriggerExit = [&](Node*) { ++triggerExit; };
    playerCol->onCollisionEnter = [&](Node*) { ++collisions; };

    scene.Start();
    for (int i = 0; i < 100; ++i) physics.Step(1.0f / 50.0f);

    GE_CHECK_EQ(triggerEnter, 1);
    GE_CHECK_GT(triggerStay, 2);
    GE_CHECK_EQ(triggerExit, 1);
    GE_CHECK_EQ(collisions, 0); // sensor never produces collision callbacks

    scene.Clear();
    physics.Shutdown();
}

GE_TEST(physics, contact_events_dropped_when_body_destroyed) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("Main");
    Node* ground = scene.CreateNode("Ground");
    ground->SetPosition({0.0f, 0.0f, 0.0f});
    auto* groundCol = ground->AddComponent(std::make_unique<BoxCollider2D>());
    groundCol->size = {10.0f, 1.0f};
    int groundCallbacks = 0;
    groundCol->onCollisionExit = [&](Node*) { ++groundCallbacks; };

    Node* box = scene.CreateNode("Box");
    box->SetPosition({0.0f, 1.2f, 0.0f});
    auto* rb = box->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Dynamic;
    auto* boxCol = box->AddComponent(std::make_unique<BoxCollider2D>());
    boxCol->size = {0.6f, 0.6f};
    int boxCallbacks = 0;
    boxCol->onCollisionEnter = [&](Node*) { ++boxCallbacks; };
    boxCol->onCollisionStay = [&](Node*) { ++boxCallbacks; };
    boxCol->onCollisionExit = [&](Node*) { ++boxCallbacks; };

    scene.Start();
    for (int i = 0; i < 60; ++i) physics.Step(1.0f / 50.0f);
    GE_CHECK_GT(boxCallbacks, 0);

    // Deferred-destroy the box while it is touching the ground. Box2D fires EndContact inside
    // DestroyBody; the queued Exit event must not hold a pointer to the freed collider.
    GE_CHECK(scene.DestroyNode(box));
    scene.Update(1.0f / 60.0f); // runs ProcessPendingDestroy -> component detach -> DestroyBody
    boxCallbacks = 0;
    for (int i = 0; i < 20; ++i) physics.Step(1.0f / 50.0f);
    GE_CHECK_EQ(boxCallbacks, 0);
    (void)groundCallbacks;

    scene.Clear();
    physics.Shutdown();
}

GE_TEST(physics, kinematic_and_static_bodies) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("Main");
    Node* platform = scene.CreateNode("Platform");
    platform->SetPosition({0.0f, 0.0f, 0.0f});
    auto* rb = platform->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Kinematic;
    auto* col = platform->AddComponent(std::make_unique<BoxCollider2D>());
    col->size = {2.0f, 1.0f};

    scene.Start();
    rb->SetLinearVelocity({2.0f, 0.0f});
    for (int i = 0; i < 50; ++i) physics.Step(1.0f / 50.0f);
    // Kinematic body moved 2 m/s for 1 s and the transform was written back to the node.
    GE_CHECK_NEAR(platform->Position().x, 2.0f, 0.05f);
    GE_CHECK_NEAR(platform->Position().y, 0.0f, 1e-4f); // kinematic ignores gravity

    scene.Clear();
    physics.Shutdown();
}
