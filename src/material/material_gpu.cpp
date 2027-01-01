#include "material/material_gpu.h"

#include "core/i18n.h"
#include "core/log.h"
#include "material_eval_shader.h"
#include "core/platform.h"
#include "scene/scene_texture.h"
#include "render/vk_context.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <set>

namespace intro {
namespace {

// bindings 0..2: nodes, links, output; binding 3: concatenated RGBA8 texels.
constexpr uint32_t kBufferBindingCount = 4;
constexpr uint32_t kImageBufferIndex = 3;
constexpr int kMaxDimension = 4096;
// Upper bound for the concatenated RGBA8 blob uploaded for one graph.
constexpr uint64_t kMaxMaterialImageTexels = 64ull * 1024ull * 1024ull;

std::atomic<bool> g_materialGpuEnabled{true};

bool EnvironmentDisablesMaterialGpu() {
    const char* value = std::getenv("INTRO_ENGINE_DISABLE_GPU_MATERIALS");
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

struct MaterialPushConstants {
    int width = 0;
    int height = 0;
    int mode = 0;
    int nodeCount = 0;
    int linkCount = 0;
    int surfaceNode = -1;
    int bumpNode = -1;
    int textureTexelCount = 0;
};
static_assert(sizeof(MaterialPushConstants) == 32, "Material push constants layout changed");

class MaterialGpuEngine {
public:
    ~MaterialGpuEngine() { Shutdown(); }

    bool Evaluate(const std::vector<MaterialGpuNode>& nodes,
                  const std::vector<MaterialGpuLink>& links, int width, int height,
                  MaterialComputeMode mode, int surfaceNode, int bumpNode,
                  std::vector<Color>& outRgba, std::string* error,
                  const std::vector<MaterialGpuImage>* images) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto fail = [&](const std::string& message) {
            if (error) {
                *error = message;
            }
            return false;
        };
        if (!MaterialGpuEnabled()) {
            unavailableReason_ = "disabled by INTRO_ENGINE_DISABLE_GPU_MATERIALS";
            return fail("Vulkan 材质计算已禁用");
        }
        if (!EnsureInitialized()) {
            return fail(unavailableReason_.empty() ? "无法初始化 Vulkan 计算设备"
                                                   : unavailableReason_);
        }
        if (width <= 0 || height <= 0 || width > kMaxDimension || height > kMaxDimension ||
            nodes.empty()) {
            return fail("材质计算参数无效");
        }
        // Pack every referenced RGBA8 image into one host-visible texel blob.
        std::vector<uint32_t> texels;
        if (images != nullptr && !images->empty()) {
            uint64_t totalTexels = 0;
            for (const MaterialGpuImage& image : *images) {
                const uint64_t pixels = static_cast<uint64_t>(image.width) * image.height;
                if (image.width == 0 || image.height == 0 ||
                    image.rgba.size() != static_cast<size_t>(pixels) * 4u) {
                    return fail("图片纹理数据无效");
                }
                if (pixels > kMaxMaterialImageTexels - totalTexels) {
                    return fail("图片纹理数据过大（最多 64M 像素）");
                }
                totalTexels += pixels;
            }
            const uint64_t byteCount = totalTexels * sizeof(uint32_t);
            if (byteCount > context_.properties.limits.maxStorageBufferRange) {
                return fail("图片纹理数据超过设备存储缓冲上限");
            }
            texels.resize(static_cast<size_t>(totalTexels));
            size_t destination = 0;
            for (const MaterialGpuImage& image : *images) {
                const size_t pixels = static_cast<size_t>(image.width) * image.height;
                for (size_t i = 0; i < pixels; ++i) {
                    const size_t base = i * 4u;
                    texels[destination + i] =
                        static_cast<uint32_t>(image.rgba[base + 0u]) |
                        (static_cast<uint32_t>(image.rgba[base + 1u]) << 8u) |
                        (static_cast<uint32_t>(image.rgba[base + 2u]) << 16u) |
                        (static_cast<uint32_t>(image.rgba[base + 3u]) << 24u);
                }
                destination += pixels;
            }
        }
        const auto started = std::chrono::steady_clock::now();
        if (!UploadArray(buffers_[0], nodes.data(), nodes.size())) {
            Disable("节点数据上传失败");
            return fail(unavailableReason_);
        }
        // The shader never dereferences the link buffer for empty graphs, but
        // Vulkan still requires a non-zero range bound to the descriptor.
        MaterialGpuLink dummyLink{};
        const MaterialGpuLink* linkData = links.empty() ? &dummyLink : links.data();
        const size_t linkCount = links.empty() ? 1u : links.size();
        if (!UploadArray(buffers_[1], linkData, linkCount)) {
            Disable("连接数据上传失败");
            return fail(unavailableReason_);
        }
        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        if (!EnsureBuffer(buffers_[2], pixelCount * sizeof(uint32_t))) {
            Disable("无法分配材质输出缓冲");
            return fail(unavailableReason_);
        }
        if (!texels.empty()) {
            if (!EnsureBuffer(buffers_[kImageBufferIndex], texels.size() * sizeof(uint32_t))) {
                return fail("无法分配图片纹理缓冲");
            }
            std::memcpy(buffers_[kImageBufferIndex].mapped, texels.data(),
                        texels.size() * sizeof(uint32_t));
        } else {
            // Unused image bindings still need a valid descriptor. The shader
            // guards sampling with pc.textureTexelCount, so one zero texel is enough.
            if (!EnsureBuffer(buffers_[kImageBufferIndex], 16)) {
                return fail("无法分配图片占位缓冲");
            }
            std::memset(buffers_[kImageBufferIndex].mapped, 0, 16);
        }
        UpdateDescriptors();

        VkResult result = vkResetCommandBuffer(commandBuffer_, 0);
        if (result != VK_SUCCESS) {
            Disable("vkResetCommandBuffer 失败");
            return fail(unavailableReason_);
        }
        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(commandBuffer_, &beginInfo);
        if (result != VK_SUCCESS) {
            Disable("vkBeginCommandBuffer 失败");
            return fail(unavailableReason_);
        }
        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
        vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout_,
                                0, 1, &descriptorSet_, 0, nullptr);
        MaterialPushConstants push;
        push.width = width;
        push.height = height;
        push.mode = static_cast<int>(mode);
        push.nodeCount = static_cast<int>(nodes.size());
        push.linkCount = static_cast<int>(links.size());
        push.surfaceNode = surfaceNode;
        push.bumpNode = bumpNode;
        push.textureTexelCount = static_cast<int>(texels.size());
        vkCmdPushConstants(commandBuffer_, pipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           sizeof(push), &push);
        vkCmdDispatch(commandBuffer_, (static_cast<uint32_t>(width) + 7u) / 8u,
                      (static_cast<uint32_t>(height) + 7u) / 8u, 1u);
        VkMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0,
                             nullptr);
        result = vkEndCommandBuffer(commandBuffer_);
        if (result != VK_SUCCESS) {
            Disable("vkEndCommandBuffer 失败");
            return fail(unavailableReason_);
        }
        result = vkResetFences(device_, 1, &fence_);
        if (result != VK_SUCCESS) {
            Disable("vkResetFences 失败");
            return fail(unavailableReason_);
        }
        VkSubmitInfo submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer_;
        result = vkQueueSubmit(queue_, 1, &submitInfo, fence_);
        if (result != VK_SUCCESS) {
            Disable("vkQueueSubmit 失败");
            return fail(unavailableReason_);
        }
        result = vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX);
        if (result != VK_SUCCESS) {
            Disable("vkWaitForFences 失败");
            return fail(unavailableReason_);
        }
        outRgba.resize(pixelCount);
        std::memcpy(outRgba.data(), buffers_[2].mapped, pixelCount * sizeof(Color));
        const auto finished = std::chrono::steady_clock::now();
        const double milliseconds =
            std::chrono::duration<double, std::milli>(finished - started).count();
        ++dispatches_;
        if (mode == MaterialComputeMode::Preview) {
            ++previewDispatches_;
        } else {
            ++bakeDispatches_;
        }
        pixels_ += static_cast<uint64_t>(pixelCount);
        lastMilliseconds_ = milliseconds;
        if (!loggedFirstDispatch_) {
            loggedFirstDispatch_ = true;
            LogInfo("GPU material compute active on '%s' (%s, %.2f ms)",
                    deviceName_.c_str(), mode == MaterialComputeMode::Preview ? "preview" : "bake",
                    milliseconds);
        }
        if (error) {
            error->clear();
        }
        return true;
    }

    MaterialGpuStats Stats() {
        std::lock_guard<std::mutex> lock(mutex_);
        MaterialGpuStats stats;
        stats.available = available_;
        stats.deviceName = deviceName_;
        stats.unavailableReason = unavailableReason_;
        stats.dispatches = dispatches_;
        stats.previewDispatches = previewDispatches_;
        stats.bakeDispatches = bakeDispatches_;
        stats.pixels = pixels_;
        stats.lastDispatchMilliseconds = lastMilliseconds_;
        return stats;
    }

