#include "render/SceneRenderer.h"

#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/GLHeaders.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

// ---- minimal OpenGL 3.3 declarations (Windows GL/gl.h only declares GL 1.1) -----------------
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_TEXTURE_2D
#define GL_TEXTURE_2D 0x0DE1
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_TEXTURE_MIN_FILTER
#define GL_TEXTURE_MIN_FILTER 0x2801
#endif
#ifndef GL_TEXTURE_MAG_FILTER
#define GL_TEXTURE_MAG_FILTER 0x2800
#endif
#ifndef GL_TEXTURE_WRAP_S
#define GL_TEXTURE_WRAP_S 0x2802
#endif
#ifndef GL_TEXTURE_WRAP_T
#define GL_TEXTURE_WRAP_T 0x2803
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_VIEWPORT
#define GL_VIEWPORT 0x0BA2
#endif
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif
#ifndef GL_RENDERBUFFER_BINDING
#define GL_RENDERBUFFER_BINDING 0x8CA7
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif
#ifndef GL_VERTEX_ARRAY_BINDING
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#endif
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_DEPTH_COMPONENT
#define GL_DEPTH_COMPONENT 0x1902
#endif

namespace ge {

namespace {

using u32 = unsigned int;
using i32 = int;
using f32 = float;
using u8 = unsigned char;
using i64 = long long;

struct GL3 {
    bool loaded = false;
    u32 (*createShader)(u32) = nullptr;
    void (*shaderSource)(u32, i32, const char* const*, const i32*) = nullptr;
    void (*compileShader)(u32) = nullptr;
    void (*getShaderiv)(u32, u32, i32*) = nullptr;
    void (*getShaderInfoLog)(u32, i32, i32*, char*) = nullptr;
    void (*deleteShader)(u32) = nullptr;
    u32 (*createProgram)() = nullptr;
    void (*attachShader)(u32, u32) = nullptr;
    void (*linkProgram)(u32) = nullptr;
    void (*getProgramiv)(u32, u32, i32*) = nullptr;
    void (*getProgramInfoLog)(u32, i32, i32*, char*) = nullptr;
    void (*deleteProgram)(u32) = nullptr;
    void (*useProgram)(u32) = nullptr;
    i32 (*getUniformLocation)(u32, const char*) = nullptr;
    void (*uniform1i)(i32, i32) = nullptr;
    void (*uniform1f)(i32, f32) = nullptr;
    void (*uniform3f)(i32, f32, f32, f32) = nullptr;
    void (*uniform3fv)(i32, i32, const f32*) = nullptr;
    void (*uniform4f)(i32, f32, f32, f32, f32) = nullptr;
    void (*uniform4fv)(i32, i32, const f32*) = nullptr;
    void (*uniformMatrix4fv)(i32, i32, u8, const f32*) = nullptr;

    void (*genVertexArrays)(i32, u32*) = nullptr;
    void (*bindVertexArray)(u32) = nullptr;
    void (*deleteVertexArrays)(i32, const u32*) = nullptr;
    void (*genBuffers)(i32, u32*) = nullptr;
    void (*bindBuffer)(u32, u32) = nullptr;
    void (*bufferData)(u32, ptrdiff_t, const void*, u32) = nullptr;
    void (*deleteBuffers)(i32, const u32*) = nullptr;
    void (*enableVertexAttribArray)(u32) = nullptr;
    void (*vertexAttribPointer)(u32, i32, u32, u8, i32, const void*) = nullptr;

    void (*genFramebuffers)(i32, u32*) = nullptr;
    void (*bindFramebuffer)(u32, u32) = nullptr;
    void (*deleteFramebuffers)(i32, const u32*) = nullptr;
    void (*framebufferTexture2D)(u32, u32, u32, u32, i32) = nullptr;
    void (*framebufferRenderbuffer)(u32, u32, u32, u32) = nullptr;
    u32 (*checkFramebufferStatus)(u32) = nullptr;
    void (*genRenderbuffers)(i32, u32*) = nullptr;
    void (*bindRenderbuffer)(u32, u32) = nullptr;
    void (*renderbufferStorage)(u32, u32, i32, i32) = nullptr;
    void (*deleteRenderbuffers)(i32, const u32*) = nullptr;
    void (*genTextures)(i32, u32*) = nullptr;
    void (*bindTexture)(u32, u32) = nullptr;
    void (*texImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void*) = nullptr;
    void (*texParameteri)(u32, u32, i32) = nullptr;
    void (*deleteTextures)(i32, const u32*) = nullptr;

    template <typename T>
    static T Load(const char* name) {
        return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
    }

