#pragma once

// GUI — GEngine's custom ECS-driven retained UI framework.
// Minimal sparse-set Entity Component System used by the GUI runtime.
// Components are stored densely per type with an entity->dense index map;
// systems are scheduled in explicit stages (Input -> Layout -> Update -> Render).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ge::gui {

constexpr uint32_t kInvalidEntityIndex = 0xFFFFFFFFu;

struct Entity {
    uint32_t index = kInvalidEntityIndex;
    uint32_t generation = 0;

    static constexpr Entity Null() { return Entity{}; }
    bool IsNull() const { return index == kInvalidEntityIndex || generation == 0; }
    uint64_t Pack() const {
        return (static_cast<uint64_t>(generation) << 32) | static_cast<uint64_t>(index);
    }
    static Entity Unpack(uint64_t packed) {
        return Entity{static_cast<uint32_t>(packed & 0xFFFFFFFFull),
                      static_cast<uint32_t>(packed >> 32)};
    }
    bool operator==(const Entity& o) const {
        return index == o.index && generation == o.generation;
    }
    bool operator!=(const Entity& o) const { return !(*this == o); }
};

// Stage order used by World::RunStage. Layout runs first so input hit-testing uses fresh screen
// rects; Input then updates hover/selection and may mark entities dirty; Update is the hook for
// user ECS systems; Render runs last and emits an immutable draw list for the current frame.
enum class SystemStage : int {
    Layout = 0,
    Input = 1,
    Update = 2,
    Render = 3,
    Count = 4,
};

class World {
public:
    World() = default;
    ~World() = default;
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // ---- entities ----
    Entity Create();
    bool Destroy(Entity entity);
    bool IsAlive(Entity entity) const;
    void Clear();
    size_t EntityCount() const { return m_records.size(); }
    size_t AliveCount() const;
    uint64_t Version() const { return m_version; }

    // ---- components ----
    template <typename T, typename... Args>
    T* Emplace(Entity entity, Args&&... args) {
        if (!IsAlive(entity)) return nullptr;
        Storage<T>& storage = StorageFor<T>(true);
        auto it = storage.index.find(entity.index);
        if (it != storage.index.end()) {
            T& value = storage.values[it->second];
            value = T(std::forward<Args>(args)...);
            ++m_version;
            return &value;
        }
        storage.index.emplace(entity.index, storage.values.size());
        storage.entities.push_back(entity);
        storage.values.emplace_back(std::forward<Args>(args)...);
        ++m_version;
        return &storage.values.back();
    }

    template <typename T>
    T* Add(Entity entity, T value) {
        return Emplace<T>(entity, std::move(value));
    }

    template <typename T>
    T* Get(Entity entity) {
        if (!IsAlive(entity)) return nullptr;
        Storage<T>* storage = FindStorage<T>();
        if (storage == nullptr) return nullptr;
        auto it = storage->index.find(entity.index);
        if (it == storage->index.end()) return nullptr;
        return &storage->values[it->second];
    }

    template <typename T>
    const T* Get(Entity entity) const {
        return const_cast<World*>(this)->Get<T>(entity);
    }

    template <typename T>
    T* GetOrAdd(Entity entity) {
        if (T* existing = Get<T>(entity)) return existing;
        return Emplace<T>(entity);
    }

    template <typename T>
    bool Has(Entity entity) const {
        if (!IsAlive(entity)) return false;
        const Storage<T>* storage = FindStorage<T>();
        if (storage == nullptr) return false;
        return storage->index.find(entity.index) != storage->index.end();
    }

    template <typename T>
    bool Remove(Entity entity) {
        if (!IsAlive(entity)) return false;
        Storage<T>* storage = FindStorage<T>();
        if (storage == nullptr) return false;
        auto it = storage->index.find(entity.index);
        if (it == storage->index.end()) return false;
        const size_t at = it->second;
        const size_t last = storage->values.size() - 1;
        if (at != last) {
            storage->values[at] = std::move(storage->values[last]);
            storage->entities[at] = storage->entities[last];
            storage->index[storage->entities[at].index] = at;
        }
        storage->values.pop_back();
        storage->entities.pop_back();
        storage->index.erase(it);
        ++m_version;
        return true;
    }

    template <typename T>
    size_t Count() const {
        const Storage<T>* storage = FindStorage<T>();
        return storage != nullptr ? storage->values.size() : 0;
    }

    // Iterates all live entities that own every component in Ts...; the smallest storage drives
    // the loop. The entity set is snapshotted, so callbacks may safely create/destroy entities.
    template <typename... Ts, typename Fn>
    void ForEach(Fn&& fn) {
        if constexpr (sizeof...(Ts) == 0) {
            const uint64_t version = m_version;
            for (uint32_t i = 0; i < m_records.size(); ++i) {
                if (!m_records[i].alive) continue;
                Entity e{i, m_records[i].generation};
                fn(e);
                if (m_version != version) {
                    // Structural changes while iterating: bail out; callers should re-query.
                    return;
                }
            }
        } else {
            std::vector<Entity> entities;
            entities.reserve(MinStorageSize<Ts...>());
            const std::vector<Entity>* source = SmallestEntities<Ts...>();
            if (source != nullptr) entities = *source;
            for (Entity e : entities) {
                if (!IsAlive(e)) continue;
                if (!(Has<Ts>(e) && ...)) continue;
                fn(e, *Get<Ts>(e)...);
            }
        }
    }

