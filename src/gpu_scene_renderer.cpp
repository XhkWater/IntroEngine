#include "gpu_scene_renderer.h"

#include "log.h"
#include "platform.h"
#include "player_scene_frag.h"
#include "player_scene_vert.h"
#include "player_shadow_frag.h"
#include "player_shadow_vert.h"
#include "scene.h"
#include "scene_material.h"
#include "scene_texture.h"
#include "vk_context.h"

#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

namespace intro {
namespace {

constexpr size_t kMinVertexBytes = 256u * 1024u;
constexpr uint32_t kMaxTextureEntries = 128u;
constexpr size_t kTextureSoftLimit = 64u;

struct ScenePushConstants {
    float viewProjection[16]; // column-major for GLSL
    float camera[4];          // perspective: eye.xyz + 1; ortho: toward-viewer xyz + 0
    float lightInfo[4];       // x = scene light count
    float material[4];        // metallic, smoothness, emission.r, emission.g
    float material2[4];       // emission.b, reserved...
};
static_assert(sizeof(ScenePushConstants) == 128, "push constants must stay within 128 bytes");

Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale3(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize3(const Vec3& v) {
    const float length = std::sqrt(Dot3(v, v));
    return length > 1.0e-12f ? Scale3(v, 1.0f / length) : Vec3{};
}

Vec3 WorldPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

float Determinant3(const Mat4& m) {
    return m.m[0][0] * (m.m[1][1] * m.m[2][2] - m.m[1][2] * m.m[2][1]) -
           m.m[0][1] * (m.m[1][0] * m.m[2][2] - m.m[1][2] * m.m[2][0]) +
           m.m[0][2] * (m.m[1][0] * m.m[2][1] - m.m[1][1] * m.m[2][0]);
}

void MulRowMajor(const float a[16], const float b[16], float out[16]) {
    float result[16]{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[row * 4 + k] * b[k * 4 + col];
            }
            result[row * 4 + col] = sum;
        }
    }
    std::memcpy(out, result, sizeof(result));
}

void BuildViewProjection(const GpuSceneCamera& camera, float aspect,
                         float columnMajor[16]) {
    const float r[3] = {camera.right.x, camera.right.y, camera.right.z};
    const float u[3] = {camera.up.x, camera.up.y, camera.up.z};
    const float f[3] = {camera.forward.x, camera.forward.y, camera.forward.z};
    const float view[16] = {
        r[0], r[1], r[2], -Dot3(camera.right, camera.eye),
        u[0], u[1], u[2], -Dot3(camera.up, camera.eye),
        f[0], f[1], f[2], -Dot3(camera.forward, camera.eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float projection[16]{};
    const float nearPlane = std::max(camera.nearPlane, 1.0e-4f);
    const float farPlane = std::max(camera.farPlane, nearPlane + 1.0e-4f);
    if (camera.perspective) {
        const float tanHalf = std::max(camera.tanHalfFov, 1.0e-4f);
        projection[0] = 1.0f / (tanHalf * aspect);
        projection[5] = -1.0f / tanHalf;
        projection[10] = farPlane / (farPlane - nearPlane);
        projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
        projection[14] = 1.0f;
    } else {
        const float ortho = std::max(camera.orthoSize, 1.0e-4f);
        projection[0] = 1.0f / (ortho * aspect);
        projection[5] = -1.0f / ortho;
        projection[10] = 1.0f / (farPlane - nearPlane);
        projection[11] = -nearPlane / (farPlane - nearPlane);
        projection[15] = 1.0f;
    }
    float rowMajor[16]{};
    MulRowMajor(projection, view, rowMajor);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

void StoreColumnMajor(const float rowMajor[16], float columnMajor[16]) {
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

// Builds an orthonormal camera basis around a light's emission axis. Scene
// geometry is Z-up, so +Z is the natural up reference except for near-vertical
// lights.
void BuildLightBasis(const Vec3& forward, Vec3& right, Vec3& up) {
    Vec3 reference = std::fabs(forward.z) < 0.999f ? Vec3{0.0f, 0.0f, 1.0f}
                                                    : Vec3{0.0f, 1.0f, 0.0f};
    right = Normalize3(Cross3(forward, reference));
    if (Dot3(right, right) < 0.5f) {
        right = Normalize3(Cross3(forward, Vec3{1.0f, 0.0f, 0.0f}));
    }
    up = Normalize3(Cross3(right, forward));
    if (Dot3(up, up) < 0.5f) {
        up = {0.0f, 0.0f, 1.0f};
    }
}

// `projectionRowMajor` is built with the same flipped-Y convention as
// BuildViewProjection: y_ndc = -y_view / size. The light view is then combined
// and transposed to the column-major layout consumed by GLSL.
void BuildShadowViewProjection(const Vec3& eye, const Vec3& right, const Vec3& up,
                               const Vec3& forward, const float projectionRowMajor[16],
                               float outColumnMajor[16]) {
    const float view[16] = {
        right.x, right.y, right.z, -Dot3(right, eye),
        up.x, up.y, up.z, -Dot3(up, eye),
        forward.x, forward.y, forward.z, -Dot3(forward, eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float rowMajor[16]{};
    MulRowMajor(projectionRowMajor, view, rowMajor);
    StoreColumnMajor(rowMajor, outColumnMajor);
}

Vec3 NormalizeOr(const Vec3& value, const Vec3& fallback) {
    const Vec3 normalized = Normalize3(value);
    return Dot3(normalized, normalized) > 0.5f ? normalized : fallback;
}

std::vector<int> BuildFaceRendererOwners(const SceneObject& object) {
    if (!object.mesh.has_value() || object.meshRenderers.empty()) {
        return {};
    }
    const size_t polygonCount = object.mesh->polygons.size();
    std::vector<int> owners(polygonCount, 0);
    std::vector<bool> claimed(polygonCount, false);
    for (size_t renderer = 0; renderer < object.meshRenderers.size(); ++renderer) {
        for (uint32_t face : object.meshRenderers[renderer].faces) {
            if (face < polygonCount && !claimed[face]) {
                claimed[face] = true;
                owners[face] = static_cast<int>(renderer);
            }
        }
    }
    return owners;
}

Vec3 PolygonWorldNormal(const SceneMesh& mesh, const std::vector<uint32_t>& polygon,
                        const Mat4& world, float determinantSign) {
    Vec3 normal{};
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i) {
        const uint32_t cornerA = polygon[i];
        const uint32_t cornerB = polygon[(i + 1) % count];
        if (cornerA >= mesh.vertices.size() || cornerB >= mesh.vertices.size()) {
            return {};
        }
        const Vec3 a = WorldPoint(world, mesh.vertices[cornerA]);
        const Vec3 b = WorldPoint(world, mesh.vertices[cornerB]);
        normal.x += (a.y - b.y) * (a.z + b.z);
        normal.y += (a.z - b.z) * (a.x + b.x);
        normal.z += (a.x - b.x) * (a.y + b.y);
    }
    return Normalize3(Scale3(normal, determinantSign));
}

} // namespace

GpuSceneRenderer::GpuSceneRenderer(VulkanContext& context) : context_(context) {}

GpuSceneRenderer::~GpuSceneRenderer() { Shutdown(); }

bool GpuSceneRenderer::Initialize() {
    if (context_.device == VK_NULL_HANDLE) {
        LogError("GPU scene renderer needs an initialized Vulkan device");
        return false;
    }
    if (initialized_) {
        return true;
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo setLayoutInfo{};
    setLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setLayoutInfo.bindingCount = 1;
    setLayoutInfo.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(context_.device, &setLayoutInfo, nullptr,
                                    &descriptorSetLayout_) != VK_SUCCESS) {
        LogError("Could not create the player scene material descriptor layout");
        Shutdown();
        return false;
    }

    VkDescriptorSetLayoutBinding lightingBindings[2]{};
    lightingBindings[0].binding = 0;
    lightingBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    lightingBindings[0].descriptorCount = 1;
    lightingBindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    lightingBindings[1].binding = 1;
    lightingBindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    lightingBindings[1].descriptorCount = 1;
    lightingBindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo lightingLayoutInfo{};
    lightingLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    lightingLayoutInfo.bindingCount = 2;
    lightingLayoutInfo.pBindings = lightingBindings;
    if (vkCreateDescriptorSetLayout(context_.device, &lightingLayoutInfo, nullptr,
                                    &lightingSetLayout_) != VK_SUCCESS) {
        LogError("Could not create the player scene lighting descriptor layout");
        Shutdown();
        return false;
    }

    VkDescriptorPoolSize poolSizes[2]{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[0].descriptorCount = kMaxTextureEntries + kFramesInFlight;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    poolSizes[1].descriptorCount = kFramesInFlight;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = kMaxTextureEntries + kFramesInFlight;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(context_.device, &poolInfo, nullptr, &descriptorPool_) !=
        VK_SUCCESS) {
        LogError("Could not create the player scene material descriptor pool");
        Shutdown();
        return false;
    }

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_TRANSPARENT_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    if (vkCreateSampler(context_.device, &samplerInfo, nullptr, &sampler_) != VK_SUCCESS) {
        LogError("Could not create the player scene material sampler");
        Shutdown();
        return false;
    }

    VkSamplerCreateInfo shadowSamplerInfo = samplerInfo;
    shadowSamplerInfo.compareEnable = VK_TRUE;
    shadowSamplerInfo.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    shadowSamplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    shadowSamplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    shadowSamplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(context_.device, &shadowSamplerInfo, nullptr, &shadowSampler_) !=
        VK_SUCCESS) {
        LogError("Could not create the player scene shadow sampler");
        Shutdown();
        return false;
    }

    frames_.resize(kFramesInFlight);
    solidTexture_ = MakeSceneTextureFromRGBA("PlayerSolidWhite", 1, 1,
                                             std::vector<uint8_t>{255, 255, 255, 255});
    previewTexture_ = MakeBuiltinSceneTexture("uv_grid");
    if (!solidTexture_ || !previewTexture_) {
        LogError("Could not create the player scene fallback textures");
        Shutdown();
        return false;
    }

    if (!CreateRenderPass() || !CreatePipeline() || !CreateShadowRenderPass() ||
        !CreateShadowPipeline()) {
        Shutdown();
        return false;
    }
    initialized_ = true;
    return true;
}

bool GpuSceneRenderer::CreateRenderPass() {
    VkAttachmentDescription attachments[2]{};
    attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachments[1].format = VK_FORMAT_D32_SFLOAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference depthRef{};
    depthRef.attachment = 1;
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    if (vkCreateRenderPass(context_.device, &info, nullptr, &renderPass_) != VK_SUCCESS) {
        LogError("Could not create the player GPU scene render pass");
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreatePipeline() {
    VkShaderModule vertexModule =
        [&]() {
            VkShaderModuleCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = sizeof(kPlayerSceneVertSpirv);
            info.pCode = reinterpret_cast<const uint32_t*>(kPlayerSceneVertSpirv);
            VkShaderModule module = VK_NULL_HANDLE;
            if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
                return static_cast<VkShaderModule>(VK_NULL_HANDLE);
            }
            return module;
        }();
    VkShaderModule fragmentModule =
        [&]() {
            VkShaderModuleCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = sizeof(kPlayerSceneFragSpirv);
            info.pCode = reinterpret_cast<const uint32_t*>(kPlayerSceneFragSpirv);
            VkShaderModule module = VK_NULL_HANDLE;
            if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
                return static_cast<VkShaderModule>(VK_NULL_HANDLE);
            }
            return module;
        }();
    if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
        LogError("Could not create the player GPU scene shader modules");
        if (vertexModule) vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(ScenePushConstants);
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    const VkDescriptorSetLayout setLayouts[2] = {descriptorSetLayout_, lightingSetLayout_};
    layoutInfo.setLayoutCount = 2;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context_.device, &layoutInfo, nullptr, &pipelineLayout_) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU scene pipeline layout");
        vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SceneVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = offsetof(SceneVertex, px);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = offsetof(SceneVertex, nx);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(SceneVertex, u);
    attributes[3].location = 3;
    attributes[3].binding = 0;
    attributes[3].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[3].offset = offsetof(SceneVertex, r);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 4;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blendAttachment;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamicState;
    info.layout = pipelineLayout_;
    info.renderPass = renderPass_;
    info.subpass = 0;
    const VkResult result =
        vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    vkDestroyShaderModule(context_.device, vertexModule, nullptr);
    vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        LogError("Could not create the player GPU scene pipeline (%d)", static_cast<int>(result));
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreateShadowRenderPass() {
    VkAttachmentDescription depth{};
    depth.format = VK_FORMAT_D32_SFLOAT;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    // EnsureTargets transitions every layer to SHADER_READ_ONLY once at
    // creation. A descriptor covers the whole array, so unused layers must
    // already be in the layout named by the sampler even when no shadow light
    // ever touches them.
    depth.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    depth.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentReference depthRef{};
    depthRef.attachment = 0;
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 0;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                              VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1;
    info.pAttachments = &depth;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    if (vkCreateRenderPass(context_.device, &info, nullptr, &shadowRenderPass_) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map render pass");
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreateShadowPipeline() {
    auto makeModule = [&](const unsigned char* code, size_t size) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = size;
        info.pCode = reinterpret_cast<const uint32_t*>(code);
        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
            return static_cast<VkShaderModule>(VK_NULL_HANDLE);
        }
        return module;
    };
    VkShaderModule vertexModule = makeModule(kPlayerShadowVertSpirv,
                                             sizeof(kPlayerShadowVertSpirv));
    VkShaderModule fragmentModule = makeModule(kPlayerShadowFragSpirv,
                                               sizeof(kPlayerShadowFragSpirv));
    if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
        LogError("Could not create the player shadow-map shader modules");
        if (vertexModule) vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = 64;
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context_.device, &layoutInfo, nullptr,
                               &shadowPipelineLayout_) != VK_SUCCESS) {
        LogError("Could not create the player shadow-map pipeline layout");
        vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SceneVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription positionAttribute{};
    positionAttribute.location = 0;
    positionAttribute.binding = 0;
    positionAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
    positionAttribute.offset = offsetof(SceneVertex, px);
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 1;
    vertexInput.pVertexAttributeDescriptions = &positionAttribute;
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;
    // Slope-scaled depth bias is required because the player uses shadow maps,
    // while the editor ray-casts exact geometry. Without it a sloped receiver
    // partially occludes itself across neighbouring shadow texels (acne).
    rasterization.depthBiasEnable = VK_TRUE;
    rasterization.depthBiasConstantFactor = 1.0f;
    rasterization.depthBiasSlopeFactor = 1.5f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamicState;
    info.layout = shadowPipelineLayout_;
    info.renderPass = shadowRenderPass_;
    info.subpass = 0;
    const VkResult result = vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1,
                                                      &info, nullptr, &shadowPipeline_);
    vkDestroyShaderModule(context_.device, vertexModule, nullptr);
    vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        LogError("Could not create the player shadow-map pipeline (%d)",
                 static_cast<int>(result));
        return false;
    }
    return true;
}

bool GpuSceneRenderer::UpdateLightingSet(FrameResources& frame) {
    if (frame.lightingSet == VK_NULL_HANDLE || frame.lightBuffer == VK_NULL_HANDLE ||
        frame.shadowView == VK_NULL_HANDLE) {
        return false;
    }
    VkDescriptorBufferInfo bufferInfo{};
    bufferInfo.buffer = frame.lightBuffer;
    bufferInfo.offset = 0;
    bufferInfo.range = VK_WHOLE_SIZE;
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = shadowSampler_;
    imageInfo.imageView = frame.shadowView;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = frame.lightingSet;
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].descriptorCount = 1;
    writes[0].pBufferInfo = &bufferInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = frame.lightingSet;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].descriptorCount = 1;
    writes[1].pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context_.device, 2, writes, 0, nullptr);
    return true;
}

