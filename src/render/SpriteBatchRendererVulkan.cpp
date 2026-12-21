#include "render/SpriteBatchRendererVk.h"

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "render/RuntimeTextFont.h"
#include "render/VulkanContext.h"
#include "render/vulkan/SpirvShaders.h"
#include "resource/Resource.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace ge::vksprite {

namespace {

// ---- built-in 5x7 bitmap font (printable ASCII 32..126) -----------------------------------
// Kept in sync with the OpenGL backend (SpriteBatchRenderer.cpp): each glyph is 7 rows x 5
// columns of '#'/' .' pixels, packed into a 16x6 atlas of 8x8 cells (128x48 RGBA8).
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

struct SpriteVertex {
    float x, y, z;
    float u, v;
    float r, g, b, a;
};
static_assert(sizeof(SpriteVertex) == 36, "SpriteVertex must be tightly packed");

struct SpritePush {
    float viewProj[16]; // Vulkan clip space (Y flipped)
};
static_assert(sizeof(SpritePush) == 64, "SpritePush size");

// Same clip-space remap as the SceneRenderer Vulkan backend (Y flip; GL depth -> 0..1).
Mat4 ToVkClip(const Mat4& m) {
    Mat4 s = Mat4::Zero();
    s.m[0] = 1.0f;
    s.m[5] = -1.0f;
    s.m[10] = 0.5f;
    s.m[14] = 0.5f;
    s.m[15] = 1.0f;
    return s * m;
}

struct GpuTexture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    int width = 0;
    int height = 0;
    size_t bytes = 0;
    const void* pixels = nullptr;
    uint64_t ownerId = 0;    // Resource::InstanceId() of the TextureData this entry was made for
    uint64_t loadCount = 0;  // Resource::LoadCount() of the last upload (hot-reload token)
    uint64_t lastFrameUsed = 0;
};

struct RetiredBuffer {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

} // namespace

struct State {
    bool initialized = false;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipeline additivePipeline = VK_NULL_HANDLE;
    VkShaderModule vs = VK_NULL_HANDLE;
    VkShaderModule fs = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;

    VkImage whiteImage = VK_NULL_HANDLE;
    VkDeviceMemory whiteMem = VK_NULL_HANDLE;
    VkImageView whiteView = VK_NULL_HANDLE;
    VkDescriptorSet whiteSet = VK_NULL_HANDLE;
    VkImage fontImage = VK_NULL_HANDLE;
    VkDeviceMemory fontMem = VK_NULL_HANDLE;
    VkImageView fontView = VK_NULL_HANDLE;
    VkDescriptorSet fontSet = VK_NULL_HANDLE;
    VkImage cjkImage = VK_NULL_HANDLE;
    VkDeviceMemory cjkMem = VK_NULL_HANDLE;
    VkImageView cjkView = VK_NULL_HANDLE;
    VkDescriptorSet cjkSet = VK_NULL_HANDLE;
    int cjkWidth = 0;
    int cjkHeight = 0;
    uint64_t cjkVersion = 0;

    VkBuffer vbo = VK_NULL_HANDLE;
    VkDeviceMemory vboMem = VK_NULL_HANDLE;
    void* vboMapped = nullptr;
    size_t vboCapacityBytes = 0;
    size_t frameOffsetVerts = 0; // append offset inside the host-visible vertex buffer

    std::vector<SpriteVertex> verts;
    Mat4 viewProj;
    Mat4 vkViewProj;
    VkDescriptorSet currentSet = VK_NULL_HANDLE;
    bool currentAdditive = false;
    bool inPass = false;
    int viewportW = 0;
    int viewportH = 0;
    int drawCalls = 0;
    int sprites = 0;
    uint64_t frameSerial = 0;
    std::unordered_map<const TextureData*, GpuTexture> textures;
    // Resources replaced mid-frame: earlier draws recorded in the current command buffer may
    // still reference them, so they are only released at shutdown.
    std::vector<GpuTexture> retiredTextures;
    std::vector<RetiredBuffer> retiredBuffers;

    vk::Api& api() const { return vk::GetApi(); }

    void EnsureBlend(bool additive) {
        if (currentAdditive == additive) return;
        Flush();
        currentAdditive = additive;
    }

