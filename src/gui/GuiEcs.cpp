#include "gui/GuiEcs.h"

namespace ge::gui {

Entity World::Create() {
    Entity entity;
    if (!m_freeList.empty()) {
        const uint32_t index = m_freeList.back();
        m_freeList.pop_back();
        Record& rec = m_records[index];
        rec.alive = true;
        entity.index = index;
        entity.generation = rec.generation;
    } else {
        Record rec;
        rec.generation = 1;
        rec.alive = true;
        entity.index = static_cast<uint32_t>(m_records.size());
        entity.generation = rec.generation;
        m_records.push_back(rec);
    }
    ++m_version;
    return entity;
}

bool World::Destroy(Entity entity) {
    if (!IsAlive(entity)) return false;
    for (auto& entry : m_storages) entry.second->Remove(entity);
    Record& rec = m_records[entity.index];
    rec.alive = false;
    ++rec.generation;
    if (rec.generation == 0) rec.generation = 1; // keep 0 reserved for Entity::Null()
    m_freeList.push_back(entity.index);
    ++m_version;
    return true;
}

bool World::IsAlive(Entity entity) const {
    if (entity.index == kInvalidEntityIndex || entity.index >= m_records.size()) return false;
    const Record& rec = m_records[entity.index];
    return rec.alive && rec.generation == entity.generation;
}

void World::Clear() {
    for (auto& entry : m_storages) entry.second->Clear();
    m_storages.clear();
    m_records.clear();
    m_freeList.clear();
    ++m_version;
}

size_t World::AliveCount() const {
    size_t count = 0;
    for (const Record& rec : m_records) {
        if (rec.alive) ++count;
    }
    return count;
}

void World::AddSystem(SystemStage stage, std::string name, std::function<void(float)> fn) {
    if (!fn) return;
    for (System& s : m_systems) {
        if (s.name == name) {
            s.stage = stage;
            s.fn = std::move(fn);
            return;
        }
    }
    m_systems.push_back(System{stage, std::move(name), std::move(fn)});
}

bool World::RemoveSystem(const std::string& name) {
    for (auto it = m_systems.begin(); it != m_systems.end(); ++it) {
        if (it->name == name) {
            m_systems.erase(it);
            return true;
        }
    }
    return false;
}

bool World::HasSystem(const std::string& name) const {
    for (const System& s : m_systems) {
        if (s.name == name) return true;
    }
    return false;
}

void World::RunStage(SystemStage stage, float dt) {
    // Snapshot the systems for this stage: a system is allowed to add/remove systems.
    std::vector<std::function<void(float)>> queue;
    for (const System& s : m_systems) {
        if (s.stage == stage && s.fn) queue.push_back(s.fn);
    }
    for (auto& fn : queue) fn(dt);
}

} // namespace ge::gui