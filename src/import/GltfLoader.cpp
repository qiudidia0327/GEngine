// Self-contained glTF 2.0 loader (no new third-party dependency; nlohmann/json + engine Math).
// Scope:
//   - .gltf JSON: buffers (data: URI base64 or external .bin relative to the gltf dir),
//     bufferViews, accessors (SCALAR/VEC2/VEC3, componentType 5120..5126, byteStride, normalized),
//     meshes/primitives (POSITION/NORMAL/TEXCOORD_0, indices, mode 4 TRIANGLES),
//     nodes (TRS or matrix, baked into vertices; multiple primitives merged).
//   - .glb: 12-byte header + JSON (0x4E4F534A) / BIN (0x004E4942) chunks.
//   - Missing NORMAL -> smooth normals generated from triangle faces.
// Limitations: no skins/morphs/animations, no Draco/KTX2, no materials, no non-triangle modes.

#include "import/GltfLoader.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <sstream>
#include <vector>

namespace ge::import {

namespace {

// ---------------------------------------------------------------------------
// Small math helpers (row-major 4x4 / 3x3)
// ---------------------------------------------------------------------------
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    static Mat4 Identity() { return Mat4{}; }

    static Mat4 FromColumnMajor(const float a[16]) {
        Mat4 r;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col) r.m[row * 4 + col] = a[col * 4 + row];
        return r;
    }

    static Mat4 TRS(const float t[3], const float q[4], const float s[3]) {
        const float x = q[0], y = q[1], z = q[2], w = q[3];
        // Rotation matrix (row-major) from quaternion.
        const float r00 = 1.0f - 2.0f * (y * y + z * z);
        const float r01 = 2.0f * (x * y - w * z);
        const float r02 = 2.0f * (x * z + w * y);
        const float r10 = 2.0f * (x * y + w * z);
        const float r11 = 1.0f - 2.0f * (x * x + z * z);
        const float r12 = 2.0f * (y * z - w * x);
        const float r20 = 2.0f * (x * z - w * y);
        const float r21 = 2.0f * (y * z + w * x);
        const float r22 = 1.0f - 2.0f * (x * x + y * y);

        Mat4 r;
        // R * S
        r.m[0] = r00 * s[0];
        r.m[1] = r01 * s[1];
        r.m[2] = r02 * s[2];
        r.m[3] = t[0];
        r.m[4] = r10 * s[0];
        r.m[5] = r11 * s[1];
        r.m[6] = r12 * s[2];
        r.m[7] = t[1];
        r.m[8] = r20 * s[0];
        r.m[9] = r21 * s[1];
        r.m[10] = r22 * s[2];
        r.m[11] = t[2];
        r.m[12] = 0.0f;
        r.m[13] = 0.0f;
        r.m[14] = 0.0f;
        r.m[15] = 1.0f;
        return r;
    }

    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += m[row * 4 + k] * o.m[k * 4 + col];
                r.m[row * 4 + col] = sum;
            }
        }
        return r;
    }

    void TransformPoint(const float p[3], float out[3]) const {
        out[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
        out[1] = m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7];
        out[2] = m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11];
    }

    // Normal matrix = inverse transpose of the upper-left 3x3.
    void TransformNormal(const float n[3], float out[3]) const {
        const float a[3][3] = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}};
        const float det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                         a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                         a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
        if (std::fabs(det) < 1e-12f) {
            out[0] = n[0];
            out[1] = n[1];
            out[2] = n[2];
            return;
        }
        const float inv[3][3] = {
            {(a[1][1] * a[2][2] - a[1][2] * a[2][1]) / det,
             (a[0][2] * a[2][1] - a[0][1] * a[2][2]) / det,
             (a[0][1] * a[1][2] - a[0][2] * a[1][1]) / det},
            {(a[1][2] * a[2][0] - a[1][0] * a[2][2]) / det,
             (a[0][0] * a[2][2] - a[0][2] * a[2][0]) / det,
             (a[0][2] * a[1][0] - a[0][0] * a[1][2]) / det},
            {(a[1][0] * a[2][1] - a[1][1] * a[2][0]) / det,
             (a[0][1] * a[2][0] - a[0][0] * a[2][1]) / det,
             (a[0][0] * a[1][1] - a[0][1] * a[1][0]) / det}};
        // inverse transpose
        out[0] = inv[0][0] * n[0] + inv[1][0] * n[1] + inv[2][0] * n[2];
        out[1] = inv[0][1] * n[0] + inv[1][1] * n[1] + inv[2][1] * n[2];
        out[2] = inv[0][2] * n[0] + inv[1][2] * n[1] + inv[2][2] * n[2];
        const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
        if (len > 1e-12f) {
            out[0] /= len;
            out[1] /= len;
            out[2] /= len;
        }
    }
};

