#pragma once

#include "math/Math.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ge {

enum class ResourceType : int {
    Unknown = 0,
    Texture = 1,
    Mesh = 2,
    Audio = 3,
    Shader = 4,
    Text = 5,
    Prefab = 6,
    Font = 7,
};

class Resource {
public:
    Resource(std::string path, ResourceType type, bool placeholder = false)
        : m_path(std::move(path)), m_type(type), m_placeholder(placeholder),
          m_instanceId(s_nextInstanceId.fetch_add(1, std::memory_order_relaxed)) {}

    virtual ~Resource() = default;

    const std::string& Path() const { return m_path; }
    ResourceType Type() const { return m_type; }
    bool IsPlaceholder() const { return m_placeholder; }

    // Intrusive reference count driven by ResourceHandle via ResourceManager.
    int AddRef() { return ++m_refCount; }
    int Release() { return --m_refCount; }
    int RefCount() const { return m_refCount.load(std::memory_order_relaxed); }

    void SetPinned(bool pinned) { m_pinned = pinned; }
    bool IsPinned() const { return m_pinned; }

    uint64_t LoadCount() const { return m_loadCount; }
    void SetLoadCount(uint64_t n) { m_loadCount = n; }
    // Unique per Resource object instance (never reused) so GPU caches keyed by raw pointer can
    // tell a recycled address apart from the original resource.
    uint64_t InstanceId() const { return m_instanceId; }

    // Approximate memory footprint in bytes (for stats / benchmarks).
    virtual size_t MemoryBytes() const { return 0; }

    // Hot reload: copies decoded payload from a freshly loaded resource of the same type
    // into this instance so existing handles stay valid.
    virtual bool CopyDataFrom(const Resource& fresh) {
        (void)fresh;
        return false;
    }

private:
    std::string m_path;
    ResourceType m_type = ResourceType::Unknown;
    bool m_placeholder = false;
    bool m_pinned = false;
    uint64_t m_loadCount = 1;
    std::atomic<int> m_refCount{0};
    uint64_t m_instanceId = 0;
    static inline std::atomic<uint64_t> s_nextInstanceId{1};
};

// ---- Texture ----
struct TextureData : Resource {
    TextureData(std::string path, bool placeholder = false)
        : Resource(std::move(path), ResourceType::Texture, placeholder) {}

    int width = 0;
    int height = 0;
    int channels = 0;             // source channel count (decoded pixels are always RGBA8)
    std::vector<uint8_t> pixels;  // RGBA8, size = width * height * 4
    // True for pixel-art assets (path contains "pixel_" or ".pixel."): nearest-neighbour
    // sampling keeps hard pixel edges instead of blurring them with bilinear filtering.
    bool nearestFilter = false;

    size_t MemoryBytes() const override { return pixels.size(); }
    bool CopyDataFrom(const Resource& fresh) override {
        if (fresh.Type() != ResourceType::Texture) return false;
        const auto& t = static_cast<const TextureData&>(fresh);
        width = t.width;
        height = t.height;
        channels = t.channels;
        pixels = t.pixels;
        nearestFilter = t.nearestFilter;
        return true;
    }
};

// ---- Mesh ----
struct MeshVertex {
    Vec3 position{};
    Vec3 normal{};
    Vec2 uv{};
};

struct MeshData : Resource {
    MeshData(std::string path, bool placeholder = false)
        : Resource(std::move(path), ResourceType::Mesh, placeholder) {}

    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;
    Vec3 boundsMin{0.0f, 0.0f, 0.0f};
    Vec3 boundsMax{0.0f, 0.0f, 0.0f};

    size_t MemoryBytes() const override {
        return vertices.size() * sizeof(MeshVertex) + indices.size() * sizeof(uint32_t);
    }
    bool CopyDataFrom(const Resource& fresh) override {
        if (fresh.Type() != ResourceType::Mesh) return false;
        const auto& m = static_cast<const MeshData&>(fresh);
        vertices = m.vertices;
        indices = m.indices;
        boundsMin = m.boundsMin;
        boundsMax = m.boundsMax;
        return true;
    }
};

// ---- Audio ----
struct AudioData : Resource {
    AudioData(std::string path, bool placeholder = false)
        : Resource(std::move(path), ResourceType::Audio, placeholder) {}

    std::vector<float> samples; // interleaved float32 [-1, 1]
    int channels = 0;
    int sampleRate = 0;

    double Duration() const {
        if (channels <= 0 || sampleRate <= 0) return 0.0;
        return static_cast<double>(samples.size()) / static_cast<double>(channels * sampleRate);
    }
    size_t MemoryBytes() const override { return samples.size() * sizeof(float); }
    bool CopyDataFrom(const Resource& fresh) override {
        if (fresh.Type() != ResourceType::Audio) return false;
        const auto& a = static_cast<const AudioData&>(fresh);
        samples = a.samples;
        channels = a.channels;
        sampleRate = a.sampleRate;
        return true;
    }
};

// ---- Font (TTF/OTF raw bytes; magic-validated, glyph rasterization stays in the editor) ----
struct FontData : Resource {
    FontData(std::string path, bool placeholder = false)
        : Resource(std::move(path), ResourceType::Font, placeholder) {}

    std::vector<uint8_t> bytes; // raw TTF/OTF file bytes

    size_t MemoryBytes() const override { return bytes.size(); }
    bool CopyDataFrom(const Resource& fresh) override {
        if (fresh.Type() != ResourceType::Font) return false;
        const auto& f = static_cast<const FontData&>(fresh);
        bytes = f.bytes;
        return true;
    }
};

} // namespace ge
