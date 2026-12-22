#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common.h"
#include "material_graph.h"

namespace intro {

// Mirrors struct Node in shaders/material_eval.comp (std430).
struct alignas(16) MaterialGpuNode {
    int type = 0;
    int pad0 = 0;
    int pad1 = 0;
    int pad2 = 0;
    float params[material::kParamCount]{};
    int inputLink[material::kMaxNodeInputs]{-1, -1, -1, -1, -1, -1};
    int padTail0 = 0;
    int padTail1 = 0;
};
static_assert(sizeof(MaterialGpuNode) == 192, "Material GPU node layout changed");

struct alignas(16) MaterialGpuLink {
    int from = 0;
    int fromPin = 0;
    int to = 0;
    int toPin = 0;
    int pad0 = 0;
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

// Packs the reachable graph in dependency order and remaps links to dense
// indices. `surfaceNode` receives the Principled BSDF feeding Material Output
// (-1 when missing); `bumpNode` is the Bump node feeding that BSDF's normal.
bool BuildMaterialGpuGraph(const material::Graph& graph,
                           std::vector<MaterialGpuNode>& outNodes,
                           std::vector<MaterialGpuLink>& outLinks,
                           int& surfaceNode, int& bumpNode);

// Evaluates the packed graph on a Vulkan compute queue. Output is RGBA8,
// row-major from the top-left. `mode` selects the studio preview or one of the
// bake maps. Returns false and fills `error` when no compute device is usable.
bool EvaluateMaterialGpu(const std::vector<MaterialGpuNode>& nodes,
                         const std::vector<MaterialGpuLink>& links, int width, int height,
                         MaterialComputeMode mode, int surfaceNode, int bumpNode,
                         std::vector<Color>& outRgba, std::string* error = nullptr);

MaterialGpuStats QueryMaterialGpuStats();

// Process-wide kill switch for fallback testing / CI without a GPU.
void SetMaterialGpuEnabled(bool enabled);
bool MaterialGpuEnabled();

} // namespace intro