// ---------------------------------------------------------------------------
// glTF data model (only the fields we consume)
// ---------------------------------------------------------------------------
struct GltfBuffer {
    std::vector<uint8_t> data;
};
struct GltfBufferView {
    int buffer = 0;
    int byteOffset = 0;
    int byteLength = 0;
    int byteStride = 0;
};
struct GltfAccessor {
    int bufferView = -1;
    int componentType = 0;
    int type = 0; // SCALAR=1 VEC2=2 VEC3=3 VEC4=4
    int count = 0;
    int byteOffset = 0;
    bool normalized = false;
};
struct GltfPrimitive {
    int position = -1;
    int normal = -1;
    int uv = -1;
    int indices = -1;
    int mode = 4; // TRIANGLES
};
struct GltfMesh {
    std::vector<GltfPrimitive> primitives;
};
struct GltfNode {
    int mesh = -1;
    std::array<float, 3> translation{0.0f, 0.0f, 0.0f};
    std::array<float, 4> rotation{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    std::array<float, 16> matrix{};
    bool hasMatrix = false;
    std::vector<int> children;
};
struct GltfDoc {
    nlohmann::json json;
    std::vector<GltfBuffer> buffers;
    std::vector<GltfBufferView> views;
    std::vector<GltfAccessor> accessors;
    std::vector<GltfMesh> meshes;
    std::vector<GltfNode> nodes;
    std::vector<int> sceneNodes;
    bool isGlb = false;
};

uint32_t ReadU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int ComponentSize(int componentType) {
    switch (componentType) {
        case 5120: return 1; // BYTE
        case 5121: return 1; // UNSIGNED_BYTE
        case 5122: return 2; // SHORT
        case 5123: return 2; // UNSIGNED_SHORT
        case 5125: return 4; // UNSIGNED_INT
        case 5126: return 4; // FLOAT
        default: return 0;
    }
}

int TypeComponents(int type) {
    switch (type) {
        case 1: return 1; // SCALAR
        case 2: return 2; // VEC2
        case 3: return 3; // VEC3
        case 4: return 4; // VEC4
        default: return 0;
    }
}

float ReadComponentFloat(const uint8_t* p, int componentType, bool normalized) {
    switch (componentType) {
        case 5120: {
            int8_t v;
            std::memcpy(&v, p, 1);
            return normalized ? static_cast<float>(v) / 127.0f : static_cast<float>(v);
        }
        case 5121: {
            uint8_t v;
            std::memcpy(&v, p, 1);
            return normalized ? static_cast<float>(v) / 255.0f : static_cast<float>(v);
        }
        case 5122: {
            int16_t v;
            std::memcpy(&v, p, 2);
            return normalized ? static_cast<float>(v) / 32767.0f : static_cast<float>(v);
        }
        case 5123: {
            uint16_t v;
            std::memcpy(&v, p, 2);
            return normalized ? static_cast<float>(v) / 65535.0f : static_cast<float>(v);
        }
        case 5125: {
            uint32_t v;
            std::memcpy(&v, p, 4);
            return normalized ? static_cast<float>(v) / 4294967295.0f : static_cast<float>(v);
        }
        case 5126: {
            float v;
            std::memcpy(&v, p, 4);
            return v;
        }
        default: return 0.0f;
    }
}

uint32_t ReadComponentUint(const uint8_t* p, int componentType) {
    switch (componentType) {
        case 5121: return static_cast<uint32_t>(p[0]);
        case 5123: {
            uint16_t v;
            std::memcpy(&v, p, 2);
            return v;
        }
        case 5125: {
            uint32_t v;
            std::memcpy(&v, p, 4);
            return v;
        }
        default: return 0;
    }
}

// Standard base64 decode (alphabet A-Z a-z 0-9 + /, '=' padding, whitespace ignored).
const std::array<int8_t, 256>& Base64Table() {
    static const std::array<int8_t, 256> kTable = [] {
        std::array<int8_t, 256> t{};
        t.fill(static_cast<int8_t>(-1));
        const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i)
            t[static_cast<unsigned char>(alphabet[i])] = static_cast<int8_t>(i);
        return t;
    }();
    return kTable;
}

