#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "core/common.h"

struct GLFWwindow;

namespace intro {

class DrawList;
class FontAtlas;
class VulkanContext;

class UiRenderer {
public:
    // Optional callback recorded at the start of a window frame, before the
    // UI render pass. It can draw an offscreen scene and return the image view
    // that the UI should composite behind its overlay. The callback receives
    // the UiRenderer frame slot that owns the in-flight resources.
    using PreRecordCallback =
        std::function<bool(VkCommandBuffer, uint32_t frameIndex, VkImageView* backgroundView)>;

    // State available to callbacks recorded inside the UI render pass after
    // the CPU-drawn editor UI. Plugin panels use this to record their own
    // Vulkan commands against the same target.
    struct FrameRecordContext {
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkRenderPass renderPass = VK_NULL_HANDLE;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        VkExtent2D extent{};
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        uint32_t frameIndex = 0;
    };
    using PostRecordCallback = std::function<void(const FrameRecordContext&)>;

    explicit UiRenderer(VulkanContext& context);
    ~UiRenderer();

    bool InitializeWindow(GLFWwindow* window);
    bool InitializeOffscreen(VkExtent2D extent);

    // `backgroundView`, when non-null, is a GPU scene image already in
    // SHADER_READ_ONLY_OPTIMAL layout and the same size as the swapchain. It
    // is composited behind the UI draw list without a CPU readback.
    // `preRecord` runs inside the same command buffer before that composite.
    // When `captureRgba` is non-null, the presented swapchain image is copied
    // back and stored as tightly packed RGBA8 pixels (top-down) after the
    // frame finishes. Used by the player's offline MP4 render mode.
    bool RenderWindow(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                      VkImageView backgroundView = VK_NULL_HANDLE,
                      const PreRecordCallback& preRecord = {},
                      const PostRecordCallback& postRecord = {},
                      std::vector<uint8_t>* captureRgba = nullptr);
    bool RenderOffscreen(const DrawList& drawList, FontAtlas& fonts, Color clearColor,
                         const std::string& pngPath);

    void Shutdown();

    // Number of FontAtlas glyph uploads already copied into this renderer's
    // glyph texture. The atlas keeps an append-only upload log so several
    // renderers (main window and floating panel windows) can share one atlas.
    size_t glyphUploadCursor_ = 0;

    VkExtent2D Extent() const { return extent_; }
    bool IsOffscreen() const { return offscreen_; }
    VkSampleCountFlagBits SampleCount() const { return samples_; }
    bool DeviceLost() const { return deviceLost_; }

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
        // Glyphs uploaded by this frame are copied inside this frame's own
        // command buffer. Their staging storage is only reused after this
        // frame's fence has been signalled, so no queue-wide stall is needed.
        VkBuffer glyphStaging = VK_NULL_HANDLE;
        VkDeviceMemory glyphStagingMemory = VK_NULL_HANDLE;
        void* glyphStagingMapped = nullptr;
        VkDeviceSize glyphStagingCapacity = 0;
        VkDeviceSize glyphStagingUsed = 0;
        std::vector<VkBufferImageCopy> glyphCopies;
        // Per-frame scene-backdrop descriptor: two frames in flight may sample
        // different scene images, and updating one shared set while the other
        // frame is pending would be a descriptor hazard.
        VkDescriptorSet backgroundDescriptorSet = VK_NULL_HANDLE;
        VkImageView backgroundView = VK_NULL_HANDLE;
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
    bool EnsureCaptureReadback();
    bool RecreateSwapchain(uint32_t width, uint32_t height);
    void DestroySwapchainTargets();
    void DestroyOffscreenTarget();

    bool UploadGlyphs(FrameResources& frame, FontAtlas& fonts);
    bool UploadVertices(const DrawList& drawList);
    bool UploadBitmapImages(FrameResources& frame, const DrawList& drawList);
    bool EnsureFrameBitmap(FrameResources& frame, size_t index, uint32_t width, uint32_t height);
    void PrepareBackground(FrameResources& frame, VkImageView view);
    void RecordDraw(VkCommandBuffer commandBuffer, VkFramebuffer framebuffer,
                    const DrawList& drawList, Color clearColor,
                    VkImageView backgroundView = VK_NULL_HANDLE,
                    const PostRecordCallback& postRecord = {});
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
    VkImage fontImage_ = VK_NULL_HANDLE;
    VkDeviceMemory fontMemory_ = VK_NULL_HANDLE;
    VkImageView fontView_ = VK_NULL_HANDLE;
    VkImageLayout fontLayout_ = VK_IMAGE_LAYOUT_UNDEFINED;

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
    bool deviceLost_ = false;
};

} // namespace intro
