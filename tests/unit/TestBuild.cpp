#include "GE_Test.h"

#include "stb/stb_image_write.h"

#include "build/AssetImport.h"
#include "build/BuildConfig.h"
#include "build/BuildPipeline.h"
#include "build/PakArchive.h"
#include "build/UpdateChecker.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/onboarding/Onboarding.h"
#include "httplib/httplib.h"
#include "nlohmann/json.hpp"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Process.h"
#include "scene/ProjectTemplate.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace ge;
using namespace ge::editor;

namespace {

struct ProjectRootGuard {
    std::string previous;
    explicit ProjectRootGuard(const std::string& dir) : previous(paths::ProjectRoot()) {
        paths::SetProjectRoot(dir);
    }
    ~ProjectRootGuard() { paths::SetProjectRoot(previous); }
};

std::string ReadFileText(const std::string& path) {
    std::string text;
    fs::ReadTextFile(path, text);
    return text;
}

void WriteFileText(const std::string& path, const std::string& text) {
    fs::CreateParentDirectories(path);
    fs::WriteTextFile(path, text);
}

void WritePng(const std::string& path, int width, int height, int channels, uint8_t fill) {
    fs::CreateParentDirectories(path);
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * channels, fill);
    GE_CHECK(stbi_write_png(path.c_str(), width, height, channels, pixels.data(),
                            width * channels) != 0);
}

void WriteWav(const std::string& path, int sampleRate, int channels, int frames) {
    std::vector<uint8_t> bytes;
    const auto pushStr = [&bytes](const char* s) {
        while (*s != '\0') bytes.push_back(static_cast<uint8_t>(*s++));
    };
    const auto pushU16 = [&bytes](uint16_t v) {
        bytes.push_back(static_cast<uint8_t>(v & 0xFF));
        bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    const auto pushU32 = [&bytes](uint32_t v) {
        for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
    };
    const uint32_t dataBytes = static_cast<uint32_t>(frames) * channels * 2;
    pushStr("RIFF");
    pushU32(36 + dataBytes);
    pushStr("WAVE");
    pushStr("fmt ");
    pushU32(16);
    pushU16(1); // PCM
    pushU16(static_cast<uint16_t>(channels));
    pushU32(static_cast<uint32_t>(sampleRate));
    pushU32(static_cast<uint32_t>(sampleRate * channels * 2));
    pushU16(static_cast<uint16_t>(channels * 2));
    pushU16(16);
    pushStr("data");
    pushU32(dataBytes);
    for (uint32_t i = 0; i < static_cast<uint32_t>(frames) * channels; ++i) {
        const int16_t sample = static_cast<int16_t>(1000 + (i % 17));
        bytes.push_back(static_cast<uint8_t>(sample & 0xFF));
        bytes.push_back(static_cast<uint8_t>((sample >> 8) & 0xFF));
    }
    fs::CreateParentDirectories(path);
    fs::WriteBinaryFile(path, bytes);
}

bool IssueHasCode(const ImportReport& report, const std::string& code) {
    for (const auto& issue : report.issues) {
        if (issue.code == code) return true;
    }
    return false;
}

} // namespace