std::vector<uint8_t> DecodeBase64(const std::string& s) {
    const std::array<int8_t, 256>& kTable = Base64Table();
    std::vector<uint8_t> out;
    int quartet[4] = {0, 0, 0, 0};
    int q = 0;
    for (char ch : s) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (ch == '=' || ch == '\r' || ch == '\n' || ch == ' ' || ch == '\t') continue;
        const int v = kTable[uc];
        if (v < 0) continue; // skip non-alphabet noise
        quartet[q++] = v;
        if (q == 4) {
            out.push_back(static_cast<uint8_t>((quartet[0] << 2) | (quartet[1] >> 4)));
            out.push_back(static_cast<uint8_t>((quartet[1] << 4) | (quartet[2] >> 2)));
            out.push_back(static_cast<uint8_t>((quartet[2] << 6) | quartet[3]));
            q = 0;
        }
    }
    if (q == 2) {
        out.push_back(static_cast<uint8_t>((quartet[0] << 2) | (quartet[1] >> 4)));
    } else if (q == 3) {
        out.push_back(static_cast<uint8_t>((quartet[0] << 2) | (quartet[1] >> 4)));
        out.push_back(static_cast<uint8_t>((quartet[1] << 4) | (quartet[2] >> 2)));
    }
    return out;
}

bool ReadExternalBuffer(const std::string& gltfAbsPath, const std::string& uri,
                        std::vector<uint8_t>& out, std::string& err) {
    const std::string dir = fs::ParentPath(gltfAbsPath);
    const std::string full = fs::JoinPath(dir, uri);
    if (!fs::ReadBinaryFile(full, out) || out.empty()) {
        err = "external buffer not readable: " + uri;
        return false;
    }
    return true;
}

