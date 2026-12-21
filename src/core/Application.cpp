#include "core/Application.h"

#include "core/CrashHandler.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "platform/Paths.h"
#include "platform/Window.h"
#include "profiler/Profiler.h"
#include "render/VulkanContext.h"
#include "render/VulkanLoader.h"
#include "render/VulkanRenderer.h"

#include <SDL.h>

#include <chrono>
#include <cstdio>

namespace ge {

namespace {
constexpr float kHeadlessFrameDt = 1.0f / 60.0f;
}

Application::Application(const AppOptions& options) : m_options(options) {}

Application::~Application() {
    // Ensure graceful teardown if Run() was not called.
    Profiler::Get().ExportOnExit();
    if (m_initialized) {
        for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
            (*it)->OnShutdown();
        }
        m_modules.clear();
        if (m_renderer) {
            m_renderer->Shutdown();
            m_renderer.reset();
        }
        if (m_window) {
            m_window->Destroy();
            m_window.reset();
        }
        if (!m_headless && SDL_WasInit(SDL_INIT_VIDEO) != 0) {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
        }
        CrashHandler::Uninstall();
        // Note: the global Logger is process-wide; its shutdown is owned by main() so that
        // embedding Application inside tests does not tear down the test runner's log file.
        m_initialized = false;
    }
}

bool Application::InitPathsAndLogging(const std::string& argv0) {
    if (m_escapeQuits && m_options.noEditor) m_escapeQuits = true;
    m_headless = m_options.IsHeadless();
    m_agentMode = m_options.agentMode;

    paths::Initialize(argv0, m_options.projectDir);
    const std::string logsDir = paths::EnsureDir(paths::LogsDir());

    const int pid = CurrentProcessId();
    const bool pidLogs = m_headless || m_agentMode;
    m_logFilePath = logsDir + (pidLogs ? "/agent_" : "/ge_") + std::to_string(pid) + ".log";

    log::Logger::Get().Init(m_logFilePath, true, log::Level::Trace);
    log::Logger::Get().SetRotation(10u * 1024u * 1024u, 5);

    CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = m_headless || m_agentMode;
    crash.enabled = true;
    CrashHandler::Install(crash);

    GE_INFOF("core", ErrorCode::Ok,
             "%s v%s starting (pid=%d, headless=%d, agent=%d, root=%s)", kEngineName, kEngineVersion,
             pid, m_headless ? 1 : 0, m_agentMode ? 1 : 0, paths::EngineRoot().c_str());
    return true;
}

bool Application::InitWindowAndRenderer() {
    if (m_headless) {
        m_renderer = std::make_unique<NullRenderer>();
        m_renderer->Init(nullptr);
        GE_INFO("render", ErrorCode::Ok, "Headless mode: NullRenderer active");
        return true;
    }

    const std::string renderMode =
        m_options.renderer.empty() ? std::string("auto") : m_options.renderer;
    const bool allowVulkan = renderMode == "auto" || renderMode == "vulkan";
    const bool allowGL = renderMode == "auto" || renderMode == "opengl";
    const bool offscreen = m_options.offscreen;
    const int offW = m_options.offscreenWidth;
    const int offH = m_options.offscreenHeight;

    if (allowVulkan && vk::VulkanLibraryAvailable()) {
        auto window = std::make_unique<Window>();
        WindowDesc desc;
        desc.title = std::string(kEngineName) + " v" + kEngineVersion;
        desc.width = offscreen ? offW : 1280;
        desc.height = offscreen ? offH : 720;
        desc.createGLContext = false;
        desc.useVulkan = true;
        desc.hidden = offscreen; // never shown / never takes focus when capturing on the desktop
        desc.vsync = !offscreen; // hidden offscreen runs must never be throttled by the display
        if (window->Create(desc)) {
            auto renderer = std::make_unique<VulkanRenderer>();
            if (renderer->Init(window.get())) {
                m_window = std::move(window);
                m_renderer = std::move(renderer);
                GE_INFOF("render", ErrorCode::Ok, "Graphics backend selected: Vulkan (requested=%s)",
                         renderMode.c_str());
                return true;
            }
            window->Destroy();
            GE_WARN("render", ErrorCode::GLContextFailed,
                    "Vulkan backend initialization failed at runtime; falling back to OpenGL");
        } else {
            GE_WARN("render", ErrorCode::WindowInitFailed,
                    "Failed to create a Vulkan-capable window; falling back to OpenGL");
        }
        if (renderMode == "vulkan") {
            GE_ERROR("render", ErrorCode::GLContextFailed,
                     "--renderer vulkan was requested but Vulkan could not be initialized");
            return false;
        }
    } else if (renderMode == "vulkan") {
        GE_ERROR("render", ErrorCode::GLContextFailed,
                 "--renderer vulkan was requested but vulkan-1.dll is not available");
        return false;
    }
    (void)allowGL;

    m_window = std::make_unique<Window>();
    WindowDesc desc;
    desc.title = std::string(kEngineName) + " v" + kEngineVersion;
    desc.width = offscreen ? offW : 1280;
    desc.height = offscreen ? offH : 720;
    desc.createGLContext = true;
    desc.hidden = offscreen;
    desc.vsync = !offscreen; // hidden offscreen runs must never be throttled by the display
    if (!m_window->Create(desc)) {
        return false;
    }
    m_renderer = std::make_unique<GLRenderer>();
    if (!m_renderer->Init(m_window.get())) {
        return false;
    }
    GE_INFOF("render", ErrorCode::Ok, "Graphics backend selected: OpenGL (requested=%s)",
             renderMode.c_str());
    return true;
}

