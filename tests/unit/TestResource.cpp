#include "GE_Test.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Time.h"
#include "resource/ResourceManager.h"

#include "stb/stb_image_write.h"

#include <cstring>
#include <string>
#include <vector>

using namespace ge;

namespace {

std::string MakeResTempDir() {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_resource");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    return dir;
}

void WritePng(const std::string& path, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
    for (int i = 0; i < w * h; ++i) {
        pixels[i * 4 + 0] = r;
        pixels[i * 4 + 1] = g;
        pixels[i * 4 + 2] = b;
        pixels[i * 4 + 3] = 255;
    }
    const std::string abs = fs::JoinPath(paths::BuildTmpDir(), "unit_resource/" + path);
    GE_CHECK(stbi_write_png(abs.c_str(), w, h, 4, pixels.data(), w * 4) != 0);
}

void WriteWavMono16(const std::string& absPath, int sampleRate, int sampleCount) {
    std::vector<uint8_t> data;
    auto push32 = [&](uint32_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    };
    auto push16 = [&](uint16_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    auto pushStr = [&](const char* s) {
        for (int i = 0; i < 4; ++i) data.push_back(static_cast<uint8_t>(s[i]));
    };
    const uint32_t dataBytes = static_cast<uint32_t>(sampleCount * 2);
    pushStr("RIFF");
    push32(36 + dataBytes);
    pushStr("WAVE");
    pushStr("fmt ");
    push32(16);
    push16(1); // PCM
    push16(1); // mono
    push32(static_cast<uint32_t>(sampleRate));
    push32(static_cast<uint32_t>(sampleRate * 2));
    push16(2);
    push16(16);
    pushStr("data");
    push32(dataBytes);
    for (int i = 0; i < sampleCount; ++i) {
        // Simple sine at 440Hz.
        const double t = static_cast<double>(i) / sampleRate;
        const int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.14159265358979 * 440.0 * t) * 8000.0);
        push16(static_cast<uint16_t>(s));
    }
    GE_CHECK(fs::WriteBinaryFile(absPath, data));
}

} // namespace

GE_TEST(resource, refcount_cache_and_unload) {
    const std::string dir = MakeResTempDir();
    WritePng("tex.png", 4, 4, 255, 0, 0);

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);
    rm.ResetStats();

    ResourceHandle<TextureData> h1 = rm.Load<TextureData>("tex.png");
    GE_CHECK(h1.IsValid());
    GE_CHECK_FALSE(h1.IsPlaceholder());
    GE_CHECK_EQ(h1->width, 4);
    GE_CHECK_EQ(h1->height, 4);
    GE_CHECK_EQ(h1->pixels.size(), static_cast<size_t>(4 * 4 * 4));
    GE_CHECK_EQ(static_cast<int>(h1->pixels[0]), 255);
    GE_CHECK_EQ(h1.RefCount(), 1);
    GE_CHECK_EQ(rm.CacheMisses(), static_cast<uint64_t>(1));
    GE_CHECK_EQ(rm.CacheHits(), static_cast<uint64_t>(0));

    // Second load hits the cache: same object, no re-decode.
    ResourceHandle<TextureData> h2 = rm.Load<TextureData>("tex.png");
    GE_CHECK_EQ(h2.Get(), h1.Get());
    GE_CHECK_EQ(h2.RefCount(), 2);
    GE_CHECK_EQ(rm.CacheHits(), static_cast<uint64_t>(1));
    GE_CHECK_EQ(rm.CacheMisses(), static_cast<uint64_t>(1));
    GE_CHECK_EQ(h2->LoadCount(), static_cast<uint64_t>(1));

    // Copy increments, move transfers.
    ResourceHandle<TextureData> h3 = h2;
    GE_CHECK_EQ(h3.RefCount(), 3);
    ResourceHandle<TextureData> h4 = std::move(h3);
    GE_CHECK_FALSE(h3.IsValid());
    GE_CHECK_EQ(h4.RefCount(), 3);

    h1.Reset();
    h2.Reset();
    GE_CHECK(rm.IsCached("tex.png")); // h4 still holds one reference
    GE_CHECK_EQ(rm.RefCount("tex.png"), 1);
    h4.Reset();
    GE_CHECK_FALSE(rm.IsCached("tex.png")); // refcount hit zero => unloaded
    GE_CHECK_EQ(rm.CachedCount(), static_cast<size_t>(0));
    rm.Shutdown();
    GE_CHECK(fs::RemoveDirectoryRecursive(dir));
}