// ---------------------------------------------------------------------------
// 16: .gebuild config parse / save / validation
// ---------------------------------------------------------------------------
GE_TEST(packaging, gebuild_config_roundtrip_and_validation) {
    BuildConfig def = BuildConfig::Default("My Cool Game!");
    GE_CHECK_EQ(def.name, std::string("My Cool Game!"));
    GE_CHECK_EQ(def.executableName, std::string("My_Cool_Game"));
    GE_CHECK_EQ(BuildConfig::SanitizeExecutableName("   "), std::string("Game"));
    GE_CHECK_EQ(BuildConfig::SanitizeExecutableName("a/b\\c"), std::string("abc"));
    GE_CHECK_EQ(BuildConfig::SanitizeExecutableName("..hidden"), std::string("hidden"));
    std::string message;
    GE_CHECK(def.NormalizeAndValidate(&message));

    const std::string text = BuildConfig::SaveToString(def);
    GE_CHECK(text.find("\"format_version\": 1") != std::string::npos);
    BuildConfig parsed;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(BuildConfig::LoadFromString(text, parsed, &err, &message));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(parsed.name, def.name);
    GE_CHECK_EQ(parsed.startScene, def.startScene);
    GE_CHECK_EQ(parsed.outputDir, def.outputDir);
    GE_CHECK_EQ(parsed.executableName, def.executableName);
    GE_CHECK_EQ(parsed.verifyRun, def.verifyRun);
    GE_CHECK_EQ(parsed.compressPak, def.compressPak);
    GE_CHECK_EQ(parsed.hideConsole, def.hideConsole);

    // New export toggles round-trip through .gebuild JSON (including hide_console).
    BuildConfig toggles = def;
    toggles.compressPak = false;
    toggles.hideConsole = true;
    const std::string toggleText = BuildConfig::SaveToString(toggles);
    GE_CHECK(toggleText.find("\"compress_pak\": false") != std::string::npos);
    GE_CHECK(toggleText.find("\"hide_console\": true") != std::string::npos);
    BuildConfig parsedToggles;
    GE_CHECK(BuildConfig::LoadFromString(toggleText, parsedToggles, &err, &message));
    GE_CHECK_FALSE(parsedToggles.compressPak);
    GE_CHECK_TRUE(parsedToggles.hideConsole);

    // Const live validation must not mutate fields and must reject empty required input.
    BuildConfig empty;
    empty.name.clear();
    std::string liveMsg;
    GE_CHECK_FALSE(empty.Validate(&liveMsg));
    GE_CHECK_TRUE(empty.name.empty());
    GE_CHECK_FALSE(liveMsg.empty());

    BuildConfig bad;
    GE_CHECK_FALSE(BuildConfig::LoadFromString("{not json", bad, &err, &message));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildConfigInvalid));
    GE_CHECK_FALSE(BuildConfig::LoadFromString("{\"format_version\":99}", bad, &err, &message));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildConfigInvalid));
    GE_CHECK_FALSE(BuildConfig::LoadFromString(
        "{\"name\":\"\",\"start_scene\":\"assets/a.gescene\"}", bad, &err, &message));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildConfigInvalid));
    GE_CHECK_FALSE(BuildConfig::LoadFromString(
        "{\"name\":\"X\",\"start_scene\":\"\"}", bad, &err, &message));
    GE_CHECK_FALSE(BuildConfig::LoadFromString("{\"name\":123}", bad, &err, &message));
    GE_CHECK(BuildConfig::LoadFromString(
        "{\"format_version\":1,\"name\":\"X\",\"start_scene\":\"a.gescene\",\"output_dir\":\"out\",\"verify_run\":false}",
        bad, &err, &message));
    GE_CHECK_FALSE(bad.verifyRun);

    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_config");
    fs::RemoveDirectoryRecursive(dir);
    const std::string cfgPath = fs::JoinPath(dir, "smoke.gebuild");
    GE_CHECK(BuildConfig::SaveToFile(def, cfgPath, &err));
    GE_CHECK(fs::IsRegularFile(cfgPath));
    BuildConfig reloaded;
    GE_CHECK(BuildConfig::LoadFromFile(cfgPath, reloaded, &err, &message));
    GE_CHECK_EQ(reloaded.name, def.name);
    GE_CHECK_EQ(fs::Normalize(BuildPipeline::ResolveConfigPath(dir, "smoke")), fs::Normalize(cfgPath));
    GE_CHECK_EQ(fs::Normalize(BuildPipeline::ResolveConfigPath(dir, "smoke.gebuild")),
                fs::Normalize(cfgPath));
    GE_CHECK(BuildPipeline::ResolveConfigPath(dir, "does_not_exist").empty());
    GE_CHECK_FALSE(BuildConfig::LoadFromFile(fs::JoinPath(dir, "missing.gebuild"), bad, &err, &message));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildConfigInvalid));
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16: .gepak archive roundtrip, extraction and path safety
// ---------------------------------------------------------------------------
GE_TEST(packaging, pak_archive_roundtrip_extract_and_safety) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_pak");
    fs::RemoveDirectoryRecursive(dir);
    const std::string pak = fs::JoinPath(dir, "game.gepak");

    const std::string binary("\x00\x01\x02\xFF", 4);
    std::vector<PakArchive::FileData> files = {
        {"project.geproj", "{\"format_version\":1}"},
        {"assets/scripts/a.gelua", "local a = 1\n"},
        {"assets/data.bin", binary},
    };
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(PakArchive::Write(pak, files, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(std::memcmp(PakArchive::Magic(), "GEPAK1\r\n", 8), 0);

    std::vector<PakArchive::Entry> entries;
    GE_CHECK(PakArchive::ReadIndex(pak, entries, &err));
    GE_CHECK_EQ(entries.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(entries[0].path, std::string("assets/data.bin")); // sorted by path
    GE_CHECK_EQ(entries[1].path, std::string("assets/scripts/a.gelua"));
    GE_CHECK_EQ(entries[2].path, std::string("project.geproj"));

    std::string data;
    GE_CHECK(PakArchive::ReadFile(pak, "assets/data.bin", data, &err));
    GE_CHECK_EQ(data, binary);
    GE_CHECK(PakArchive::ReadFile(pak, "assets/scripts/a.gelua", data, &err));
    GE_CHECK_EQ(data, std::string("local a = 1\n"));
    GE_CHECK_FALSE(PakArchive::ReadFile(pak, "missing.txt", data, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildPackageFailed));

    const std::string outDir = fs::JoinPath(dir, "extract");
    size_t count = 0;
    GE_CHECK(PakArchive::ExtractAll(pak, outDir, &count, &err));
    GE_CHECK_EQ(count, static_cast<size_t>(3));
    GE_CHECK_EQ(ReadFileText(fs::JoinPath(outDir, "assets/scripts/a.gelua")),
                std::string("local a = 1\n"));
    std::vector<uint8_t> extractedBytes;
    GE_CHECK(fs::ReadBinaryFile(fs::JoinPath(outDir, "assets/data.bin"), extractedBytes));
    GE_CHECK_EQ(extractedBytes.size(), static_cast<size_t>(4));
    GE_CHECK_EQ(static_cast<int>(extractedBytes[3]), 0xFF);

    // Entry path validation blocks traversal and absolute paths.
    GE_CHECK(PakArchive::IsValidEntryPath("assets/a.png"));
    GE_CHECK_FALSE(PakArchive::IsValidEntryPath("../evil.txt"));
    GE_CHECK_FALSE(PakArchive::IsValidEntryPath("a/../../evil.txt"));
    GE_CHECK_FALSE(PakArchive::IsValidEntryPath("/abs.txt"));
    GE_CHECK_FALSE(PakArchive::IsValidEntryPath("C:/abs.txt"));
    GE_CHECK_FALSE(PakArchive::IsValidEntryPath(""));
    std::vector<PakArchive::FileData> bad = {{"../evil.txt", "x"}};
    GE_CHECK_FALSE(PakArchive::Write(fs::JoinPath(dir, "bad.gepak"), bad, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildPackageFailed));
    std::vector<PakArchive::FileData> dup = {{"a.txt", "1"}, {"a.txt", "2"}};
    GE_CHECK_FALSE(PakArchive::Write(fs::JoinPath(dir, "dup.gepak"), dup, &err));

    // Corrupted / truncated archives fail cleanly with BuildPackageFailed.
    WriteFileText(fs::JoinPath(dir, "corrupt.gepak"), "GEPAK1\r\nXXXXnot a valid archive");
    std::vector<PakArchive::Entry> badEntries;
    GE_CHECK_FALSE(PakArchive::ReadIndex(fs::JoinPath(dir, "corrupt.gepak"), badEntries, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BuildPackageFailed));
    WriteFileText(fs::JoinPath(dir, "badmagic.gepak"), "NOTAPACK");
    GE_CHECK_FALSE(PakArchive::ReadIndex(fs::JoinPath(dir, "badmagic.gepak"), badEntries, &err));
    GE_CHECK_FALSE(PakArchive::ExtractAll(fs::JoinPath(dir, "badmagic.gepak"),
                                          fs::JoinPath(dir, "badout"), nullptr, &err));
    std::vector<uint8_t> pakBytes;
    GE_CHECK(fs::ReadBinaryFile(pak, pakBytes));
    pakBytes.resize(20);
    fs::WriteBinaryFile(fs::JoinPath(dir, "trunc.gepak"), pakBytes);
    GE_CHECK_FALSE(PakArchive::ReadIndex(fs::JoinPath(dir, "trunc.gepak"), badEntries, &err));

    // WriteFromDirectory matches Write for files on disk.
    WriteFileText(fs::JoinPath(dir, "src/assets/hello.txt"), "hello pak");
    const std::string pak2 = fs::JoinPath(dir, "fromdir.gepak");
    GE_CHECK(PakArchive::WriteFromDirectory(pak2, fs::JoinPath(dir, "src"), {"assets/hello.txt"}, &err));
    GE_CHECK(PakArchive::ReadFile(pak2, "assets/hello.txt", data, &err));
    GE_CHECK_EQ(data, std::string("hello pak"));

    // Non-ASCII (Chinese) output paths must work for write/read/extract (Windows UTF-8 path bug).
    const std::string unicodeDir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_pak_霓虹");
    fs::RemoveDirectoryRecursive(unicodeDir);
    const std::string unicodePak = fs::JoinPath(unicodeDir, "霓虹守卫.gepak");
    GE_CHECK(PakArchive::Write(unicodePak, files, &err));
    GE_CHECK(PakArchive::ReadFile(unicodePak, "assets/scripts/a.gelua", data, &err));
    GE_CHECK_EQ(data, std::string("local a = 1\n"));
    size_t unicodeCount = 0;
    GE_CHECK(PakArchive::ExtractAll(unicodePak, fs::JoinPath(unicodeDir, "解包"), &unicodeCount, &err));
    GE_CHECK_EQ(unicodeCount, static_cast<size_t>(3));
    fs::RemoveDirectoryRecursive(unicodeDir);
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16.1: asset import wizard grades issues (Error/Warn/Tip) and writes .geimport
// ---------------------------------------------------------------------------
GE_TEST(packaging, asset_import_wizard_grades_issues_and_writes_geimport) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_import");
    fs::RemoveDirectoryRecursive(dir);
    ProjectRootGuard rootGuard(dir);

    // ---- textures ----
    WritePng(fs::JoinPath(dir, "assets/ok.png"), 64, 64, 3, 128);
    ImportReport report = AssetImport::Inspect("assets/ok.png", dir);
    GE_CHECK(report.ok);
    GE_CHECK_EQ(report.type, std::string("texture"));
    GE_CHECK_EQ(report.Count(ImportSeverity::Error), 0);
    GE_CHECK_EQ(report.Count(ImportSeverity::Tip), 0);
    GE_CHECK_EQ(report.stats["width"].get<int>(), 64);
    GE_CHECK_EQ(report.stats["height"].get<int>(), 64);

    WritePng(fs::JoinPath(dir, "assets/npot.png"), 100, 50, 4, 200);
    report = AssetImport::Inspect("assets/npot.png", dir);
    GE_CHECK(report.ok);
    GE_CHECK(IssueHasCode(report, "non_power_of_two"));
    GE_CHECK(IssueHasCode(report, "alpha_channel"));
    GE_CHECK_EQ(report.settings["suggested_width"].get<int>(), 128);
    GE_CHECK_EQ(report.settings["suggested_height"].get<int>(), 64);

    WriteFileText(fs::JoinPath(dir, "assets/broken.png"), "this is not an image");
    report = AssetImport::Inspect("assets/broken.png", dir);
    GE_CHECK_FALSE(report.ok);
    GE_CHECK(IssueHasCode(report, "decode_failed"));
    GE_CHECK_GE(report.Count(ImportSeverity::Error), 1);

    report = AssetImport::Inspect("assets/missing.png", dir);
    GE_CHECK_FALSE(report.ok);
    GE_CHECK(IssueHasCode(report, "file_missing"));

    WriteFileText(fs::JoinPath(dir, "assets/readme.txt"), "text");
    report = AssetImport::Inspect("assets/readme.txt", dir);
    GE_CHECK_FALSE(report.ok);
    GE_CHECK_EQ(report.type, std::string("unknown"));
    GE_CHECK(IssueHasCode(report, "unsupported_format"));

    // ---- models ----
    WriteFileText(fs::JoinPath(dir, "assets/tri.obj"),
                  "o tri\n"
                  "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
                  "vt 0 0\nvt 1 0\nvt 0 1\n"
                  "vn 0 0 1\n"
                  "f 1/1/1 2/2/1 3/3/1\n");
    report = AssetImport::Inspect("assets/tri.obj", dir);
    GE_CHECK(report.ok);
    GE_CHECK_EQ(report.type, std::string("model"));
    GE_CHECK_EQ(report.stats["vertices"].get<size_t>(), static_cast<size_t>(3));
    GE_CHECK_EQ(report.stats["faces"].get<size_t>(), static_cast<size_t>(1));
    GE_CHECK_FALSE(IssueHasCode(report, "missing_normals"));
    GE_CHECK_FALSE(IssueHasCode(report, "missing_uvs"));
    GE_CHECK(IssueHasCode(report, "axis_check"));

    WriteFileText(fs::JoinPath(dir, "assets/bare.obj"), "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    report = AssetImport::Inspect("assets/bare.obj", dir);
    GE_CHECK(report.ok);
    GE_CHECK(IssueHasCode(report, "missing_normals"));
    GE_CHECK(IssueHasCode(report, "missing_uvs"));
    GE_CHECK_EQ(report.settings["generate_normals"].get<bool>(), true);

    WriteFileText(fs::JoinPath(dir, "assets/huge.obj"), "v 0 0 0\nv 5000 0 0\nv 0 1 0\nf 1 2 3\n");
    report = AssetImport::Inspect("assets/huge.obj", dir);
    GE_CHECK(report.ok);
    GE_CHECK(IssueHasCode(report, "too_large"));
    GE_CHECK_GE(report.Count(ImportSeverity::Warn), 1);

    WriteFileText(fs::JoinPath(dir, "assets/empty.obj"), "v 0 0 0\n");
    report = AssetImport::Inspect("assets/empty.obj", dir);
    GE_CHECK_FALSE(report.ok);
    GE_CHECK(IssueHasCode(report, "obj_no_geometry"));

    // ---- audio ----
    WriteWav(fs::JoinPath(dir, "assets/ok.wav"), 44100, 1, 8820); // 0.2s mono 44.1kHz
    report = AssetImport::Inspect("assets/ok.wav", dir);
    GE_CHECK(report.ok);
    GE_CHECK_EQ(report.type, std::string("audio"));
    GE_CHECK_EQ(report.stats["sample_rate"].get<int>(), 44100);
    GE_CHECK_EQ(report.stats["channels"].get<int>(), 1);
    GE_CHECK_EQ(report.Count(ImportSeverity::Error), 0);

    WriteWav(fs::JoinPath(dir, "assets/lowrate.wav"), 22050, 1, 4410);
    report = AssetImport::Inspect("assets/lowrate.wav", dir);
    GE_CHECK(report.ok);
    GE_CHECK(IssueHasCode(report, "unusual_sample_rate"));
    GE_CHECK_GE(report.Count(ImportSeverity::Warn), 1);

    WriteFileText(fs::JoinPath(dir, "assets/bad.wav"), "RIFFxxxxWAVEnope");
    report = AssetImport::Inspect("assets/bad.wav", dir);
    GE_CHECK_FALSE(report.ok);
    GE_CHECK(IssueHasCode(report, "audio_decode_failed"));

    // ---- .geimport generation ----
    ImportReport npotReport = AssetImport::Inspect("assets/npot.png", dir);
    std::string settingsPath;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(AssetImport::SaveSettings(npotReport, &settingsPath, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(fs::Normalize(settingsPath),
                fs::Normalize(fs::JoinPath(dir, "assets/npot.png.geimport")));
    GE_CHECK(fs::IsRegularFile(settingsPath));
    nlohmann::json doc;
    GE_CHECK(AssetImport::LoadSettings(settingsPath, doc, &err));
    GE_CHECK_EQ(doc["format_version"].get<int>(), 1);
    GE_CHECK_EQ(doc["asset"].get<std::string>(), std::string("assets/npot.png"));
    GE_CHECK_EQ(doc["type"].get<std::string>(), std::string("texture"));
    GE_CHECK_EQ(doc["ok"].get<bool>(), true);
    GE_CHECK_EQ(doc["settings"]["suggested_width"].get<int>(), 128);
    GE_CHECK(doc["issues"].is_array() && !doc["issues"].empty());
    bool hasTipSeverity = false;
    for (const auto& issue : doc["issues"]) {
        if (issue.value("severity", "") == "tip") hasTipSeverity = true;
    }
    GE_CHECK(hasTipSeverity);
    GE_CHECK_EQ(ImportSeverityFromName("error") == ImportSeverity::Error, true);
    GE_CHECK_EQ(std::string(ImportSeverityName(ImportSeverity::Warn)), std::string("warn"));
    nlohmann::json badDoc;
    GE_CHECK_FALSE(AssetImport::LoadSettings(fs::JoinPath(dir, "assets/nope.geimport"), badDoc, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::ResourceNotFound));
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16: one-click export -> standalone exe + .gepak + verified headless smoke log
// ---------------------------------------------------------------------------
GE_TEST(packaging, export_pipeline_produces_standalone_exe_and_verified_smoke) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_export");
    fs::RemoveDirectoryRecursive(dir);
    const std::string projectDir = fs::JoinPath(dir, "project");
    TemplateCreateResult created =
        ProjectTemplate::CreateProject("2d_platformer", "Export Smash", projectDir);
    GE_CHECK_MSG(created.ok, created.message.c_str());
    ProjectRootGuard rootGuard(projectDir);

    // GERuntime is built next to GEEditor (CMake add_dependencies).
    const std::string runtimeExe = BuildPipeline::FindRuntimeExecutable();
    GE_CHECK(!runtimeExe.empty());

    BuildConfig config = BuildPipeline::DefaultConfigForProject(projectDir, "");
    GE_CHECK_EQ(config.name, std::string("Export Smash"));
    GE_CHECK_EQ(config.executableName, std::string("Export_Smash"));
    GE_CHECK_EQ(config.startScene, created.startScene);
    GE_CHECK(config.verifyRun);
    config.outputDir = fs::JoinPath(dir, "out"); // absolute output dir

    BuildResult result;
    const bool exported = BuildPipeline::Export(config, projectDir, result);
    GE_CHECK_MSG(exported, result.message.c_str());
    GE_CHECK(result.ok);
    GE_CHECK_EQ(ToInt(result.error), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(fs::FileName(result.executablePath), std::string("Export_Smash.exe"));
    GE_CHECK_EQ(fs::FileName(result.pakPath), std::string("Export_Smash.gepak"));
    GE_CHECK(fs::IsRegularFile(result.executablePath));
    GE_CHECK(fs::IsRegularFile(result.pakPath));
    GE_CHECK(fs::IsRegularFile(result.logPath));
    GE_CHECK_GE(result.fileCount, 4);
    GE_CHECK_GT(result.pakBytes, static_cast<uint64_t>(100));
    GE_CHECK(result.runtimeVerified);
    GE_CHECK_EQ(result.runtimeExitCode, 0);
#if defined(__MINGW32__) && defined(_WIN32)
    // MinGW builds bundle the runtime DLLs next to the exported executable.
    GE_CHECK_GE(result.runtimeDlls.size(), static_cast<size_t>(2));
    for (const auto& dll : result.runtimeDlls) {
        GE_CHECK(fs::IsRegularFile(fs::JoinPath(result.outputDir, dll)));
    }
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(result.outputDir, "libstdc++-6.dll")));
#endif
    // Log validation: captured runtime log shows smoke pass, scene load and runtime marker.
    GE_CHECK(result.runtimeOutput.find("SMOKE PASS") != std::string::npos);
    GE_CHECK(result.runtimeOutput.find("Loaded scene 'Main'") != std::string::npos);
    GE_CHECK(result.runtimeOutput.find("GERuntime ready") != std::string::npos);
    // Build log written with stages and final result.
    const std::string buildLog = ReadFileText(result.logPath);
    GE_CHECK(buildLog.find("RESULT: OK") != std::string::npos);
    GE_CHECK(buildLog.find("Runtime smoke verified") != std::string::npos);

    // The exported package contains the remapped project files.
    std::vector<PakArchive::Entry> entries;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(PakArchive::ReadIndex(result.pakPath, entries, &err));
    const auto hasEntry = [&entries](const std::string& path) {
        for (const auto& entry : entries) {
            if (entry.path == path) return true;
        }
        return false;
    };
    GE_CHECK(hasEntry("project.geproj"));
    GE_CHECK(hasEntry("assets/scenes/main.gescene"));
    GE_CHECK(hasEntry("assets/scripts/player.gelua"));
    GE_CHECK(hasEntry("assets/prefabs/coin.geprefab"));
    std::string projText;
    GE_CHECK(PakArchive::ReadFile(result.pakPath, "project.geproj", projText, &err));
    const nlohmann::json projDoc = nlohmann::json::parse(projText, nullptr, false);
    GE_CHECK(projDoc.is_object());
    GE_CHECK_EQ(projDoc["name"].get<std::string>(), std::string("Export Smash"));

    // Runtime extracted the package into <out>/.gepak_cache/<stem> for path remapping.
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(result.outputDir, ".gepak_cache/Export_Smash/project.geproj")));
    GE_CHECK(result.ToJson()["runtime_verified"].get<bool>());

    // ---- failure cases ----
    BuildConfig missingScene = config;
    missingScene.startScene = "assets/scenes/nope.gescene";
    missingScene.outputDir = fs::JoinPath(dir, "out_missing");
    BuildResult missingResult;
    GE_CHECK_FALSE(BuildPipeline::Export(missingScene, projectDir, missingResult));
    GE_CHECK_EQ(ToInt(missingResult.error), ToInt(ErrorCode::BuildStageFailed));
    GE_CHECK(fs::IsRegularFile(missingResult.logPath)); // log also written on failure

    BuildConfig invalid = config;
    invalid.name = "";
    BuildResult invalidResult;
    GE_CHECK_FALSE(BuildPipeline::Export(invalid, projectDir, invalidResult));
    GE_CHECK_EQ(ToInt(invalidResult.error), ToInt(ErrorCode::BuildConfigInvalid));

    // ---- .gebuild on disk drives the same export ----
    config.verifyRun = false;
    config.outputDir = "dist_rel"; // relative to the project root
    const std::string cfgPath = fs::JoinPath(projectDir, "smoke.gebuild");
    GE_CHECK(BuildConfig::SaveToFile(config, cfgPath, &err));
    BuildConfig loaded;
    std::string message;
    GE_CHECK(BuildConfig::LoadFromFile(cfgPath, loaded, &err, &message));
    BuildResult relativeResult;
    GE_CHECK_MSG(BuildPipeline::Export(loaded, projectDir, relativeResult),
                 relativeResult.message.c_str());
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(projectDir, "dist_rel/Export_Smash.exe")));
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(projectDir, "dist_rel/Export_Smash.gepak")));
    GE_CHECK_FALSE(relativeResult.runtimeVerified); // verify_run=false skips the smoke run

    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16: CLI --export mode (hidden headless child process) prints JSON and exports
