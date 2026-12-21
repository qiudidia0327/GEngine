#include "resource/ResourceManager.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Time.h"
#include "profiler/Profiler.h"
#include "resource/ResourceLoaders.h"

#include <algorithm>
#include <cctype>

namespace ge {

namespace detail {
void ReleaseResource(Resource* resource) {
    ResourceManager::Get().Release(resource);
}
} // namespace detail

ResourceManager& ResourceManager::Get() {
    static ResourceManager instance;
    return instance;
}

ResourceManager::~ResourceManager() { Shutdown(); }

void ResourceManager::Initialize(const std::string& baseDir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_baseDir = fs::Normalize(baseDir.empty() ? paths::ProjectRoot() : baseDir);
}

void ResourceManager::Shutdown() {
    // Signal the worker and join it WITHOUT holding the async mutex (the worker needs
    // that mutex to wake up inside condition_variable::wait and exit).
    std::thread workerToJoin;
    {
        std::lock_guard<std::mutex> lock(m_asyncMutex);
        if (m_workerStarted) {
            m_workerStop = true;
            m_asyncCv.notify_all();
            workerToJoin = std::move(m_worker);
            m_workerStarted = false;
        }
    }
    if (workerToJoin.joinable()) workerToJoin.join();
    {
        // Drop undelivered async results (raw decoded resources are owned by nobody yet).
        std::lock_guard<std::mutex> asyncLock(m_asyncMutex);
        for (auto& d : m_done) delete d.resource;
        m_done.clear();
        m_jobs.clear();
        m_asyncStates.clear();
    }
    Clear();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_reloadListeners.clear();
}

void ResourceManager::SetBaseDir(const std::string& dir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_baseDir = fs::Normalize(dir);
}

std::string ResourceManager::ResolvePath(const std::string& path) const {
    const std::string norm = fs::Normalize(path);
    if (norm.size() >= 2 && norm[1] == ':') return norm; // absolute windows path
    if (!norm.empty() && norm[0] == '/') return norm;
    const std::string base = m_baseDir.empty() ? paths::ProjectRoot() : m_baseDir;
    return fs::JoinPath(base, norm);
}

void ResourceManager::SetHotReloadEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_hotReload = enabled;
}

ResourceType ResourceManager::TypeFromExtension(const std::string& ext) {
    std::string e = ext;
    std::transform(e.begin(), e.end(), e.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".bmp" || e == ".tga" || e == ".gif") {
        return ResourceType::Texture;
    }
    if (e == ".obj" || e == ".gltf" || e == ".glb") return ResourceType::Mesh;
    if (e == ".ogg" || e == ".wav" || e == ".mp3" || e == ".flac") return ResourceType::Audio;
    if (e == ".geshader" || e == ".glsl" || e == ".vert" || e == ".frag" || e == ".shader")
        return ResourceType::Shader;
    if (e == ".ttf" || e == ".otf") return ResourceType::Font;
    if (e == ".gelua" || e == ".json" || e == ".txt" || e == ".md") return ResourceType::Text;
    if (e == ".geprefab") return ResourceType::Prefab;
    return ResourceType::Unknown;
}

ResourceType ResourceManager::TypeFromPath(const std::string& path) {
    return TypeFromExtension(fs::Extension(path));
}

const char* ResourceManager::TypeName(ResourceType type) {
    switch (type) {
        case ResourceType::Texture: return "texture";
        case ResourceType::Mesh: return "mesh";
        case ResourceType::Audio: return "audio";
        case ResourceType::Shader: return "shader";
        case ResourceType::Text: return "text";
        case ResourceType::Prefab: return "prefab";
        case ResourceType::Font: return "font";
        default: return "unknown";
    }
}

const char* ResourceManager::ExtensionForType(ResourceType type) {
    switch (type) {
        case ResourceType::Texture: return ".png";
        case ResourceType::Mesh: return ".obj";
        case ResourceType::Audio: return ".ogg";
        case ResourceType::Shader: return ".geshader";
        case ResourceType::Text: return ".txt";
        case ResourceType::Prefab: return ".geprefab";
        case ResourceType::Font: return ".ttf";
        default: return "";
    }
}