GE_TEST(resource, missing_uses_placeholder_and_degrades) {
    const std::string dir = MakeResTempDir();
    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(dir);
    rm.Clear();
    rm.SetHotReloadEnabled(false);

    ResourceHandle<TextureData> h1 = rm.Load<TextureData>("missing.png");
    GE_CHECK(h1.IsValid());
    GE_CHECK(h1.IsPlaceholder());
    GE_CHECK_EQ(h1->width, 2);
    GE_CHECK_EQ(h1->height, 2);
    GE_CHECK(h1.RefCount() == 1);

    // Same placeholder instance is reused while pinned.
    ResourceHandle<TextureData> h2 = rm.Load<TextureData>("missing.png");
    GE_CHECK_EQ(h2.Get(), h1.Get());
    h1.Reset();
    h2.Reset();
    GE_CHECK(rm.IsCached("missing.png")); // pinned placeholder stays
    GE_CHECK_FALSE(rm.IsLoaded("missing.png"));

    // LoadOrNull returns an invalid handle and leaves no placeholder behind.
    ResourceHandle<TextureData> h3 = rm.LoadOrNull<TextureData>("nope.png");
    GE_CHECK_FALSE(h3.IsValid());
    GE_CHECK_FALSE(rm.IsCached("nope.png"));

    // Placeholder for corrupt image file as well.
    GE_CHECK(fs::WriteTextFile(fs::JoinPath(dir, "corrupt.png"), "this is not a png"));
    ResourceHandle<TextureData> h4 = rm.Load<TextureData>("corrupt.png");
    GE_CHECK(h4.IsValid());
    GE_CHECK(h4.IsPlaceholder());
    h4.Reset();

    rm.Clear();
    GE_CHECK_EQ(rm.CachedCount(), static_cast<size_t>(0));
}