    bool LoadAll() {
        if (loaded) return true;
        loaded = true;
#define GE_LOAD_GL(field, name) field = Load<decltype(field)>(name)
        GE_LOAD_GL(createShader, "glCreateShader");
        GE_LOAD_GL(shaderSource, "glShaderSource");
        GE_LOAD_GL(compileShader, "glCompileShader");
        GE_LOAD_GL(getShaderiv, "glGetShaderiv");
        GE_LOAD_GL(getShaderInfoLog, "glGetShaderInfoLog");
        GE_LOAD_GL(deleteShader, "glDeleteShader");
        GE_LOAD_GL(createProgram, "glCreateProgram");
        GE_LOAD_GL(attachShader, "glAttachShader");
        GE_LOAD_GL(linkProgram, "glLinkProgram");
        GE_LOAD_GL(getProgramiv, "glGetProgramiv");
        GE_LOAD_GL(getProgramInfoLog, "glGetProgramInfoLog");
        GE_LOAD_GL(deleteProgram, "glDeleteProgram");
        GE_LOAD_GL(useProgram, "glUseProgram");
        GE_LOAD_GL(getUniformLocation, "glGetUniformLocation");
        GE_LOAD_GL(uniform1i, "glUniform1i");
        GE_LOAD_GL(uniform1f, "glUniform1f");
        GE_LOAD_GL(uniform3f, "glUniform3f");
        GE_LOAD_GL(uniform3fv, "glUniform3fv");
        GE_LOAD_GL(uniform4f, "glUniform4f");
        GE_LOAD_GL(uniform4fv, "glUniform4fv");
        GE_LOAD_GL(uniformMatrix4fv, "glUniformMatrix4fv");
        GE_LOAD_GL(genVertexArrays, "glGenVertexArrays");
        GE_LOAD_GL(bindVertexArray, "glBindVertexArray");
        GE_LOAD_GL(deleteVertexArrays, "glDeleteVertexArrays");
        GE_LOAD_GL(genBuffers, "glGenBuffers");
        GE_LOAD_GL(bindBuffer, "glBindBuffer");
        GE_LOAD_GL(bufferData, "glBufferData");
        GE_LOAD_GL(deleteBuffers, "glDeleteBuffers");
        GE_LOAD_GL(enableVertexAttribArray, "glEnableVertexAttribArray");
        GE_LOAD_GL(vertexAttribPointer, "glVertexAttribPointer");
        GE_LOAD_GL(genFramebuffers, "glGenFramebuffers");
        GE_LOAD_GL(bindFramebuffer, "glBindFramebuffer");
        GE_LOAD_GL(deleteFramebuffers, "glDeleteFramebuffers");
        GE_LOAD_GL(framebufferTexture2D, "glFramebufferTexture2D");
        GE_LOAD_GL(framebufferRenderbuffer, "glFramebufferRenderbuffer");
        GE_LOAD_GL(checkFramebufferStatus, "glCheckFramebufferStatus");
        GE_LOAD_GL(genRenderbuffers, "glGenRenderbuffers");
        GE_LOAD_GL(bindRenderbuffer, "glBindRenderbuffer");
        GE_LOAD_GL(renderbufferStorage, "glRenderbufferStorage");
        GE_LOAD_GL(deleteRenderbuffers, "glDeleteRenderbuffers");
        GE_LOAD_GL(genTextures, "glGenTextures");
        GE_LOAD_GL(bindTexture, "glBindTexture");
        GE_LOAD_GL(texImage2D, "glTexImage2D");
        GE_LOAD_GL(texParameteri, "glTexParameteri");
        GE_LOAD_GL(deleteTextures, "glDeleteTextures");
#undef GE_LOAD_GL
        return createShader != nullptr && createProgram != nullptr && genVertexArrays != nullptr &&
               genBuffers != nullptr && vertexAttribPointer != nullptr &&
               genFramebuffers != nullptr && uniformMatrix4fv != nullptr;
    }

    GL3() = default;
    GL3(const GL3&) = delete;
    GL3& operator=(const GL3&) = delete;
};

GL3& Gl() {
    static GL3 api;
    return api;
}

const char* kLitVertexSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
uniform mat4 uModel;
uniform mat4 uViewProj;
out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUV = aUV;
    gl_Position = uViewProj * wp;
}
)";