    template <typename... Ts>
    std::vector<Entity> EntitiesWith() {
        std::vector<Entity> out;
        out.reserve(MinStorageSize<Ts...>());
        ForEach<Ts...>([&](Entity e, Ts&...) { out.push_back(e); });
        return out;
    }

    // ---- systems ----
    void AddSystem(SystemStage stage, std::string name, std::function<void(float)> fn);
    bool RemoveSystem(const std::string& name);
    bool HasSystem(const std::string& name) const;
    void RunStage(SystemStage stage, float dt);
    size_t SystemCount() const { return m_systems.size(); }

private:
    struct IStorage {
        virtual ~IStorage() = default;
        virtual bool Remove(Entity entity) = 0;
        virtual void RemoveIndexOnly(uint32_t index) = 0;
        virtual void Clear() = 0;
        virtual size_t Size() const = 0;
        virtual const std::vector<Entity>& Entities() const = 0;
    };

    template <typename T>
    struct Storage final : IStorage {
        std::vector<Entity> entities;
        std::vector<T> values;
        std::unordered_map<uint32_t, size_t> index;

        bool Remove(Entity entity) override {
            auto it = index.find(entity.index);
            if (it == index.end()) return false;
            const size_t at = it->second;
            const size_t last = values.size() - 1;
            if (at != last) {
                values[at] = std::move(values[last]);
                entities[at] = entities[last];
                index[entities[at].index] = at;
            }
            values.pop_back();
            entities.pop_back();
            index.erase(it);
            return true;
        }
        void RemoveIndexOnly(uint32_t entityIndex) override {
            auto it = index.find(entityIndex);
            if (it == index.end()) return;
            const size_t at = it->second;
            const size_t last = values.size() - 1;
            if (at != last) {
                values[at] = std::move(values[last]);
                entities[at] = entities[last];
                index[entities[at].index] = at;
            }
            values.pop_back();
            entities.pop_back();
            index.erase(it);
        }
        void Clear() override {
            entities.clear();
            values.clear();
            index.clear();
        }
        size_t Size() const override { return values.size(); }
        const std::vector<Entity>& Entities() const override { return entities; }
    };

    struct System {
        SystemStage stage = SystemStage::Update;
        std::string name;
        std::function<void(float)> fn;
    };

    struct Record {
        uint32_t generation = 1;
        bool alive = false;
    };

    template <typename T>
    Storage<T>& StorageFor(bool create) {
        const std::type_index key(typeid(T));
        auto it = m_storages.find(key);
        if (it == m_storages.end()) {
            if (!create) {
                // Caller must check FindStorage first; never hit this path.
                static Storage<T> empty;
                return empty;
            }
            auto storage = std::make_unique<Storage<T>>();
            Storage<T>* raw = storage.get();
            m_storages.emplace(key, std::move(storage));
            return *raw;
        }
        return *static_cast<Storage<T>*>(it->second.get());
    }

    template <typename T>
    Storage<T>* FindStorage() {
        auto it = m_storages.find(std::type_index(typeid(T)));
        if (it == m_storages.end()) return nullptr;
        return static_cast<Storage<T>*>(it->second.get());
    }

    template <typename T>
    const Storage<T>* FindStorage() const {
        auto it = m_storages.find(std::type_index(typeid(T)));
        if (it == m_storages.end()) return nullptr;
        return static_cast<const Storage<T>*>(it->second.get());
    }

    template <typename... Ts>
    size_t MinStorageSize() const {
        size_t minSize = static_cast<size_t>(-1);
        ((minSize = std::min(minSize, FindStorage<Ts>() != nullptr ? FindStorage<Ts>()->Size() : 0)),
         ...);
        return minSize == static_cast<size_t>(-1) ? 0 : minSize;
    }

    template <typename... Ts>
    const std::vector<Entity>* SmallestEntities() const {
        const std::vector<Entity>* best = nullptr;
        size_t bestSize = static_cast<size_t>(-1);
        auto consider = [&](const std::vector<Entity>* list) {
            if (list != nullptr && list->size() < bestSize) {
                best = list;
                bestSize = list->size();
            }
        };
        (consider(FindStorage<Ts>() != nullptr ? &FindStorage<Ts>()->Entities() : nullptr), ...);
        return best;
    }

    std::vector<Record> m_records;
    std::vector<uint32_t> m_freeList;
    std::unordered_map<std::type_index, std::unique_ptr<IStorage>> m_storages;
    std::vector<System> m_systems;
    uint64_t m_version = 1;
};

} // namespace ge::gui