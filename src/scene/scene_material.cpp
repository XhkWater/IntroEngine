#include "scene/scene_material.h"

#include "core/log.h"
#include "material/material_gpu.h"
#include "material/material_graph.h"
#include "core/platform.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace intro {
namespace {

constexpr int kRealtimeResolution = 512;
constexpr const char* kDefaultMaterialFile = "forge_copper.imaterial";
constexpr const char* kSuffix = ".imaterial";
constexpr const char* kBakeSuffixes[6] = {"BaseColor", "Roughness", "Metallic",
                                          "Normal", "Height", "Emission"};

struct MaterialFileStamp {
    bool exists = false;
    int64_t writeTime = 0;
    uint64_t size = 0;
    bool operator==(const MaterialFileStamp& other) const {
        return exists == other.exists && writeTime == other.writeTime && size == other.size;
    }
};

MaterialFileStamp ReadStamp(const std::filesystem::path& path) {
    MaterialFileStamp stamp;
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        return stamp;
    }
    stamp.exists = true;
    const auto time = std::filesystem::last_write_time(path, ec);
    if (!ec) {
        stamp.writeTime = static_cast<int64_t>(time.time_since_epoch().count());
    }
    stamp.size = static_cast<uint64_t>(std::filesystem::file_size(path, ec));
    return stamp;
}

struct MaterialImageStamp {
    std::filesystem::path path;
    MaterialFileStamp stamp;
};

std::string ReadFileText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

SceneTexturePtr MakeGrayTexture(const std::string& name, int size,
                                const std::vector<Color>& rgba) {
    if (static_cast<int>(rgba.size()) != size * size) {
        return nullptr;
    }
    std::vector<uint8_t> bytes(rgba.size() * 4u);
    for (size_t i = 0; i < rgba.size(); ++i) {
        const uint8_t value = rgba[i].r;
        bytes[i * 4u + 0u] = value;
        bytes[i * 4u + 1u] = value;
        bytes[i * 4u + 2u] = value;
        bytes[i * 4u + 3u] = 255;
    }
    return MakeSceneTextureFromRGBA(name, static_cast<uint32_t>(size),
                                    static_cast<uint32_t>(size), std::move(bytes));
}

SceneTexturePtr MakeRgbTexture(const std::string& name, int size, const std::vector<Color>& rgba) {
    if (static_cast<int>(rgba.size()) != size * size) {
        return nullptr;
    }
    std::vector<uint8_t> bytes(rgba.size() * 4u);
    for (size_t i = 0; i < rgba.size(); ++i) {
        bytes[i * 4u + 0u] = rgba[i].r;
        bytes[i * 4u + 1u] = rgba[i].g;
        bytes[i * 4u + 2u] = rgba[i].b;
        bytes[i * 4u + 3u] = rgba[i].a == 0 ? 255 : rgba[i].a;
    }
    return MakeSceneTextureFromRGBA(name, static_cast<uint32_t>(size),
                                    static_cast<uint32_t>(size), std::move(bytes));
}

void ComputeAverageScalar(const SceneTexturePtr& texture, float& average) {
    average = 0.5f;
    if (!texture || !texture->Valid()) {
        return;
    }
    double sum = 0.0;
    const size_t pixels = static_cast<size_t>(texture->width) * texture->height;
    for (size_t i = 0; i < pixels; ++i) {
        sum += texture->rgba[i * 4u] / 255.0;
    }
    average = static_cast<float>(sum / static_cast<double>(pixels));
}

void ComputeAverageColor(const SceneTexturePtr& texture, float out[3]) {
    out[0] = out[1] = out[2] = 0.0f;
    if (!texture || !texture->Valid()) {
        return;
    }
    double sums[3]{0.0, 0.0, 0.0};
    const size_t pixels = static_cast<size_t>(texture->width) * texture->height;
    for (size_t i = 0; i < pixels; ++i) {
        for (int c = 0; c < 3; ++c) {
            sums[c] += texture->rgba[i * 4u + static_cast<size_t>(c)] / 255.0;
        }
    }
    for (int c = 0; c < 3; ++c) {
        out[c] = static_cast<float>(sums[c] / static_cast<double>(pixels));
    }
}

