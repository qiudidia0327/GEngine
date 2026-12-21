#include "render/SceneRenderer.h"

#include "components/CameraComponent.h"
#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/GLHeaders.h"
#include "render/Material.h"
#include "resource/Resource.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
#include "render/LightingSettings.h"
#include "render/SceneRendererVk.h"
#include "render/VulkanContext.h"
#endif

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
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
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_TEXTURE1
#define GL_TEXTURE1 0x84C1
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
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
    void (*uniform2f)(i32, f32, f32) = nullptr;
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
    void (*activeTexture)(u32) = nullptr;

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
        GE_LOAD_GL(uniform2f, "glUniform2f");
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
        GE_LOAD_GL(activeTexture, "glActiveTexture");
#undef GE_LOAD_GL
        return createShader != nullptr && createProgram != nullptr && genVertexArrays != nullptr &&
               genBuffers != nullptr && vertexAttribPointer != nullptr &&
               genFramebuffers != nullptr && uniformMatrix4fv != nullptr &&
               uniform2f != nullptr;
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
uniform vec2 uUVTiling;
uniform vec2 uUVOffset;
out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    // Inverse-transpose of the model 3x3: correct under non-uniform scale / shear.
    vNormal = transpose(inverse(mat3(uModel))) * aNormal;
    vUV = aUV * uUVTiling + uUVOffset;
    gl_Position = uViewProj * wp;
}
)";

const char* kLitFragmentSrc = R"(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
uniform vec4 uColor;
uniform vec3 uCameraPos;
// Primary directional light (also drives the shadow map).
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform int uDirCount;
uniform vec3 uDir2Dir;
uniform vec3 uDir2Color;
// Point / spot dynamic lights (up to 32; uPointCone.x: 1=point, 2=spot).
uniform int uPointCount;
uniform vec3 uPointPos[32];
uniform vec4 uPointColorRange[32]; // rgb = color*intensity, w = range
uniform vec4 uPointCone[32];       // x=type, y=innerCos, z=outerCos, w=unused
uniform vec4 uPointAtt[32];        // x=kc, y=kl, z=kq, w=specular
uniform vec3 uPointDir[32];         // spot travel axis (unused for point)
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uEmissive;
uniform float uMetallic;
uniform float uRoughness;
uniform int uHasTexture;
uniform sampler2D uTexture;
uniform sampler2D uShadowMap;
uniform mat4 uLightViewProj;
uniform int uShadowEnabled;
uniform vec2 uShadowTexel;
// Global lighting settings.
uniform vec3 uAmbientColor;
uniform float uAmbientIntensity;
uniform float uAmbientContribution;
uniform float uExposure;
uniform int uToneMapping;
uniform float uShadowStrength;
uniform float uSpecularScale;
out vec4 FragColor;
vec3 ToLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float ShadowFactor(vec3 worldPos, vec3 N) {
    if (uShadowEnabled == 0) return 1.0;
    float ndl = max(dot(N, normalize(uLightDir)), 0.0);
    vec4 lightClip = uLightViewProj * vec4(worldPos + N * (0.02 + 0.06 * (1.0 - ndl)), 1.0);
    vec3 proj = lightClip.xyz / lightClip.w;
    proj = proj * 0.5 + 0.5;
    if (proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0 || proj.z > 1.0) return 1.0;
    float bias = 0.0012 + 0.0022 * (1.0 - ndl);
    float lit = 0.0;
    for (int sy = -1; sy <= 1; ++sy) {
        for (int sx = -1; sx <= 1; ++sx) {
            vec2 off = vec2(float(sx), float(sy)) * uShadowTexel * 1.5;
            float closest = texture(uShadowMap, proj.xy + off).r;
            lit += (proj.z - bias > closest) ? 0.0 : 1.0;
        }
    }
    return mix(1.0 - uShadowStrength, 1.0, lit / 9.0);
}
float D_Blinn(float ndh, float rough) {
    float a = max(rough * rough, 0.02);
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / (3.14159265 * d * d + 1e-4);
}
// Physical-ish point attenuation with a smooth range cutoff (matches LightingSettings).
float PointAttenuation(float dist, float range, float kc, float kl, float kq) {
    float d = max(dist, 0.0001);
    float denom = max(kc + kl * d + kq * d * d, 0.0001);
    float physical = 1.0 / denom;
    float start = range * 0.55;
    float cutoff = 1.0;
    if (d > start) {
        float t = clamp((d - start) / max(range - start, 0.0001), 0.0, 1.0);
        cutoff = 1.0 - t * t * (3.0 - 2.0 * t);
    }
    return physical * cutoff;
}
// Spot cone factor: 0 outside outerCos, 1 inside innerCos.
float SpotConeFactor(float cosAngle, float innerCos, float outerCos) {
    if (innerCos <= outerCos) return 1.0;
    float t = clamp((cosAngle - outerCos) / (innerCos - outerCos), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec4 texel = uHasTexture != 0 ? texture(uTexture, vUV) : vec4(1.0);
    vec3 base = ToLinear(uColor.rgb * texel.rgb);
    float alpha = uColor.a * texel.a;
    float metallic = clamp(uMetallic, 0.0, 1.0);
    float rough = clamp(uRoughness, 0.06, 1.0);
    float ndv = max(dot(N, V), 0.001);
    // Global ambient (LightingSettings) plus a faint hemisphere term for shape readability.
    vec3 ambient = uAmbientColor * uAmbientIntensity * uAmbientContribution;
    vec3 skyAmb = vec3(0.20, 0.25, 0.35);
    vec3 groundAmb = vec3(0.09, 0.08, 0.075);
    ambient += mix(groundAmb, skyAmb, clamp(N.y * 0.5 + 0.5, 0.0, 1.0)) * 0.12 *
               uAmbientContribution;
    vec3 diffAlbedo = base * (1.0 - 0.75 * metallic);
    vec3 F0 = mix(vec3(0.04), base, metallic);
    float fresnel = pow(1.0 - ndv, 5.0);
    vec3 F = F0 + (1.0 - F0) * fresnel * (1.0 - rough);
    vec3 color = diffAlbedo * ambient;
    // Directional lights (up to 2; only the first casts the shadow map).
    for (int i = 0; i < 2; ++i) {
        if (i >= uDirCount) break;
        vec3 Ldir = normalize(i == 0 ? uLightDir : uDir2Dir);
        vec3 Lcol = i == 0 ? uLightColor : uDir2Color;
        float ndl = max(dot(N, Ldir), 0.0);
        float shadow = i == 0 ? ShadowFactor(vWorldPos, N) : 1.0;
        vec3 H = normalize(Ldir + V);
        float ndh = max(dot(N, H), 0.0);
        float spec = D_Blinn(ndh, rough) * mix(0.35, 0.9, 1.0 - rough);
        color += diffAlbedo * Lcol * ndl * shadow;
        color += F * Lcol * spec * ndl * shadow * 1.8 * uSpecularScale;
    }
    // Point / spot dynamic lights (single forward pass loop, up to 32).
    for (int i = 0; i < 32; ++i) {
        if (i >= uPointCount) break;
        vec3 toL = uPointPos[i] - vWorldPos;
        float pdist = length(toL);
        vec3 Lp = toL / max(pdist, 0.0001);
        float range = max(uPointColorRange[i].w, 0.001);
        float att = PointAttenuation(pdist, range, uPointAtt[i].x, uPointAtt[i].y,
                                     uPointAtt[i].z);
        if (uPointCone[i].x > 1.5) {
            vec3 axis = normalize(uPointDir[i]);
            float cosAngle = dot(-Lp, axis);
            att *= SpotConeFactor(cosAngle, uPointCone[i].y, uPointCone[i].z);
        }
        float pndl = max(dot(N, Lp), 0.0);
        vec3 pcol = uPointColorRange[i].rgb;
        vec3 Hp = normalize(Lp + V);
        float pspec = D_Blinn(max(dot(N, Hp), 0.0), rough) * mix(0.3, 0.8, 1.0 - rough);
        float pspecScale = uPointAtt[i].w;
        color += (diffAlbedo * pndl + F * pspec * pndl * 1.6 * pspecScale) * pcol * att;
    }
    vec3 R = reflect(-V, N);
    float upRefl = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 envRefl = mix(vec3(0.05, 0.055, 0.07), vec3(0.28, 0.36, 0.52), upRefl);
    color += envRefl * F * (1.0 - rough) * (1.0 - rough) * 0.6;
    color += base * uEmissive * 1.15;
    float rim = pow(1.0 - ndv, 3.0) * (0.10 + 0.25 * metallic) * (1.0 - 0.6 * rough);
    color += mix(vec3(0.35, 0.5, 0.85), base, metallic) * rim;
    float camDist = length(uCameraPos - vWorldPos);
    float fog = clamp(1.0 - exp(-camDist * uFogDensity), 0.0, 1.0);
    color = mix(color, ToLinear(uFogColor), fog);
    // Exposure + optional ACES filmic tone mapping, then sRGB gamma.
    color *= uExposure;
    if (uToneMapping == 1) {
        color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
    }
    color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(color, alpha);
}
)";