const char* kLitFragmentSrc = R"(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
uniform vec4 uColor;
uniform vec3 uCameraPos;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform int uPointCount;
uniform vec3 uPointPos[4];
uniform vec4 uPointColorRadius[4];
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uEmissive;
out vec4 FragColor;
void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 Ldir = normalize(uLightDir);
    vec3 base = uColor.rgb;
    vec3 ambient = vec3(0.17, 0.19, 0.24) + vec3(0.07, 0.08, 0.11) * max(N.y, 0.0);
    vec3 light = ambient + uLightColor * max(dot(N, Ldir), 0.0);
    float spec = pow(max(dot(N, normalize(Ldir + V)), 0.0), 32.0) * 0.22;
    vec3 color = base * light + uLightColor * spec;
    for (int i = 0; i < 4; ++i) {
        if (i >= uPointCount) break;
        vec3 toL = uPointPos[i] - vWorldPos;
        float dist = length(toL);
        float radius = max(uPointColorRadius[i].w, 0.001);
        float att = clamp(1.0 - dist / radius, 0.0, 1.0);
        att *= att;
        float ndl = max(dot(N, normalize(toL)), 0.0);
        color += base * uPointColorRadius[i].rgb * ndl * att;
    }
    color += base * uEmissive;
    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0) * 0.08;
    color += vec3(0.45, 0.6, 0.9) * rim;
    float dist = length(uCameraPos - vWorldPos);
    float fog = clamp(1.0 - exp(-dist * uFogDensity), 0.0, 1.0);
    color = mix(color, uFogColor, fog);
    FragColor = vec4(color, uColor.a);
}
)";

const char* kLineVertexSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
uniform vec3 uOffset;
void main() { gl_Position = uViewProj * vec4(aPos + uOffset, 1.0); }
)";

const char* kLineFragmentSrc = R"(#version 330 core
uniform vec4 uColor;
out vec4 FragColor;
void main() { FragColor = uColor; }
)";

struct GpuMesh {
    u32 vao = 0;
    u32 vbo = 0;
    u32 ebo = 0;
    int indexCount = 0;
    int vertexCount = 0;
    ResourceHandle<MeshData> handle;
    size_t uploadedVerts = 0;
    size_t uploadedIndices = 0;
    bool valid = false;
};

struct LitUniforms {
    i32 model = -1;
    i32 viewProj = -1;
    i32 color = -1;
    i32 cameraPos = -1;
    i32 lightDir = -1;
    i32 lightColor = -1;
    i32 pointCount = -1;
    i32 pointPos = -1;
    i32 pointColorRadius = -1;
    i32 fogColor = -1;
    i32 fogDensity = -1;
    i32 emissive = -1;
};

void TraverseActive(const Node* node, const std::function<void(const Node*)>& fn) {
    if (node == nullptr || !node->IsActiveInHierarchy()) return;
    fn(node);
    for (const auto& child : node->Children()) {
        if (child) TraverseActive(child.get(), fn);
    }
}

} // namespace

// ---- Frustum / camera helpers -----------------------------------------------------------

Frustum Frustum::FromViewProj(const Mat4& viewProj) {
    Frustum f;
    auto row = [&](int r, int c) { return viewProj.At(r, c); };
    auto setPlane = [&](int index, float a, float b, float c, float d) {
        const float len = std::sqrt(a * a + b * b + c * c);
        if (len > 1e-8f) {
            a /= len;
            b /= len;
            c /= len;
            d /= len;
        }
        f.planes[index][0] = a;
        f.planes[index][1] = b;
        f.planes[index][2] = c;
        f.planes[index][3] = d;
    };
    setPlane(0, row(3, 0) + row(0, 0), row(3, 1) + row(0, 1), row(3, 2) + row(0, 2),
             row(3, 3) + row(0, 3)); // left
    setPlane(1, row(3, 0) - row(0, 0), row(3, 1) - row(0, 1), row(3, 2) - row(0, 2),
             row(3, 3) - row(0, 3)); // right
    setPlane(2, row(3, 0) + row(1, 0), row(3, 1) + row(1, 1), row(3, 2) + row(1, 2),
             row(3, 3) + row(1, 3)); // bottom
    setPlane(3, row(3, 0) - row(1, 0), row(3, 1) - row(1, 1), row(3, 2) - row(1, 2),
             row(3, 3) - row(1, 3)); // top
    setPlane(4, row(3, 0) + row(2, 0), row(3, 1) + row(2, 1), row(3, 2) + row(2, 2),
             row(3, 3) + row(2, 3)); // near
    setPlane(5, row(3, 0) - row(2, 0), row(3, 1) - row(2, 1), row(3, 2) - row(2, 2),
             row(3, 3) - row(2, 3)); // far
    return f;
}

bool Frustum::IntersectsAABB(const Vec3& mn, const Vec3& mx) const {
    for (int i = 0; i < 6; ++i) {
        const float a = planes[i][0];
        const float b = planes[i][1];
        const float c = planes[i][2];
        const float d = planes[i][3];
        const Vec3 positive{a > 0.0f ? mx.x : mn.x, b > 0.0f ? mx.y : mn.y,
                            c > 0.0f ? mx.z : mn.z};
        if (a * positive.x + b * positive.y + c * positive.z + d < 0.0f) return false;
    }
    return true;
}

Mat4 SceneRenderer::BuildPerspective(float fovYDeg, float aspect, float nearZ, float farZ) {
    if (aspect <= 0.0001f) aspect = 1.0f;
    return Mat4::Perspective(math::Radians(std::clamp(fovYDeg, 10.0f, 150.0f)), aspect,
                             std::max(0.01f, nearZ), std::max(nearZ + 0.01f, farZ));
}

