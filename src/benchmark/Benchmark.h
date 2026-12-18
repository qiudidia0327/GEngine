#pragma once

#include "nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ge {

// Performance thresholds from design section 4.10 / stage 12.1 (initial suggestions, calibrated
// on the development machine and documented in docs/performance_baseline.md).
struct BenchmarkThresholds {
    double startupMs = 3000.0;
    double frame1000NodesMs = 8.0;
    double physics200BodiesMs = 8.0;
    double sprites100Ms = 8.0;
    double texture2MbLoadMs = 100.0;
    double memoryPeakMb = 512.0;
};

// Measurements produced by the headless benchmark scenarios.
struct BenchmarkReport {
    double startupMs = 0.0;

    int nodeCount = 0;
    double frame1000NodesAvgMs = 0.0;
    double frame1000NodesMaxMs = 0.0;

    int spriteCount = 0;
    double sprites100FrameMs = 0.0;

    int rigidBodyCount = 0;
    double physics200BodiesAvgMs = 0.0;

    double textureLoadMs = 0.0;
    uint64_t textureBytes = 0;

    double memoryPeakMb = 0.0;

    BenchmarkThresholds thresholds;
    std::vector<std::string> violations;
    bool withinBudget = true;

    // JSON schema consumed by docs/performance_baseline.md and CI comparisons.
    nlohmann::json ToJson() const;
};

// Runs the three benchmark scenarios (1000 nodes, 100 sprites, 200 rigid bodies), a 2 MB texture
// load and the peak memory measurement. `startupMsOverride` >= 0 replaces the measured startup
// value (the --benchmark entry point passes the real process boot time).
BenchmarkReport RunBenchmark(double startupMsOverride = -1.0,
                             const BenchmarkThresholds& thresholds = BenchmarkThresholds{});

} // namespace ge