const char* kSkyVertexSrc = R"(#version 330 core
out vec2 vNDC;
void main() {
    float x = float((gl_VertexID << 1) & 2) * 2.0 - 1.0;
    float y = float(gl_VertexID & 2) * 2.0 - 1.0;
    vNDC = vec2(x, y);
    gl_Position = vec4(x, y, 1.0, 1.0);
}
)";

const char* kSkyFragmentSrc = R"(#version 330 core
in vec2 vNDC;
uniform vec3 uCamPos;
uniform float uAspect;
uniform float uTanHalfFov;
uniform vec3 uCamForward;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkyGround;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
out vec4 FragColor;
void main() {
    vec3 dir = normalize(uCamForward + uCamRight * (vNDC.x * uAspect * uTanHalfFov) +
                         uCamUp * (vNDC.y * uTanHalfFov));
    float h = dir.y;
    vec3 col = mix(uSkyHorizon, uSkyZenith, pow(clamp(h, 0.0, 1.0), 0.55));
    if (h < 0.0) col = mix(uSkyHorizon, uSkyGround, clamp(-h * 2.2, 0.0, 1.0));
    float band = exp(-abs(h) * 9.0);
    col += uSkyHorizon * 0.18 * band;
    float sd = max(dot(dir, normalize(uSunDir)), 0.0);
    col += uSunColor * (pow(sd, 350.0) * 1.6 + pow(sd, 12.0) * 0.18);
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(col, 1.0);
}
)";

const char* kDepthVertexSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uLightViewProj;
void main() { gl_Position = uLightViewProj * uModel * vec4(aPos, 1.0); }
)";

const char* kDepthFragmentSrc = R"(#version 330 core
void main() {}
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
    uint64_t uploadedRevision = 0;   // Resource::LoadCount() of the last GPU upload
    uint64_t uploadedInstanceId = 0; // Resource::InstanceId() of the last GPU upload
    bool valid = false;
};

struct LitUniforms {
    i32 model = -1;
    i32 viewProj = -1;
    i32 color = -1;
    i32 cameraPos = -1;
    i32 lightDir = -1;
    i32 lightColor = -1;
    i32 dirCount = -1;
    i32 dir2Dir = -1;
    i32 dir2Color = -1;
    i32 pointCount = -1;
    i32 pointPos = -1;
    i32 pointColorRange = -1;
    i32 pointCone = -1;
    i32 pointAtt = -1;
    i32 pointDir = -1;
    i32 fogColor = -1;
    i32 fogDensity = -1;
    i32 emissive = -1;
    i32 uvTiling = -1;
    i32 uvOffset = -1;
    i32 metallic = -1;
    i32 roughness = -1;
    i32 hasTexture = -1;
    i32 texture = -1;
    i32 shadowMap = -1;
    i32 lightViewProj = -1;
    i32 shadowEnabled = -1;
    i32 shadowTexel = -1;
    i32 ambientColor = -1;
    i32 ambientIntensity = -1;
    i32 ambientContribution = -1;
    i32 exposure = -1;
    i32 toneMapping = -1;
    i32 shadowStrength = -1;
    i32 specularScale = -1;
};

