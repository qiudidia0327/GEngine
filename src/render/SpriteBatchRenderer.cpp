#include "render/SpriteBatchRenderer.h"

#include "render/RuntimeTextFont.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/GLHeaders.h"
#include "profiler/Profiler.h"
#include "resource/Resource.h"

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
#include "render/SpriteBatchRendererVk.h"
#include "render/VulkanContext.h"
#endif
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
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
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif

namespace ge {

namespace {

using u32 = unsigned int;
using u8 = unsigned char;
using i32 = int;
using f32 = float;

// Fast path for the common 2D case: a translation-only model (identity rotation/scale) needs
// no 4x4 matrix multiplies for the four corners. Returns false when the model has rotation or
// scale, in which case the caller falls back to Mat4::TransformPoint.
bool TranslationOnlyCorners(const Mat4& model, float hw, float hh, Vec3 out[4]) {
    const float* m = model.m;
    const bool identityLinear =
        m[0] == 1.0f && m[1] == 0.0f && m[2] == 0.0f && m[3] == 0.0f && m[4] == 0.0f &&
        m[5] == 1.0f && m[6] == 0.0f && m[7] == 0.0f && m[8] == 0.0f && m[9] == 0.0f &&
        m[10] == 1.0f && m[11] == 0.0f;
    if (!identityLinear) return false;
    const float tx = m[12];
    const float ty = m[13];
    const float tz = m[14];
    out[0] = Vec3{tx - hw, ty + hh, tz}; // top-left
    out[1] = Vec3{tx + hw, ty + hh, tz}; // top-right
    out[2] = Vec3{tx + hw, ty - hh, tz}; // bottom-right
    out[3] = Vec3{tx - hw, ty - hh, tz}; // bottom-left
    return true;
}

// ---- built-in 5x7 bitmap font (printable ASCII 32..126) -----------------------------------
// Each glyph is 7 rows x 5 columns; '#' = pixel on. Packed into a 16x6 cell atlas (8x8 per
// cell) at Initialize() time, so the runtime needs no font file to draw HUD text.
const char* const kGlyphs[95][7] = {
    {".....", ".....", ".....", ".....", ".....", ".....", "....."}, // 32 space
    {"..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.."}, // !
    {".#.#.", ".#.#.", ".#.#.", ".....", ".....", ".....", "....."}, // "
    {".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#."}, // #
    {"..#..", ".####", "#.#..", ".###.", "..#.#", "####.", "..#.."}, // $
    {"##...", "##..#", "...#.", "..#..", ".#...", "#..##", "...##"}, // %
    {".##..", "#..#.", "#.#..", ".#...", "#.#.#", "#..#.", ".##.#"}, // &
    {"..#..", "..#..", ".#...", ".....", ".....", ".....", "....."}, // '
    {"...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."}, // (
    {".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."}, // )
    {".....", "#.#.#", ".###.", "#####", ".###.", "#.#.#", "....."}, // *
    {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."}, // +
    {".....", ".....", ".....", ".....", "..#..", "..#..", ".#..."}, // ,
    {".....", ".....", ".....", "#####", ".....", ".....", "....."}, // -
    {".....", ".....", ".....", ".....", ".....", ".##..", ".##.."}, // .
    {"....#", "...#.", "...#.", "..#..", ".#...", ".#...", "#...."}, // /
    {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}, // 0
    {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."}, // 1
    {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}, // 2
    {"#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."}, // 3
    {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}, // 4
    {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}, // 5
    {"..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."}, // 6
    {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}, // 7
    {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}, // 8
    {".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."}, // 9
    {".....", "..#..", "..#..", ".....", "..#..", "..#..", "....."}, // :
    {".....", "..#..", "..#..", ".....", "..#..", "..#..", ".#..."}, // ;
    {"...#.", "..#..", ".#...", "#....", ".#...", "..#..", "...#."}, // <
    {".....", ".....", "#####", ".....", "#####", ".....", "....."}, // =
    {".#...", "..#..", "...#.", "....#", "...#.", "..#..", ".#..."}, // >
    {".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.."}, // ?
    {".###.", "#...#", "#.#.#", "#.###", "#.#..", "#...#", ".###."}, // @
    {"..#..", ".#.#.", "#...#", "#...#", "#####", "#...#", "#...#"}, // A
    {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}, // B
    {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}, // C
    {"###..", "#..#.", "#...#", "#...#", "#...#", "#..#.", "###.."}, // D
    {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}, // E
    {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}, // F
    {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}, // G
    {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}, // H
    {".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}, // I
    {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."}, // J
    {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}, // K
    {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}, // L
    {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}, // M
    {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"}, // N
    {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}, // O
    {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}, // P
    {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}, // Q
    {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}, // R
    {".####", "#....", "#....", ".###.", "....#", "....#", "####."}, // S
    {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}, // T
    {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}, // U
    {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}, // V
    {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}, // W
    {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"}, // X
    {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}, // Y
    {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}, // Z
    {".###.", ".#...", ".#...", ".#...", ".#...", ".#...", ".###."}, // [
    {"#....", ".#...", ".#...", "..#..", "...#.", "...#.", "....#"}, // backslash
    {".###.", "...#.", "...#.", "...#.", "...#.", "...#.", ".###."}, // ]
    {"..#..", ".#.#.", "#...#", ".....", ".....", ".....", "....."}, // ^
    {".....", ".....", ".....", ".....", ".....", ".....", "#####"}, // _
    {".#...", "..#..", "...#.", ".....", ".....", ".....", "....."}, // `
    {".....", ".....", ".###.", "....#", ".####", "#...#", ".####"}, // a
    {"#....", "#....", "####.", "#...#", "#...#", "#...#", "####."}, // b
    {".....", ".....", ".###.", "#....", "#....", "#...#", ".###."}, // c
    {"....#", "....#", ".####", "#...#", "#...#", "#...#", ".####"}, // d
    {".....", ".....", ".###.", "#...#", "#####", "#....", ".###."}, // e
    {"..##.", ".#..#", ".#...", "###..", ".#...", ".#...", ".#..."}, // f
    {".....", ".####", "#...#", "#...#", ".####", "....#", ".###."}, // g
    {"#....", "#....", "#.##.", "##..#", "#...#", "#...#", "#...#"}, // h
    {"..#..", ".....", ".##..", "..#..", "..#..", "..#..", ".###."}, // i
    {"...#.", ".....", "..##.", "...#.", "...#.", "#..#.", ".##.."}, // j
    {"#....", "#....", "#..#.", "#.#..", "##...", "#.#..", "#..#."}, // k
    {".##..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}, // l
    {".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#"}, // m
    {".....", ".....", "#.##.", "##..#", "#...#", "#...#", "#...#"}, // n
    {".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."}, // o
    {".....", "####.", "#...#", "#...#", "####.", "#....", "#...."}, // p
    {".....", ".####", "#...#", "#...#", ".####", "....#", "....#"}, // q
    {".....", ".....", "#.##.", "##..#", "#....", "#....", "#...."}, // r
    {".....", ".....", ".####", "#....", ".###.", "....#", "####."}, // s
    {".#...", ".#...", "###..", ".#...", ".#...", ".#..#", "..##."}, // t
    {".....", ".....", "#...#", "#...#", "#...#", "#..##", ".##.#"}, // u
    {".....", ".....", "#...#", "#...#", "#...#", ".#.#.", "..#.."}, // v
    {".....", ".....", "#...#", "#...#", "#.#.#", "#.#.#", ".#.#."}, // w
    {".....", ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#"}, // x
    {".....", "#...#", "#...#", "#...#", ".####", "....#", ".###."}, // y
    {".....", ".....", "#####", "...#.", "..#..", ".#...", "#####"}, // z
    {"...#.", "..#..", "..#..", ".#...", "..#..", "..#..", "...#."}, // {
    {"..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}, // |
    {".#...", "..#..", "..#..", "...#.", "..#..", "..#..", ".#..."}, // }
    {".....", ".....", ".#...", "#.#.#", "...#.", ".....", "....."}, // ~
};

constexpr int kFontCols = 16;
constexpr int kFontRows = 6;
constexpr int kFontCell = 8;
constexpr int kFontAtlasW = kFontCols * kFontCell; // 128
constexpr int kFontAtlasH = kFontRows * kFontCell; // 48

struct GL2 {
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
    void (*genTextures)(i32, u32*) = nullptr;
    void (*bindTexture)(u32, u32) = nullptr;
    void (*texImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void*) = nullptr;
    void (*texSubImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void*) = nullptr;
    void (*texParameteri)(u32, u32, i32) = nullptr;
    void (*deleteTextures)(i32, const u32*) = nullptr;
    void (*blendFuncSeparate)(u32, u32, u32, u32) = nullptr;

    template <typename T>
    static T Load(const char* name) {
        return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
    }

    bool LoadAll() {
        if (loaded) return true;
        loaded = true;
#define GE_LOAD_GL2(field, name) field = Load<decltype(field)>(name)
        GE_LOAD_GL2(createShader, "glCreateShader");
        GE_LOAD_GL2(shaderSource, "glShaderSource");
        GE_LOAD_GL2(compileShader, "glCompileShader");
        GE_LOAD_GL2(getShaderiv, "glGetShaderiv");
        GE_LOAD_GL2(getShaderInfoLog, "glGetShaderInfoLog");
        GE_LOAD_GL2(deleteShader, "glDeleteShader");
        GE_LOAD_GL2(createProgram, "glCreateProgram");
        GE_LOAD_GL2(attachShader, "glAttachShader");
        GE_LOAD_GL2(linkProgram, "glLinkProgram");
        GE_LOAD_GL2(getProgramiv, "glGetProgramiv");
        GE_LOAD_GL2(getProgramInfoLog, "glGetProgramInfoLog");
        GE_LOAD_GL2(deleteProgram, "glDeleteProgram");
        GE_LOAD_GL2(useProgram, "glUseProgram");
        GE_LOAD_GL2(getUniformLocation, "glGetUniformLocation");
        GE_LOAD_GL2(uniform1i, "glUniform1i");
        GE_LOAD_GL2(uniformMatrix4fv, "glUniformMatrix4fv");
        GE_LOAD_GL2(genVertexArrays, "glGenVertexArrays");
        GE_LOAD_GL2(bindVertexArray, "glBindVertexArray");
        GE_LOAD_GL2(deleteVertexArrays, "glDeleteVertexArrays");
        GE_LOAD_GL2(genBuffers, "glGenBuffers");
        GE_LOAD_GL2(bindBuffer, "glBindBuffer");
        GE_LOAD_GL2(bufferData, "glBufferData");
        GE_LOAD_GL2(deleteBuffers, "glDeleteBuffers");
        GE_LOAD_GL2(enableVertexAttribArray, "glEnableVertexAttribArray");
        GE_LOAD_GL2(vertexAttribPointer, "glVertexAttribPointer");
        GE_LOAD_GL2(genTextures, "glGenTextures");
        GE_LOAD_GL2(bindTexture, "glBindTexture");
        GE_LOAD_GL2(texImage2D, "glTexImage2D");
        GE_LOAD_GL2(texSubImage2D, "glTexSubImage2D");
        GE_LOAD_GL2(texParameteri, "glTexParameteri");
        GE_LOAD_GL2(deleteTextures, "glDeleteTextures");
        GE_LOAD_GL2(blendFuncSeparate, "glBlendFuncSeparate");
#undef GE_LOAD_GL2
        return createShader != nullptr && createProgram != nullptr && genVertexArrays != nullptr &&
               genBuffers != nullptr && vertexAttribPointer != nullptr &&
               uniformMatrix4fv != nullptr && texImage2D != nullptr;
    }
};

GL2& Gl2() {
    static GL2 api;
    return api;
}

const char* kSpriteVertexSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform mat4 uViewProj;
out vec2 vUV;
out vec4 vColor;
void main() {
    vUV = aUV;
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kSpriteFragmentSrc = R"(#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTexture;
out vec4 FragColor;
void main() {
    vec4 t = texture(uTexture, vUV);
    FragColor = vec4(t.rgb * vColor.rgb, t.a * vColor.a);
}
)";

struct SpriteVertex {
    float x, y, z;
    float u, v;
    float r, g, b, a;
};

struct GpuTexture {
    u32 id = 0;
    int width = 0;
    int height = 0;
    size_t bytes = 0;
    const void* pixels = nullptr;
    uint64_t ownerId = 0;    // Resource::InstanceId() this GL texture was created for
    uint64_t loadCount = 0;  // Resource::LoadCount() of the last upload (hot-reload token)
    uint64_t lastFrameUsed = 0;
};

} // namespace

struct SpriteBatchRenderer::Impl {
    bool initialized = false;
    u32 program = 0;
    i32 uViewProj = -1;
    i32 uTexture = -1;
    u32 vao = 0;
    u32 vbo = 0;
    size_t vboCapacity = 0;
    u32 whiteTex = 0;
    u32 fontTex = 0;
    u32 cjkTex = 0;
    int cjkWidth = 0;
    int cjkHeight = 0;
    uint64_t cjkVersion = 0;
    std::vector<SpriteVertex> verts;
    Mat4 viewProj;
    u32 currentTex = 0;
    bool currentAdditive = false;
    bool inPass = false;

    void EnsureBlend(bool additive) {
        if (currentAdditive == additive) return;
        Flush();
        currentAdditive = additive;
        GL2& gl = Gl2();
        // Keep destination alpha intact when blending translucent sprites / HUD panels over an
        // opaque frame. Plain glBlendFunc also scales the alpha channel, which makes captured
        // frames (and alpha-aware presentation) turn dark translucent UI into washed-out gray.
        if (gl.blendFuncSeparate != nullptr) {
            if (additive) {
                gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            } else {
                gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                     GL_ONE_MINUS_SRC_ALPHA);
            }
        } else {
            glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        }
    }
    int viewportW = 0;
    int viewportH = 0;
    int drawCalls = 0;
    int sprites = 0;
    uint64_t frameSerial = 0;
    std::unordered_map<const TextureData*, GpuTexture> textures;
    // One-entry cache for the "same texture as last sprite" case (thousands of sprites per batch
    // share an atlas, so this skips a hash lookup per sprite). Reset on Begin/Shutdown.
    const TextureData* cachedTex = nullptr;
    GpuTexture* cachedGpu = nullptr;

    u32 LinkProgram(const char* vsSrc, const char* fsSrc) {
        GL2& gl = Gl2();
        auto compile = [&](u32 type, const char* src) -> u32 {
            const u32 sh = gl.createShader(type);
            if (sh == 0) return 0;
            gl.shaderSource(sh, 1, &src, nullptr);
            gl.compileShader(sh);
            i32 ok = 0;
            gl.getShaderiv(sh, GL_COMPILE_STATUS, &ok);
            if (ok == 0) {
                char log[512] = {};
                gl.getShaderInfoLog(sh, static_cast<i32>(sizeof(log) - 1), nullptr, log);
                GE_ERRORF("render", ErrorCode::Unknown, "SpriteBatch shader compile failed: %s", log);
                gl.deleteShader(sh);
                return 0;
            }
            return sh;
        };
        const u32 vs = compile(GL_VERTEX_SHADER, vsSrc);
        const u32 fs = compile(GL_FRAGMENT_SHADER, fsSrc);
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
        i32 ok = 0;
        gl.getProgramiv(prog, GL_LINK_STATUS, &ok);
        if (ok == 0) {
            char log[512] = {};
            gl.getProgramInfoLog(prog, static_cast<i32>(sizeof(log) - 1), nullptr, log);
            GE_ERRORF("render", ErrorCode::Unknown, "SpriteBatch program link failed: %s", log);
            gl.deleteProgram(prog);
            return 0;
        }
        return prog;
    }

    void BuildWhiteTexture() {
        GL2& gl = Gl2();
        const unsigned char px[4] = {255, 255, 255, 255};
        gl.genTextures(1, &whiteTex);
        gl.bindTexture(GL_TEXTURE_2D, whiteTex);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    void BuildFontAtlas() {
        GL2& gl = Gl2();
        std::vector<unsigned char> atlas(static_cast<size_t>(kFontAtlasW) * kFontAtlasH * 4, 0);
        for (int gi = 0; gi < 95; ++gi) {
            const int cx = (gi % kFontCols) * kFontCell;
            const int cy = (gi / kFontCols) * kFontCell;
            for (int row = 0; row < 7; ++row) {
                const char* line = kGlyphs[gi][row];
                for (int col = 0; col < 5 && line[col] != '\0'; ++col) {
                    if (line[col] != '#') continue;
                    const int px = cx + col;
                    const int py = cy + row;
                    unsigned char* p = &atlas[(static_cast<size_t>(py) * kFontAtlasW + px) * 4];
                    p[0] = 255;
                    p[1] = 255;
                    p[2] = 255;
                    p[3] = 255;
                }
            }
        }
        gl.genTextures(1, &fontTex);
        gl.bindTexture(GL_TEXTURE_2D, fontTex);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kFontAtlasW, kFontAtlasH, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, atlas.data());
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    void EnsureCjkTexture() {
        RuntimeTextFont& font = RuntimeTextFont::Get();
        if (!font.Initialize()) return;
        GL2& gl = Gl2();
        if (cjkTex == 0) {
            gl.genTextures(1, &cjkTex);
            gl.bindTexture(GL_TEXTURE_2D, cjkTex);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, font.Width(), font.Height(), 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, font.Pixels().data());
            cjkWidth = font.Width();
            cjkHeight = font.Height();
        } else if (cjkWidth != font.Width() || cjkHeight != font.Height()) {
            gl.bindTexture(GL_TEXTURE_2D, cjkTex);
            gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, font.Width(), font.Height(), 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, font.Pixels().data());
            cjkWidth = font.Width();
            cjkHeight = font.Height();
        } else if (cjkVersion != font.Version()) {
            gl.bindTexture(GL_TEXTURE_2D, cjkTex);
            gl.texSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cjkWidth, cjkHeight, GL_RGBA,
                             GL_UNSIGNED_BYTE, font.Pixels().data());
        }
        cjkVersion = font.Version();
    }

    void PushVertex(const Vec3& p, float u, float v, const Vec4& c) {
        verts.push_back(SpriteVertex{p.x, p.y, p.z, u, v, c.x, c.y, c.z, c.w});
    }

    // Corners: top-left, top-right, bottom-right, bottom-left (texture v=0 is the top row).
    void AddQuad(const Vec3& tl, const Vec3& tr, const Vec3& br, const Vec3& bl, float u0, float v0,
                 float u1, float v1, const Vec4& c) {
        PushVertex(tl, u0, v0, c);
        PushVertex(bl, u0, v1, c);
        PushVertex(br, u1, v1, c);
        PushVertex(tl, u0, v0, c);
        PushVertex(br, u1, v1, c);
        PushVertex(tr, u1, v0, c);
    }

    void AddHudQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    const Vec4& c) {
        AddQuad(Vec3{x0, y0, 0.0f}, Vec3{x1, y0, 0.0f}, Vec3{x1, y1, 0.0f}, Vec3{x0, y1, 0.0f},
                u0, v0, u1, v1, c);
    }

    void Flush() {
        GE_PROFILE_SCOPE_CAT("sprite.flush", "render");
        if (!initialized || verts.empty()) {
            verts.clear();
            return;
        }
        GL2& gl = Gl2();
        gl.useProgram(program);
        gl.uniformMatrix4fv(uViewProj, 1, 0, viewProj.m);
        gl.uniform1i(uTexture, 0);
        gl.bindTexture(GL_TEXTURE_2D, currentTex != 0 ? currentTex : whiteTex);
        gl.bindVertexArray(vao);
        gl.bindBuffer(GL_ARRAY_BUFFER, vbo);
        const size_t bytes = verts.size() * sizeof(SpriteVertex);
        if (bytes > vboCapacity) {
            vboCapacity = std::max<size_t>(bytes, vboCapacity * 2 + 16384);
            gl.bufferData(GL_ARRAY_BUFFER, static_cast<ptrdiff_t>(vboCapacity), nullptr,
                          GL_DYNAMIC_DRAW);
        }
        gl.bufferData(GL_ARRAY_BUFFER, static_cast<ptrdiff_t>(bytes), verts.data(),
                      GL_DYNAMIC_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<i32>(verts.size()));
        gl.bindVertexArray(0);
        ++drawCalls;
        verts.clear();
    }

    u32 EnsureTexture(const TextureData* tex) {
        if (tex == nullptr || tex->IsPlaceholder() || tex->width <= 0 || tex->height <= 0 ||
            tex->pixels.empty()) {
            return whiteTex;
        }
        if (tex == cachedTex && cachedGpu != nullptr) {
            cachedGpu->lastFrameUsed = frameSerial;
            return cachedGpu->id;
        }
        const size_t bytes = tex->pixels.size();
        auto it = textures.find(tex);
        if (it != textures.end()) {
            GpuTexture& e = it->second;
            if (e.ownerId == tex->InstanceId() && e.loadCount == tex->LoadCount() &&
                e.width == tex->width && e.height == tex->height && e.bytes == bytes) {
                e.lastFrameUsed = frameSerial;
                return e.id;
            }
            // Hot reload (content/size swapped in place) or a different TextureData allocated at
            // a recycled address: re-specify the GL texture (texImage2D accepts a new size).
            GL2& gl = Gl2();
            gl.bindTexture(GL_TEXTURE_2D, e.id);
            gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex->width, tex->height, 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, tex->pixels.data());
            const int sampleFilter = tex->nearestFilter ? GL_NEAREST : GL_LINEAR;
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampleFilter);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampleFilter);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            e.width = tex->width;
            e.height = tex->height;
            e.bytes = bytes;
            e.pixels = tex->pixels.data();
            e.ownerId = tex->InstanceId();
            e.loadCount = tex->LoadCount();
            e.lastFrameUsed = frameSerial;
            cachedTex = tex;
            cachedGpu = &e;
            return e.id;
        }
        GL2& gl = Gl2();
        u32 id = 0;
        gl.genTextures(1, &id);
        gl.bindTexture(GL_TEXTURE_2D, id);
        gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex->width, tex->height, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, tex->pixels.data());
        const int sampleFilter = tex->nearestFilter ? GL_NEAREST : GL_LINEAR;
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampleFilter);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampleFilter);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        auto inserted = textures.emplace(tex, GpuTexture{id, tex->width, tex->height, bytes,
                                                        tex->pixels.data(), tex->InstanceId(),
                                                        tex->LoadCount(), frameSerial});
        cachedTex = tex;
        cachedGpu = &inserted.first->second;
        return id;
    }
};

