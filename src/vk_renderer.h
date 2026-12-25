#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "common.h"

struct GLFWwindow;

namespace intro {

class DrawList;
class FontAtlas;
class VulkanContext;

class UiRenderer {
public:
    explicit UiRenderer(VulkanContext& context);
    ~UiRenderer();

    bool InitializeWindow(GLFWwindow* window);
    bool InitializeOffscreen(VkExtent2D extent);

    // `backgroundView`, when non-null, is a GPU scene image already in
    // SHADER_READ_ONLY_OPTIMAL layout and the same size as the swapchain. It
    // is composited behind the UI draw list without a CPU readback.
    bool RenderWindow(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                      VkImageView backgroundView = VK_NULL_HANDLE);
    bool RenderOffscreen(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                         const std::string& pngPath);

    void Shutdown();

    VkExtent2D Extent() const { return extent_; }
    bool IsOffscreen() const { return offscreen_; }
    VkSampleCountFlagBits SampleCount() const { return samples_; }

private:
    // One RGBA8 texture holding a software-rendered bitmap (DrawImage). The
    // texture is reused while its extent and the number of images stay the
    // same, and refreshed from the frame's persistent staging buffer.
    struct FrameBitmap {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        uint32_t width = 0;
        uint32_t height = 0;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkDeviceSize uploadOffset = 0;
        bool pendingUpload = false;
    };

    struct FrameResources {
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        void* vertexMapped = nullptr;
        VkDeviceSize vertexCapacity = 0;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        std::vector<FrameBitmap> bitmaps;
        VkBuffer bitmapStaging = VK_NULL_HANDLE;
        VkDeviceMemory bitmapStagingMemory = VK_NULL_HANDLE;
        void* bitmapStagingMapped = nullptr;
        VkDeviceSize bitmapStagingCapacity = 0;
    };

    bool CreateSwapchain(uint32_t width, uint32_t height);
    bool CreateSwapchainViews();
    bool CreateRenderPass();
    bool CreatePipelines();
    bool CreateCommonResources();
    bool CreateFontTexture();
    bool CreateFrameResources();
    bool CreateTargetImages();
    bool CreateFramebuffers();
    bool CreateOffscreenTarget(VkExtent2D extent);
    bool CreateReadbackBuffer();
    bool RecreateSwapchain(uint32_t width, uint32_t height);
    void DestroySwapchainTargets();
    void DestroyOffscreenTarget();

    bool UploadGlyphs(FontAtlas& fonts);
    bool UploadVertices(const DrawList& drawList);
    bool UploadBitmapImages(FrameResources& frame, const DrawList& drawList);
    bool EnsureFrameBitmap(FrameResources& frame, size_t index, uint32_t width, uint32_t height);
    bool PrepareBackground(VkImageView view);
    void RecordDraw(VkCommandBuffer commandBuffer, VkFramebuffer framebuffer,
                    const DrawList& drawList, Color clearColor,
                    VkImageView backgroundView = VK_NULL_HANDLE);
    bool EnsureStagingCapacity(VkDeviceSize bytes);
    bool EnsureVertexCapacity(FrameResources& frame, VkDeviceSize bytes);

    VkFormat ChooseOffscreenFormat() const;
    VkSampleCountFlagBits ChooseSampleCount(VkFormat format) const;
    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags properties, VkBuffer& buffer,
                      VkDeviceMemory& memory) const;
    bool CreateImage2D(uint32_t width, uint32_t height, VkFormat format,
                       VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImage& image,
                       VkDeviceMemory& memory) const;
    VkImageView CreateImageView(VkImage image, VkFormat format,
                                VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) const;

    VulkanContext& context_;
    bool offscreen_ = false;
    GLFWwindow* window_ = nullptr;

    VkExtent2D extent_{};
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR colorSpace_ = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkSampleCountFlagBits samples_ = VK_SAMPLE_COUNT_1_BIT;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline solidPipeline_ = VK_NULL_HANDLE;
    VkPipeline textPipeline_ = VK_NULL_HANDLE;
    VkPipeline imagePipeline_ = VK_NULL_HANDLE;
    VkPipeline backgroundPipeline_ = VK_NULL_HANDLE;

    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkSampler bitmapSampler_ = VK_NULL_HANDLE;
    VkDescriptorSet backgroundDescriptorSet_ = VK_NULL_HANDLE;
    VkImageView backgroundView_ = VK_NULL_HANDLE;

    VkImage fontImage_ = VK_NULL_HANDLE;
    VkDeviceMemory fontMemory_ = VK_NULL_HANDLE;
    VkImageView fontView_ = VK_NULL_HANDLE;
    VkImageLayout fontLayout_ = VK_IMAGE_LAYOUT_UNDEFINED;

    VkBuffer stagingBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory_ = VK_NULL_HANDLE;
    void* stagingMapped_ = nullptr;
    VkDeviceSize stagingCapacity_ = 0;

    std::vector<FrameResources> frames_;
    uint32_t frameIndex_ = 0;
    uint32_t frameCount_ = 2;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainViews_;
    std::vector<VkSemaphore> imageRenderFinished_;
    VkImage msaaImage_ = VK_NULL_HANDLE;
    VkDeviceMemory msaaMemory_ = VK_NULL_HANDLE;
    VkImageView msaaView_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;
    bool recreatePending_ = false;

    VkImage offscreenImage_ = VK_NULL_HANDLE;
    VkDeviceMemory offscreenMemory_ = VK_NULL_HANDLE;
    VkImageView offscreenView_ = VK_NULL_HANDLE;
    VkBuffer readbackBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory readbackMemory_ = VK_NULL_HANDLE;
    void* readbackMapped_ = nullptr;
    VkDeviceSize readbackCapacity_ = 0;
};

} // namespace intro
