#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "render/vk_renderer.h"

#include "render/draw.h"
#include "render/font.h"
#include "core/log.h"
#include "ui_shaders.h"
#include "render/vk_context.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <vector>

namespace intro {
namespace {

constexpr VkDeviceSize kInitialVertexBytes = 4ull * 1024ull * 1024ull;
constexpr VkDeviceSize kInitialStagingBytes = 16ull * 1024ull * 1024ull;
constexpr VkDeviceSize kInitialBitmapStagingBytes = 2ull * 1024ull * 1024ull;
constexpr uint32_t kFontAtlasSize = static_cast<uint32_t>(FontAtlas::kAtlasSize);
constexpr size_t kMaxBitmapImagesPerFrame = 128;
// Presentation may legally wait for the compositor (for example while the
// window is hidden, occluded or on another virtual desktop). Never let a
// swapchain stall turn into an unresponsive window loop: retry next frame.
constexpr uint64_t kFrameFenceTimeoutNs = 1'000'000'000ull;
constexpr uint64_t kAcquireTimeoutNs = 100'000'000ull;

VkImageMemoryBarrier MakeImageBarrier(VkImage image, VkImageLayout oldLayout,
                                      VkImageLayout newLayout, VkAccessFlags srcAccess,
                                      VkAccessFlags dstAccess) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    return barrier;
}

VkShaderModule CreateShaderModule(VkDevice device, const unsigned char* data, size_t size) {
    std::vector<uint32_t> words((size + 3) / 4, 0);
    std::memcpy(words.data(), data, size);

    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = size;
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

UiRenderer::UiRenderer(VulkanContext& context) : context_(context) {}

UiRenderer::~UiRenderer() { Shutdown(); }

VkFormat UiRenderer::ChooseOffscreenFormat() const {
    const VkFormat candidates[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
    for (VkFormat format : candidates) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(context_.physicalDevice, format, &properties);
        if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) {
            return format;
        }
    }
    return VK_FORMAT_B8G8R8A8_UNORM;
}

VkSampleCountFlagBits UiRenderer::ChooseSampleCount(VkFormat format) const {
    if ((context_.properties.limits.framebufferColorSampleCounts & VK_SAMPLE_COUNT_4_BIT) == 0) {
        return VK_SAMPLE_COUNT_1_BIT;
    }
    VkImageFormatProperties properties{};
    const VkResult result = vkGetPhysicalDeviceImageFormatProperties(
        context_.physicalDevice, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 0, &properties);
    if (result == VK_SUCCESS && (properties.sampleCounts & VK_SAMPLE_COUNT_4_BIT) != 0) {
        return VK_SAMPLE_COUNT_4_BIT;
    }
    return VK_SAMPLE_COUNT_1_BIT;
}

bool UiRenderer::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                              VkMemoryPropertyFlags properties, VkBuffer& buffer,
                              VkDeviceMemory& memory) const {
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
        LogError("vkCreateBuffer failed (size %llu)", static_cast<unsigned long long>(size));
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, buffer, &requirements);
    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex =
        context_.FindMemoryType(requirements.memoryTypeBits, properties);
    if (vkAllocateMemory(context_.device, &allocateInfo, nullptr, &memory) != VK_SUCCESS) {
        LogError("vkAllocateMemory (buffer) failed");
        vkDestroyBuffer(context_.device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        return false;
    }
    if (vkBindBufferMemory(context_.device, buffer, memory, 0) != VK_SUCCESS) {
        LogError("vkBindBufferMemory failed");
        vkFreeMemory(context_.device, memory, nullptr);
        vkDestroyBuffer(context_.device, buffer, nullptr);
        memory = VK_NULL_HANDLE;
        buffer = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool UiRenderer::CreateImage2D(uint32_t width, uint32_t height, VkFormat format,
                               VkSampleCountFlagBits samples, VkImageUsageFlags usage,
                               VkImage& image, VkDeviceMemory& memory) const {
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {width, height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = samples;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = usage;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(context_.device, &imageInfo, nullptr, &image) != VK_SUCCESS) {
        LogError("vkCreateImage failed (%ux%u)", width, height);
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(context_.device, image, &requirements);
    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = context_.FindMemoryType(requirements.memoryTypeBits,
                                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(context_.device, &allocateInfo, nullptr, &memory) != VK_SUCCESS) {
        LogError("vkAllocateMemory (image) failed");
        vkDestroyImage(context_.device, image, nullptr);
        image = VK_NULL_HANDLE;
        return false;
    }
    if (vkBindImageMemory(context_.device, image, memory, 0) != VK_SUCCESS) {
        LogError("vkBindImageMemory failed");
        vkFreeMemory(context_.device, memory, nullptr);
        vkDestroyImage(context_.device, image, nullptr);
        memory = VK_NULL_HANDLE;
        image = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

VkImageView UiRenderer::CreateImageView(VkImage image, VkFormat format,
                                        VkImageAspectFlags aspect) const {
    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = aspect;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    VkImageView view = VK_NULL_HANDLE;
    if (vkCreateImageView(context_.device, &viewInfo, nullptr, &view) != VK_SUCCESS) {
        LogError("vkCreateImageView failed");
        return VK_NULL_HANDLE;
    }
    return view;
}

bool UiRenderer::InitializeWindow(GLFWwindow* window) {
    offscreen_ = false;
    window_ = window;
    frameCount_ = 2;
    frameIndex_ = 0;

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) {
        LogError("Window framebuffer has zero size");
        return false;
    }

    if (!CreateSwapchain(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
        return false;
    }
    samples_ = ChooseSampleCount(format_);
    if (!CreateRenderPass()) {
        return false;
    }
    if (!CreateCommonResources()) {
        return false;
    }
    if (!CreatePipelines()) {
        return false;
    }
    if (!CreateFrameResources()) {
        return false;
    }
    if (!CreateTargetImages()) {
        return false;
    }
    if (!CreateFramebuffers()) {
        return false;
    }
    LogInfo("Window renderer initialized (%ux%u, %u samples)", extent_.width, extent_.height,
            samples_ == VK_SAMPLE_COUNT_4_BIT ? 4u : 1u);
    return true;
}

bool UiRenderer::InitializeOffscreen(VkExtent2D extent) {
    offscreen_ = true;
    window_ = nullptr;
    frameCount_ = 1;
    frameIndex_ = 0;
    extent_ = extent;
    format_ = ChooseOffscreenFormat();
    samples_ = ChooseSampleCount(format_);

    if (extent.width == 0 || extent.height == 0) {
        LogError("Offscreen extent is zero");
        return false;
    }
    if (!CreateOffscreenTarget(extent)) {
        return false;
    }
    if (!CreateRenderPass()) {
        return false;
    }
    if (!CreateCommonResources()) {
        return false;
    }
    if (!CreatePipelines()) {
        return false;
    }
    if (!CreateFrameResources()) {
        return false;
    }
    if (!CreateTargetImages()) {
        return false;
    }
    if (!CreateFramebuffers()) {
        return false;
    }
    if (!CreateReadbackBuffer()) {
        return false;
    }
    LogInfo("Offscreen renderer initialized (%ux%u, %u samples)", extent_.width, extent_.height,
            samples_ == VK_SAMPLE_COUNT_4_BIT ? 4u : 1u);
    return true;
}

bool UiRenderer::CreateSwapchain(uint32_t width, uint32_t height) {
    VkSurfaceCapabilitiesKHR capabilities{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context_.physicalDevice, context_.surface,
                                                  &capabilities) != VK_SUCCESS) {
        LogError("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed");
        return false;
    }

    extent_.width = std::clamp(width, capabilities.minImageExtent.width,
                               capabilities.maxImageExtent.width);
    extent_.height = std::clamp(height, capabilities.minImageExtent.height,
                                capabilities.maxImageExtent.height);
    if (capabilities.currentExtent.width != UINT32_MAX) {
        extent_ = capabilities.currentExtent;
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(context_.physicalDevice, context_.surface, &formatCount,
                                         nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(context_.physicalDevice, context_.surface, &formatCount,
                                         formats.data());
    if (formats.empty()) {
        LogError("The swapchain surface has no formats");
        return false;
    }

    if (format_ == VK_FORMAT_UNDEFINED) {
        const VkFormat preferredFormats[] = {VK_FORMAT_B8G8R8A8_UNORM,
                                             VK_FORMAT_R8G8B8A8_UNORM};
        bool found = false;
        for (VkFormat preferred : preferredFormats) {
            for (const auto& candidate : formats) {
                if (candidate.format == preferred &&
                    candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    format_ = candidate.format;
                    colorSpace_ = candidate.colorSpace;
                    found = true;
                    break;
                }
            }
            if (found) {
                break;
            }
        }
        if (!found) {
            format_ = formats.front().format;
            colorSpace_ = formats.front().colorSpace;
        }
    } else {
        bool stillSupported = false;
        for (const auto& candidate : formats) {
            if (candidate.format == format_ && candidate.colorSpace == colorSpace_) {
                stillSupported = true;
                break;
            }
        }
        if (!stillSupported) {
            LogError("The current swapchain format is no longer supported");
            return false;
        }
    }

    uint32_t presentModeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(context_.physicalDevice, context_.surface,
                                              &presentModeCount, nullptr);
    std::vector<VkPresentModeKHR> presentModes(presentModeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(context_.physicalDevice, context_.surface,
                                              &presentModeCount, presentModes.data());
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    for (VkPresentModeKHR mode : presentModes) {
        if (mode == VK_PRESENT_MODE_FIFO_KHR) {
            presentMode = mode;
            break;
        }
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount) {
        imageCount = capabilities.maxImageCount;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if ((capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) == 0) {
        compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    }

    VkSwapchainCreateInfoKHR swapchainInfo{};
    swapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swapchainInfo.surface = context_.surface;
    swapchainInfo.minImageCount = imageCount;
    swapchainInfo.imageFormat = format_;
    swapchainInfo.imageColorSpace = colorSpace_;
    swapchainInfo.imageExtent = extent_;
    swapchainInfo.imageArrayLayers = 1;
    swapchainInfo.imageUsage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const uint32_t queueFamilies[] = {context_.graphicsFamily, context_.presentFamily};
    if (context_.graphicsFamily != context_.presentFamily) {
        swapchainInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        swapchainInfo.queueFamilyIndexCount = 2;
        swapchainInfo.pQueueFamilyIndices = queueFamilies;
    } else {
        swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    swapchainInfo.preTransform = capabilities.currentTransform;
    swapchainInfo.compositeAlpha = compositeAlpha;
    swapchainInfo.presentMode = presentMode;
    swapchainInfo.clipped = VK_TRUE;
    swapchainInfo.oldSwapchain = VK_NULL_HANDLE;

    if (vkCreateSwapchainKHR(context_.device, &swapchainInfo, nullptr, &swapchain_) !=
        VK_SUCCESS) {
        LogError("vkCreateSwapchainKHR failed");
        return false;
    }

    uint32_t actualImageCount = 0;
    vkGetSwapchainImagesKHR(context_.device, swapchain_, &actualImageCount, nullptr);
    swapchainImages_.resize(actualImageCount);
    vkGetSwapchainImagesKHR(context_.device, swapchain_, &actualImageCount,
                            swapchainImages_.data());

    imageRenderFinished_.reserve(swapchainImages_.size());
    for (size_t i = 0; i < swapchainImages_.size(); ++i) {
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkSemaphore semaphore = VK_NULL_HANDLE;
        if (vkCreateSemaphore(context_.device, &semaphoreInfo, nullptr, &semaphore) !=
            VK_SUCCESS) {
            LogError("Could not create swapchain presentation semaphores");
            return false;
        }
        imageRenderFinished_.push_back(semaphore);
    }

    if (!CreateSwapchainViews()) {
        return false;
    }
    return true;
}

bool UiRenderer::CreateSwapchainViews() {
    for (VkImageView view : swapchainViews_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(context_.device, view, nullptr);
        }
    }
    swapchainViews_.clear();
    swapchainViews_.reserve(swapchainImages_.size());
    for (VkImage image : swapchainImages_) {
        VkImageView view = CreateImageView(image, format_);
        if (view == VK_NULL_HANDLE) {
            return false;
        }
        swapchainViews_.push_back(view);
    }
    return true;
}

bool UiRenderer::CreateRenderPass() {
    VkAttachmentDescription attachments[2]{};
    uint32_t attachmentCount = 1;

    const bool multisampled = samples_ != VK_SAMPLE_COUNT_1_BIT;
    if (multisampled) {
        attachments[0].format = format_;
        attachments[0].samples = samples_;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        attachments[1].format = format_;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = offscreen_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachmentCount = 2;
    } else {
        attachments[0].format = format_;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = offscreen_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    }

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference resolveReference{};
    resolveReference.attachment = multisampled ? 1 : VK_ATTACHMENT_UNUSED;
    resolveReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;
    subpass.pResolveAttachments = multisampled ? &resolveReference : nullptr;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = attachmentCount;
    renderPassInfo.pAttachments = attachments;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;

    if (vkCreateRenderPass(context_.device, &renderPassInfo, nullptr, &renderPass_) !=
        VK_SUCCESS) {
        LogError("vkCreateRenderPass failed");
        return false;
    }
    return true;
}

bool UiRenderer::CreatePipelines() {
    VkShaderModule vertexModule =
        CreateShaderModule(context_.device, kUiVertexSpirv, sizeof(kUiVertexSpirv));
    VkShaderModule solidModule =
        CreateShaderModule(context_.device, kUiSolidSpirv, sizeof(kUiSolidSpirv));
    VkShaderModule textModule =
        CreateShaderModule(context_.device, kUiTextSpirv, sizeof(kUiTextSpirv));
    VkShaderModule imageModule =
        CreateShaderModule(context_.device, kUiImageSpirv, sizeof(kUiImageSpirv));
    VkShaderModule backgroundModule =
        CreateShaderModule(context_.device, kUiBackgroundSpirv, sizeof(kUiBackgroundSpirv));
    if (vertexModule == VK_NULL_HANDLE || solidModule == VK_NULL_HANDLE ||
        textModule == VK_NULL_HANDLE || imageModule == VK_NULL_HANDLE ||
        backgroundModule == VK_NULL_HANDLE) {
        LogError("Could not create UI shader modules");
        if (vertexModule) vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        if (solidModule) vkDestroyShaderModule(context_.device, solidModule, nullptr);
        if (textModule) vkDestroyShaderModule(context_.device, textModule, nullptr);
        if (imageModule) vkDestroyShaderModule(context_.device, imageModule, nullptr);
        if (backgroundModule) vkDestroyShaderModule(context_.device, backgroundModule, nullptr);
        return false;
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(float) * 2;

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &descriptorSetLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context_.device, &layoutInfo, nullptr, &pipelineLayout_) !=
        VK_SUCCESS) {
        LogError("vkCreatePipelineLayout failed");
        vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        vkDestroyShaderModule(context_.device, solidModule, nullptr);
        vkDestroyShaderModule(context_.device, textModule, nullptr);
        vkDestroyShaderModule(context_.device, imageModule, nullptr);
        vkDestroyShaderModule(context_.device, backgroundModule, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(UiVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[0].offset = offsetof(UiVertex, x);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R8G8B8A8_UNORM;
    attributes[1].offset = offsetof(UiVertex, color);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(UiVertex, u);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.depthClampEnable = VK_FALSE;
    rasterization.rasterizerDiscardEnable = VK_FALSE;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.depthBiasEnable = VK_FALSE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = samples_;
    multisample.sampleShadingEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.blendEnable = VK_TRUE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.logicOpEnable = VK_FALSE;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = solidModule;
    stages[1].pName = "main";

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlend;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = pipelineLayout_;
    pipelineInfo.renderPass = renderPass_;
    pipelineInfo.subpass = 0;

    bool success = true;
    if (vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr,
                                  &solidPipeline_) != VK_SUCCESS) {
        LogError("Could not create the solid UI pipeline");
        success = false;
    }

    stages[1].module = textModule;
    if (success && vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &pipelineInfo,
                                             nullptr, &textPipeline_) != VK_SUCCESS) {
        LogError("Could not create the text UI pipeline");
        success = false;
    }

    stages[1].module = imageModule;
    if (success && vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &pipelineInfo,
                                             nullptr, &imagePipeline_) != VK_SUCCESS) {
        LogError("Could not create the image UI pipeline");
        success = false;
    }

    // GPU scene backdrop: a vertex-buffer-free fullscreen triangle sampling an
    // external image, drawn with the existing image fragment shader.
    VkPipelineVertexInputStateCreateInfo emptyVertexInput{};
    emptyVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineColorBlendAttachmentState opaqueAttachment = blendAttachment;
    opaqueAttachment.blendEnable = VK_FALSE;
    VkPipelineColorBlendStateCreateInfo opaqueBlend = colorBlend;
    opaqueBlend.pAttachments = &opaqueAttachment;
    VkPipelineDepthStencilStateCreateInfo noDepth = depthStencil;
    noDepth.depthTestEnable = VK_FALSE;
    noDepth.depthWriteEnable = VK_FALSE;
    VkPipelineShaderStageCreateInfo backgroundStages[2] = {stages[0], stages[1]};
    backgroundStages[0].module = backgroundModule;
    backgroundStages[1].module = imageModule;
    VkGraphicsPipelineCreateInfo backgroundInfo = pipelineInfo;
    backgroundInfo.pStages = backgroundStages;
    backgroundInfo.pVertexInputState = &emptyVertexInput;
    backgroundInfo.pColorBlendState = &opaqueBlend;
    backgroundInfo.pDepthStencilState = &noDepth;
    if (success && vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &backgroundInfo,
                                             nullptr, &backgroundPipeline_) != VK_SUCCESS) {
        LogError("Could not create the GPU scene background composite pipeline");
        success = false;
    }

    vkDestroyShaderModule(context_.device, vertexModule, nullptr);
    vkDestroyShaderModule(context_.device, solidModule, nullptr);
    vkDestroyShaderModule(context_.device, textModule, nullptr);
    vkDestroyShaderModule(context_.device, imageModule, nullptr);
    vkDestroyShaderModule(context_.device, backgroundModule, nullptr);
    return success;
}

bool UiRenderer::CreateCommonResources() {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(context_.device, &layoutInfo, nullptr,
                                    &descriptorSetLayout_) != VK_SUCCESS) {
        LogError("vkCreateDescriptorSetLayout failed");
        return false;
    }

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_TRANSPARENT_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    if (vkCreateSampler(context_.device, &samplerInfo, nullptr, &sampler_) != VK_SUCCESS) {
        LogError("vkCreateSampler failed");
        return false;
    }

    // Viewport bitmaps are software-rasterised at logical-cell resolution:
    // nearest sampling keeps each cell a flat, crisp block like the earlier
    // solid-rectangle path did, without blending neighbouring colours.
    VkSamplerCreateInfo bitmapSamplerInfo = samplerInfo;
    bitmapSamplerInfo.magFilter = VK_FILTER_NEAREST;
    bitmapSamplerInfo.minFilter = VK_FILTER_NEAREST;
    if (vkCreateSampler(context_.device, &bitmapSamplerInfo, nullptr, &bitmapSampler_) !=
        VK_SUCCESS) {
        LogError("vkCreateSampler (viewport bitmap) failed");
        return false;
    }

    if (!CreateFontTexture()) {
        return false;
    }

    return true;
}

bool UiRenderer::CreateFontTexture() {
    if (!CreateImage2D(kFontAtlasSize, kFontAtlasSize, VK_FORMAT_R8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, fontImage_,
                       fontMemory_)) {
        return false;
    }
    fontView_ = CreateImageView(fontImage_, VK_FORMAT_R8_UNORM);
    if (fontView_ == VK_NULL_HANDLE) {
        return false;
    }

    VkCommandBuffer commandBuffer = context_.BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer = MakeImageBarrier(
        fontImage_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
        VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toTransfer);

    VkClearColorValue clear{};
    clear.float32[0] = 0.0f;
    clear.float32[1] = 0.0f;
    clear.float32[2] = 0.0f;
    clear.float32[3] = 0.0f;
    VkImageSubresourceRange range{};
    range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    range.baseMipLevel = 0;
    range.levelCount = 1;
    range.baseArrayLayer = 0;
    range.layerCount = 1;
    vkCmdClearColorImage(commandBuffer, fontImage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1,
                         &range);

    VkImageMemoryBarrier toShader = MakeImageBarrier(
        fontImage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toShader);
    context_.EndSingleTimeCommands(commandBuffer);
    fontLayout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return true;
}

bool UiRenderer::CreateFrameResources() {
    frames_.resize(frameCount_);
    frames_.shrink_to_fit();

    std::vector<VkCommandBuffer> commandBuffers(frameCount_);
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = context_.commandPool;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = frameCount_;
    if (vkAllocateCommandBuffers(context_.device, &allocateInfo, commandBuffers.data()) !=
        VK_SUCCESS) {
        LogError("Could not allocate UI command buffers");
        return false;
    }

    for (uint32_t i = 0; i < frameCount_; ++i) {
        FrameResources& frame = frames_[i];
        frame.commandBuffer = commandBuffers[i];

        if (!CreateBuffer(kInitialVertexBytes,
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.vertexBuffer, frame.vertexMemory)) {
            return false;
        }
        frame.vertexCapacity = kInitialVertexBytes;
        if (vkMapMemory(context_.device, frame.vertexMemory, 0, frame.vertexCapacity, 0,
                        &frame.vertexMapped) != VK_SUCCESS) {
            LogError("Could not map the UI vertex buffer");
            return false;
        }

        if (!CreateBuffer(kInitialBitmapStagingBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.bitmapStaging, frame.bitmapStagingMemory)) {
            return false;
        }
        frame.bitmapStagingCapacity = kInitialBitmapStagingBytes;
        if (vkMapMemory(context_.device, frame.bitmapStagingMemory, 0,
                        frame.bitmapStagingCapacity, 0, &frame.bitmapStagingMapped) !=
            VK_SUCCESS) {
            LogError("Could not map the viewport bitmap staging buffer");
            return false;
        }

        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (vkCreateFence(context_.device, &fenceInfo, nullptr, &frame.fence) != VK_SUCCESS) {
            LogError("vkCreateFence failed");
            return false;
        }

        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (vkCreateSemaphore(context_.device, &semaphoreInfo, nullptr,
                              &frame.imageAvailable) != VK_SUCCESS) {
            LogError("vkCreateSemaphore failed");
            return false;
        }
    }

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount =
        frameCount_ * (2u + static_cast<uint32_t>(kMaxBitmapImagesPerFrame));

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets =
        frameCount_ * (2u + static_cast<uint32_t>(kMaxBitmapImagesPerFrame));
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(context_.device, &poolInfo, nullptr, &descriptorPool_) !=
        VK_SUCCESS) {
        LogError("vkCreateDescriptorPool failed");
        return false;
    }

    std::vector<VkDescriptorSetLayout> layouts(frameCount_, descriptorSetLayout_);
    VkDescriptorSetAllocateInfo descriptorAllocateInfo{};
    descriptorAllocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    descriptorAllocateInfo.descriptorPool = descriptorPool_;
    descriptorAllocateInfo.descriptorSetCount = frameCount_;
    descriptorAllocateInfo.pSetLayouts = layouts.data();
    std::vector<VkDescriptorSet> descriptorSets(frameCount_);
    if (vkAllocateDescriptorSets(context_.device, &descriptorAllocateInfo,
                                 descriptorSets.data()) != VK_SUCCESS) {
        LogError("vkAllocateDescriptorSets failed");
        return false;
    }

    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = sampler_;
    imageInfo.imageView = fontView_;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstBinding = 0;
    write.dstArrayElement = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;

    for (uint32_t i = 0; i < frameCount_; ++i) {
        frames_[i].descriptorSet = descriptorSets[i];
        write.dstSet = descriptorSets[i];
        vkUpdateDescriptorSets(context_.device, 1, &write, 0, nullptr);
    }

    // One scene-backdrop descriptor per frame so two in-flight frames never
    // update a descriptor set that the other frame may still be sampling.
    std::vector<VkDescriptorSet> backgroundSets(frameCount_, VK_NULL_HANDLE);
    descriptorAllocateInfo.descriptorSetCount = frameCount_;
    if (vkAllocateDescriptorSets(context_.device, &descriptorAllocateInfo,
                                 backgroundSets.data()) != VK_SUCCESS) {
        LogError("vkAllocateDescriptorSets (scene backdrop) failed");
        return false;
    }
    for (uint32_t i = 0; i < frameCount_; ++i) {
        frames_[i].backgroundDescriptorSet = backgroundSets[i];
    }
    return true;
}

bool UiRenderer::CreateTargetImages() {
    if (samples_ == VK_SAMPLE_COUNT_1_BIT) {
        return true;
    }
    return CreateImage2D(extent_.width, extent_.height, format_, samples_,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, msaaImage_, msaaMemory_) &&
           ((msaaView_ = CreateImageView(msaaImage_, format_)) != VK_NULL_HANDLE);
}

bool UiRenderer::CreateFramebuffers() {
    for (VkFramebuffer framebuffer : framebuffers_) {
        if (framebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(context_.device, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();

    std::vector<VkImageView> targetViews;
    if (offscreen_) {
        targetViews.push_back(offscreenView_);
    } else {
        targetViews = swapchainViews_;
    }

    for (VkImageView target : targetViews) {
        std::array<VkImageView, 2> attachments{};
        uint32_t attachmentCount = 1;
        if (samples_ != VK_SAMPLE_COUNT_1_BIT) {
            attachments[0] = msaaView_;
            attachments[1] = target;
            attachmentCount = 2;
        } else {
            attachments[0] = target;
        }

        VkFramebufferCreateInfo framebufferInfo{};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = renderPass_;
        framebufferInfo.attachmentCount = attachmentCount;
        framebufferInfo.pAttachments = attachments.data();
        framebufferInfo.width = extent_.width;
        framebufferInfo.height = extent_.height;
        framebufferInfo.layers = 1;

        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        if (vkCreateFramebuffer(context_.device, &framebufferInfo, nullptr, &framebuffer) !=
            VK_SUCCESS) {
            LogError("vkCreateFramebuffer failed");
            return false;
        }
        framebuffers_.push_back(framebuffer);
    }
    return true;
}

bool UiRenderer::CreateOffscreenTarget(VkExtent2D extent) {
    if (!CreateImage2D(extent.width, extent.height, format_, VK_SAMPLE_COUNT_1_BIT,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                       offscreenImage_, offscreenMemory_)) {
        return false;
    }
    offscreenView_ = CreateImageView(offscreenImage_, format_);
    return offscreenView_ != VK_NULL_HANDLE;
}

bool UiRenderer::CreateReadbackBuffer() {
    if (readbackMapped_) {
        vkUnmapMemory(context_.device, readbackMemory_);
        readbackMapped_ = nullptr;
    }
    if (readbackBuffer_ != VK_NULL_HANDLE) {
        vkDestroyBuffer(context_.device, readbackBuffer_, nullptr);
        readbackBuffer_ = VK_NULL_HANDLE;
    }
    if (readbackMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, readbackMemory_, nullptr);
        readbackMemory_ = VK_NULL_HANDLE;
    }

    readbackCapacity_ = static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4ull;
    // Host-cached memory keeps per-frame readbacks fast; uncached/write-combined
    // host memory makes CPU reads of a full frame take hundreds of milliseconds.
    // If no cached host-visible type exists, fall back to plain host-visible.
    bool mapped = CreateBuffer(readbackCapacity_, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                   VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                               readbackBuffer_, readbackMemory_);
    if (mapped && vkMapMemory(context_.device, readbackMemory_, 0, readbackCapacity_, 0,
                              &readbackMapped_) == VK_SUCCESS) {
        return true;
    }
    if (readbackMapped_) {
        vkUnmapMemory(context_.device, readbackMemory_);
        readbackMapped_ = nullptr;
    }
    if (readbackBuffer_ != VK_NULL_HANDLE) {
        vkDestroyBuffer(context_.device, readbackBuffer_, nullptr);
        readbackBuffer_ = VK_NULL_HANDLE;
    }
    if (readbackMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, readbackMemory_, nullptr);
        readbackMemory_ = VK_NULL_HANDLE;
    }
    if (!CreateBuffer(readbackCapacity_, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      readbackBuffer_, readbackMemory_)) {
        return false;
    }
    if (vkMapMemory(context_.device, readbackMemory_, 0, readbackCapacity_, 0, &readbackMapped_) !=
        VK_SUCCESS) {
        LogError("Could not map the offscreen readback buffer");
        return false;
    }
    return true;
}

bool UiRenderer::EnsureVertexCapacity(FrameResources& frame, VkDeviceSize bytes) {
    if (bytes <= frame.vertexCapacity) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    if (frame.vertexMapped) {
        vkUnmapMemory(context_.device, frame.vertexMemory);
        frame.vertexMapped = nullptr;
    }
    if (frame.vertexBuffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
        frame.vertexBuffer = VK_NULL_HANDLE;
    }
    if (frame.vertexMemory != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
        frame.vertexMemory = VK_NULL_HANDLE;
    }

    VkDeviceSize capacity = std::max(bytes, kInitialVertexBytes);
    capacity = (capacity + 1024 * 1024 - 1) & ~static_cast<VkDeviceSize>(1024 * 1024 - 1);
    if (!CreateBuffer(capacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      frame.vertexBuffer, frame.vertexMemory)) {
        frame.vertexCapacity = 0;
        return false;
    }
    frame.vertexCapacity = capacity;
    if (vkMapMemory(context_.device, frame.vertexMemory, 0, frame.vertexCapacity, 0,
                    &frame.vertexMapped) != VK_SUCCESS) {
        LogError("Could not map the enlarged vertex buffer");
        return false;
    }
    return true;
}

bool UiRenderer::UploadGlyphs(FrameResources& frame, FontAtlas& fonts) {
    const auto& uploads = fonts.Uploads();
    if (glyphUploadCursor_ >= uploads.size()) {
        return true;
    }

    // Copies queued by an earlier attempt that did not acquire a swapchain
    // image remain valid in this frame's staging buffer; append new glyphs
    // after them instead of discarding already rasterised pixels.
    VkDeviceSize total = frame.glyphStagingUsed;
    for (size_t i = glyphUploadCursor_; i < uploads.size(); ++i) {
        const GlyphUpload& upload = uploads[i];
        total = (total + 3) & ~static_cast<VkDeviceSize>(3);
        total += static_cast<VkDeviceSize>(upload.width) * upload.height;
    }
    if (total == 0) {
        glyphUploadCursor_ = uploads.size();
        return true;
    }
    if (total > frame.glyphStagingCapacity || frame.glyphStaging == VK_NULL_HANDLE) {
        VkDeviceSize capacity = std::max(total, kInitialStagingBytes);
        capacity = (capacity + 1024 * 1024 - 1) & ~static_cast<VkDeviceSize>(1024 * 1024 - 1);
        VkBuffer replacementBuffer = VK_NULL_HANDLE;
        VkDeviceMemory replacementMemory = VK_NULL_HANDLE;
        if (!CreateBuffer(capacity, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          replacementBuffer, replacementMemory)) {
            // Keep the previous staging buffer and queued copies so the next
            // attempt can retry without losing glyphs.
            return false;
        }
        void* replacementMapped = nullptr;
        if (vkMapMemory(context_.device, replacementMemory, 0, capacity, 0, &replacementMapped) !=
            VK_SUCCESS) {
            LogError("Could not map the glyph staging buffer");
            vkDestroyBuffer(context_.device, replacementBuffer, nullptr);
            vkFreeMemory(context_.device, replacementMemory, nullptr);
            return false;
        }
        // This frame's fence was already waited before uploading, so its
        // previous staging buffer is no longer read by an in-flight copy.
        if (frame.glyphStagingUsed > 0 && replacementMapped && frame.glyphStagingMapped) {
            std::memcpy(replacementMapped, frame.glyphStagingMapped,
                        static_cast<size_t>(frame.glyphStagingUsed));
        }
        if (frame.glyphStagingMapped) {
            vkUnmapMemory(context_.device, frame.glyphStagingMemory);
        }
        if (frame.glyphStaging != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device, frame.glyphStaging, nullptr);
        }
        if (frame.glyphStagingMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device, frame.glyphStagingMemory, nullptr);
        }
        frame.glyphStaging = replacementBuffer;
        frame.glyphStagingMemory = replacementMemory;
        frame.glyphStagingMapped = replacementMapped;
        frame.glyphStagingCapacity = capacity;
    }

    auto* destination = static_cast<uint8_t*>(frame.glyphStagingMapped);
    VkDeviceSize offset = frame.glyphStagingUsed;
    frame.glyphCopies.reserve(frame.glyphCopies.size() + uploads.size() - glyphUploadCursor_);
    for (size_t i = glyphUploadCursor_; i < uploads.size(); ++i) {
        const GlyphUpload& upload = uploads[i];
        const VkDeviceSize bytes =
            static_cast<VkDeviceSize>(upload.width) * static_cast<VkDeviceSize>(upload.height);
        offset = (offset + 3) & ~static_cast<VkDeviceSize>(3);
        std::memcpy(destination + offset, upload.pixels.data(), static_cast<size_t>(bytes));
        VkBufferImageCopy copy{};
        copy.bufferOffset = offset;
        copy.bufferRowLength = 0;
        copy.bufferImageHeight = 0;
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.mipLevel = 0;
        copy.imageSubresource.baseArrayLayer = 0;
        copy.imageSubresource.layerCount = 1;
        copy.imageOffset = {upload.x, upload.y, 0};
        copy.imageExtent = {static_cast<uint32_t>(upload.width),
                            static_cast<uint32_t>(upload.height), 1};
        frame.glyphCopies.push_back(copy);
        offset += bytes;
    }
    frame.glyphStagingUsed = offset;

    VkMappedMemoryRange flushRange{};
    flushRange.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    flushRange.memory = frame.glyphStagingMemory;
    flushRange.offset = 0;
    flushRange.size = VK_WHOLE_SIZE;
    vkFlushMappedMemoryRanges(context_.device, 1, &flushRange);
    // The glyph log is append-only so every window's renderer (the main editor
    // and each floating panel window) can upload glyphs independently; each
    // renderer remembers how far it has consumed the log.
    glyphUploadCursor_ = uploads.size();
    return true;
}

bool UiRenderer::UploadVertices(const DrawList& drawList) {
    if (frames_.empty()) {
        return false;
    }
    FrameResources& frame = frames_[frameIndex_];
    const auto& vertices = drawList.Vertices();
    if (vertices.empty()) {
        return true;
    }
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(vertices.size()) * sizeof(UiVertex);
    if (!EnsureVertexCapacity(frame, bytes)) {
        return false;
    }
    std::memcpy(frame.vertexMapped, vertices.data(), static_cast<size_t>(bytes));
    VkMappedMemoryRange range{};
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = frame.vertexMemory;
    range.offset = 0;
    range.size = VK_WHOLE_SIZE;
    vkFlushMappedMemoryRanges(context_.device, 1, &range);
    return true;
}

bool UiRenderer::EnsureFrameBitmap(FrameResources& frame, size_t index, uint32_t width,
                                   uint32_t height) {
    if (index >= kMaxBitmapImagesPerFrame || width == 0 || height == 0) {
        return false;
    }
    if (frame.bitmaps.size() <= index) {
        frame.bitmaps.resize(index + 1);
    }
    FrameBitmap& bitmap = frame.bitmaps[index];
    if (bitmap.image != VK_NULL_HANDLE && bitmap.descriptorSet != VK_NULL_HANDLE &&
        bitmap.width == width && bitmap.height == height) {
        return true;
    }
    // The caller waited on this frame's fence before uploading, so its
    // previous bitmap is no longer sampled and can be replaced in place.
    const VkDescriptorSet descriptorSet = bitmap.descriptorSet;
    if (bitmap.view != VK_NULL_HANDLE) {
        vkDestroyImageView(context_.device, bitmap.view, nullptr);
    }
    if (bitmap.image != VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, bitmap.image, nullptr);
    }
    if (bitmap.memory != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, bitmap.memory, nullptr);
    }
    bitmap = FrameBitmap{};
    bitmap.descriptorSet = descriptorSet;

    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    if (!CreateImage2D(width, height, format, VK_SAMPLE_COUNT_1_BIT,
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                       bitmap.image, bitmap.memory)) {
        return false;
    }
    bitmap.view = CreateImageView(bitmap.image, format);
    if (bitmap.view == VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, bitmap.image, nullptr);
        vkFreeMemory(context_.device, bitmap.memory, nullptr);
        bitmap.image = VK_NULL_HANDLE;
        bitmap.memory = VK_NULL_HANDLE;
        return false;
    }
    bitmap.width = width;
    bitmap.height = height;
    bitmap.layout = VK_IMAGE_LAYOUT_UNDEFINED;

    if (bitmap.descriptorSet == VK_NULL_HANDLE) {
        VkDescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocateInfo.descriptorPool = descriptorPool_;
        allocateInfo.descriptorSetCount = 1;
        allocateInfo.pSetLayouts = &descriptorSetLayout_;
        if (vkAllocateDescriptorSets(context_.device, &allocateInfo, &bitmap.descriptorSet) !=
            VK_SUCCESS) {
            LogError("vkAllocateDescriptorSets (viewport bitmap) failed");
            return false;
        }
    }
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = bitmapSampler_;
    imageInfo.imageView = bitmap.view;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = bitmap.descriptorSet;
    write.dstBinding = 0;
    write.dstArrayElement = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context_.device, 1, &write, 0, nullptr);
    return true;
}