private:
    struct GpuBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize capacity = 0;
        void* mapped = nullptr;
    };

    bool EnsureInitialized() {
        if (initialized_ || attempted_) {
            return available_;
        }
        attempted_ = true;
        if (EnvironmentDisablesMaterialGpu()) {
            unavailableReason_ = "disabled by INTRO_ENGINE_DISABLE_GPU_MATERIALS";
            return false;
        }
        if (!context_.Initialize(nullptr, false, true)) {
            unavailableReason_ = "无法创建支持计算的 Vulkan 设备";
            return false;
        }
        contextInitialized_ = true;
        device_ = context_.device;
        queue_ = context_.graphicsQueue;
        queueFamily_ = context_.graphicsFamily;
        deviceName_ = context_.properties.deviceName;
        if (!CreatePipeline()) {
            ShutdownDeviceObjects();
            unavailableReason_ = "无法创建材质计算管线";
            LogWarn("GPU material compute unavailable (%s)", unavailableReason_.c_str());
            return false;
        }
        initialized_ = true;
        available_ = true;
        unavailableReason_.clear();
        return true;
    }

    void Disable(const std::string& reason) {
        if (available_) {
            LogWarn("GPU material compute disabled after an error (%s)", reason.c_str());
        }
        available_ = false;
        unavailableReason_ = reason;
    }

    bool CreatePipeline() {
        VkShaderModuleCreateInfo moduleInfo{};
        moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        moduleInfo.codeSize = sizeof(kMaterialEvalSpirv);
        moduleInfo.pCode = reinterpret_cast<const uint32_t*>(kMaterialEvalSpirv);
        if (vkCreateShaderModule(device_, &moduleInfo, nullptr, &shaderModule_) != VK_SUCCESS) {
            return false;
        }
        std::array<VkDescriptorSetLayoutBinding, kBufferBindingCount> bindings{};
        for (uint32_t i = 0; i < kBufferBindingCount; ++i) {
            bindings[i].binding = i;
            bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        }
        VkDescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
        layoutInfo.pBindings = bindings.data();
        if (vkCreateDescriptorSetLayout(device_, &layoutInfo, nullptr, &descriptorSetLayout_) !=
            VK_SUCCESS) {
            return false;
        }
        VkPushConstantRange pushRange{};
        pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        pushRange.offset = 0;
        pushRange.size = sizeof(MaterialPushConstants);
        VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
        pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pipelineLayoutInfo.setLayoutCount = 1;
        pipelineLayoutInfo.pSetLayouts = &descriptorSetLayout_;
        pipelineLayoutInfo.pushConstantRangeCount = 1;
        pipelineLayoutInfo.pPushConstantRanges = &pushRange;
        if (vkCreatePipelineLayout(device_, &pipelineLayoutInfo, nullptr, &pipelineLayout_) !=
            VK_SUCCESS) {
            return false;
        }
        VkComputePipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipelineInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipelineInfo.stage.module = shaderModule_;
        pipelineInfo.stage.pName = "main";
        pipelineInfo.layout = pipelineLayout_;
        if (vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr,
                                     &pipeline_) != VK_SUCCESS) {
            return false;
        }
        VkDescriptorPoolSize poolSize{};
        poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        poolSize.descriptorCount = kBufferBindingCount;
        VkDescriptorPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        if (vkCreateDescriptorPool(device_, &poolInfo, nullptr, &descriptorPool_) != VK_SUCCESS) {
            return false;
        }
        VkDescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocateInfo.descriptorPool = descriptorPool_;
        allocateInfo.descriptorSetCount = 1;
        allocateInfo.pSetLayouts = &descriptorSetLayout_;
        if (vkAllocateDescriptorSets(device_, &allocateInfo, &descriptorSet_) != VK_SUCCESS) {
            return false;
        }
        VkCommandPoolCreateInfo commandPoolInfo{};
        commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        commandPoolInfo.queueFamilyIndex = queueFamily_;
        if (vkCreateCommandPool(device_, &commandPoolInfo, nullptr, &commandPool_) != VK_SUCCESS) {
            return false;
        }
        VkCommandBufferAllocateInfo commandInfo{};
        commandInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        commandInfo.commandPool = commandPool_;
        commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commandInfo.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device_, &commandInfo, &commandBuffer_) != VK_SUCCESS) {
            return false;
        }
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        return vkCreateFence(device_, &fenceInfo, nullptr, &fence_) == VK_SUCCESS;
    }

    uint32_t FindHostMemoryType(uint32_t memoryTypeBits) const {
        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(context_.physicalDevice, &memoryProperties);
        uint32_t fallback = UINT32_MAX;
        for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags flags = memoryProperties.memoryTypes[i].propertyFlags;
            if ((memoryTypeBits & (1u << i)) == 0u) {
                continue;
            }
            if ((flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
                if ((flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0u) {
                    return i;
                }
                if (fallback == UINT32_MAX) {
                    fallback = i;
                }
            }
        }
        return fallback;
    }

    void DestroyBuffer(GpuBuffer& buffer) {
        if (device_ == VK_NULL_HANDLE) {
            buffer = {};
            return;
        }
        if (buffer.mapped != nullptr && buffer.memory != VK_NULL_HANDLE) {
            vkUnmapMemory(device_, buffer.memory);
        }
        if (buffer.buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(device_, buffer.buffer, nullptr);
        }
        if (buffer.memory != VK_NULL_HANDLE) {
            vkFreeMemory(device_, buffer.memory, nullptr);
        }
        buffer = {};
    }

    bool EnsureBuffer(GpuBuffer& buffer, VkDeviceSize requiredSize) {
        const VkDeviceSize size = std::max<VkDeviceSize>(16, (requiredSize + 15u) & ~15u);
        if (buffer.buffer != VK_NULL_HANDLE && buffer.capacity >= size) {
            return true;
        }
        GpuBuffer replacement;
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = size;
        bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(device_, &bufferInfo, nullptr, &replacement.buffer) != VK_SUCCESS) {
            return false;
        }
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device_, replacement.buffer, &requirements);
        const uint32_t memoryType = FindHostMemoryType(requirements.memoryTypeBits);
        if (memoryType == UINT32_MAX) {
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        VkMemoryAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocateInfo.allocationSize = requirements.size;
        allocateInfo.memoryTypeIndex = memoryType;
        if (vkAllocateMemory(device_, &allocateInfo, nullptr, &replacement.memory) != VK_SUCCESS) {
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        if (vkBindBufferMemory(device_, replacement.buffer, replacement.memory, 0) != VK_SUCCESS) {
            vkFreeMemory(device_, replacement.memory, nullptr);
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        if (vkMapMemory(device_, replacement.memory, 0, VK_WHOLE_SIZE, 0, &replacement.mapped) !=
            VK_SUCCESS) {
            vkFreeMemory(device_, replacement.memory, nullptr);
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        replacement.capacity = size;
        DestroyBuffer(buffer);
        buffer = replacement;
        return true;
    }

    template <typename T>
    bool UploadArray(GpuBuffer& buffer, const T* data, size_t count) {
        if (count == 0 || data == nullptr) {
            return false;
        }
        const size_t bytes = count * sizeof(T);
        if (!EnsureBuffer(buffer, static_cast<VkDeviceSize>(bytes))) {
            return false;
        }
        std::memcpy(buffer.mapped, data, bytes);
        return true;
    }

    void UpdateDescriptors() {
        std::array<VkDescriptorBufferInfo, kBufferBindingCount> infos{};
        std::array<VkWriteDescriptorSet, kBufferBindingCount> writes{};
        for (uint32_t i = 0; i < kBufferBindingCount; ++i) {
            infos[i].buffer = buffers_[i].buffer;
            infos[i].offset = 0;
            infos[i].range = VK_WHOLE_SIZE;
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = descriptorSet_;
            writes[i].dstBinding = i;
            writes[i].dstArrayElement = 0;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].descriptorCount = 1;
            writes[i].pBufferInfo = &infos[i];
        }
        vkUpdateDescriptorSets(device_, static_cast<uint32_t>(writes.size()), writes.data(), 0,
                               nullptr);
    }

    void ShutdownDeviceObjects() {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }
        vkDeviceWaitIdle(device_);
        for (GpuBuffer& buffer : buffers_) {
            DestroyBuffer(buffer);
        }
        if (fence_ != VK_NULL_HANDLE) {
            vkDestroyFence(device_, fence_, nullptr);
            fence_ = VK_NULL_HANDLE;
        }
        if (commandPool_ != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device_, commandPool_, nullptr);
            commandPool_ = VK_NULL_HANDLE;
            commandBuffer_ = VK_NULL_HANDLE;
        }
        if (descriptorPool_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
            descriptorPool_ = VK_NULL_HANDLE;
            descriptorSet_ = VK_NULL_HANDLE;
        }
        if (pipeline_ != VK_NULL_HANDLE) {
            vkDestroyPipeline(device_, pipeline_, nullptr);
            pipeline_ = VK_NULL_HANDLE;
        }
        if (pipelineLayout_ != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
            pipelineLayout_ = VK_NULL_HANDLE;
        }
        if (descriptorSetLayout_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device_, descriptorSetLayout_, nullptr);
            descriptorSetLayout_ = VK_NULL_HANDLE;
        }
        if (shaderModule_ != VK_NULL_HANDLE) {
            vkDestroyShaderModule(device_, shaderModule_, nullptr);
            shaderModule_ = VK_NULL_HANDLE;
        }
        if (contextInitialized_) {
            context_.Shutdown();
            contextInitialized_ = false;
        }
        device_ = VK_NULL_HANDLE;
        queue_ = VK_NULL_HANDLE;
    }

    void Shutdown() {
        std::lock_guard<std::mutex> lock(mutex_);
        ShutdownDeviceObjects();
        initialized_ = false;
        available_ = false;
    }

    std::mutex mutex_;
    VulkanContext context_;
    bool contextInitialized_ = false;
    bool attempted_ = false;
    bool initialized_ = false;
    bool available_ = false;
    bool loggedFirstDispatch_ = false;
    std::string deviceName_;
    std::string unavailableReason_;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkShaderModule shaderModule_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    std::array<GpuBuffer, kBufferBindingCount> buffers_{};
    uint64_t dispatches_ = 0;
    uint64_t previewDispatches_ = 0;
    uint64_t bakeDispatches_ = 0;
    uint64_t pixels_ = 0;
    double lastMilliseconds_ = 0.0;
};

