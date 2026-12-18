#include "GE_Test.h"

#include "core/Application.h"
#include "core/IModule.h"
#include "render/NullRenderer.h"

#include <memory>

using namespace ge;

namespace {

struct CountingModule : IModule {
    int inits = 0;
    int shutdowns = 0;
    int fixedUpdates = 0;
    int updates = 0;
    int renders = 0;

    const char* Name() const override { return "CountingModule"; }
    bool OnInitialize(Application&) override {
        ++inits;
        return true;
    }
    void OnShutdown() override { ++shutdowns; }
    void OnFixedUpdate(float) override { ++fixedUpdates; }
    void OnUpdate(float) override { ++updates; }
    void OnRender(float) override { ++renders; }
};

} // namespace

GE_TEST(integration, headless_smoke_lifecycle) {
    AppOptions opts;
    opts.headless = true;
    opts.smoke = true;

    Application app(opts);
    auto module = std::make_unique<CountingModule>();
    CountingModule* raw = module.get();
    app.RegisterModule(std::move(module));

    GE_CHECK(app.Initialize("GEEditor"));
    GE_CHECK(app.IsHeadless());
    GE_CHECK_NULL(app.GetWindow());
    NullRenderer* nullRenderer = app.GetNullRenderer();
    GE_CHECK_NOT_NULL(nullRenderer);
    GE_CHECK(nullRenderer->IsNull());

    const int rc = app.Run();
    GE_CHECK_EQ(rc, 0);
    GE_CHECK_EQ(raw->inits, 1);
    GE_CHECK_EQ(raw->updates, 60);
    GE_CHECK_EQ(raw->renders, 60);
    // 60 frames * 1/60s = 1.0s simulated; fixed step 1/50s -> 50 steps.
    GE_CHECK_GE(raw->fixedUpdates, 49);
    GE_CHECK_LE(raw->fixedUpdates, 51);
    GE_CHECK_EQ(raw->shutdowns, 1);
    GE_CHECK_EQ(static_cast<int>(nullRenderer->FrameCount()), 60);
    GE_CHECK_EQ(static_cast<int>(nullRenderer->ClearCount()), 60);
    GE_CHECK_EQ(static_cast<int>(app.FramesRun()), 60);
}

GE_TEST(integration, headless_custom_frame_budget) {
    AppOptions opts;
    opts.headless = true;
    opts.frames = 7;

    Application app(opts);
    GE_CHECK(app.Initialize("GEEditor"));
    const int rc = app.Run();
    GE_CHECK_EQ(rc, 0);
    GE_CHECK_EQ(static_cast<int>(app.FramesRun()), 7);
    NullRenderer* nr = app.GetNullRenderer();
    GE_CHECK_NOT_NULL(nr);
    GE_CHECK_EQ(static_cast<int>(nr->Width()), 1280);
    GE_CHECK_EQ(static_cast<int>(nr->Height()), 720);
}