bool ParseGltfJson(const nlohmann::json& j, const std::string& gltfAbsPath, GltfDoc& doc,
                   std::string& err) {
    if (!j.is_object()) {
        err = "glTF root is not a JSON object";
        return false;
    }
    if (!j.contains("asset") || !j["asset"].is_object() || !j["asset"].contains("version") ||
        !j["asset"]["version"].is_string()) {
        err = "missing asset.version";
        return false;
    }
    const std::string version = j["asset"]["version"].get<std::string>();
    if (version.rfind("2.", 0) != 0) {
        err = "unsupported glTF version: " + version + " (only 2.x)";
        return false;
    }

    // buffers
    if (j.contains("buffers") && j["buffers"].is_array()) {
        for (const auto& b : j["buffers"]) {
            GltfBuffer buf;
            if (b.is_object() && b.contains("uri") && b["uri"].is_string()) {
                const std::string uri = b["uri"].get<std::string>();
                if (uri.rfind("data:", 0) == 0) {
                    const size_t comma = uri.find(',');
                    if (comma == std::string::npos) {
                        err = "malformed data URI";
                        return false;
                    }
                    const std::string payload = uri.substr(comma + 1);
                    if (uri.find("base64") != std::string::npos) {
                        buf.data = DecodeBase64(payload);
                    } else {
                        buf.data.assign(payload.begin(), payload.end());
                    }
                } else {
                    if (!ReadExternalBuffer(gltfAbsPath, uri, buf.data, err)) return false;
                }
            }
            doc.buffers.push_back(std::move(buf));
        }
    }

    // bufferViews
    if (j.contains("bufferViews") && j["bufferViews"].is_array()) {
        for (const auto& v : j["bufferViews"]) {
            GltfBufferView bv;
            if (v.is_object()) {
                bv.buffer = v.value("buffer", 0);
                bv.byteOffset = v.value("byteOffset", 0);
                bv.byteLength = v.value("byteLength", 0);
                bv.byteStride = v.value("byteStride", 0);
            }
            doc.views.push_back(bv);
        }
    }

    // accessors
    if (j.contains("accessors") && j["accessors"].is_array()) {
        for (const auto& a : j["accessors"]) {
            GltfAccessor acc;
            if (a.is_object()) {
                acc.bufferView = a.value("bufferView", -1);
                acc.componentType = a.value("componentType", 0);
                // glTF accessor.type is a string ("SCALAR"/"VEC2"/"VEC3"/"VEC4"), not an int.
                if (a.contains("type") && a["type"].is_string()) {
                    const std::string typeName = a["type"].get<std::string>();
                    if (typeName == "SCALAR") acc.type = 1;
                    else if (typeName == "VEC2") acc.type = 2;
                    else if (typeName == "VEC3") acc.type = 3;
                    else if (typeName == "VEC4") acc.type = 4;
                }
                acc.count = a.value("count", 0);
                acc.byteOffset = a.value("byteOffset", 0);
                acc.normalized = a.value("normalized", false);
            }
            doc.accessors.push_back(acc);
        }
    }

    // meshes
    if (j.contains("meshes") && j["meshes"].is_array()) {
        for (const auto& m : j["meshes"]) {
            GltfMesh mesh;
            if (m.is_object() && m.contains("primitives") && m["primitives"].is_array()) {
                for (const auto& p : m["primitives"]) {
                    GltfPrimitive prim;
                    if (p.is_object()) {
                        prim.mode = p.value("mode", 4);
                        if (p.contains("attributes") && p["attributes"].is_object()) {
                            const auto& attrs = p["attributes"];
                            prim.position = attrs.value("POSITION", -1);
                            prim.normal = attrs.value("NORMAL", -1);
                            prim.uv = attrs.value("TEXCOORD_0", -1);
                        }
                        prim.indices = p.value("indices", -1);
                    }
                    mesh.primitives.push_back(prim);
                }
            }
            doc.meshes.push_back(std::move(mesh));
        }
    }

    // nodes
    if (j.contains("nodes") && j["nodes"].is_array()) {
        for (const auto& n : j["nodes"]) {
            GltfNode node;
            if (n.is_object()) {
                node.mesh = n.value("mesh", -1);
                if (n.contains("translation") && n["translation"].is_array() &&
                    n["translation"].size() == 3) {
                    for (int i = 0; i < 3; ++i) node.translation[i] = n["translation"][i].get<float>();
                }
                if (n.contains("rotation") && n["rotation"].is_array() && n["rotation"].size() == 4) {
                    for (int i = 0; i < 4; ++i) node.rotation[i] = n["rotation"][i].get<float>();
                }
                if (n.contains("scale") && n["scale"].is_array() && n["scale"].size() == 3) {
                    for (int i = 0; i < 3; ++i) node.scale[i] = n["scale"][i].get<float>();
                }
                if (n.contains("matrix") && n["matrix"].is_array() && n["matrix"].size() == 16) {
                    for (int i = 0; i < 16; ++i) node.matrix[i] = n["matrix"][i].get<float>();
                    node.hasMatrix = true;
                }
                if (n.contains("children") && n["children"].is_array()) {
                    for (const auto& c : n["children"]) node.children.push_back(c.get<int>());
                }
            }
            doc.nodes.push_back(std::move(node));
        }
    }

    // scenes -> root node list
    if (j.contains("scenes") && j["scenes"].is_array() && !j["scenes"].empty() &&
        j["scenes"][0].is_object() && j["scenes"][0].contains("nodes") &&
        j["scenes"][0]["nodes"].is_array()) {
        for (const auto& n : j["scenes"][0]["nodes"]) doc.sceneNodes.push_back(n.get<int>());
    }
    if (doc.sceneNodes.empty()) {
        for (int i = 0; i < static_cast<int>(doc.nodes.size()); ++i) doc.sceneNodes.push_back(i);
    }
    return true;
}