void FinalizeRuntime(SceneMaterialRuntime& runtime) {
    runtime.valid = runtime.baseColor && runtime.baseColor->Valid();
    runtime.averageRoughness = 0.5f;
    runtime.averageMetallic = 0.0f;
    runtime.averageBaseColor[0] = runtime.averageBaseColor[1] = runtime.averageBaseColor[2] =
        0.62f;
    runtime.emissionAverage[0] = runtime.emissionAverage[1] = runtime.emissionAverage[2] = 0.0f;
    runtime.hasRoughnessMap = runtime.roughness && runtime.roughness->Valid();
    runtime.hasMetallicMap = runtime.metallic && runtime.metallic->Valid();
    runtime.hasEmissionMap = runtime.emission && runtime.emission->Valid();
    if (runtime.hasRoughnessMap) {
        ComputeAverageScalar(runtime.roughness, runtime.averageRoughness);
    }
    if (runtime.hasMetallicMap) {
        ComputeAverageScalar(runtime.metallic, runtime.averageMetallic);
    }
    if (runtime.hasEmissionMap) {
        ComputeAverageColor(runtime.emission, runtime.emissionAverage);
    }
    if (runtime.baseColor && runtime.baseColor->Valid()) {
        ComputeAverageColor(runtime.baseColor, runtime.averageBaseColor);
    }
    runtime.averageRoughness = std::clamp(runtime.averageRoughness, 0.035f, 1.0f);
    runtime.averageMetallic = std::clamp(runtime.averageMetallic, 0.0f, 1.0f);
    runtime.smoothness = 1.0f - runtime.averageRoughness;
}

SceneMaterialRuntimePtr BuildRealtimeRuntime(const std::filesystem::path& projectRoot,
                                             const std::filesystem::path& materialPath,
                                             const std::string& materialFile,
                                             std::vector<MaterialImageStamp>* outImageStamps) {
    auto runtime = std::make_shared<SceneMaterialRuntime>();
    runtime->mode = SceneMaterialMode::Realtime;
    runtime->sourcePath = platform::PathToUtf8(materialPath);
    const std::string trimmed = TrimSceneMaterialFile(materialFile);
    std::string text;
    material::Graph graph;
    if (!materialPath.empty() && std::filesystem::is_regular_file(materialPath)) {
        text = ReadFileText(materialPath);
        if (!material::DeserializeGraph(text, graph)) {
            runtime->status = "材质文件无法解析";
            return runtime;
        }
    } else if (trimmed == kDefaultMaterialFile) {
        // The sample material exists in memory even before the editor saves it.
        graph = material::MakeDefaultGraph();
        runtime->realtimeFallback = true;
        runtime->status = "实时计算 · 内置示例（尚未保存）";
    } else {
        runtime->status = "找不到材质文件";
        return runtime;
    }

    std::vector<MaterialGpuNode> nodes;
    std::vector<MaterialGpuLink> links;
    std::vector<MaterialGpuImage> images;
    int surfaceNode = -1;
    int bumpNode = -1;
    std::string imageError;
    if (!BuildMaterialGpuGraph(graph, nodes, links, surfaceNode, bumpNode, projectRoot, &images,
                               &imageError)) {
        runtime->status = "材质没有有效的输出节点";
        return runtime;
    }
    if (outImageStamps != nullptr) {
        outImageStamps->clear();
        for (const MaterialGpuImage& image : images) {
            const std::filesystem::path path = platform::PathFromUtf8(image.sourcePath);
            outImageStamps->push_back({path, ReadStamp(path)});
        }
    }
    if (!imageError.empty()) {
        runtime->status = "图片纹理不可用：" + imageError;
        return runtime;
    }
    const auto evaluate = [&](MaterialComputeMode mode, int& size, std::vector<Color>& pixels,
                              std::string& error) {
        size = kRealtimeResolution;
        return EvaluateMaterialGpu(nodes, links, size, size, mode, surfaceNode, bumpNode, pixels,
                                   &error, &images);
    };
    std::string error;
    int size = kRealtimeResolution;
    std::vector<Color> pixels;
    if (!evaluate(MaterialComputeMode::BaseColor, size, pixels, error)) {
        runtime->status = "实时计算失败：" + (error.empty() ? std::string("Vulkan 不可用") : error);
        return runtime;
    }
    runtime->baseColor = MakeRgbTexture("BaseColor", size, pixels);
    if (!runtime->baseColor) {
        runtime->status = "实时计算返回了无效的基础色";
        return runtime;
    }
    if (evaluate(MaterialComputeMode::Roughness, size, pixels, error)) {
        runtime->roughness = MakeGrayTexture("Roughness", size, pixels);
    } else {
        LogWarn("Realtime material roughness evaluation failed: %s", error.c_str());
    }
    if (evaluate(MaterialComputeMode::Metallic, size, pixels, error)) {
        runtime->metallic = MakeGrayTexture("Metallic", size, pixels);
    } else {
        LogWarn("Realtime material metallic evaluation failed: %s", error.c_str());
    }
    if (evaluate(MaterialComputeMode::Emission, size, pixels, error)) {
        runtime->emission = MakeRgbTexture("Emission", size, pixels);
    } else {
        LogWarn("Realtime material emission evaluation failed: %s", error.c_str());
    }
    FinalizeRuntime(*runtime);
    if (!runtime->valid) {
        runtime->status = "实时计算返回了无效贴图";
        return runtime;
    }
    if (runtime->status.empty()) {
        runtime->status = "实时计算 · GPU · " + std::to_string(size) + "×" + std::to_string(size);
    }
    runtime->displayName = platform::PathToUtf8(materialPath.filename());
    return runtime;
}