void UiRenderer::PrepareBackground(FrameResources& frame, VkImageView view) {
    if (frame.backgroundView == view) {
        return;
    }
    frame.backgroundView = view;
    if (view == VK_NULL_HANDLE || frame.backgroundDescriptorSet == VK_NULL_HANDLE ||
        backgroundPipeline_ == VK_NULL_HANDLE) {
        return;
    }
    VkDescriptorImageInfo imageInfo{};
    // The scene image is rendered at swapchain resolution; nearest sampling
    // keeps its pixels exact while compositing the fullscreen backdrop.
    imageInfo.sampler = bitmapSampler_;
    imageInfo.imageView = view;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = frame.backgroundDescriptorSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context_.device, 1, &write, 0, nullptr);
}

bool UiRenderer::UploadBitmapImages(FrameResources& frame, const DrawList& drawList) {
    const std::vector<DrawImage>& images = drawList.Images();
    for (FrameBitmap& bitmap : frame.bitmaps) {
        bitmap.pendingUpload = false;
    }
    if (images.empty()) {
        return true;
    }
    if (images.size() > kMaxBitmapImagesPerFrame) {
        LogError("Too many viewport bitmaps in one frame (%zu)", images.size());
        return false;
    }
    std::vector<VkDeviceSize> offsets(images.size(), 0);
    VkDeviceSize total = 0;
    for (size_t i = 0; i < images.size(); ++i) {
        const DrawImage& image = images[i];
        const size_t expected =
            static_cast<size_t>(image.width) * static_cast<size_t>(image.height);
        if (expected == 0 || image.pixels.size() != expected ||
            !EnsureFrameBitmap(frame, i, image.width, image.height)) {
            return false;
        }
        offsets[i] = total;
        total += static_cast<VkDeviceSize>(expected) * sizeof(Color);
        total = (total + 3u) & ~static_cast<VkDeviceSize>(3u);
    }
    if (total > frame.bitmapStagingCapacity) {
        if (frame.bitmapStagingMapped) {
            vkUnmapMemory(context_.device, frame.bitmapStagingMemory);
            frame.bitmapStagingMapped = nullptr;
        }
        if (frame.bitmapStaging != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device, frame.bitmapStaging, nullptr);
            frame.bitmapStaging = VK_NULL_HANDLE;
        }
        if (frame.bitmapStagingMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device, frame.bitmapStagingMemory, nullptr);
            frame.bitmapStagingMemory = VK_NULL_HANDLE;
        }
        VkDeviceSize capacity =
            std::max(total, kInitialBitmapStagingBytes);
        capacity = (capacity + 1024 * 1024 - 1) & ~static_cast<VkDeviceSize>(1024 * 1024 - 1);
        if (!CreateBuffer(capacity, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.bitmapStaging, frame.bitmapStagingMemory)) {
            frame.bitmapStagingCapacity = 0;
            return false;
        }
        frame.bitmapStagingCapacity = capacity;
        if (vkMapMemory(context_.device, frame.bitmapStagingMemory, 0, capacity, 0,
                        &frame.bitmapStagingMapped) != VK_SUCCESS) {
            LogError("Could not map the resized viewport bitmap staging buffer");
            frame.bitmapStagingMapped = nullptr;
            vkDestroyBuffer(context_.device, frame.bitmapStaging, nullptr);
            frame.bitmapStaging = VK_NULL_HANDLE;
            vkFreeMemory(context_.device, frame.bitmapStagingMemory, nullptr);
            frame.bitmapStagingMemory = VK_NULL_HANDLE;
            frame.bitmapStagingCapacity = 0;
            return false;
        }
    }
    auto* destination = static_cast<uint8_t*>(frame.bitmapStagingMapped);
    for (size_t i = 0; i < images.size(); ++i) {
        const DrawImage& image = images[i];
        const size_t bytes = image.pixels.size() * sizeof(Color);
        std::memcpy(destination + offsets[i], image.pixels.data(), bytes);
        frame.bitmaps[i].uploadOffset = offsets[i];
        frame.bitmaps[i].pendingUpload = true;
    }
    VkMappedMemoryRange range{};
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = frame.bitmapStagingMemory;
    range.offset = 0;
    range.size = VK_WHOLE_SIZE;
    vkFlushMappedMemoryRanges(context_.device, 1, &range);
    return true;
}