bool ParseGlb(const std::vector<uint8_t>& bytes, const std::string& gltfAbsPath, GltfDoc& doc,
              std::string& err) {
    if (bytes.size() < 12) {
        err = "GLB too small (missing 12-byte header)";
        return false;
    }
    if (ReadU32LE(bytes.data()) != 0x46546C67u) { // "glTF"
        err = "GLB bad magic";
        return false;
    }
    if (ReadU32LE(bytes.data() + 4) != 2u) {
        err = "GLB unsupported version (expected 2)";
        return false;
    }
    const uint32_t totalLength = ReadU32LE(bytes.data() + 8);
    if (totalLength > bytes.size()) {
        // Tolerate a truncated trailing length field but keep parsing available chunks.
    }
    doc.isGlb = true;
    doc.buffers.emplace_back(); // buffer 0 backed by the BIN chunk

    size_t off = 12;
    bool haveJson = false;
    bool haveBin = false;
    while (off + 8 <= bytes.size()) {
        const uint32_t chunkLength = ReadU32LE(bytes.data() + off);
        const uint32_t chunkType = ReadU32LE(bytes.data() + off + 4);
        off += 8;
        if (off + chunkLength > bytes.size()) {
            err = "GLB chunk exceeds file size";
            return false;
        }
        if (chunkType == 0x4E4F534Au) { // "JSON"
            std::string text(reinterpret_cast<const char*>(bytes.data() + off), chunkLength);
            doc.json = nlohmann::json::parse(text, nullptr, false);
            if (doc.json.is_discarded()) {
                err = "GLB JSON chunk parse failed";
                return false;
            }
            haveJson = true;
        } else if (chunkType == 0x004E4942u) { // "BIN\0"
            doc.buffers[0].data.assign(bytes.begin() + off, bytes.begin() + off + chunkLength);
            haveBin = true;
        }
        off += chunkLength;
    }
    if (!haveJson) {
        err = "GLB missing JSON chunk";
        return false;
    }
    if (!haveBin) {
        // A GLB with no BIN chunk is legal only when buffer 0 has a URI; keep empty.
    }
    return ParseGltfJson(doc.json, gltfAbsPath, doc, err);
}

bool ParseGltfFile(const std::string& absPath, GltfDoc& doc, std::string& err) {
    try {
        std::vector<uint8_t> bytes;
        if (!fs::ReadBinaryFile(absPath, bytes) || bytes.empty()) {
            err = "cannot read glTF file";
            return false;
        }
        if (bytes.size() >= 4 && ReadU32LE(bytes.data()) == 0x46546C67u) {
            return ParseGlb(bytes, absPath, doc, err);
        }
        std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        doc.json = nlohmann::json::parse(text, nullptr, false);
        if (doc.json.is_discarded()) {
            err = "invalid glTF JSON";
            return false;
        }
        return ParseGltfJson(doc.json, absPath, doc, err);
    } catch (const std::exception& e) {
        err = std::string("glTF parse exception: ") + e.what();
        return false;
    }
}

