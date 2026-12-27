#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <vulkan/vulkan.h>

#include "core/common.h"
#include "scene/scene_texture.h"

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
// the GPU into offscreen RGBA8 images. Each frame slot owns its target images
// and vertex buffer so the UI renderer can record the scene pre-pass directly
// into its own command buffer; there is no host wait between the scene and UI.
//
// The look follows the scene editor's object-mode rules: a valid material
// samples its BaseColor map, a bound-but-unavailable material shows the same
// built-in UV preview as the editor, and an unbound renderer uses the neutral
// white solid material.
class GpuSceneRenderer {
public:
    static constexpr uint32_t kFramesInFlight = 2;

    explicit GpuSceneRenderer(VulkanContext& context);
    ~GpuSceneRenderer();
    GpuSceneRenderer(const GpuSceneRenderer&) = delete;
    GpuSceneRenderer& operator=(const GpuSceneRenderer&) = delete;

    bool Initialize();
    void Shutdown();

    // Resolves materials, builds the world-space vertex stream and makes sure
    // every in-flight frame has targets of the requested size. Must be called
    // before RecordFrame and before acquiring a UI swapchain image.
    bool PrepareFrame(const SceneDocument& scene, const GpuSceneCamera& camera,
                      const std::filesystem::path& projectRoot, uint32_t width,
                      uint32_t height);

    // Records the scene pre-pass into a UI frame command buffer. `frameIndex`
    // is the UiRenderer's frame slot (0 or 1) and `colorView`, when requested,
    // receives the image view that the UI composite should sample afterward.
    bool RecordFrame(VkCommandBuffer commandBuffer, uint32_t frameIndex,
                     VkImageView* colorView = nullptr);

    // Reads the last image rendered into `frameIndex` back and writes it as a
    // PNG. Used by `--run-capture` for visual verification; normal presentation
    // never copies scene pixels to the CPU.
    bool CapturePng(uint32_t frameIndex, const std::filesystem::path& path,
                    std::string* error = nullptr);

private:
    struct SceneVertex {
        float px, py, pz;
        float nx, ny, nz;
        float u, v;
        float r, g, b;
    };

    struct FrameResources {
        VkImage colorImage = VK_NULL_HANDLE;
        VkDeviceMemory colorMemory = VK_NULL_HANDLE;
        VkImageView colorView = VK_NULL_HANDLE;
        VkImage depthImage = VK_NULL_HANDLE;
        VkDeviceMemory depthMemory = VK_NULL_HANDLE;
        VkImageView depthView = VK_NULL_HANDLE;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        VkExtent2D extent{};

        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        void* vertexMapped = nullptr;
        size_t vertexCapacity = 0;

        VkImage shadowImage = VK_NULL_HANDLE;
        VkDeviceMemory shadowMemory = VK_NULL_HANDLE;
        VkImageView shadowView = VK_NULL_HANDLE;
        std::vector<VkImageView> shadowLayerViews;
        std::vector<VkFramebuffer> shadowFramebuffers;
        uint32_t shadowLayerCapacity = 0;

        VkDescriptorSet lightingSet = VK_NULL_HANDLE;
        VkBuffer lightBuffer = VK_NULL_HANDLE;
        VkDeviceMemory lightMemory = VK_NULL_HANDLE;
        void* lightMapped = nullptr;
        size_t lightCapacity = 0;
    };

    struct TextureEntry {
        SceneTexturePtr source; // also keeps pointer-keyed cache entries stable
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    };

    struct PreparedBatch {
        uint32_t firstVertex = 0;
        uint32_t vertexCount = 0;
        TextureEntry* texture = nullptr;
        float material[4]{};
        float material2[4]{};
    };

    // std430 mirror of PlayerLight in shaders/player/scene/player_scene.frag. Every member
    // is a vec4 (or a mat4 array) so the C++ and GLSL layouts stay identical.
    struct alignas(16) PreparedLight {
        float colorIntensity[4]{};
        float positionType[4]{}; // position.xyz, SceneLightType
        float forwardShadow[4]{}; // forward.xyz, SceneShadowType
        float lightParams[4]{}; // range, spotAngle, innerSpotAngle, indirectMultiplier
        float areaParams[4]{}; // width, height, radius, SceneAreaLightShape
        float shadowParams[4]{}; // strength, bias, normalBias, nearPlane
        float areaRight[4]{}; // right.xyz, first shadow-map layer (-1 when unshadowed)
        float areaUp[4]{}; // up.xyz, shadow-map layer count
        float shadowMatrices[6][16]{}; // column-major light view-projection
        float shadowDepth[4]{}; // far, directional bias, reserved, reserved
    };
    static_assert(sizeof(PreparedLight) == 528, "PreparedLight layout changed");
    static constexpr uint32_t kShadowMapSize = 1024;

    bool CreateRenderPass();
    bool CreatePipeline();
    bool CreateShadowRenderPass();
    bool CreateShadowPipeline();
    bool CreateLightingSet(FrameResources& frame);
    bool UpdateLightingSet(FrameResources& frame);
    void DestroyShadowMap(FrameResources& frame);
    bool EnsureShadowMapCapacity(FrameResources& frame, uint32_t layers);
    void DestroyLightBuffer(FrameResources& frame);
    bool EnsureLightBufferCapacity(FrameResources& frame, size_t lightCount);
    bool EnsureTargets(FrameResources& frame, uint32_t width, uint32_t height);
    void DestroyFrameResources(FrameResources& frame);
    bool EnsureVertexCapacity(FrameResources& frame, size_t bytes);

    TextureEntry* TextureFor(const SceneTexturePtr& texture,
                             std::unordered_set<const SceneTexture*>& used);
    void DestroyTextureEntry(TextureEntry& entry);
    void PruneUnusedTextures();

    VulkanContext& context_;
    bool initialized_ = false;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout lightingSetLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkSampler shadowSampler_ = VK_NULL_HANDLE;

    VkRenderPass shadowRenderPass_ = VK_NULL_HANDLE;
    VkPipelineLayout shadowPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline shadowPipeline_ = VK_NULL_HANDLE;

    std::vector<FrameResources> frames_;
    std::unordered_map<const SceneTexture*, std::unique_ptr<TextureEntry>> textures_;
    SceneTexturePtr solidTexture_;
    SceneTexturePtr previewTexture_;
    std::unordered_set<const SceneTexture*> usedTextures_;

    // CPU-side frame description filled by PrepareFrame and consumed by
    // RecordFrame. Only the player thread touches this state.
    bool prepared_ = false;
    std::vector<SceneVertex> preparedVertices_;
    std::vector<PreparedBatch> preparedBatches_;
    float preparedViewProjection_[16]{};
    float preparedCamera_[4]{};
    float preparedLightInfo_[4]{}; // x = scene light count
    float preparedBackground_[4]{};
    std::vector<PreparedLight> preparedLights_;
    uint32_t preparedShadowLayerCount_ = 0;
};

} // namespace intro