void UiRenderer::RecordDraw(VkCommandBuffer commandBuffer, VkFramebuffer framebuffer,
                            const DrawList& drawList, Color clearColor,
                            VkImageView backgroundView, const PostRecordCallback& postRecord) {
    FrameResources& frame = frames_[frameIndex_];
    // New glyphs are copied inside this frame's command buffer. The barrier
    // both transitions the atlas and orders the write after any previous
    // frame still sampling the newly populated glyph cells.
    if (!frame.glyphCopies.empty()) {
        VkImageMemoryBarrier toTransfer = MakeImageBarrier(
            fontImage_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
            VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toTransfer);
        vkCmdCopyBufferToImage(commandBuffer, frame.glyphStaging, fontImage_,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(frame.glyphCopies.size()),
                               frame.glyphCopies.data());
        VkImageMemoryBarrier toShader = MakeImageBarrier(
            fontImage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT);
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toShader);
        frame.glyphCopies.clear();
        frame.glyphStagingUsed = 0;
    }
    // Upload this frame's software-rendered bitmaps before opening the render
    // pass. The copies read from this frame's own staging buffer, so another
    // frame in flight never overwrites pixel data that is still being read.
    for (FrameBitmap& bitmap : frame.bitmaps) {
        if (!bitmap.pendingUpload) {
            continue;
        }
        const bool firstUse = bitmap.layout == VK_IMAGE_LAYOUT_UNDEFINED;
        VkImageMemoryBarrier toTransfer = MakeImageBarrier(
            bitmap.image, bitmap.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            firstUse ? 0 : VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdPipelineBarrier(commandBuffer,
                             firstUse ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                      : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toTransfer);
        VkBufferImageCopy copy{};
        copy.bufferOffset = bitmap.uploadOffset;
        copy.bufferRowLength = 0;
        copy.bufferImageHeight = 0;
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.mipLevel = 0;
        copy.imageSubresource.baseArrayLayer = 0;
        copy.imageSubresource.layerCount = 1;
        copy.imageOffset = {0, 0, 0};
        copy.imageExtent = {bitmap.width, bitmap.height, 1};
        vkCmdCopyBufferToImage(commandBuffer, frame.bitmapStaging, bitmap.image,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        VkImageMemoryBarrier toShader = MakeImageBarrier(
            bitmap.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT);
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toShader);
        bitmap.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    VkClearValue clear{};
    clear.color.float32[0] = static_cast<float>(clearColor.r) / 255.0f;
    clear.color.float32[1] = static_cast<float>(clearColor.g) / 255.0f;
    clear.color.float32[2] = static_cast<float>(clearColor.b) / 255.0f;
    clear.color.float32[3] = static_cast<float>(clearColor.a) / 255.0f;

    VkRenderPassBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    beginInfo.renderPass = renderPass_;
    beginInfo.framebuffer = framebuffer;
    beginInfo.renderArea.offset = {0, 0};
    beginInfo.renderArea.extent = extent_;
    beginInfo.clearValueCount = 1;
    beginInfo.pClearValues = &clear;
    vkCmdBeginRenderPass(commandBuffer, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkRect2D fullScissor{};
    fullScissor.offset = {0, 0};
    fullScissor.extent = extent_;
    const float screen[2] = {static_cast<float>(extent_.width),
                             static_cast<float>(extent_.height)};
    // Plugin panel callbacks record arbitrary Vulkan commands between the
    // base and overlay UI layers. Re-bind all host pipeline state afterwards
    // rather than assuming the callback left the UI state untouched.
    const auto bindUiState = [&]() {
        VkViewport viewport{};
        viewport.x = 0.0f;
        viewport.y = 0.0f;
        viewport.width = static_cast<float>(extent_.width);
        viewport.height = static_cast<float>(extent_.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &fullScissor);
        VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &frame.vertexBuffer, &offset);
        vkCmdPushConstants(commandBuffer, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(screen), screen);
    };
    bindUiState();

    if (backgroundView != VK_NULL_HANDLE && backgroundPipeline_ != VK_NULL_HANDLE &&
        frame.backgroundDescriptorSet != VK_NULL_HANDLE) {
        // Fullscreen triangle first, so all UI glyphs / overlays draw on top.
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          backgroundPipeline_);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                0, 1, &frame.backgroundDescriptorSet, 0, nullptr);
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }

    const auto drawLayer = [&](DrawLayer layer) {
        PrimitiveKind boundKind = static_cast<PrimitiveKind>(255);
        for (const DrawCommand& command : drawList.Commands()) {
            if (command.layer != layer || command.count == 0) {
                continue;
            }
            if (command.kind != boundKind) {
                boundKind = command.kind;
                VkPipeline pipeline =
                    boundKind == PrimitiveKind::Text
                        ? textPipeline_
                        : (boundKind == PrimitiveKind::Image ? imagePipeline_ : solidPipeline_);
                vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            }
            VkDescriptorSet descriptorSet = frame.descriptorSet;
            if (command.kind == PrimitiveKind::Image) {
                if (command.image >= frame.bitmaps.size()) {
                    continue;
                }
                descriptorSet = frame.bitmaps[command.image].descriptorSet;
            }
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout_, 0, 1, &descriptorSet, 0, nullptr);

            VkRect2D scissor = fullScissor;
            if (command.clip) {
                const float left = std::max(0.0f, command.scissor.x);
                const float top = std::max(0.0f, command.scissor.y);
                const float right = std::min(static_cast<float>(extent_.width),
                                             command.scissor.right());
                const float bottom = std::min(static_cast<float>(extent_.height),
                                              command.scissor.bottom());
                if (right <= left || bottom <= top) {
                    continue;
                }
                scissor.offset = {static_cast<int32_t>(std::floor(left)),
                                  static_cast<int32_t>(std::floor(top))};
                scissor.extent = {static_cast<uint32_t>(std::max(0.0f, std::ceil(right - left))),
                                  static_cast<uint32_t>(
                                      std::max(0.0f, std::ceil(bottom - top)))};
                if (scissor.extent.width == 0 || scissor.extent.height == 0) {
                    continue;
                }
            }
            vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
            vkCmdDraw(commandBuffer, command.count, 1, command.first, 0);
        }
    };

    // Base UI (panels, titles, backgrounds), then plugin-owned Vulkan panel
    // content, then menus / popups / dialogs on top.
    drawLayer(DrawLayer::Base);
    if (postRecord) {
        FrameRecordContext context;
        context.commandBuffer = commandBuffer;
        context.renderPass = renderPass_;
        context.framebuffer = framebuffer;
        context.extent = extent_;
        context.format = format_;
        context.samples = samples_;
        context.frameIndex = frameIndex_;
        postRecord(context);
        bindUiState();
    }
    drawLayer(DrawLayer::Overlay);

    for (FrameBitmap& bitmap : frame.bitmaps) {
        bitmap.pendingUpload = false;
    }

    vkCmdEndRenderPass(commandBuffer);
}

