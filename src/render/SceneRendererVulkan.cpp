#include "render/SceneRendererVk.h"

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN

#include "components/LightComponent.h"
#include "components/MaterialComponent.h"
#include "components/MeshComponent.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "render/Material.h"
#include "render/SceneRenderer.h"
#include "render/LightingSettings.h"
#include "render/VulkanContext.h"
#include "render/vulkan/SpirvShaders.h"
#include "resource/Resource.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"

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

namespace ge::vkscene {

namespace {

constexpr int kShadowSize = 1024;

// std140 frame uniform block shared by the lit / depth / line shaders (336 bytes).
struct FrameUbo {
    float viewProj[16];       // Vulkan clip space (Y flipped, depth 0..1)
    float lightViewProj[16];  // Vulkan clip space shadow matrix
    float cameraPos[4];
    float lightDir[4];
    float lightColor[4];
    float fogColor[4];
    float pointPos[4][4];
    float pointColorRadius[4][4];
    float params[4]; // x=fogDensity y=shadowEnabled z=pointCount w=unused
};
static_assert(sizeof(FrameUbo) == 336, "FrameUbo must match std140 layout");

// Push constant blocks (all <= 128 bytes).
struct LitPush {
    float model[16];
    float color[4];
    float material[4]; // x=emissive y=metallic z=roughness w=hasTexture
    float uvTiling[2];
    float uvOffset[2];
};
static_assert(sizeof(LitPush) == 112, "LitPush size");

struct DepthPush {
    float model[16];
};
static_assert(sizeof(DepthPush) == 64, "DepthPush size");

struct LinePush {
    float color[4];
    float offset[4];
};
static_assert(sizeof(LinePush) == 32, "LinePush size");

// Maps an OpenGL-convention projection into Vulkan clip space: Y is flipped and clip-space depth
// [-w, w] becomes [0, w]. Applied on the right of proj*view (S * proj * view). Flipping Y in clip
// space also mirrors the triangle winding in framebuffer coordinates, so with this matrix an
// OpenGL counter-clockwise front face stays counter-clockwise in Vulkan framebuffer space (see
// VK_FRONT_FACE_COUNTER_CLOCKWISE in CreatePipeline).
Mat4 ToVkClip(const Mat4& m) {
    Mat4 s = Mat4::Zero();
    s.m[0] = 1.0f;
    s.m[5] = -1.0f;
    s.m[10] = 0.5f;
    s.m[14] = 0.5f;
    s.m[15] = 1.0f;
    return s * m;
}

void TraverseActive(const Node* node, const std::function<void(const Node*)>& fn) {
    if (node == nullptr || !node->IsActiveInHierarchy()) return;
    fn(node);
    for (const auto& child : node->Children()) {
        if (child) TraverseActive(child.get(), fn);
    }
}

struct GpuMeshVk {
    VkBuffer vbo = VK_NULL_HANDLE;
    VkDeviceMemory vboMem = VK_NULL_HANDLE;
    VkBuffer ibo = VK_NULL_HANDLE;
    VkDeviceMemory iboMem = VK_NULL_HANDLE;
    int indexCount = 0;
    int vertexCount = 0;
    ResourceHandle<MeshData> handle;
    size_t uploadedVerts = 0;
    size_t uploadedIndices = 0;
    uint64_t uploadedRevision = 0;   // Resource::LoadCount() of the last GPU upload
    uint64_t uploadedInstanceId = 0; // Resource::InstanceId() of the last GPU upload
    uint64_t lastFrameUsed = 0;      // frameSerial of the last EnsureMesh hit (cache eviction)
    bool valid = false;
};

struct DrawItemVk {
    VkBuffer vbo = VK_NULL_HANDLE;
    VkBuffer ibo = VK_NULL_HANDLE;
    int indexCount = 0;
    Mat4 model{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float emissive = 0.0f;
    float metallic = 0.0f;
    float roughness = 0.5f;
    Vec2 uvTiling{1.0f, 1.0f};
    Vec2 uvOffset{0.0f, 0.0f};
    VkDescriptorSet set = VK_NULL_HANDLE;
    bool textured = false;
    float distSq = 0.0f;
};

struct PipelineSet {
    VkPipeline sky = VK_NULL_HANDLE;
    VkPipeline litOpaque = VK_NULL_HANDLE;
    VkPipeline litTransparent = VK_NULL_HANDLE;
    VkPipeline line = VK_NULL_HANDLE;
};

struct SkyPush {
    float camPosAspect[4];
    float forwardTan[4];
    float zenith[4];
    float horizon[4];
    float sunDir[4];
    float sunColor[4];
};

struct FrameData {
    RenderStats stats;
    std::vector<DrawItemVk> opaque;
    std::vector<DrawItemVk> transparent;
    Vec3 lightDirToLight{0.45f, 0.82f, 0.35f};
    Vec3 lightColor{1.0f, 0.96f, 0.9f};
    Vec3 cameraPos{0.0f, 0.0f, 0.0f};
    Vec3 fogColor{0.045f, 0.055f, 0.075f};
    Vec3 pointPos[4]{};
    Vec4 pointColorRadius[4]{};
    int pointCount = 0;
    bool hasDirectional = false;
    bool shadowActive = false;
    Mat4 lightViewProj{};
    Vec3 camRight{1.0f, 0.0f, 0.0f};
    Vec3 camUp{0.0f, 1.0f, 0.0f};
    Vec3 camFwd{0.0f, 0.0f, -1.0f};
    float tanHalfFov = 1.0f;
    float aspect = 1.777f;
    Vec3 skyZenith{0.05f, 0.08f, 0.16f};
    Vec3 skyHorizon{0.18f, 0.24f, 0.34f};
    bool orthographic = false;
};

struct GpuTextureVk {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    ResourceHandle<TextureData> handle;
    size_t uploadedBytes = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t uploadedRevision = 0;   // Resource::LoadCount() of the last GPU upload
    uint64_t uploadedInstanceId = 0; // Resource::InstanceId() of the last GPU upload
    uint64_t lastFrameUsed = 0;      // frameSerial of the last EnsureTexture hit (cache eviction)
    bool valid = false;
};

struct CustomMatVk {
    bool hasMaterial = false;
    Material material;
};

struct State {
    bool initialized = false;
    uint64_t frameSerial = 0; // incremented per CollectFrame; drives GPU cache eviction

    // Descriptor layout: set 0 { 0: albedo sampler2D, 1: shadow sampler2D, 2: FrameUbo }.
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkPipelineLayout litLayout = VK_NULL_HANDLE;
    VkPipelineLayout depthLayout = VK_NULL_HANDLE;
    VkPipelineLayout lineLayout = VK_NULL_HANDLE;
    VkPipelineLayout skyLayout = VK_NULL_HANDLE;

    VkSampler repeatLinear = VK_NULL_HANDLE;
    VkSampler clampLinear = VK_NULL_HANDLE;
    VkSampler nearestClamp = VK_NULL_HANDLE;

    VkBuffer frameUbo = VK_NULL_HANDLE;
    VkDeviceMemory frameUboMem = VK_NULL_HANDLE;
    void* frameMapped = nullptr;

    // Shaders
    VkShaderModule litVs = VK_NULL_HANDLE;
    VkShaderModule litFs = VK_NULL_HANDLE;
    VkShaderModule depthVs = VK_NULL_HANDLE;
    VkShaderModule depthFs = VK_NULL_HANDLE;
    VkShaderModule lineVs = VK_NULL_HANDLE;
    VkShaderModule lineFs = VK_NULL_HANDLE;
    VkShaderModule skyVs = VK_NULL_HANDLE;
    VkShaderModule skyFs = VK_NULL_HANDLE;

    // Shadow map
    VkImage shadowImage = VK_NULL_HANDLE;
    VkDeviceMemory shadowMem = VK_NULL_HANDLE;
    VkImageView shadowView = VK_NULL_HANDLE;
    VkRenderPass shadowPass = VK_NULL_HANDLE;
    VkFramebuffer shadowFbo = VK_NULL_HANDLE;
    VkPipeline depthPipe = VK_NULL_HANDLE;

    // 1x1 white fallback texture + its descriptor set (also used for depth/line passes).
    VkImage whiteImage = VK_NULL_HANDLE;
    VkDeviceMemory whiteMem = VK_NULL_HANDLE;
    VkImageView whiteView = VK_NULL_HANDLE;
    VkDescriptorSet seedSet = VK_NULL_HANDLE;

    // Swapchain-compatible pipelines (shared main render pass).
    PipelineSet mainPipes;

    // Ground grid
    VkBuffer gridBuf = VK_NULL_HANDLE;
    VkDeviceMemory gridMem = VK_NULL_HANDLE;
    int gridMinorVerts = 0;
    int gridMajorFrom = 0;
    int gridMajorCount = 0;

    // Offscreen preview (editor 3D viewport)
    VkRenderPass previewPass = VK_NULL_HANDLE;
    VkFramebuffer previewFbo = VK_NULL_HANDLE;
    VkImage previewColor = VK_NULL_HANDLE;
    VkDeviceMemory previewColorMem = VK_NULL_HANDLE;
    VkImageView previewColorView = VK_NULL_HANDLE;
    VkImage previewDepth = VK_NULL_HANDLE;
    VkDeviceMemory previewDepthMem = VK_NULL_HANDLE;
    VkImageView previewDepthView = VK_NULL_HANDLE;
    PipelineSet previewPipes;
    VkCommandPool previewPool = VK_NULL_HANDLE;
    VkCommandBuffer previewCmd = VK_NULL_HANDLE;
    VkFence previewFence = VK_NULL_HANDLE;
    int previewW = 0;
    int previewH = 0;
    unsigned long long previewTexHandle = 0;