bool GpuSceneRenderer::CreateLightingSet(FrameResources& frame) {
    if (frame.lightingSet != VK_NULL_HANDLE) {
        return UpdateLightingSet(frame);
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = descriptorPool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &lightingSetLayout_;
    if (vkAllocateDescriptorSets(context_.device, &allocate, &frame.lightingSet) !=
        VK_SUCCESS) {
        LogError("Could not allocate the player scene lighting descriptor set");
        frame.lightingSet = VK_NULL_HANDLE;
        return false;
    }
    return UpdateLightingSet(frame);
}

void GpuSceneRenderer::DestroyShadowMap(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_.device;
    for (VkFramebuffer framebuffer : frame.shadowFramebuffers) {
        if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr);
    }
    for (VkImageView layerView : frame.shadowLayerViews) {
        if (layerView) vkDestroyImageView(device, layerView, nullptr);
    }
    if (frame.shadowView) vkDestroyImageView(device, frame.shadowView, nullptr);
    if (frame.shadowImage) vkDestroyImage(device, frame.shadowImage, nullptr);
    if (frame.shadowMemory) vkFreeMemory(device, frame.shadowMemory, nullptr);
    frame.shadowFramebuffers.clear();
    frame.shadowLayerViews.clear();
    frame.shadowView = VK_NULL_HANDLE;
    frame.shadowImage = VK_NULL_HANDLE;
    frame.shadowMemory = VK_NULL_HANDLE;
    frame.shadowLayerCapacity = 0;
}