    VkDescriptorSet AllocateSet(VkImageView view) const {
        vk::Api& a = api();
        VkDevice dev = VulkanContext::Get().GetDevice();
        VkDescriptorSetLayout layouts[1] = {setLayout};
        VkDescriptorSetAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        ai.descriptorPool = descPool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = layouts;
        VkDescriptorSet set = VK_NULL_HANDLE;
        if (a.AllocateDescriptorSets(dev, &ai, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
        VkDescriptorImageInfo img{};
        img.sampler = sampler;
        img.imageView = view;
        img.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet w{};
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = 0;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = &img;
        a.UpdateDescriptorSets(dev, 1, &w, 0, nullptr);
        return set;
    }

    // Uploads RGBA8 pixels into a freshly created sampled image + view + descriptor set.
    bool CreateTextureImage(int width, int height, const void* pixels, VkImage& outImage,
                            VkDeviceMemory& outMem, VkImageView& outView,
                            VkDescriptorSet& outSet) const {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (!ctx.CreateImage2D(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                               VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                               outImage, outMem)) {
            return false;
        }
        if (!ctx.UploadTextureImage(outImage, static_cast<uint32_t>(width),
                                    static_cast<uint32_t>(height), pixels,
                                    VK_IMAGE_LAYOUT_UNDEFINED)) {
            ctx.DestroyImage(outImage, outMem);
            outImage = VK_NULL_HANDLE;
            outMem = VK_NULL_HANDLE;
            return false;
        }
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = outImage;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_R8G8B8A8_UNORM;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        if (a.CreateImageView(dev, &vi, nullptr, &outView) != VK_SUCCESS) {
            ctx.DestroyImage(outImage, outMem);
            outImage = VK_NULL_HANDLE;
            outMem = VK_NULL_HANDLE;
            return false;
        }
        outSet = AllocateSet(outView);
        if (outSet == VK_NULL_HANDLE) {
            a.DestroyImageView(dev, outView, nullptr);
            outView = VK_NULL_HANDLE;
            ctx.DestroyImage(outImage, outMem);
            outImage = VK_NULL_HANDLE;
            outMem = VK_NULL_HANDLE;
            return false;
        }
        return true;
    }

    bool EnsureCjkTexture() {
        RuntimeTextFont& font = RuntimeTextFont::Get();
        if (!font.Initialize()) return false;
        VulkanContext& ctx = VulkanContext::Get();
        const int w = font.Width();
        const int h = font.Height();
        if (cjkImage == VK_NULL_HANDLE || cjkWidth != w || cjkHeight != h) {
            if (cjkImage != VK_NULL_HANDLE) {
                GpuTexture old;
                old.image = cjkImage;
                old.mem = cjkMem;
                old.view = cjkView;
                old.set = cjkSet;
                retiredTextures.push_back(old);
            }
            cjkImage = VK_NULL_HANDLE;
            cjkMem = VK_NULL_HANDLE;
            cjkView = VK_NULL_HANDLE;
            cjkSet = VK_NULL_HANDLE;
            if (!CreateTextureImage(w, h, font.Pixels().data(), cjkImage, cjkMem, cjkView,
                                    cjkSet)) {
                return false;
            }
            cjkWidth = w;
            cjkHeight = h;
        } else if (cjkVersion != font.Version()) {
            ctx.UploadTextureImage(cjkImage, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                                   font.Pixels().data(),
                                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        cjkVersion = font.Version();
        return cjkSet != VK_NULL_HANDLE;
    }

    bool EnsureVbo(size_t needBytes) {
        if (needBytes <= vboCapacityBytes && vbo != VK_NULL_HANDLE) return true;
        VulkanContext& ctx = VulkanContext::Get();
        if (ctx.GetDevice() == VK_NULL_HANDLE) return false;
        size_t newCap = std::max<size_t>(needBytes, std::max<size_t>(64 * 1024, vboCapacityBytes * 2));
        VkBuffer newBuf = VK_NULL_HANDLE;
        VkDeviceMemory newMem = VK_NULL_HANDLE;
        void* newMapped = nullptr;
        if (!ctx.CreateMappedBuffer(newCap, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, newBuf, newMem,
                                    &newMapped)) {
            return false;
        }
        // The old buffer may already be referenced by draws recorded earlier in the current
        // command buffer (the frame is not submitted yet, so DeviceWaitIdle does NOT make it
        // safe to destroy). Retire it until shutdown instead; already-flushed batches keep
        // pointing at the old buffer and new flushes use the new one.
        if (vbo != VK_NULL_HANDLE) {
            retiredBuffers.push_back(RetiredBuffer{vbo, vboMem, vboMapped});
        }
        vbo = newBuf;
        vboMem = newMem;
        vboMapped = newMapped;
        vboCapacityBytes = newCap;
        return true;
    }

    void BuildFontAtlas() {
        VulkanContext& ctx = VulkanContext::Get();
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
        CreateTextureImage(kFontAtlasW, kFontAtlasH, atlas.data(), fontImage, fontMem, fontView,
                           fontSet);
        (void)ctx;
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
        if (!initialized) {
            verts.clear();
            return;
        }
        if (verts.empty()) return;
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        if (!ctx.IsActive() || !ctx.IsInFrame() || vk::GetApi().CmdDraw == nullptr) {
            verts.clear();
            return;
        }
        VkCommandBuffer cmd = ctx.GetCommandBuffer();
        if (!ctx.IsInMainPass()) {
            if (!ctx.BeginMainPass()) {
                verts.clear();
                return;
            }
        }
        if (!EnsureVbo((frameOffsetVerts + verts.size()) * sizeof(SpriteVertex))) {
            verts.clear();
            return;
        }
        const size_t count = verts.size();
        std::memcpy(static_cast<char*>(vboMapped) + frameOffsetVerts * sizeof(SpriteVertex),
                    verts.data(), count * sizeof(SpriteVertex));

        // Viewport / scissor for the 2D pass (pixels; Y down matches the HUD ortho after flip).
        const uint32_t ew = static_cast<uint32_t>(ctx.Width());
        const uint32_t eh = static_cast<uint32_t>(ctx.Height());
        float vw = viewportW > 0 ? static_cast<float>(viewportW) : static_cast<float>(ew);
        float vh = viewportH > 0 ? static_cast<float>(viewportH) : static_cast<float>(eh);
        VkViewport vp{0.0f, 0.0f, std::min(vw, static_cast<float>(ew)),
                      std::min(vh, static_cast<float>(eh)), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {static_cast<uint32_t>(vp.width), static_cast<uint32_t>(vp.height)}};
        a.CmdSetViewport(cmd, 0, 1, &vp);
        a.CmdSetScissor(cmd, 0, 1, &sc);

        a.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          currentAdditive && additivePipeline != VK_NULL_HANDLE ? additivePipeline
                                                                                 : pipeline);
        SpritePush push{};
        std::memcpy(push.viewProj, vkViewProj.m, sizeof(push.viewProj));
        a.CmdPushConstants(cmd, pipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);
        VkDescriptorSet set = currentSet != VK_NULL_HANDLE ? currentSet : whiteSet;
        a.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeLayout, 0, 1, &set, 0,
                                nullptr);
        const VkDeviceSize zeroOffset = 0;
        a.CmdBindVertexBuffers(cmd, 0, 1, &vbo, &zeroOffset);
        a.CmdDraw(cmd, static_cast<uint32_t>(count), 1, static_cast<uint32_t>(frameOffsetVerts), 0);
        frameOffsetVerts += count;
        ++drawCalls;
        verts.clear();
    }

    VkDescriptorSet EnsureTexture(const TextureData* tex) {
        if (tex == nullptr || tex->IsPlaceholder() || tex->width <= 0 || tex->height <= 0 ||
            tex->pixels.empty()) {
            return whiteSet;
        }
        const size_t bytes = tex->pixels.size();
        auto it = textures.find(tex);
        if (it != textures.end()) {
            GpuTexture& e = it->second;
            if (e.ownerId == tex->InstanceId() && e.loadCount == tex->LoadCount() &&
                e.width == tex->width && e.height == tex->height && e.bytes == bytes) {
                e.lastFrameUsed = frameSerial;
                return e.set;
            }
            if (e.ownerId == tex->InstanceId() && e.width == tex->width &&
                e.height == tex->height) {
                // Hot reload (in-place content swap): re-upload into the existing VkImage.
                VulkanContext::Get().UploadTextureImage(
                    e.image, static_cast<uint32_t>(tex->width), static_cast<uint32_t>(tex->height),
                    tex->pixels.data(), VK_IMAGE_LAYOUT_UNDEFINED);
                e.bytes = bytes;
                e.loadCount = tex->LoadCount();
                e.lastFrameUsed = frameSerial;
                return e.set;
            }
            // Recycled key address (different TextureData) or hot-reloaded to a new resolution:
            // the old image/view/set cannot be reused or destroyed right now because draws
            // recorded earlier in this frame's command buffer may still reference them.
            retiredTextures.push_back(e);
            textures.erase(it);
        }
        GpuTexture e;
        if (!CreateTextureImage(tex->width, tex->height, tex->pixels.data(), e.image, e.mem,
                                e.view, e.set)) {
            return whiteSet;
        }
        e.width = tex->width;
        e.height = tex->height;
        e.bytes = bytes;
        e.pixels = tex->pixels.data();
        e.ownerId = tex->InstanceId();
        e.loadCount = tex->LoadCount();
        e.lastFrameUsed = frameSerial;
        textures.emplace(tex, e);
        return e.set;
    }

    bool Initialize() {
        if (initialized) return true;
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (!ctx.IsActive() || dev == VK_NULL_HANDLE || ctx.GetRenderPass() == VK_NULL_HANDLE) {
            return false;
        }

        VkDescriptorSetLayoutBinding b{};
        b.binding = 0;
        b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b.descriptorCount = 1;
        b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo slci{};
        slci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        slci.bindingCount = 1;
        slci.pBindings = &b;
        if (a.CreateDescriptorSetLayout(dev, &slci, nullptr, &setLayout) != VK_SUCCESS) return false;

        VkDescriptorPoolSize size{};
        size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        size.descriptorCount = 512;
        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        dpci.maxSets = 512;
        dpci.poolSizeCount = 1;
        dpci.pPoolSizes = &size;
        if (a.CreateDescriptorPool(dev, &dpci, nullptr, &descPool) != VK_SUCCESS) return false;

        sampler = ctx.CreateSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        if (sampler == VK_NULL_HANDLE) return false;

        vs = ctx.CreateShaderModule(vkshader::kSpriteVertSpv, vkshader::kSpriteVertSpvWords);
        fs = ctx.CreateShaderModule(vkshader::kSpriteFragSpv, vkshader::kSpriteFragSpvWords);
        if (vs == VK_NULL_HANDLE || fs == VK_NULL_HANDLE) {
            GE_ERROR("vulkan", ErrorCode::ShaderCompileFailed,
                     "Failed to create Vulkan shader modules for SpriteBatchRenderer");
            return false;
        }

        VkPushConstantRange r{};
        r.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        r.offset = 0;
        r.size = sizeof(SpritePush);
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &setLayout;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &r;
        if (a.CreatePipelineLayout(dev, &plci, nullptr, &pipeLayout) != VK_SUCCESS) return false;

        // Graphics pipeline (2D sprites: alpha blend, no depth test/write, no culling).
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        stages[1].pName = "main";

        VkVertexInputBindingDescription binding{};
        binding.binding = 0;
        binding.stride = static_cast<uint32_t>(sizeof(SpriteVertex));
        binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription attrs[3]{};
        attrs[0].location = 0;
        attrs[0].binding = 0;
        attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
        attrs[0].offset = static_cast<uint32_t>(offsetof(SpriteVertex, x));
        attrs[1].location = 1;
        attrs[1].binding = 0;
        attrs[1].format = VK_FORMAT_R32G32_SFLOAT;
        attrs[1].offset = static_cast<uint32_t>(offsetof(SpriteVertex, u));
        attrs[2].location = 2;
        attrs[2].binding = 0;
        attrs[2].format = VK_FORMAT_R32G32B32A32_SFLOAT;
        attrs[2].offset = static_cast<uint32_t>(offsetof(SpriteVertex, r));
        VkPipelineVertexInputStateCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = 3;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{};
        ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        ia.primitiveRestartEnable = VK_FALSE;

        VkPipelineViewportStateCreateInfo vps{};
        vps.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        vps.viewportCount = 1;
        vps.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{};
        rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rs.depthClampEnable = VK_FALSE;
        rs.rasterizerDiscardEnable = VK_FALSE;
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
        rs.depthBiasEnable = VK_FALSE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{};
        ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        ms.sampleShadingEnable = VK_FALSE;

        VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        ds.depthTestEnable = VK_FALSE;
        ds.depthWriteEnable = VK_FALSE;
        ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
        ds.depthBoundsTestEnable = VK_FALSE;
        ds.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState cba{};
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.alphaBlendOp = VK_BLEND_OP_ADD;
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                             VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        cb.logicOpEnable = VK_FALSE;
        cb.attachmentCount = 1;
        cb.pAttachments = &cba;

        VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynci{};
        dynci.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynci.dynamicStateCount = 2;
        dynci.pDynamicStates = dyn;

        VkGraphicsPipelineCreateInfo pci{};
        pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pci.stageCount = 2;
        pci.pStages = stages;
        pci.pVertexInputState = &vi;
        pci.pInputAssemblyState = &ia;
        pci.pViewportState = &vps;
        pci.pRasterizationState = &rs;
        pci.pMultisampleState = &ms;
        pci.pDepthStencilState = &ds;
        pci.pColorBlendState = &cb;
        pci.pDynamicState = &dynci;
        pci.layout = pipeLayout;
        pci.renderPass = ctx.GetRenderPass();
        pci.subpass = 0;
        pci.basePipelineHandle = VK_NULL_HANDLE;
        pci.basePipelineIndex = -1;
        if (a.CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, nullptr, &pipeline) !=
            VK_SUCCESS) {
            GE_ERROR("vulkan", ErrorCode::ShaderCompileFailed,
                     "SpriteBatchRenderer Vulkan pipeline creation failed");
            return false;
        }

        // Additive particle pipeline: src*1 + dst*1 for both RGB and alpha.
        VkPipelineColorBlendAttachmentState additiveCba = cba;
        additiveCba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        additiveCba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        additiveCba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        additiveCba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        VkPipelineColorBlendStateCreateInfo additiveCb = cb;
        additiveCb.pAttachments = &additiveCba;
        VkGraphicsPipelineCreateInfo additivePci = pci;
        additivePci.pColorBlendState = &additiveCb;
        if (a.CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &additivePci, nullptr,
                                      &additivePipeline) != VK_SUCCESS) {
            GE_WARN("vulkan", ErrorCode::ShaderCompileFailed,
                    "Additive SpriteBatch pipeline unavailable; particles use normal blending");
            additivePipeline = VK_NULL_HANDLE;
        }

        // 1x1 white texture.
        const unsigned char white[4] = {255, 255, 255, 255};
        if (!CreateTextureImage(1, 1, white, whiteImage, whiteMem, whiteView, whiteSet)) return false;
        // Font atlas.
        BuildFontAtlas();
        if (fontSet == VK_NULL_HANDLE) {
            GE_WARN("vulkan", ErrorCode::Unknown, "SpriteBatch font atlas unavailable; HUD text disabled");
        }

        initialized = true;
        GE_INFO("render", ErrorCode::Ok,
                "SpriteBatchRenderer initialized (Vulkan: sprite batch + HUD text)");
        return true;
    }

