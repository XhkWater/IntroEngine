#include "gpu_scene_renderer.h"

#include "log.h"
#include "platform.h"
#include "player_scene_frag.h"
#include "player_scene_vert.h"
#include "scene.h"
#include "vk_context.h"

#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace intro {
namespace {

struct SceneVertex {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
};
static_assert(sizeof(SceneVertex) == 9 * sizeof(float), "scene vertex must stay tightly packed");

struct ScenePushConstants {
    float viewProjection[16]; // column-major for GLSL
    float lightDirection[4];
};
static_assert(sizeof(ScenePushConstants) == 80, "player scene push constants are 80 bytes");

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

uint8_t Channel(float value) {
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

Color ObjectColor(int id) {
    const float hue = std::fmod(0.07f + 0.61803398875f * static_cast<float>(id), 1.0f);
    const float s = 0.48f;
    const float v = 0.92f;
    const float h6 = hue * 6.0f;
    const int sector = static_cast<int>(std::floor(h6)) % 6;
    const float f = h6 - std::floor(h6);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    float r = v, g = v, b = v;
    switch (sector) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return {Channel(r), Channel(g), Channel(b), 255};
}

Vec3 WorldPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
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
    if (!CreateRenderPass() || !CreatePipeline()) {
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
    VkVertexInputAttributeDescription attributes[3]{};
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
    attributes[2].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[2].offset = offsetof(SceneVertex, r);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 3;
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

bool GpuSceneRenderer::EnsureVertexCapacity(size_t bytes) {
    if (bytes <= vertexCapacity_ && vertexBuffer_ != VK_NULL_HANDLE) {
        return true;
    }
    if (vertexMapped_) {
        vkUnmapMemory(context_.device, vertexMemory_);
        vertexMapped_ = nullptr;
    }
    if (vertexBuffer_) vkDestroyBuffer(context_.device, vertexBuffer_, nullptr);
    if (vertexMemory_) vkFreeMemory(context_.device, vertexMemory_, nullptr);
    vertexBuffer_ = VK_NULL_HANDLE;
    vertexMemory_ = VK_NULL_HANDLE;
    vertexCapacity_ = 0;

    const VkDeviceSize capacity =
        std::max<VkDeviceSize>(bytes, 1024 * 256);
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = capacity;
    bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &vertexBuffer_) != VK_SUCCESS) {
        LogError("Could not create the player GPU vertex buffer");
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, vertexBuffer_, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex = context_.FindMemoryType(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &allocate, nullptr, &vertexMemory_) != VK_SUCCESS) {
        LogError("Could not allocate the player GPU vertex memory");
        vkDestroyBuffer(context_.device, vertexBuffer_, nullptr);
        vertexBuffer_ = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(context_.device, vertexBuffer_, vertexMemory_, 0);
    if (vkMapMemory(context_.device, vertexMemory_, 0, capacity, 0, &vertexMapped_) != VK_SUCCESS) {
        LogError("Could not map the player GPU vertex memory");
        vkDestroyBuffer(context_.device, vertexBuffer_, nullptr);
        vkFreeMemory(context_.device, vertexMemory_, nullptr);
        vertexBuffer_ = VK_NULL_HANDLE;
        vertexMemory_ = VK_NULL_HANDLE;
        return false;
    }
    vertexCapacity_ = static_cast<size_t>(capacity);
    return true;
}

bool GpuSceneRenderer::EnsureTargets(uint32_t width, uint32_t height) {
    if (colorImage_ != VK_NULL_HANDLE && framebuffer_ != VK_NULL_HANDLE &&
        extent_.width == width && extent_.height == height) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyTargets();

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
            return false;
        }
        vkBindImageMemory(context_.device, image, memory, 0);
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        return vkCreateImageView(context_.device, &viewInfo, nullptr, &view) == VK_SUCCESS;
    };