// Per-mesh draw request gathered before the opaque / transparent passes.
struct DrawItem {
    GpuMesh gpu;
    Mat4 model{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float emissive = 0.0f;
    float metallic = 0.0f;
    float roughness = 0.5f;
    Vec2 uvTiling{1.0f, 1.0f};
    Vec2 uvOffset{0.0f, 0.0f};
    u32 textureId = 0;
    int customIndex = -1; // index into Impl::customPrograms, -1 = built-in lit shader
    float distSq = 0.0f;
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

bool SceneRenderer::IsOrthographicProjection(const Mat4& proj) {
    // Mat4::Ortho keeps w = 1 (m[15] = 1); Mat4::Perspective writes a zero bottom row (m[15] = 0).
    return std::fabs(proj.m[15]) > 0.5f;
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
    u32 skyProgram = 0;
    u32 skyVao = 0;
    struct SkyUniforms {
        i32 camPos = -1;
        i32 aspect = -1;
        i32 tanHalfFov = -1;
        i32 camForward = -1;
        i32 camRight = -1;
        i32 camUp = -1;
        i32 zenith = -1;
        i32 horizon = -1;
        i32 ground = -1;
        i32 sunDir = -1;
        i32 sunColor = -1;
    } sky{};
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
    // 3D textures (albedo maps), keyed by resource path; re-uploaded on hot-reload.
    struct GpuTexture {
        u32 id = 0;
        ResourceHandle<TextureData> handle;
        size_t uploadedBytes = 0;
        uint64_t uploadedRevision = 0;   // Resource::LoadCount() of the last GPU upload
        uint64_t uploadedInstanceId = 0; // Resource::InstanceId() of the last GPU upload
        bool valid = false;
    };
    std::unordered_map<std::string, GpuTexture> textures;
    // Custom .geshader / .gemat programs (MaterialLibrary integration).
    struct CustomMaterialEntry {
        GLShaderProgram program;
        ShaderDefinition shader;
        Material material;
        bool hasMaterial = false;
        bool valid = false;
    };
    std::vector<std::unique_ptr<CustomMaterialEntry>> customPrograms;
    std::unordered_map<std::string, int> customProgramIndex;
    // Directional shadow map (depth-only pass).
    u32 depthProgram = 0;
    i32 depthModel = -1;
    i32 depthLightViewProj = -1;
    u32 shadowFbo = 0;
    u32 shadowTex = 0;
    int shadowSize = 1024;       // current requested resolution (Low/Medium/High)
    int shadowTargetSize = 0;    // actual allocated FBO size (0 = none)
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
                data->InstanceId() == cached.uploadedInstanceId &&
                data->LoadCount() == cached.uploadedRevision &&
                data->vertices.size() == cached.uploadedVerts &&
                data->indices.size() == cached.uploadedIndices) {
                out = cached;
                return true;
            }
            // Invalid entries fall through so a failed upload / cleared resource cache can retry.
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
        mesh.uploadedRevision = data->LoadCount();
        mesh.uploadedInstanceId = data->InstanceId();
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

    // Returns the GL texture for the given asset path (0 when missing/placeholder).
    u32 EnsureTexture(const std::string& path) {
        if (path.empty()) return 0;
        auto it = textures.find(path);
        if (it != textures.end()) {
            GpuTexture& cached = it->second;
            const TextureData* data = cached.handle.Get();
            if (cached.valid && data != nullptr && !data->IsPlaceholder() && data->width > 0 &&
                data->height > 0 && data->pixels.size() == cached.uploadedBytes &&
                data->InstanceId() == cached.uploadedInstanceId &&
                data->LoadCount() == cached.uploadedRevision) {
                return cached.id;
            }
            // Invalid entries fall through so a failed upload / cleared resource cache can retry.
        }
        ResourceHandle<TextureData> handle = ResourceManager::Get().Load<TextureData>(path);
        const TextureData* data = handle.Get();
        if (data == nullptr || data->IsPlaceholder() || data->width <= 0 || data->height <= 0 ||
            data->pixels.empty()) {
            return 0;
        }
        GL3& gl = Gl();
        GpuTexture& tex = textures[path];
        tex.handle = handle;
        if (tex.id == 0) gl.genTextures(1, &tex.id);
        gl.bindTexture(GL_TEXTURE_2D, tex.id);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, data->width, data->height, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, data->pixels.data());
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        tex.uploadedBytes = data->pixels.size();
        tex.uploadedRevision = data->LoadCount();
        tex.uploadedInstanceId = data->InstanceId();
        tex.valid = true;
        return tex.id;
    }

    void ReleaseTextures() {
        GL3& gl = Gl();
        for (auto& kv : textures) {
            if (kv.second.id != 0) gl.deleteTextures(1, &kv.second.id);
            kv.second.id = 0;
            kv.second.valid = false;
            kv.second.handle.Reset();
        }
        textures.clear();
    }

    void ReleaseShadowTarget() {
        GL3& gl = Gl();
        if (shadowFbo != 0 && gl.deleteFramebuffers != nullptr) gl.deleteFramebuffers(1, &shadowFbo);
        if (shadowTex != 0 && gl.deleteTextures != nullptr) gl.deleteTextures(1, &shadowTex);
        shadowFbo = shadowTex = 0;
        shadowTargetSize = 0;
    }

    bool EnsureShadowTarget(int size) {
        if (shadowFbo != 0 && shadowTargetSize == size) return true;
        if (shadowFbo != 0) ReleaseShadowTarget();
        shadowSize = size;
        GL3& gl = Gl();
        gl.genFramebuffers(1, &shadowFbo);
        gl.genTextures(1, &shadowTex);
        gl.bindTexture(GL_TEXTURE_2D, shadowTex);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0,
                      GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.bindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
        gl.framebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        const u32 status = gl.checkFramebufferStatus(GL_FRAMEBUFFER);
        gl.bindFramebuffer(GL_FRAMEBUFFER, 0);
        gl.bindTexture(GL_TEXTURE_2D, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            GE_WARN("render", ErrorCode::Unknown, "Shadow map FBO incomplete; shadows disabled");
            ReleaseShadowTarget();
            return false;
        }
        shadowTargetSize = size;
        return true;
    }