bool Application::Initialize(const std::string& argv0) {
    Profiler::Get().RegisterThread("main");
    if (!InitPathsAndLogging(argv0)) return false;
    if (!InitWindowAndRenderer()) {
        GE_ERROR("core", ErrorCode::WindowInitFailed, "Failed to create window/renderer");
        return false;
    }
    m_initialized = true;
    if (m_options.offscreen && m_renderer) {
        if (!m_options.captureDir.empty()) {
            m_renderer->SetFrameCapture(true, m_options.captureDir, m_options.captureEvery,
                                        m_options.captureStart);
        }
        GE_INFOF("core", ErrorCode::Ok, "Offscreen mode: %dx%d (hidden window, no visible UI)",
                 m_options.offscreenWidth, m_options.offscreenHeight);
    }

    for (auto& module : m_modules) {
        GE_INFOF("core", ErrorCode::Ok, "Initializing module: %s", module->Name());
        if (!module->OnInitialize(*this)) {
            GE_ERRORF("core", ErrorCode::Unknown, "Module initialization failed: %s", module->Name());
            return false;
        }
    }
    return true;
}

void Application::RegisterModule(std::unique_ptr<IModule> module) {
    if (module) m_modules.push_back(std::move(module));
}

void Application::Quit(int exitCode) {
    m_quitRequested = true;
    m_exitCode = exitCode;
}

void Application::ProcessFixedSteps(float frameDt) {
    const float fixed = m_time.FixedDelta();
    if (fixed <= 0.0f) return;
    m_accumulator += frameDt;
    // Guard against spiral of death.
    if (m_accumulator > fixed * 8.0f) m_accumulator = fixed * 8.0f;
    while (m_accumulator >= fixed) {
        for (auto& module : m_modules) module->OnFixedUpdate(fixed);
        m_accumulator -= fixed;
    }
}