SpriteBatchRenderer::SpriteBatchRenderer() : m_impl(std::make_unique<Impl>()) {}
SpriteBatchRenderer::~SpriteBatchRenderer() { Shutdown(); }

bool SpriteBatchRenderer::HasBuiltinFont() {
    for (int gi = 0; gi < 95; ++gi) {
        for (int row = 0; row < 7; ++row) {
            if (kGlyphs[gi][row] == nullptr || std::strlen(kGlyphs[gi][row]) != 5) return false;
        }
    }
    return true;
}

bool SpriteBatchRenderer::IsInitialized() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vksprite::IsInitialized(m_vk);
#endif
    return m_impl && m_impl->initialized;
}
int SpriteBatchRenderer::LastDrawCalls() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vksprite::LastDrawCalls(m_vk);
#endif
    return m_impl ? m_impl->drawCalls : 0;
}
int SpriteBatchRenderer::LastSprites() const {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vksprite::LastSprites(m_vk);
#endif
    return m_impl ? m_impl->sprites : 0;
}

bool SpriteBatchRenderer::Initialize() {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vksprite::IsInitialized(m_vk);
    if (m_impl->initialized) return true;
    if (VulkanContext::Get().IsActive()) {
        m_vk = vksprite::Create();
        if (m_vk != nullptr && vksprite::Initialize(m_vk)) return true;
        if (m_vk != nullptr) {
            vksprite::Destroy(m_vk);
            m_vk = nullptr;
        }
        GE_ERROR("render", ErrorCode::GLContextFailed, "Vulkan SpriteBatchRenderer initialization failed");
        return false;
    }
#endif
    if (m_impl->initialized) return true;
    if (SDL_GL_GetCurrentContext() == nullptr) {
        GE_WARN("render", ErrorCode::GLContextFailed,
                "SpriteBatchRenderer requires a current GL context");
        return false;
    }
    if (!Gl2().LoadAll()) {
        GE_ERROR("render", ErrorCode::GLContextFailed,
                 "Failed to load OpenGL functions for the 2D sprite batch");
        return false;
    }
    Impl& d = *m_impl;
    GL2& gl = Gl2();
    d.program = d.LinkProgram(kSpriteVertexSrc, kSpriteFragmentSrc);
    if (d.program == 0) return false;
    d.uViewProj = gl.getUniformLocation(d.program, "uViewProj");
    d.uTexture = gl.getUniformLocation(d.program, "uTexture");

    gl.genVertexArrays(1, &d.vao);
    gl.genBuffers(1, &d.vbo);
    gl.bindVertexArray(d.vao);
    gl.bindBuffer(GL_ARRAY_BUFFER, d.vbo);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, static_cast<i32>(sizeof(SpriteVertex)),
                           reinterpret_cast<const void*>(offsetof(SpriteVertex, x)));
    gl.enableVertexAttribArray(1);
    gl.vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, static_cast<i32>(sizeof(SpriteVertex)),
                           reinterpret_cast<const void*>(offsetof(SpriteVertex, u)));
    gl.enableVertexAttribArray(2);
    gl.vertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, static_cast<i32>(sizeof(SpriteVertex)),
                           reinterpret_cast<const void*>(offsetof(SpriteVertex, r)));
    gl.bindVertexArray(0);

    d.BuildWhiteTexture();
    d.BuildFontAtlas();
    // Pre-reserve the vertex buffer so the first sprites of a scene do not pay vector growth
    // reallocations; clear() in Begin() keeps the capacity for subsequent frames.
    d.verts.reserve(8192);
    d.initialized = true;
    GE_INFO("render", ErrorCode::Ok,
            "SpriteBatchRenderer initialized (OpenGL 3.3 core: sprite batch + HUD text)");
    return true;
}