Mat4 SceneRenderer::BuildOrbitView(const Vec3& target, float yawDeg, float pitchDeg,
                                   float distance) {
    const float yaw = math::Radians(yawDeg);
    const float pitch = math::Radians(std::clamp(pitchDeg, -85.0f, 85.0f));
    const float dist = std::max(0.5f, distance);
    const Vec3 offset{dist * std::cos(pitch) * std::sin(yaw), dist * std::sin(pitch),
                      dist * std::cos(pitch) * std::cos(yaw)};
    const Vec3 eye = target + offset;
    return Mat4::LookAt(eye, target, Vec3{0.0f, 1.0f, 0.0f});
}

bool SceneRenderer::ComputeSceneCamera(Scene& scene, float aspect, Mat4& outView, Mat4& outProj,
                                       Vec4& outClearColor) {
    const Node* chosen = nullptr;
    const Node* fallback = nullptr;
    auto visit = [&](const Node* node) {
        const CameraComponent* cam = node->GetComponent<CameraComponent>();
        if (cam == nullptr) return;
        if (fallback == nullptr) fallback = node;
        if (cam->primary && chosen == nullptr) chosen = node;
    };
    if (scene.Root() != nullptr) TraverseActive(scene.Root(), visit);
    const Node* camNode = chosen != nullptr ? chosen : fallback;
    if (camNode == nullptr) return false;
    const CameraComponent* cam = camNode->GetComponent<CameraComponent>();
    const Mat4 world = camNode->WorldMatrix();
    const Vec3 eye = world.TransformPoint(Vec3{0.0f, 0.0f, 0.0f});
    Vec3 forward = world.TransformDirection(Vec3{0.0f, 0.0f, -1.0f}).Normalized();
    if (forward.LengthSquared() < 1e-8f) forward = Vec3{0.0f, 0.0f, -1.0f};
    Vec3 up = world.TransformDirection(Vec3{0.0f, 1.0f, 0.0f}).Normalized();
    if (up.LengthSquared() < 1e-8f || std::fabs(up.Dot(forward)) > 0.999f) {
        up = Vec3{0.0f, 1.0f, 0.0f};
    }
    outView = Mat4::LookAt(eye, eye + forward, up);
    if (cam->orthographic) {
        const float halfH = std::max(0.1f, cam->orthoSize);
        const float halfW = halfH * std::max(0.1f, aspect);
        outProj = Mat4::Ortho(-halfW, halfW, -halfH, halfH, cam->nearZ, cam->farZ);
    } else {
        outProj = BuildPerspective(cam->fovY, aspect, cam->nearZ, cam->farZ);
    }
    outClearColor = cam->clearColor;
    return true;
}

// ---- SceneRenderer::Impl -----------------------------------------------------------------

struct SceneRenderer::Impl {
    bool initialized = false;
    u32 litProgram = 0;
    u32 lineProgram = 0;
    LitUniforms lit{};
    i32 lineViewProj = -1;
    i32 lineColor = -1;
    i32 lineOffset = -1;
    u32 gridVao = 0;
    u32 gridVbo = 0;
    int gridMinorVerts = 0;
    int gridMajorFrom = 0;
    int gridMajorCount = 0;
    std::unordered_map<std::string, GpuMesh> meshes;
    // Offscreen preview FBO (editor 3D viewport).
    u32 fbo = 0;
    u32 colorTex = 0;
    u32 depthRbo = 0;
    int previewW = 0;
    int previewH = 0;
    RenderStats lastStats;

    u32 CompileShader(u32 type, const char* source) {
        GL3& gl = Gl();
        const u32 shader = gl.createShader(type);
        if (shader == 0) return 0;
        gl.shaderSource(shader, 1, &source, nullptr);
        gl.compileShader(shader);
        i32 status = 0;
        gl.getShaderiv(shader, GL_COMPILE_STATUS, &status);
        if (status == 0) {
            char log[1024] = {};
            gl.getShaderInfoLog(shader, sizeof(log), nullptr, log);
            GE_ERRORF("render", ErrorCode::ShaderCompileFailed, "3D shader compile failed: %s", log);
            gl.deleteShader(shader);
            return 0;
        }
        return shader;
    }