bool GpuSceneRenderer::EnsureShadowMapCapacity(FrameResources& frame, uint32_t layers) {
    if (layers == 0) {
        layers = 1;
    }
    if (frame.shadowImage != VK_NULL_HANDLE && frame.shadowLayerCapacity >= layers &&
        frame.shadowFramebuffers.size() >= layers) {
        return true;
    }
    if (layers > context_.properties.limits.maxImageArrayLayers) {
        LogError("Player shadow maps need %u layers, but this GPU supports at most %u",
                 layers, context_.properties.limits.maxImageArrayLayers);
        return false;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyShadowMap(frame);

    // One layer per shadow-casting view (six for point lights). All layers of
    // a frame live in one sampled depth array so the fragment shader can pick
    // a light's face without rebinding descriptors. The array grows to the
    // scene's actual requirement; there is no fixed engine-side layer limit.
    VkImageCreateInfo shadowInfo{};
    shadowInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    shadowInfo.imageType = VK_IMAGE_TYPE_2D;
    shadowInfo.format = VK_FORMAT_D32_SFLOAT;
    shadowInfo.extent = {kShadowMapSize, kShadowMapSize, 1};
    shadowInfo.mipLevels = 1;
    shadowInfo.arrayLayers = layers;
    shadowInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    shadowInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    shadowInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                       VK_IMAGE_USAGE_SAMPLED_BIT;
    shadowInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    shadowInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(context_.device, &shadowInfo, nullptr, &frame.shadowImage) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map array (%u layers)", layers);
        DestroyShadowMap(frame);
        return false;
    }
    VkMemoryRequirements shadowRequirements{};
    vkGetImageMemoryRequirements(context_.device, frame.shadowImage, &shadowRequirements);
    VkMemoryAllocateInfo shadowAllocate{};
    shadowAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    shadowAllocate.allocationSize = shadowRequirements.size;
    shadowAllocate.memoryTypeIndex = context_.FindMemoryType(
        shadowRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(context_.device, &shadowAllocate, nullptr, &frame.shadowMemory) !=
            VK_SUCCESS ||
        vkBindImageMemory(context_.device, frame.shadowImage, frame.shadowMemory, 0) !=
            VK_SUCCESS) {
        LogError("Could not allocate the player shadow-map array (%u layers)", layers);
        DestroyShadowMap(frame);
        return false;
    }
    VkImageViewCreateInfo shadowViewInfo{};
    shadowViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    shadowViewInfo.image = frame.shadowImage;
    shadowViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    shadowViewInfo.format = VK_FORMAT_D32_SFLOAT;
    shadowViewInfo.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
    if (vkCreateImageView(context_.device, &shadowViewInfo, nullptr, &frame.shadowView) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map array view");
        DestroyShadowMap(frame);
        return false;
    }
    {
        VkCommandBuffer command = context_.BeginSingleTimeCommands();
        VkImageMemoryBarrier initialBarrier{};
        initialBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        initialBarrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        initialBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        initialBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        initialBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        initialBarrier.image = frame.shadowImage;
        initialBarrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                             nullptr, 1, &initialBarrier);
        context_.EndSingleTimeCommands(command);
    }
    frame.shadowLayerViews.resize(layers, VK_NULL_HANDLE);
    frame.shadowFramebuffers.resize(layers, VK_NULL_HANDLE);
    for (uint32_t layer = 0; layer < layers; ++layer) {
        VkImageViewCreateInfo layerViewInfo = shadowViewInfo;
        layerViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        layerViewInfo.subresourceRange.baseArrayLayer = layer;
        layerViewInfo.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context_.device, &layerViewInfo, nullptr,
                              &frame.shadowLayerViews[layer]) != VK_SUCCESS) {
            LogError("Could not create a player shadow-map layer view");
            DestroyShadowMap(frame);
            return false;
        }
        VkFramebufferCreateInfo shadowFramebufferInfo{};
        shadowFramebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        shadowFramebufferInfo.renderPass = shadowRenderPass_;
        shadowFramebufferInfo.attachmentCount = 1;
        shadowFramebufferInfo.pAttachments = &frame.shadowLayerViews[layer];
        shadowFramebufferInfo.width = kShadowMapSize;
        shadowFramebufferInfo.height = kShadowMapSize;
        shadowFramebufferInfo.layers = 1;
        if (vkCreateFramebuffer(context_.device, &shadowFramebufferInfo, nullptr,
                                &frame.shadowFramebuffers[layer]) != VK_SUCCESS) {
            LogError("Could not create a player shadow-map framebuffer");
            DestroyShadowMap(frame);
            return false;
        }
    }
    frame.shadowLayerCapacity = layers;
    if (frame.lightingSet != VK_NULL_HANDLE && !UpdateLightingSet(frame)) {
        return false;
    }
    return true;
}

void GpuSceneRenderer::DestroyLightBuffer(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_.device;
    if (frame.lightMapped) vkUnmapMemory(device, frame.lightMemory);
    if (frame.lightBuffer) vkDestroyBuffer(device, frame.lightBuffer, nullptr);
    if (frame.lightMemory) vkFreeMemory(device, frame.lightMemory, nullptr);
    frame.lightMapped = nullptr;
    frame.lightBuffer = VK_NULL_HANDLE;
    frame.lightMemory = VK_NULL_HANDLE;
    frame.lightCapacity = 0;
}

bool GpuSceneRenderer::EnsureLightBufferCapacity(FrameResources& frame, size_t lightCount) {
    if (lightCount == 0) {
        lightCount = 1;
    }
    if (frame.lightBuffer != VK_NULL_HANDLE && frame.lightCapacity >= lightCount) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyLightBuffer(frame);

    const VkDeviceSize lightBytes = sizeof(PreparedLight) * lightCount;
    VkBufferCreateInfo lightBufferInfo{};
    lightBufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    lightBufferInfo.size = lightBytes;
    lightBufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    lightBufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &lightBufferInfo, nullptr, &frame.lightBuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player light buffer (%zu lights)", lightCount);
        DestroyLightBuffer(frame);
        return false;
    }
    VkMemoryRequirements lightRequirements{};
    vkGetBufferMemoryRequirements(context_.device, frame.lightBuffer, &lightRequirements);
    VkMemoryAllocateInfo lightAllocate{};
    lightAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    lightAllocate.allocationSize = lightRequirements.size;
    lightAllocate.memoryTypeIndex =
        context_.FindMemoryType(lightRequirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &lightAllocate, nullptr, &frame.lightMemory) !=
            VK_SUCCESS ||
        vkBindBufferMemory(context_.device, frame.lightBuffer, frame.lightMemory, 0) !=
            VK_SUCCESS ||
        vkMapMemory(context_.device, frame.lightMemory, 0, lightRequirements.size, 0,
                    &frame.lightMapped) != VK_SUCCESS) {
        frame.lightMapped = nullptr;
        LogError("Could not map the player light buffer (%zu lights)", lightCount);
        DestroyLightBuffer(frame);
        return false;
    }
    frame.lightCapacity = lightCount;
    if (frame.lightingSet != VK_NULL_HANDLE && !UpdateLightingSet(frame)) {
        return false;
    }
    return true;
}