void SpriteBatchRenderer::Shutdown() {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        // Destroy() already releases every Vulkan resource via State::Shutdown(); calling
        // vksprite::Shutdown() here as well caused a double-destroy of additivePipeline and
        // made windowed/exported exit fast-fail with 0xC0000409.
        vksprite::Destroy(m_vk);
        m_vk = nullptr;
    }
#endif
    if (!m_impl || !m_impl->initialized) return;
    Impl& d = *m_impl;
    if (SDL_GL_GetCurrentContext() != nullptr) {
        GL2& gl = Gl2();
        for (auto& kv : d.textures) {
            if (kv.second.id != 0) gl.deleteTextures(1, &kv.second.id);
        }
        if (d.whiteTex != 0) gl.deleteTextures(1, &d.whiteTex);
        if (d.fontTex != 0) gl.deleteTextures(1, &d.fontTex);
        if (d.cjkTex != 0) gl.deleteTextures(1, &d.cjkTex);
        if (d.vbo != 0) gl.deleteBuffers(1, &d.vbo);
        if (d.vao != 0) gl.deleteVertexArrays(1, &d.vao);
        if (d.program != 0) gl.deleteProgram(d.program);
    }
    d.textures.clear();
    d.cachedTex = nullptr;
    d.cachedGpu = nullptr;
    d.frameSerial = 0;
    d.whiteTex = d.fontTex = d.cjkTex = d.vbo = d.vao = d.program = 0;
    d.cjkWidth = d.cjkHeight = 0;
    d.cjkVersion = 0;
    d.verts.clear();
    d.initialized = false;
}