    if (!createImage(VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     colorImage_, colorMemory_, colorView_, VK_IMAGE_ASPECT_COLOR_BIT) ||
        !createImage(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                     depthImage_, depthMemory_, depthView_, VK_IMAGE_ASPECT_DEPTH_BIT)) {
        LogError("Could not create the player GPU scene targets (%ux%u)", width, height);
        DestroyTargets();
        return false;
    }
    VkImageView attachments[] = {colorView_, depthView_};
    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = renderPass_;
    framebufferInfo.attachmentCount = 2;
    framebufferInfo.pAttachments = attachments;
    framebufferInfo.width = width;
    framebufferInfo.height = height;
    framebufferInfo.layers = 1;
    if (vkCreateFramebuffer(context_.device, &framebufferInfo, nullptr, &framebuffer_) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU scene framebuffer");
        DestroyTargets();
        return false;
    }
    extent_ = {width, height};
    return true;
}

void GpuSceneRenderer::DestroyTargets() {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    if (framebuffer_) vkDestroyFramebuffer(context_.device, framebuffer_, nullptr);
    if (colorView_) vkDestroyImageView(context_.device, colorView_, nullptr);
    if (depthView_) vkDestroyImageView(context_.device, depthView_, nullptr);
    if (colorImage_) vkDestroyImage(context_.device, colorImage_, nullptr);
    if (depthImage_) vkDestroyImage(context_.device, depthImage_, nullptr);
    if (colorMemory_) vkFreeMemory(context_.device, colorMemory_, nullptr);
    if (depthMemory_) vkFreeMemory(context_.device, depthMemory_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    colorView_ = VK_NULL_HANDLE;
    depthView_ = VK_NULL_HANDLE;
    colorImage_ = VK_NULL_HANDLE;
    depthImage_ = VK_NULL_HANDLE;
    colorMemory_ = VK_NULL_HANDLE;
    depthMemory_ = VK_NULL_HANDLE;
    extent_ = {};
}

bool GpuSceneRenderer::Render(const SceneDocument& scene, const GpuSceneCamera& camera,
                              uint32_t width, uint32_t height) {
    if (!initialized_ || width == 0 || height == 0) {
        return false;
    }
    if (!EnsureTargets(width, height)) {
        return false;
    }

    // Flatten visible mesh triangles into one world-space GPU vertex stream.
    // Triangles are duplicated so every face keeps its flat normal, and their
    // winding is irrelevant because the pipeline is two-sided.
    std::vector<SceneVertex> vertices;
    for (const SceneObject& object : scene.Objects()) {
        if (!object.mesh.has_value() || !SceneObjectHasEnabledMeshRenderer(object)) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        if (mesh.vertices.empty() || mesh.polygons.empty()) {
            continue;
        }
        const std::vector<Vec3> worldVertices = [&]() {
            std::vector<Vec3> result;
            result.reserve(mesh.vertices.size());
            const Mat4 world = scene.WorldMatrix(object.id);
            for (const Vec3& vertex : mesh.vertices) result.push_back(WorldPoint(world, vertex));
            return result;
        }();
        const std::vector<uint32_t> triangles = SceneMeshTriangles(mesh);
        if (triangles.empty()) {
            continue;
        }
        const Color color = ObjectColor(object.id);
        const float r = static_cast<float>(color.r) / 255.0f;
        const float g = static_cast<float>(color.g) / 255.0f;
        const float b = static_cast<float>(color.b) / 255.0f;
        vertices.reserve(vertices.size() + triangles.size());
        for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
            const uint32_t ia = triangles[i];
            const uint32_t ib = triangles[i + 1];
            const uint32_t ic = triangles[i + 2];
            if (ia >= worldVertices.size() || ib >= worldVertices.size() ||
                ic >= worldVertices.size()) {
                continue;
            }
            const Vec3& wa = worldVertices[ia];
            const Vec3& wb = worldVertices[ib];
            const Vec3& wc = worldVertices[ic];
            Vec3 normal = Normalize3(Cross3(Sub3(wb, wa), Sub3(wc, wa)));
            if (Dot3(normal, normal) < 0.5f) {
                continue;
            }
            const Vec3 centroid = Scale3(Add3(Add3(wa, wb), wc), 1.0f / 3.0f);
            if (Dot3(normal, Sub3(camera.eye, centroid)) < 0.0f) {
                normal = Scale3(normal, -1.0f);
            }
            for (const Vec3* position : {&wa, &wb, &wc}) {
                vertices.push_back({position->x, position->y, position->z, normal.x, normal.y,
                                    normal.z, r, g, b});
            }
        }
    }

    if (!vertices.empty()) {
        const size_t bytes = vertices.size() * sizeof(SceneVertex);
        if (!EnsureVertexCapacity(bytes)) {
            return false;
        }
        std::memcpy(vertexMapped_, vertices.data(), bytes);
    }

    ScenePushConstants push{};
    BuildViewProjection(camera, static_cast<float>(width) / static_cast<float>(height),
                        push.viewProjection);
    Vec3 light = Add3(Add3(Scale3(camera.right, -0.45f), Scale3(camera.up, 0.70f)),
                      Scale3(camera.forward, -0.55f));
    light = Normalize3(light);
    push.lightDirection[0] = light.x;
    push.lightDirection[1] = light.y;
    push.lightDirection[2] = light.z;
    push.lightDirection[3] = 0.0f;

    VkClearValue clears[2]{};
    clears[0].color.float32[0] = std::clamp(camera.background.x, 0.0f, 1.0f);
    clears[0].color.float32[1] = std::clamp(camera.background.y, 0.0f, 1.0f);
    clears[0].color.float32[2] = std::clamp(camera.background.z, 0.0f, 1.0f);
    clears[0].color.float32[3] = 1.0f;
    clears[1].depthStencil.depth = 1.0f;

    VkCommandBuffer command = context_.BeginSingleTimeCommands();
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.framebuffer = framebuffer_;
    begin.renderPass = renderPass_;
    begin.renderArea = {{0, 0}, {width, height}};
    begin.clearValueCount = 2;
    begin.pClearValues = clears;
    vkCmdBeginRenderPass(command, &begin, VK_SUBPASS_CONTENTS_INLINE);
    if (!vertices.empty()) {
        VkViewport viewport{};
        viewport.width = static_cast<float>(width);
        viewport.height = static_cast<float>(height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{{0, 0}, {width, height}};
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &scissor);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(command, 0, 1, &vertexBuffer_, &offset);
        vkCmdPushConstants(command, pipelineLayout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(push), &push);
        vkCmdDraw(command, static_cast<uint32_t>(vertices.size()), 1, 0, 0);
    }
    vkCmdEndRenderPass(command);
    context_.EndSingleTimeCommands(command);
    return true;
}

