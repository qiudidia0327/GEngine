// GEngine 4.0 resource import enhancement — suite "import4".
// Covers: AssetImport::Import (copy / overwrite / dest / atlas slice / tilemap bridge),
// glTF 2.0 (.gltf data URI + .glb) validation and ResourceManager decoding, atlas slicer,
// error paths with no residue, and v2.8.1 Inspect/SaveSettings/LoadSettings compatibility.

#include "GE_Test.h"

#include "build/AssetImport.h"
#include "import/AtlasSlice.h"
#include "import/GltfLoader.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/Resource.h"
#include "resource/ResourceManager.h"
#include "stb/stb_image_write.h"

#include "nlohmann/json.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace ge;

namespace {

struct ProjectRootGuard {
    std::string previous;
    explicit ProjectRootGuard(const std::string& dir) : previous(paths::ProjectRoot()) {
        paths::SetProjectRoot(dir);
    }
    ~ProjectRootGuard() { paths::SetProjectRoot(previous); }
};

std::string MakeTempProject(const std::string& testName, std::string& projDir,
                             std::string& srcDir) {
    const std::string base = fs::JoinPath(paths::BuildTmpDir(), "unit_import_v4_" + testName);
    fs::RemoveDirectoryRecursive(base);
    projDir = fs::JoinPath(base, "proj");
    srcDir = fs::JoinPath(base, "sources");
    fs::CreateDirectories(fs::JoinPath(projDir, "assets"));
    fs::CreateDirectories(srcDir);
    fs::WriteTextFile(fs::JoinPath(projDir, "project.geproj"),
                      "{\n  \"name\": \"ImportV4Test\"\n}\n");
    return base;
}

void WritePng(const std::string& path, int w, int h, int channels, uint8_t fill) {
    fs::CreateParentDirectories(path);
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * channels, fill);
    GE_CHECK(stbi_write_png(path.c_str(), w, h, channels, pixels.data(), w * channels) != 0);
}

void WriteBmp(const std::string& path, int w, int h) {
    fs::CreateParentDirectories(path);
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4, 123);
    GE_CHECK(stbi_write_bmp(path.c_str(), w, h, 4, pixels.data()) != 0);
}

void WriteTga(const std::string& path, int w, int h) {
    fs::CreateParentDirectories(path);
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4, 200);
    GE_CHECK(stbi_write_tga(path.c_str(), w, h, 4, pixels.data()) != 0);
}

void WriteWav(const std::string& path, int sampleRate, int channels, int frames) {
    std::vector<uint8_t> bytes;
    const auto pushStr = [&](const char* s) {
        while (*s != '\0') bytes.push_back(static_cast<uint8_t>(*s++));
    };
    const auto pushU16 = [&](uint16_t v) {
        bytes.push_back(static_cast<uint8_t>(v & 0xFF));
        bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    const auto pushU32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
    };
    const uint32_t dataBytes = static_cast<uint32_t>(frames) * channels * 2;
    pushStr("RIFF");
    pushU32(36 + dataBytes);
    pushStr("WAVE");
    pushStr("fmt ");
    pushU32(16);
    pushU16(1);
    pushU16(static_cast<uint16_t>(channels));
    pushU32(static_cast<uint32_t>(sampleRate));
    pushU32(static_cast<uint32_t>(sampleRate * channels * 2));
    pushU16(static_cast<uint16_t>(channels * 2));
    pushU16(16);
    pushStr("data");
    pushU32(dataBytes);
    for (int i = 0; i < frames * channels; ++i) {
        const int16_t sample = static_cast<int16_t>(1000 + (i % 17));
        bytes.push_back(static_cast<uint8_t>(sample & 0xFF));
        bytes.push_back(static_cast<uint8_t>((sample >> 8) & 0xFF));
    }
    fs::CreateParentDirectories(path);
    GE_CHECK(fs::WriteBinaryFile(path, bytes));
}