bool GpuSceneRenderer::EnsureTargets(FrameResources& frame, uint32_t width, uint32_t height) {
    if (frame.colorImage != VK_NULL_HANDLE && frame.framebuffer != VK_NULL_HANDLE &&
        frame.extent.width == width && frame.extent.height == height) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyFrameResources(frame);

    auto createImage = [&](VkFormat format, VkImageUsageFlags usage, VkImage& image,
                           VkDeviceMemory& memory, VkImageView& view,
                           VkImageAspectFlags aspect) {
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent = {width, height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = usage;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(context_.device, &imageInfo, nullptr, &image) != VK_SUCCESS) {
            return false;
        }
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(context_.device, image, &requirements);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex =
            context_.FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vkAllocateMemory(context_.device, &allocate, nullptr, &memory) != VK_SUCCESS) {
            vkDestroyImage(context_.device, image, nullptr);
            image = VK_NULL_HANDLE;
            return false;
        }
        if (vkBindImageMemory(context_.device, image, memory, 0) != VK_SUCCESS) {
            vkFreeMemory(context_.device, memory, nullptr);
            vkDestroyImage(context_.device, image, nullptr);
            memory = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            return false;
        }
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context_.device, &viewInfo, nullptr, &view) != VK_SUCCESS) {
            vkFreeMemory(context_.device, memory, nullptr);
            vkDestroyImage(context_.device, image, nullptr);
            memory = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            return false;
        }
        return true;
    };

    if (!createImage(VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     frame.colorImage, frame.colorMemory, frame.colorView, VK_IMAGE_ASPECT_COLOR_BIT) ||
        !createImage(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                     frame.depthImage, frame.depthMemory, frame.depthView,
                     VK_IMAGE_ASPECT_DEPTH_BIT)) {
        LogError("Could not create the player GPU scene targets (%ux%u)", width, height);
        DestroyFrameResources(frame);
        return false;
    }
    VkImageView attachments[] = {frame.colorView, frame.depthView};
    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = renderPass_;
    framebufferInfo.attachmentCount = 2;
    framebufferInfo.pAttachments = attachments;
    framebufferInfo.width = width;
    framebufferInfo.height = height;
    framebufferInfo.layers = 1;
    if (vkCreateFramebuffer(context_.device, &framebufferInfo, nullptr, &frame.framebuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU scene framebuffer");
        DestroyFrameResources(frame);
        return false;
    }

    if (!EnsureShadowMapCapacity(frame, 1) || !EnsureLightBufferCapacity(frame, 1) ||
        !CreateLightingSet(frame)) {
        DestroyFrameResources(frame);
        return false;
    }

    frame.extent = {width, height};
    return true;
}

bool GpuSceneRenderer::EnsureVertexCapacity(FrameResources& frame, size_t bytes) {
    if (bytes <= frame.vertexCapacity && frame.vertexBuffer != VK_NULL_HANDLE) {
        return true;
    }
    if (frame.vertexMapped) {
        vkUnmapMemory(context_.device, frame.vertexMemory);
        frame.vertexMapped = nullptr;
    }
    if (frame.vertexBuffer) vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
    if (frame.vertexMemory) vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
    frame.vertexBuffer = VK_NULL_HANDLE;
    frame.vertexMemory = VK_NULL_HANDLE;
    frame.vertexCapacity = 0;

    const VkDeviceSize capacity =
        std::max<VkDeviceSize>(bytes, kMinVertexBytes);
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = capacity;
    bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &frame.vertexBuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU vertex buffer");
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, frame.vertexBuffer, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex =
        context_.FindMemoryType(requirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &allocate, nullptr, &frame.vertexMemory) !=
        VK_SUCCESS) {
        LogError("Could not allocate the player GPU vertex memory");
        vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
        frame.vertexBuffer = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(context_.device, frame.vertexBuffer, frame.vertexMemory, 0);
    if (vkMapMemory(context_.device, frame.vertexMemory, 0, capacity, 0,
                    &frame.vertexMapped) != VK_SUCCESS) {
        LogError("Could not map the player GPU vertex memory");
        vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
        vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
        frame.vertexBuffer = VK_NULL_HANDLE;
        frame.vertexMemory = VK_NULL_HANDLE;
        return false;
    }
    frame.vertexCapacity = static_cast<size_t>(capacity);
    return true;
}

void GpuSceneRenderer::DestroyTextureEntry(TextureEntry& entry) {
    const VkDevice device = context_.device;
    if (device == VK_NULL_HANDLE) {
        entry = TextureEntry{};
        return;
    }
    if (entry.view) vkDestroyImageView(device, entry.view, nullptr);
    if (entry.image) vkDestroyImage(device, entry.image, nullptr);
    if (entry.memory) vkFreeMemory(device, entry.memory, nullptr);
    if (entry.descriptorSet && descriptorPool_ != VK_NULL_HANDLE) {
        vkFreeDescriptorSets(device, descriptorPool_, 1, &entry.descriptorSet);
    }
    entry = TextureEntry{};
}

GpuSceneRenderer::TextureEntry* GpuSceneRenderer::TextureFor(
    const SceneTexturePtr& texture, std::unordered_set<const SceneTexture*>& used) {
    if (!texture || !texture->Valid()) {
        return nullptr;
    }
    const SceneTexture* key = texture.get();
    used.insert(key);
    const auto found = textures_.find(key);
    if (found != textures_.end()) {
        return found->second.get();
    }
    if (textures_.size() >= kMaxTextureEntries) {
        PruneUnusedTextures();
        if (usedTextures_.size() >= kMaxTextureEntries) {
            LogError("Player scene material cache is full");
            return nullptr;
        }
    }

    const VkDevice device = context_.device;
    auto entry = std::make_unique<TextureEntry>();
    entry->source = texture;

    VkImageCreateInfo imageCreateInfo{};
    imageCreateInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCreateInfo.imageType = VK_IMAGE_TYPE_2D;
    imageCreateInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageCreateInfo.extent = {texture->width, texture->height, 1};
    imageCreateInfo.mipLevels = 1;
    imageCreateInfo.arrayLayers = 1;
    imageCreateInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCreateInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCreateInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageCreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageCreateInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &imageCreateInfo, nullptr, &entry->image) != VK_SUCCESS) {
        LogError("Could not create a player scene material image");
        return nullptr;
    }
    VkMemoryRequirements imageRequirements{};
    vkGetImageMemoryRequirements(device, entry->image, &imageRequirements);
    VkMemoryAllocateInfo imageAllocate{};
    imageAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    imageAllocate.allocationSize = imageRequirements.size;
    imageAllocate.memoryTypeIndex = context_.FindMemoryType(
        imageRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(device, &imageAllocate, nullptr, &entry->memory) != VK_SUCCESS ||
        vkBindImageMemory(device, entry->image, entry->memory, 0) != VK_SUCCESS) {
        LogError("Could not allocate a player scene material image");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = entry->image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &viewInfo, nullptr, &entry->view) != VK_SUCCESS) {
        LogError("Could not create a player scene material image view");
        DestroyTextureEntry(*entry);
        return nullptr;
    }

    VkDescriptorSetAllocateInfo setAllocate{};
    setAllocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    setAllocate.descriptorPool = descriptorPool_;
    setAllocate.descriptorSetCount = 1;
    setAllocate.pSetLayouts = &descriptorSetLayout_;
    if (vkAllocateDescriptorSets(device, &setAllocate, &entry->descriptorSet) != VK_SUCCESS) {
        LogError("Could not allocate a player scene material descriptor set");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = sampler_;
    imageInfo.imageView = entry->view;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = entry->descriptorSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);

    const VkDeviceSize byteCount =
        static_cast<VkDeviceSize>(texture->width) * texture->height * 4u;
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;
    const auto releaseStaging = [&]() {
        if (stagingMapped) vkUnmapMemory(device, stagingMemory);
        if (stagingBuffer) vkDestroyBuffer(device, stagingBuffer, nullptr);
        if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
    };
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = byteCount;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(device, &bufferInfo, nullptr, &stagingBuffer) != VK_SUCCESS) {
        LogError("Could not create the player scene material staging buffer");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkMemoryRequirements stagingRequirements{};
    vkGetBufferMemoryRequirements(device, stagingBuffer, &stagingRequirements);
    VkMemoryAllocateInfo stagingAllocate{};
    stagingAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    stagingAllocate.allocationSize = stagingRequirements.size;
    stagingAllocate.memoryTypeIndex = context_.FindMemoryType(
        stagingRequirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(device, &stagingAllocate, nullptr, &stagingMemory) != VK_SUCCESS ||
        vkBindBufferMemory(device, stagingBuffer, stagingMemory, 0) != VK_SUCCESS ||
        vkMapMemory(device, stagingMemory, 0, byteCount, 0, &stagingMapped) != VK_SUCCESS) {
        LogError("Could not allocate the player scene material staging memory");
        stagingMapped = nullptr;
        releaseStaging();
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    std::memcpy(stagingMapped, texture->rgba.data(), static_cast<size_t>(byteCount));

    VkCommandBuffer command = context_.BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = entry->image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toTransfer);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {texture->width, texture->height, 1};
    vkCmdCopyBufferToImage(command, stagingBuffer, entry->image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    VkImageMemoryBarrier toSample = toTransfer;
    toSample.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toSample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSample.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toSample.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toSample);
    context_.EndSingleTimeCommands(command);
    releaseStaging();

    TextureEntry* result = entry.get();
    textures_.emplace(key, std::move(entry));
    return result;
}