    // Caches
    std::unordered_map<std::string, GpuMeshVk> meshes;
    std::unordered_map<std::string, GpuTextureVk> textures;
    std::unordered_map<std::string, CustomMatVk> customMats;

    RenderStats lastStats;

    vk::Api& api() const { return vk::GetApi(); }

    // ---- resource creation helpers --------------------------------------------------------
    VkShaderModule MakeModule(const unsigned int* words, unsigned int count) const {
        return VulkanContext::Get().CreateShaderModule(words, count);
    }

    VkPipeline CreatePipeline(VkRenderPass pass, VkPipelineLayout layout, VkShaderModule vs,
                              VkShaderModule fs, bool depthTest, bool depthWrite,
                              VkCullModeFlags cullMode, bool blend, bool meshInput,
                              VkPrimitiveTopology topology) const {
        vk::Api& a = api();
        VkDevice dev = VulkanContext::Get().GetDevice();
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
        VkVertexInputAttributeDescription attrs[3]{};
        uint32_t attrCount = 0;
        if (meshInput) {
            binding.binding = 0;
            binding.stride = static_cast<uint32_t>(sizeof(MeshVertex));
            binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
            attrs[0].location = 0;
            attrs[0].binding = 0;
            attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
            attrs[0].offset = static_cast<uint32_t>(offsetof(MeshVertex, position));
            attrs[1].location = 1;
            attrs[1].binding = 0;
            attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT;
            attrs[1].offset = static_cast<uint32_t>(offsetof(MeshVertex, normal));
            attrs[2].location = 2;
            attrs[2].binding = 0;
            attrs[2].format = VK_FORMAT_R32G32_SFLOAT;
            attrs[2].offset = static_cast<uint32_t>(offsetof(MeshVertex, uv));
            attrCount = 3;
        } else {
            binding.binding = 0;
            binding.stride = 3 * sizeof(float);
            binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
            attrs[0].location = 0;
            attrs[0].binding = 0;
            attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
            attrs[0].offset = 0;
            attrCount = 1;
        }
        VkPipelineVertexInputStateCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = attrCount;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{};
        ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        ia.topology = topology;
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
        // Clip space already had Y inverted by ToVkClip() (GL-convention projection -> Vulkan
        // NDC), so a counter-clockwise OpenGL front face stays counter-clockwise in Vulkan's
        // framebuffer coordinates. (With FRONT_FACE_CLOCKWISE every closed mesh was drawn from
        // its inside faces and single-sided meshes such as the ground plane vanished.)
        rs.cullMode = cullMode;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.depthBiasEnable = VK_FALSE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{};
        ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        ms.sampleShadingEnable = VK_FALSE;

        VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        ds.depthBoundsTestEnable = VK_FALSE;
        ds.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState cba{};
        cba.blendEnable = blend ? VK_TRUE : VK_FALSE;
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
        cb.attachmentCount = (pass == shadowPass) ? 0u : 1u;
        cb.pAttachments = (pass == shadowPass) ? nullptr : &cba;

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
        pci.layout = layout;
        pci.renderPass = pass;
        pci.subpass = 0;
        pci.basePipelineHandle = VK_NULL_HANDLE;
        pci.basePipelineIndex = -1;
        VkPipeline pipe = VK_NULL_HANDLE;
        VkResult r = a.CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe);
        if (r != VK_SUCCESS) {
            GE_ERRORF("vulkan", ErrorCode::ShaderCompileFailed, "vkCreateGraphicsPipelines failed (%d)",
                      static_cast<int>(r));
            return VK_NULL_HANDLE;
        }
        return pipe;
    }