    void Shutdown() {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        const bool alive = ctx.IsActive() && dev != VK_NULL_HANDLE;
        if (alive) {
            a.DeviceWaitIdle(dev);
            for (auto& kv : textures) {
                GpuTexture& t = kv.second;
                if (t.set != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    a.FreeDescriptorSets(dev, descPool, 1, &t.set);
                }
                if (t.view != VK_NULL_HANDLE) a.DestroyImageView(dev, t.view, nullptr);
                ctx.DestroyImage(t.image, t.mem);
            }
            for (auto& t : retiredTextures) {
                if (t.set != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    a.FreeDescriptorSets(dev, descPool, 1, &t.set);
                }
                if (t.view != VK_NULL_HANDLE) a.DestroyImageView(dev, t.view, nullptr);
                ctx.DestroyImage(t.image, t.mem);
            }
            retiredTextures.clear();
            for (auto& b : retiredBuffers) {
                if (b.mapped != nullptr && b.mem != VK_NULL_HANDLE) a.UnmapMemory(dev, b.mem);
                ctx.DestroyBuffer(b.buf, b.mem);
            }
            retiredBuffers.clear();
            if (whiteView != VK_NULL_HANDLE) a.DestroyImageView(dev, whiteView, nullptr);
            ctx.DestroyImage(whiteImage, whiteMem);
            if (fontView != VK_NULL_HANDLE) a.DestroyImageView(dev, fontView, nullptr);
            ctx.DestroyImage(fontImage, fontMem);
            if (cjkView != VK_NULL_HANDLE) a.DestroyImageView(dev, cjkView, nullptr);
            ctx.DestroyImage(cjkImage, cjkMem);
            if (vboMapped != nullptr && vboMem != VK_NULL_HANDLE) a.UnmapMemory(dev, vboMem);
            ctx.DestroyBuffer(vbo, vboMem);
            if (pipeline != VK_NULL_HANDLE) a.DestroyPipeline(dev, pipeline, nullptr);
            if (additivePipeline != VK_NULL_HANDLE) a.DestroyPipeline(dev, additivePipeline, nullptr);
            if (pipeLayout != VK_NULL_HANDLE) a.DestroyPipelineLayout(dev, pipeLayout, nullptr);
            if (vs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, vs, nullptr);
            if (fs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, fs, nullptr);
            if (descPool != VK_NULL_HANDLE) a.DestroyDescriptorPool(dev, descPool, nullptr);
            if (setLayout != VK_NULL_HANDLE) a.DestroyDescriptorSetLayout(dev, setLayout, nullptr);
            if (sampler != VK_NULL_HANDLE) a.DestroySampler(dev, sampler, nullptr);
        }
        textures.clear();
        retiredTextures.clear();
        retiredBuffers.clear();
        frameSerial = 0;
        whiteImage = VK_NULL_HANDLE;
        whiteMem = VK_NULL_HANDLE;
        whiteView = VK_NULL_HANDLE;
        whiteSet = VK_NULL_HANDLE;
        fontImage = VK_NULL_HANDLE;
        fontMem = VK_NULL_HANDLE;
        fontView = VK_NULL_HANDLE;
        fontSet = VK_NULL_HANDLE;
        cjkImage = VK_NULL_HANDLE;
        cjkMem = VK_NULL_HANDLE;
        cjkView = VK_NULL_HANDLE;
        cjkSet = VK_NULL_HANDLE;
        cjkWidth = cjkHeight = 0;
        cjkVersion = 0;
        vbo = VK_NULL_HANDLE;
        vboMem = VK_NULL_HANDLE;
        vboMapped = nullptr;
        vboCapacityBytes = 0;
        frameOffsetVerts = 0;
        pipeline = VK_NULL_HANDLE;
        additivePipeline = VK_NULL_HANDLE;
        pipeLayout = VK_NULL_HANDLE;
        vs = VK_NULL_HANDLE;
        fs = VK_NULL_HANDLE;
        descPool = VK_NULL_HANDLE;
        setLayout = VK_NULL_HANDLE;
        sampler = VK_NULL_HANDLE;
        verts.clear();
        currentSet = VK_NULL_HANDLE;
        currentAdditive = false;
        inPass = false;
        drawCalls = 0;
        sprites = 0;
        initialized = false;
    }
};

