#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace ge {

// Simple typed publish/subscribe bus (synchronous, thread-safe).
class EventBus {
public:
    using HandlerId = uint64_t;

    template <typename Event>
    HandlerId Subscribe(std::function<void(const Event&)> handler) {
        const std::type_index type = std::type_index(typeid(Event));
        std::lock_guard<std::mutex> lock(m_mutex);
        const HandlerId id = ++m_nextId;
        auto& list = m_handlers[type];
        list.push_back({id, [h = std::move(handler)](const void* e) {
                            h(*static_cast<const Event*>(e));
                        }});
        return id;
    }

    template <typename Event>
    void Unsubscribe(HandlerId id) {
        const std::type_index type = std::type_index(typeid(Event));
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_handlers.find(type);
        if (it == m_handlers.end()) return;
        auto& list = it->second;
        for (auto i = list.begin(); i != list.end(); ++i) {
            if (i->id == id) {
                list.erase(i);
                return;
            }
        }
    }

    template <typename Event>
    void Publish(const Event& event) {
        const std::type_index type = std::type_index(typeid(Event));
        std::vector<Entry> snapshot;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_handlers.find(type);
            if (it == m_handlers.end()) return;
            snapshot = it->second; // copy so handlers may subscribe/unsubscribe safely
        }
        for (auto& entry : snapshot) {
            entry.fn(&event);
        }
    }

    // Deferred publish: queued and dispatched later by DispatchDeferred() on the main thread.
    template <typename Event>
    void Enqueue(const Event& event) {
        auto shared = std::make_shared<Event>(event);
        std::lock_guard<std::mutex> lock(m_deferredMutex);
        m_deferred.push_back([this, shared]() { Publish(*shared); });
    }

    void DispatchDeferred() {
        std::vector<std::function<void()>> queue;
        {
            std::lock_guard<std::mutex> lock(m_deferredMutex);
            queue.swap(m_deferred);
        }
        for (auto& fn : queue) fn();
    }

    void Clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_handlers.clear();
        std::lock_guard<std::mutex> lock2(m_deferredMutex);
        m_deferred.clear();
    }

    template <typename Event>
    size_t HandlerCount() const {
        const std::type_index type = std::type_index(typeid(Event));
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_handlers.find(type);
        return it == m_handlers.end() ? 0 : it->second.size();
    }

private:
    struct Entry {
        HandlerId id;
        std::function<void(const void*)> fn;
    };
    mutable std::mutex m_mutex;
    std::unordered_map<std::type_index, std::vector<Entry>> m_handlers;
    HandlerId m_nextId = 0;

    std::mutex m_deferredMutex;
    std::vector<std::function<void()>> m_deferred;
};

} // namespace ge