    bool CreatePipelineSet(VkRenderPass pass, PipelineSet& out) const {
        out.sky = CreatePipeline(pass, skyLayout, skyVs, skyFs, false, false,
                                 VK_CULL_MODE_NONE, false, false,
                                 VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        out.litOpaque = CreatePipeline(pass, litLayout, litVs, litFs, true, true,
                                       VK_CULL_MODE_BACK_BIT, false, true,
                                       VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        out.litTransparent = CreatePipeline(pass, litLayout, litVs, litFs, true, false,
                                            VK_CULL_MODE_NONE, true, true,
                                            VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        out.line = CreatePipeline(pass, lineLayout, lineVs, lineFs, true, true, VK_CULL_MODE_NONE,
                                  true, false, VK_PRIMITIVE_TOPOLOGY_LINE_LIST);
        return out.sky != VK_NULL_HANDLE && out.litOpaque != VK_NULL_HANDLE &&
               out.litTransparent != VK_NULL_HANDLE && out.line != VK_NULL_HANDLE;
    }

    void DestroyPipelineSet(PipelineSet& p, bool deviceAlive) {
        if (deviceAlive) {
            vk::Api& a = api();
            VkDevice dev = VulkanContext::Get().GetDevice();
            if (p.sky != VK_NULL_HANDLE) a.DestroyPipeline(dev, p.sky, nullptr);
            if (p.litOpaque != VK_NULL_HANDLE) a.DestroyPipeline(dev, p.litOpaque, nullptr);
            if (p.litTransparent != VK_NULL_HANDLE) a.DestroyPipeline(dev, p.litTransparent, nullptr);
            if (p.line != VK_NULL_HANDLE) a.DestroyPipeline(dev, p.line, nullptr);
        }
        p = PipelineSet{};
    }

    VkDescriptorSet AllocateSet(VkImageView albedoView) const {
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
        VkDescriptorImageInfo img0{};
        img0.sampler = repeatLinear;
        img0.imageView = albedoView;
        img0.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorImageInfo img1{};
        img1.sampler = nearestClamp;
        img1.imageView = shadowView;
        img1.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkDescriptorBufferInfo buf2{};
        buf2.buffer = frameUbo;
        buf2.offset = 0;
        buf2.range = sizeof(FrameUbo);
        VkWriteDescriptorSet w[3]{};
        w[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[0].dstSet = set;
        w[0].dstBinding = 0;
        w[0].descriptorCount = 1;
        w[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[0].pImageInfo = &img0;
        w[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[1].dstSet = set;
        w[1].dstBinding = 1;
        w[1].descriptorCount = 1;
        w[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[1].pImageInfo = &img1;
        w[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[2].dstSet = set;
        w[2].dstBinding = 2;
        w[2].descriptorCount = 1;
        w[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        w[2].pBufferInfo = &buf2;
        a.UpdateDescriptorSets(dev, 3, w, 0, nullptr);
        return set;
    }

    bool UploadBuffer(VkDeviceSize size, const void* data, VkBufferUsageFlags usage,
                      VkBuffer& buf, VkDeviceMemory& mem) const {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (!ctx.CreateBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, buf, mem)) {
            return false;
        }
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMem = VK_NULL_HANDLE;
        void* mapped = nullptr;
        if (!ctx.CreateMappedBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging, stagingMem,
                                    &mapped)) {
            ctx.DestroyBuffer(buf, mem);
            buf = VK_NULL_HANDLE;
            mem = VK_NULL_HANDLE;
            return false;
        }
        std::memcpy(mapped, data, static_cast<size_t>(size));
        VkCommandBuffer cb = ctx.BeginSingleTime();
        if (cb == VK_NULL_HANDLE) {
            ctx.DestroyBuffer(staging, stagingMem);
            ctx.DestroyBuffer(buf, mem);
            buf = VK_NULL_HANDLE;
            mem = VK_NULL_HANDLE;
            return false;
        }
        VkBufferCopy region{};
        region.size = size;
        a.CmdCopyBuffer(cb, staging, buf, 1, &region);
        ctx.EndSingleTime(cb);
        ctx.DestroyBuffer(staging, stagingMem);
        (void)dev;
        return true;
    }

    // ---- init / shutdown ------------------------------------------------------------------
    bool CreateShadowResources() {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (!ctx.CreateImage2D(kShadowSize, kShadowSize, VK_FORMAT_D32_SFLOAT,
                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                   VK_IMAGE_USAGE_SAMPLED_BIT,
                               shadowImage, shadowMem)) {
            return false;
        }
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = shadowImage;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_D32_SFLOAT;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        if (a.CreateImageView(dev, &vi, nullptr, &shadowView) != VK_SUCCESS) return false;
        // Put the image in a well-defined sampled layout for the very first frame.
        VkCommandBuffer cb = ctx.BeginSingleTime();
        if (cb != VK_NULL_HANDLE) {
            ctx.TransitionImage(cb, shadowImage, VK_IMAGE_ASPECT_DEPTH_BIT,
                                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            ctx.EndSingleTime(cb);
        }

        VkAttachmentDescription att{};
        att.format = VK_FORMAT_D32_SFLOAT;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        att.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkAttachmentReference depthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.pDepthStencilAttachment = &depthRef;
        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass = 0;
        deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        deps[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        deps[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        deps[1].srcSubpass = 0;
        deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                               VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        deps[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo rpci{};
        rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 1;
        rpci.pAttachments = &att;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &sub;
        rpci.dependencyCount = 2;
        rpci.pDependencies = deps;
        if (a.CreateRenderPass(dev, &rpci, nullptr, &shadowPass) != VK_SUCCESS) return false;

        VkImageView attachments[1] = {shadowView};
        VkFramebufferCreateInfo fbci{};
        fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass = shadowPass;
        fbci.attachmentCount = 1;
        fbci.pAttachments = attachments;
        fbci.width = kShadowSize;
        fbci.height = kShadowSize;
        fbci.layers = 1;
        if (a.CreateFramebuffer(dev, &fbci, nullptr, &shadowFbo) != VK_SUCCESS) return false;
        return true;
    }

    bool Initialize() {
        if (initialized) return true;
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (!ctx.IsActive() || dev == VK_NULL_HANDLE || ctx.GetRenderPass() == VK_NULL_HANDLE) {
            return false;
        }

        // Descriptor set layout: 0 = albedo texture, 1 = shadow map, 2 = frame UBO.
        VkDescriptorSetLayoutBinding b[3]{};
        b[0].binding = 0;
        b[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[0].descriptorCount = 1;
        b[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        b[1].binding = 1;
        b[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[1].descriptorCount = 1;
        b[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        b[2].binding = 2;
        b[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        b[2].descriptorCount = 1;
        b[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo slci{};
        slci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        slci.bindingCount = 3;
        slci.pBindings = b;
        if (a.CreateDescriptorSetLayout(dev, &slci, nullptr, &setLayout) != VK_SUCCESS) return false;

        VkDescriptorPoolSize sizes[2]{};
        sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        sizes[0].descriptorCount = 1024;
        sizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        sizes[1].descriptorCount = 512;
        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        dpci.maxSets = 512;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = sizes;
        if (a.CreateDescriptorPool(dev, &dpci, nullptr, &descPool) != VK_SUCCESS) return false;

        repeatLinear = ctx.CreateSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
        clampLinear = ctx.CreateSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        nearestClamp = ctx.CreateSampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        if (repeatLinear == VK_NULL_HANDLE || clampLinear == VK_NULL_HANDLE ||
            nearestClamp == VK_NULL_HANDLE) {
            return false;
        }

        if (!ctx.CreateMappedBuffer(sizeof(FrameUbo), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, frameUbo,
                                    frameUboMem, &frameMapped)) {
            return false;
        }
        if (frameMapped == nullptr) return false;
        std::memset(frameMapped, 0, sizeof(FrameUbo));

        if (!CreateShadowResources()) {
            GE_WARN("vulkan", ErrorCode::Unknown, "Shadow map resources unavailable; shadows disabled");
            return false;
        }

        // 1x1 white fallback texture.
        {
            if (!ctx.CreateImage2D(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   whiteImage, whiteMem)) {
                return false;
            }
            const unsigned char white[4] = {255, 255, 255, 255};
            if (!ctx.UploadTextureImage(whiteImage, 1, 1, white, VK_IMAGE_LAYOUT_UNDEFINED)) {
                return false;
            }
            VkImageViewCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            vi.image = whiteImage;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = VK_FORMAT_R8G8B8A8_UNORM;
            vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            vi.subresourceRange.levelCount = 1;
            vi.subresourceRange.layerCount = 1;
            if (a.CreateImageView(dev, &vi, nullptr, &whiteView) != VK_SUCCESS) return false;
            seedSet = AllocateSet(whiteView);
            if (seedSet == VK_NULL_HANDLE) return false;
        }

        litVs = MakeModule(vkshader::kLitVertSpv, vkshader::kLitVertSpvWords);
        litFs = MakeModule(vkshader::kLitFragSpv, vkshader::kLitFragSpvWords);
        depthVs = MakeModule(vkshader::kDepthVertSpv, vkshader::kDepthVertSpvWords);
        depthFs = MakeModule(vkshader::kDepthFragSpv, vkshader::kDepthFragSpvWords);
        lineVs = MakeModule(vkshader::kLineVertSpv, vkshader::kLineVertSpvWords);
        lineFs = MakeModule(vkshader::kLineFragSpv, vkshader::kLineFragSpvWords);
        skyVs = MakeModule(vkshader::kSkyVertSpv, vkshader::kSkyVertSpvWords);
        skyFs = MakeModule(vkshader::kSkyFragSpv, vkshader::kSkyFragSpvWords);
        if (litVs == VK_NULL_HANDLE || litFs == VK_NULL_HANDLE || depthVs == VK_NULL_HANDLE ||
            depthFs == VK_NULL_HANDLE || lineVs == VK_NULL_HANDLE || lineFs == VK_NULL_HANDLE ||
            skyVs == VK_NULL_HANDLE || skyFs == VK_NULL_HANDLE) {
            GE_ERROR("vulkan", ErrorCode::ShaderCompileFailed,
                     "Failed to create Vulkan shader modules for the 3D renderer");
            return false;
        }

        // Pipeline layouts.
        {
            VkPushConstantRange r{};
            r.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            r.offset = 0;
            r.size = sizeof(LitPush);
            VkPipelineLayoutCreateInfo pci{};
            pci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            pci.setLayoutCount = 1;
            pci.pSetLayouts = &setLayout;
            pci.pushConstantRangeCount = 1;
            pci.pPushConstantRanges = &r;
            if (a.CreatePipelineLayout(dev, &pci, nullptr, &litLayout) != VK_SUCCESS) return false;

            r.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
            r.size = sizeof(DepthPush);
            if (a.CreatePipelineLayout(dev, &pci, nullptr, &depthLayout) != VK_SUCCESS) return false;

            r.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            r.size = sizeof(LinePush);
            if (a.CreatePipelineLayout(dev, &pci, nullptr, &lineLayout) != VK_SUCCESS) return false;

            r.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            r.size = sizeof(SkyPush);
            pci.setLayoutCount = 0;
            pci.pSetLayouts = nullptr;
            if (a.CreatePipelineLayout(dev, &pci, nullptr, &skyLayout) != VK_SUCCESS) return false;
        }

        depthPipe = CreatePipeline(shadowPass, depthLayout, depthVs, depthFs, true, true,
                                   VK_CULL_MODE_FRONT_BIT, false, true,
                                   VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        if (depthPipe == VK_NULL_HANDLE) return false;
        if (!CreatePipelineSet(ctx.GetRenderPass(), mainPipes)) return false;

        // Ground grid (same geometry as the GL backend).
        {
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
            if (!data.empty()) {
                UploadBuffer(data.size() * sizeof(float), data.data(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                             gridBuf, gridMem);
            }
        }

        initialized = true;
        GE_INFO("render", ErrorCode::Ok,
                "SceneRenderer initialized (Vulkan: textured PBR-lite lit meshes, normal matrix, "
                "transparency sorting, directional shadow map, point lights, frustum culling, GPU "
                "mesh/texture cache, offscreen preview)");
        return true;
    }

    void ReleasePreview(bool deviceAlive) {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (previewTexHandle != 0) {
            ctx.UnregisterTexture(previewTexHandle);
            previewTexHandle = 0;
        }
        if (deviceAlive && dev != VK_NULL_HANDLE) {
            a.DeviceWaitIdle(dev);
            if (previewFence != VK_NULL_HANDLE) {
                a.DestroyFence(dev, previewFence, nullptr);
                previewFence = VK_NULL_HANDLE;
            }
            if (previewCmd != VK_NULL_HANDLE && previewPool != VK_NULL_HANDLE) {
                a.FreeCommandBuffers(dev, previewPool, 1, &previewCmd);
                previewCmd = VK_NULL_HANDLE;
            }
            if (previewPool != VK_NULL_HANDLE) {
                a.DestroyCommandPool(dev, previewPool, nullptr);
                previewPool = VK_NULL_HANDLE;
            }
            DestroyPipelineSet(previewPipes, true);
            if (previewFbo != VK_NULL_HANDLE) {
                a.DestroyFramebuffer(dev, previewFbo, nullptr);
                previewFbo = VK_NULL_HANDLE;
            }
            if (previewColorView != VK_NULL_HANDLE) {
                a.DestroyImageView(dev, previewColorView, nullptr);
                previewColorView = VK_NULL_HANDLE;
            }
            if (previewDepthView != VK_NULL_HANDLE) {
                a.DestroyImageView(dev, previewDepthView, nullptr);
                previewDepthView = VK_NULL_HANDLE;
            }
            ctx.DestroyImage(previewColor, previewColorMem);
            ctx.DestroyImage(previewDepth, previewDepthMem);
            if (previewPass != VK_NULL_HANDLE) {
                a.DestroyRenderPass(dev, previewPass, nullptr);
                previewPass = VK_NULL_HANDLE;
            }
        }
        previewColor = VK_NULL_HANDLE;
        previewColorMem = VK_NULL_HANDLE;
        previewDepth = VK_NULL_HANDLE;
        previewDepthMem = VK_NULL_HANDLE;
        previewW = 0;
        previewH = 0;
    }

    bool EnsurePreviewTarget(int width, int height) {
        if (width <= 0 || height <= 0) return false;
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        if (dev == VK_NULL_HANDLE) return false;
        if (previewPass != VK_NULL_HANDLE && previewW == width && previewH == height) return true;
        ReleasePreview(true);

        // Preview render pass: RGBA8 color (final SHADER_READ_ONLY) + D32 depth.
        {
            VkAttachmentDescription att[2]{};
            att[0].format = VK_FORMAT_R8G8B8A8_UNORM;
            att[0].samples = VK_SAMPLE_COUNT_1_BIT;
            att[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            att[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            att[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            att[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            att[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            att[1].format = VK_FORMAT_D32_SFLOAT;
            att[1].samples = VK_SAMPLE_COUNT_1_BIT;
            att[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            att[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            att[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
            VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
            VkSubpassDescription sub{};
            sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            sub.colorAttachmentCount = 1;
            sub.pColorAttachments = &colorRef;
            sub.pDepthStencilAttachment = &depthRef;
            VkSubpassDependency deps[2]{};
            deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
            deps[0].dstSubpass = 0;
            deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
            deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                   VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            deps[1].srcSubpass = 0;
            deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
            deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            VkRenderPassCreateInfo rpci{};
            rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
            rpci.attachmentCount = 2;
            rpci.pAttachments = att;
            rpci.subpassCount = 1;
            rpci.pSubpasses = &sub;
            rpci.dependencyCount = 2;
            rpci.pDependencies = deps;
            if (a.CreateRenderPass(dev, &rpci, nullptr, &previewPass) != VK_SUCCESS) return false;
        }

        if (!ctx.CreateImage2D(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                               VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                               previewColor, previewColorMem)) {
            ReleasePreview(true);
            return false;
        }
        if (!ctx.CreateImage2D(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                               VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                               previewDepth, previewDepthMem)) {
            ReleasePreview(true);
            return false;
        }
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        vi.image = previewColor;
        vi.format = VK_FORMAT_R8G8B8A8_UNORM;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        if (a.CreateImageView(dev, &vi, nullptr, &previewColorView) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        vi.image = previewDepth;
        vi.format = VK_FORMAT_D32_SFLOAT;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (a.CreateImageView(dev, &vi, nullptr, &previewDepthView) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        VkImageView attachments[2] = {previewColorView, previewDepthView};
        VkFramebufferCreateInfo fbci{};
        fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass = previewPass;
        fbci.attachmentCount = 2;
        fbci.pAttachments = attachments;
        fbci.width = static_cast<uint32_t>(width);
        fbci.height = static_cast<uint32_t>(height);
        fbci.layers = 1;
        if (a.CreateFramebuffer(dev, &fbci, nullptr, &previewFbo) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        if (!CreatePipelineSet(previewPass, previewPipes)) {
            ReleasePreview(true);
            return false;
        }
        VkCommandPoolCreateInfo pci{};
        pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pci.queueFamilyIndex = ctx.GetQueueFamily();
        if (a.CreateCommandPool(dev, &pci, nullptr, &previewPool) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        VkCommandBufferAllocateInfo cbi{};
        cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbi.commandPool = previewPool;
        cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbi.commandBufferCount = 1;
        if (a.AllocateCommandBuffers(dev, &cbi, &previewCmd) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (a.CreateFence(dev, &fci, nullptr, &previewFence) != VK_SUCCESS) {
            ReleasePreview(true);
            return false;
        }
        previewW = width;
        previewH = height;
        // Register with ImGui (no-op handle 0 when the editor UI is not present).
        previewTexHandle = ctx.RegisterTexture(
            reinterpret_cast<void*>(previewColorView), reinterpret_cast<void*>(clampLinear),
            static_cast<int>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
        return true;
    }

    // ---- scene collection -----------------------------------------------------------------
    bool EnsureMesh(const std::string& path, const MeshData*& outData) {
        outData = nullptr;
        if (path.empty()) return false;
        auto it = meshes.find(path);
        if (it != meshes.end()) {
            GpuMeshVk& cached = it->second;
            const MeshData* data = cached.handle.Get();
            if (cached.valid && data != nullptr &&
                data->InstanceId() == cached.uploadedInstanceId &&
                data->LoadCount() == cached.uploadedRevision &&
                data->vertices.size() == cached.uploadedVerts &&
                data->indices.size() == cached.uploadedIndices) {
                cached.lastFrameUsed = frameSerial;
                outData = data;
                return true;
            }
            if (cached.valid) {
                // Hot reload: the old buffers may still be referenced by a submitted batch.
                api().DeviceWaitIdle(VulkanContext::Get().GetDevice());
            }
        }
        ResourceHandle<MeshData> handle = ResourceManager::Get().Load<MeshData>(path);
        const MeshData* data = handle.Get();
        if (data == nullptr || data->IsPlaceholder() || data->vertices.empty() ||
            data->indices.empty()) {
            return false;
        }
        GpuMeshVk& mesh = meshes[path];
        VulkanContext& ctx = VulkanContext::Get();
        if (mesh.vbo != VK_NULL_HANDLE || mesh.ibo != VK_NULL_HANDLE) {
            ctx.DestroyBuffer(mesh.vbo, mesh.vboMem);
            ctx.DestroyBuffer(mesh.ibo, mesh.iboMem);
            mesh.vbo = VK_NULL_HANDLE;
            mesh.ibo = VK_NULL_HANDLE;
            mesh.vboMem = VK_NULL_HANDLE;
            mesh.iboMem = VK_NULL_HANDLE;
        }
        mesh.handle = handle;
        mesh.uploadedVerts = data->vertices.size();
        mesh.uploadedIndices = data->indices.size();
        mesh.uploadedRevision = data->LoadCount();
        mesh.uploadedInstanceId = data->InstanceId();
        mesh.vertexCount = static_cast<int>(data->vertices.size());
        mesh.indexCount = static_cast<int>(data->indices.size());
        mesh.valid = false;
        if (!UploadBuffer(data->vertices.size() * sizeof(MeshVertex), data->vertices.data(),
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, mesh.vbo, mesh.vboMem)) {
            return false;
        }
        if (!UploadBuffer(data->indices.size() * sizeof(uint32_t), data->indices.data(),
                          VK_BUFFER_USAGE_INDEX_BUFFER_BIT, mesh.ibo, mesh.iboMem)) {
            ctx.DestroyBuffer(mesh.vbo, mesh.vboMem);
            mesh.vbo = VK_NULL_HANDLE;
            mesh.vboMem = VK_NULL_HANDLE;
            return false;
        }
        mesh.valid = true;
        mesh.lastFrameUsed = frameSerial;
        outData = data;
        return true;
    }

    // Returns the descriptor set for an albedo texture (VK_NULL_HANDLE when missing/placeholder).
    VkDescriptorSet EnsureTexture(const std::string& path) {
        if (path.empty()) return VK_NULL_HANDLE;
        auto it = textures.find(path);
        if (it != textures.end()) {
            GpuTextureVk& cached = it->second;
            const TextureData* data = cached.handle.Get();
            if (cached.valid && data != nullptr && !data->IsPlaceholder() && data->width > 0 &&
                data->height > 0 && data->pixels.size() == cached.uploadedBytes &&
                data->InstanceId() == cached.uploadedInstanceId &&
                data->LoadCount() == cached.uploadedRevision &&
                static_cast<uint32_t>(data->width) == cached.width &&
                static_cast<uint32_t>(data->height) == cached.height) {
                cached.lastFrameUsed = frameSerial;
                return cached.set;
            }
            if (cached.valid) {
                // Hot reload with unchanged size: wait until the old texture is no longer sampled
                // before overwriting its VkImage contents.
                api().DeviceWaitIdle(VulkanContext::Get().GetDevice());
            }
        }
        ResourceHandle<TextureData> handle = ResourceManager::Get().Load<TextureData>(path);
        const TextureData* data = handle.Get();
        if (data == nullptr || data->IsPlaceholder() || data->width <= 0 || data->height <= 0 ||
            data->pixels.empty()) {
            return VK_NULL_HANDLE;
        }
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        GpuTextureVk& tex = textures[path];
        // Hot reload may change the image resolution. The existing VkImage has the old extent and
        // cannot be reused (UploadTextureImage would copy out of bounds for a larger image), so
        // drop the old image/view/descriptor set and create fresh ones.
        if (tex.image != VK_NULL_HANDLE &&
            (tex.width != static_cast<uint32_t>(data->width) ||
             tex.height != static_cast<uint32_t>(data->height))) {
            a.DeviceWaitIdle(dev);
            if (tex.set != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                a.FreeDescriptorSets(dev, descPool, 1, &tex.set);
            }
            if (tex.view != VK_NULL_HANDLE) a.DestroyImageView(dev, tex.view, nullptr);
            ctx.DestroyImage(tex.image, tex.mem);
            tex = GpuTextureVk{};
        }
        if (tex.image == VK_NULL_HANDLE) {
            if (!ctx.CreateImage2D(static_cast<uint32_t>(data->width),
                                   static_cast<uint32_t>(data->height), VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   tex.image, tex.mem)) {
                return VK_NULL_HANDLE;
            }
            VkImageViewCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            vi.image = tex.image;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = VK_FORMAT_R8G8B8A8_UNORM;
            vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            vi.subresourceRange.levelCount = 1;
            vi.subresourceRange.layerCount = 1;
            if (a.CreateImageView(dev, &vi, nullptr, &tex.view) != VK_SUCCESS) {
                ctx.DestroyImage(tex.image, tex.mem);
                tex.image = VK_NULL_HANDLE;
                tex.mem = VK_NULL_HANDLE;
                return VK_NULL_HANDLE;
            }
        }
        if (!ctx.UploadTextureImage(tex.image, static_cast<uint32_t>(data->width),
                                    static_cast<uint32_t>(data->height), data->pixels.data(),
                                    VK_IMAGE_LAYOUT_UNDEFINED)) {
            return VK_NULL_HANDLE;
        }
        if (tex.set == VK_NULL_HANDLE) {
            tex.set = AllocateSet(tex.view);
            if (tex.set == VK_NULL_HANDLE) return VK_NULL_HANDLE;
        }
        tex.handle = handle;
        tex.uploadedBytes = data->pixels.size();
        tex.uploadedRevision = data->LoadCount();
        tex.uploadedInstanceId = data->InstanceId();
        tex.width = static_cast<uint32_t>(data->width);
        tex.height = static_cast<uint32_t>(data->height);
        tex.valid = true;
        tex.lastFrameUsed = frameSerial;
        return tex.set;
    }

    void ReleaseTextures(bool deviceAlive) {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        for (auto& kv : textures) {
            GpuTextureVk& tex = kv.second;
            if (deviceAlive && dev != VK_NULL_HANDLE) {
                if (tex.set != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    a.FreeDescriptorSets(dev, descPool, 1, &tex.set);
                }
                if (tex.view != VK_NULL_HANDLE) a.DestroyImageView(dev, tex.view, nullptr);
                ctx.DestroyImage(tex.image, tex.mem);
            }
            tex.set = VK_NULL_HANDLE;
            tex.view = VK_NULL_HANDLE;
            tex.image = VK_NULL_HANDLE;
            tex.mem = VK_NULL_HANDLE;
            tex.valid = false;
            tex.handle.Reset();
        }
        textures.clear();
    }

    void ReleaseMeshes(bool deviceAlive) {
        VulkanContext& ctx = VulkanContext::Get();
        for (auto& kv : meshes) {
            GpuMeshVk& mesh = kv.second;
            if (deviceAlive) {
                ctx.DestroyBuffer(mesh.vbo, mesh.vboMem);
                ctx.DestroyBuffer(mesh.ibo, mesh.iboMem);
            }
            mesh.vbo = VK_NULL_HANDLE;
            mesh.ibo = VK_NULL_HANDLE;
            mesh.vboMem = VK_NULL_HANDLE;
            mesh.iboMem = VK_NULL_HANDLE;
            mesh.valid = false;
            mesh.handle.Reset();
        }
        meshes.clear();
    }

    // Custom .gemat/.geshader materials cannot be translated to SPIR-V at runtime on Vulkan; the
    // built-in lit shader is used instead, but .gemat albedoTexture/albedoTint params are honoured.
    const CustomMatVk* EnsureCustomMaterial(const std::string& shaderPath,
                                            const std::string& materialPath) {
        const std::string key = materialPath.empty() ? ("s:" + shaderPath) : ("m:" + materialPath);
        auto found = customMats.find(key);
        if (found != customMats.end()) return &found->second;
        CustomMatVk entry;
        ErrorCode err = ErrorCode::Ok;
        if (!materialPath.empty()) {
            std::shared_ptr<const Material> material =
                MaterialLibrary::Get().LoadMaterial(materialPath, &err);
            if (material) {
                entry.hasMaterial = true;
                entry.material = *material;
            } else {
                GE_WARNF("render", ErrorCode::ResourceNotFound,
                         "Material '%s' could not be loaded; using built-in lit shader",
                         materialPath.c_str());
            }
        }
        GE_WARNF("render", ErrorCode::ShaderCompileFailed,
                 "Custom shader '%s' is not available on the Vulkan backend; using the built-in "
                 "lit shader (GLSL runtime compilation is OpenGL-only)",
                 !shaderPath.empty() ? shaderPath.c_str() : materialPath.c_str());
        auto inserted = customMats.emplace(key, std::move(entry));
        return &inserted.first->second;
    }

    // Drops GPU caches unused for a long time so switching scenes / projects does not slowly
    // exhaust the 512-set descriptor pool or pin mesh buffers in VRAM forever.
    void EvictUnusedCaches() {
        constexpr uint64_t kUnusedFrames = 240;
        const bool checkTextures = textures.size() > 64;
        const bool checkMeshes = meshes.size() > 128;
        if (!checkTextures && !checkMeshes) return;
        bool anyTextures = false;
        bool anyMeshes = false;
        if (checkTextures) {
            for (const auto& kv : textures) {
                if (kv.second.lastFrameUsed + kUnusedFrames < frameSerial) {
                    anyTextures = true;
                    break;
                }
            }
        }
        if (checkMeshes) {
            for (const auto& kv : meshes) {
                if (kv.second.lastFrameUsed + kUnusedFrames < frameSerial) {
                    anyMeshes = true;
                    break;
                }
            }
        }
        if (!anyTextures && !anyMeshes) return;
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        // CollectFrame runs before anything is recorded for this frame; make sure the GPU is idle
        // as well (covers editor preview renders that bypass the swapchain fence).
        a.DeviceWaitIdle(dev);
        if (anyTextures) {
            for (auto it = textures.begin(); it != textures.end();) {
                GpuTextureVk& tex = it->second;
                if (tex.lastFrameUsed + kUnusedFrames >= frameSerial) {
                    ++it;
                    continue;
                }
                if (tex.set != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                    a.FreeDescriptorSets(dev, descPool, 1, &tex.set);
                }
                if (tex.view != VK_NULL_HANDLE) a.DestroyImageView(dev, tex.view, nullptr);
                ctx.DestroyImage(tex.image, tex.mem);
                it = textures.erase(it);
            }
        }
        if (anyMeshes) {
            for (auto it = meshes.begin(); it != meshes.end();) {
                GpuMeshVk& mesh = it->second;
                if (mesh.lastFrameUsed + kUnusedFrames >= frameSerial) {
                    ++it;
                    continue;
                }
                ctx.DestroyBuffer(mesh.vbo, mesh.vboMem);
                ctx.DestroyBuffer(mesh.ibo, mesh.iboMem);
                it = meshes.erase(it);
            }
        }
    }

    void CollectFrame(Scene& scene, const Mat4& view, const Mat4& proj, const Vec4& clear,
                      FrameData& out) {
        ++frameSerial;
        EvictUnusedCaches();
        // Global lighting settings (hot-reload + shadow switch + dynamic light cap).
        // NOTE: the Vulkan frame UBO/SPIR-V layout is fixed (4 point lights, no ambient/exposure
        // uniforms); ambient/exposure visual integration needs a shader/UBO regeneration and is
        // tracked as a known limitation. Settings are still read and safe before device init.
        LightingSettings& lighting = LightingSettings::Get();
        lighting.Tick();
        out.opaque.clear();
        out.transparent.clear();
        out.stats = RenderStats{};
        out.orthographic = SceneRenderer::IsOrthographicProjection(proj);
        const Mat4 viewProj = proj * view;
        const Frustum frustum = Frustum::FromViewProj(viewProj);
        const Mat4 invView = view.Inverse();
        out.cameraPos = invView.TransformPoint(Vec3{0.0f, 0.0f, 0.0f});
        out.camRight = invView.TransformDirection(Vec3{1.0f, 0.0f, 0.0f}).Normalized();
        out.camUp = invView.TransformDirection(Vec3{0.0f, 1.0f, 0.0f}).Normalized();
        out.camFwd = invView.TransformDirection(Vec3{0.0f, 0.0f, -1.0f}).Normalized();
        out.tanHalfFov = std::fabs(proj.m[5]) > 1e-5f ? 1.0f / std::fabs(proj.m[5]) : 1.0f;
        out.aspect = (std::fabs(proj.m[0]) > 1e-5f) ? std::fabs(proj.m[5] / proj.m[0]) : 1.777f;
        if (!(out.aspect > 0.1f && out.aspect < 10.0f)) out.aspect = 1.777f;
        Vec3 skyH{clear.x * 1.35f + 0.03f, clear.y * 1.35f + 0.045f, clear.z * 1.35f + 0.07f};
        Vec3 skyZ{clear.x * 0.45f + 0.01f, clear.y * 0.45f + 0.015f, clear.z * 0.45f + 0.04f};
        if (skyH.x + skyH.y + skyH.z < 0.35f) {
            skyH = skyH + Vec3{0.038f, 0.058f, 0.098f};
            skyZ = skyZ + Vec3{0.012f, 0.020f, 0.055f};
        }
        out.skyHorizon = skyH;
        out.skyZenith = skyZ;
        out.fogColor = Vec3{clear.x, clear.y, clear.z};

        // ---- lights ----
        Vec3 lightDirToLight = lighting.sunDirection;
        Vec3 lightColor = lighting.sunColor;
        float lightIntensity = lighting.sunIntensity;
        bool hasDirectional = false;
        bool dir0CastShadows = true;
        int pointCount = 0;
        // Vulkan frame UBO has a fixed 4-light point array; settings cap is honored up to that.
        const int vkPointCap = lighting.maxDynamicLights < 1
                                   ? 1
                                   : (lighting.maxDynamicLights > 4 ? 4 : lighting.maxDynamicLights);
        if (scene.Root() != nullptr) {
            TraverseActive(scene.Root(), [&](const Node* node) {
                const LightComponent* light = node->GetComponent<LightComponent>();
                if (light == nullptr || !light->enabled) return;
                if (light->type == LightType::Directional) {
                    if (!hasDirectional) {
                        Vec3 forward = node->WorldMatrix()
                                           .TransformDirection(Vec3{0.0f, 0.0f, -1.0f})
                                           .Normalized();
                        if (forward.LengthSquared() > 1e-8f) lightDirToLight = (-forward).Normalized();
                        lightColor = light->color;
                        lightIntensity = light->intensity;
                        dir0CastShadows = light->castShadows;
                        hasDirectional = true;
                        out.stats.lights++;
                    }
                } else if (pointCount < vkPointCap) {
                    const float lightRange = light->range > 0.0f ? light->range : light->radius;
                    out.pointPos[pointCount] = node->WorldPosition();
                    out.pointColorRadius[pointCount] =
                        Vec4{light->color.x * light->intensity, light->color.y * light->intensity,
                             light->color.z * light->intensity, lightRange};
                    ++pointCount;
                    out.stats.lights++;
                }
            });
        }
        if (!hasDirectional && lighting.sunOverride) {
            lightDirToLight = lighting.sunDirection;
            lightColor = lighting.sunColor;
            lightIntensity = lighting.sunIntensity;
            hasDirectional = true;
        }
        lightColor = lightColor * lightIntensity;
        out.lightDirToLight = lightDirToLight;
        out.lightColor = lightColor;
        out.pointCount = pointCount;
        out.hasDirectional = hasDirectional;

        // ---- gather visible meshes ----
        out.opaque.reserve(64);
        if (scene.Root() != nullptr) {
            TraverseActive(scene.Root(), [&](const Node* node) {
                const MeshComponent* meshComp = node->GetComponent<MeshComponent>();
                if (meshComp == nullptr || !meshComp->visible || meshComp->meshPath.empty()) return;
                const MeshData* data = nullptr;
                if (!EnsureMesh(meshComp->meshPath, data)) return;
                auto it = meshes.find(meshComp->meshPath);
                if (it == meshes.end() || !it->second.valid) return;
                const GpuMeshVk& gpu = it->second;
                const Mat4 model = node->WorldMatrix();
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
                        ++out.stats.culled;
                        return;
                    }
                }
                DrawItemVk item;
                item.vbo = gpu.vbo;
                item.ibo = gpu.ibo;
                item.indexCount = gpu.indexCount;
                item.model = model;
                item.color = meshComp->color;
                item.set = seedSet;
                item.textured = false;
                if (const MaterialComponent* mat = node->GetComponent<MaterialComponent>()) {
                    item.color = Vec4{item.color.x * mat->albedoTint.x, item.color.y * mat->albedoTint.y,
                                      item.color.z * mat->albedoTint.z, item.color.w * mat->albedoTint.w};
                    item.emissive = mat->emissive;
                    item.metallic = mat->metallic;
                    item.roughness = mat->roughness;
                    item.uvTiling = mat->tiling;
                    item.uvOffset = mat->uvOffset;
                    if (!mat->albedoTexture.empty()) {
                        VkDescriptorSet set = EnsureTexture(mat->albedoTexture);
                        if (set != VK_NULL_HANDLE) {
                            item.set = set;
                            item.textured = true;
                        }
                    }
                    if (!mat->materialPath.empty() || !mat->shaderPath.empty()) {
                        const CustomMatVk* cm =
                            EnsureCustomMaterial(mat->shaderPath, mat->materialPath);
                        if (cm != nullptr && cm->hasMaterial && !item.textured) {
                            for (const char* key : {"albedoTexture", "albedoTex", "texture",
                                                    "albedo"}) {
                                const nlohmann::json* p = cm->material.FindParam(key);
                                if (p != nullptr && p->is_string()) {
                                    VkDescriptorSet set = EnsureTexture(p->get<std::string>());
                                    if (set != VK_NULL_HANDLE) {
                                        item.set = set;
                                        item.textured = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (cm != nullptr && cm->hasMaterial) {
                            const nlohmann::json* tint = cm->material.FindParam("albedoTint");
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
                const Vec3 toCam = node->WorldPosition() - out.cameraPos;
                item.distSq = toCam.LengthSquared();
                if (item.color.w < 0.999f) {
                    out.transparent.push_back(item);
                } else {
                    out.opaque.push_back(item);
                }
            });
        }

        // ---- directional shadow map setup ----
        out.shadowActive = false;
        if (hasDirectional && lighting.shadowsEnabled && dir0CastShadows && !out.opaque.empty() &&
            shadowPass != VK_NULL_HANDLE && depthPipe != VK_NULL_HANDLE) {
            const Vec3 center{0.0f, 0.0f, 0.0f};
            const float extent = 18.0f;
            const Vec3 lightPos = center + lightDirToLight * 40.0f;
            Vec3 up{0.0f, 1.0f, 0.0f};
            if (std::fabs(lightDirToLight.Dot(up)) > 0.98f) up = Vec3{0.0f, 0.0f, 1.0f};
            const Mat4 lightView = Mat4::LookAt(lightPos, center, up);
            const Mat4 lightProj = Mat4::Ortho(-extent, extent, -extent, extent, 0.1f, 102.0f);
            out.lightViewProj = lightProj * lightView;
            out.shadowActive = true;
        }
        if (!out.transparent.empty()) {
            std::stable_sort(out.transparent.begin(), out.transparent.end(),
                             [](const DrawItemVk& a, const DrawItemVk& b) {
                                 return a.distSq > b.distSq;
                             });
        }
    }

    void WriteUbo(const FrameData& fd, const Mat4& vkViewProj, const Mat4& vkLightVP) {
        FrameUbo u{};
        std::memcpy(u.viewProj, vkViewProj.m, sizeof(u.viewProj));
        std::memcpy(u.lightViewProj, vkLightVP.m, sizeof(u.lightViewProj));
        u.cameraPos[0] = fd.cameraPos.x;
        u.cameraPos[1] = fd.cameraPos.y;
        u.cameraPos[2] = fd.cameraPos.z;
        u.cameraPos[3] = 1.0f;
        u.lightDir[0] = fd.lightDirToLight.x;
        u.lightDir[1] = fd.lightDirToLight.y;
        u.lightDir[2] = fd.lightDirToLight.z;
        u.lightDir[3] = 0.0f;
        u.lightColor[0] = fd.lightColor.x;
        u.lightColor[1] = fd.lightColor.y;
        u.lightColor[2] = fd.lightColor.z;
        u.lightColor[3] = 1.0f;
        u.fogColor[0] = fd.fogColor.x;
        u.fogColor[1] = fd.fogColor.y;
        u.fogColor[2] = fd.fogColor.z;
        u.fogColor[3] = 1.0f;
        for (int i = 0; i < 4; ++i) {
            u.pointPos[i][0] = fd.pointPos[i].x;
            u.pointPos[i][1] = fd.pointPos[i].y;
            u.pointPos[i][2] = fd.pointPos[i].z;
            u.pointPos[i][3] = 1.0f;
            u.pointColorRadius[i][0] = fd.pointColorRadius[i].x;
            u.pointColorRadius[i][1] = fd.pointColorRadius[i].y;
            u.pointColorRadius[i][2] = fd.pointColorRadius[i].z;
            u.pointColorRadius[i][3] = fd.pointColorRadius[i].w;
        }
        u.params[0] = 0.012f;                         // fog density
        u.params[1] = fd.shadowActive ? 1.0f : 0.0f;  // shadow enabled
        u.params[2] = static_cast<float>(fd.pointCount);
        u.params[3] = 1.0f / static_cast<float>(kShadowSize); // shadow PCF texel size
        if (frameMapped != nullptr) std::memcpy(frameMapped, &u, sizeof(u));
    }

    // ---- recording ------------------------------------------------------------------------
    void RecordShadowPass(VkCommandBuffer cmd, const FrameData& fd) const {
        vk::Api& a = api();
        VkClearValue cv{};
        cv.depthStencil.depth = 1.0f;
        cv.depthStencil.stencil = 0;
        VkRenderPassBeginInfo rp{};
        rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rp.renderPass = shadowPass;
        rp.framebuffer = shadowFbo;
        rp.renderArea = {{0, 0}, {static_cast<uint32_t>(kShadowSize), static_cast<uint32_t>(kShadowSize)}};
        rp.clearValueCount = 1;
        rp.pClearValues = &cv;
        a.CmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport vp{0.0f, 0.0f, static_cast<float>(kShadowSize), static_cast<float>(kShadowSize), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {static_cast<uint32_t>(kShadowSize), static_cast<uint32_t>(kShadowSize)}};
        a.CmdSetViewport(cmd, 0, 1, &vp);
        a.CmdSetScissor(cmd, 0, 1, &sc);
        a.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthPipe);
        VkDescriptorSet set = seedSet;
        a.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthLayout, 0, 1, &set, 0, nullptr);
        const VkDeviceSize zeroOffset = 0;
        for (const DrawItemVk& item : fd.opaque) {
            DepthPush push{};
            std::memcpy(push.model, item.model.m, sizeof(push.model));
            a.CmdPushConstants(cmd, depthLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);
            a.CmdBindVertexBuffers(cmd, 0, 1, &item.vbo, &zeroOffset);
            a.CmdBindIndexBuffer(cmd, item.ibo, 0, VK_INDEX_TYPE_UINT32);
            a.CmdDrawIndexed(cmd, static_cast<uint32_t>(item.indexCount), 1, 0, 0, 0);
        }
        a.CmdEndRenderPass(cmd);
    }

    void DrawLitItems(VkCommandBuffer cmd, VkPipeline pipe, const std::vector<DrawItemVk>& items,
                      FrameData& fd) const {
        vk::Api& a = api();
        a.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        const VkDeviceSize zeroOffset = 0;
        for (const DrawItemVk& item : items) {
            LitPush push{};
            std::memcpy(push.model, item.model.m, sizeof(push.model));
            push.color[0] = item.color.x;
            push.color[1] = item.color.y;
            push.color[2] = item.color.z;
            push.color[3] = item.color.w;
            push.material[0] = item.emissive;
            push.material[1] = item.metallic;
            push.material[2] = item.roughness;
            push.material[3] = item.textured ? 1.0f : 0.0f;
            push.uvTiling[0] = item.uvTiling.x;
            push.uvTiling[1] = item.uvTiling.y;
            push.uvOffset[0] = item.uvOffset.x;
            push.uvOffset[1] = item.uvOffset.y;
            a.CmdPushConstants(cmd, litLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof(push), &push);
            VkDescriptorSet set = item.set != VK_NULL_HANDLE ? item.set : seedSet;
            a.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, litLayout, 0, 1, &set, 0,
                                    nullptr);
            a.CmdBindVertexBuffers(cmd, 0, 1, &item.vbo, &zeroOffset);
            a.CmdBindIndexBuffer(cmd, item.ibo, 0, VK_INDEX_TYPE_UINT32);
            a.CmdDrawIndexed(cmd, static_cast<uint32_t>(item.indexCount), 1, 0, 0, 0);
            ++fd.stats.drawCalls;
            ++fd.stats.meshes;
            fd.stats.triangles += item.indexCount / 3;
        }
    }

    void RecordSceneDraws(VkCommandBuffer cmd, FrameData& fd, const PipelineSet& pipes,
                          uint32_t width, uint32_t height, bool drawGrid) const {
        vk::Api& a = api();
        VkViewport vp{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {width, height}};
        a.CmdSetViewport(cmd, 0, 1, &vp);
        a.CmdSetScissor(cmd, 0, 1, &sc);
        if (!fd.orthographic && pipes.sky != VK_NULL_HANDLE && skyLayout != VK_NULL_HANDLE) {
            SkyPush sp{};
            sp.camPosAspect[0] = fd.cameraPos.x;
            sp.camPosAspect[1] = fd.cameraPos.y;
            sp.camPosAspect[2] = fd.cameraPos.z;
            sp.camPosAspect[3] = fd.aspect;
            sp.forwardTan[0] = fd.camFwd.x;
            sp.forwardTan[1] = fd.camFwd.y;
            sp.forwardTan[2] = fd.camFwd.z;
            sp.forwardTan[3] = fd.tanHalfFov;
            sp.zenith[0] = fd.skyZenith.x;
            sp.zenith[1] = fd.skyZenith.y;
            sp.zenith[2] = fd.skyZenith.z;
            sp.horizon[0] = fd.skyHorizon.x;
            sp.horizon[1] = fd.skyHorizon.y;
            sp.horizon[2] = fd.skyHorizon.z;
            sp.sunDir[0] = fd.lightDirToLight.x;
            sp.sunDir[1] = fd.lightDirToLight.y;
            sp.sunDir[2] = fd.lightDirToLight.z;
            sp.sunColor[0] = std::min(fd.lightColor.x, 1.5f);
            sp.sunColor[1] = std::min(fd.lightColor.y, 1.5f);
            sp.sunColor[2] = std::min(fd.lightColor.z, 1.5f);
            a.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.sky);
            a.CmdPushConstants(cmd, skyLayout,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(sp), &sp);
            a.CmdDraw(cmd, 3, 1, 0, 0);
            ++fd.stats.drawCalls;
        }
        DrawLitItems(cmd, pipes.litOpaque, fd.opaque, fd);
        if (!fd.transparent.empty()) {
            DrawLitItems(cmd, pipes.litTransparent, fd.transparent, fd);
        }
        // Ground grid (editor viewport).
        if (drawGrid && gridBuf != VK_NULL_HANDLE && pipes.line != VK_NULL_HANDLE) {
            a.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.line);
            VkDescriptorSet set = seedSet;
            a.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, lineLayout, 0, 1, &set, 0,
                                    nullptr);
            const VkDeviceSize zeroOffset = 0;
            a.CmdBindVertexBuffers(cmd, 0, 1, &gridBuf, &zeroOffset);
            if (gridMinorVerts > 0) {
                LinePush push{};
                push.color[0] = 0.55f;
                push.color[1] = 0.62f;
                push.color[2] = 0.72f;
                push.color[3] = 0.16f;
                push.offset[0] = 0.0f;
                push.offset[1] = 0.02f;
                push.offset[2] = 0.0f;
                push.offset[3] = 0.0f;
                a.CmdPushConstants(cmd, lineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                   0, sizeof(push), &push);
                a.CmdDraw(cmd, static_cast<uint32_t>(gridMinorVerts), 1, 0, 0);
            }
            if (gridMajorCount > 0) {
                LinePush push{};
                push.color[0] = 0.55f;
                push.color[1] = 0.7f;
                push.color[2] = 0.9f;
                push.color[3] = 0.32f;
                push.offset[0] = 0.0f;
                push.offset[1] = 0.02f;
                push.offset[2] = 0.0f;
                push.offset[3] = 0.0f;
                a.CmdPushConstants(cmd, lineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                   0, sizeof(push), &push);
                a.CmdDraw(cmd, static_cast<uint32_t>(gridMajorCount), 1,
                          static_cast<uint32_t>(gridMajorFrom), 0);
            }
        }
    }

    void Shutdown() {
        VulkanContext& ctx = VulkanContext::Get();
        vk::Api& a = api();
        VkDevice dev = ctx.GetDevice();
        const bool alive = ctx.IsActive() && dev != VK_NULL_HANDLE;
        if (alive) a.DeviceWaitIdle(dev);
        ReleasePreview(alive);
        ReleaseTextures(alive);
        ReleaseMeshes(alive);
        customMats.clear();
        if (alive) {
            DestroyPipelineSet(mainPipes, true);
            if (depthPipe != VK_NULL_HANDLE) a.DestroyPipeline(dev, depthPipe, nullptr);
            depthPipe = VK_NULL_HANDLE;
            if (gridBuf != VK_NULL_HANDLE || gridMem != VK_NULL_HANDLE) {
                ctx.DestroyBuffer(gridBuf, gridMem);
            }
            gridBuf = VK_NULL_HANDLE;
            gridMem = VK_NULL_HANDLE;
            if (frameUbo != VK_NULL_HANDLE || frameUboMem != VK_NULL_HANDLE) {
                if (frameUboMem != VK_NULL_HANDLE && frameMapped != nullptr) {
                    a.UnmapMemory(dev, frameUboMem);
                }
                ctx.DestroyBuffer(frameUbo, frameUboMem);
            }
            frameUbo = VK_NULL_HANDLE;
            frameUboMem = VK_NULL_HANDLE;
            frameMapped = nullptr;
            if (seedSet != VK_NULL_HANDLE && descPool != VK_NULL_HANDLE) {
                a.FreeDescriptorSets(dev, descPool, 1, &seedSet);
            }
            seedSet = VK_NULL_HANDLE;
            if (whiteView != VK_NULL_HANDLE) a.DestroyImageView(dev, whiteView, nullptr);
            whiteView = VK_NULL_HANDLE;
            ctx.DestroyImage(whiteImage, whiteMem);
            whiteImage = VK_NULL_HANDLE;
            whiteMem = VK_NULL_HANDLE;
            if (shadowFbo != VK_NULL_HANDLE) a.DestroyFramebuffer(dev, shadowFbo, nullptr);
            shadowFbo = VK_NULL_HANDLE;
            if (shadowPass != VK_NULL_HANDLE) a.DestroyRenderPass(dev, shadowPass, nullptr);
            shadowPass = VK_NULL_HANDLE;
            if (shadowView != VK_NULL_HANDLE) a.DestroyImageView(dev, shadowView, nullptr);
            shadowView = VK_NULL_HANDLE;
            ctx.DestroyImage(shadowImage, shadowMem);
            shadowImage = VK_NULL_HANDLE;
            shadowMem = VK_NULL_HANDLE;
            if (litVs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, litVs, nullptr);
            if (litFs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, litFs, nullptr);
            if (depthVs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, depthVs, nullptr);
            if (depthFs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, depthFs, nullptr);
            if (lineVs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, lineVs, nullptr);
            if (lineFs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, lineFs, nullptr);
            if (skyVs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, skyVs, nullptr);
            if (skyFs != VK_NULL_HANDLE) a.DestroyShaderModule(dev, skyFs, nullptr);
            litVs = VK_NULL_HANDLE;
            litFs = VK_NULL_HANDLE;
            depthVs = VK_NULL_HANDLE;
            depthFs = VK_NULL_HANDLE;
            lineVs = VK_NULL_HANDLE;
            lineFs = VK_NULL_HANDLE;
            skyVs = VK_NULL_HANDLE;
            skyFs = VK_NULL_HANDLE;
            if (skyLayout != VK_NULL_HANDLE) a.DestroyPipelineLayout(dev, skyLayout, nullptr);
            skyLayout = VK_NULL_HANDLE;
            if (litLayout != VK_NULL_HANDLE) a.DestroyPipelineLayout(dev, litLayout, nullptr);
            if (depthLayout != VK_NULL_HANDLE) a.DestroyPipelineLayout(dev, depthLayout, nullptr);
            if (lineLayout != VK_NULL_HANDLE) a.DestroyPipelineLayout(dev, lineLayout, nullptr);
            litLayout = VK_NULL_HANDLE;
            depthLayout = VK_NULL_HANDLE;
            lineLayout = VK_NULL_HANDLE;
            if (descPool != VK_NULL_HANDLE) a.DestroyDescriptorPool(dev, descPool, nullptr);
            descPool = VK_NULL_HANDLE;
            if (setLayout != VK_NULL_HANDLE) a.DestroyDescriptorSetLayout(dev, setLayout, nullptr);
            setLayout = VK_NULL_HANDLE;
            if (repeatLinear != VK_NULL_HANDLE) a.DestroySampler(dev, repeatLinear, nullptr);
            if (clampLinear != VK_NULL_HANDLE) a.DestroySampler(dev, clampLinear, nullptr);
            if (nearestClamp != VK_NULL_HANDLE) a.DestroySampler(dev, nearestClamp, nullptr);
            repeatLinear = VK_NULL_HANDLE;
            clampLinear = VK_NULL_HANDLE;
            nearestClamp = VK_NULL_HANDLE;
        } else {
            // Device already gone: drop handles without Vulkan calls.
            mainPipes = PipelineSet{};
            previewPipes = PipelineSet{};
            depthPipe = VK_NULL_HANDLE;
            gridBuf = VK_NULL_HANDLE;
            gridMem = VK_NULL_HANDLE;
            frameUbo = VK_NULL_HANDLE;
            frameUboMem = VK_NULL_HANDLE;
            seedSet = VK_NULL_HANDLE;
            whiteImage = VK_NULL_HANDLE;
            whiteMem = VK_NULL_HANDLE;
            whiteView = VK_NULL_HANDLE;
            shadowFbo = VK_NULL_HANDLE;
            shadowPass = VK_NULL_HANDLE;
            shadowView = VK_NULL_HANDLE;
            shadowImage = VK_NULL_HANDLE;
            shadowMem = VK_NULL_HANDLE;
            litVs = VK_NULL_HANDLE;
            litFs = VK_NULL_HANDLE;
            depthVs = VK_NULL_HANDLE;
            depthFs = VK_NULL_HANDLE;
            lineVs = VK_NULL_HANDLE;
            lineFs = VK_NULL_HANDLE;
            skyVs = VK_NULL_HANDLE;
            skyFs = VK_NULL_HANDLE;
            skyLayout = VK_NULL_HANDLE;
            litLayout = VK_NULL_HANDLE;
            depthLayout = VK_NULL_HANDLE;
            lineLayout = VK_NULL_HANDLE;
            descPool = VK_NULL_HANDLE;
            setLayout = VK_NULL_HANDLE;
            repeatLinear = VK_NULL_HANDLE;
            clampLinear = VK_NULL_HANDLE;
            nearestClamp = VK_NULL_HANDLE;
            frameMapped = nullptr;
        }
        initialized = false;
    }
};

} // namespace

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

bool RenderIntoActiveFrame(void* state, Scene& scene, const Mat4& view, const Mat4& proj,
                           int width, int height, bool drawGrid, RenderStats* outStats,
                           const Vec4* clearColorOverride) {
    State* sp = static_cast<State*>(state);
    if (sp == nullptr) return false;
    State& s = *sp;
    VulkanContext& ctx = VulkanContext::Get();
    if (!s.initialized || !ctx.IsActive() || !ctx.IsInFrame() || width <= 0 || height <= 0) {
        return false;
    }
    VkCommandBuffer cmd = ctx.GetCommandBuffer();
    const Vec4 clear = clearColorOverride != nullptr ? *clearColorOverride
                                                     : Vec4{0.045f, 0.055f, 0.075f, 1.0f};
    FrameData fd;
    s.CollectFrame(scene, view, proj, clear, fd);
    const Mat4 vkViewProj = ToVkClip(proj * view);
    // The shadow pass must be recorded before the main render pass opens.
    const bool canShadow = fd.shadowActive && !ctx.IsInMainPass();
    fd.shadowActive = canShadow;
    const Mat4 vkLightVP = canShadow ? ToVkClip(fd.lightViewProj) : Mat4();
    s.WriteUbo(fd, vkViewProj, vkLightVP);
    if (canShadow) s.RecordShadowPass(cmd, fd);
    if (!ctx.IsInMainPass()) {
        if (!ctx.BeginMainPass()) return false;
    }
    const uint32_t ew = static_cast<uint32_t>(ctx.Width());
    const uint32_t eh = static_cast<uint32_t>(ctx.Height());
    if (ew == 0 || eh == 0) return false;
    const uint32_t dw = std::min(static_cast<uint32_t>(width), ew);
    const uint32_t dh = std::min(static_cast<uint32_t>(height), eh);
    s.RecordSceneDraws(cmd, fd, s.mainPipes, dw, dh, drawGrid);
    s.lastStats = fd.stats;
    if (outStats != nullptr) *outStats = fd.stats;
    return true;
}

unsigned long long RenderToTexture(void* state, Scene& scene, const Mat4& view, const Mat4& proj,
                                   int width, int height, bool drawGrid, RenderStats* outStats,
                                   const Vec4* clearColorOverride) {
    State* sp = static_cast<State*>(state);
    if (sp == nullptr) return 0;
    State& s = *sp;
    VulkanContext& ctx = VulkanContext::Get();
    if (!s.initialized || !ctx.IsActive()) return 0;
    if (!s.EnsurePreviewTarget(width, height)) return 0;
    vk::Api& a = s.api();
    VkDevice dev = ctx.GetDevice();
    const Vec4 clear = clearColorOverride != nullptr ? *clearColorOverride
                                                     : Vec4{0.045f, 0.055f, 0.075f, 1.0f};
    FrameData fd;
    s.CollectFrame(scene, view, proj, clear, fd);
    const Mat4 vkViewProj = ToVkClip(proj * view);
    const Mat4 vkLightVP = fd.shadowActive ? ToVkClip(fd.lightViewProj) : Mat4();
    s.WriteUbo(fd, vkViewProj, vkLightVP);

    if (a.ResetCommandBuffer(s.previewCmd, 0) != VK_SUCCESS) return 0;
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (a.BeginCommandBuffer(s.previewCmd, &bi) != VK_SUCCESS) return 0;

    if (fd.shadowActive) s.RecordShadowPass(s.previewCmd, fd);

    VkClearValue clears[2]{};
    clears[0].color.float32[0] = clear.x;
    clears[0].color.float32[1] = clear.y;
    clears[0].color.float32[2] = clear.z;
    clears[0].color.float32[3] = clear.w;
    clears[1].depthStencil.depth = 1.0f;
    clears[1].depthStencil.stencil = 0;
    VkRenderPassBeginInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp.renderPass = s.previewPass;
    rp.framebuffer = s.previewFbo;
    rp.renderArea = {{0, 0}, {static_cast<uint32_t>(width), static_cast<uint32_t>(height)}};
    rp.clearValueCount = 2;
    rp.pClearValues = clears;
    a.CmdBeginRenderPass(s.previewCmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
    s.RecordSceneDraws(s.previewCmd, fd, s.previewPipes, static_cast<uint32_t>(width),
                       static_cast<uint32_t>(height), drawGrid);
    a.CmdEndRenderPass(s.previewCmd);
    if (a.EndCommandBuffer(s.previewCmd) != VK_SUCCESS) return 0;

    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &s.previewCmd;
    a.ResetFences(dev, 1, &s.previewFence);
    if (a.QueueSubmit(ctx.GetQueue(), 1, &si, s.previewFence) != VK_SUCCESS) return 0;
    a.WaitForFences(dev, 1, &s.previewFence, VK_TRUE, UINT64_MAX);

    s.lastStats = fd.stats;
    if (outStats != nullptr) *outStats = fd.stats;
    return s.previewTexHandle;
}

void ReleasePreview(void* state) {
    State* s = static_cast<State*>(state);
    if (s == nullptr) return;
    s->ReleasePreview(VulkanContext::Get().IsActive());
}

int PreviewWidth(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr ? s->previewW : 0;
}

int PreviewHeight(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr ? s->previewH : 0;
}

RenderStats LastStats(const void* state) {
    const State* s = static_cast<const State*>(state);
    return s != nullptr ? s->lastStats : RenderStats{};
}

} // namespace ge::vkscene

#endif // GE_HAVE_VULKAN