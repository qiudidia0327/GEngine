#pragma once

namespace ge {

class Application;

// Module lifecycle interface. Modules are registered in dependency order.
class IModule {
public:
    virtual ~IModule() = default;
    virtual const char* Name() const = 0;

    // Called once during Application::Initialize(); return false to abort startup.
    virtual bool OnInitialize(Application& app) {
        (void)app;
        return true;
    }
    virtual void OnShutdown() {}

    // Fixed timestep (default 1/50s): physics, deterministic logic.
    virtual void OnFixedUpdate(float fixedDt) { (void)fixedDt; }
    // Per-frame variable update.
    virtual void OnUpdate(float dt) { (void)dt; }
    // Rendering callback (after updates).
    virtual void OnRender(float dt) { (void)dt; }
};

} // namespace ge
