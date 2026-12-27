#include "render/gpu/gpu_shadow.h"

#include "gpu_shadow_shader.h"
#include "core/log.h"
#include "render/vk_context.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace intro {
namespace {

constexpr uint32_t kBufferBindingCount = 11;
constexpr int kSoftShadowRayCount = 16;
constexpr int kShadowRotationCount = 128;

std::atomic<bool> g_accelerationEnabled{true};

bool EnvironmentDisablesGpuShadows() {
    const char* value = std::getenv("INTRO_ENGINE_DISABLE_GPU_SHADOWS");
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

bool IsVulkanSuccess(VkResult result) { return result == VK_SUCCESS; }

class GpuShadowAccelerator {
public:
    GpuShadowAccelerator() = default;
    ~GpuShadowAccelerator() { Shutdown(); }

    GpuShadowAccelerator(const GpuShadowAccelerator&) = delete;
    GpuShadowAccelerator& operator=(const GpuShadowAccelerator&) = delete;

    bool Compute(const GpuShadowFrame& frame, float* output, size_t outputCount) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!GpuShadowAccelerationEnabled()) {
            return false;
        }
        if (!EnsureInitialized()) {
            return false;
        }
        if (!ValidateFrame(frame, output, outputCount)) {
            return false;
        }
        const auto started = std::chrono::steady_clock::now();
        if (!UploadFrame(frame)) {
            Disable("upload failed");
            return false;
        }
        const VkDeviceSize requiredOutput =
            static_cast<VkDeviceSize>(frame.width) * static_cast<VkDeviceSize>(frame.height) *
            static_cast<VkDeviceSize>(frame.lightCount) * sizeof(float);
        if (!EnsureBuffer(buffers_[10], requiredOutput)) {
            Disable("could not allocate the visibility readback buffer");
            return false;
        }
        UpdateDescriptors();

        VkResult result = vkResetCommandBuffer(commandBuffer_, 0);
        if (!IsVulkanSuccess(result)) {
            Disable("vkResetCommandBuffer failed");
            return false;
        }
        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(commandBuffer_, &beginInfo);
        if (!IsVulkanSuccess(result)) {
            Disable("vkBeginCommandBuffer failed");
            return false;
        }

        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
        vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE,
                                pipelineLayout_, 0, 1, &descriptorSet_, 0, nullptr);
        const uint32_t pushConstants[5] = {
            static_cast<uint32_t>(frame.width), static_cast<uint32_t>(frame.height),
            static_cast<uint32_t>(frame.lightCount), static_cast<uint32_t>(frame.surfaceCount),
            static_cast<uint32_t>(frame.casterCount)};
        vkCmdPushConstants(commandBuffer_, pipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           sizeof(pushConstants), pushConstants);
        vkCmdDispatch(commandBuffer_, (static_cast<uint32_t>(frame.width) + 7u) / 8u,
                      (static_cast<uint32_t>(frame.height) + 7u) / 8u, 1u);