std::string Base64Encode(const std::vector<uint8_t>& data) {
    static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (uint8_t c : data) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kAlphabet[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kAlphabet[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

// 3 float positions (triangle) + 3 uint16 indices = 42 bytes.
std::vector<uint8_t> MakeGltfBin() {
    std::vector<uint8_t> bin;
    const auto pushF = [&](float f) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        for (int i = 0; i < 4; ++i) bin.push_back(static_cast<uint8_t>((u >> (8 * i)) & 0xFF));
    };
    const auto pushU16 = [&](uint16_t v) {
        bin.push_back(static_cast<uint8_t>(v & 0xFF));
        bin.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    pushF(0.0f); pushF(0.0f); pushF(0.0f);
    pushF(1.0f); pushF(0.0f); pushF(0.0f);
    pushF(0.0f); pushF(1.0f); pushF(0.0f);
    pushU16(0); pushU16(1); pushU16(2);
    return bin;
}

std::string MakeGltfDataUriJson(const std::vector<uint8_t>& bin) {
    nlohmann::json j;
    j["asset"] = {{"version", "2.0"}, {"generator", "import4-test"}};
    j["buffers"] = nlohmann::json::array();
    j["buffers"][0] = {{"byteLength", static_cast<int>(bin.size())},
                       {"uri", "data:application/octet-stream;base64," + Base64Encode(bin)}};
    j["bufferViews"] = nlohmann::json::array({
        {{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 36}, {"target", 34962}},
        {{"buffer", 0}, {"byteOffset", 36}, {"byteLength", 6}, {"target", 34963}}});
    j["accessors"] = nlohmann::json::array({
        {{"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"},
         {"min", nlohmann::json::array({0.0, 0.0, 0.0})},
         {"max", nlohmann::json::array({1.0, 1.0, 0.0})}},
        {{"bufferView", 1}, {"componentType", 5123}, {"count", 3}, {"type", "SCALAR"}}});
    nlohmann::json prim = {{"attributes", {{"POSITION", 0}}}, {"indices", 1}, {"mode", 4}};
    j["meshes"] = nlohmann::json::array({{{"primitives", nlohmann::json::array({prim})}}});
    j["nodes"] = nlohmann::json::array({{{"mesh", 0}}});
    j["scenes"] = nlohmann::json::array({{{"nodes", nlohmann::json::array({0})}}});
    return j.dump();
}

std::vector<uint8_t> BuildGlb(const std::string& jsonText, const std::vector<uint8_t>& bin) {
    auto pad4 = [](size_t n) { return (4 - n % 4) % 4; };
    std::string json = jsonText;
    json.append(pad4(json.size()), ' ');
    std::vector<uint8_t> b = bin;
    b.resize(b.size() + pad4(b.size()), 0);

    std::vector<uint8_t> out;
    const auto pushU32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
    };
    out.insert(out.end(), {'g', 'l', 'T', 'F'});
    pushU32(2);
    pushU32(12 + 8 + json.size() + 8 + b.size());
    pushU32(static_cast<uint32_t>(json.size()));
    pushU32(0x4E4F534Au);
    out.insert(out.end(), json.begin(), json.end());
    pushU32(static_cast<uint32_t>(b.size()));
    pushU32(0x004E4942u);
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

void WriteMinimalObj(const std::string& path) {
    fs::WriteTextFile(path,
                      "o tri\n"
                      "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
                      "vt 0 0\nvt 1 0\nvt 0 1\n"
                      "vn 0 0 1\n"
                      "f 1/1/1 2/2/1 3/3/1\n");
}

void WriteMinimalTtf(const std::string& path) {
    std::vector<uint8_t> bytes(16, 0);
    bytes[0] = 0x00; bytes[1] = 0x01; bytes[2] = 0x00; bytes[3] = 0x00; // TrueType magic
    fs::WriteBinaryFile(path, bytes);
}

void WriteMinimalTmx(const std::string& path) {
    fs::WriteTextFile(path,
                      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<map version=\"1.10\" orientation=\"orthogonal\" width=\"2\" height=\"2\" "
                      "tilewidth=\"16\" tileheight=\"16\">\n"
                      "  <tileset firstgid=\"1\" name=\"t\" tilewidth=\"16\" tileheight=\"16\">\n"
                      "    <image source=\"t.png\" width=\"16\" height=\"16\"/>\n"
                      "  </tileset>\n"
                      "  <layer name=\"Ground\" width=\"2\" height=\"2\">\n"
                      "    <data encoding=\"csv\">1,0,0,1</data>\n"
                      "  </layer>\n"
                      "</map>\n");
}

bool FileExistsRel(const std::string& projDir, const std::string& rel) {
    return fs::IsRegularFile(fs::JoinPath(projDir, rel));
}

} // namespace

// ---------------------------------------------------------------------------
// 1. PNG import: copy into assets/textures, .geimport written, dest override.
// ---------------------------------------------------------------------------
GE_TEST(import4, texture_png_import_copy_geimport_and_dest) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("png", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string src = fs::JoinPath(srcDir, "ok.png");
    WritePng(src, 64, 64, 3, 128);

    ImportReport report = AssetImport::Import(src, projDir, {});
    GE_CHECK_MSG(report.ok, report.ToJson().dump());
    GE_CHECK_EQ(report.type, std::string("texture"));
    GE_CHECK_EQ(report.importedTo, std::string("assets/textures/ok.png"));
    GE_CHECK(FileExistsRel(projDir, "assets/textures/ok.png"));
    GE_CHECK(fs::IsRegularFile(src + ".geimport"));
    GE_CHECK_EQ(report.stats["width"].get<int>(), 64);
    GE_CHECK_EQ(report.stats["height"].get<int>(), 64);
    GE_CHECK_EQ(report.ToJson()["imported_to"].get<std::string>(),
                std::string("assets/textures/ok.png"));

    // options.dest overrides the default subdirectory.
    ImportReport custom = AssetImport::Import(src, projDir, {{"dest", "textures/ui"}});
    GE_CHECK(custom.ok);
    GE_CHECK_EQ(custom.importedTo, std::string("assets/textures/ui/ok.png"));
    GE_CHECK(FileExistsRel(projDir, "assets/textures/ui/ok.png"));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 2. Overwrite default vs overwrite:false auto-suffix.
// ---------------------------------------------------------------------------
GE_TEST(import4, texture_overwrite_default_and_suffix) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("overwrite", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string src = fs::JoinPath(srcDir, "a.png");
    WritePng(src, 16, 16, 4, 10);

    ImportReport first = AssetImport::Import(src, projDir, {});
    GE_CHECK(first.ok);
    GE_CHECK_EQ(first.importedTo, std::string("assets/textures/a.png"));

    // Default overwrite: same destination.
    ImportReport second = AssetImport::Import(src, projDir, {});
    GE_CHECK(second.ok);
    GE_CHECK_EQ(second.importedTo, std::string("assets/textures/a.png"));

    // overwrite:false -> _1 suffix.
    ImportReport third = AssetImport::Import(src, projDir, {{"overwrite", false}});
    GE_CHECK(third.ok);
    GE_CHECK_EQ(third.importedTo, std::string("assets/textures/a_1.png"));
    GE_CHECK(FileExistsRel(projDir, "assets/textures/a.png"));
    GE_CHECK(FileExistsRel(projDir, "assets/textures/a_1.png"));

    // Repeated non-overwrite keeps incrementing.
    ImportReport fourth = AssetImport::Import(src, projDir, {{"overwrite", false}});
    GE_CHECK(fourth.ok);
    GE_CHECK_EQ(fourth.importedTo, std::string("assets/textures/a_2.png"));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 3. Atlas slicing: ComputeAtlasSlices math + PNG slices + atlas.json.
// ---------------------------------------------------------------------------
GE_TEST(import4, texture_atlas_slice_outputs_and_json) {
    // Pure grid math.
    std::vector<import::AtlasSliceRect> rects =
        import::ComputeAtlasSlices(32, 32, 16, 16, 0, 0);
    GE_CHECK_EQ(rects.size(), static_cast<size_t>(4));
    GE_CHECK_EQ(rects[0].x, 0);
    GE_CHECK_EQ(rects[0].y, 0);
    GE_CHECK_EQ(rects[0].w, 16);
    GE_CHECK_EQ(rects[0].h, 16);
    GE_CHECK_NEAR(rects[0].u1, 0.5f, 1e-6f);
    GE_CHECK_NEAR(rects[0].v1, 0.5f, 1e-6f);
    GE_CHECK_EQ(rects[3].x, 16);
    GE_CHECK_EQ(rects[3].y, 16);

    // 36x36 with margin/spacing 2: starts at 2,20; next 38 is fully outside -> clean 2x2.
    std::vector<import::AtlasSliceRect> marginRects =
        import::ComputeAtlasSlices(36, 36, 16, 16, 2, 2);
    GE_CHECK_EQ(marginRects.size(), static_cast<size_t>(4));
    GE_CHECK_EQ(marginRects[1].x, 20); // 2 + 16 + 2
    GE_CHECK_EQ(marginRects[2].y, 20);

    // Edge tiles are clipped (not dropped) when a positive sliver remains: 40x40 -> 3 cols x 3 rows.
    std::vector<import::AtlasSliceRect> clipped =
        import::ComputeAtlasSlices(40, 40, 16, 16, 2, 2);
    GE_CHECK_EQ(clipped.size(), static_cast<size_t>(9));
    GE_CHECK_EQ(clipped[2].x, 38);
    GE_CHECK_EQ(clipped[2].w, 2); // 40 - 38

    std::string projDir, srcDir;
    const std::string base = MakeTempProject("atlas", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string src = fs::JoinPath(srcDir, "atlas.png");
    WritePng(src, 64, 32, 4, 255);

    ImportReport report = AssetImport::Import(
        src, projDir,
        {{"slice", {{"tileWidth", 16}, {"tileHeight", 16}, {"margin", 0}, {"spacing", 0}}}});
    GE_CHECK_MSG(report.ok, report.ToJson().dump());
    GE_CHECK_EQ(report.stats["slices"].get<int>(), 8);
    for (int i = 0; i < 8; ++i) {
        GE_CHECK(FileExistsRel(projDir, "assets/textures/atlas_" + std::to_string(i) + ".png"));
    }
    GE_CHECK(FileExistsRel(projDir, "assets/textures/atlas.atlas.json"));

    std::string atlasText;
    GE_CHECK(fs::ReadTextFile(fs::JoinPath(projDir, "assets/textures/atlas.atlas.json"), atlasText));
    nlohmann::json atlas = nlohmann::json::parse(atlasText, nullptr, false);
    GE_CHECK(atlas.is_object());
    GE_CHECK_EQ(atlas["slices"].size(), static_cast<size_t>(8));
    GE_CHECK(atlas["slices"][0].contains("name"));
    GE_CHECK(atlas["slices"][0].contains("rect"));
    GE_CHECK(atlas["slices"][0].contains("uv"));
    GE_CHECK_EQ(atlas["slices"][0]["rect"]["x"].get<int>(), 0);

    // Direct SliceAtlasToFiles into a fresh directory.
    const std::string outDir = fs::JoinPath(base, "direct_slices");
    std::string atlasJsonPath;
    std::vector<import::AtlasSliceRect> outSlices;
    const int count = import::SliceAtlasToFiles(src, outDir, "direct", 16, 16, 0, 0,
                                                &atlasJsonPath, &outSlices);
    GE_CHECK_EQ(count, 8);
    GE_CHECK_EQ(outSlices.size(), static_cast<size_t>(8));
    GE_CHECK(fs::IsRegularFile(atlasJsonPath));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 4. Model import: OBJ + glTF data URI + GLB, then ResourceManager decode.
// ---------------------------------------------------------------------------
GE_TEST(import4, model_obj_gltf_glb_import_and_load) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("model", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    // OBJ.
    const std::string objSrc = fs::JoinPath(srcDir, "tri.obj");
    WriteMinimalObj(objSrc);
    ImportReport objReport = AssetImport::Import(objSrc, projDir, {});
    GE_CHECK_MSG(objReport.ok, objReport.ToJson().dump());
    GE_CHECK_EQ(objReport.importedTo, std::string("assets/models/tri.obj"));
    GE_CHECK_EQ(objReport.stats["vertices"].get<size_t>(), static_cast<size_t>(3));

    // glTF .gltf with data-URI buffer.
    const std::vector<uint8_t> bin = MakeGltfBin();
    const std::string gltfSrc = fs::JoinPath(srcDir, "tri.gltf");
    fs::WriteTextFile(gltfSrc, MakeGltfDataUriJson(bin));
    ImportReport gltfReport = AssetImport::Import(gltfSrc, projDir, {});
    GE_CHECK_MSG(gltfReport.ok, gltfReport.ToJson().dump());
    GE_CHECK_EQ(gltfReport.importedTo, std::string("assets/models/tri.gltf"));
    GE_CHECK_EQ(gltfReport.stats["vertices"].get<int>(), 3);
    GE_CHECK_EQ(gltfReport.stats["triangles"].get<int>(), 1);

    // .glb binary container.
    const std::string glbSrc = fs::JoinPath(srcDir, "tri.glb");
    const std::vector<uint8_t> glb = BuildGlb(MakeGltfDataUriJson(bin), bin);
    GE_CHECK(fs::WriteBinaryFile(glbSrc, glb));
    ImportReport glbReport = AssetImport::Import(glbSrc, projDir, {});
    GE_CHECK_MSG(glbReport.ok, glbReport.ToJson().dump());
    GE_CHECK_EQ(glbReport.importedTo, std::string("assets/models/tri.glb"));
    GE_CHECK_EQ(glbReport.stats["vertices"].get<int>(), 3);

    // ResourceManager decodes all three.
    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(projDir);
    rm.Clear();

    ResourceHandle<MeshData> objMesh = rm.Load<MeshData>("assets/models/tri.obj");
    GE_CHECK(objMesh.IsValid());
    GE_CHECK_FALSE(objMesh.IsPlaceholder());
    GE_CHECK_EQ(objMesh->vertices.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(objMesh->indices.size(), static_cast<size_t>(3));

    ResourceHandle<MeshData> gltfMesh = rm.Load<MeshData>("assets/models/tri.gltf");
    GE_CHECK_MSG(gltfMesh.IsValid(), "gltf load returned null");
    GE_CHECK_FALSE(gltfMesh.IsPlaceholder());
    GE_CHECK_EQ(gltfMesh->vertices.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(gltfMesh->indices.size(), static_cast<size_t>(3));
    GE_CHECK_NEAR(gltfMesh->vertices[0].position.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->vertices[0].position.y, 0.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->vertices[1].position.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->vertices[2].position.y, 1.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->boundsMin.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->boundsMin.y, 0.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->boundsMax.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(gltfMesh->boundsMax.y, 1.0f, 1e-5f);

    ResourceHandle<MeshData> glbMesh = rm.Load<MeshData>("assets/models/tri.glb");
    GE_CHECK_MSG(glbMesh.IsValid(), "glb load returned null");
    GE_CHECK_FALSE(glbMesh.IsPlaceholder());
    GE_CHECK_EQ(glbMesh->vertices.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(glbMesh->indices.size(), static_cast<size_t>(3));
    GE_CHECK_NEAR(glbMesh->vertices[1].position.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(glbMesh->vertices[2].position.y, 1.0f, 1e-5f);
    GE_CHECK_NEAR(glbMesh->boundsMax.x, 1.0f, 1e-5f);

    rm.Shutdown();
    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 5. Audio WAV import + decode; mp3/flac bad files fail without copy.
// ---------------------------------------------------------------------------
GE_TEST(import4, audio_wav_import_and_decode) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("audio", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string wavSrc = fs::JoinPath(srcDir, "tone.wav");
    WriteWav(wavSrc, 22050, 1, 2205);
    ImportReport report = AssetImport::Import(wavSrc, projDir, {});
    GE_CHECK_MSG(report.ok, report.ToJson().dump());
    GE_CHECK_EQ(report.importedTo, std::string("assets/sounds/tone.wav"));
    GE_CHECK_EQ(report.stats["sample_rate"].get<int>(), 22050);
    GE_CHECK_EQ(report.stats["channels"].get<int>(), 1);

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(projDir);
    rm.Clear();
    ResourceHandle<AudioData> audio = rm.Load<AudioData>("assets/sounds/tone.wav");
    GE_CHECK(audio.IsValid());
    GE_CHECK_FALSE(audio.IsPlaceholder());
    GE_CHECK_EQ(audio->sampleRate, 22050);
    GE_CHECK_EQ(audio->channels, 1);
    GE_CHECK_EQ(static_cast<int>(audio->samples.size()), 2205);
    rm.Shutdown();

    // Garbage mp3/flac: validation error, no destination copy.
    for (const char* ext : {".mp3", ".flac"}) {
        const std::string bad = fs::JoinPath(srcDir, std::string("bad") + ext);
        fs::WriteTextFile(bad, "this is not real audio data");
        ImportReport badReport = AssetImport::Import(bad, projDir, {});
        GE_CHECK_FALSE(badReport.ok);
        GE_CHECK(badReport.importedTo.empty());
        GE_CHECK_FALSE(fs::IsRegularFile(fs::JoinPath(projDir, "assets/sounds/bad" + std::string(ext))));
    }

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 6. Font / shader / tilemap import.
// ---------------------------------------------------------------------------
GE_TEST(import4, font_shader_tilemap_import) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("misc", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    // Font.
    const std::string ttfSrc = fs::JoinPath(srcDir, "x.ttf");
    WriteMinimalTtf(ttfSrc);
    ImportReport fontReport = AssetImport::Import(ttfSrc, projDir, {});
    GE_CHECK_MSG(fontReport.ok, fontReport.ToJson().dump());
    GE_CHECK_EQ(fontReport.importedTo, std::string("assets/fonts/x.ttf"));

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(projDir);
    rm.Clear();
    ResourceHandle<FontData> font = rm.Load<FontData>("assets/fonts/x.ttf");
    GE_CHECK(font.IsValid());
    GE_CHECK_FALSE(font.IsPlaceholder());
    GE_CHECK_EQ(font->bytes.size(), static_cast<size_t>(16));
    rm.Shutdown();

    // Shader (text validation + copy).
    const std::string shaderSrc = fs::JoinPath(srcDir, "x.vert");
    fs::WriteTextFile(shaderSrc, "// vertex shader\nvoid main() {}\n");
    ImportReport shaderReport = AssetImport::Import(shaderSrc, projDir, {});
    GE_CHECK_MSG(shaderReport.ok, shaderReport.ToJson().dump());
    GE_CHECK_EQ(shaderReport.importedTo, std::string("assets/shaders/x.vert"));
    GE_CHECK(FileExistsRel(projDir, "assets/shaders/x.vert"));

    // Tilemap: copied to assets/maps; D module converts to .getilemap when available.
    const std::string tmxSrc = fs::JoinPath(srcDir, "map.tmx");
    WriteMinimalTmx(tmxSrc);
    ImportReport tmxReport = AssetImport::Import(tmxSrc, projDir, {});
    GE_CHECK_MSG(tmxReport.ok, tmxReport.ToJson().dump());
    GE_CHECK(FileExistsRel(projDir, "assets/maps/map.tmx"));
    GE_CHECK_FALSE(tmxReport.importedTo.empty());
    GE_CHECK(fs::IsRegularFile(fs::JoinPath(projDir, tmxReport.importedTo)));
    if (tmxReport.stats.contains("converted") && tmxReport.stats["converted"].get<bool>()) {
        GE_CHECK(tmxReport.importedTo.rfind(".getilemap") != std::string::npos);
        GE_CHECK(FileExistsRel(projDir, "assets/maps/map.getilemap"));
    } else {
        GE_CHECK(tmxReport.importedTo.rfind(".tmx") != std::string::npos);
    }

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 7. Error paths: missing / corrupt / unsupported / bad gltf / bad dest -> no residue.
// ---------------------------------------------------------------------------
GE_TEST(import4, error_paths_no_residue) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("errors", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    // Missing source.
    ImportReport missing = AssetImport::Import(fs::JoinPath(srcDir, "nope.png"), projDir, {});
    GE_CHECK_FALSE(missing.ok);
    GE_CHECK(missing.importedTo.empty());

    // Corrupt texture.
    const std::string badPng = fs::JoinPath(srcDir, "broken.png");
    fs::WriteTextFile(badPng, "not a png");
    ImportReport badTex = AssetImport::Import(badPng, projDir, {});
    GE_CHECK_FALSE(badTex.ok);
    GE_CHECK(badTex.importedTo.empty());

    // Unsupported extension.
    const std::string txt = fs::JoinPath(srcDir, "readme.txt");
    fs::WriteTextFile(txt, "hello");
    ImportReport badExt = AssetImport::Import(txt, projDir, {});
    GE_CHECK_FALSE(badExt.ok);
    GE_CHECK(badExt.importedTo.empty());

    // Corrupt glTF.
    const std::string badGltf = fs::JoinPath(srcDir, "bad.gltf");
    fs::WriteTextFile(badGltf, "{ this is not json");
    ImportReport badGltfReport = AssetImport::Import(badGltf, projDir, {});
    GE_CHECK_FALSE(badGltfReport.ok);
    GE_CHECK(badGltfReport.importedTo.empty());

    // Invalid destination (traversal / drive).
    const std::string okPng = fs::JoinPath(srcDir, "ok.png");
    WritePng(okPng, 8, 8, 4, 0);
    ImportReport badDest = AssetImport::Import(okPng, projDir, {{"dest", "../escape"}});
    GE_CHECK_FALSE(badDest.ok);
    GE_CHECK(badDest.importedTo.empty());
    ImportReport badDest2 = AssetImport::Import(okPng, projDir, {{"dest", "C:/evil"}});
    GE_CHECK_FALSE(badDest2.ok);

    // Nothing was copied into the project assets tree.
    const std::vector<std::string> files = fs::ListDirectory(fs::JoinPath(projDir, "assets"), true);
    GE_CHECK_EQ(files.size(), static_cast<size_t>(0));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 8. v2.8.1 compatibility: Inspect + settings roundtrip + ToJson field.
// ---------------------------------------------------------------------------
GE_TEST(import4, old_api_compat_and_report_json) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("compat", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string png = fs::JoinPath(srcDir, "ok.png");
    WritePng(png, 64, 64, 3, 128);

    ImportReport report = AssetImport::Inspect(png, projDir);
    GE_CHECK(report.ok);
    GE_CHECK_EQ(report.type, std::string("texture"));
    GE_CHECK_EQ(report.stats["width"].get<int>(), 64);
    GE_CHECK(report.importedTo.empty()); // Inspect never imports
    GE_CHECK(report.ToJson().contains("imported_to"));
    GE_CHECK_EQ(report.ToJson()["imported_to"].get<std::string>(), std::string(""));

    std::string settingsPath;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(AssetImport::SaveSettings(report, &settingsPath, &err));
    GE_CHECK_EQ(fs::Normalize(settingsPath), fs::Normalize(png + ".geimport"));
    nlohmann::json doc;
    GE_CHECK(AssetImport::LoadSettings(settingsPath, doc, &err));
    GE_CHECK_EQ(doc["format_version"].get<int>(), 1);
    GE_CHECK_EQ(doc["type"].get<std::string>(), std::string("texture"));
    GE_CHECK(doc.contains("imported_to"));

    GE_CHECK_EQ(AssetImport::SettingsPathFor("a/b.png"), std::string("a/b.png.geimport"));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 9. ResourceManager extension dispatch for the new formats.
// ---------------------------------------------------------------------------
GE_TEST(import4, resource_extension_dispatch) {
    using RT = ResourceType;
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".gltf")), static_cast<int>(RT::Mesh));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".glb")), static_cast<int>(RT::Mesh));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".bmp")), static_cast<int>(RT::Texture));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".tga")), static_cast<int>(RT::Texture));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".flac")), static_cast<int>(RT::Audio));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".mp3")), static_cast<int>(RT::Audio));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".ttf")), static_cast<int>(RT::Font));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".otf")), static_cast<int>(RT::Font));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".vert")), static_cast<int>(RT::Shader));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".shader")), static_cast<int>(RT::Shader));
    GE_CHECK_EQ(static_cast<int>(ResourceManager::TypeFromExtension(".tmx")), static_cast<int>(RT::Unknown)); // import-only
}