SceneMaterialRuntimePtr BuildBakedRuntime(const std::filesystem::path& projectRoot,
                                          const std::string& materialFile) {
    auto runtime = std::make_shared<SceneMaterialRuntime>();
    runtime->mode = SceneMaterialMode::Baked;
    runtime->sourcePath = platform::PathToUtf8(
        SceneMaterialBakedMapPath(projectRoot, materialFile, 0));
    runtime->displayName = platform::PathToUtf8(
        SceneMaterialBakedMapPath(projectRoot, materialFile, 0).filename());
    const auto load = [&](int mapIndex, const char* label) -> SceneTexturePtr {
        const std::filesystem::path path =
            SceneMaterialBakedMapPath(projectRoot, materialFile, mapIndex);
        std::error_code ec;
        if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
            return nullptr;
        }
        std::string error;
        SceneTexturePtr texture = LoadSceneTextureFile(path, error);
        if (!texture) {
            LogWarn("Baked material map '%s' could not be loaded: %s", label, error.c_str());
        }
        return texture;
    };
    runtime->baseColor = load(0, "BaseColor");
    if (!runtime->baseColor) {
        runtime->status = "缺少烘焙贴图 BaseColor";
        return runtime;
    }
    runtime->roughness = load(1, "Roughness");
    runtime->metallic = load(2, "Metallic");
    runtime->emission = load(5, "Emission");
    FinalizeRuntime(*runtime);
    if (runtime->valid) {
        runtime->status = "烘焙贴图 · " + std::to_string(runtime->width()) + "×" +
                          std::to_string(runtime->height());
    } else {
        runtime->status = "烘焙贴图无效";
    }
    return runtime;
}

struct CacheEntry {
    SceneMaterialRuntimePtr runtime;
    MaterialFileStamp primary;
    std::vector<MaterialFileStamp> baked;
    std::vector<MaterialImageStamp> images;
    bool retryableFailure = false;
    std::chrono::steady_clock::time_point lastAttempt{};
};

std::mutex g_cacheMutex;
std::unordered_map<std::string, CacheEntry> g_cache;

} // namespace

