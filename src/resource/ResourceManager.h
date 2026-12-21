#pragma once

#include "resource/Resource.h"
#include "resource/ResourceHandle.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace ge {

// Resource cache with reference counting, placeholder degradation, async loading and editor hot reload.
class ResourceManager {
public:
    static ResourceManager& Get();

    void Initialize(const std::string& baseDir = "");
    void Shutdown();

    void SetBaseDir(const std::string& dir);
    const std::string& BaseDir() const { return m_baseDir; }
    std::string ResolvePath(const std::string& path) const;

    // Hot reload is editor-only; disabled by default (and always off in packaged runtime).
    void SetHotReloadEnabled(bool enabled);
    bool HotReloadEnabled() const { return m_hotReload; }

    // ---- synchronous typed load ----
    template <typename T>
    ResourceHandle<T> Load(const std::string& path) {
        Resource* r = LoadResource(path, TypeOf<T>(), true); // returns +1 reference
        ResourceHandle<T> h(static_cast<T*>(r));            // handle takes its own reference
        if (r != nullptr) detail::ReleaseResource(r);       // drop the temporary reference
        return h;
    }

    // Returns an invalid handle instead of a placeholder when the resource is missing/broken.
    template <typename T>
    ResourceHandle<T> LoadOrNull(const std::string& path) {
        Resource* r = LoadResource(path, TypeOf<T>(), false);
        ResourceHandle<T> h(static_cast<T*>(r));
        if (r != nullptr) detail::ReleaseResource(r); // handle holds its own reference
        return h;
    }

    // Generic load. `expectedType == Unknown` infers from extension.
    Resource* LoadResource(const std::string& path, ResourceType expectedType,
                           bool allowPlaceholder = true);

    // Called by ResourceHandle when releasing a reference.
    void Release(Resource* resource);

    // ---- asynchronous loading ----
    // Returns a request id. Worker thread decodes; main thread finalizes in PumpAsync().
    uint64_t LoadAsync(const std::string& path, ResourceType type);
    // Finalizes completed async jobs; returns number of finalized jobs.
    size_t PumpAsync();
    // Pumps until all pending async jobs are done (tests / loading screens).
    void WaitAllAsync();
    bool IsAsyncDone(uint64_t requestId) const;
    size_t PendingAsync() const;
    // Wraps the finished resource in a handle (placeholder if loading failed).
    template <typename T>
    ResourceHandle<T> TakeAsyncResult(uint64_t requestId) {
        Resource* r = TakeAsyncResource(requestId);
        ResourceHandle<T> h(static_cast<T*>(r));
        if (r != nullptr) detail::ReleaseResource(r); // release manager's temporary reference
        return h;
    }
    Resource* TakeAsyncResource(uint64_t requestId);

    // ---- hot reload (editor only) ----
    // Checks cached resources' modification times; reloads changed ones. Returns reloaded count.
    int PollHotReload();
    bool Reload(const std::string& path);
    using ReloadListener = std::function<void(const std::string&, Resource*)>;
    void AddReloadListener(ReloadListener listener);

    // ---- cache / stats ----
    Resource* Find(const std::string& path) const;
    bool IsCached(const std::string& path) const;
    bool IsLoaded(const std::string& path) const;
    int RefCount(const std::string& path) const;
    size_t CachedCount() const;
    size_t LoadedCount() const;
    uint64_t CacheHits() const { return m_hits; }
    uint64_t CacheMisses() const { return m_misses; }
    uint64_t TotalBytesLoaded() const { return m_bytesLoaded; }
    void ResetStats();
    // Drops all resources with refcount 0 (pinned placeholders are kept).
    void CollectGarbage();
    // Unloads everything (listeners are kept).
    void Clear();

    static ResourceType TypeFromExtension(const std::string& ext);
    static ResourceType TypeFromPath(const std::string& path);
    static const char* TypeName(ResourceType type);
    static const char* ExtensionForType(ResourceType type);

    template <typename T>
    static ResourceType TypeOf();

private:
    ResourceManager() = default;
    ~ResourceManager();
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    struct AsyncJob {
        uint64_t id = 0;
        std::string key;
        ResourceType type = ResourceType::Unknown;
    };
    struct AsyncDone {
        uint64_t id = 0;
        std::string key;
        ResourceType type = ResourceType::Unknown;
        Resource* resource = nullptr; // may be null on failure
        bool success = false;
    };
    struct AsyncState {
        std::string key;
        bool ready = false;
        bool success = false;
    };

    void StartWorkerLocked();
    void WorkerMain();

    Resource* DecodeOrPlaceholder(const std::string& key, const std::string& absPath,
                                  ResourceType type, bool allowPlaceholder);

    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::unique_ptr<Resource>> m_cache;
    // Resources detached from the cache while external ResourceHandles still reference them
    // (e.g. a Shutdown/Clear during project switch). Freed when the last handle releases.
    std::unordered_map<Resource*, std::unique_ptr<Resource>> m_orphans;
    std::unordered_map<std::string, int64_t> m_modTimes;
    std::vector<ReloadListener> m_reloadListeners;
    std::string m_baseDir;
    bool m_hotReload = false;
    uint64_t m_hits = 0;
    uint64_t m_misses = 0;
    uint64_t m_bytesLoaded = 0;

    // Async worker state.
    mutable std::mutex m_asyncMutex;
    std::condition_variable m_asyncCv;
    std::deque<AsyncJob> m_jobs;
    std::deque<AsyncDone> m_done;
    std::unordered_map<uint64_t, AsyncState> m_asyncStates;
    std::thread m_worker;
    bool m_workerStarted = false;
    bool m_workerStop = false;
    uint64_t m_nextRequestId = 1;
};

template <typename T>
ResourceType ResourceManager::TypeOf() {
    if constexpr (std::is_same_v<T, TextureData>) return ResourceType::Texture;
    else if constexpr (std::is_same_v<T, MeshData>) return ResourceType::Mesh;
    else if constexpr (std::is_same_v<T, AudioData>) return ResourceType::Audio;
    else if constexpr (std::is_same_v<T, FontData>) return ResourceType::Font;
    else return ResourceType::Unknown;
}

} // namespace ge
