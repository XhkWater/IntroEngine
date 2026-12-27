#pragma once

#include "core/common.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace intro {

// Plain-old-data mirror of the structures in shaders/shadow/shadow_visibility.comp.
// Explicit padding keeps the C++ and std430 layouts identical on MSVC x64.
struct alignas(16) GpuShadowSurface {
    Vec3 normal{};
    float skipCaster = -1.0f;
    int needsShadows = 0;
    int pad0 = 0;
    int pad1 = 0;
    int pad2 = 0;
};
static_assert(sizeof(GpuShadowSurface) == 32, "GPU surface layout changed");

struct alignas(16) GpuShadowLight {
    Vec3 position{};
    float type = 0.0f;
    Vec3 forward{0.0f, 0.0f, -1.0f};
    float shadowType = 0.0f;
    float shadowStrength = 1.0f;
    float shadowBias = 0.05f;
    float shadowNormalBias = 0.4f;
    float shadowNearPlane = 0.2f;
    float intensity = 1.0f;
    float pad0 = 0.0f;
    float pad1 = 0.0f;
    float pad2 = 0.0f;
};
static_assert(sizeof(GpuShadowLight) == 64, "GPU light layout changed");

struct alignas(16) GpuShadowTriangle {
    Vec3 a{};
    float pad0 = 0.0f;
    Vec3 edge1{};
    float pad1 = 0.0f;
    Vec3 edge2{};
    float pad2 = 0.0f;
};
static_assert(sizeof(GpuShadowTriangle) == 48, "GPU triangle layout changed");

struct alignas(16) GpuShadowNode {
    Vec3 boundsMin{};
    float pad0 = 0.0f;
    Vec3 boundsMax{};
    float pad1 = 0.0f;
    int left = -1;
    int right = -1;
    int first = 0;
    int count = 0;
};
static_assert(sizeof(GpuShadowNode) == 48, "GPU BVH node layout changed");

struct alignas(16) GpuShadowCaster {
    Vec3 boundsMin{};
    float pad0 = 0.0f;
    Vec3 boundsMax{};
    int solidBounds = 0;
    int firstTriangle = 0;
    int triangleCount = 0;
    int firstOrder = 0;
    int orderCount = 0;
    int firstNode = 0;
    int nodeCount = 0;
    int pad1 = 0;
    int pad2 = 0;
};
static_assert(sizeof(GpuShadowCaster) == 64, "GPU caster layout changed");

struct GpuShadowFrame {
    int width = 0;
    int height = 0;
    int lightCount = 0;

    const Vec3* worldPositions = nullptr;
    const uint32_t* pixelSurfaces = nullptr;
    const GpuShadowSurface* surfaces = nullptr;
    int surfaceCount = 0;
    // surfaceCount * lightCount words (std430 uint); non-zero when that face
    // receives direct light from the light and the light can cast shadows.
    const uint32_t* surfaceShadowCapable = nullptr;
    const GpuShadowLight* lights = nullptr;
    const GpuShadowCaster* casters = nullptr;
    int casterCount = 0;
    const GpuShadowNode* nodes = nullptr;
    int nodeCount = 0;
    const int* bvhOrder = nullptr;
    int orderCount = 0;
    const GpuShadowTriangle* triangles = nullptr;
    int triangleCount = 0;
};

struct GpuShadowStats {
    bool available = false;
    std::string deviceName;
    std::string unavailableReason;
    uint64_t dispatches = 0;
    uint64_t cells = 0;
    double lastDispatchMilliseconds = 0.0;
    double totalDispatchMilliseconds = 0.0;
};

// Traces hard and soft shadow rays on a Vulkan compute queue. `output` receives
// raw visibility indexed by cell * lightCount + lightIndex. Returns false when
// the GPU path is unavailable or a Vulkan submission failed; the caller must
// then keep the software shadow pass. Thread-safe and lazy-initialised.
bool ComputeGpuShadowVisibility(const GpuShadowFrame& frame, float* output,
                                size_t outputCount);

GpuShadowStats QueryGpuShadowStats();

// Process-wide switch used by tests and as an emergency software fallback.
// Disabling after initialisation keeps the device idle without tearing it down.
void SetGpuShadowAccelerationEnabled(bool enabled);
bool GpuShadowAccelerationEnabled();

} // namespace intro