std::string TrimSceneMaterialFile(const std::string& text) {
    size_t begin = 0;
    size_t end = text.size();
    const auto isSpace = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (begin < end && isSpace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && isSpace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string SceneMaterialFileStem(const std::string& materialFile) {
    std::string name = TrimSceneMaterialFile(materialFile);
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) {
        name = name.substr(slash + 1);
    }
    const std::string suffix = kSuffix;
    if (name.size() > suffix.size() &&
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
        name.erase(name.size() - suffix.size());
    }
    return name.empty() ? std::string("forge_copper") : name;
}

std::filesystem::path SceneMaterialBakeDirectory(const std::filesystem::path& projectRoot) {
    return projectRoot.empty() ? std::filesystem::path{}
                               : (projectRoot / L"Textures" / L"Baked");
}

std::filesystem::path SceneMaterialBakedMapPath(const std::filesystem::path& projectRoot,
                                                const std::string& materialFile, int mapIndex) {
    if (projectRoot.empty() || mapIndex < 0 || mapIndex >= 6) {
        return {};
    }
    const std::string fileName =
        SceneMaterialFileStem(materialFile) + "_" + kBakeSuffixes[mapIndex] + ".png";
    return SceneMaterialBakeDirectory(projectRoot) / platform::PathFromUtf8(fileName);
}

std::filesystem::path ResolveSceneMaterialPath(const std::filesystem::path& projectRoot,
                                               const std::string& materialFile) {
    const std::string trimmed = TrimSceneMaterialFile(materialFile);
    if (trimmed.empty()) {
        return {};
    }
    for (const char c : trimmed) {
        if (static_cast<unsigned char>(c) < 0x20 || c == ':') {
            // Drive letters are checked through the path type below; this also
            // rejects control characters and alternate data stream syntax.
            if (c != ':') {
                return {};
            }
        }
    }
    std::filesystem::path input = platform::PathFromUtf8(trimmed);
    std::string normalized = trimmed;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    const auto endsWith = [&](const std::string& suffix) {
        return normalized.size() >= suffix.size() &&
               normalized.compare(normalized.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (!endsWith(kSuffix)) {
        input += kSuffix;
    }
    if (input.is_absolute()) {
        if (projectRoot.empty()) {
            return {};
        }
        return input.lexically_normal();
    }
    for (const std::filesystem::path& part : input) {
        if (part == L"..") {
            return {};
        }
    }
    if (projectRoot.empty()) {
        return {};
    }
    if (!input.empty() && input.begin()->generic_string() == "Materials") {
        return (projectRoot / input).lexically_normal();
    }
    return (projectRoot / L"Materials" / input).lexically_normal();
}

SceneMaterialRuntimePtr AcquireSceneMaterialRuntime(const std::filesystem::path& projectRoot,
                                                    const std::string& materialFile,
                                                    SceneMaterialMode mode) {
    const std::string trimmed = TrimSceneMaterialFile(materialFile);
    const std::filesystem::path resolved = ResolveSceneMaterialPath(projectRoot, trimmed);
    auto missing = std::make_shared<SceneMaterialRuntime>();
    missing->mode = mode;
    missing->displayName = trimmed;
    missing->status = trimmed.empty() ? "未指定材质文件" : "找不到材质文件";
    if (trimmed.empty()) {
        return missing;
    }
    if (mode == SceneMaterialMode::Realtime && resolved.empty() &&
        trimmed != kDefaultMaterialFile) {
        return missing;
    }
    if (mode == SceneMaterialMode::Baked && projectRoot.empty()) {
        missing->status = "未打开项目，无法读取烘焙贴图";
        return missing;
    }
    std::string key = (mode == SceneMaterialMode::Realtime ? "rt|" : "bk|") +
                      platform::PathToUtf8(projectRoot) + "|" + trimmed;
    if (mode == SceneMaterialMode::Realtime) {
        key += "|" + platform::PathToUtf8(resolved);
    } else {
        key += "|" + std::to_string(static_cast<int>(mode));
    }
    const MaterialFileStamp primaryStamp =
        mode == SceneMaterialMode::Realtime ? ReadStamp(resolved) : MaterialFileStamp{};
    std::vector<MaterialFileStamp> bakedStamps;
    if (mode == SceneMaterialMode::Baked) {
        for (int i = 0; i < 6; ++i) {
            const int mapped = i == 0 ? 0 : (i == 1 ? 1 : (i == 2 ? 2 : (i == 3 ? 5 : -1)));
            if (mapped < 0) {
                continue;
            }
            bakedStamps.push_back(
                ReadStamp(SceneMaterialBakedMapPath(projectRoot, trimmed, mapped)));
        }
    }

    std::lock_guard<std::mutex> lock(g_cacheMutex);
    auto found = g_cache.find(key);
    if (found != g_cache.end()) {
        CacheEntry& entry = found->second;
        bool unchanged = entry.primary == primaryStamp && entry.baked == bakedStamps;
        if (unchanged && mode == SceneMaterialMode::Realtime) {
            // External image nodes are inputs too: reload when a referenced
            // PNG/JPG is edited, replaced or deleted.
            for (const MaterialImageStamp& image : entry.images) {
                if (!(ReadStamp(image.path) == image.stamp)) {
                    unchanged = false;
                    break;
                }
            }
        }
        if (!unchanged || !entry.runtime) {
            g_cache.erase(found);
            found = g_cache.end();
        } else if (entry.retryableFailure) {
            const auto now = std::chrono::steady_clock::now();
            if (now - entry.lastAttempt < std::chrono::seconds(2)) {
                return entry.runtime;
            }
        } else {
            return entry.runtime;
        }
    }
    SceneMaterialRuntimePtr runtime;
    std::vector<MaterialImageStamp> imageStamps;
    if (mode == SceneMaterialMode::Realtime) {
        runtime = BuildRealtimeRuntime(projectRoot, resolved, trimmed, &imageStamps);
    } else {
        runtime = BuildBakedRuntime(projectRoot, trimmed);
    }
    CacheEntry entry;
    entry.runtime = runtime;
    entry.primary = primaryStamp;
    entry.baked = std::move(bakedStamps);
    entry.images = std::move(imageStamps);
    entry.lastAttempt = std::chrono::steady_clock::now();
    entry.retryableFailure = !runtime->valid;
    g_cache[key] = std::move(entry);
    return runtime;
}

void ClearSceneMaterialCache() {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    g_cache.clear();
}

const char* SceneMaterialModeLabel(SceneMaterialMode mode) {
    return mode == SceneMaterialMode::Baked ? "烘焙" : "实时计算";
}

const char* SceneMaterialModeName(SceneMaterialMode mode) {
    return mode == SceneMaterialMode::Baked ? "Baked" : "Realtime";
}

bool ParseSceneMaterialModeName(const std::string& text, SceneMaterialMode& out) {
    if (text == "Baked" || text == "烘焙") {
        out = SceneMaterialMode::Baked;
        return true;
    }
    if (text == "Realtime" || text == "实时计算") {
        out = SceneMaterialMode::Realtime;
        return true;
    }
    return false;
}

} // namespace intro