void GpuSceneRenderer::PruneUnusedTextures() {
    if (textures_.size() < kTextureSoftLimit) {
        return;
    }
    // Textures not referenced by the current frame may still be sampled by the
    // previous frame's recorded command buffer. Only reclaim them once the
    // device is idle; this path runs after material reloads, not per frame.
    vkDeviceWaitIdle(context_.device);
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (usedTextures_.find(it->first) == usedTextures_.end()) {
            DestroyTextureEntry(*it->second);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
}

bool GpuSceneRenderer::PrepareFrame(const SceneDocument& scene, const GpuSceneCamera& camera,
                                    const std::filesystem::path& projectRoot, uint32_t width,
                                    uint32_t height) {
    prepared_ = false;
    if (!initialized_ || width == 0 || height == 0) {
        return false;
    }
    for (FrameResources& frame : frames_) {
        if (!EnsureTargets(frame, width, height)) {
            return false;
        }
    }

    usedTextures_.clear();
    preparedVertices_.clear();
    preparedBatches_.clear();
    preparedLights_.clear();
    preparedLightInfo_[0] = 0.0f;
    preparedLightInfo_[1] = 0.0f;
    preparedLightInfo_[2] = 0.0f;
    preparedLightInfo_[3] = 0.0f;

    struct RendererStyle {
        TextureEntry* texture = nullptr;
        Vec3 tint{1.0f, 1.0f, 1.0f};
        float material[4]{0.0f, 0.5f, 0.0f, 0.0f}; // metallic, smoothness, emission r/g
        float material2[4]{};                     // emission b, reserved
    };
    struct BatchBuild {
        TextureEntry* texture = nullptr;
        Vec3 tint{1.0f, 1.0f, 1.0f};
        float material[4]{};
        float material2[4]{};
        std::vector<SceneVertex> vertices;
    };

    std::vector<BatchBuild> builds;
    builds.reserve(scene.Objects().size() * 2u + 4u);
    std::vector<Vec3> casterWorldPoints;
    constexpr float kDefaultMetallic = 0.0f;
    constexpr float kDefaultSmoothness = 0.5f;
    const Vec3 kDefaultSolidTint{0.84f, 0.86f, 0.90f};

    for (const SceneObject& object : scene.Objects()) {
        if (!object.mesh.has_value() || !SceneObjectHasEnabledMeshRenderer(object)) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        if (mesh.vertices.empty() || mesh.polygons.empty()) {
            continue;
        }
        const Mat4 world = scene.WorldMatrix(object.id);
        const float determinantSign = Determinant3(world) < 0.0f ? -1.0f : 1.0f;
        const std::vector<int> owners = BuildFaceRendererOwners(object);
        for (const Vec3& vertex : mesh.vertices) {
            casterWorldPoints.push_back(WorldPoint(world, vertex));
        }

        std::vector<RendererStyle> styles(object.meshRenderers.size());
        for (size_t rendererIndex = 0; rendererIndex < object.meshRenderers.size();
             ++rendererIndex) {
            const SceneMeshRenderer& renderer = object.meshRenderers[rendererIndex];
            const SceneMaterialRuntimePtr runtime = AcquireSceneMaterialRuntime(
                projectRoot, renderer.materialFile, renderer.materialMode);
            RendererStyle& style = styles[rendererIndex];
            SceneTexturePtr effective;
            if (runtime && runtime->valid && runtime->baseColor && runtime->baseColor->Valid()) {
                // Valid material: sample its BaseColor map exactly like the
                // editor's object viewport. Metallic / smoothness / emission
                // use the same per-material averages as that viewport.
                effective = runtime->baseColor;
                style.tint = {1.0f, 1.0f, 1.0f};
                style.material[0] = std::clamp(runtime->averageMetallic, 0.0f, 1.0f);
                style.material[1] = std::clamp(runtime->smoothness, 0.0f, 1.0f);
                style.material[2] = runtime->emissionAverage[0];
                style.material[3] = runtime->emissionAverage[1];
                style.material2[0] = runtime->emissionAverage[2];
            } else if (!TrimSceneMaterialFile(renderer.materialFile).empty()) {
                // Bound but unavailable material: the editor keeps showing its
                // built-in UV test card instead of collapsing to a flat colour.
                effective = previewTexture_;
                style.tint = {1.0f, 1.0f, 1.0f};
                style.material[0] = kDefaultMetallic;
                style.material[1] = kDefaultSmoothness;
            } else {
                // Intentionally unbound renderer: neutral white solid look.
                effective = solidTexture_;
                style.tint = kDefaultSolidTint;
                style.material[0] = kDefaultMetallic;
                style.material[1] = kDefaultSmoothness;
            }
            style.texture = TextureFor(effective, usedTextures_);
            if (!style.texture) {
                preparedBatches_.clear();
                return false;
            }
        }

        // The editor's Shade Smooth averages area-weighted outward face
        // normals onto every shared vertex. Keep that here so smooth spheres
        // and other curved surfaces no longer show one normal per triangle.
        std::vector<Vec3> smoothVertexNormals;
        if (mesh.smoothShading) {
            smoothVertexNormals.assign(mesh.vertices.size(), Vec3{});
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                if (polygon.size() < 3) {
                    continue;
                }
                bool valid = true;
                for (uint32_t corner : polygon) {
                    if (corner >= mesh.vertices.size()) {
                        valid = false;
                        break;
                    }
                }
                if (!valid) {
                    continue;
                }
                Vec3 normal{};
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    const Vec3 a = WorldPoint(world, mesh.vertices[polygon[corner]]);
                    const Vec3 b = WorldPoint(
                        world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                    normal.x += (a.y - b.y) * (a.z + b.z);
                    normal.y += (a.z - b.z) * (a.x + b.x);
                    normal.z += (a.x - b.x) * (a.y + b.y);
                }
                normal = Scale3(normal, determinantSign);
                for (uint32_t corner : polygon) {
                    smoothVertexNormals[corner] =
                        Add3(smoothVertexNormals[corner], normal);
                }
            }
            for (Vec3& normal : smoothVertexNormals) {
                normal = Normalize3(normal);
            }
        }

        // One batch per renderer of this object; polygons may switch owner in
        // any order, so vertices are appended to the owner's batch.
        std::vector<size_t> batchIndex(object.meshRenderers.size(), SIZE_MAX);
        const auto batchForRenderer = [&](int rendererIndex) -> BatchBuild& {
            const size_t index = static_cast<size_t>(std::clamp(
                rendererIndex, 0, static_cast<int>(object.meshRenderers.size()) - 1));
            if (batchIndex[index] == SIZE_MAX) {
                batchIndex[index] = builds.size();
                BatchBuild batch;
                const RendererStyle& style = styles[index];
                batch.texture = style.texture;
                batch.tint = style.tint;
                std::memcpy(batch.material, style.material, sizeof(batch.material));
                std::memcpy(batch.material2, style.material2, sizeof(batch.material2));
                builds.push_back(std::move(batch));
            }
            return builds[batchIndex[index]];
        };

        for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
            const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }

            const Vec3 outward = PolygonWorldNormal(mesh, polygon, world, determinantSign);
            if (Dot3(outward, outward) < 0.5f) {
                continue;
            }
            Vec3 centroid{};
            for (uint32_t corner : polygon) {
                centroid = Add3(centroid, WorldPoint(world, mesh.vertices[corner]));
            }
            centroid = Scale3(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 view = camera.perspective
                                  ? Normalize3(Sub3(camera.eye, centroid))
                                  : Scale3(camera.forward, -1.0f);
            const bool frontFacing = Dot3(outward, view) > 0.0001f;
            const Vec3 faceShadingNormal = frontFacing ? outward : Scale3(outward, -1.0f);

            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            if (triangles.empty()) {
                continue;
            }

            std::vector<Vec2> fallbackUVs;
            const std::vector<Vec2>* uvs = nullptr;
            if (polygonIndex < mesh.polygonUVs.size() &&
                mesh.polygonUVs[polygonIndex].size() == polygon.size()) {
                uvs = &mesh.polygonUVs[polygonIndex];
            } else {
                fallbackUVs = SceneMeshDefaultFaceUVs(mesh.vertices, polygon);
                uvs = &fallbackUVs;
            }
            const auto cornerUV = [&](uint32_t vertex) {
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    if (polygon[corner] == vertex) {
                        return corner < uvs->size() ? (*uvs)[corner] : Vec2{};
                    }
                }
                return Vec2{};
            };

            const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : 0;
            BatchBuild& batch = batchForRenderer(owner);
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const uint32_t ia = triangles[t];
                const uint32_t ib = triangles[t + 1];
                const uint32_t ic = triangles[t + 2];
                if (ia == ib || ib == ic || ia == ic || ia >= mesh.vertices.size() ||
                    ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) {
                    continue;
                }
                const Vec3 wa = WorldPoint(world, mesh.vertices[ia]);
                const Vec3 wb = WorldPoint(world, mesh.vertices[ib]);
                const Vec3 wc = WorldPoint(world, mesh.vertices[ic]);
                const Vec3 rawTriangle = Cross3(Sub3(wb, wa), Sub3(wc, wa));
                if (Dot3(rawTriangle, rawTriangle) < 1.0e-16f) {
                    continue;
                }

                Vec3 normalA = faceShadingNormal;
                Vec3 normalB = faceShadingNormal;
                Vec3 normalC = faceShadingNormal;
                if (mesh.smoothShading) {
                    const auto smoothNormal = [&](uint32_t index) {
                        Vec3 normal = smoothVertexNormals[index];
                        if (Dot3(normal, normal) < 0.5f) {
                            normal = outward;
                        }
                        return frontFacing ? normal : Scale3(normal, -1.0f);
                    };
                    normalA = smoothNormal(ia);
                    normalB = smoothNormal(ib);
                    normalC = smoothNormal(ic);
                }

                const Vec2 uva = cornerUV(ia);
                const Vec2 uvb = cornerUV(ib);
                const Vec2 uvc = cornerUV(ic);
                const auto vertex = [&](const Vec3& position, const Vec3& normal, const Vec2& uv) {
                    return SceneVertex{position.x, position.y, position.z, normal.x, normal.y,
                                       normal.z, uv.x, uv.y, batch.tint.x, batch.tint.y,
                                       batch.tint.z};
                };
                batch.vertices.push_back(vertex(wa, normalA, uva));
                batch.vertices.push_back(vertex(wb, normalB, uvb));
                batch.vertices.push_back(vertex(wc, normalC, uvc));
            }
        }
    }

    size_t totalVertices = 0;
    for (const BatchBuild& batch : builds) {
        totalVertices += batch.vertices.size();
    }
    preparedVertices_.reserve(totalVertices);
    preparedBatches_.reserve(builds.size());
    for (BatchBuild& batch : builds) {
        if (batch.vertices.empty()) {
            continue;
        }
        PreparedBatch prepared;
        prepared.firstVertex = static_cast<uint32_t>(preparedVertices_.size());
        prepared.vertexCount = static_cast<uint32_t>(batch.vertices.size());
        prepared.texture = batch.texture;
        std::memcpy(prepared.material, batch.material, sizeof(prepared.material));
        std::memcpy(prepared.material2, batch.material2, sizeof(prepared.material2));
        preparedVertices_.insert(preparedVertices_.end(),
                                 std::make_move_iterator(batch.vertices.begin()),
                                 std::make_move_iterator(batch.vertices.end()));
        preparedBatches_.push_back(prepared);
    }
    if (preparedVertices_.size() > std::numeric_limits<uint32_t>::max()) {
        LogError("Player scene has too many vertices for one GPU draw stream");
        preparedBatches_.clear();
        preparedVertices_.clear();
        return false;
    }

    struct PlayerSceneLight {
        const SceneLight* light = nullptr;
        Vec3 position{};
        Vec3 forward{0.0f, 0.0f, -1.0f};
        Vec3 right{1.0f, 0.0f, 0.0f};
        Vec3 up{0.0f, 1.0f, 0.0f};
    };
    std::vector<PlayerSceneLight> sceneLights;
    for (const SceneObject& object : scene.Objects()) {
        if (!object.light.has_value()) {
            continue;
        }
        PlayerSceneLight item;
        item.light = &*object.light;
        const Mat4 world = scene.WorldMatrix(object.id);
        item.position = {world.m[0][3], world.m[1][3], world.m[2][3]};
        item.right = NormalizeOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                                 {1.0f, 0.0f, 0.0f});
        item.up = NormalizeOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                              {0.0f, 1.0f, 0.0f});
        // Like Unity lights, emission runs along the Transform's local -Z.
        item.forward = NormalizeOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                                   {0.0f, 0.0f, -1.0f});
        sceneLights.push_back(item);
    }
    const size_t lightCount = sceneLights.size();
    preparedLights_.resize(lightCount);
    for (size_t i = 0; i < lightCount; ++i) {
        const PlayerSceneLight& item = sceneLights[i];
        const SceneLight& light = *item.light;
        PreparedLight& data = preparedLights_[i];
        data.colorIntensity[0] = light.color.x;
        data.colorIntensity[1] = light.color.y;
        data.colorIntensity[2] = light.color.z;
        data.colorIntensity[3] = light.intensity;
        data.positionType[0] = item.position.x;
        data.positionType[1] = item.position.y;
        data.positionType[2] = item.position.z;
        data.positionType[3] = static_cast<float>(light.type);
        data.forwardShadow[0] = item.forward.x;
        data.forwardShadow[1] = item.forward.y;
        data.forwardShadow[2] = item.forward.z;
        data.forwardShadow[3] = static_cast<float>(light.shadowType);
        data.lightParams[0] = light.range;
        data.lightParams[1] = light.spotAngle;
        data.lightParams[2] = light.innerSpotAngle;
        data.lightParams[3] = light.indirectMultiplier;
        data.areaParams[0] = light.areaWidth;
        data.areaParams[1] = light.areaHeight;
        data.areaParams[2] = light.areaRadius;
        data.areaParams[3] = static_cast<float>(light.areaShape);
        data.shadowParams[0] = light.shadowStrength;
        data.shadowParams[1] = light.shadowBias;
        data.shadowParams[2] = light.shadowNormalBias;
        data.shadowParams[3] = light.shadowNearPlane;
        data.areaRight[0] = item.right.x;
        data.areaRight[1] = item.right.y;
        data.areaRight[2] = item.right.z;
        data.areaRight[3] = -1.0f;
        data.areaUp[0] = item.up.x;
        data.areaUp[1] = item.up.y;
        data.areaUp[2] = item.up.z;
        data.areaUp[3] = 0.0f;
    }
    preparedLightInfo_[0] = static_cast<float>(preparedLights_.size());

    // Allocate shadow-map layers in scene order. Point lights need six faces;
    // directional and spot lights use one. Area lights never cast shadows,
    // matching the editor viewport.
    uint32_t nextShadowLayer = 0;
    const bool hasCasterGeometry = !casterWorldPoints.empty();
    for (size_t i = 0; i < preparedLights_.size(); ++i) {
        PreparedLight& data = preparedLights_[i];
        const SceneLight& light = *sceneLights[i].light;
        if (!(light.intensity > 0.0f) || light.type == SceneLightType::Area ||
            light.shadowType == SceneShadowType::NoShadows || !(light.shadowStrength > 0.0f) ||
            !hasCasterGeometry) {
            continue;
        }
        const uint32_t layerCount = light.type == SceneLightType::Point ? 6u : 1u;

        const Vec3 forward = NormalizeOr({data.forwardShadow[0], data.forwardShadow[1],
                                          data.forwardShadow[2]},
                                         {0.0f, 0.0f, -1.0f});
        bool built = false;
        if (light.type == SceneLightType::Directional) {
            Vec3 right{};
            Vec3 up{};
            BuildLightBasis(forward, right, up);
            float minX = std::numeric_limits<float>::infinity();
            float maxX = -std::numeric_limits<float>::infinity();
            float minY = minX;
            float maxY = maxX;
            float minZ = minX;
            float maxZ = maxX;
            for (const Vec3& point : casterWorldPoints) {
                const float x = Dot3(right, point);
                const float y = Dot3(up, point);
                const float z = Dot3(forward, point);
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
                minZ = std::min(minZ, z);
                maxZ = std::max(maxZ, z);
            }
            if (std::isfinite(minX) && maxX > minX && maxY > minY) {
                const float centerX = (minX + maxX) * 0.5f;
                const float centerY = (minY + maxY) * 0.5f;
                const float padding =
                    std::max(0.02f, 0.02f * std::max(maxX - minX, maxY - minY));
                const float halfWidth = (maxX - minX) * 0.5f + padding;
                const float halfHeight = (maxY - minY) * 0.5f + padding;
                const float depthPadding = std::max(0.05f, 0.05f * (maxZ - minZ));
                const float nearPlane = minZ - depthPadding;
                const float farPlane = maxZ + depthPadding;
                if (farPlane > nearPlane + 0.001f) {
                    float projection[16]{};
                    projection[0] = 1.0f / halfWidth;
                    projection[3] = -centerX / halfWidth;
                    projection[5] = -1.0f / halfHeight;
                    projection[7] = centerY / halfHeight;
                    projection[10] = 1.0f / (farPlane - nearPlane);
                    projection[11] = -nearPlane / (farPlane - nearPlane);
                    projection[15] = 1.0f;
                    BuildShadowViewProjection({}, right, up, forward, projection,
                                              data.shadowMatrices[0]);
                    const float tMin =
                        std::max(0.0005f, std::max(0.0f, light.shadowBias) * 0.01f);
                    data.shadowParams[3] = nearPlane;
                    data.shadowDepth[0] = farPlane;
                    data.shadowDepth[1] = tMin / (farPlane - nearPlane);
                    built = true;
                }
            }
        } else {
            const float nearPlane = std::max(0.01f, light.shadowNearPlane);
            const float farPlane = light.range;
            if (farPlane > nearPlane + 0.001f) {
                float projection[16]{};
                if (light.type == SceneLightType::Spot) {
                    const float halfAngle =
                        std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
                    const float tanHalf = std::tan(halfAngle);
                    if (tanHalf > 1.0e-5f) {
                        projection[0] = 1.0f / tanHalf;
                        projection[5] = -1.0f / tanHalf;
                        projection[10] = farPlane / (farPlane - nearPlane);
                        projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
                        projection[14] = 1.0f;
                        BuildShadowViewProjection(sceneLights[i].position, sceneLights[i].right,
                                                  sceneLights[i].up, forward, projection,
                                                  data.shadowMatrices[0]);
                        built = true;
                    }
                } else if (light.type == SceneLightType::Point) {
                    projection[0] = 1.0f;
                    projection[5] = -1.0f;
                    projection[10] = farPlane / (farPlane - nearPlane);
                    projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
                    projection[14] = 1.0f;
                    const Vec3 faceDirections[6] = {
                        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
                        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
                        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
                    };
                    for (int face = 0; face < 6; ++face) {
                        Vec3 faceRight{};
                        Vec3 faceUp{};
                        BuildLightBasis(faceDirections[face], faceRight, faceUp);
                        BuildShadowViewProjection(sceneLights[i].position, faceRight, faceUp,
                                                  faceDirections[face], projection,
                                                  data.shadowMatrices[face]);
                    }
                    built = true;
                }
                if (built) {
                    data.shadowParams[3] = nearPlane;
                    data.shadowDepth[0] = farPlane;
                    data.shadowDepth[1] = 0.0f;
                }
            }
        }
        if (!built) {
            continue;
        }
        data.areaRight[3] = static_cast<float>(nextShadowLayer);
        data.areaUp[3] = static_cast<float>(layerCount);
        nextShadowLayer += layerCount;
    }
    preparedShadowLayerCount_ = nextShadowLayer;

    // Light storage and shadow-map layer count follow the scene. Grow each
    // frame slot when the current scene needs more capacity than last time.
    // Vulkan's maxImageArrayLayers is the only layer-count ceiling.
    for (FrameResources& frame : frames_) {
        if (!EnsureLightBufferCapacity(frame, preparedLights_.size()) ||
            !EnsureShadowMapCapacity(frame, std::max(1u, preparedShadowLayerCount_))) {
            return false;
        }
    }

    BuildViewProjection(camera, static_cast<float>(width) / static_cast<float>(height),
                        preparedViewProjection_);
    if (camera.perspective) {
        preparedCamera_[0] = camera.eye.x;
        preparedCamera_[1] = camera.eye.y;
        preparedCamera_[2] = camera.eye.z;
        preparedCamera_[3] = 1.0f;
    } else {
        // Orthographic projection has no eye position; the editor uses the
        // camera's toward-viewer direction for its fallback rim/specular term.
        preparedCamera_[0] = -camera.forward.x;
        preparedCamera_[1] = -camera.forward.y;
        preparedCamera_[2] = -camera.forward.z;
        preparedCamera_[3] = 0.0f;
    }
    preparedBackground_[0] = std::clamp(camera.background.x, 0.0f, 1.0f);
    preparedBackground_[1] = std::clamp(camera.background.y, 0.0f, 1.0f);
    preparedBackground_[2] = std::clamp(camera.background.z, 0.0f, 1.0f);
    preparedBackground_[3] = 1.0f;

    PruneUnusedTextures();
    prepared_ = true;
    return true;
}