void SpriteBatchRenderer::Begin(const Mat4& viewProj, int viewportWidth, int viewportHeight,
                                const Vec4& clearColor, bool clear) {
    GE_PROFILE_SCOPE_CAT("sprite.begin", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::Begin(m_vk, viewProj, viewportWidth, viewportHeight, clearColor, clear);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    GL2& gl = Gl2();
    (void)gl;
    d.viewProj = viewProj;
    d.viewportW = viewportWidth;
    d.viewportH = viewportHeight;
    d.currentTex = 0;
    d.verts.clear();
    d.drawCalls = 0;
    d.sprites = 0;
    d.inPass = true;
    ++d.frameSerial;
    d.cachedTex = nullptr;
    d.cachedGpu = nullptr;
    // Evict textures unused for ~4 seconds so previous-scene sprites do not leak GL textures
    // (and recycled TextureData addresses stay rare).
    if (d.textures.size() > 48) {
        for (auto it = d.textures.begin(); it != d.textures.end();) {
            if (it->second.lastFrameUsed + 240 < d.frameSerial) {
                if (it->second.id != 0) gl.deleteTextures(1, &it->second.id);
                it = d.textures.erase(it);
            } else {
                ++it;
            }
        }
    }
    glViewport(0, 0, viewportWidth, viewportHeight);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    if (gl.blendFuncSeparate != nullptr) {
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    d.currentAdditive = false;
    glDepthMask(GL_FALSE);
    if (clear) {
        glClearColor(clearColor.x, clearColor.y, clearColor.z, clearColor.w);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
}

void SpriteBatchRenderer::DrawSprite(const TextureData* tex, const Mat4& model, float width,
                                     float height, const Vec4& color, bool flipX, bool flipY) {
    GE_PROFILE_SCOPE_CAT("sprite.draw", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::DrawSprite(m_vk, tex, model, width, height, color, flipX, flipY);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    if (width <= 0.0f || height <= 0.0f) return;
    d.EnsureBlend(false);
    const u32 texId = d.EnsureTexture(tex);
    if (d.currentTex != texId) {
        d.Flush();
        d.currentTex = texId;
    }
    const float hw = width * 0.5f;
    const float hh = height * 0.5f;
    Vec3 corners[4];
    Vec3 tl, tr, br, bl;
    if (TranslationOnlyCorners(model, hw, hh, corners)) {
        tl = corners[0]; tr = corners[1]; br = corners[2]; bl = corners[3];
    } else {
        tl = model.TransformPoint(Vec3{-hw, hh, 0.0f});
        tr = model.TransformPoint(Vec3{hw, hh, 0.0f});
        br = model.TransformPoint(Vec3{hw, -hh, 0.0f});
        bl = model.TransformPoint(Vec3{-hw, -hh, 0.0f});
    }
    float u0 = 0.0f;
    float u1 = 1.0f;
    float v0 = 0.0f;
    float v1 = 1.0f;
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    d.AddQuad(tl, tr, br, bl, u0, v0, u1, v1, color);
    ++d.sprites;
}

void SpriteBatchRenderer::DrawSpriteUV(const TextureData* tex, const Mat4& model, float width,
                                       float height, const Vec4& color, bool flipX, bool flipY,
                                       float u0, float v0, float u1, float v1) {
    GE_PROFILE_SCOPE_CAT("sprite.draw_uv", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::DrawSpriteUV(m_vk, tex, model, width, height, color, flipX, flipY, u0, v0, u1,
                               v1);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    if (width <= 0.0f || height <= 0.0f) return;
    d.EnsureBlend(false);
    const u32 texId = d.EnsureTexture(tex);
    if (d.currentTex != texId) {
        d.Flush();
        d.currentTex = texId;
    }
    const float hw = width * 0.5f;
    const float hh = height * 0.5f;
    Vec3 corners[4];
    Vec3 tl, tr, br, bl;
    if (TranslationOnlyCorners(model, hw, hh, corners)) {
        tl = corners[0]; tr = corners[1]; br = corners[2]; bl = corners[3];
    } else {
        tl = model.TransformPoint(Vec3{-hw, hh, 0.0f});
        tr = model.TransformPoint(Vec3{hw, hh, 0.0f});
        br = model.TransformPoint(Vec3{hw, -hh, 0.0f});
        bl = model.TransformPoint(Vec3{-hw, -hh, 0.0f});
    }
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    d.AddQuad(tl, tr, br, bl, u0, v0, u1, v1, color);
    ++d.sprites;
}

void SpriteBatchRenderer::DrawWorldSpriteUV(const TextureData* tex, float cx, float cy, float w,
                                            float h, float rotation, const Vec4& color, bool flipX,
                                            bool flipY, float u0, float v0, float u1, float v1,
                                            bool additive) {
    GE_PROFILE_SCOPE_CAT("sprite.draw_world_uv", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        Mat4 model = Mat4::Translation(cx, cy, 0.0f);
        if (rotation != 0.0f) model = model * Mat4::RotationZ(rotation);
        vksprite::DrawSpriteUV(m_vk, tex, model, w, h, color, flipX, flipY, u0, v0, u1, v1,
                               additive);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    if (w <= 0.0f || h <= 0.0f) return;
    d.EnsureBlend(additive);
    const u32 texId = d.EnsureTexture(tex);
    if (d.currentTex != texId) {
        d.Flush();
        d.currentTex = texId;
    }
    const float hw = w * 0.5f;
    const float hh = h * 0.5f;
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    if (rotation == 0.0f) {
        // Axis-aligned fast path (the common case for horde sprites): no trig, no matrix.
        d.AddQuad(Vec3{cx - hw, cy + hh, 0.0f}, Vec3{cx + hw, cy + hh, 0.0f},
                  Vec3{cx + hw, cy - hh, 0.0f}, Vec3{cx - hw, cy - hh, 0.0f}, u0, v0, u1, v1, color);
    } else {
        const float c = std::cos(rotation);
        const float s = std::sin(rotation);
        auto corner = [&](float lx, float ly) -> Vec3 {
            return Vec3{cx + c * lx - s * ly, cy + s * lx + c * ly, 0.0f};
        };
        d.AddQuad(corner(-hw, hh), corner(hw, hh), corner(hw, -hh), corner(-hw, -hh), u0, v0, u1,
                  v1, color);
    }
    ++d.sprites;
}

void SpriteBatchRenderer::BeginHud(int viewportWidth, int viewportHeight) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::BeginHud(m_vk, viewportWidth, viewportHeight);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    GL2& gl = Gl2();
    (void)gl;
    d.Flush();
    d.currentAdditive = false;
    if (gl.blendFuncSeparate != nullptr) {
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    d.viewProj = Mat4::Ortho(0.0f, static_cast<float>(viewportWidth), static_cast<float>(viewportHeight),
                             0.0f, -1.0f, 1.0f);
    d.currentTex = 0;
}

void SpriteBatchRenderer::DrawHudRect(float x, float y, float w, float h, const Vec4& color) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::DrawHudRect(m_vk, x, y, w, h, color);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    if (d.currentTex != d.whiteTex) {
        d.Flush();
        d.currentTex = d.whiteTex;
    }
    d.AddHudQuad(x, y, x + w, y + h, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

void SpriteBatchRenderer::DrawHudLine(float x1, float y1, float x2, float y2, float thickness,
                                      const Vec4& color) {
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::DrawHudLine(m_vk, x1, y1, x2, y2, thickness, color);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1e-4f) || !(thickness > 0.0f)) return;
    Impl& d = *m_impl;
    if (d.currentTex != d.whiteTex) {
        d.Flush();
        d.currentTex = d.whiteTex;
    }
    // Half-width offset perpendicular to the segment; corner order matches AddHudQuad
    // (top-left, top-right, bottom-right, bottom-left in HUD space).
    const float nx = -dy / len * thickness * 0.5f;
    const float ny = dx / len * thickness * 0.5f;
    const Vec3 tl{x1 - nx, y1 - ny, 0.0f};
    const Vec3 tr{x2 - nx, y2 - ny, 0.0f};
    const Vec3 br{x2 + nx, y2 + ny, 0.0f};
    const Vec3 bl{x1 + nx, y1 + ny, 0.0f};
    d.AddQuad(tl, tr, br, bl, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

float SpriteBatchRenderer::DrawHudText(const std::string& text, float x, float y, float pixelHeight,
                                    const Vec4& color) {
    GE_PROFILE_SCOPE_CAT("sprite.hud_text", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) return vksprite::DrawHudText(m_vk, text, x, y, pixelHeight, color);
#endif
    if (!m_impl->initialized) return 0.0f;
    Impl& d = *m_impl;
    const float cell = pixelHeight > 0.0f ? pixelHeight : 24.0f;
    const float scale = cell / static_cast<float>(kFontCell);
    const float advance = 6.0f * scale;
    float penX = x;
    float penY = y;
    float maxWidth = 0.0f;
    u32 boundTex = 0;
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char raw = static_cast<unsigned char>(text[i]);
        if (raw == '\n') {
            penX = x;
            penY += cell * 1.25f;
            ++i;
            continue;
        }

        uint32_t cp = raw;
        size_t charLen = 1;
        if (raw >= 0x80) {
            if ((raw & 0xE0) == 0xC0) charLen = 2;
            else if ((raw & 0xF0) == 0xE0) charLen = 3;
            else if ((raw & 0xF8) == 0xF0) charLen = 4;
            cp = 0;
            for (size_t k = 0; k < charLen && i + k < text.size(); ++k) {
                const unsigned char b = static_cast<unsigned char>(text[i + k]);
                cp = (cp << 8) | b;
            }
            // Decode the UTF-8 sequence properly.
            cp = raw & (charLen == 2 ? 0x1F : charLen == 3 ? 0x0F : 0x07);
            for (size_t k = 1; k < charLen && i + k < text.size(); ++k) {
                cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
            }
        }
        i += charLen;

        if (cp < 128) {
            const unsigned char ch = cp < 32 || cp > 126 ? '?' : static_cast<unsigned char>(cp);
            if (boundTex != d.fontTex) {
                d.Flush();
                d.currentTex = d.fontTex;
                boundTex = d.fontTex;
            }
            const int idx = static_cast<int>(ch) - 32;
            const float u0 = (idx % kFontCols) * static_cast<float>(kFontCell) / kFontAtlasW;
            const float v0 = (idx / kFontCols) * static_cast<float>(kFontCell) / kFontAtlasH;
            const float u1 = u0 + static_cast<float>(kFontCell) / kFontAtlasW;
            const float v1 = v0 + static_cast<float>(kFontCell) / kFontAtlasH;
            d.AddHudQuad(penX, penY, penX + cell, penY + cell, u0, v0, u1, v1, color);
            penX += advance;
        } else {
            RuntimeTextFont& font = RuntimeTextFont::Get();
            const RuntimeGlyph& glyph = font.GetGlyph(cp, cell);
            if (glyph.valid && glyph.w > 0.0f && glyph.h > 0.0f) {
                d.EnsureCjkTexture();
                if (boundTex != d.cjkTex) {
                    d.Flush();
                    d.currentTex = d.cjkTex;
                    boundTex = d.cjkTex;
                }
                d.AddHudQuad(penX + glyph.x, penY + glyph.y,
                             penX + glyph.x + glyph.w, penY + glyph.y + glyph.h,
                             glyph.u0, glyph.v0, glyph.u1, glyph.v1, color);
            }
            penX += glyph.advance > 0.0f ? glyph.advance : cell;
        }
        maxWidth = std::max(maxWidth, penX - x);
    }
    return maxWidth;
}

void SpriteBatchRenderer::End() {
    GE_PROFILE_SCOPE_CAT("sprite.end", "render");
#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    if (m_vk != nullptr) {
        vksprite::End(m_vk);
        return;
    }
#endif
    if (!m_impl->initialized) return;
    Impl& d = *m_impl;
    d.Flush();
    d.inPass = false;
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

} // namespace ge