    // Loads a custom .gemat / .geshader pair and compiles it on the GPU (cached by key).
    // Returns the index into customPrograms, or -1 when unavailable (falls back to lit shader).
    int EnsureCustomMaterial(const std::string& shaderPath, const std::string& materialPath) {
        const std::string key = materialPath.empty() ? ("s:" + shaderPath) : ("m:" + materialPath);
        auto found = customProgramIndex.find(key);
        if (found != customProgramIndex.end()) {
            const CustomMaterialEntry* entry = customPrograms[found->second].get();
            return entry->valid ? found->second : -1;
        }
        auto entry = std::make_unique<CustomMaterialEntry>();
        ErrorCode err = ErrorCode::Ok;
        if (!materialPath.empty()) {
            std::shared_ptr<const Material> material =
                MaterialLibrary::Get().LoadMaterial(materialPath, &err);
            if (!material) {
                GE_WARNF("render", ErrorCode::ResourceNotFound,
                         "Material '%s' could not be loaded; using built-in lit shader",
                         materialPath.c_str());
                customProgramIndex[key] = -1;
                customPrograms.push_back(std::move(entry));
                return -1;
            }
            entry->material = *material;
            entry->hasMaterial = true;
        }
        const std::string shader = entry->hasMaterial ? entry->material.shaderPath : shaderPath;
        if (shader.empty()) {
            customProgramIndex[key] = -1;
            customPrograms.push_back(std::move(entry));
            return -1;
        }
        std::shared_ptr<const ShaderDefinition> def = MaterialLibrary::Get().LoadShader(shader, &err);
        if (!def) {
            GE_WARNF("render", ErrorCode::ShaderCompileFailed,
                     "Shader '%s' could not be loaded; using built-in lit shader", shader.c_str());
            customProgramIndex[key] = -1;
            customPrograms.push_back(std::move(entry));
            return -1;
        }
        entry->shader = *def;
        std::vector<std::string> errors;
        if (!entry->program.Compile(entry->shader, &errors)) {
            GE_WARNF("render", ErrorCode::ShaderCompileFailed,
                     "Custom shader '%s' failed to compile; using built-in lit shader",
                     shader.c_str());
            customProgramIndex[key] = -1;
            customPrograms.push_back(std::move(entry));
            return -1;
        }
        entry->valid = entry->program.IsValid();
        const int index = static_cast<int>(customPrograms.size());
        customPrograms.push_back(std::move(entry));
        customProgramIndex[key] = entry->valid ? index : -1;
        return entry->valid ? index : -1;
    }

    void ReleaseCustomPrograms() {
        customPrograms.clear();
        customProgramIndex.clear();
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

bool SceneRenderer::IsInitialized() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::IsInitialized(m_vk);
#endif
    return m_impl && m_impl->initialized;
}

bool SceneRenderer::UsingVulkan() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::IsInitialized(m_vk);
#endif
    return false;
}

RenderStats SceneRenderer::LastStats() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::LastStats(m_vk);
#endif
    return m_impl ? m_impl->lastStats : RenderStats{};
}

int SceneRenderer::PreviewWidth() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::PreviewWidth(m_vk);
#endif
    return m_impl ? m_impl->previewW : 0;
}

int SceneRenderer::PreviewHeight() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::PreviewHeight(m_vk);
#endif
    return m_impl ? m_impl->previewH : 0;
}

void SceneRenderer::ReleasePreview() {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vkscene::ReleasePreview(m_vk);
        return;
    }
#endif
    if (m_impl && m_impl->initialized) m_impl->ReleasePreview();
}