// ---------------------------------------------------------------------------
GE_TEST(packaging, cli_export_mode_runs_headlessly) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_cli");
    fs::RemoveDirectoryRecursive(dir);
    const std::string projectDir = fs::JoinPath(dir, "project");
    TemplateCreateResult created =
        ProjectTemplate::CreateProject("fps_target", "Cli Export", projectDir);
    GE_CHECK_MSG(created.ok, created.message.c_str());

    const std::string runtimeExe = BuildPipeline::FindRuntimeExecutable();
    GE_CHECK(!runtimeExe.empty());
    const std::string editorExe = fs::JoinPath(
        fs::ParentPath(runtimeExe),
#if defined(_WIN32)
        "GEEditor.exe"
#else
        "GEEditor"
#endif
    );
    GE_CHECK(fs::IsRegularFile(editorExe));
    const platform::ProcessResult run = platform::RunProcessHidden(
        editorExe, {"--headless", "--export", "CliGame", "--project", projectDir}, dir, 60000,
        true);
    GE_CHECK_MSG(run.launched, run.error.c_str());
    GE_CHECK_FALSE(run.timedOut);
    GE_CHECK_EQ(run.exitCode, 0);
    GE_CHECK(run.output.find("\"ok\": true") != std::string::npos);
    GE_CHECK(run.output.find("\"runtime_verified\": true") != std::string::npos);
    const std::string outDir = fs::JoinPath(projectDir, "dist/CliGame");
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(outDir, "CliGame.exe")));
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(outDir, "CliGame.gepak")));
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(paths::LogsDir(), "build_CliGame.log")));
    fs::RemoveFile(fs::JoinPath(paths::LogsDir(), "build_CliGame.log"));
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16.1: read-only update check (local server + silent failure + settings merge)
// ---------------------------------------------------------------------------
GE_TEST(packaging, update_checker_readonly_and_silent_failure) {
    GE_CHECK_EQ(UpdateChecker::CompareVersions("0.14.0", "0.13.0"), 1);
    GE_CHECK_EQ(UpdateChecker::CompareVersions("v0.13.0", "0.13.0"), 0);
    GE_CHECK_EQ(UpdateChecker::CompareVersions("0.12.9", "0.13.0"), -1);
    GE_CHECK_EQ(UpdateChecker::CompareVersions("1.0.0-beta", "1.0.0"), 0);
    GE_CHECK_EQ(UpdateChecker::CompareVersions("1.0.0", "1.0.1"), -1);

    UpdateCheckResult result = UpdateChecker::ParseVersionList(
        R"({"version":"9.9.9","url":"https://example.invalid/dl","notes":"new stuff"})", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::UpdateAvailable);
    GE_CHECK_EQ(result.latestVersion, std::string("9.9.9"));
    GE_CHECK_EQ(result.downloadUrl, std::string("https://example.invalid/dl"));
    GE_CHECK_EQ(result.notes, std::string("new stuff"));
    result = UpdateChecker::ParseVersionList(R"({"latest_version":"0.13.0"})", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::UpToDate);
    GE_CHECK(UpdateChecker::DefaultFeedUrl().find(
                 "api.github.com/repos/qiudidia0327/GEngine/releases/latest") != std::string::npos);
    // GitHub Releases API payload: tag_name + html_url/body + downloadable .exe asset.
    result = UpdateChecker::ParseVersionList(
        R"({"tag_name":"v9.9.9","html_url":"https://github.com/qiudidia0327/GEngine/releases/tag/v9.9.9","body":"release notes","assets":[{"name":"GEngine-Setup-9.9.9.exe","browser_download_url":"https://github.com/qiudidia0327/GEngine/releases/download/v9.9.9/GEngine-Setup-9.9.9.exe"}]})",
        "4.2.0");
    GE_CHECK(result.status == UpdateStatus::UpdateAvailable);
    GE_CHECK_EQ(result.latestVersion, std::string("v9.9.9"));
    GE_CHECK_EQ(result.downloadUrl,
                std::string("https://github.com/qiudidia0327/GEngine/releases/download/v9.9.9/GEngine-Setup-9.9.9.exe"));
    GE_CHECK_EQ(result.notes, std::string("release notes"));
    result = UpdateChecker::ParseVersionList(
        R"({"tag_name":"v4.2.0","html_url":"https://github.com/qiudidia0327/GEngine/releases/tag/v4.2.0","body":"notes"})",
        "4.2.0");
    GE_CHECK(result.status == UpdateStatus::UpToDate);
    GE_CHECK_EQ(result.downloadUrl,
                std::string("https://github.com/qiudidia0327/GEngine/releases/tag/v4.2.0"));
    result = UpdateChecker::ParseVersionList("not json", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::Failed);
    result = UpdateChecker::ParseVersionList(R"({"notes":"no version"})", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::Failed);

    // No URL configured -> disabled (no network request).
    result = UpdateChecker::CheckForUpdates("", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::Disabled);

    // Local loopback version server.
    std::atomic<int> hits{0};
    httplib::Server server;
    server.Get("/latest.json", [&](const httplib::Request&, httplib::Response& res) {
        hits.fetch_add(1);
        res.set_content(
            R"({"version":"1.2.3","url":"https://example.invalid/get","notes":"hello"})",
            "application/json");
    });
    server.Get("/broken", [](const httplib::Request&, httplib::Response& res) {
        res.status = 500;
        res.set_content("oops", "text/plain");
    });
    server.Get("/badjson", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{not json", "application/json");
    });
    const int port = server.bind_to_any_port("127.0.0.1");
    GE_CHECK_GT(port, 0);
    std::thread serverThread([&server]() { server.listen_after_bind(); });
    server.wait_until_ready();
    const std::string base = "http://127.0.0.1:" + std::to_string(port);

    result = UpdateChecker::CheckForUpdates(base + "/latest.json", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::UpdateAvailable);
    GE_CHECK_EQ(result.latestVersion, std::string("1.2.3"));
    GE_CHECK_EQ(result.downloadUrl, std::string("https://example.invalid/get"));
    GE_CHECK_EQ(result.notes, std::string("hello"));
    result = UpdateChecker::CheckForUpdates(base + "/broken", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::Failed);
    result = UpdateChecker::CheckForUpdates(base + "/badjson", "0.14.0");
    GE_CHECK(result.status == UpdateStatus::Failed);
    // Unreachable endpoint fails silently (status Failed, no exception/crash).
    result = UpdateChecker::CheckForUpdates("http://127.0.0.1:1/unreachable", "0.14.0", 1200);
    GE_CHECK(result.status == UpdateStatus::Failed);
    server.stop();
    if (serverThread.joinable()) serverThread.join();

    // URL config stored in user_settings.json merges with existing keys.
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_update");
    fs::RemoveDirectoryRecursive(dir);
    const std::string settingsPath = fs::JoinPath(dir, "user_settings.json");
    WriteFileText(settingsPath, R"({"shortcuts":{"save":"Ctrl+S"}})");
    GE_CHECK(UpdateChecker::SaveUrlToSettings(settingsPath, "https://example.invalid/latest.json"));
    GE_CHECK_EQ(UpdateChecker::LoadUrlFromSettings(settingsPath),
                std::string("https://example.invalid/latest.json"));
    const nlohmann::json doc = nlohmann::json::parse(ReadFileText(settingsPath), nullptr, false);
    GE_CHECK(doc.is_object());
    GE_CHECK_EQ(doc["shortcuts"]["save"].get<std::string>(), std::string("Ctrl+S"));
    GE_CHECK_EQ(doc["update_url"].get<std::string>(), std::string("https://example.invalid/latest.json"));
    GE_CHECK(UpdateChecker::LoadUrlFromSettings(fs::JoinPath(dir, "missing.json")).empty());
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16.1: 5-step onboarding state persisted in user_settings.json (skip/replay)
// ---------------------------------------------------------------------------
GE_TEST(packaging, onboarding_guide_state_and_settings_merge) {
    Onboarding& guide = Onboarding::Get();
    guide.Reset();
    GE_CHECK_EQ(Onboarding::kStepCount, 5);
    GE_CHECK_EQ(guide.Step(), 0);
    GE_CHECK(guide.ShouldShowOnFirstRun());
    GE_CHECK_FALSE(guide.IsCompleted());
    GE_CHECK_FALSE(guide.IsSkipped());

    guide.Back();
    GE_CHECK_EQ(guide.Step(), 0);
    for (int i = 0; i < 10; ++i) guide.Next();
    GE_CHECK_EQ(guide.Step(), 4);
    guide.GoTo(2);
    GE_CHECK_EQ(guide.Step(), 2);
    guide.GoTo(99);
    GE_CHECK_EQ(guide.Step(), 4);
    guide.GoTo(-5);
    GE_CHECK_EQ(guide.Step(), 0);
    for (int i = 0; i < 5; ++i) {
        GE_CHECK(Onboarding::StepTitleKey(i) != nullptr);
        GE_CHECK(Onboarding::StepBodyKey(i) != nullptr);
    }

    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_build_guide");
    fs::RemoveDirectoryRecursive(dir);
    const std::string settingsPath = fs::JoinPath(dir, "user_settings.json");
    WriteFileText(settingsPath, R"({"shortcuts":{"save":"Ctrl+Shift+S"},"language":"en-US"})");
    guide.Next();
    guide.Next();
    GE_CHECK(guide.SaveToFile(settingsPath));
    nlohmann::json doc = nlohmann::json::parse(ReadFileText(settingsPath), nullptr, false);
    GE_CHECK(doc.is_object());
    GE_CHECK_EQ(doc["shortcuts"]["save"].get<std::string>(), std::string("Ctrl+Shift+S"));
    GE_CHECK_EQ(doc["language"].get<std::string>(), std::string("en-US"));
    GE_CHECK_EQ(doc["onboarding"]["step"].get<int>(), 2);

    guide.Reset();
    guide.LoadFromFile(settingsPath);
    GE_CHECK_EQ(guide.Step(), 2);
    GE_CHECK(guide.ShouldShowOnFirstRun());

    // Skip hides the guide on next launch.
    guide.Skip();
    GE_CHECK_FALSE(guide.ShouldShowOnFirstRun());
    GE_CHECK(guide.SaveToFile(settingsPath));
    guide.Reset();
    guide.LoadFromFile(settingsPath);
    GE_CHECK(guide.IsSkipped());
    GE_CHECK_FALSE(guide.ShouldShowOnFirstRun());

    // Replay from Help menu restarts at step 1.
    guide.ResetForReplay();
    GE_CHECK_EQ(guide.Step(), 0);
    GE_CHECK(guide.ShouldShowOnFirstRun());
    GE_CHECK_FALSE(guide.IsSkipped());

    // Completing persists completion.
    guide.Next();
    guide.Complete();
    GE_CHECK(guide.IsCompleted());
    GE_CHECK_EQ(guide.Step(), 4);
    GE_CHECK_FALSE(guide.ShouldShowOnFirstRun());
    GE_CHECK(guide.SaveToFile(settingsPath));
    guide.Reset();
    guide.LoadFromFile(settingsPath);
    GE_CHECK(guide.IsCompleted());
    GE_CHECK_FALSE(guide.ShouldShowOnFirstRun());

    // Missing/corrupt settings fall back to defaults (first run shows the guide).
    guide.LoadFromFile(fs::JoinPath(dir, "missing.json"));
    GE_CHECK_EQ(guide.Step(), 0);
    GE_CHECK(guide.ShouldShowOnFirstRun());
    WriteFileText(fs::JoinPath(dir, "bad.json"), "{bad json");
    guide.LoadFromFile(fs::JoinPath(dir, "bad.json"));
    GE_CHECK_EQ(guide.Step(), 0);
    guide.Reset();
    fs::RemoveDirectoryRecursive(dir);
}

// ---------------------------------------------------------------------------
// 16.1: i18n language switching/key parity + platform isolation + CMake branches
// ---------------------------------------------------------------------------
GE_TEST(packaging, i18n_languages_and_platform_isolation) {
    const std::string engineRoot = paths::EngineRoot();
    std::string zhText;
    std::string enText;
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(engineRoot, "assets/i18n/zh-CN.json"), zhText));
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(engineRoot, "assets/i18n/en-US.json"), enText));
    const nlohmann::json zh = nlohmann::json::parse(zhText, nullptr, false);
    const nlohmann::json en = nlohmann::json::parse(enText, nullptr, false);
    GE_CHECK(zh.is_object());
    GE_CHECK(en.is_object());
    GE_CHECK_EQ(zh.size(), en.size());
    for (auto it = zh.begin(); it != zh.end(); ++it) {
        GE_CHECK(en.contains(it.key()));
        GE_CHECK(it.value().is_string() && !it.value().get<std::string>().empty());
        GE_CHECK(en[it.key()].is_string() && !en[it.key()].get<std::string>().empty());
    }
    const char* requiredKeys[] = {"panel.ai",         "menu.project.export", "menu.file.import",
                                  "import.title",     "export.title",        "guide.title",
                                  "guide.step5.body", "update.available",    "menu.help.guide",
                                  "menu.help.check_updates", "menu.editor.language"};
    for (const char* key : requiredKeys) {
        GE_CHECK_MSG(zh.contains(key), key);
        GE_CHECK_MSG(en.contains(key), key);
    }

    // Switching languages changes translated text immediately.
    I18n::Get().Initialize("zh-CN");
    const std::string zhAi = tr("panel.ai");
    GE_CHECK(I18n::Get().SetLanguage("en-US"));
    const std::string enAi = tr("panel.ai");
    GE_CHECK(zhAi != enAi);
    GE_CHECK_EQ(enAi, std::string("AI Assistant"));
    GE_CHECK(I18n::Get().SetLanguage("zh-CN"));
    GE_CHECK_EQ(tr("panel.ai"), zhAi);

    // Platform isolation: no Windows-only headers/APIs outside src/platform/.
    const std::string srcDir = fs::JoinPath(engineRoot, "src");
    const std::string srcNorm = fs::Normalize(srcDir);
    int scanned = 0;
    std::vector<std::string> violations;
    for (const auto& file : fs::ListDirectory(srcDir, true)) {
        const std::string norm = fs::Normalize(file);
        if (norm.size() <= srcNorm.size() + 1) continue;
        const std::string rel = norm.substr(srcNorm.size() + 1);
        if (rel.rfind("platform/", 0) == 0) continue;
        const std::string ext = fs::Extension(rel);
        if (ext != ".cpp" && ext != ".h" && ext != ".hpp" && ext != ".c") continue;
        std::string text;
        if (!fs::ReadTextFile(norm, text)) continue;
        ++scanned;
        const char* banned[] = {"#include <windows.h>", "#include <winhttp.h>",
                                "#include <psapi.h>",   "MiniDumpWriteDump",
                                "WinHttpOpen",         "CreateJobObject",
                                "IDLE_PRIORITY_CLASS"};
        for (const char* token : banned) {
            if (text.find(token) != std::string::npos) {
                violations.push_back(rel + ": " + token);
            }
        }
    }
    GE_CHECK_GT(scanned, 30);
    if (!violations.empty()) {
        GE_FAIL("Windows API leak outside platform/: " + violations[0]);
    }

    // CMake reserves the Linux branch and builds the standalone runtime target.
    std::string cmake;
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(engineRoot, "CMakeLists.txt"), cmake));
    GE_CHECK(cmake.find("GE_PLATFORM_LINUX") != std::string::npos);
    GE_CHECK(cmake.find("GERuntime") != std::string::npos);
    GE_CHECK(cmake.find("CrashHandlerPosix.cpp") != std::string::npos);
    GE_CHECK(cmake.find("HttpClientPosix.cpp") != std::string::npos);
    GE_CHECK(cmake.find("ProcessPosix.cpp") != std::string::npos);
    // GE_PLATFORM_LINUX compile definition exists for non-Windows targets.
    GE_CHECK(cmake.find("GE_PLATFORM_LINUX=1") != std::string::npos);