void Application::StepFrame(float dt) {
    Profiler::Get().BeginFrame();
    GE_PROFILE_SCOPE_CAT("app.step_frame", "app");
    const bool deterministic = m_headless || m_options.offscreen;
    if (deterministic) {
        // Deterministic stepping: headless and offscreen capture always advance 1/60 s per frame.
        // The windowed loop calls StepFrame(0.0f) for real-time pacing; offscreen must substitute
        // the fixed 1/60 step here, otherwise scripts/animations would freeze at delta 0.
        float stepDt = dt;
        if (stepDt <= 0.0f) stepDt = m_headless ? kHeadlessFrameDt : (1.0f / 60.0f);
        m_time.StepFixed(stepDt);
        dt = m_time.DeltaTime();
    } else {
        m_time.Tick();
        dt = m_time.DeltaTime();
    }

    const bool profiling = m_options.profileEvery > 0;
    // Gate the per-frame steady_clock calls: when --profile is off the main loop pays zero
    // clock overhead (the Profiler scope above is itself a single relaxed atomic load).
    const auto tStart = profiling ? std::chrono::steady_clock::now()
                                  : std::chrono::steady_clock::time_point{};

    // Fixed physics steps run before the frame update, matching the documented order:
    // input -> time -> fixed physics -> scene/script update -> render.
    ProcessFixedSteps(dt);
    {
        GE_PROFILE_SCOPE_CAT("app.update", "app");
        for (auto& module : m_modules) module->OnUpdate(dt);
    }
    const auto tUpdate = profiling ? std::chrono::steady_clock::now() : tStart;

    const int w = (m_window ? m_window->Width() : 1280);
    const int h = (m_window ? m_window->Height() : 720);
    {
        GE_PROFILE_SCOPE_CAT("app.render", "app");
        m_renderer->BeginFrame(w, h);
        m_renderer->Clear();
        for (auto& module : m_modules) module->OnRender(dt);
    }
    const auto tRender = profiling ? std::chrono::steady_clock::now() : tUpdate;
    {
        GE_PROFILE_SCOPE_CAT("app.present", "app");
        m_renderer->EndFrame();
    }
    ++m_framesRun;

    if (profiling) {
        using Ms = std::chrono::duration<double, std::milli>;
        const auto tEnd = std::chrono::steady_clock::now();
        const double upd = Ms(tUpdate - tStart).count();
        const double ren = Ms(tRender - tUpdate).count();
        const double pre = Ms(tEnd - tRender).count();
        const double tot = upd + ren + pre;
        m_profUpdateMs += upd;
        m_profRenderMs += ren;
        m_profPresentMs += pre;
        if (tot > m_profMaxMs) m_profMaxMs = tot;
        if (++m_profCount >= m_options.profileEvery) {
            const double avg = (m_profUpdateMs + m_profRenderMs + m_profPresentMs) / m_profCount;
            GE_INFOF("profile", ErrorCode::Ok,
                     "[FRAME PROFILE] frames=%d avg_ms=%.2f update_ms=%.2f render_ms=%.2f "
                     "present_ms=%.2f max_ms=%.2f fps=%.1f",
                     m_profCount, avg, m_profUpdateMs / m_profCount,
                     m_profRenderMs / m_profCount, m_profPresentMs / m_profCount, m_profMaxMs,
                     avg > 0.0 ? 1000.0 / avg : 0.0);
            m_profCount = 0;
            m_profUpdateMs = m_profRenderMs = m_profPresentMs = m_profMaxMs = 0.0;
        }
    }
    Profiler::Get().EndFrame();
}

int Application::Run() {
    if (!m_initialized) {
        GE_ERROR("core", ErrorCode::Unknown, "Application::Run called before Initialize");
        return 1;
    }

    GE_INFOF("core", ErrorCode::Ok, "Entering main loop (headless=%d, smoke=%d, frames=%d)",
             m_headless ? 1 : 0, m_options.smoke ? 1 : 0, m_options.frames);

    if (m_headless) {
        int frameBudget = m_options.frames;
        if (m_options.smoke || frameBudget < 0) frameBudget = 60;
        for (int i = 0; i < frameBudget && !m_quitRequested; ++i) {
            StepFrame(kHeadlessFrameDt);
        }
        if (m_options.smoke) {
            GE_INFOF("smoke", ErrorCode::Ok, "SMOKE PASS: %llu frames simulated",
                     static_cast<unsigned long long>(m_framesRun));
        }
    } else {
        m_time = Time();
        m_time.SetFixedDelta(1.0f / 50.0f);
        int frameBudget = m_options.frames; // --frames N also limits windowed runs (auto-quit)
        if (m_options.offscreen && frameBudget <= 0) frameBudget = 60; // default capture run
        while (!m_quitRequested && m_window != nullptr && !m_window->ShouldClose()) {
            Input::Get().BeginFrame();
            m_window->PollEvents();
            m_events.DispatchDeferred();
            if (m_escapeQuits && Input::Get().KeyPressed(Key::Escape)) {
                // While a game script holds the mouse captured, the first Esc releases the
                // cursor (so the game can pause / show its menu); the next Esc quits.
                if (Input::Get().MouseCaptured()) {
                    Input::Get().SetMouseCaptured(false);
                } else {
                    Quit(0);
                    break;
                }
            }
            StepFrame(0.0f);
            if (frameBudget > 0 && m_framesRun >= frameBudget) break;
        }
    }

    GE_INFOF("core", ErrorCode::Ok, "Shutting down after %llu frames (exit code %d)",
             static_cast<unsigned long long>(m_framesRun), m_exitCode);

    // Auto-export the profiler trace/summary when GE_PROFILE=1 / GE_PROFILE_TRACE is set and
    // the frame threshold was not reached (early quit, headless smoke, etc.).
    Profiler::Get().ExportOnExit();

    for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
        (*it)->OnShutdown();
    }
    m_modules.clear();
    if (m_renderer) {
        m_renderer->Shutdown();
        m_renderer.reset();
    }
    if (m_window) {
        m_window->Destroy();
        m_window.reset();
    }
    if (!m_headless && SDL_WasInit(SDL_INIT_VIDEO) != 0) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    CrashHandler::Uninstall();
    m_initialized = false;
    return m_exitCode;
}

} // namespace ge
