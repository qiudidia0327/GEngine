#pragma once

#include "resource/Resource.h"

#include <string>

namespace ge::res {

// Decoders return a newly allocated resource (refcount 0) or nullptr on failure.
Resource* DecodeTexture(const std::string& absPath, const std::string& keyPath);
Resource* DecodeMesh(const std::string& absPath, const std::string& keyPath);
Resource* DecodeAudio(const std::string& absPath, const std::string& keyPath);
Resource* DecodeFont(const std::string& absPath, const std::string& keyPath);

// Placeholders used when a resource is missing/broken (never null).
Resource* CreatePlaceholder(ResourceType type, const std::string& keyPath);

} // namespace ge::res