bool GpuSceneRenderer::RecordFrame(VkCommandBuffer commandBuffer, uint32_t frameIndex,
                                   VkImageView* colorView) {
    if (colorView) {
        *colorView = VK_NULL_HANDLE;
    }
    if (!prepared_ || !initialized_ || commandBuffer == VK_NULL_HANDLE ||
        frameIndex >= kFramesInFlight) {
        return false;
    }
    FrameResources& frame = frames_[frameIndex];

    if (!preparedVertices_.empty()) {
        const size_t bytes = preparedVertices_.size() * sizeof(SceneVertex);
        if (!EnsureVertexCapacity(frame, bytes)) {
            return false;
        }
        std::memcpy(frame.vertexMapped, preparedVertices_.data(), bytes);
    }
    if (frame.lightMapped != nullptr && !preparedLights_.empty()) {
        std::memcpy(frame.lightMapped, preparedLights_.data(),
                    preparedLights_.size() * sizeof(PreparedLight));
    }

    ScenePushConstants push{};
    std::memcpy(push.viewProjection, preparedViewProjection_, sizeof(push.viewProjection));
    std::memcpy(push.camera, preparedCamera_, sizeof(push.camera));
    std::memcpy(push.lightInfo, preparedLightInfo_, sizeof(push.lightInfo));

    // Shadow maps are cleared, filled with the scene's world-space triangles
    // and left in SHADER_READ_ONLY for the main scene pass. Only allocated
    // layers are touched; point lights consume six consecutive layers.
    if (preparedShadowLayerCount_ > 0 && !preparedVertices_.empty()) {
        VkClearValue depthClear{};
        depthClear.depthStencil.depth = 1.0f;
        VkViewport shadowViewport{};
        shadowViewport.width = static_cast<float>(kShadowMapSize);
        shadowViewport.height = static_cast<float>(kShadowMapSize);
        shadowViewport.minDepth = 0.0f;
        shadowViewport.maxDepth = 1.0f;
        VkRect2D shadowScissor{{0, 0}, {kShadowMapSize, kShadowMapSize}};
        const VkDeviceSize vertexOffset = 0;
        const uint32_t totalVertexCount = static_cast<uint32_t>(preparedVertices_.size());
        for (const PreparedLight& light : preparedLights_) {
            const int layerBase = static_cast<int>(light.areaRight[3] + 0.5f);
            const int layerCount = static_cast<int>(light.areaUp[3] + 0.5f);
            if (layerBase < 0 || layerCount <= 0) {
                continue;
            }
            for (int face = 0; face < layerCount; ++face) {
                const int layer = layerBase + face;
                if (layer < 0 || layer >= static_cast<int>(frame.shadowFramebuffers.size())) {
                    continue;
                }
                VkRenderPassBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                begin.renderPass = shadowRenderPass_;
                begin.framebuffer = frame.shadowFramebuffers[static_cast<size_t>(layer)];
                begin.renderArea = shadowScissor;
                begin.clearValueCount = 1;
                begin.pClearValues = &depthClear;
                vkCmdBeginRenderPass(commandBuffer, &begin, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(commandBuffer, 0, 1, &shadowViewport);
                vkCmdSetScissor(commandBuffer, 0, 1, &shadowScissor);
                vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  shadowPipeline_);
                vkCmdBindVertexBuffers(commandBuffer, 0, 1, &frame.vertexBuffer,
                                       &vertexOffset);
                vkCmdPushConstants(commandBuffer, shadowPipelineLayout_,
                                   VK_SHADER_STAGE_VERTEX_BIT, 0, 64,
                                   light.shadowMatrices[face]);
                vkCmdDraw(commandBuffer, totalVertexCount, 1, 0, 0);
                vkCmdEndRenderPass(commandBuffer);
            }
        }
        VkImageMemoryBarrier shadowBarrier{};
        shadowBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        shadowBarrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadowBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        shadowBarrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        shadowBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        shadowBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        shadowBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        shadowBarrier.image = frame.shadowImage;
        shadowBarrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0,
                                          preparedShadowLayerCount_};
        vkCmdPipelineBarrier(commandBuffer,
                             VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                 VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                             nullptr, 1, &shadowBarrier);
    }

    VkClearValue clears[2]{};
    std::memcpy(clears[0].color.float32, preparedBackground_, sizeof(preparedBackground_));
    clears[1].depthStencil.depth = 1.0f;

    const VkExtent2D extent = frame.extent;
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.framebuffer = frame.framebuffer;
    begin.renderPass = renderPass_;
    begin.renderArea = {{0, 0}, extent};
    begin.clearValueCount = 2;
    begin.pClearValues = clears;
    vkCmdBeginRenderPass(commandBuffer, &begin, VK_SUBPASS_CONTENTS_INLINE);
    if (!preparedBatches_.empty()) {
        VkViewport viewport{};
        viewport.width = static_cast<float>(extent.width);
        viewport.height = static_cast<float>(extent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &frame.vertexBuffer, &offset);
        if (frame.lightingSet != VK_NULL_HANDLE) {
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout_, 1, 1, &frame.lightingSet, 0, nullptr);
        }
        for (const PreparedBatch& batch : preparedBatches_) {
            if (batch.vertexCount == 0 || batch.texture == nullptr ||
                batch.texture->descriptorSet == VK_NULL_HANDLE) {
                continue;
            }
            std::memcpy(push.material, batch.material, sizeof(push.material));
            std::memcpy(push.material2, batch.material2, sizeof(push.material2));
            vkCmdPushConstants(commandBuffer, pipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(push), &push);
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout_, 0, 1, &batch.texture->descriptorSet, 0,
                                    nullptr);
            vkCmdDraw(commandBuffer, batch.vertexCount, 1, batch.firstVertex, 0);
        }
    }
    vkCmdEndRenderPass(commandBuffer);

    // The UI composite samples this image in a later render pass of the same
    // command buffer. Make the color attachment writes visible to fragment
    // shader reads and keep the image in its render-pass final layout.
    VkImageMemoryBarrier toComposite{};
    toComposite.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toComposite.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    toComposite.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toComposite.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toComposite.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toComposite.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toComposite.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toComposite.image = frame.colorImage;
    toComposite.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toComposite);
    if (colorView) {
        *colorView = frame.colorView;
    }
    prepared_ = false;

    return true;
}