// ---- public API ---------------------------------------------------------------------------

void* Create() { return new State(); }

void Destroy(void* state) {
    State* s = static_cast<State*>(state);
    if (s == nullptr) return;
    s->Shutdown();
    delete s;
}

bool Initialize(void* state) {
    State* s = static_cast<State*>(state);
    return s != nullptr && s->Initialize();
}

void Shutdown(void* state) {
    State* s = static_cast<State*>(state);
    if (s != nullptr) s->Shutdown();
}

bool IsInitialized(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr && s->initialized;
}

void Begin(void* state, const Mat4& viewProj, int viewportWidth, int viewportHeight,
           const Vec4& clearColor, bool clear) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    (void)clearColor;
    // The main render pass has already been cleared with the frame clear color (SceneModule
    // passes the same color into VulkanContext::BeginFrame), so no explicit clear is needed.
    (void)clear;
    s->viewProj = viewProj;
    s->vkViewProj = ToVkClip(viewProj);
    s->viewportW = viewportWidth;
    s->viewportH = viewportHeight;
    s->currentSet = VK_NULL_HANDLE;
    s->verts.clear();
    s->frameOffsetVerts = 0;
    s->drawCalls = 0;
    s->sprites = 0;
    s->inPass = true;
    ++s->frameSerial;
    // Evict textures that have not been drawn for ~4 seconds (e.g. left over from a previous
    // scene): otherwise their VkImage + descriptor sets leak and exhaust the descriptor pool.
    // Safe here: the previous frame has completed (BeginFrame waited on the in-flight fence)
    // and nothing in the current command buffer references these entries yet.
    if (s->textures.size() > 48) {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = vk::GetApi();
        VkDevice dev = ctx.GetDevice();
        for (auto it = s->textures.begin(); it != s->textures.end();) {
            GpuTexture& t = it->second;
            if (t.lastFrameUsed + 240 < s->frameSerial) {
                if (t.set != VK_NULL_HANDLE && s->descPool != VK_NULL_HANDLE) {
                    a.FreeDescriptorSets(dev, s->descPool, 1, &t.set);
                }
                if (t.view != VK_NULL_HANDLE) a.DestroyImageView(dev, t.view, nullptr);
                ctx.DestroyImage(t.image, t.mem);
                it = s->textures.erase(it);
            } else {
                ++it;
            }
        }
    }
}