#if defined(_WIN32)
    GE_CHECK(!BuildPipeline::FindRuntimeExecutable().empty());
#endif
}

GE_TEST(packaging, list_project_scenes_for_export_wizard) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_list_scenes");
    fs::RemoveDirectoryRecursive(dir);
    WriteFileText(fs::JoinPath(dir, "assets/scenes/b.gescene"), "{}");
    WriteFileText(fs::JoinPath(dir, "assets/scenes/a.gescene"), "{}");
    WriteFileText(fs::JoinPath(dir, "assets/scenes/sub/c.gescene"), "{}");
    WriteFileText(fs::JoinPath(dir, "assets/scripts/not_scene.gelua"), "--");
    const std::vector<std::string> scenes = BuildPipeline::ListProjectScenes(dir);
    GE_CHECK_EQ(static_cast<int>(scenes.size()), 3);
    GE_CHECK_EQ(scenes[0], std::string("assets/scenes/a.gescene"));
    GE_CHECK_EQ(scenes[1], std::string("assets/scenes/b.gescene"));
    GE_CHECK_EQ(scenes[2], std::string("assets/scenes/sub/c.gescene"));
    GE_CHECK(BuildPipeline::ListProjectScenes(fs::JoinPath(dir, "missing")).empty());
    // Default export config falls back to the first scene when there is no project.geproj.
    const BuildConfig def = BuildPipeline::DefaultConfigForProject(dir);
    GE_CHECK_EQ(def.startScene, std::string("assets/scenes/a.gescene"));
    fs::RemoveDirectoryRecursive(dir);
}