bool SceneRenderer::Initialize() {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vkscene::IsInitialized(m_vk);
    if (m_impl->initialized) return true;
    if (VulkanContext::Get().IsActive()) {
        m_vk = vkscene::Create();
        if (m_vk != nullptr && vkscene::Initialize(m_vk)) return true;
        if (m_vk != nullptr) {
            vkscene::Destroy(m_vk);
            m_vk = nullptr;
        }
        GE_ERROR("render", ErrorCode::GLContextFailed, "Vulkan SceneRenderer initialization failed");
        return false;
    }
#endif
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
    m_impl->skyProgram = m_impl->LinkProgram(kSkyVertexSrc, kSkyFragmentSrc, "sky");
    m_impl->lineProgram = m_impl->LinkProgram(kLineVertexSrc, kLineFragmentSrc, "line");
    m_impl->depthProgram = m_impl->LinkProgram(kDepthVertexSrc, kDepthFragmentSrc, "depth_only");
    if (m_impl->litProgram == 0 || m_impl->lineProgram == 0) {
        if (m_impl->litProgram != 0) gl.deleteProgram(m_impl->litProgram);
        if (m_impl->lineProgram != 0) gl.deleteProgram(m_impl->lineProgram);
        if (m_impl->depthProgram != 0) gl.deleteProgram(m_impl->depthProgram);
        m_impl->litProgram = m_impl->lineProgram = m_impl->depthProgram = 0;
        return false;
    }
    if (m_impl->depthProgram == 0) {
        GE_WARN("render", ErrorCode::ShaderCompileFailed,
                "Depth-only shadow shader unavailable; directional shadows disabled");
    }
    LitUniforms& u = m_impl->lit;
    const u32 p = m_impl->litProgram;
    u.model = gl.getUniformLocation(p, "uModel");
    u.viewProj = gl.getUniformLocation(p, "uViewProj");
    u.color = gl.getUniformLocation(p, "uColor");
    u.cameraPos = gl.getUniformLocation(p, "uCameraPos");
    u.lightDir = gl.getUniformLocation(p, "uLightDir");
    u.lightColor = gl.getUniformLocation(p, "uLightColor");
    u.dirCount = gl.getUniformLocation(p, "uDirCount");
    u.dir2Dir = gl.getUniformLocation(p, "uDir2Dir");
    u.dir2Color = gl.getUniformLocation(p, "uDir2Color");
    u.pointCount = gl.getUniformLocation(p, "uPointCount");
    u.pointPos = gl.getUniformLocation(p, "uPointPos[0]");
    u.pointColorRange = gl.getUniformLocation(p, "uPointColorRange[0]");
    u.pointCone = gl.getUniformLocation(p, "uPointCone[0]");
    u.pointAtt = gl.getUniformLocation(p, "uPointAtt[0]");
    u.pointDir = gl.getUniformLocation(p, "uPointDir[0]");
    u.fogColor = gl.getUniformLocation(p, "uFogColor");
    u.fogDensity = gl.getUniformLocation(p, "uFogDensity");
    u.emissive = gl.getUniformLocation(p, "uEmissive");
    u.uvTiling = gl.getUniformLocation(p, "uUVTiling");
    u.uvOffset = gl.getUniformLocation(p, "uUVOffset");
    u.metallic = gl.getUniformLocation(p, "uMetallic");
    u.roughness = gl.getUniformLocation(p, "uRoughness");
    u.hasTexture = gl.getUniformLocation(p, "uHasTexture");
    u.texture = gl.getUniformLocation(p, "uTexture");
    u.shadowMap = gl.getUniformLocation(p, "uShadowMap");
    u.lightViewProj = gl.getUniformLocation(p, "uLightViewProj");
    u.shadowEnabled = gl.getUniformLocation(p, "uShadowEnabled");
    u.shadowTexel = gl.getUniformLocation(p, "uShadowTexel");
    u.ambientColor = gl.getUniformLocation(p, "uAmbientColor");
    u.ambientIntensity = gl.getUniformLocation(p, "uAmbientIntensity");
    u.ambientContribution = gl.getUniformLocation(p, "uAmbientContribution");
    u.exposure = gl.getUniformLocation(p, "uExposure");
    u.toneMapping = gl.getUniformLocation(p, "uToneMapping");
    u.shadowStrength = gl.getUniformLocation(p, "uShadowStrength");
    u.specularScale = gl.getUniformLocation(p, "uSpecularScale");
    if (m_impl->skyProgram != 0) {
        const u32 sp = m_impl->skyProgram;
        m_impl->sky.camPos = gl.getUniformLocation(sp, "uCamPos");
        m_impl->sky.aspect = gl.getUniformLocation(sp, "uAspect");
        m_impl->sky.tanHalfFov = gl.getUniformLocation(sp, "uTanHalfFov");
        m_impl->sky.camForward = gl.getUniformLocation(sp, "uCamForward");
        m_impl->sky.camRight = gl.getUniformLocation(sp, "uCamRight");
        m_impl->sky.camUp = gl.getUniformLocation(sp, "uCamUp");
        m_impl->sky.zenith = gl.getUniformLocation(sp, "uSkyZenith");
        m_impl->sky.horizon = gl.getUniformLocation(sp, "uSkyHorizon");
        m_impl->sky.ground = gl.getUniformLocation(sp, "uSkyGround");
        m_impl->sky.sunDir = gl.getUniformLocation(sp, "uSunDir");
        m_impl->sky.sunColor = gl.getUniformLocation(sp, "uSunColor");
        gl.genVertexArrays(1, &m_impl->skyVao);
    }
    m_impl->lineViewProj = gl.getUniformLocation(m_impl->lineProgram, "uViewProj");
    m_impl->lineColor = gl.getUniformLocation(m_impl->lineProgram, "uColor");
    m_impl->lineOffset = gl.getUniformLocation(m_impl->lineProgram, "uOffset");
    if (m_impl->depthProgram != 0) {
        m_impl->depthModel = gl.getUniformLocation(m_impl->depthProgram, "uModel");
        m_impl->depthLightViewProj =
            gl.getUniformLocation(m_impl->depthProgram, "uLightViewProj");
    }
    m_impl->BuildGrid();
    m_impl->initialized = true;
    GE_INFO("render", ErrorCode::Ok,
            "SceneRenderer initialized (OpenGL 3.3 core: textured PBR-lite lit meshes, normal "
            "matrix, transparency sorting, directional shadow map, point lights, frustum "
            "culling, GPU mesh/texture cache, custom .geshader/.gemat programs, FBO preview)");
    return true;
}

void SceneRenderer::Shutdown() {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vkscene::Shutdown(m_vk);
        vkscene::Destroy(m_vk);
        m_vk = nullptr;
    }
#endif
    if (!m_impl || !m_impl->initialized) return;
    if (SDL_GL_GetCurrentContext() == nullptr) {
        // Context already destroyed (e.g. static editor renderer at process exit): drop handles
        // without issuing GL calls.
        m_impl->meshes.clear();
        m_impl->textures.clear();
        m_impl->customPrograms.clear();
        m_impl->customProgramIndex.clear();
        m_impl->initialized = false;
        return;
    }
    GL3& gl = Gl();
    m_impl->ReleasePreview();
    m_impl->ReleaseMeshes();
    m_impl->ReleaseTextures();
    m_impl->ReleaseShadowTarget();
    m_impl->ReleaseCustomPrograms();
    if (m_impl->gridVao != 0) gl.deleteVertexArrays(1, &m_impl->gridVao);
    if (m_impl->gridVbo != 0) gl.deleteBuffers(1, &m_impl->gridVbo);
    m_impl->gridVao = m_impl->gridVbo = 0;
    if (m_impl->litProgram != 0) gl.deleteProgram(m_impl->litProgram);
    if (m_impl->skyProgram != 0) gl.deleteProgram(m_impl->skyProgram);
    if (m_impl->skyVao != 0) gl.deleteVertexArrays(1, &m_impl->skyVao);
    m_impl->skyProgram = 0;
    m_impl->skyVao = 0;
    if (m_impl->lineProgram != 0) gl.deleteProgram(m_impl->lineProgram);
    if (m_impl->depthProgram != 0) gl.deleteProgram(m_impl->depthProgram);
    m_impl->litProgram = m_impl->lineProgram = m_impl->depthProgram = 0;
    m_impl->depthModel = m_impl->depthLightViewProj = -1;
    m_impl->initialized = false;
}

bool SceneRenderer::RenderScene(Scene& scene, const Mat4& view, const Mat4& proj, int width,
                                int height, bool drawGrid, RenderStats* outStats,
                                const Vec4* clearColorOverride) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        return vkscene::RenderIntoActiveFrame(m_vk, scene, view, proj, width, height, drawGrid,
                                              outStats, clearColorOverride);
    }