// Accessor element pointer + stride. Returns false on out-of-range.
bool AccessorElement(const GltfDoc& doc, const GltfAccessor& acc, int elementIndex,
                     const uint8_t*& ptr, int& stride) {
    if (acc.bufferView < 0 || acc.bufferView >= static_cast<int>(doc.views.size())) return false;
    const GltfBufferView& bv = doc.views[acc.bufferView];
    if (bv.buffer < 0 || bv.buffer >= static_cast<int>(doc.buffers.size())) return false;
    const GltfBuffer& buf = doc.buffers[bv.buffer];
    const int compSize = ComponentSize(acc.componentType);
    const int numComp = TypeComponents(acc.type);
    if (compSize <= 0 || numComp <= 0) return false;
    stride = bv.byteStride > 0 ? bv.byteStride : compSize * numComp;
    const size_t base = static_cast<size_t>(bv.byteOffset) + acc.byteOffset;
    const size_t offset = base + static_cast<size_t>(elementIndex) * stride;
    const size_t need = static_cast<size_t>(compSize) * numComp;
    if (offset + need > buf.data.size()) return false;
    ptr = buf.data.data() + offset;
    return true;
}

bool ReadAccessorVec3(const GltfDoc& doc, int accessorIndex, std::vector<Vec3>& out) {
    if (accessorIndex < 0 || accessorIndex >= static_cast<int>(doc.accessors.size())) return false;
    const GltfAccessor& acc = doc.accessors[accessorIndex];
    if (acc.type != 3 || acc.count <= 0) return false;
    const int compSize = ComponentSize(acc.componentType);
    if (compSize <= 0) return false;
    out.resize(acc.count);
    for (int i = 0; i < acc.count; ++i) {
        const uint8_t* p = nullptr;
        int stride = 0;
        if (!AccessorElement(doc, acc, i, p, stride)) return false;
        out[i] = {ReadComponentFloat(p + 0 * compSize, acc.componentType, acc.normalized),
                  ReadComponentFloat(p + 1 * compSize, acc.componentType, acc.normalized),
                  ReadComponentFloat(p + 2 * compSize, acc.componentType, acc.normalized)};
    }
    return true;
}

bool ReadAccessorVec2(const GltfDoc& doc, int accessorIndex, std::vector<Vec2>& out) {
    if (accessorIndex < 0 || accessorIndex >= static_cast<int>(doc.accessors.size())) return false;
    const GltfAccessor& acc = doc.accessors[accessorIndex];
    if (acc.type != 2 || acc.count <= 0) return false;
    const int compSize = ComponentSize(acc.componentType);
    if (compSize <= 0) return false;
    out.resize(acc.count);
    for (int i = 0; i < acc.count; ++i) {
        const uint8_t* p = nullptr;
        int stride = 0;
        if (!AccessorElement(doc, acc, i, p, stride)) return false;
        out[i] = {ReadComponentFloat(p + 0 * compSize, acc.componentType, acc.normalized),
                  ReadComponentFloat(p + 1 * compSize, acc.componentType, acc.normalized)};
    }
    return true;
}

bool ReadAccessorIndices(const GltfDoc& doc, int accessorIndex, std::vector<uint32_t>& out) {
    if (accessorIndex < 0 || accessorIndex >= static_cast<int>(doc.accessors.size())) return false;
    const GltfAccessor& acc = doc.accessors[accessorIndex];
    if (acc.count <= 0) return false;
    out.resize(acc.count);
    for (int i = 0; i < acc.count; ++i) {
        const uint8_t* p = nullptr;
        int stride = 0;
        if (!AccessorElement(doc, acc, i, p, stride)) return false;
        out[i] = ReadComponentUint(p, acc.componentType);
    }
    return true;
}