bool GpuSceneRenderer::CapturePng(uint32_t frameIndex, const std::filesystem::path& path,
                                  std::string* error) {
    if (frameIndex >= frames_.size() || frames_[frameIndex].colorImage == VK_NULL_HANDLE ||
        frames_[frameIndex].extent.width == 0 || frames_[frameIndex].extent.height == 0) {
        if (error) *error = "没有可保存的 GPU 场景帧";
        return false;
    }
    const FrameResources& frame = frames_[frameIndex];
    const VkDeviceSize size =
        static_cast<VkDeviceSize>(frame.extent.width) * frame.extent.height * 4u;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    auto release = [&]() {
        if (mapped) vkUnmapMemory(context_.device, memory);
        if (buffer) vkDestroyBuffer(context_.device, buffer, nullptr);
        if (memory) vkFreeMemory(context_.device, memory, nullptr);
    };
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
        if (error) *error = "无法创建 GPU 截图回读缓冲";
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, buffer, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex =
        context_.FindMemoryType(requirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &allocate, nullptr, &memory) != VK_SUCCESS) {
        release();
        if (error) *error = "无法分配 GPU 截图回读内存";
        return false;
    }
    vkBindBufferMemory(context_.device, buffer, memory, 0);
    if (vkMapMemory(context_.device, memory, 0, size, 0, &mapped) != VK_SUCCESS) {
        mapped = nullptr;
        release();
        if (error) *error = "无法映射 GPU 截图回读内存";
        return false;
    }
    VkCommandBuffer command = context_.BeginSingleTimeCommands();
    VkImageMemoryBarrier toCopy{};
    toCopy.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toCopy.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toCopy.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toCopy.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.image = frame.colorImage;
    toCopy.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toCopy);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {frame.extent.width, frame.extent.height, 1};
    vkCmdCopyImageToBuffer(command, frame.colorImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           buffer, 1, &copy);
    VkImageMemoryBarrier toSample = toCopy;
    toSample.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toSample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSample.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toSample.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toSample);
    context_.EndSingleTimeCommands(command);

    const int written = stbi_write_png(platform::PathToUtf8(path).c_str(),
                                       static_cast<int>(frame.extent.width),
                                       static_cast<int>(frame.extent.height), 4, mapped,
                                       static_cast<int>(frame.extent.width * 4));
    release();
    if (written == 0) {
        if (error) *error = "无法写入 GPU 场景截图：" + platform::PathToUtf8(path);
        return false;
    }
    return true;
}

