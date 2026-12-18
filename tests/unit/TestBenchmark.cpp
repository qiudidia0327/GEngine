#include "GE_Test.h"

#include "benchmark/Benchmark.h"

#include <string>

using namespace ge;

GE_TEST(benchmark, report_metrics_and_json_schema) {
    const BenchmarkReport report = RunBenchmark(5.0);

    GE_CHECK_EQ(report.nodeCount, 1000);
    GE_CHECK_EQ(report.spriteCount, 100);
    GE_CHECK_EQ(report.rigidBodyCount, 200);

    GE_CHECK_GT(report.frame1000NodesAvgMs, 0.0);
    GE_CHECK_GT(report.frame1000NodesMaxMs, 0.0);
    GE_CHECK_GE(report.frame1000NodesMaxMs, report.frame1000NodesAvgMs);
    GE_CHECK_GT(report.sprites100FrameMs, 0.0);
    GE_CHECK_GT(report.physics200BodiesAvgMs, 0.0);

    // ~2 MB BMP fixture is generated, measured and cleaned up by the benchmark.
    GE_CHECK_GE(report.textureBytes, static_cast<uint64_t>(2 * 1024 * 1024));
    GE_CHECK_GT(report.textureLoadMs, 0.0);

    GE_CHECK_NEAR(report.startupMs, 5.0, 1e-6);
    GE_CHECK_GT(report.memoryPeakMb, 0.0);

    const nlohmann::json doc = report.ToJson();
    GE_CHECK_EQ(doc["metrics"]["startup_ms"].get<double>(), 5.0);
    GE_CHECK_GT(doc["metrics"]["frame_1000_nodes_ms"].get<double>(), 0.0);
    GE_CHECK_GT(doc["metrics"]["physics_200_bodies_ms"].get<double>(), 0.0);
    GE_CHECK_GT(doc["metrics"]["texture_2mb_load_ms"].get<double>(), 0.0);
    GE_CHECK_GT(doc["metrics"]["memory_peak_mb"].get<double>(), 0.0);

    GE_CHECK_EQ(doc["scenarios"]["nodes_1000"]["count"].get<int>(), 1000);
    GE_CHECK_EQ(doc["scenarios"]["sprites_100"]["count"].get<int>(), 100);
    GE_CHECK_EQ(doc["scenarios"]["physics_200"]["count"].get<int>(), 200);
    GE_CHECK_GE(doc["scenarios"]["texture_2mb"]["bytes"].get<uint64_t>(),
                static_cast<uint64_t>(2 * 1024 * 1024));

    GE_CHECK_EQ(doc["thresholds"]["startup_ms"].get<double>(), 3000.0);
    GE_CHECK_EQ(doc["thresholds"]["frame_1000_nodes_ms"].get<double>(), 8.0);
    GE_CHECK_EQ(doc["thresholds"]["memory_peak_mb"].get<double>(), 512.0);
    GE_CHECK(doc["within_budget"].is_boolean());
    GE_CHECK(doc["violations"].is_array());
    GE_CHECK_EQ(doc["platform"].get<std::string>(),
                std::string(
#if defined(_WIN32)
                    "windows"
#else
                    "linux"
#endif
                    ));

    // An impossible threshold must be reported as a violation without aborting the benchmark.
    BenchmarkThresholds strict;
    strict.startupMs = 0.001;
    const BenchmarkReport strictReport = RunBenchmark(10.0, strict);
    GE_CHECK_FALSE(strictReport.withinBudget);
    GE_CHECK_FALSE(strictReport.violations.empty());
    GE_CHECK_EQ(strictReport.ToJson()["within_budget"].get<bool>(), false);
}