void AppendPrimitive(const GltfDoc& doc, const GltfPrimitive& prim, const Mat4& world,
                     MeshData* mesh, int& triangleCount) {
    if (prim.mode != 4) return; // only TRIANGLES supported
    if (prim.position < 0) return;

    std::vector<Vec3> positions;
    if (!ReadAccessorVec3(doc, prim.position, positions) || positions.empty()) return;

    std::vector<Vec3> normals;
    const bool hasNormals = prim.normal >= 0 && ReadAccessorVec3(doc, prim.normal, normals) &&
                            normals.size() == positions.size();

    std::vector<Vec2> uvs;
    const bool hasUvs = prim.uv >= 0 && ReadAccessorVec2(doc, prim.uv, uvs) &&
                        uvs.size() == positions.size();

    std::vector<uint32_t> indices;
    if (prim.indices >= 0) {
        if (!ReadAccessorIndices(doc, prim.indices, indices)) return;
    } else {
        indices.resize(positions.size());
        for (size_t i = 0; i < indices.size(); ++i) indices[i] = static_cast<uint32_t>(i);
    }

    // Generate smooth normals when the primitive has none.
    std::vector<Vec3> localNormals;
    if (!hasNormals) {
        localNormals.assign(positions.size(), {0.0f, 0.0f, 0.0f});
        for (size_t t = 0; t + 2 < indices.size(); t += 3) {
            const uint32_t i0 = indices[t], i1 = indices[t + 1], i2 = indices[t + 2];
            if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size()) continue;
            const Vec3& p0 = positions[i0];
            const Vec3& p1 = positions[i1];
            const Vec3& p2 = positions[i2];
            const float e1x = p1.x - p0.x, e1y = p1.y - p0.y, e1z = p1.z - p0.z;
            const float e2x = p2.x - p0.x, e2y = p2.y - p0.y, e2z = p2.z - p0.z;
            const float nx = e1y * e2z - e1z * e2y;
            const float ny = e1z * e2x - e1x * e2z;
            const float nz = e1x * e2y - e1y * e2x;
            localNormals[i0].x += nx;
            localNormals[i0].y += ny;
            localNormals[i0].z += nz;
            localNormals[i1].x += nx;
            localNormals[i1].y += ny;
            localNormals[i1].z += nz;
            localNormals[i2].x += nx;
            localNormals[i2].y += ny;
            localNormals[i2].z += nz;
        }
        for (auto& n : localNormals) {
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 1e-12f) {
                n.x /= len;
                n.y /= len;
                n.z /= len;
            } else {
                n = {0.0f, 1.0f, 0.0f};
            }
        }
    }

    const uint32_t vertexOffset = static_cast<uint32_t>(mesh->vertices.size());
    for (size_t i = 0; i < positions.size(); ++i) {
        MeshVertex v;
        float p[3] = {positions[i].x, positions[i].y, positions[i].z};
        float wp[3];
        world.TransformPoint(p, wp);
        v.position = {wp[0], wp[1], wp[2]};

        const Vec3& n = hasNormals ? normals[i] : localNormals[i];
        float nn[3] = {n.x, n.y, n.z};
        float wn[3];
        world.TransformNormal(nn, wn);
        v.normal = {wn[0], wn[1], wn[2]};

        if (hasUvs) v.uv = uvs[i];
        mesh->vertices.push_back(v);
    }
    for (uint32_t idx : indices) {
        mesh->indices.push_back(vertexOffset + idx);
    }
    triangleCount += static_cast<int>(indices.size() / 3);
}