// ---------------------------------------------------------------------------
// 10. Malformed glTF/GLB decoders return nullptr without crashing.
// ---------------------------------------------------------------------------
GE_TEST(import4, gltf_bad_files_return_null) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("badgltf", projDir, srcDir);
    ProjectRootGuard guard(projDir);

    const std::string garbage = fs::JoinPath(srcDir, "garbage.glb");
    fs::WriteTextFile(garbage, "this is not a glb file at all");
    GE_CHECK_NULL(ge::import::LoadGltfMesh(garbage, "garbage.glb"));

    const std::string truncated = fs::JoinPath(srcDir, "truncated.glb");
    std::vector<uint8_t> header = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 100, 0, 0, 0};
    fs::WriteBinaryFile(truncated, header);
    GE_CHECK_NULL(ge::import::LoadGltfMesh(truncated, "truncated.glb"));

    const std::string badJson = fs::JoinPath(srcDir, "bad.gltf");
    fs::WriteTextFile(badJson, "{not valid json");
    GE_CHECK_NULL(ge::import::LoadGltfMesh(badJson, "bad.gltf"));

    fs::RemoveDirectoryRecursive(base);
}

// ---------------------------------------------------------------------------
// 11. ResourceHandle must stay valid across ResourceManager::Shutdown()/project switch
//     (regression: Shutdown freed cached resources while handles were still alive -> UAF).
// ---------------------------------------------------------------------------
GE_TEST(import4, handle_survives_resource_manager_shutdown) {
    std::string projDir, srcDir;
    const std::string base = MakeTempProject("handle_shutdown", projDir, srcDir);
    ProjectRootGuard guard(projDir);
    WritePng(fs::JoinPath(srcDir, "survive.png"), 8, 8, 4, 77);
    ImportReport report = AssetImport::Import(fs::JoinPath(srcDir, "survive.png"), projDir, {});
    GE_CHECK_MSG(report.ok, report.ToJson().dump());

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(projDir);
    ResourceHandle<TextureData> handle = rm.Load<TextureData>("assets/textures/survive.png");
    GE_CHECK(handle.IsValid());
    GE_CHECK_EQ(handle->width, 8);
    // Shutdown while the caller still owns the handle: the handle and its payload stay intact.
    rm.Shutdown();
    GE_CHECK(handle.IsValid());
    GE_CHECK_EQ(handle->width, 8);
    GE_CHECK_EQ(handle->height, 8);
    handle.Reset();
    GE_CHECK(!handle.IsValid());

    fs::RemoveDirectoryRecursive(base);
}