void DrawSprite(void* state, const TextureData* tex, const Mat4& model, float width, float height,
                const Vec4& color, bool flipX, bool flipY, bool additive) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    if (width <= 0.0f || height <= 0.0f) return;
    s->EnsureBlend(additive);
    const VkDescriptorSet set = s->EnsureTexture(tex);
    if (s->currentSet != set) {
        s->Flush();
        s->currentSet = set;
    }
    const float hw = width * 0.5f;
    const float hh = height * 0.5f;
    const Vec3 tl = model.TransformPoint(Vec3{-hw, hh, 0.0f});
    const Vec3 tr = model.TransformPoint(Vec3{hw, hh, 0.0f});
    const Vec3 br = model.TransformPoint(Vec3{hw, -hh, 0.0f});
    const Vec3 bl = model.TransformPoint(Vec3{-hw, -hh, 0.0f});
    float u0 = 0.0f;
    float u1 = 1.0f;
    float v0 = 0.0f;
    float v1 = 1.0f;
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    s->AddQuad(tl, tr, br, bl, u0, v0, u1, v1, color);
    ++s->sprites;
}

void DrawSpriteUV(void* state, const TextureData* tex, const Mat4& model, float width,
                  float height, const Vec4& color, bool flipX, bool flipY, float inU0, float inV0,
                  float inU1, float inV1, bool additive) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    if (width <= 0.0f || height <= 0.0f) return;
    s->EnsureBlend(additive);
    const VkDescriptorSet set = s->EnsureTexture(tex);
    if (s->currentSet != set) {
        s->Flush();
        s->currentSet = set;
    }
    const float hw = width * 0.5f;
    const float hh = height * 0.5f;
    const Vec3 tl = model.TransformPoint(Vec3{-hw, hh, 0.0f});
    const Vec3 tr = model.TransformPoint(Vec3{hw, hh, 0.0f});
    const Vec3 br = model.TransformPoint(Vec3{hw, -hh, 0.0f});
    const Vec3 bl = model.TransformPoint(Vec3{-hw, -hh, 0.0f});
    float u0 = inU0;
    float u1 = inU1;
    float v0 = inV0;
    float v1 = inV1;
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    s->AddQuad(tl, tr, br, bl, u0, v0, u1, v1, color);
    ++s->sprites;
}