MaterialGpuEngine& Engine() {
    static MaterialGpuEngine engine;
    return engine;
}

} // namespace

std::filesystem::path ResolveMaterialImagePath(const std::filesystem::path& projectRoot,
                                               const std::string& storedPath) {
    size_t begin = 0;
    size_t end = storedPath.size();
    const auto isSpace = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (begin < end && isSpace(static_cast<unsigned char>(storedPath[begin]))) {
        ++begin;
    }
    while (end > begin && isSpace(static_cast<unsigned char>(storedPath[end - 1]))) {
        --end;
    }
    if (begin >= end) {
        return {};
    }
    std::filesystem::path path = platform::PathFromUtf8(storedPath.substr(begin, end - begin));
    if (path.is_absolute()) {
        return path.lexically_normal();
    }
    if (projectRoot.empty()) {
        return path.lexically_normal();
    }
    return (projectRoot / path).lexically_normal();
}

bool BuildMaterialGpuGraph(const material::Graph& graph,
                           std::vector<MaterialGpuNode>& outNodes,
                           std::vector<MaterialGpuLink>& outLinks, int& surfaceNode,
                           int& bumpNode, const std::filesystem::path& assetRoot,
                           std::vector<MaterialGpuImage>* outImages, std::string* error) {
    using namespace material;
    outNodes.clear();
    outLinks.clear();
    if (outImages != nullptr) {
        outImages->clear();
    }
    if (error != nullptr) {
        error->clear();
    }
    surfaceNode = -1;
    bumpNode = -1;
    const GraphNode* output = nullptr;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Output) {
            output = &node;
            break;
        }
    }
    if (!output) {
        return false;
    }
    // DFS post-order yields dependencies before the nodes that consume them.
    std::vector<int> state(graph.nodes.size(), 0);
    std::vector<int> order;
    std::function<bool(int)> visit = [&](int nodeId) -> bool {
        const int index = FindNodeIndex(graph, nodeId);
        if (index < 0) {
            return true;
        }
        if (state[static_cast<size_t>(index)] == 1) {
            return false; // Cycle: do not submit undefined work.
        }
        if (state[static_cast<size_t>(index)] == 2) {
            return true;
        }
        state[static_cast<size_t>(index)] = 1;
        for (const GraphLink& link : graph.links) {
            if (link.toNode == nodeId) {
                if (!visit(link.fromNode)) {
                    return false;
                }
            }
        }
        state[static_cast<size_t>(index)] = 2;
        order.push_back(nodeId);
        return true;
    };
    if (!visit(output->id)) {
        return false;
    }
    if (order.empty() || static_cast<int>(order.size()) > kMaxNodes) {
        return false;
    }
    std::vector<int> idToIndex(graph.nodes.size(), -1);
    std::map<std::string, int> imageIndexByPath;
    std::map<int, int> nodeImageIndex;
    std::vector<uint64_t> imageOffsets;
    uint64_t totalImageTexels = 0;
    auto recordError = [error](const std::string& message) {
        if (error != nullptr && error->empty()) {
            *error = message;
        }
    };
    const std::set<int> reachableIds(order.begin(), order.end());
    // Decode every Image node so the inspector can show thumbnails and
    // dimensions even before the node is wired into the output. Only errors on
    // reachable nodes are reported: dangling nodes never affect the material.
    if (outImages != nullptr) {
        for (const GraphNode& source : graph.nodes) {
            if (source.type != NodeType::Image) {
                continue;
            }
            const bool reachable = reachableIds.count(source.id) > 0;
            if (source.imagePath.empty()) {
                if (reachable) {
                    recordError("图片纹理节点尚未选择图片");
                }
                continue;
            }
            const std::filesystem::path resolved =
                ResolveMaterialImagePath(assetRoot, source.imagePath);
            const std::string key = resolved.generic_u8string();
            auto existing = imageIndexByPath.find(key);
            int imageIndex = -1;
            if (existing != imageIndexByPath.end()) {
                imageIndex = existing->second;
            } else {
                std::string loadError;
                SceneTexturePtr texture = LoadSceneTextureFile(resolved, loadError);
                if (!texture || !texture->Valid()) {
                    if (reachable) {
                        recordError(std::string(Tr("图片纹理无法加载（")) + source.imagePath +
                                    Tr("）：") +
                                    (loadError.empty() ? std::string(Tr("无法读取图片")) : loadError));
                    }
                } else {
                    const uint64_t pixels =
                        static_cast<uint64_t>(texture->width) * texture->height;
                    if (pixels > kMaxMaterialImageTexels - totalImageTexels) {
                        if (reachable) {
                            recordError(std::string(Tr("图片纹理数据过大（最多 64M 像素）：")) +
                                        source.imagePath);
                        }
                    } else {
                        MaterialGpuImage image;
                        image.width = texture->width;
                        image.height = texture->height;
                        image.rgba = texture->rgba;
                        image.sourcePath = key;
                        imageIndex = static_cast<int>(outImages->size());
                        outImages->push_back(std::move(image));
                        imageIndexByPath.emplace(key, imageIndex);
                        imageOffsets.push_back(totalImageTexels);
                        totalImageTexels += pixels;
                    }
                }
            }
            if (imageIndex >= 0) {
                nodeImageIndex[source.id] = imageIndex;
            }
        }
    }
    for (int id : order) {
        const int sourceIndex = FindNodeIndex(graph, id);
        if (sourceIndex < 0) {
            return false;
        }
        idToIndex[static_cast<size_t>(sourceIndex)] = static_cast<int>(outNodes.size());
        const GraphNode& source = graph.nodes[static_cast<size_t>(sourceIndex)];
        MaterialGpuNode packed;
        packed.type = static_cast<int>(source.type);
        auto foundImage = nodeImageIndex.find(source.id);
        if (foundImage != nodeImageIndex.end()) {
            const int imageIndex = foundImage->second;
            const MaterialGpuImage& image = (*outImages)[static_cast<size_t>(imageIndex)];
            packed.imageTexelOffset =
                static_cast<int>(imageOffsets[static_cast<size_t>(imageIndex)]);
            packed.imageWidth = static_cast<int>(image.width);
            packed.imageHeight = static_cast<int>(image.height);
        }
        for (int i = 0; i < kParamCount; ++i) {
            packed.params[i] = source.params[static_cast<size_t>(i)];
        }
        for (int& linkIndex : packed.inputLink) {
            linkIndex = -1;
        }
        outNodes.push_back(packed);
    }
    auto packedIndex = [&](int nodeId) -> int {
        const int source = FindNodeIndex(graph, nodeId);
        return source >= 0 ? idToIndex[static_cast<size_t>(source)] : -1;
    };
    // Outputs are stored densely: only (node, pin) pairs referenced by an
    // accepted link get one of the 64 vec4 slots. This keeps the evaluator's
    // local output table small even though Image Texture now exposes six pins.
    std::map<std::pair<int, int>, int> outputSlotByNodePin;
    int nextOutputSlot = 0;
    for (const GraphLink& link : graph.links) {
        const int from = packedIndex(link.fromNode);
        const int to = packedIndex(link.toNode);
        if (from < 0 || to < 0) {
            continue;
        }
        const NodeDesc& fromInfo = NodeInfo(graph.nodes[static_cast<size_t>(FindNodeIndex(graph, link.fromNode))].type);
        const NodeDesc& toInfo = NodeInfo(graph.nodes[static_cast<size_t>(FindNodeIndex(graph, link.toNode))].type);
        if (link.fromPin < 0 || link.fromPin >= fromInfo.outputCount || link.toPin < 0 ||
            link.toPin >= toInfo.inputCount ||
            !PinKindCompatible(fromInfo.outputs[link.fromPin].kind, toInfo.inputs[link.toPin].kind)) {
            continue;
        }
        if (static_cast<int>(outLinks.size()) >= kMaxLinks) {
            return false;
        }
        const std::pair<int, int> outputKey{from, link.fromPin};
        auto slotIt = outputSlotByNodePin.find(outputKey);
        int fromSlot = -1;
        if (slotIt == outputSlotByNodePin.end()) {
            if (nextOutputSlot >= kMaxOutputSlots) {
                return false;
            }
            fromSlot = nextOutputSlot++;
            outputSlotByNodePin.emplace(outputKey, fromSlot);
            outNodes[static_cast<size_t>(from)].outputSlot[link.fromPin] = fromSlot;
        } else {
            fromSlot = slotIt->second;
        }
        MaterialGpuLink packedLink;
        packedLink.from = from;
        packedLink.fromPin = link.fromPin;
        packedLink.to = to;
        packedLink.toPin = link.toPin;
        packedLink.fromSlot = fromSlot;
        const int packedLinkIndex = static_cast<int>(outLinks.size());
        outLinks.push_back(packedLink);
        if (outNodes[static_cast<size_t>(to)].inputLink[link.toPin] >= 0) {
            return false; // Multiple links into one input are invalid.
        }
        outNodes[static_cast<size_t>(to)].inputLink[link.toPin] = packedLinkIndex;
    }
    const int outputIndex = packedIndex(output->id);
    if (outputIndex < 0) {
        return false;
    }
    const int surfaceLink = outNodes[static_cast<size_t>(outputIndex)].inputLink[0];
    if (surfaceLink >= 0) {
        const int source = outLinks[static_cast<size_t>(surfaceLink)].from;
        if (outNodes[static_cast<size_t>(source)].type == static_cast<int>(NodeType::Principled)) {
            surfaceNode = source;
            const int normalLink = outNodes[static_cast<size_t>(surfaceNode)].inputLink[5];
            if (normalLink >= 0) {
                const int normalSource = outLinks[static_cast<size_t>(normalLink)].from;
                if (outNodes[static_cast<size_t>(normalSource)].type ==
                    static_cast<int>(NodeType::Bump)) {
                    bumpNode = normalSource;
                }
            }
        }
    }
    return true;
}

bool EvaluateMaterialGpu(const std::vector<MaterialGpuNode>& nodes,
                         const std::vector<MaterialGpuLink>& links, int width, int height,
                         MaterialComputeMode mode, int surfaceNode, int bumpNode,
                         std::vector<Color>& outRgba, std::string* error,
                         const std::vector<MaterialGpuImage>* images) {
    return Engine().Evaluate(nodes, links, width, height, mode, surfaceNode, bumpNode, outRgba,
                             error, images);
}

MaterialGpuStats QueryMaterialGpuStats() { return Engine().Stats(); }

void SetMaterialGpuEnabled(bool enabled) {
    g_materialGpuEnabled.store(enabled, std::memory_order_relaxed);
}

bool MaterialGpuEnabled() { return g_materialGpuEnabled.load(std::memory_order_relaxed); }

} // namespace intro