bool GpuSceneRenderer::CapturePng(const std::filesystem::path& path, std::string* error) {
    if (colorImage_ == VK_NULL_HANDLE || extent_.width == 0 || extent_.height == 0) {
        if (error) *error = "没有可保存的 GPU 场景帧";
        return false;
    }
    const VkDeviceSize size =
        static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4u;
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
    toCopy.image = colorImage_;
    toCopy.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toCopy);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {extent_.width, extent_.height, 1};
    vkCmdCopyImageToBuffer(command, colorImage_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                           &copy);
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
                                       static_cast<int>(extent_.width),
                                       static_cast<int>(extent_.height), 4, mapped,
                                       static_cast<int>(extent_.width * 4));
    release();
    if (written == 0) {
        if (error) *error = "无法写入 GPU 场景截图：" + platform::PathToUtf8(path);
        return false;
    }
    return true;
}

void GpuSceneRenderer::Shutdown() {
    if (context_.device == VK_NULL_HANDLE) {
        initialized_ = false;
        return;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyTargets();
    if (vertexMapped_) {
        vkUnmapMemory(context_.device, vertexMemory_);
        vertexMapped_ = nullptr;
    }
    if (vertexBuffer_) vkDestroyBuffer(context_.device, vertexBuffer_, nullptr);
    if (vertexMemory_) vkFreeMemory(context_.device, vertexMemory_, nullptr);
    vertexBuffer_ = VK_NULL_HANDLE;
    vertexMemory_ = VK_NULL_HANDLE;
    vertexCapacity_ = 0;
    if (pipeline_) vkDestroyPipeline(context_.device, pipeline_, nullptr);
    if (pipelineLayout_) vkDestroyPipelineLayout(context_.device, pipelineLayout_, nullptr);
    if (renderPass_) vkDestroyRenderPass(context_.device, renderPass_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    pipelineLayout_ = VK_NULL_HANDLE;
    renderPass_ = VK_NULL_HANDLE;
    initialized_ = false;
}

} // namespace intro