void BeginHud(void* state, int viewportWidth, int viewportHeight) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    s->Flush();
    s->viewProj = Mat4::Ortho(0.0f, static_cast<float>(viewportWidth),
                              static_cast<float>(viewportHeight), 0.0f, -1.0f, 1.0f);
    s->vkViewProj = ToVkClip(s->viewProj);
    s->currentSet = VK_NULL_HANDLE;
    s->currentAdditive = false;
}

void DrawHudRect(void* state, float x, float y, float w, float h, const Vec4& color) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    if (s->currentSet != s->whiteSet) {
        s->Flush();
        s->currentSet = s->whiteSet;
    }
    s->AddHudQuad(x, y, x + w, y + h, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

void DrawHudLine(void* state, float x1, float y1, float x2, float y2, float thickness,
                 const Vec4& color) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1e-4f) || !(thickness > 0.0f)) return;
    if (s->currentSet != s->whiteSet) {
        s->Flush();
        s->currentSet = s->whiteSet;
    }
    const float nx = -dy / len * thickness * 0.5f;
    const float ny = dx / len * thickness * 0.5f;
    const Vec3 tl{x1 - nx, y1 - ny, 0.0f};
    const Vec3 tr{x2 - nx, y2 - ny, 0.0f};
    const Vec3 br{x2 + nx, y2 + ny, 0.0f};
    const Vec3 bl{x1 + nx, y1 + ny, 0.0f};
    s->AddQuad(tl, tr, br, bl, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

float DrawHudText(void* state, const std::string& text, float x, float y, float pixelHeight,
                  const Vec4& color) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return 0.0f;
    if (s->fontSet == VK_NULL_HANDLE) return 0.0f;
    const float cell = pixelHeight > 0.0f ? pixelHeight : 24.0f;
    const float scale = cell / static_cast<float>(kFontCell);
    const float advance = 6.0f * scale;
    float penX = x;
    float penY = y;
    float maxWidth = 0.0f;
    VkDescriptorSet boundSet = VK_NULL_HANDLE;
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
            cp = raw & (charLen == 2 ? 0x1F : charLen == 3 ? 0x0F : 0x07);
            for (size_t k = 1; k < charLen && i + k < text.size(); ++k) {
                cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
            }
        }
        i += charLen;

        if (cp < 128) {
            const unsigned char ch = cp < 32 || cp > 126 ? '?' : static_cast<unsigned char>(cp);
            if (boundSet != s->fontSet) {
                s->Flush();
                s->currentSet = s->fontSet;
                boundSet = s->fontSet;
            }
            const int idx = static_cast<int>(ch) - 32;
            const float u0 = (idx % kFontCols) * static_cast<float>(kFontCell) / kFontAtlasW;
            const float v0 = (idx / kFontCols) * static_cast<float>(kFontCell) / kFontAtlasH;
            const float u1 = u0 + static_cast<float>(kFontCell) / kFontAtlasW;
            const float v1 = v0 + static_cast<float>(kFontCell) / kFontAtlasH;
            s->AddHudQuad(penX, penY, penX + cell, penY + cell, u0, v0, u1, v1, color);
            penX += advance;
        } else {
            RuntimeTextFont& font = RuntimeTextFont::Get();
            const RuntimeGlyph& glyph = font.GetGlyph(cp, cell);
            if (glyph.valid && glyph.w > 0.0f && glyph.h > 0.0f && s->EnsureCjkTexture()) {
                if (boundSet != s->cjkSet) {
                    s->Flush();
                    s->currentSet = s->cjkSet;
                    boundSet = s->cjkSet;
                }
                s->AddHudQuad(penX + glyph.x, penY + glyph.y,
                              penX + glyph.x + glyph.w, penY + glyph.y + glyph.h,
                              glyph.u0, glyph.v0, glyph.u1, glyph.v1, color);
            }
            penX += glyph.advance > 0.0f ? glyph.advance : cell;
        }
        maxWidth = std::max(maxWidth, penX - x);
    }
    return maxWidth;
}

void End(void* state) {
    State* s = static_cast<State*>(state);
    if (s == nullptr || !s->initialized) return;
    s->Flush();
    s->inPass = false;
}

int LastDrawCalls(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr ? s->drawCalls : 0;
}

int LastSprites(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr ? s->sprites : 0;
}

} // namespace ge::vksprite

#endif // GE_HAVE_VULKAN