    u32 LinkProgram(const char* vsSrc, const char* fsSrc, const char* debugName) {
        GL3& gl = Gl();
        const u32 vs = CompileShader(GL_VERTEX_SHADER, vsSrc);
        const u32 fs = CompileShader(GL_FRAGMENT_SHADER, fsSrc);
        if (vs == 0 || fs == 0) {
            if (vs != 0) gl.deleteShader(vs);
            if (fs != 0) gl.deleteShader(fs);
            return 0;
        }
        const u32 prog = gl.createProgram();
        gl.attachShader(prog, vs);
        gl.attachShader(prog, fs);
        gl.linkProgram(prog);
        gl.deleteShader(vs);
        gl.deleteShader(fs);
        i32 status = 0;
        gl.getProgramiv(prog, GL_LINK_STATUS, &status);
        if (status == 0) {
            char log[1024] = {};
            gl.getProgramInfoLog(prog, sizeof(log), nullptr, log);
            GE_ERRORF("render", ErrorCode::ShaderCompileFailed, "3D program '%s' link failed: %s",
                      debugName, log);
            gl.deleteProgram(prog);
            return 0;
        }
        return prog;
    }

    void BuildGrid() {
        GL3& gl = Gl();
        std::vector<float> minorLines;
        std::vector<float> majorLines;
        const float extent = 24.0f;
        for (int i = -24; i <= 24; ++i) {
            std::vector<float>& target = (i % 5 == 0) ? majorLines : minorLines;
            const float f = static_cast<float>(i);
            target.insert(target.end(), {-extent, 0.0f, f, extent, 0.0f, f});
            target.insert(target.end(), {f, 0.0f, -extent, f, 0.0f, extent});
        }
        std::vector<float> data = minorLines;
        gridMinorVerts = static_cast<int>(minorLines.size() / 3);
        gridMajorFrom = gridMinorVerts;
        data.insert(data.end(), majorLines.begin(), majorLines.end());
        gridMajorCount = static_cast<int>(majorLines.size() / 3);
        gl.genVertexArrays(1, &gridVao);
        gl.genBuffers(1, &gridVbo);
        gl.bindVertexArray(gridVao);
        gl.bindBuffer(GL_ARRAY_BUFFER, gridVbo);
        gl.bufferData(GL_ARRAY_BUFFER, static_cast<ptrdiff_t>(data.size() * sizeof(float)),
                      data.data(), GL_STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, GL_FLOAT, 0, 3 * sizeof(float), nullptr);
        gl.bindVertexArray(0);
    }

    bool EnsureMesh(const std::string& path, GpuMesh& out) {
        if (path.empty()) return false;
        auto it = meshes.find(path);
        if (it != meshes.end()) {
            GpuMesh& cached = it->second;
            const MeshData* data = cached.handle.Get();
            if (cached.valid && data != nullptr &&
                data->vertices.size() == cached.uploadedVerts &&
                data->indices.size() == cached.uploadedIndices) {
                out = cached;
                return true;
            }
            if (!cached.valid) return false;
        }
        ResourceHandle<MeshData> handle = ResourceManager::Get().Load<MeshData>(path);
        const MeshData* data = handle.Get();
        if (data == nullptr || data->IsPlaceholder() || data->vertices.empty() ||
            data->indices.empty()) {
            return false;
        }
        GL3& gl = Gl();
        GpuMesh& mesh = meshes[path];
        mesh.handle = handle;
        mesh.uploadedVerts = data->vertices.size();
        mesh.uploadedIndices = data->indices.size();
        mesh.vertexCount = static_cast<int>(data->vertices.size());
        mesh.indexCount = static_cast<int>(data->indices.size());
        if (mesh.vao == 0) {
            gl.genVertexArrays(1, &mesh.vao);
            gl.genBuffers(1, &mesh.vbo);
            gl.genBuffers(1, &mesh.ebo);
        }
        gl.bindVertexArray(mesh.vao);
        gl.bindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        gl.bufferData(GL_ARRAY_BUFFER,
                      static_cast<ptrdiff_t>(data->vertices.size() * sizeof(MeshVertex)),
                      data->vertices.data(), GL_STATIC_DRAW);
        gl.bindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
        gl.bufferData(GL_ELEMENT_ARRAY_BUFFER,
                      static_cast<ptrdiff_t>(data->indices.size() * sizeof(uint32_t)),
                      data->indices.data(), GL_STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(MeshVertex),
                               reinterpret_cast<const void*>(offsetof(MeshVertex, position)));
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(MeshVertex),
                               reinterpret_cast<const void*>(offsetof(MeshVertex, normal)));
        gl.enableVertexAttribArray(2);
        gl.vertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(MeshVertex),
                               reinterpret_cast<const void*>(offsetof(MeshVertex, uv)));
        gl.bindVertexArray(0);
        mesh.valid = true;
        out = mesh;
        return true;
    }

    void ReleaseMeshes() {
        GL3& gl = Gl();
        for (auto& kv : meshes) {
            GpuMesh& mesh = kv.second;
            if (mesh.vao != 0) gl.deleteVertexArrays(1, &mesh.vao);
            if (mesh.vbo != 0) gl.deleteBuffers(1, &mesh.vbo);
            if (mesh.ebo != 0) gl.deleteBuffers(1, &mesh.ebo);
            mesh.vao = mesh.vbo = mesh.ebo = 0;
            mesh.valid = false;
            mesh.handle.Reset();
        }
        meshes.clear();
    }

    void ReleasePreview() {
        GL3& gl = Gl();
        if (gl.deleteFramebuffers != nullptr) {
            if (fbo != 0) gl.deleteFramebuffers(1, &fbo);
            if (depthRbo != 0) gl.deleteRenderbuffers(1, &depthRbo);
            if (colorTex != 0) gl.deleteTextures(1, &colorTex);
        }
        fbo = colorTex = depthRbo = 0;
        previewW = previewH = 0;
    }

    bool EnsurePreviewTarget(int width, int height) {
        if (width <= 0 || height <= 0) return false;
        if (fbo != 0 && previewW == width && previewH == height) return true;
        ReleasePreview();
        GL3& gl = Gl();
        gl.genFramebuffers(1, &fbo);
        gl.genTextures(1, &colorTex);
        gl.bindTexture(GL_TEXTURE_2D, colorTex);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, nullptr);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.genRenderbuffers(1, &depthRbo);
        gl.bindRenderbuffer(GL_RENDERBUFFER, depthRbo);
        gl.renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        gl.bindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl.framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
        gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo);
        const u32 status = gl.checkFramebufferStatus(GL_FRAMEBUFFER);
        gl.bindFramebuffer(GL_FRAMEBUFFER, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            GE_ERRORF("render", ErrorCode::Unknown, "3D preview FBO incomplete (0x%X)", status);
            ReleasePreview();
            return false;
        }
        previewW = width;
        previewH = height;
        return true;
    }
};

