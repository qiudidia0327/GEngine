#pragma once

#include "resource/Resource.h"

#include <string>
#include <utility>

namespace ge {

namespace detail {
// Implemented in ResourceManager.cpp: releases one reference and unloads on zero.
void ReleaseResource(Resource* resource);
} // namespace detail

// Reference-counted handle. Keeps the resource alive while any handle exists.
// When the last handle is destroyed, ResourceManager unloads it from the cache
// (unless the resource is pinned, e.g. a placeholder).
template <typename T>
class ResourceHandle {
public:
    ResourceHandle() = default;

    // Adopts a new reference to `resource` (may be null).
    explicit ResourceHandle(T* resource) : m_resource(resource) {
        if (m_resource != nullptr) m_resource->AddRef();
    }

    ResourceHandle(const ResourceHandle& other) : m_resource(other.m_resource) {
        if (m_resource != nullptr) m_resource->AddRef();
    }

    ResourceHandle(ResourceHandle&& other) noexcept : m_resource(other.m_resource) {
        other.m_resource = nullptr;
    }

    ~ResourceHandle() { Reset(); }

    ResourceHandle& operator=(const ResourceHandle& other) {
        if (this != &other) {
            Reset();
            m_resource = other.m_resource;
            if (m_resource != nullptr) m_resource->AddRef();
        }
        return *this;
    }

    ResourceHandle& operator=(ResourceHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            m_resource = other.m_resource;
            other.m_resource = nullptr;
        }
        return *this;
    }

    void Reset() {
        if (m_resource != nullptr) {
            T* res = m_resource;
            m_resource = nullptr;
            detail::ReleaseResource(res);
        }
    }

    bool IsValid() const { return m_resource != nullptr; }
    explicit operator bool() const { return m_resource != nullptr; }

    T* Get() const { return m_resource; }
    T* operator->() const { return m_resource; }
    T& operator*() const { return *m_resource; }

    const std::string& Path() const {
        static const std::string kEmpty;
        return m_resource != nullptr ? m_resource->Path() : kEmpty;
    }

    bool IsPlaceholder() const { return m_resource != nullptr && m_resource->IsPlaceholder(); }
    int RefCount() const { return m_resource != nullptr ? m_resource->RefCount() : 0; }

private:
    T* m_resource = nullptr;
};

} // namespace ge