#endif
    if (!m_impl->initialized || width <= 0 || height <= 0) return false;
    GL3& gl = Gl();
    Impl& impl = *m_impl;
    RenderStats stats;

    // Global lighting settings: hot-reload <project>/lighting.json (throttled mtime poll).
    LightingSettings& lighting = LightingSettings::Get();
    lighting.Tick();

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

    // ---- lights (data-plane collection: directional first, then point/spot, capped) ----
    const std::vector<CollectedLight> collected =
        CollectSceneLights(scene, lighting.maxDynamicLights);
    Vec3 lightDirToLight = lighting.sunDirection;
    Vec3 lightColor = lighting.sunColor * lighting.sunIntensity;
    bool hasDirectional = false;
    bool dir0CastShadows = true;
    int dirCount = 0;
    Vec3 dir2Dir{0.0f, 1.0f, 0.0f};
    Vec3 dir2Color{0.0f, 0.0f, 0.0f};
    constexpr int kMaxUploadLights = LightingSettings::kMaxDynamicLights;
    Vec3 pointPos[kMaxUploadLights]{};
    Vec4 pointColorRange[kMaxUploadLights]{};
    Vec4 pointCone[kMaxUploadLights]{};
    Vec4 pointAtt[kMaxUploadLights]{};
    Vec3 pointDir[kMaxUploadLights]{};
    int pointCount = 0;
    for (const CollectedLight& cl : collected) {
        if (cl.type == 0) {
            if (dirCount == 0) {
                lightDirToLight = cl.direction;
                lightColor = cl.color;
                hasDirectional = true;
                dir0CastShadows = cl.castShadows;
            } else if (dirCount == 1) {
                dir2Dir = cl.direction;
                dir2Color = cl.color;
            }
            ++dirCount;
        } else if (pointCount < kMaxUploadLights) {
            pointPos[pointCount] = cl.position;
            pointColorRange[pointCount] =
                Vec4{cl.color.x, cl.color.y, cl.color.z, cl.range};
            pointCone[pointCount] =
                Vec4{static_cast<float>(cl.type), cl.innerCos, cl.outerCos, 0.0f};
            pointAtt[pointCount] = Vec4{cl.attenuationConstant, cl.attenuationLinear,
                                        cl.attenuationQuadratic, cl.specular};
            pointDir[pointCount] = cl.direction;
            ++pointCount;
        }
    }
    // Preset sun override forces the global sun even when the scene has a directional light.
    if (lighting.sunOverride) {
        lightDirToLight = lighting.sunDirection;
        lightColor = lighting.sunColor * lighting.sunIntensity;
        hasDirectional = true;
        dirCount = 1;
    }
    stats.lights = static_cast<int>(collected.size());

    // ---- procedural gradient sky (drawn behind everything before opaque meshes) ----
    // 2D / orthographic cameras must see the camera clearColor, not the 3D sky gradient.
    if (!IsOrthographicProjection(proj) && impl.skyProgram != 0 && width > 0 && height > 0) {
        const Mat4 invView = view.Inverse();
        const Vec3 camRight = invView.TransformDirection(Vec3{1.0f, 0.0f, 0.0f}).Normalized();
        const Vec3 camUp = invView.TransformDirection(Vec3{0.0f, 1.0f, 0.0f}).Normalized();
        const Vec3 camFwd = invView.TransformDirection(Vec3{0.0f, 0.0f, -1.0f}).Normalized();
        float tanHalfFov = 1.0f;
        const float aspect = static_cast<float>(width) / static_cast<float>(std::max(1, height));
        if (std::fabs(proj.m[5]) > 1e-5f) tanHalfFov = 1.0f / std::fabs(proj.m[5]);
        Vec3 horizon{clear.x * 1.35f + 0.03f, clear.y * 1.35f + 0.045f, clear.z * 1.35f + 0.07f};
        Vec3 zenith{clear.x * 0.45f + 0.01f, clear.y * 0.45f + 0.015f, clear.z * 0.45f + 0.04f};
        if (horizon.x + horizon.y + horizon.z < 0.35f) {
            horizon = horizon + Vec3{0.038f, 0.058f, 0.098f};
            zenith = zenith + Vec3{0.012f, 0.020f, 0.055f};
        }
        const Vec3 ground = horizon * 0.45f;
        gl.useProgram(impl.skyProgram);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        gl.uniform3f(impl.sky.camPos, cameraPos.x, cameraPos.y, cameraPos.z);
        gl.uniform1f(impl.sky.aspect, aspect);
        gl.uniform1f(impl.sky.tanHalfFov, tanHalfFov);
        gl.uniform3f(impl.sky.camForward, camFwd.x, camFwd.y, camFwd.z);
        gl.uniform3f(impl.sky.camRight, camRight.x, camRight.y, camRight.z);
        gl.uniform3f(impl.sky.camUp, camUp.x, camUp.y, camUp.z);
        gl.uniform3f(impl.sky.zenith, zenith.x, zenith.y, zenith.z);
        gl.uniform3f(impl.sky.horizon, horizon.x, horizon.y, horizon.z);
        gl.uniform3f(impl.sky.ground, ground.x, ground.y, ground.z);
        gl.uniform3f(impl.sky.sunDir, lightDirToLight.x, lightDirToLight.y, lightDirToLight.z);
        gl.uniform3f(impl.sky.sunColor, std::min(lightColor.x, 1.5f), std::min(lightColor.y, 1.5f),
                    std::min(lightColor.z, 1.5f));
        gl.bindVertexArray(impl.skyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        gl.bindVertexArray(0);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        ++stats.drawCalls;
    }

    // ---- gather visible meshes (frustum culling + material resolution) ----
    std::vector<DrawItem> opaque;
    std::vector<DrawItem> transparent;
    opaque.reserve(64);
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
            DrawItem item;
            item.gpu = gpu;
            item.model = model;
            item.color = meshComp->color;
            if (const MaterialComponent* mat = node->GetComponent<MaterialComponent>()) {
                item.color = Vec4{item.color.x * mat->albedoTint.x, item.color.y * mat->albedoTint.y,
                                  item.color.z * mat->albedoTint.z, item.color.w * mat->albedoTint.w};
                item.emissive = mat->emissive;
                item.metallic = mat->metallic;
                item.roughness = mat->roughness;
                item.uvTiling = mat->tiling;
                item.uvOffset = mat->uvOffset;
                if (!mat->albedoTexture.empty()) {
                    item.textureId = impl.EnsureTexture(mat->albedoTexture);
                }
                if (!mat->materialPath.empty() || !mat->shaderPath.empty()) {
                    item.customIndex = impl.EnsureCustomMaterial(mat->shaderPath, mat->materialPath);
                    if (item.customIndex >= 0 && impl.customPrograms[item.customIndex]->hasMaterial) {
                        const Material& gemat = impl.customPrograms[item.customIndex]->material;
                        if (item.textureId == 0) {
                            for (const char* key : {"albedoTexture", "albedoTex", "texture",
                                                    "albedo"}) {
                                const nlohmann::json* p = gemat.FindParam(key);
                                if (p != nullptr && p->is_string()) {
                                    item.textureId = impl.EnsureTexture(p->get<std::string>());
                                    if (item.textureId != 0) break;
                                }
                            }
                        }
                        const nlohmann::json* tint = gemat.FindParam("albedoTint");
                        if (tint != nullptr && tint->is_array() && tint->size() >= 4) {
                            item.color = Vec4{
                                item.color.x * (*tint)[0].get<float>(),
                                item.color.y * (*tint)[1].get<float>(),
                                item.color.z * (*tint)[2].get<float>(),
                                item.color.w * (*tint)[3].get<float>()};
                        }
                    }
                }
            }
            const Vec3 toCam = node->WorldPosition() - cameraPos;
            item.distSq = toCam.LengthSquared();
            if (item.color.w < 0.999f) {
                transparent.push_back(item);
            } else {
                opaque.push_back(item);
            }
        });
    }

    // ---- directional shadow map pass (depth only) ----
    bool shadowActive = false;
    Mat4 lightViewProj{};
    const int shadowMapSize = lighting.ShadowMapSize();
    if (hasDirectional && lighting.shadowsEnabled && dir0CastShadows && !opaque.empty() &&
        impl.depthProgram != 0 && impl.EnsureShadowTarget(shadowMapSize)) {
        const Vec3 center{0.0f, 0.0f, 0.0f};
        const float extent = 18.0f;
        const Vec3 lightPos = center + lightDirToLight * 40.0f;
        Vec3 up{0.0f, 1.0f, 0.0f};
        if (std::fabs(lightDirToLight.Dot(up)) > 0.98f) up = Vec3{0.0f, 0.0f, 1.0f};
        const Mat4 lightView = Mat4::LookAt(lightPos, center, up);
        const Mat4 lightProj = Mat4::Ortho(-extent, extent, -extent, extent, 0.1f, 102.0f);
        lightViewProj = lightProj * lightView;

        i32 prevFbo = 0;
        i32 prevViewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
        glGetIntegerv(GL_VIEWPORT, prevViewport);
        gl.bindFramebuffer(GL_FRAMEBUFFER, impl.shadowFbo);
        glViewport(0, 0, impl.shadowSize, impl.shadowSize);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);
        glClear(GL_DEPTH_BUFFER_BIT);
        gl.useProgram(impl.depthProgram);
        gl.uniformMatrix4fv(impl.depthLightViewProj, 1, 0, lightViewProj.m);
        for (const DrawItem& item : opaque) {
            gl.uniformMatrix4fv(impl.depthModel, 1, 0, item.model.m);
            gl.bindVertexArray(item.gpu.vao);
            glDrawElements(GL_TRIANGLES, item.gpu.indexCount, GL_UNSIGNED_INT, nullptr);
        }
        glCullFace(GL_BACK);
        gl.bindFramebuffer(GL_FRAMEBUFFER, static_cast<u32>(prevFbo));
        glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
        shadowActive = true;
    }

    // ---- lit / custom-shaded mesh passes ----
    gl.useProgram(impl.litProgram);
    gl.uniformMatrix4fv(impl.lit.viewProj, 1, 0, viewProj.m);
    gl.uniform3f(impl.lit.cameraPos, cameraPos.x, cameraPos.y, cameraPos.z);
    gl.uniform3f(impl.lit.lightDir, lightDirToLight.x, lightDirToLight.y, lightDirToLight.z);
    gl.uniform3f(impl.lit.lightColor, lightColor.x, lightColor.y, lightColor.z);
    gl.uniform1i(impl.lit.dirCount, dirCount);
    gl.uniform3f(impl.lit.dir2Dir, dir2Dir.x, dir2Dir.y, dir2Dir.z);
    gl.uniform3f(impl.lit.dir2Color, dir2Color.x, dir2Color.y, dir2Color.z);
    gl.uniform1i(impl.lit.pointCount, pointCount);
    if (pointCount > 0) {
        float positions[kMaxUploadLights * 3] = {};
        float colors[kMaxUploadLights * 4] = {};
        float cones[kMaxUploadLights * 4] = {};
        float atts[kMaxUploadLights * 4] = {};
        float dirs[kMaxUploadLights * 3] = {};
        for (int i = 0; i < pointCount; ++i) {
            positions[i * 3 + 0] = pointPos[i].x;
            positions[i * 3 + 1] = pointPos[i].y;
            positions[i * 3 + 2] = pointPos[i].z;
            colors[i * 4 + 0] = pointColorRange[i].x;
            colors[i * 4 + 1] = pointColorRange[i].y;
            colors[i * 4 + 2] = pointColorRange[i].z;
            colors[i * 4 + 3] = pointColorRange[i].w;
            cones[i * 4 + 0] = pointCone[i].x;
            cones[i * 4 + 1] = pointCone[i].y;
            cones[i * 4 + 2] = pointCone[i].z;
            cones[i * 4 + 3] = pointCone[i].w;
            atts[i * 4 + 0] = pointAtt[i].x;
            atts[i * 4 + 1] = pointAtt[i].y;
            atts[i * 4 + 2] = pointAtt[i].z;
            atts[i * 4 + 3] = pointAtt[i].w;
            dirs[i * 3 + 0] = pointDir[i].x;
            dirs[i * 3 + 1] = pointDir[i].y;
            dirs[i * 3 + 2] = pointDir[i].z;
        }
        gl.uniform3fv(impl.lit.pointPos, pointCount, positions);
        gl.uniform4fv(impl.lit.pointColorRange, pointCount, colors);
        gl.uniform4fv(impl.lit.pointCone, pointCount, cones);
        gl.uniform4fv(impl.lit.pointAtt, pointCount, atts);
        gl.uniform3fv(impl.lit.pointDir, pointCount, dirs);
    }
    gl.uniform3f(impl.lit.fogColor, fogColor.x, fogColor.y, fogColor.z);
    gl.uniform1f(impl.lit.fogDensity, 0.012f);
    gl.uniform1i(impl.lit.texture, 0);
    gl.uniform1i(impl.lit.shadowMap, 1);
    gl.uniform1i(impl.lit.shadowEnabled, shadowActive ? 1 : 0);
    const float shadowTexel = 1.0f / static_cast<float>(std::max(1, impl.shadowSize));
    gl.uniform2f(impl.lit.shadowTexel, shadowTexel, shadowTexel);
    if (shadowActive) gl.uniformMatrix4fv(impl.lit.lightViewProj, 1, 0, lightViewProj.m);
    // Global lighting settings.
    gl.uniform3f(impl.lit.ambientColor, lighting.ambientColor.x, lighting.ambientColor.y,
                 lighting.ambientColor.z);
    gl.uniform1f(impl.lit.ambientIntensity, lighting.ambientIntensity);
    gl.uniform1f(impl.lit.ambientContribution, 1.0f); // per-light contribution applied in collection
    gl.uniform1f(impl.lit.exposure, lighting.exposure);
    gl.uniform1i(impl.lit.toneMapping, lighting.toneMapping ? 1 : 0);
    gl.uniform1f(impl.lit.shadowStrength, lighting.shadowStrength);
    gl.uniform1f(impl.lit.specularScale, 1.0f);
    if (gl.activeTexture != nullptr) {
        gl.activeTexture(GL_TEXTURE1);
        gl.bindTexture(GL_TEXTURE_2D, shadowActive ? impl.shadowTex : 0);
        gl.activeTexture(GL_TEXTURE0);
        gl.bindTexture(GL_TEXTURE_2D, 0);
    }

    auto drawItem = [&](const DrawItem& item) {
        const Impl::CustomMaterialEntry* custom =
            item.customIndex >= 0 ? impl.customPrograms[item.customIndex].get() : nullptr;
        if (custom != nullptr && custom->valid && custom->program.IsValid()) {
            const u32 program = custom->program.Handle();
            gl.useProgram(program);
            // Standard engine uniforms a custom shader may declare (missing ones are ignored).
            const auto setMat4 = [&](const char* name, const Mat4& m) {
                const i32 loc = gl.getUniformLocation(program, name);
                if (loc >= 0) gl.uniformMatrix4fv(loc, 1, 0, m.m);
            };
            setMat4("uModel", item.model);
            setMat4("uViewProj", viewProj);
            setMat4("uLightViewProj", lightViewProj);
            i32 loc = gl.getUniformLocation(program, "uColor");
            if (loc >= 0) {
                gl.uniform4f(loc, item.color.x, item.color.y, item.color.z, item.color.w);
            }
            loc = gl.getUniformLocation(program, "uCameraPos");
            if (loc >= 0) gl.uniform3f(loc, cameraPos.x, cameraPos.y, cameraPos.z);
            loc = gl.getUniformLocation(program, "uLightDir");
            if (loc >= 0) {
                gl.uniform3f(loc, lightDirToLight.x, lightDirToLight.y, lightDirToLight.z);
            }
            loc = gl.getUniformLocation(program, "uLightColor");
            if (loc >= 0) gl.uniform3f(loc, lightColor.x, lightColor.y, lightColor.z);
            if (item.textureId != 0 && gl.activeTexture != nullptr) {
                gl.activeTexture(GL_TEXTURE0);
                gl.bindTexture(GL_TEXTURE_2D, item.textureId);
            }
            if (custom->hasMaterial) {
                custom->program.ApplyMaterial(custom->material, custom->shader, nullptr);
            }
        } else {
            gl.useProgram(impl.litProgram);
            gl.uniformMatrix4fv(impl.lit.model, 1, 0, item.model.m);
            gl.uniform4f(impl.lit.color, item.color.x, item.color.y, item.color.z, item.color.w);
            gl.uniform1f(impl.lit.emissive, item.emissive);
            gl.uniform2f(impl.lit.uvTiling, item.uvTiling.x, item.uvTiling.y);
            gl.uniform2f(impl.lit.uvOffset, item.uvOffset.x, item.uvOffset.y);
            gl.uniform1f(impl.lit.metallic, item.metallic);
            gl.uniform1f(impl.lit.roughness, item.roughness);
            gl.uniform1i(impl.lit.hasTexture, item.textureId != 0 ? 1 : 0);
            if (gl.activeTexture != nullptr) {
                gl.activeTexture(GL_TEXTURE0);
                gl.bindTexture(GL_TEXTURE_2D, item.textureId);
            }
        }
        gl.bindVertexArray(item.gpu.vao);
        glDrawElements(GL_TRIANGLES, item.gpu.indexCount, GL_UNSIGNED_INT, nullptr);
        ++stats.drawCalls;
        ++stats.meshes;
        stats.triangles += item.gpu.indexCount / 3;
    };

    for (const DrawItem& item : opaque) drawItem(item);

    // Transparent pass: back-to-front, depth writes off.
    if (!transparent.empty()) {
        std::stable_sort(transparent.begin(), transparent.end(),
                         [](const DrawItem& a, const DrawItem& b) { return a.distSq > b.distSq; });
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        for (const DrawItem& item : transparent) drawItem(item);
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    gl.bindVertexArray(0);
    if (gl.activeTexture != nullptr) {
        gl.activeTexture(GL_TEXTURE0);
        gl.bindTexture(GL_TEXTURE_2D, 0);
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

unsigned long long SceneRenderer::RenderToTexture(Scene& scene, const Mat4& view, const Mat4& proj,
                                                  int width, int height, bool drawGrid,
                                                  RenderStats* outStats,
                                                  const Vec4* clearColorOverride) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        return vkscene::RenderToTexture(m_vk, scene, view, proj, width, height, drawGrid, outStats,
                                        clearColorOverride);
    }
#endif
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
    return static_cast<unsigned long long>(m_impl->colorTex);
}

} // namespace ge
