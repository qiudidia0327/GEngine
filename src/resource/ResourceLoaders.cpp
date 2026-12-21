// Resource decoders: texture (stb_image), mesh (tinyobjloader), audio (miniaudio).
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

#define TINYOBJLOADER_IMPLEMENTATION
#include "tinyobjloader/tiny_obj_loader.h"

#include "miniaudio/miniaudio.h"

#include "resource/ResourceLoaders.h"

#include "import/GltfLoader.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <sstream>

namespace ge::res {

namespace {

std::string LowerExt(const std::string& path) {
    std::string ext = fs::Extension(path);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                  [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

} // namespace

Resource* DecodeTexture(const std::string& absPath, const std::string& keyPath) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(absPath, bytes) || bytes.empty()) {
        GE_WARNF("resource", ErrorCode::ResourceNotFound, "Texture file missing or empty: '%s'",
                 keyPath.c_str());
        return nullptr;
    }
    int width = 0, height = 0, channels = 0;
    stbi_uc* data = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width,
                                          &height, &channels, 4);
    if (data == nullptr || width <= 0 || height <= 0) {
        GE_ERRORF("resource", ErrorCode::ResourceDecodeFailed,
                  "Failed to decode texture '%s': %s", keyPath.c_str(),
                  stbi_failure_reason() != nullptr ? stbi_failure_reason() : "unknown");
        if (data != nullptr) stbi_image_free(data);
        return nullptr;
    }
    auto* tex = new TextureData(keyPath);
    tex->width = width;
    tex->height = height;
    tex->channels = channels;
    tex->pixels.assign(data, data + static_cast<size_t>(width) * height * 4);
    tex->nearestFilter = keyPath.find("pixel_") != std::string::npos ||
                         keyPath.find(".pixel.") != std::string::npos;
    stbi_image_free(data);
    return tex;
}

Resource* DecodeMesh(const std::string& absPath, const std::string& keyPath) {
    const std::string ext = LowerExt(keyPath);
    if (ext == ".gltf" || ext == ".glb") {
        return ge::import::LoadGltfMesh(absPath, keyPath);
    }
    std::string content;
    if (!fs::ReadTextFile(absPath, content) || content.empty()) {
        GE_WARNF("resource", ErrorCode::ResourceNotFound, "Mesh file missing or empty: '%s'",
                 keyPath.c_str());
        return nullptr;
    }
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warn;
    std::string err;
    std::istringstream stream(content);
    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &stream, nullptr, true)) {
        GE_ERRORF("resource", ErrorCode::ResourceDecodeFailed, "OBJ parse failed for '%s': %s",
                  keyPath.c_str(), warn.empty() ? "unknown error" : warn.c_str());
        return nullptr;
    }
    auto* mesh = new MeshData(keyPath);
    const bool hasNormals = !attrib.normals.empty();
    const bool hasUvs = !attrib.texcoords.empty();

    Vec3 bmin(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
              std::numeric_limits<float>::max());
    Vec3 bmax(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
              std::numeric_limits<float>::lowest());

    for (const auto& shape : shapes) {
        for (const auto& index : shape.mesh.indices) {
            MeshVertex v;
            const size_t vi = static_cast<size_t>(index.vertex_index) * 3;
            if (vi + 2 < attrib.vertices.size()) {
                v.position = {attrib.vertices[vi + 0], attrib.vertices[vi + 1], attrib.vertices[vi + 2]};
            }
            if (hasNormals && index.normal_index >= 0) {
                const size_t ni = static_cast<size_t>(index.normal_index) * 3;
                if (ni + 2 < attrib.normals.size()) {
                    v.normal = {attrib.normals[ni + 0], attrib.normals[ni + 1], attrib.normals[ni + 2]};
                }
            }
            if (hasUvs && index.texcoord_index >= 0) {
                const size_t ti = static_cast<size_t>(index.texcoord_index) * 2;
                if (ti + 1 < attrib.texcoords.size()) {
                    v.uv = {attrib.texcoords[ti + 0], attrib.texcoords[ti + 1]};
                }
            }
            bmin.x = std::min(bmin.x, v.position.x);
            bmin.y = std::min(bmin.y, v.position.y);
            bmin.z = std::min(bmin.z, v.position.z);
            bmax.x = std::max(bmax.x, v.position.x);
            bmax.y = std::max(bmax.y, v.position.y);
            bmax.z = std::max(bmax.z, v.position.z);
            mesh->indices.push_back(static_cast<uint32_t>(mesh->vertices.size()));
            mesh->vertices.push_back(v);
        }
    }
    if (mesh->vertices.empty()) {
        GE_WARNF("resource", ErrorCode::ResourceDecodeFailed, "OBJ '%s' contains no geometry",
                 keyPath.c_str());
        delete mesh;
        return nullptr;
    }
    mesh->boundsMin = bmin;
    mesh->boundsMax = bmax;
    return mesh;
}