bool UiRenderer::RenderWindow(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                              VkImageView backgroundView, const PreRecordCallback& preRecord,
                              const PostRecordCallback& postRecord,
                              std::vector<uint8_t>* captureRgba) {
    if (offscreen_ || swapchain_ == VK_NULL_HANDLE || deviceLost_) {
        return false;
    }
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (static_cast<uint32_t>(width) != extent_.width ||
        static_cast<uint32_t>(height) != extent_.height || recreatePending_) {
        if (!RecreateSwapchain(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
            return false;
        }
        recreatePending_ = false;
    }
    if (captureRgba != nullptr && !EnsureCaptureReadback()) {
        return false;
    }

    FrameResources& frame = frames_[frameIndex_];
    VkResult result =
        vkWaitForFences(context_.device, 1, &frame.fence, VK_TRUE, kFrameFenceTimeoutNs);
    if (result == VK_TIMEOUT) {
        // Previous work for this slot is still executing. Retry the same slot
        // on the next loop iteration without touching its command buffer.
        return false;
    }
    if (result == VK_ERROR_DEVICE_LOST) {
        deviceLost_ = true;
        LogError("vkWaitForFences reported VK_ERROR_DEVICE_LOST");
        return false;
    }
    if (result != VK_SUCCESS) {
        LogError("vkWaitForFences failed: %d", static_cast<int>(result));
        return false;
    }

    // Prepare every fallible upload before acquiring an image. If an upload
    // fails here no swapchain semaphore has been consumed yet.
    if (!UploadGlyphs(frame, fonts) || !UploadVertices(drawList) ||
        !UploadBitmapImages(frame, drawList)) {
        return false;
    }

    uint32_t imageIndex = 0;
    result = vkAcquireNextImageKHR(context_.device, swapchain_, kAcquireTimeoutNs,
                                   frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_TIMEOUT) {
        // A hidden or occluded surface is not guaranteed to make an image
        // available. Leave the frame untouched and let the message loop run.
        return false;
    }
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        if (!RecreateSwapchain(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
            return false;
        }
        return false;
    }
    if (result == VK_SUBOPTIMAL_KHR) {
        recreatePending_ = true;
    } else if (result != VK_SUCCESS) {
        if (result == VK_ERROR_DEVICE_LOST) {
            deviceLost_ = true;
        }
        LogError("vkAcquireNextImageKHR failed: %d", static_cast<int>(result));
        return false;
    }

    if (imageIndex >= imageRenderFinished_.size()) {
        LogError("Acquired swapchain image index is out of range");
        return false;
    }

    vkResetFences(context_.device, 1, &frame.fence);
    vkResetCommandBuffer(frame.commandBuffer, 0);
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    result = vkBeginCommandBuffer(frame.commandBuffer, &beginInfo);
    if (result != VK_SUCCESS) {
        if (result == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
        LogError("vkBeginCommandBuffer failed: %d", static_cast<int>(result));
        return false;
    }

    // A scene pre-pass records directly into this UI command buffer. There is
    // no separate submit or host wait between scene work and the composite,
    // so a slow/occluded present can never block scene rendering again.
    VkImageView effectiveBackground = backgroundView;
    if (preRecord) {
        VkImageView sceneView = VK_NULL_HANDLE;
        if (preRecord(frame.commandBuffer, frameIndex_, &sceneView)) {
            effectiveBackground = sceneView;
        }
    }
    PrepareBackground(frame, effectiveBackground);
    RecordDraw(frame.commandBuffer, framebuffers_[imageIndex], drawList, clearColor,
               effectiveBackground, postRecord);
    if (captureRgba != nullptr) {
        // Copy the presented image into the host-visible readback buffer and
        // return it to PRESENT_SRC_KHR before the queue submission.
        VkImageMemoryBarrier toTransfer{};
        toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        toTransfer.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.image = swapchainImages_[imageIndex];
        toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(frame.commandBuffer,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toTransfer);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {extent_.width, extent_.height, 1};
        vkCmdCopyImageToBuffer(frame.commandBuffer, swapchainImages_[imageIndex],
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer_, 1,
                               &copy);
        VkImageMemoryBarrier toPresent = toTransfer;
        toPresent.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        toPresent.dstAccessMask = 0;
        toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(frame.commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr,
                             1, &toPresent);
    }
    vkEndCommandBuffer(frame.commandBuffer);

    VkSemaphore waitSemaphores[] = {frame.imageAvailable};
    VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
    VkSemaphore signalSemaphores[] = {imageRenderFinished_[imageIndex]};
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &frame.commandBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = signalSemaphores;
    result = vkQueueSubmit(context_.graphicsQueue, 1, &submitInfo, frame.fence);
    if (result != VK_SUCCESS) {
        if (result == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
        LogError("vkQueueSubmit failed: %d", static_cast<int>(result));
        return false;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = signalSemaphores;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain_;
    presentInfo.pImageIndices = &imageIndex;
    result = vkQueuePresentKHR(context_.presentQueue, &presentInfo);

    frameIndex_ = (frameIndex_ + 1) % frameCount_;
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        recreatePending_ = true;
    } else if (result != VK_SUCCESS) {
        if (result == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
        LogError("vkQueuePresentKHR failed: %d", static_cast<int>(result));
        return false;
    }
    if (captureRgba != nullptr) {
        const VkResult wait =
            vkWaitForFences(context_.device, 1, &frame.fence, VK_TRUE, kFrameFenceTimeoutNs);
        if (wait != VK_SUCCESS) {
            if (wait == VK_ERROR_DEVICE_LOST) deviceLost_ = true;
            LogError("Could not wait for the captured frame: %d", static_cast<int>(wait));
            return false;
        }
        const size_t pixelCount =
            static_cast<size_t>(extent_.width) * static_cast<size_t>(extent_.height);
        captureRgba->resize(pixelCount * 4);
        VkMappedMemoryRange invalidate{};
        invalidate.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        invalidate.memory = readbackMemory_;
        invalidate.offset = 0;
        invalidate.size = VK_WHOLE_SIZE;
        vkInvalidateMappedMemoryRanges(context_.device, 1, &invalidate);
        const auto* source = static_cast<const uint8_t*>(readbackMapped_);
        if (source == nullptr) {
            return false;
        }
        if (format_ == VK_FORMAT_B8G8R8A8_UNORM || format_ == VK_FORMAT_B8G8R8A8_SRGB) {
            const auto* src32 = reinterpret_cast<const uint32_t*>(source);
            auto* dst32 = reinterpret_cast<uint32_t*>(captureRgba->data());
            for (size_t i = 0; i < pixelCount; ++i) {
                const uint32_t p = src32[i];
                dst32[i] = (p & 0xFF00FF00u) | ((p & 0x000000FFu) << 16) |
                           ((p >> 16) & 0x000000FFu);
            }
        } else {
            std::memcpy(captureRgba->data(), source, pixelCount * 4);
        }
    }
    return true;
}

bool UiRenderer::EnsureCaptureReadback() {
    const VkDeviceSize needed =
        static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4ull;
    if (readbackMapped_ != nullptr && readbackCapacity_ >= needed) {
        return true;
    }
    return CreateReadbackBuffer();
}

bool UiRenderer::RenderOffscreen(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                                 const std::string& pngPath) {
    if (!offscreen_ || readbackMapped_ == nullptr) {
        return false;
    }
    FrameResources& frame = frames_[frameIndex_];
    vkWaitForFences(context_.device, 1, &frame.fence, VK_TRUE, UINT64_MAX);
    if (!UploadGlyphs(frame, fonts) || !UploadVertices(drawList) ||
        !UploadBitmapImages(frame, drawList)) {
        return false;
    }

    VkResult result = vkResetFences(context_.device, 1, &frame.fence);
    if (result != VK_SUCCESS) {
        LogError("vkResetFences failed: %d", static_cast<int>(result));
        return false;
    }
    vkResetCommandBuffer(frame.commandBuffer, 0);
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(frame.commandBuffer, &beginInfo) != VK_SUCCESS) {
        return false;
    }
    RecordDraw(frame.commandBuffer, framebuffers_.front(), drawList, clearColor,
               VK_NULL_HANDLE);

    VkBufferImageCopy copy{};
    copy.bufferOffset = 0;
    copy.bufferRowLength = 0;
    copy.bufferImageHeight = 0;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.mipLevel = 0;
    copy.imageSubresource.baseArrayLayer = 0;
    copy.imageSubresource.layerCount = 1;
    copy.imageOffset = {0, 0, 0};
    copy.imageExtent = {extent_.width, extent_.height, 1};
    vkCmdCopyImageToBuffer(frame.commandBuffer, offscreenImage_,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer_, 1, &copy);
    if (vkEndCommandBuffer(frame.commandBuffer) != VK_SUCCESS) {
        return false;
    }

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &frame.commandBuffer;
    if (vkQueueSubmit(context_.graphicsQueue, 1, &submitInfo, frame.fence) != VK_SUCCESS) {
        LogError("vkQueueSubmit (offscreen) failed");
        return false;
    }
    if (vkWaitForFences(context_.device, 1, &frame.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        return false;
    }

    VkMappedMemoryRange invalidate{};
    invalidate.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    invalidate.memory = readbackMemory_;
    invalidate.offset = 0;
    invalidate.size = VK_WHOLE_SIZE;
    vkInvalidateMappedMemoryRanges(context_.device, 1, &invalidate);
    const auto* source = static_cast<const uint8_t*>(readbackMapped_);
    std::vector<uint8_t> rgba(static_cast<size_t>(extent_.width) * extent_.height * 4);
    if (format_ == VK_FORMAT_B8G8R8A8_UNORM) {
        const size_t pixelCount = rgba.size() / 4;
        const auto* src32 = reinterpret_cast<const uint32_t*>(source);
        auto* dst32 = reinterpret_cast<uint32_t*>(rgba.data());
        for (size_t i = 0; i < pixelCount; ++i) {
            const uint32_t p = src32[i];
            dst32[i] =
                (p & 0xFF00FF00u) | ((p & 0x000000FFu) << 16) | ((p >> 16) & 0x000000FFu);
        }
    } else {
        std::memcpy(rgba.data(), source, rgba.size());
    }

    const int written = stbi_write_png(pngPath.c_str(), static_cast<int>(extent_.width),
                                       static_cast<int>(extent_.height), 4, rgba.data(),
                                       static_cast<int>(extent_.width * 4));
    if (written == 0) {
        LogError("Could not write preview image '%s'", pngPath.c_str());
        return false;
    }
    LogInfo("Wrote preview image: %s", pngPath.c_str());
    return true;
}

bool UiRenderer::RecreateSwapchain(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return false;
    }
    vkDeviceWaitIdle(context_.device);
    DestroySwapchainTargets();

    if (!CreateSwapchain(width, height)) {
        return false;
    }
    if (!CreateTargetImages()) {
        return false;
    }
    if (!CreateFramebuffers()) {
        return false;
    }
    frameIndex_ = 0;
    LogInfo("Swapchain recreated: %ux%u", extent_.width, extent_.height);
    return true;
}

void UiRenderer::DestroySwapchainTargets() {
    for (VkFramebuffer framebuffer : framebuffers_) {
        if (framebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(context_.device, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();
    if (msaaView_ != VK_NULL_HANDLE) {
        vkDestroyImageView(context_.device, msaaView_, nullptr);
        msaaView_ = VK_NULL_HANDLE;
    }
    if (msaaImage_ != VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, msaaImage_, nullptr);
        msaaImage_ = VK_NULL_HANDLE;
    }
    if (msaaMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, msaaMemory_, nullptr);
        msaaMemory_ = VK_NULL_HANDLE;
    }
    for (VkImageView view : swapchainViews_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(context_.device, view, nullptr);
        }
    }
    swapchainViews_.clear();
    for (VkSemaphore semaphore : imageRenderFinished_) {
        if (semaphore != VK_NULL_HANDLE) {
            vkDestroySemaphore(context_.device, semaphore, nullptr);
        }
    }
    imageRenderFinished_.clear();
    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(context_.device, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
    swapchainImages_.clear();
}

void UiRenderer::DestroyOffscreenTarget() {
    for (VkFramebuffer framebuffer : framebuffers_) {
        if (framebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(context_.device, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();
    if (msaaView_ != VK_NULL_HANDLE) {
        vkDestroyImageView(context_.device, msaaView_, nullptr);
        msaaView_ = VK_NULL_HANDLE;
    }
    if (msaaImage_ != VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, msaaImage_, nullptr);
        msaaImage_ = VK_NULL_HANDLE;
    }
    if (msaaMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, msaaMemory_, nullptr);
        msaaMemory_ = VK_NULL_HANDLE;
    }
    if (offscreenView_ != VK_NULL_HANDLE) {
        vkDestroyImageView(context_.device, offscreenView_, nullptr);
        offscreenView_ = VK_NULL_HANDLE;
    }
    if (offscreenImage_ != VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, offscreenImage_, nullptr);
        offscreenImage_ = VK_NULL_HANDLE;
    }
    if (offscreenMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, offscreenMemory_, nullptr);
        offscreenMemory_ = VK_NULL_HANDLE;
    }
}

void UiRenderer::Shutdown() {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    vkDeviceWaitIdle(context_.device);

    if (readbackMapped_) {
        vkUnmapMemory(context_.device, readbackMemory_);
        readbackMapped_ = nullptr;
    }
    if (readbackBuffer_ != VK_NULL_HANDLE) {
        vkDestroyBuffer(context_.device, readbackBuffer_, nullptr);
        readbackBuffer_ = VK_NULL_HANDLE;
    }
    if (readbackMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, readbackMemory_, nullptr);
        readbackMemory_ = VK_NULL_HANDLE;
    }

    for (FrameResources& frame : frames_) {
        for (FrameBitmap& bitmap : frame.bitmaps) {
            if (bitmap.view != VK_NULL_HANDLE) {
                vkDestroyImageView(context_.device, bitmap.view, nullptr);
                bitmap.view = VK_NULL_HANDLE;
            }
            if (bitmap.image != VK_NULL_HANDLE) {
                vkDestroyImage(context_.device, bitmap.image, nullptr);
                bitmap.image = VK_NULL_HANDLE;
            }
            if (bitmap.memory != VK_NULL_HANDLE) {
                vkFreeMemory(context_.device, bitmap.memory, nullptr);
                bitmap.memory = VK_NULL_HANDLE;
            }
        }
        frame.bitmaps.clear();
        if (frame.bitmapStagingMapped) {
            vkUnmapMemory(context_.device, frame.bitmapStagingMemory);
            frame.bitmapStagingMapped = nullptr;
        }
        if (frame.bitmapStaging != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device, frame.bitmapStaging, nullptr);
            frame.bitmapStaging = VK_NULL_HANDLE;
        }
        if (frame.bitmapStagingMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device, frame.bitmapStagingMemory, nullptr);
            frame.bitmapStagingMemory = VK_NULL_HANDLE;
        }
        if (frame.glyphStagingMapped) {
            vkUnmapMemory(context_.device, frame.glyphStagingMemory);
            frame.glyphStagingMapped = nullptr;
        }
        if (frame.glyphStaging != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device, frame.glyphStaging, nullptr);
            frame.glyphStaging = VK_NULL_HANDLE;
        }
        if (frame.glyphStagingMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device, frame.glyphStagingMemory, nullptr);
            frame.glyphStagingMemory = VK_NULL_HANDLE;
        }
        frame.glyphCopies.clear();
        frame.glyphStagingUsed = 0;
        if (frame.vertexMapped) {
            vkUnmapMemory(context_.device, frame.vertexMemory);
            frame.vertexMapped = nullptr;
        }
        if (frame.vertexBuffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
            frame.vertexBuffer = VK_NULL_HANDLE;
        }
        if (frame.vertexMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
            frame.vertexMemory = VK_NULL_HANDLE;
        }
        if (frame.imageAvailable != VK_NULL_HANDLE) {
            vkDestroySemaphore(context_.device, frame.imageAvailable, nullptr);
            frame.imageAvailable = VK_NULL_HANDLE;
        }
        if (frame.fence != VK_NULL_HANDLE) {
            vkDestroyFence(context_.device, frame.fence, nullptr);
            frame.fence = VK_NULL_HANDLE;
        }
        if (frame.commandBuffer != VK_NULL_HANDLE) {
            vkFreeCommandBuffers(context_.device, context_.commandPool, 1, &frame.commandBuffer);
            frame.commandBuffer = VK_NULL_HANDLE;
        }
    }
    frames_.clear();

    if (descriptorPool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(context_.device, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
    }
    if (solidPipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(context_.device, solidPipeline_, nullptr);
        solidPipeline_ = VK_NULL_HANDLE;
    }
    if (textPipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(context_.device, textPipeline_, nullptr);
        textPipeline_ = VK_NULL_HANDLE;
    }
    if (imagePipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(context_.device, imagePipeline_, nullptr);
        imagePipeline_ = VK_NULL_HANDLE;
    }
    if (backgroundPipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(context_.device, backgroundPipeline_, nullptr);
        backgroundPipeline_ = VK_NULL_HANDLE;
    }
    if (pipelineLayout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(context_.device, pipelineLayout_, nullptr);
        pipelineLayout_ = VK_NULL_HANDLE;
    }
    if (descriptorSetLayout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(context_.device, descriptorSetLayout_, nullptr);
        descriptorSetLayout_ = VK_NULL_HANDLE;
    }
    if (sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(context_.device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (bitmapSampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(context_.device, bitmapSampler_, nullptr);
        bitmapSampler_ = VK_NULL_HANDLE;
    }
    if (fontView_ != VK_NULL_HANDLE) {
        vkDestroyImageView(context_.device, fontView_, nullptr);
        fontView_ = VK_NULL_HANDLE;
    }
    if (fontImage_ != VK_NULL_HANDLE) {
        vkDestroyImage(context_.device, fontImage_, nullptr);
        fontImage_ = VK_NULL_HANDLE;
    }
    if (fontMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(context_.device, fontMemory_, nullptr);
        fontMemory_ = VK_NULL_HANDLE;
    }

    if (offscreen_) {
        DestroyOffscreenTarget();
    } else {
        DestroySwapchainTargets();
    }
    if (renderPass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(context_.device, renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
    }
    offscreen_ = false;
    deviceLost_ = false;
}

} // namespace intro
