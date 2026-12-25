#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include <vulkan/vulkan.h>

#include "common.h"

namespace intro {

class SceneDocument;
class VulkanContext;

// Camera state consumed by the GPU scene pipeline. The player builds this from
// the default scene camera (the same conventions as the editor viewport).
struct GpuSceneCamera {
    Vec3 eye{};
    Vec3 forward{0.0f, 0.0f, -1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    bool perspective = true;
    float tanHalfFov = 1.0f;
    float orthoSize = 5.0f;
    float nearPlane = 0.05f;
    float farPlane = 1000.0f;
    Vec3 background{0.19215687f, 0.30196078f, 0.47450980f};
};

// Vulkan graphics-pipeline scene renderer used by the standalone player.
// Geometry is transformed, clipped, rasterised, depth-tested and shaded on
// the GPU into an offscreen RGBA8 image. UiRenderer composites that image
// behind the player overlay without a CPU pixel readback.
class GpuSceneRenderer {
public:
    explicit GpuSceneRenderer(VulkanContext& context);
    ~GpuSceneRenderer();
    GpuSceneRenderer(const GpuSceneRenderer&) = delete;
    GpuSceneRenderer& operator=(const GpuSceneRenderer&) = delete;

    bool Initialize();
    void Shutdown();
    bool Render(const SceneDocument& scene, const GpuSceneCamera& camera, uint32_t width,
                uint32_t height);

    VkImageView ColorView() const { return colorView_; }
    VkImage ColorImage() const { return colorImage_; }
    uint32_t Width() const { return extent_.width; }
    uint32_t Height() const { return extent_.height; }

    // Reads the last GPU-rendered image back and writes it as a PNG. Used by
    // `--run-capture` for visual verification; normal presentation never
    // copies scene pixels to the CPU.
    bool CapturePng(const std::filesystem::path& path, std::string* error = nullptr);

private:
    bool CreateRenderPass();
    bool CreatePipeline();
    bool EnsureTargets(uint32_t width, uint32_t height);
    void DestroyTargets();
    bool EnsureVertexCapacity(size_t bytes);

    VulkanContext& context_;
    bool initialized_ = false;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;

    VkImage colorImage_ = VK_NULL_HANDLE;
    VkDeviceMemory colorMemory_ = VK_NULL_HANDLE;
    VkImageView colorView_ = VK_NULL_HANDLE;
    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};

    VkBuffer vertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory_ = VK_NULL_HANDLE;
    void* vertexMapped_ = nullptr;
    size_t vertexCapacity_ = 0;
};

} // namespace intro