Resource* DecodeAudio(const std::string& absPath, const std::string& keyPath) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(absPath, bytes) || bytes.empty()) {
        GE_WARNF("resource", ErrorCode::ResourceNotFound, "Audio file missing or empty: '%s'",
                 keyPath.c_str());
        return nullptr;
    }
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder decoder;
    if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS) {
        GE_ERRORF("resource", ErrorCode::ResourceDecodeFailed, "Failed to open audio '%s'",
                  keyPath.c_str());
        return nullptr;
    }
    ma_uint32 channels = decoder.outputChannels;
    ma_uint32 sampleRate = decoder.outputSampleRate;

    auto* audio = new AudioData(keyPath);
    audio->channels = static_cast<int>(channels);
    audio->sampleRate = static_cast<int>(sampleRate);

    constexpr size_t kChunkFrames = 4096;
    std::vector<float> chunk(kChunkFrames * channels);
    for (;;) {
        ma_uint64 framesRead = 0;
        const ma_result res = ma_decoder_read_pcm_frames(&decoder, chunk.data(), kChunkFrames, &framesRead);
        if (res != MA_SUCCESS) break;
        if (framesRead == 0) break;
        audio->samples.insert(audio->samples.end(), chunk.begin(),
                              chunk.begin() + static_cast<std::ptrdiff_t>(framesRead * channels));
    }
    ma_decoder_uninit(&decoder);
    if (audio->samples.empty()) {
        GE_WARNF("resource", ErrorCode::ResourceDecodeFailed, "Audio '%s' decoded to zero samples",
                 keyPath.c_str());
        delete audio;
        return nullptr;
    }
    return audio;
}

Resource* DecodeFont(const std::string& absPath, const std::string& keyPath) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(absPath, bytes) || bytes.size() < 4) {
        GE_WARNF("resource", ErrorCode::ResourceNotFound, "Font file missing or empty: '%s'",
                 keyPath.c_str());
        return nullptr;
    }
    const uint32_t magic = (static_cast<uint32_t>(bytes[0]) << 24) |
                           (static_cast<uint32_t>(bytes[1]) << 16) |
                           (static_cast<uint32_t>(bytes[2]) << 8) |
                           static_cast<uint32_t>(bytes[3]);
    // 0x00010000 = TrueType, 'true' = TrueType (Apple), 'OTTO' = CFF/OpenType, 'typ1' = PostScript.
    const bool valid = magic == 0x00010000u || magic == 0x74727565u || magic == 0x4F54544Fu ||
                       magic == 0x74797031u;
    if (!valid) {
        GE_ERRORF("resource", ErrorCode::ResourceDecodeFailed,
                  "Font '%s' has no valid TTF/OTF magic (got 0x%08X)", keyPath.c_str(), magic);
        return nullptr;
    }
    auto* font = new FontData(keyPath);
    font->bytes = std::move(bytes);
    return font;
}

Resource* CreatePlaceholder(ResourceType type, const std::string& keyPath) {
    switch (type) {
        case ResourceType::Texture: {
            auto* tex = new TextureData(keyPath, true);
            tex->width = 2;
            tex->height = 2;
            tex->channels = 4;
            // Magenta / black checker so missing textures are obvious.
            const uint8_t pixel[16] = {
                255, 0, 255, 255, 0, 0, 0, 255,
                0, 0, 0, 255, 255, 0, 255, 255,
            };
            tex->pixels.assign(pixel, pixel + 16);
            return tex;
        }
        case ResourceType::Mesh: {
            return new MeshData(keyPath, true);
        }
        case ResourceType::Audio: {
            auto* audio = new AudioData(keyPath, true);
            audio->channels = 1;
            audio->sampleRate = 44100;
            audio->samples.assign(441, 0.0f); // 10ms silence
            return audio;
        }
        case ResourceType::Font: {
            return new FontData(keyPath, true);
        }
        default: {
            return new Resource(keyPath, type, true);
        }
    }
}

} // namespace ge::res
