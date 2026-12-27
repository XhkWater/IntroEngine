#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/common.h"
#include "material/material_graph.h"

namespace intro {

// One external image sampled by NodeType::Image nodes. Pixels are RGBA8,
// row-major top-to-bottom, with sRGB colour channels (the same layout the
// scene texture loader produces).
struct MaterialGpuImage {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
    std::string sourcePath; // resolved path, UTF-8 (diagnostics only)
};

// Mirrors struct Node in shaders/material/material_eval.comp (std430).
struct alignas(16) MaterialGpuNode {
    int type = 0;
    int imageTexelOffset = -1; // first texel in the concatenated image blob, -1 when missing
    int imageWidth = 0;
    int imageHeight = 0;
    float params[material::kParamCount]{};
    int inputLink[material::kMaxNodeInputs]{-1, -1, -1, -1, -1, -1};
    // Dense output slots: -1 for outputs with no consumer, otherwise an index
    // into the evaluator's vec4 outs[kMaxOutputSlots] table.
    int outputSlot[material::kMaxNodeOutputs]{-1, -1, -1, -1, -1, -1};
};
static_assert(sizeof(MaterialGpuNode) == 208, "Material GPU node layout changed");

struct alignas(16) MaterialGpuLink {
    int from = 0;
    int fromPin = 0;
    int to = 0;
    int toPin = 0;
    int fromSlot = -1;
    int pad1 = 0;
    int pad2 = 0;
    int pad3 = 0;
};
static_assert(sizeof(MaterialGpuLink) == 32, "Material GPU link layout changed");

enum class MaterialComputeMode : int {
    Preview = 0,
    BaseColor = 1,
    Roughness = 2,
    Metallic = 3,
    Normal = 4,
    Height = 5,
    Emission = 6,
};

struct MaterialGpuStats {
    bool available = false;
    std::string deviceName;
    std::string unavailableReason;
    uint64_t dispatches = 0;
    uint64_t previewDispatches = 0;
    uint64_t bakeDispatches = 0;
    uint64_t pixels = 0;
    double lastDispatchMilliseconds = 0.0;
};

// Resolves an image path stored in a material graph. Absolute paths are used
// directly; relative paths are joined to `projectRoot`.
std::filesystem::path ResolveMaterialImagePath(const std::filesystem::path& projectRoot,
                                               const std::string& storedPath);

// Packs the reachable graph in dependency order and remaps links to dense
// indices. `surfaceNode` receives the Principled BSDF feeding Material Output
// (-1 when missing); `bumpNode` is the Bump node feeding that BSDF's normal.
//
// Image nodes are decoded through the shared scene texture loader when
// `outImages` is provided; identical files referenced by several nodes are
// decoded once. `assetRoot` resolves project-relative image paths. `error`
// receives a localized message when a referenced image is missing or could
// not be decoded (the node then samples a magenta placeholder on the GPU).
bool BuildMaterialGpuGraph(const material::Graph& graph,
                           std::vector<MaterialGpuNode>& outNodes,
                           std::vector<MaterialGpuLink>& outLinks,
                           int& surfaceNode, int& bumpNode,
                           const std::filesystem::path& assetRoot = {},
                           std::vector<MaterialGpuImage>* outImages = nullptr,
                           std::string* error = nullptr);

// Evaluates the packed graph on a Vulkan compute queue. Output is RGBA8,
// row-major from the top-left. `mode` selects the studio preview or one of the
// bake maps. `images` must be the vector produced together with `nodes`.
// Returns false and fills `error` when no compute device is usable.
bool EvaluateMaterialGpu(const std::vector<MaterialGpuNode>& nodes,
                         const std::vector<MaterialGpuLink>& links, int width, int height,
                         MaterialComputeMode mode, int surfaceNode, int bumpNode,
                         std::vector<Color>& outRgba, std::string* error = nullptr,
                         const std::vector<MaterialGpuImage>* images = nullptr);

MaterialGpuStats QueryMaterialGpuStats();

// Process-wide kill switch for fallback testing / CI without a GPU.
void SetMaterialGpuEnabled(bool enabled);
bool MaterialGpuEnabled();

} // namespace intro
