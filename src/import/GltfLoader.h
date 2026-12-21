#pragma once

// GEngine 4.0 resource import enhancement: lightweight self-contained glTF 2.0 loader.
// Supports .gltf (JSON + data URI / external .bin) and .glb (binary container).
// Produces the engine MeshData used by ResourceLoaders::DecodeMesh.

#include "resource/Resource.h"

#include "nlohmann/json.hpp"

#include <string>

namespace ge::import {

// Parse a glTF 2.0 file into an engine MeshData (refcount 0, caller owns it).
// Returns nullptr on any malformed input; errors are logged with GE_ERRORF.
// keyPath is only used for log messages / the resource path stored in MeshData.
MeshData* LoadGltfMesh(const std::string& absPath, const std::string& keyPath);

// Validation-only entry point used by AssetImport::Import. On success returns true and
// optionally fills outStats with {vertices, triangles, nodes, meshes, glb}.
bool ValidateGltfFile(const std::string& absPath, std::string* outError = nullptr,
                      nlohmann::json* outStats = nullptr);

} // namespace ge::import