SceneRenderer::SceneRenderer() : m_impl(std::make_unique<Impl>()) {}
SceneRenderer::~SceneRenderer() { Shutdown(); }

bool SceneRenderer::IsInitialized() const { return m_impl && m_impl->initialized; }
RenderStats SceneRenderer::LastStats() const { return m_impl ? m_impl->lastStats : RenderStats{}; }
int SceneRenderer::PreviewWidth() const { return m_impl ? m_impl->previewW : 0; }
int SceneRenderer::PreviewHeight() const { return m_impl ? m_impl->previewH : 0; }
void SceneRenderer::ReleasePreview() {
    if (m_impl && m_impl->initialized) m_impl->ReleasePreview();
}

bool SceneRenderer::Initialize() {
    if (m_impl->initialized) return true;
    if (SDL_GL_GetCurrentContext() == nullptr) {
        GE_WARN("render", ErrorCode::GLContextFailed, "SceneRenderer requires a current GL context");
        return false;
    }
    if (!Gl().LoadAll()) {
        GE_ERROR("render", ErrorCode::GLContextFailed,
                 "Failed to load required OpenGL 3.3 functions");
        return false;
    }
    GL3& gl = Gl();
    m_impl->litProgram = m_impl->LinkProgram(kLitVertexSrc, kLitFragmentSrc, "lit3d");
    m_impl->lineProgram = m_impl->LinkProgram(kLineVertexSrc, kLineFragmentSrc, "line");
    if (m_impl->litProgram == 0 || m_impl->lineProgram == 0) {
        if (m_impl->litProgram != 0) gl.deleteProgram(m_impl->litProgram);
        if (m_impl->lineProgram != 0) gl.deleteProgram(m_impl->lineProgram);
        m_impl->litProgram = m_impl->lineProgram = 0;
        return false;
    }
    LitUniforms& u = m_impl->lit;
    const u32 p = m_impl->litProgram;
    u.model = gl.getUniformLocation(p, "uModel");
    u.viewProj = gl.getUniformLocation(p, "uViewProj");
    u.color = gl.getUniformLocation(p, "uColor");
    u.cameraPos = gl.getUniformLocation(p, "uCameraPos");
    u.lightDir = gl.getUniformLocation(p, "uLightDir");
    u.lightColor = gl.getUniformLocation(p, "uLightColor");
    u.pointCount = gl.getUniformLocation(p, "uPointCount");
    u.pointPos = gl.getUniformLocation(p, "uPointPos[0]");
    u.pointColorRadius = gl.getUniformLocation(p, "uPointColorRadius[0]");
    u.fogColor = gl.getUniformLocation(p, "uFogColor");
    u.fogDensity = gl.getUniformLocation(p, "uFogDensity");
    u.emissive = gl.getUniformLocation(p, "uEmissive");
    m_impl->lineViewProj = gl.getUniformLocation(m_impl->lineProgram, "uViewProj");
    m_impl->lineColor = gl.getUniformLocation(m_impl->lineProgram, "uColor");
    m_impl->lineOffset = gl.getUniformLocation(m_impl->lineProgram, "uOffset");
    m_impl->BuildGrid();
    m_impl->initialized = true;
    GE_INFO("render", ErrorCode::Ok,
            "SceneRenderer initialized (OpenGL 3.3 core: lit meshes, directional + point lights, "
            "frustum culling, GPU mesh cache, FBO preview)");
    return true;
}

