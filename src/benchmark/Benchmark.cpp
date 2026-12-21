#include "benchmark/Benchmark.h"

#include "components/Collider2D.h"
#include "components/RigidBody2DComponent.h"
#include "components/SpriteComponent.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "log/Logger.h"
#include "physics/Physics2D.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Scene.h"

#include "platform/Process.h"
#include "profiler/Profiler.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace ge {

namespace {

using Clock = std::chrono::steady_clock;

double ElapsedMs(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

double PeakMemoryMb() {
    // Platform layering (16.1): Windows psapi lives behind platform::PeakMemoryMb.
    return platform::PeakMemoryMb();
}

// Writes a 24-bit BMP of `width` x `height` pixels (with a non-trivial pattern so the decoder
// does realistic work). Used to measure a ~2 MB texture load without shipping binary fixtures.
bool WriteBenchmarkBmp(const std::string& path, int width, int height) {
    const int rowSize = (width * 3 + 3) & ~3;
    const uint32_t pixelBytes = static_cast<uint32_t>(rowSize * height);
    const uint32_t fileSize = 54u + pixelBytes;
    std::vector<uint8_t> data(fileSize, 0);
    auto put32 = [&data](size_t off, uint32_t v) {
        data[off] = static_cast<uint8_t>(v & 0xFF);
        data[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        data[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        data[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    data[0] = 'B';
    data[1] = 'M';
    put32(2, fileSize);
    put32(10, 54);
    put32(14, 40); // BITMAPINFOHEADER size
    put32(18, static_cast<uint32_t>(width));
    put32(22, static_cast<uint32_t>(height));
    data[26] = 1; // planes
    data[28] = 24; // bits per pixel
    put32(34, pixelBytes);
    for (uint32_t i = 54; i < fileSize; ++i) {
        data[i] = static_cast<uint8_t>((i * 37u) & 0xFFu);
    }
    return fs::WriteBinaryFile(path, data);
}

void CheckThreshold(BenchmarkReport& report, const char* name, double value, double limit,
                    const char* unit) {
    if (value <= limit) return;
    char msg[256];
    std::snprintf(msg, sizeof(msg), "%s %.3f %s exceeds threshold %.3f %s", name, value, unit,
                  limit, unit);
    report.violations.push_back(msg);
    GE_WARNF("benchmark", ErrorCode::Ok, "%s", msg);
}

} // namespace

nlohmann::json BenchmarkReport::ToJson() const {
    nlohmann::json doc;
    doc["engine_version"] = kEngineVersion;
#if defined(_WIN32)
    doc["platform"] = "windows";
#else
    doc["platform"] = "linux";
#endif
    doc["scenarios"] = {
        {"nodes_1000", {{"count", nodeCount}, {"frame_avg_ms", frame1000NodesAvgMs},
                        {"frame_max_ms", frame1000NodesMaxMs}}},
        {"sprites_100", {{"count", spriteCount}, {"frame_ms", sprites100FrameMs}}},
        {"physics_200", {{"count", rigidBodyCount}, {"step_avg_ms", physics200BodiesAvgMs}}},
        {"texture_2mb", {{"bytes", textureBytes}, {"load_ms", textureLoadMs}}},
    };
    doc["metrics"] = {
        {"startup_ms", startupMs},
        {"frame_1000_nodes_ms", frame1000NodesAvgMs},
        {"frame_1000_nodes_max_ms", frame1000NodesMaxMs},
        {"sprites_100_ms", sprites100FrameMs},
        {"physics_200_bodies_ms", physics200BodiesAvgMs},
        {"texture_2mb_load_ms", textureLoadMs},
        {"memory_peak_mb", memoryPeakMb},
    };
    doc["thresholds"] = {
        {"startup_ms", thresholds.startupMs},
        {"frame_1000_nodes_ms", thresholds.frame1000NodesMs},
        {"sprites_100_ms", thresholds.sprites100Ms},
        {"physics_200_bodies_ms", thresholds.physics200BodiesMs},
        {"texture_2mb_load_ms", thresholds.texture2MbLoadMs},
        {"memory_peak_mb", thresholds.memoryPeakMb},
    };
    doc["violations"] = violations;
    doc["within_budget"] = withinBudget;
    return doc;
}

BenchmarkReport RunBenchmark(double startupMsOverride, const BenchmarkThresholds& thresholds) {
    BenchmarkReport report;
    report.thresholds = thresholds;
    ResourceManager& resources = ResourceManager::Get();
    if (resources.BaseDir().empty()) resources.Initialize(paths::ProjectRoot());
    Physics2D& physics = Physics2D::Get();
    if (!physics.IsInitialized()) physics.Initialize(Vec2{0.0f, -9.81f});
    const Clock::time_point internalStart = Clock::now();

    // ---- scenario 1: 1000 nodes (9 groups x 110 children + root + 9 groups = 1000) ----
    {
        GE_PROFILE_SCOPE_CAT("bench.nodes_1000", "bench");
        Scene scene("Bench1000");
        for (int g = 0; g < 9; ++g) {
            Node* group = scene.CreateNode("Group" + std::to_string(g), scene.Root());
            group->SetPosition(Vec3{static_cast<float>(g) * 2.0f, 0.0f, 0.0f});
            for (int i = 0; i < 110; ++i) {
                Node* node = scene.CreateNode("N" + std::to_string(g) + "_" + std::to_string(i), group);
                node->SetPosition(Vec3{static_cast<float>(i % 11) * 0.5f,
                                       static_cast<float>(i / 11) * 0.5f, 0.0f});
                node->SetRotationEuler(Vec3{0.0f, 0.0f, static_cast<float>((i * 3) % 360)});
            }
        }
        scene.Start();
        const int frames = 60;
        double totalMs = 0.0;
        double maxMs = 0.0;
        for (int f = 0; f < frames; ++f) {
            Profiler::Get().BeginFrame();
            const Clock::time_point t0 = Clock::now();
            {
                GE_PROFILE_SCOPE_CAT("bench.nodes_frame", "bench");
                scene.Update(1.0f / 60.0f);
                scene.Render();
            }
            const double dt = ElapsedMs(t0, Clock::now());
            totalMs += dt;
            if (dt > maxMs) maxMs = dt;
            Profiler::Get().EndFrame();
        }
        report.nodeCount = static_cast<int>(scene.NodeCount());
        report.frame1000NodesAvgMs = totalMs / frames;
        report.frame1000NodesMaxMs = maxMs;
    }

    // ---- scenario 2: 100 sprites ----
    {
        GE_PROFILE_SCOPE_CAT("bench.sprites_100", "bench");
        Scene scene("BenchSprites");
        for (int i = 0; i < 100; ++i) {
            Node* node = scene.CreateNode("Sprite" + std::to_string(i));
            node->SetPosition(Vec3{static_cast<float>(i % 10), static_cast<float>(i / 10), 0.0f});
            auto sprite = std::make_unique<SpriteComponent>();
            sprite->size = Vec2{0.5f, 0.5f};
            node->AddComponent(std::move(sprite));
        }
        scene.Start();
        const int frames = 60;
        const Clock::time_point t0 = Clock::now();
        for (int f = 0; f < frames; ++f) {
            scene.Update(1.0f / 60.0f);
            scene.Render();
        }
        report.spriteCount = static_cast<int>(scene.Root()->SubtreeCount()) - 1; // exclude root
        report.sprites100FrameMs = ElapsedMs(t0, Clock::now()) / frames;
    }

    // ---- scenario 3: 200 rigid bodies (fixed-step Box2D world) ----
    {
        GE_PROFILE_SCOPE_CAT("bench.physics_200", "bench");
        Scene scene("BenchPhysics");
        Node* ground = scene.CreateNode("Ground");
        ground->SetPosition(Vec3{0.0f, -5.0f, 0.0f});
        auto groundBox = std::make_unique<BoxCollider2D>();
        groundBox->size = Vec2{60.0f, 1.0f};
        ground->AddComponent(std::move(groundBox));
        for (int i = 0; i < 200; ++i) {
            Node* body = scene.CreateNode("Body" + std::to_string(i));
            body->SetPosition(Vec3{static_cast<float>(i % 20) * 0.6f - 6.0f,
                                   static_cast<float>(i / 20) * 0.6f + 1.0f, 0.0f});
            body->AddComponent(std::make_unique<RigidBody2DComponent>());
            auto box = std::make_unique<BoxCollider2D>();
            box->size = Vec2{0.5f, 0.5f};
            body->AddComponent(std::move(box));
            ++report.rigidBodyCount;
        }
        scene.Start();
        const int steps = 60;
        const float fixedDt = 1.0f / 60.0f;
        double totalMs = 0.0;
        for (int s = 0; s < steps; ++s) {
            const Clock::time_point t0 = Clock::now();
            physics.Step(fixedDt);
            totalMs += ElapsedMs(t0, Clock::now());
        }
        report.physics200BodiesAvgMs = totalMs / steps;
        // Scene destruction detaches components which destroys their Box2D bodies.
    }

    // ---- scenario 4: ~2 MB texture load ----
    {
        GE_PROFILE_SCOPE_CAT("bench.texture_2mb", "bench");
        const std::string path =
            fs::JoinPath(paths::BuildTmpDir(), "benchmark/bench_2mb.bmp");
        if (WriteBenchmarkBmp(path, 1024, 690)) {
            report.textureBytes = fs::FileSize(path);
            const Clock::time_point t0 = Clock::now();
            {
                ResourceHandle<TextureData> texture = resources.Load<TextureData>(path);
                report.textureLoadMs = ElapsedMs(t0, Clock::now());
                if (!texture.IsValid() || texture->IsPlaceholder()) {
                    GE_WARN("benchmark", ErrorCode::ResourceDecodeFailed,
                            "Benchmark texture failed to decode");
                }
            }
            fs::RemoveFile(path);
        } else {
            GE_WARN("benchmark", ErrorCode::FileWriteFailed,
                    "Failed to create benchmark texture fixture");
        }
    }

    // ---- startup and memory ----
    if (startupMsOverride >= 0.0) {
        report.startupMs = startupMsOverride;
    } else {
        report.startupMs = ElapsedMs(internalStart, Clock::now());
    }
    report.memoryPeakMb = PeakMemoryMb();

    // ---- threshold checks (Warn only, never abort) ----
    CheckThreshold(report, "startup_ms", report.startupMs, thresholds.startupMs, "ms");
    CheckThreshold(report, "frame_1000_nodes_ms", report.frame1000NodesAvgMs,
                   thresholds.frame1000NodesMs, "ms");
    CheckThreshold(report, "sprites_100_ms", report.sprites100FrameMs, thresholds.sprites100Ms,
                   "ms");
    CheckThreshold(report, "physics_200_bodies_ms", report.physics200BodiesAvgMs,
                   thresholds.physics200BodiesMs, "ms");
    CheckThreshold(report, "texture_2mb_load_ms", report.textureLoadMs, thresholds.texture2MbLoadMs,
                   "ms");
    CheckThreshold(report, "memory_peak_mb", report.memoryPeakMb, thresholds.memoryPeakMb, "MB");
    report.withinBudget = report.violations.empty();

    GE_INFOF("benchmark", ErrorCode::Ok,
             "1000 nodes: %.3f ms/frame (max %.3f), 100 sprites: %.3f ms, 200 bodies: %.3f ms/step, "
             "2MB texture: %.3f ms, startup: %.3f ms, peak mem: %.1f MB",
             report.frame1000NodesAvgMs, report.frame1000NodesMaxMs, report.sprites100FrameMs,
             report.physics200BodiesAvgMs, report.textureLoadMs, report.startupMs,
             report.memoryPeakMb);

    // When GE_PROFILE=1 is set for the benchmark run, dump the profiler artifacts next to the
    // benchmark report so the headless run can be inspected with chrome://tracing.
    if (Profiler::Get().IsEnabled()) {
        Profiler::Get().ExportAllDefault();
    }
    return report;
}

} // namespace ge