Resource* ResourceManager::DecodeOrPlaceholder(const std::string& key, const std::string& absPath,
                                                ResourceType type, bool allowPlaceholder) {
    Resource* fresh = nullptr;
    switch (type) {
        case ResourceType::Texture: fresh = res::DecodeTexture(absPath, key); break;
        case ResourceType::Mesh: fresh = res::DecodeMesh(absPath, key); break;
        case ResourceType::Audio: fresh = res::DecodeAudio(absPath, key); break;
        case ResourceType::Font: fresh = res::DecodeFont(absPath, key); break;
        default:
            GE_WARNF("resource", ErrorCode::ResourceFormatUnsupported,
                     "Unsupported resource type '%s' for '%s'", TypeName(type), key.c_str());
            break;
    }
    if (fresh != nullptr) return fresh;
    if (!allowPlaceholder) return nullptr;

    Resource* placeholder = res::CreatePlaceholder(type, key);
    placeholder->SetPinned(true);
    return placeholder;
}

Resource* ResourceManager::LoadResource(const std::string& path, ResourceType expectedType,
                                        bool allowPlaceholder) {
    const std::string key = fs::Normalize(path);
    if (key.empty()) {
        GE_WARN("resource", ErrorCode::InvalidArgument, "LoadResource called with empty path");
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_cache.find(key);
    if (it != m_cache.end()) {
        ++m_hits;
        Resource* r = it->second.get();
        r->AddRef();
        return r;
    }
    ++m_misses;

    ResourceType type = expectedType;
    if (type == ResourceType::Unknown) type = TypeFromPath(key);
    const std::string absPath = ResolvePath(key);

    if (!fs::Exists(absPath)) {
        GE_WARNF("resource", ErrorCode::ResourceNotFound,
                 "Resource not found: '%s' (resolved: '%s'); using placeholder=%d", key.c_str(),
                 absPath.c_str(), allowPlaceholder ? 1 : 0);
    }

    Resource* fresh = DecodeOrPlaceholder(key, absPath, type, allowPlaceholder);
    if (fresh == nullptr) return nullptr;

    if (!fresh->IsPlaceholder()) {
        m_bytesLoaded += fresh->MemoryBytes();
        GE_DEBUGF("resource", ErrorCode::Ok, "Loaded %s '%s' (%llu bytes)", TypeName(type),
                  key.c_str(), static_cast<unsigned long long>(fresh->MemoryBytes()));
    } else {
        GE_WARNF("resource", ErrorCode::ResourceLoadFailed,
                 "Using placeholder for '%s' (%s)", key.c_str(), TypeName(type));
    }
    m_modTimes[key] = fs::ModifiedTimeMs(absPath);
    m_cache.emplace(key, std::unique_ptr<Resource>(fresh));
    fresh->AddRef();
    return fresh;
}

void ResourceManager::Release(Resource* resource) {
    if (resource == nullptr) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    const int count = resource->Release();
    if (count <= 0) {
        auto orphan = m_orphans.find(resource);
        if (orphan != m_orphans.end()) {
            m_orphans.erase(orphan); // orphan pool owns it regardless of pinned state
            return;
        }
        if (!resource->IsPinned()) {
            auto it = m_cache.find(resource->Path());
            if (it != m_cache.end() && it->second.get() == resource) {
                m_modTimes.erase(resource->Path());
                m_cache.erase(it); // unique_ptr deletes the resource
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Async loading
// ---------------------------------------------------------------------------
uint64_t ResourceManager::LoadAsync(const std::string& path, ResourceType type) {
    const std::string key = fs::Normalize(path);
    std::lock_guard<std::mutex> asyncLock(m_asyncMutex);
    const uint64_t id = m_nextRequestId++;
    AsyncJob job;
    job.id = id;
    job.key = key;
    job.type = type == ResourceType::Unknown ? TypeFromPath(key) : type;
    m_asyncStates[id] = AsyncState{key, false, false};
    m_jobs.push_back(std::move(job));
    StartWorkerLocked();
    m_asyncCv.notify_one();
    return id;
}

void ResourceManager::StartWorkerLocked() {
    if (m_workerStarted) return;
    m_workerStop = false;
    m_worker = std::thread(&ResourceManager::WorkerMain, this);
    m_workerStarted = true;
}

void ResourceManager::WorkerMain() {
    // GEngine 4.1 profiler: name the background loader lane in Chrome Trace.
    Profiler::Get().RegisterThread("resource-loader");
    for (;;) {
        AsyncJob job;
        {
            std::unique_lock<std::mutex> lock(m_asyncMutex);
            m_asyncCv.wait(lock, [this] { return m_workerStop || !m_jobs.empty(); });
            if (m_workerStop && m_jobs.empty()) return;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        std::string absPath;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            absPath = ResolvePath(job.key);
        }
        Resource* decoded = nullptr;
        switch (job.type) {
            case ResourceType::Texture: decoded = res::DecodeTexture(absPath, job.key); break;
            case ResourceType::Mesh: decoded = res::DecodeMesh(absPath, job.key); break;
            case ResourceType::Audio: decoded = res::DecodeAudio(absPath, job.key); break;
            case ResourceType::Font: decoded = res::DecodeFont(absPath, job.key); break;
            default: break;
        }
        AsyncDone done;
        done.id = job.id;
        done.key = job.key;
        done.type = job.type;
        done.resource = decoded;
        done.success = decoded != nullptr;
        {
            std::lock_guard<std::mutex> lock(m_asyncMutex);
            m_done.push_back(done);
        }
    }
}

size_t ResourceManager::PumpAsync() {
    std::deque<AsyncDone> done;
    {
        std::lock_guard<std::mutex> lock(m_asyncMutex);
        done.swap(m_done);
    }
    if (done.empty()) return 0;

    size_t finalized = 0;
    for (auto& d : done) {
        bool success = d.success;
        std::string absPath;
        uint64_t loadedBytes = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            absPath = ResolvePath(d.key);
            auto it = m_cache.find(d.key);
            if (d.resource != nullptr) loadedBytes = d.resource->MemoryBytes();
            if (it != m_cache.end()) {
                // Already cached (duplicate async request): drop the second decode.
                delete d.resource;
                d.resource = nullptr;
            } else if (d.resource != nullptr) {
                std::unique_ptr<Resource> fresh(d.resource);
                d.resource = nullptr;
                m_bytesLoaded += fresh->MemoryBytes();
                m_modTimes[d.key] = fs::ModifiedTimeMs(absPath);
                m_cache.emplace(d.key, std::move(fresh));
            } else {
                // Fallback to placeholder on failure.
                Resource* ph = DecodeOrPlaceholder(d.key, absPath, d.type, true);
                if (ph != nullptr) {
                    m_modTimes[d.key] = 0;
                    m_cache.emplace(d.key, std::unique_ptr<Resource>(ph));
                }
                success = false;
                GE_WARNF("resource", ErrorCode::ResourceLoadFailed,
                         "Async load failed for '%s'; placeholder installed", d.key.c_str());
            }
        }
        if (success && loadedBytes > 0) {
            GE_DEBUGF("resource", ErrorCode::Ok, "Async loaded '%s' (%llu bytes)", d.key.c_str(),
                      static_cast<unsigned long long>(loadedBytes));
        }
        {
            std::lock_guard<std::mutex> lock(m_asyncMutex);
            auto st = m_asyncStates.find(d.id);
            if (st != m_asyncStates.end()) {
                st->second.ready = true;
                st->second.success = success;
            }
        }
        ++finalized;
    }
    return finalized;
}

void ResourceManager::WaitAllAsync() {
    for (;;) {
        PumpAsync();
        bool pending = false;
        {
            std::lock_guard<std::mutex> lock(m_asyncMutex);
            // A request is pending until its state is marked ready (covers queued, in-flight and
            // completed-but-not-yet-pumped jobs).
            for (const auto& kv : m_asyncStates) {
                if (!kv.second.ready) {
                    pending = true;
                    break;
                }
            }
        }
        if (!pending) break;
        Time::SleepMillis(1);
    }
}

bool ResourceManager::IsAsyncDone(uint64_t requestId) const {
    std::lock_guard<std::mutex> lock(m_asyncMutex);
    auto it = m_asyncStates.find(requestId);
    return it != m_asyncStates.end() && it->second.ready;
}

size_t ResourceManager::PendingAsync() const {
    std::lock_guard<std::mutex> lock(m_asyncMutex);
    size_t n = 0;
    for (const auto& kv : m_asyncStates) {
        if (!kv.second.ready) ++n;
    }
    return n;
}

Resource* ResourceManager::TakeAsyncResource(uint64_t requestId) {
    std::string key;
    {
        std::lock_guard<std::mutex> lock(m_asyncMutex);
        auto it = m_asyncStates.find(requestId);
        if (it == m_asyncStates.end() || !it->second.ready) return nullptr;
        key = it->second.key;
        m_asyncStates.erase(it);
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_cache.find(key);
    if (it == m_cache.end()) return nullptr;
    it->second->AddRef();
    return it->second.get();
}

// ---------------------------------------------------------------------------
// Hot reload
// ---------------------------------------------------------------------------
void ResourceManager::AddReloadListener(ReloadListener listener) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_reloadListeners.push_back(std::move(listener));
}

int ResourceManager::PollHotReload() {
    if (!m_hotReload) return 0;
    int reloaded = 0;
    std::vector<std::pair<std::string, Resource*>> events;
    std::vector<ReloadListener> listeners;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& kv : m_cache) {
            Resource* cached = kv.second.get();
            if (cached->IsPlaceholder()) continue;
            const std::string absPath = ResolvePath(kv.first);
            const int64_t mod = fs::ModifiedTimeMs(absPath);
            auto it = m_modTimes.find(kv.first);
            const int64_t oldMod = (it != m_modTimes.end()) ? it->second : 0;
            if (mod == oldMod) continue;

            ResourceType type = cached->Type();
            Resource* fresh = nullptr;
            switch (type) {
                case ResourceType::Texture: fresh = res::DecodeTexture(absPath, kv.first); break;
                case ResourceType::Mesh: fresh = res::DecodeMesh(absPath, kv.first); break;
                case ResourceType::Audio: fresh = res::DecodeAudio(absPath, kv.first); break;
                case ResourceType::Font: fresh = res::DecodeFont(absPath, kv.first); break;
                default: break;
            }
            if (fresh == nullptr) {
                GE_WARNF("resource", ErrorCode::ResourceLoadFailed,
                         "Hot reload failed for '%s'; keeping previous data", kv.first.c_str());
                if (it != m_modTimes.end()) it->second = mod; // avoid spamming every frame
                continue;
            }
            const bool copied = cached->CopyDataFrom(*fresh);
            delete fresh;
            if (copied) {
                if (it != m_modTimes.end()) it->second = mod;
                cached->SetLoadCount(cached->LoadCount() + 1);
                ++reloaded;
                events.emplace_back(kv.first, cached);
                GE_INFOF("resource", ErrorCode::Ok, "Hot reloaded '%s'", kv.first.c_str());
            }
        }
        // Copy listeners so callbacks may subscribe/unsubscribe without racing this loop.
        listeners = m_reloadListeners;
    }
    for (auto& ev : events) {
        for (auto& listener : listeners) {
            if (listener) listener(ev.first, ev.second);
        }
    }
    return reloaded;
}

bool ResourceManager::Reload(const std::string& path) {
    const std::string key = fs::Normalize(path);
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_cache.find(key);
    if (it == m_cache.end()) return false;
    Resource* cached = it->second.get();
    const std::string absPath = ResolvePath(key);
    Resource* fresh = nullptr;
    switch (cached->Type()) {
        case ResourceType::Texture: fresh = res::DecodeTexture(absPath, key); break;
        case ResourceType::Mesh: fresh = res::DecodeMesh(absPath, key); break;
        case ResourceType::Audio: fresh = res::DecodeAudio(absPath, key); break;
        case ResourceType::Font: fresh = res::DecodeFont(absPath, key); break;
        default: break;
    }
    if (fresh == nullptr) return false;
    const bool copied = cached->CopyDataFrom(*fresh);
    delete fresh;
    if (copied) {
        m_modTimes[key] = fs::ModifiedTimeMs(absPath);
        cached->SetLoadCount(cached->LoadCount() + 1);
    }
    return copied;
}

// ---------------------------------------------------------------------------
// Cache / stats
// ---------------------------------------------------------------------------
Resource* ResourceManager::Find(const std::string& path) const {
    const std::string key = fs::Normalize(path);
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_cache.find(key);
    return it == m_cache.end() ? nullptr : it->second.get();
}

bool ResourceManager::IsCached(const std::string& path) const { return Find(path) != nullptr; }

bool ResourceManager::IsLoaded(const std::string& path) const {
    Resource* r = Find(path);
    return r != nullptr && !r->IsPlaceholder();
}

int ResourceManager::RefCount(const std::string& path) const {
    Resource* r = Find(path);
    return r != nullptr ? r->RefCount() : 0;
}

size_t ResourceManager::CachedCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_cache.size();
}

size_t ResourceManager::LoadedCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    size_t n = 0;
    for (const auto& kv : m_cache) {
        if (!kv.second->IsPlaceholder()) ++n;
    }
    return n;
}

void ResourceManager::ResetStats() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_hits = 0;
    m_misses = 0;
    m_bytesLoaded = 0;
}

void ResourceManager::CollectGarbage() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_cache.begin(); it != m_cache.end();) {
        Resource* r = it->second.get();
        if (!r->IsPinned() && r->RefCount() <= 0) {
            m_modTimes.erase(it->first);
            it = m_cache.erase(it);
        } else {
            ++it;
        }
    }
}

void ResourceManager::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& entry : m_cache) {
        // Never free a resource that still has live external handles: hand ownership to the
        // orphan pool and let the last ResourceHandle::Reset() delete it (prevents UAF crashes
        // when callers keep handles across Clear()/Shutdown()/project switches).
        if (entry.second && entry.second->RefCount() > 0) {
            m_orphans[entry.second.get()] = std::move(entry.second);
        }
    }
    m_cache.clear();
    m_modTimes.clear();
}

} // namespace ge