        // Make shader writes visible to the host before the fence is signalled.
        VkMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0,
                             nullptr);
        result = vkEndCommandBuffer(commandBuffer_);
        if (!IsVulkanSuccess(result)) {
            Disable("vkEndCommandBuffer failed");
            return false;
        }
        result = vkResetFences(device_, 1, &fence_);
        if (!IsVulkanSuccess(result)) {
            Disable("vkResetFences failed");
            return false;
        }
        VkSubmitInfo submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer_;
        result = vkQueueSubmit(queue_, 1, &submitInfo, fence_);
        if (!IsVulkanSuccess(result)) {
            Disable("vkQueueSubmit failed");
            return false;
        }
        result = vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX);
        if (!IsVulkanSuccess(result)) {
            Disable("vkWaitForFences failed");
            return false;
        }
        std::memcpy(output, buffers_[10].mapped, static_cast<size_t>(requiredOutput));

        const auto finished = std::chrono::steady_clock::now();
        const double milliseconds =
            std::chrono::duration<double, std::milli>(finished - started).count();
        ++dispatches_;
        cells_ += static_cast<uint64_t>(frame.width) * static_cast<uint64_t>(frame.height);
        lastDispatchMilliseconds_ = milliseconds;
        totalDispatchMilliseconds_ += milliseconds;
        if (!loggedFirstDispatch_) {
            loggedFirstDispatch_ = true;
            LogInfo("GPU shadow compute active on '%s' (%d triangles, %d caster(s))",
                    deviceName_.c_str(), frame.triangleCount, frame.casterCount);
        }
        return true;
    }

    GpuShadowStats QueryStats() {
        std::lock_guard<std::mutex> lock(mutex_);
        GpuShadowStats stats;
        stats.available = available_;
        stats.deviceName = deviceName_;
        stats.unavailableReason = unavailableReason_;
        stats.dispatches = dispatches_;
        stats.cells = cells_;
        stats.lastDispatchMilliseconds = lastDispatchMilliseconds_;
        stats.totalDispatchMilliseconds = totalDispatchMilliseconds_;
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
        if (initialized_) {
            return available_;
        }
        if (attempted_) {
            return available_;
        }
        attempted_ = true;
        if (EnvironmentDisablesGpuShadows()) {
            unavailableReason_ = "disabled by INTRO_ENGINE_DISABLE_GPU_SHADOWS";
            LogInfo("GPU shadow compute disabled by environment; using software shadows");
            return false;
        }
        if (!context_.Initialize(nullptr, false, true)) {
            return FailInitialization("could not create a compute-capable Vulkan device");
        }
        contextInitialized_ = true;
        device_ = context_.device;
        queue_ = context_.graphicsQueue;
        queueFamily_ = context_.graphicsFamily;
        deviceName_ = context_.properties.deviceName;

        if (!CreatePipeline()) {
            ShutdownDeviceObjects();
            return FailInitialization("could not create the shadow compute pipeline");
        }
        if (!CreateSamples()) {
            ShutdownDeviceObjects();
            return FailInitialization("could not upload the soft-shadow sample pattern");
        }
        initialized_ = true;
        available_ = true;
        LogInfo("GPU shadow accelerator initialized on '%s'", deviceName_.c_str());
        return true;
    }

    bool FailInitialization(const char* reason) {
        unavailableReason_ = reason;
        available_ = false;
        LogWarn("GPU shadow compute unavailable (%s); using software shadows", reason);
        return false;
    }

    void Disable(const char* reason) {
        if (available_) {
            LogWarn("GPU shadow compute disabled after an error (%s); using software shadows",
                    reason);
        }
        unavailableReason_ = reason;
        available_ = false;
    }

    VkDevice Device() const { return device_; }

    bool CreatePipeline() {
        VkShaderModuleCreateInfo moduleInfo{};
        moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        moduleInfo.codeSize = sizeof(kGpuShadowSpirv);
        moduleInfo.pCode = reinterpret_cast<const uint32_t*>(kGpuShadowSpirv);
        VkResult result = vkCreateShaderModule(device_, &moduleInfo, nullptr, &shaderModule_);
        if (!IsVulkanSuccess(result)) {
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
        result = vkCreateDescriptorSetLayout(device_, &layoutInfo, nullptr,
                                             &descriptorSetLayout_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }

        VkPushConstantRange pushRange{};
        pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        pushRange.offset = 0;
        pushRange.size = 5 * sizeof(uint32_t);
        VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
        pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pipelineLayoutInfo.setLayoutCount = 1;
        pipelineLayoutInfo.pSetLayouts = &descriptorSetLayout_;
        pipelineLayoutInfo.pushConstantRangeCount = 1;
        pipelineLayoutInfo.pPushConstantRanges = &pushRange;
        result = vkCreatePipelineLayout(device_, &pipelineLayoutInfo, nullptr,
                                        &pipelineLayout_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }

        VkComputePipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipelineInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipelineInfo.stage.module = shaderModule_;
        pipelineInfo.stage.pName = "main";
        pipelineInfo.layout = pipelineLayout_;
        result = vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr,
                                          &pipeline_);
        if (!IsVulkanSuccess(result)) {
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
        result = vkCreateDescriptorPool(device_, &poolInfo, nullptr, &descriptorPool_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }
        VkDescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocateInfo.descriptorPool = descriptorPool_;
        allocateInfo.descriptorSetCount = 1;
        allocateInfo.pSetLayouts = &descriptorSetLayout_;
        result = vkAllocateDescriptorSets(device_, &allocateInfo, &descriptorSet_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }

        VkCommandPoolCreateInfo commandPoolInfo{};
        commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        commandPoolInfo.queueFamilyIndex = queueFamily_;
        result = vkCreateCommandPool(device_, &commandPoolInfo, nullptr, &commandPool_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }
        VkCommandBufferAllocateInfo commandInfo{};
        commandInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        commandInfo.commandPool = commandPool_;
        commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commandInfo.commandBufferCount = 1;
        result = vkAllocateCommandBuffers(device_, &commandInfo, &commandBuffer_);
        if (!IsVulkanSuccess(result)) {
            return false;
        }
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        result = vkCreateFence(device_, &fenceInfo, nullptr, &fence_);
        return IsVulkanSuccess(result);
    }

    bool CreateSamples() {
        // Same golden-angle disc and pre-rotated 128-entry table as the CPU
        // renderer. Sharing it keeps penumbra noise and rotation decorrelation
        // identical on both paths.
        std::vector<float> table(static_cast<size_t>(kShadowRotationCount) *
                                 static_cast<size_t>(kSoftShadowRayCount) * 2u);
        for (int rotation = 0; rotation < kShadowRotationCount; ++rotation) {
            const float angle =
                static_cast<float>(rotation) * (6.28318530718f /
                                                static_cast<float>(kShadowRotationCount));
            const float cosRotation = std::cos(angle);
            const float sinRotation = std::sin(angle);
            for (int i = 0; i < kSoftShadowRayCount; ++i) {
                const float radius = std::sqrt((static_cast<float>(i) + 0.5f) /
                                               static_cast<float>(kSoftShadowRayCount));
                const float baseAngle = static_cast<float>(i) * 2.39996323f;
                const float baseX = std::cos(baseAngle) * radius;
                const float baseY = std::sin(baseAngle) * radius;
                const size_t offset =
                    (static_cast<size_t>(rotation) * kSoftShadowRayCount + i) * 2u;
                table[offset] = baseX * cosRotation - baseY * sinRotation;
                table[offset + 1u] = baseX * sinRotation + baseY * cosRotation;
            }
        }
        return UploadBytes(buffers_[9], table.data(), table.size() * sizeof(float));
    }

    uint32_t FindHostMemoryType(uint32_t memoryTypeBits) const {
        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(context_.physicalDevice, &memoryProperties);
        uint32_t fallback = UINT32_MAX;
        for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags flags = memoryProperties.memoryTypes[i].propertyFlags;
            if ((memoryTypeBits & (1u << i)) != 0u &&
                (flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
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
        VkResult result = vkCreateBuffer(device_, &bufferInfo, nullptr, &replacement.buffer);
        if (!IsVulkanSuccess(result)) {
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
        result = vkAllocateMemory(device_, &allocateInfo, nullptr, &replacement.memory);
        if (!IsVulkanSuccess(result)) {
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        result = vkBindBufferMemory(device_, replacement.buffer, replacement.memory, 0);
        if (!IsVulkanSuccess(result)) {
            vkFreeMemory(device_, replacement.memory, nullptr);
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        result = vkMapMemory(device_, replacement.memory, 0, VK_WHOLE_SIZE, 0,
                             &replacement.mapped);
        if (!IsVulkanSuccess(result)) {
            vkFreeMemory(device_, replacement.memory, nullptr);
            vkDestroyBuffer(device_, replacement.buffer, nullptr);
            return false;
        }
        replacement.capacity = size;
        DestroyBuffer(buffer);
        buffer = replacement;
        return true;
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

    bool UploadBytes(GpuBuffer& buffer, const void* data, size_t byteCount) {
        if (!EnsureBuffer(buffer, static_cast<VkDeviceSize>(byteCount))) {
            return false;
        }
        if (byteCount > 0 && data != nullptr) {
            std::memcpy(buffer.mapped, data, byteCount);
        }
        return true;
    }

    template <typename T>
    bool UploadArray(GpuBuffer& buffer, const T* data, size_t count) {
        if (count > 0 && data == nullptr) {
            return false;
        }
        return UploadBytes(buffer, data, count * sizeof(T));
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

    bool ValidateFrame(const GpuShadowFrame& frame, const float* output,
                       size_t outputCount) const {
        if (frame.width <= 0 || frame.height <= 0 || frame.width > 8192 ||
            frame.height > 8192 || frame.lightCount <= 0 || frame.surfaceCount <= 0 ||
            frame.casterCount <= 0 || frame.worldPositions == nullptr ||
            frame.pixelSurfaces == nullptr || frame.surfaces == nullptr ||
            frame.surfaceShadowCapable == nullptr || frame.lights == nullptr ||
            frame.casters == nullptr || frame.triangles == nullptr ||
            frame.triangleCount <= 0 || output == nullptr) {
            return false;
        }
        if ((frame.nodeCount > 0 && frame.nodes == nullptr) ||
            (frame.orderCount > 0 && frame.bvhOrder == nullptr) ||
            frame.nodeCount < 0 || frame.orderCount < 0) {
            return false;
        }
        const size_t cells =
            static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height);
        const size_t requiredFloats =
            cells * static_cast<size_t>(frame.lightCount);
        return outputCount >= requiredFloats;
    }

    bool UploadFrame(const GpuShadowFrame& frame) {
        const size_t cells =
            static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height);
        const size_t surfaceCount = static_cast<size_t>(frame.surfaceCount);
        const size_t shadowFlags =
            surfaceCount * static_cast<size_t>(frame.lightCount);
        if (!UploadArray(buffers_[0], frame.worldPositions, cells)) return false;
        if (!UploadArray(buffers_[1], frame.pixelSurfaces, cells)) return false;
        if (!UploadArray(buffers_[2], frame.surfaces, surfaceCount)) return false;
        if (!UploadArray(buffers_[3], frame.surfaceShadowCapable, shadowFlags)) return false;
        if (!UploadArray(buffers_[4], frame.lights,
                           static_cast<size_t>(frame.lightCount))) return false;
        if (!UploadArray(buffers_[5], frame.casters,
                           static_cast<size_t>(frame.casterCount))) return false;
        if (!UploadArray(buffers_[6], frame.nodes, static_cast<size_t>(frame.nodeCount))) return false;
        if (!UploadArray(buffers_[7], frame.bvhOrder,
                           static_cast<size_t>(frame.orderCount))) return false;
        return UploadArray(buffers_[8], frame.triangles,
                           static_cast<size_t>(frame.triangleCount));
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
    uint64_t cells_ = 0;
    double lastDispatchMilliseconds_ = 0.0;
    double totalDispatchMilliseconds_ = 0.0;
};

GpuShadowAccelerator& Accelerator() {
    static GpuShadowAccelerator accelerator;
    return accelerator;
}

} // namespace

bool ComputeGpuShadowVisibility(const GpuShadowFrame& frame, float* output,
                                size_t outputCount) {
    return Accelerator().Compute(frame, output, outputCount);
}

GpuShadowStats QueryGpuShadowStats() { return Accelerator().QueryStats(); }

void SetGpuShadowAccelerationEnabled(bool enabled) {
    g_accelerationEnabled.store(enabled, std::memory_order_relaxed);
}

bool GpuShadowAccelerationEnabled() {
    return g_accelerationEnabled.load(std::memory_order_relaxed);
}

} // namespace intro