MeshData* BuildMeshData(const GltfDoc& doc, const std::string& keyPath, std::string& err) {
    auto* mesh = new MeshData(keyPath);
    int triangleCount = 0;

    std::function<void(int, const Mat4&)> visitNode = [&](int nodeIndex, const Mat4& parent) {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(doc.nodes.size())) return;
        const GltfNode& node = doc.nodes[nodeIndex];
        Mat4 local = node.hasMatrix
                         ? Mat4::FromColumnMajor(node.matrix.data())
                         : Mat4::TRS(node.translation.data(), node.rotation.data(), node.scale.data());
        const Mat4 world = parent * local;
        if (node.mesh >= 0 && node.mesh < static_cast<int>(doc.meshes.size())) {
            for (const auto& prim : doc.meshes[node.mesh].primitives) {
                AppendPrimitive(doc, prim, world, mesh, triangleCount);
            }
        }
        for (int child : node.children) visitNode(child, world);
    };

    for (int root : doc.sceneNodes) visitNode(root, Mat4::Identity());

    if (mesh->vertices.empty() || mesh->indices.empty()) {
        err = "glTF contains no usable triangle geometry";
        delete mesh;
        return nullptr;
    }

    Vec3 bmin(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
              std::numeric_limits<float>::max());
    Vec3 bmax(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
              std::numeric_limits<float>::lowest());
    for (const auto& v : mesh->vertices) {
        bmin.x = std::min(bmin.x, v.position.x);
        bmin.y = std::min(bmin.y, v.position.y);
        bmin.z = std::min(bmin.z, v.position.z);
        bmax.x = std::max(bmax.x, v.position.x);
        bmax.y = std::max(bmax.y, v.position.y);
        bmax.z = std::max(bmax.z, v.position.z);
    }
    mesh->boundsMin = bmin;
    mesh->boundsMax = bmax;
    return mesh;
}

} // namespace

MeshData* LoadGltfMesh(const std::string& absPath, const std::string& keyPath) {
    GltfDoc doc;
    std::string err;
    if (!ParseGltfFile(absPath, doc, err)) {
        GE_ERRORF("import", ErrorCode::ResourceDecodeFailed, "Failed to parse glTF '%s': %s",
                  keyPath.c_str(), err.c_str());
        return nullptr;
    }
    MeshData* mesh = nullptr;
    try {
        mesh = BuildMeshData(doc, keyPath, err);
    } catch (const std::exception& e) {
        GE_ERRORF("import", ErrorCode::ResourceDecodeFailed, "Failed to build glTF mesh '%s': %s",
                  keyPath.c_str(), e.what());
        return nullptr;
    }
    if (mesh == nullptr) {
        GE_ERRORF("import", ErrorCode::ResourceDecodeFailed, "Failed to build glTF mesh '%s': %s",
                  keyPath.c_str(), err.c_str());
    }
    return mesh;
}

bool ValidateGltfFile(const std::string& absPath, std::string* outError, nlohmann::json* outStats) {
    GltfDoc doc;
    std::string err;
    if (!ParseGltfFile(absPath, doc, err)) {
        if (outError) *outError = err;
        return false;
    }
    int positionAccessors = 0;
    int triangleCount = 0;
    for (const auto& m : doc.meshes) {
        for (const auto& p : m.primitives) {
            if (p.mode != 4 || p.position < 0) continue;
            if (p.position < static_cast<int>(doc.accessors.size())) {
                positionAccessors += doc.accessors[p.position].count;
            }
            if (p.indices >= 0 && p.indices < static_cast<int>(doc.accessors.size())) {
                triangleCount += doc.accessors[p.indices].count / 3;
            } else if (p.position >= 0 && p.position < static_cast<int>(doc.accessors.size())) {
                triangleCount += doc.accessors[p.position].count / 3;
            }
        }
    }
    if (positionAccessors == 0 || triangleCount == 0) {
        if (outError) *outError = "glTF has no triangle primitives with POSITION";
        return false;
    }
    if (outStats) {
        (*outStats) = {{"vertices", positionAccessors},
                       {"triangles", triangleCount},
                       {"nodes", static_cast<int>(doc.nodes.size())},
                       {"meshes", static_cast<int>(doc.meshes.size())},
                       {"glb", doc.isGlb}};
    }
    return true;
}

} // namespace ge::import