GE_TEST(resource, mesh_obj_loader) {
    const std::string dir = MakeResTempDir();
    const std::string obj =
        "# simple triangle\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "f 1/1/1 2/2/2 3/3/3\n";
    GE_CHECK(fs::WriteTextFile(fs::JoinPath(dir, "tri.obj"), obj));

    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(dir);
    rm.Clear();
    ResourceHandle<MeshData> mesh = rm.Load<MeshData>("tri.obj");
    GE_CHECK(mesh.IsValid());
    GE_CHECK_FALSE(mesh.IsPlaceholder());
    GE_CHECK_EQ(mesh->vertices.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(mesh->indices.size(), static_cast<size_t>(3));
    GE_CHECK_NEAR(mesh->vertices[1].position.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->vertices[2].position.y, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->vertices[0].normal.z, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->vertices[1].uv.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->boundsMin.x, 0.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->boundsMax.x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(mesh->boundsMax.y, 1.0f, 1e-5f);
    mesh.Reset();

    // Corrupt OBJ degrades to placeholder.
    GE_CHECK(fs::WriteTextFile(fs::JoinPath(dir, "bad.obj"), "this is not a valid obj %%%\n"));
    ResourceHandle<MeshData> bad = rm.Load<MeshData>("bad.obj");
    GE_CHECK(bad.IsValid());
    GE_CHECK(bad.IsPlaceholder());
    bad.Reset();
    rm.Clear();
}

GE_TEST(resource, audio_wav_decoder) {
    const std::string dir = MakeResTempDir();
    WriteWavMono16(fs::JoinPath(dir, "tone.wav"), 22050, 2205); // 0.1s

    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(dir);
    rm.Clear();
    ResourceHandle<AudioData> audio = rm.Load<AudioData>("tone.wav");
    GE_CHECK(audio.IsValid());
    GE_CHECK_FALSE(audio.IsPlaceholder());
    GE_CHECK_EQ(audio->sampleRate, 22050);
    GE_CHECK_EQ(audio->channels, 1);
    GE_CHECK_EQ(static_cast<int>(audio->samples.size()), 2205);
    GE_CHECK_NEAR(audio->Duration(), 0.1, 0.002);
    bool hasNonZero = false;
    for (float s : audio->samples) {
        if (s > 0.05f || s < -0.05f) {
            hasNonZero = true;
            break;
        }
    }
    GE_CHECK(hasNonZero);
    audio.Reset();
    rm.Clear();
}

GE_TEST(resource, async_loading) {
    const std::string dir = MakeResTempDir();
    WritePng("async.png", 8, 6, 0, 255, 0);

    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(dir);
    rm.Clear();
    GE_CHECK_EQ(rm.PendingAsync(), static_cast<size_t>(0));

    const uint64_t id = rm.LoadAsync("async.png", ResourceType::Texture);
    GE_CHECK_GT(id, static_cast<uint64_t>(0));
    rm.WaitAllAsync();
    GE_CHECK(rm.IsAsyncDone(id));
    GE_CHECK_EQ(rm.PendingAsync(), static_cast<size_t>(0));

    ResourceHandle<TextureData> h = rm.TakeAsyncResult<TextureData>(id);
    GE_CHECK(h.IsValid());
    GE_CHECK_FALSE(h.IsPlaceholder());
    GE_CHECK_EQ(h->width, 8);
    GE_CHECK_EQ(h->height, 6);
    GE_CHECK(rm.IsLoaded("async.png"));
    GE_CHECK_EQ(h.RefCount(), 1);
    h.Reset();
    GE_CHECK_FALSE(rm.IsCached("async.png"));

    // Async missing file => placeholder on finalize.
    const uint64_t id2 = rm.LoadAsync("missing_async.png", ResourceType::Texture);
    rm.WaitAllAsync();
    GE_CHECK(rm.IsAsyncDone(id2));
    ResourceHandle<TextureData> h2 = rm.TakeAsyncResult<TextureData>(id2);
    GE_CHECK(h2.IsValid());
    GE_CHECK(h2.IsPlaceholder());
    h2.Reset();
    rm.Clear();

    // Taking an unknown id yields an invalid handle.
    ResourceHandle<TextureData> h3 = rm.TakeAsyncResult<TextureData>(123456);
    GE_CHECK_FALSE(h3.IsValid());
}

GE_TEST(resource, hot_reload_editor_only) {
    const std::string dir = MakeResTempDir();
    WritePng("hot.png", 2, 2, 255, 0, 0);

    ResourceManager& rm = ResourceManager::Get();
    rm.Initialize(dir);
    rm.Clear();
    rm.SetHotReloadEnabled(true);

    ResourceHandle<TextureData> h = rm.Load<TextureData>("hot.png");
    GE_CHECK_EQ(h->width, 2);
    GE_CHECK_EQ(static_cast<int>(h->pixels[0]), 255);
    GE_CHECK_EQ(static_cast<int>(h->pixels[2]), 0);

    int reloadEvents = 0;
    std::string reloadedPath;
    rm.AddReloadListener([&](const std::string& path, Resource*) {
        ++reloadEvents;
        reloadedPath = path;
    });

    Time::SleepMillis(30);
    const int64_t modBefore = fs::ModifiedTimeMs(fs::JoinPath(dir, "hot.png"));
    WritePng("hot.png", 4, 4, 0, 0, 255);
    Time::SleepMillis(30);
    const int64_t modAfter = fs::ModifiedTimeMs(fs::JoinPath(dir, "hot.png"));
    GE_CHECK_MSG(modBefore != modAfter, "file mtime did not change after rewrite");

    const int n = rm.PollHotReload();
    GE_CHECK_EQ(n, 1);
    GE_CHECK_EQ(reloadEvents, 1);
    GE_CHECK_EQ(reloadedPath, std::string("hot.png"));
    // Existing handle stays valid and sees new payload.
    GE_CHECK_EQ(h.Get(), rm.Find("hot.png"));
    GE_CHECK_EQ(h->width, 4);
    GE_CHECK_EQ(h->height, 4);
    GE_CHECK_EQ(static_cast<int>(h->pixels[0]), 0);
    GE_CHECK_EQ(static_cast<int>(h->pixels[2]), 255);
    GE_CHECK_EQ(h->LoadCount(), static_cast<uint64_t>(2));
    GE_CHECK_EQ(rm.PollHotReload(), 0);

    // Hot reload disabled => polling does nothing.
    rm.SetHotReloadEnabled(false);
    Time::SleepMillis(30);
    WritePng("hot.png", 6, 6, 0, 255, 0);
    Time::SleepMillis(30);
    GE_CHECK_EQ(rm.PollHotReload(), 0);
    GE_CHECK_EQ(h->width, 4);

    // Explicit reload still works regardless of the polling flag.
    GE_CHECK(rm.Reload("hot.png"));
    GE_CHECK_EQ(h->width, 6);

    h.Reset();
    rm.Shutdown();
    GE_CHECK(fs::RemoveDirectoryRecursive(dir));
}

GE_TEST(resource, pixel_art_nearest_filter) {
    const std::string dir = MakeResTempDir();
    WritePng("pixel_atlas.png", 8, 8, 255, 0, 255);
    WritePng("smooth_tex.png", 8, 8, 10, 20, 30);

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    // Pixel-art naming convention selects nearest-neighbour sampling so hard pixel edges do not
    // get blurred by bilinear filtering.
    ResourceHandle<TextureData> pixel = rm.Load<TextureData>("pixel_atlas.png");
    ResourceHandle<TextureData> smooth = rm.Load<TextureData>("smooth_tex.png");
    GE_CHECK(pixel.IsValid());
    GE_CHECK(smooth.IsValid());
    GE_CHECK(pixel->nearestFilter);
    GE_CHECK_FALSE(smooth->nearestFilter);

    // Hot-reload / CopyDataFrom must preserve the sampling flag.
    TextureData fresh("pixel_atlas.png");
    fresh.nearestFilter = true;
    fresh.width = 4;
    fresh.height = 4;
    fresh.pixels.assign(4 * 4 * 4, 255);
    GE_CHECK(smooth->CopyDataFrom(fresh));
    GE_CHECK(smooth->nearestFilter);

    pixel.Reset();
    smooth.Reset();
    rm.Shutdown();
    GE_CHECK(fs::RemoveDirectoryRecursive(dir));
}