void SceneRenderer::Shutdown() {
    if (!m_impl || !m_impl->initialized) return;
    if (SDL_GL_GetCurrentContext() == nullptr) {
        // Context already destroyed (e.g. static editor renderer at process exit): drop handles
        // without issuing GL calls.
        m_impl->meshes.clear();
        m_impl->initialized = false;
        return;
    }
    GL3& gl = Gl();
    m_impl->ReleasePreview();
    m_impl->ReleaseMeshes();
    if (m_impl->gridVao != 0) gl.deleteVertexArrays(1, &m_impl->gridVao);
    if (m_impl->gridVbo != 0) gl.deleteBuffers(1, &m_impl->gridVbo);
    m_impl->gridVao = m_impl->gridVbo = 0;
    if (m_impl->litProgram != 0) gl.deleteProgram(m_impl->litProgram);
    if (m_impl->lineProgram != 0) gl.deleteProgram(m_impl->lineProgram);
    m_impl->litProgram = m_impl->lineProgram = 0;
    m_impl->initialized = false;
}

bool SceneRenderer::RenderScene(Scene& scene, const Mat4& view, const Mat4& proj, int width,
                                int height, bool drawGrid, RenderStats* outStats,
                                const Vec4* clearColorOverride) {
    if (!m_impl->initialized || width <= 0 || height <= 0) return false;
    GL3& gl = Gl();
    Impl& impl = *m_impl;
    RenderStats stats;

    const Vec4 clear = clearColorOverride != nullptr ? *clearColorOverride
                                                     : Vec4{0.045f, 0.055f, 0.075f, 1.0f};
    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
    glClearColor(clear.x, clear.y, clear.z, clear.w);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Mat4 viewProj = proj * view;
    const Frustum frustum = Frustum::FromViewProj(viewProj);
    const Vec3 cameraPos = view.Inverse().TransformPoint(Vec3{0.0f, 0.0f, 0.0f});
    const Vec3 fogColor{clear.x, clear.y, clear.z};

    // ---- lights ----
    Vec3 lightDirToLight = Vec3{0.45f, 0.82f, 0.35f}.Normalized();
    Vec3 lightColor{1.0f, 0.96f, 0.9f};
    float lightIntensity = 1.0f;
    bool hasDirectional = false;
    Vec3 pointPos[4]{};
    Vec4 pointColorRadius[4]{};
    int pointCount = 0;
    if (scene.Root() != nullptr) {
        TraverseActive(scene.Root(), [&](const Node* node) {
            const LightComponent* light = node->GetComponent<LightComponent>();
            if (light == nullptr) return;
            if (light->type == LightType::Directional) {
                if (!hasDirectional) {
                    Vec3 forward =
                        node->WorldMatrix().TransformDirection(Vec3{0.0f, 0.0f, -1.0f}).Normalized();
                    if (forward.LengthSquared() > 1e-8f) lightDirToLight = (-forward).Normalized();
                    lightColor = light->color;
                    lightIntensity = light->intensity;
                    hasDirectional = true;
                    stats.lights++;
                }
            } else if (pointCount < 4) {
                pointPos[pointCount] = node->WorldPosition();
                pointColorRadius[pointCount] =
                    Vec4{light->color.x * light->intensity, light->color.y * light->intensity,
                         light->color.z * light->intensity, light->radius};
                ++pointCount;
                stats.lights++;
            }
        });
    }
    lightColor = lightColor * lightIntensity;

    // ---- lit meshes ----
    gl.useProgram(impl.litProgram);
    gl.uniformMatrix4fv(impl.lit.viewProj, 1, 0, viewProj.m);
    gl.uniform3f(impl.lit.cameraPos, cameraPos.x, cameraPos.y, cameraPos.z);
    gl.uniform3f(impl.lit.lightDir, lightDirToLight.x, lightDirToLight.y, lightDirToLight.z);
    gl.uniform3f(impl.lit.lightColor, lightColor.x, lightColor.y, lightColor.z);
    gl.uniform1i(impl.lit.pointCount, pointCount);
    if (pointCount > 0) {
        float positions[12] = {};
        float colors[16] = {};
        for (int i = 0; i < pointCount; ++i) {
            positions[i * 3 + 0] = pointPos[i].x;
            positions[i * 3 + 1] = pointPos[i].y;
            positions[i * 3 + 2] = pointPos[i].z;
            colors[i * 4 + 0] = pointColorRadius[i].x;
            colors[i * 4 + 1] = pointColorRadius[i].y;
            colors[i * 4 + 2] = pointColorRadius[i].z;
            colors[i * 4 + 3] = pointColorRadius[i].w;
        }
        gl.uniform3fv(impl.lit.pointPos, 4, positions);
        gl.uniform4fv(impl.lit.pointColorRadius, 4, colors);
    }
    gl.uniform3f(impl.lit.fogColor, fogColor.x, fogColor.y, fogColor.z);
    gl.uniform1f(impl.lit.fogDensity, 0.012f);

    if (scene.Root() != nullptr) {
        TraverseActive(scene.Root(), [&](const Node* node) {
            const MeshComponent* meshComp = node->GetComponent<MeshComponent>();
            if (meshComp == nullptr || !meshComp->visible || meshComp->meshPath.empty()) return;
            GpuMesh gpu;
            if (!impl.EnsureMesh(meshComp->meshPath, gpu)) return;
            const Mat4 model = node->WorldMatrix();
            // World-space AABB from local mesh bounds.
            const MeshData* data = gpu.handle.Get();
            if (data != nullptr) {
                const Vec3& bmin = data->boundsMin;
                const Vec3& bmax = data->boundsMax;
                Vec3 wmin{1e30f, 1e30f, 1e30f};
                Vec3 wmax{-1e30f, -1e30f, -1e30f};
                for (int corner = 0; corner < 8; ++corner) {
                    const Vec3 local{(corner & 1) ? bmax.x : bmin.x,
                                     (corner & 2) ? bmax.y : bmin.y,
                                     (corner & 4) ? bmax.z : bmin.z};
                    const Vec3 world = model.TransformPoint(local);
                    wmin.x = std::min(wmin.x, world.x);
                    wmin.y = std::min(wmin.y, world.y);
                    wmin.z = std::min(wmin.z, world.z);
                    wmax.x = std::max(wmax.x, world.x);
                    wmax.y = std::max(wmax.y, world.y);
                    wmax.z = std::max(wmax.z, world.z);
                }
                if (!frustum.IntersectsAABB(wmin, wmax)) {
                    ++stats.culled;
                    return;
                }
            }
            Vec4 color = meshComp->color;
            float emissive = 0.0f;
            if (const MaterialComponent* mat = node->GetComponent<MaterialComponent>()) {
                color = Vec4{color.x * mat->albedoTint.x, color.y * mat->albedoTint.y,
                             color.z * mat->albedoTint.z, color.w * mat->albedoTint.w};
                emissive = mat->emissive;
            }
            gl.uniformMatrix4fv(impl.lit.model, 1, 0, model.m);
            gl.uniform4f(impl.lit.color, color.x, color.y, color.z, color.w);
            gl.uniform1f(impl.lit.emissive, emissive);
            gl.bindVertexArray(gpu.vao);
            glDrawElements(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_INT, nullptr);
            ++stats.drawCalls;
            ++stats.meshes;
            stats.triangles += gpu.indexCount / 3;
        });
    }

    // ---- ground grid (editor viewport) ----
    if (drawGrid && impl.gridVao != 0) {
        gl.useProgram(impl.lineProgram);
        gl.uniformMatrix4fv(impl.lineViewProj, 1, 0, viewProj.m);
        gl.uniform3f(impl.lineOffset, 0.0f, 0.02f, 0.0f);
        gl.bindVertexArray(impl.gridVao);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (impl.gridMinorVerts > 0) {
            gl.uniform4f(impl.lineColor, 0.55f, 0.62f, 0.72f, 0.16f);
            glDrawArrays(GL_LINES, 0, impl.gridMinorVerts);
        }
        if (impl.gridMajorCount > 0) {
            gl.uniform4f(impl.lineColor, 0.55f, 0.7f, 0.9f, 0.32f);
            glDrawArrays(GL_LINES, impl.gridMajorFrom, impl.gridMajorCount);
        }
        glDisable(GL_BLEND);
    }

    // Restore a state ImGui / 2D drawing can rely on.
    gl.bindVertexArray(0);
    gl.useProgram(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    impl.lastStats = stats;
    if (outStats != nullptr) *outStats = stats;
    return true;
}

unsigned int SceneRenderer::RenderToTexture(Scene& scene, const Mat4& view, const Mat4& proj,
                                            int width, int height, bool drawGrid,
                                            RenderStats* outStats, const Vec4* clearColorOverride) {
    if (!m_impl->initialized) return 0;
    GL3& gl = Gl();
    if (!m_impl->EnsurePreviewTarget(width, height)) return 0;
    i32 prevFbo = 0;
    i32 prevViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    gl.bindFramebuffer(GL_FRAMEBUFFER, m_impl->fbo);
    RenderScene(scene, view, proj, width, height, drawGrid, outStats, clearColorOverride);
    gl.bindFramebuffer(GL_FRAMEBUFFER, static_cast<u32>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    return m_impl->colorTex;
}

} // namespace ge