void GpuSceneRenderer::DestroyFrameResources(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        frame = FrameResources{};
        return;
    }
    const VkDevice device = context_.device;
    if (frame.framebuffer) vkDestroyFramebuffer(device, frame.framebuffer, nullptr);
    for (VkFramebuffer shadowFramebuffer : frame.shadowFramebuffers) {
        if (shadowFramebuffer) vkDestroyFramebuffer(device, shadowFramebuffer, nullptr);
    }
    for (VkImageView layerView : frame.shadowLayerViews) {
        if (layerView) vkDestroyImageView(device, layerView, nullptr);
    }
    if (frame.shadowView) vkDestroyImageView(device, frame.shadowView, nullptr);
    if (frame.shadowImage) vkDestroyImage(device, frame.shadowImage, nullptr);
    if (frame.shadowMemory) vkFreeMemory(device, frame.shadowMemory, nullptr);
    if (frame.colorView) vkDestroyImageView(device, frame.colorView, nullptr);
    if (frame.depthView) vkDestroyImageView(device, frame.depthView, nullptr);
    if (frame.colorImage) vkDestroyImage(device, frame.colorImage, nullptr);
    if (frame.depthImage) vkDestroyImage(device, frame.depthImage, nullptr);
    if (frame.colorMemory) vkFreeMemory(device, frame.colorMemory, nullptr);
    if (frame.depthMemory) vkFreeMemory(device, frame.depthMemory, nullptr);
    if (frame.vertexMapped) vkUnmapMemory(device, frame.vertexMemory);
    if (frame.vertexBuffer) vkDestroyBuffer(device, frame.vertexBuffer, nullptr);
    if (frame.vertexMemory) vkFreeMemory(device, frame.vertexMemory, nullptr);
    if (frame.lightingSet && descriptorPool_ != VK_NULL_HANDLE) {
        vkFreeDescriptorSets(device, descriptorPool_, 1, &frame.lightingSet);
    }
    if (frame.lightMapped) vkUnmapMemory(device, frame.lightMemory);
    if (frame.lightBuffer) vkDestroyBuffer(device, frame.lightBuffer, nullptr);
    if (frame.lightMemory) vkFreeMemory(device, frame.lightMemory, nullptr);
    frame = FrameResources{};
}

void GpuSceneRenderer::Shutdown() {
    if (context_.device == VK_NULL_HANDLE) {
        frames_.clear();
        textures_.clear();
        preparedLights_.clear();
        prepared_ = false;
        return;
    }
    vkDeviceWaitIdle(context_.device);
    for (FrameResources& frame : frames_) {
        DestroyFrameResources(frame);
    }
    frames_.clear();
    for (auto& entry : textures_) {
        DestroyTextureEntry(*entry.second);
    }
    textures_.clear();
    usedTextures_.clear();
    preparedVertices_.clear();
    preparedBatches_.clear();
    preparedLights_.clear();
    prepared_ = false;
    solidTexture_.reset();
    previewTexture_.reset();

    if (descriptorPool_) {
        vkDestroyDescriptorPool(context_.device, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
    }
    if (sampler_) {
        vkDestroySampler(context_.device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (shadowSampler_) {
        vkDestroySampler(context_.device, shadowSampler_, nullptr);
        shadowSampler_ = VK_NULL_HANDLE;
    }
    if (pipeline_) vkDestroyPipeline(context_.device, pipeline_, nullptr);
    if (pipelineLayout_) vkDestroyPipelineLayout(context_.device, pipelineLayout_, nullptr);
    if (shadowPipeline_) vkDestroyPipeline(context_.device, shadowPipeline_, nullptr);
    if (shadowPipelineLayout_)
        vkDestroyPipelineLayout(context_.device, shadowPipelineLayout_, nullptr);
    if (shadowRenderPass_)
        vkDestroyRenderPass(context_.device, shadowRenderPass_, nullptr);
    if (descriptorSetLayout_)
        vkDestroyDescriptorSetLayout(context_.device, descriptorSetLayout_, nullptr);
    if (lightingSetLayout_)
        vkDestroyDescriptorSetLayout(context_.device, lightingSetLayout_, nullptr);
    if (renderPass_) vkDestroyRenderPass(context_.device, renderPass_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    pipelineLayout_ = VK_NULL_HANDLE;
    shadowPipeline_ = VK_NULL_HANDLE;
    shadowPipelineLayout_ = VK_NULL_HANDLE;
    shadowRenderPass_ = VK_NULL_HANDLE;
    descriptorSetLayout_ = VK_NULL_HANDLE;
    lightingSetLayout_ = VK_NULL_HANDLE;
    renderPass_ = VK_NULL_HANDLE;
    initialized_ = false;
}

} // namespace intro
