#include "player.h"

#include "common.h"
#include "draw.h"
#include "font.h"
#include "log.h"
#include "platform.h"
#include "scene.h"
#include "scripting.h"
#include "theme.h"
#include "vk_context.h"
#include "vk_renderer.h"

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace intro {
namespace {

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Small vector helpers (local to the player's software rasteriser)
// ---------------------------------------------------------------------------

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize(const Vec3& v) {
    const float length = std::sqrt(Dot(v, v));
    return length > 1.0e-12f ? Scale(v, 1.0f / length) : Vec3{};
}

uint8_t Channel(float value) {
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// A pleasant, stable colour per object id so shapes are easy to tell apart.
Color ObjectColor(int id) {
    const float hue = std::fmod(0.07f + 0.61803398875f * static_cast<float>(id), 1.0f);
    const float s = 0.48f;
    const float v = 0.92f;
    const float h6 = hue * 6.0f;
    const int sector = static_cast<int>(std::floor(h6)) % 6;
    const float f = h6 - std::floor(h6);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    float r = v, g = v, b = v;
    switch (sector) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return {Channel(r), Channel(g), Channel(b), 255};
}

// ---------------------------------------------------------------------------
// Software rasteriser: perspective / orthographic camera, near-plane clip,
// z-buffer and flat two-sided lambert shading.
// ---------------------------------------------------------------------------

struct RenderCamera {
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

bool BuildCamera(const SceneDocument& doc, RenderCamera& out) {
    const int cameraId = doc.DefaultCameraId();
    if (cameraId < 0) {
        return false;
    }
    const SceneObject* object = doc.FindObject(cameraId);
    if (!object || !object->camera.has_value()) {
        return false;
    }
    const SceneCamera& camera = *object->camera;
    const Mat4 world = doc.WorldMatrix(cameraId);
    const Vec3 rawRight{world.m[0][0], world.m[1][0], world.m[2][0]};
    const Vec3 rawUp{world.m[0][1], world.m[1][1], world.m[2][1]};
    const Vec3 rawBack{world.m[0][2], world.m[1][2], world.m[2][2]};
    Vec3 forward = Normalize(Scale(rawBack, -1.0f));
    if (Dot(forward, forward) < 0.5f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = Normalize(Sub(rawRight, Scale(forward, Dot(rawRight, forward))));
    if (Dot(right, right) < 0.5f) {
        right = Normalize(Cross(forward, rawUp));
    }
    if (Dot(right, right) < 0.5f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = Normalize(Cross(right, forward));
    if (Dot(up, up) < 0.5f) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    out = RenderCamera{};
    out.eye = {world.m[0][3], world.m[1][3], world.m[2][3]};
    out.right = right;
    out.up = up;
    out.forward = forward;
    out.perspective = camera.projection != SceneCameraProjection::Orthographic;
    const float fov = std::clamp(finiteOr(camera.fieldOfView, 60.0f), 1.0f, 179.0f);
    out.tanHalfFov = std::max(1.0e-4f, std::tan(fov * 0.5f * kPi / 180.0f));
    out.orthoSize = std::max(finiteOr(camera.orthographicSize, 5.0f), 1.0e-4f);
    out.nearPlane = std::max(finiteOr(camera.nearClipPlane, 0.05f), 1.0e-4f);
    out.farPlane = std::max(finiteOr(camera.farClipPlane, 1000.0f), out.nearPlane + 1.0e-4f);
    out.background = {finiteOr(camera.backgroundColor.x, 0.19215687f),
                      finiteOr(camera.backgroundColor.y, 0.30196078f),
                      finiteOr(camera.backgroundColor.z, 0.47450980f)};
    return true;
}

Vec3 WorldPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

Vec3 ToCamera(const RenderCamera& camera, const Vec3& world) {
    const Vec3 rel = Sub(world, camera.eye);
    return {Dot(rel, camera.right), Dot(rel, camera.up), Dot(rel, camera.forward)};
}

// Clips a camera-space triangle against z >= near. Returns the number of
// vertices (3 or 4).
int ClipNear(const Vec3 in[3], float nearPlane, Vec3 out[4]) {
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        const Vec3& current = in[i];
        const Vec3& next = in[(i + 1) % 3];
        const bool currentInside = current.z >= nearPlane;
        const bool nextInside = next.z >= nearPlane;
        if (currentInside) {
            out[count++] = current;
        }
        if (currentInside != nextInside) {
            const float delta = next.z - current.z;
            const float t = std::fabs(delta) > 1.0e-12f ? (nearPlane - current.z) / delta : 0.0f;
            out[count++] = {current.x + (next.x - current.x) * t,
                            current.y + (next.y - current.y) * t, nearPlane};
        }
    }
    return count;
}

void RasterizeTriangle(const Vec3 camPos[3], Color color, const RenderCamera& camera, int width,
                       int height, Color* pixels, float* depth) {
    const float halfW = static_cast<float>(width) * 0.5f;
    const float halfH = static_cast<float>(height) * 0.5f;
    const float focal = halfH / camera.tanHalfFov;
    const float orthoScale = halfH / camera.orthoSize;
    float sx[3];
    float sy[3];
    for (int i = 0; i < 3; ++i) {
        if (camera.perspective) {
            const float inv = 1.0f / camPos[i].z;
            sx[i] = halfW + camPos[i].x * inv * focal;
            sy[i] = halfH - camPos[i].y * inv * focal;
        } else {
            sx[i] = halfW + camPos[i].x * orthoScale;
            sy[i] = halfH - camPos[i].y * orthoScale;
        }
    }
    const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (!(std::fabs(area) > 1.0e-7f)) {
        return;
    }
    const float minXf = std::min({sx[0], sx[1], sx[2]});
    const float maxXf = std::max({sx[0], sx[1], sx[2]});
    const float minYf = std::min({sy[0], sy[1], sy[2]});
    const float maxYf = std::max({sy[0], sy[1], sy[2]});
    const int minX = std::max(0, static_cast<int>(std::floor(minXf)));
    const int maxX = std::min(width - 1, static_cast<int>(std::ceil(maxXf)));
    const int minY = std::max(0, static_cast<int>(std::floor(minYf)));
    const int maxY = std::min(height - 1, static_cast<int>(std::ceil(maxYf)));
    if (minX > maxX || minY > maxY) {
        return;
    }
    const float invArea = 1.0f / area;
    const float z0 = camPos[0].z;
    const float z1 = camPos[1].z;
    const float z2 = camPos[2].z;
    for (int y = minY; y <= maxY; ++y) {
        const float py = static_cast<float>(y) + 0.5f;
        for (int x = minX; x <= maxX; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float w0 =
                ((sx[1] - px) * (sy[2] - py) - (sy[1] - py) * (sx[2] - px)) * invArea;
            if (w0 < -1.0e-5f) {
                continue;
            }
            const float w1 =
                ((sx[2] - px) * (sy[0] - py) - (sy[2] - py) * (sx[0] - px)) * invArea;
            if (w1 < -1.0e-5f) {
                continue;
            }
            const float w2 = 1.0f - w0 - w1;
            if (w2 < -1.0e-5f) {
                continue;
            }
            float z = 0.0f;
            if (camera.perspective) {
                const float invZ = w0 / z0 + w1 / z1 + w2 / z2;
                if (!(invZ > 1.0e-12f)) {
                    continue;
                }
                z = 1.0f / invZ;
            } else {
                z = w0 * z0 + w1 * z1 + w2 * z2;
            }
            if (z < camera.nearPlane || z > camera.farPlane) {
                continue;
            }
            const size_t index = static_cast<size_t>(y) * static_cast<size_t>(width) +
                                 static_cast<size_t>(x);
            if (z < depth[index]) {
                depth[index] = z;
                pixels[index] = color;
            }
        }
    }
}

void RenderScene(const SceneDocument& doc, const RenderCamera& camera, int width, int height,
                 std::vector<Color>& pixels, std::vector<float>& depth) {
    pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    depth.assign(pixels.size(), std::numeric_limits<float>::infinity());
    const Color background{Channel(camera.background.x), Channel(camera.background.y),
                           Channel(camera.background.z), 255};
    std::fill(pixels.begin(), pixels.end(), background);

    // Directional key light fixed relative to the camera: above-left behind
    // the viewer, so faces facing the camera are always readable.
    const Vec3 lightDir =
        Normalize(Add(Add(Scale(camera.right, -0.45f), Scale(camera.up, 0.70f)),
                      Scale(camera.forward, -0.55f)));

    for (const SceneObject& object : doc.Objects()) {
        if (!object.mesh.has_value() || !SceneObjectHasEnabledMeshRenderer(object)) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        if (mesh.vertices.empty() || mesh.polygons.empty()) {
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        std::vector<Vec3> worldVerts;
        worldVerts.reserve(mesh.vertices.size());
        for (const Vec3& vertex : mesh.vertices) {
            worldVerts.push_back(WorldPoint(world, vertex));
        }
        const std::vector<uint32_t> triangles = SceneMeshTriangles(mesh);
        if (triangles.empty()) {
            continue;
        }
        const Color base = ObjectColor(object.id);
        for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
            const uint32_t ia = triangles[t];
            const uint32_t ib = triangles[t + 1];
            const uint32_t ic = triangles[t + 2];
            if (ia >= worldVerts.size() || ib >= worldVerts.size() || ic >= worldVerts.size()) {
                continue;
            }
            const Vec3& wa = worldVerts[ia];
            const Vec3& wb = worldVerts[ib];
            const Vec3& wc = worldVerts[ic];
            Vec3 normal = Normalize(Cross(Sub(wb, wa), Sub(wc, wa)));
            if (Dot(normal, normal) < 0.5f) {
                continue;
            }
            const Vec3 centroid = Scale(Add(Add(wa, wb), wc), 1.0f / 3.0f);
            if (Dot(normal, Sub(camera.eye, centroid)) < 0.0f) {
                normal = Scale(normal, -1.0f);
            }
            const float lambert = std::max(0.0f, Dot(normal, lightDir));
            const float shade = 0.36f + 0.64f * lambert;
            const Color shaded{Channel(static_cast<float>(base.r) / 255.0f * shade),
                               Channel(static_cast<float>(base.g) / 255.0f * shade),
                               Channel(static_cast<float>(base.b) / 255.0f * shade), 255};

            Vec3 camTri[3] = {ToCamera(camera, wa), ToCamera(camera, wb), ToCamera(camera, wc)};
            if (camTri[0].z < camera.nearPlane && camTri[1].z < camera.nearPlane &&
                camTri[2].z < camera.nearPlane) {
                continue;
            }
            Vec3 clipped[4];
            int count = ClipNear(camTri, camera.nearPlane, clipped);
            if (count < 3) {
                continue;
            }
            for (int i = 1; i + 1 < count; ++i) {
                const Vec3 tri[3] = {clipped[0], clipped[i], clipped[i + 1]};
                RasterizeTriangle(tri, shaded, camera, width, height, pixels.data(),
                                  depth.data());
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Project / scene resolution
// ---------------------------------------------------------------------------

bool IsSceneFile(const std::filesystem::path& path) {
    return ContainsCaseInsensitive(platform::PathToUtf8(path.extension()), ".iscene");
}

std::filesystem::path ResolveDefaultScene(const std::filesystem::path& projectRoot) {
    const std::filesystem::path metadataPath = projectRoot / L"project.intro";
    std::error_code ec;
    std::ifstream input(metadataPath, std::ios::binary);
    if (input) {
        try {
            const json metadata = json::parse(input);
            if (metadata.is_object() && metadata.contains("defaultScene") &&
                metadata["defaultScene"].is_string()) {
                std::filesystem::path stored =
                    platform::PathFromUtf8(metadata["defaultScene"].get<std::string>());
                if (stored.is_relative()) {
                    stored = projectRoot / stored;
                }
                stored = stored.lexically_normal();
                if (IsSceneFile(stored) && std::filesystem::is_regular_file(stored, ec)) {
                    return stored;
                }
            }
        } catch (...) {
        }
    }
    const std::filesystem::path fallback =
        projectRoot / L"Assets" / L"Scenes" / L"Main.iscene";
    if (std::filesystem::is_regular_file(fallback, ec)) {
        return fallback;
    }
    // Fall back to the first .iscene file found anywhere inside the project.
    std::filesystem::path first;
    std::filesystem::recursive_directory_iterator it(
        projectRoot, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    if (!ec) {
        while (it != end) {
            std::error_code entryEc;
            if (it->is_regular_file(entryEc) && IsSceneFile(it->path())) {
                const std::filesystem::path candidate = it->path().lexically_normal();
                if (first.empty() || platform::PathToUtf8(candidate) <
                                         platform::PathToUtf8(first)) {
                    first = candidate;
                }
            }
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    return first;
}

// ---------------------------------------------------------------------------
// Script runtime instances
// ---------------------------------------------------------------------------

GLFWwindow* g_playerWindow = nullptr;

bool PlayerGetKey(int key) {
    if (!g_playerWindow || key < 0) {
        return false;
    }
    const int state = glfwGetKey(g_playerWindow, key);
    return state == GLFW_PRESS || state == GLFW_REPEAT;
}

struct RuntimeInstance {
    int objectId = -1;
    int scriptIndex = -1;
    int classIndex = -1;
    std::string className;
    IE::Component* component = nullptr;
    IE::Transform transform;
    bool started = false;
};

IE::Vector3 ToIeVector(const Vec3& v) { return IE::Vector3{v.x, v.y, v.z}; }

} // namespace

int RunPlayer(const std::filesystem::path& projectRootIn, bool hiddenWindow, int maxFrames,
              const std::filesystem::path& capturePath) {
    namespace fs = std::filesystem;
    const fs::path projectRoot = fs::absolute(projectRootIn).lexically_normal();
    const fs::path buildDir = ScriptBuildDir(projectRoot);
    std::error_code ec;
    fs::create_directories(buildDir, ec);
    const fs::path runLogPath = buildDir / L"run.log";
    std::ofstream runLog(runLogPath, std::ios::binary | std::ios::trunc);
    const auto logLine = [&](const std::string& line) {
        if (runLog) {
            runLog << line << '\n';
            runLog.flush();
        }
        LogInfo("Player: %s", line.c_str());
    };

    if (!fs::is_directory(projectRoot, ec)) {
        logLine("[错误] 项目目录不存在：" + platform::PathToUtf8(projectRoot));
        return 1;
    }

    const fs::path scenePath = ResolveDefaultScene(projectRoot);
    if (scenePath.empty()) {
        logLine("[错误] 项目中没有可运行的默认场景（.iscene）");
        return 2;
    }
    const std::string sceneName = platform::PathToUtf8(scenePath.filename());
    SceneDocument doc;
    if (!doc.LoadFromFile(scenePath)) {
        logLine("[错误] 默认场景加载失败：" + platform::PathToUtf8(scenePath));
        return 2;
    }
    if (doc.DefaultCameraId() < 0) {
        logLine("[错误] 场景没有默认相机，无法运行");
        return 3;
    }
    logLine("[运行] 启动场景：" + sceneName);
    if (hiddenWindow) {
        logLine("[运行] 隐藏窗口验证模式");
    }

    ScriptLibrary library;
    std::string libraryError;
    if (!library.Load(ScriptLibraryPath(projectRoot), &libraryError)) {
        logLine("[错误] " + libraryError);
        return 4;
    }
    const IE::ScriptApi* api = library.Api();
    logLine("[运行] 已加载脚本库：" + std::to_string(api->GetClassCount ? api->GetClassCount() : 0) +
            " 个组件类");

    std::vector<std::unique_ptr<RuntimeInstance>> runtime;
    for (const SceneObject& object : doc.Objects()) {
        for (size_t s = 0; s < object.scripts.size(); ++s) {
            const SceneScriptInstance& script = object.scripts[s];
            if (script.path.empty() || script.className.empty()) {
                continue;
            }
            const int classIndex = library.FindClass(script.className);
            if (classIndex < 0) {
                logLine("[警告] 未找到脚本组件类 " + script.className + "（" + script.path + "）");
                continue;
            }
            IE::Component* component = api->Create ? api->Create(classIndex) : nullptr;
            if (!component) {
                logLine("[警告] 无法创建脚本组件 " + script.className);
                continue;
            }
            auto instance = std::make_unique<RuntimeInstance>();
            instance->objectId = object.id;
            instance->scriptIndex = static_cast<int>(s);
            instance->classIndex = classIndex;
            instance->className = script.className;
            instance->component = component;
            instance->transform.position = ToIeVector(object.transform.position);
            instance->transform.rotation = ToIeVector(object.transform.rotation);
            instance->transform.scale = ToIeVector(object.transform.scale);
            if (api->AttachTransform) {
                api->AttachTransform(component, &instance->transform);
            }
            // Push the inspector's field values (including user edits) into
            // the freshly created component before Start / Update run.
            const int fieldCount = api->GetFieldCount ? api->GetFieldCount(classIndex) : 0;
            for (int f = 0; f < fieldCount; ++f) {
                const char* fieldName = api->GetFieldName ? api->GetFieldName(classIndex, f)
                                                          : nullptr;
                if (!fieldName) {
                    continue;
                }
                for (const SceneScriptField& field : script.fields) {
                    if (field.name != fieldName) {
                        continue;
                    }
                    const double values[3] = {static_cast<double>(field.value[0]),
                                              static_cast<double>(field.value[1]),
                                              static_cast<double>(field.value[2])};
                    if (api->SetFieldValue) {
                        api->SetFieldValue(classIndex, component, f, values);
                    }
                    break;
                }
            }
            logLine("[运行] 挂载组件：" + script.className + " → " + object.name);
            runtime.push_back(std::move(instance));
        }
    }

    int exitCode = 0;
    const auto destroyRuntime = [&]() {
        if (!api) {
            return;
        }
        for (auto it = runtime.rbegin(); it != runtime.rend(); ++it) {
            RuntimeInstance& instance = **it;
            if (!instance.component) {
                continue;
            }
            try {
                if (api->CallDestroy) {
                    api->CallDestroy(instance.component);
                }
            } catch (...) {
            }
            try {
                if (api->Destroy) {
                    api->Destroy(instance.classIndex, instance.component);
                }
            } catch (...) {
            }
            instance.component = nullptr;
        }
    };

    // ---- Window + Vulkan UI renderer ------------------------------------
    if (!glfwInit()) {
        logLine("[错误] 无法初始化 GLFW");
        destroyRuntime();
        library.Unload();
        return 5;
    }
    g_playerWindow = nullptr;

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    float monitorScaleX = 1.0f;
    float monitorScaleY = 1.0f;
    if (monitor) {
        glfwGetMonitorContentScale(monitor, &monitorScaleX, &monitorScaleY);
    }
    const float monitorScale = std::max(1.0f, std::max(monitorScaleX, monitorScaleY));
    int workX = 0;
    int workY = 0;
    int workWidth = 1280;
    int workHeight = 800;
    if (monitor) {
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    }
    int windowWidth = std::min(static_cast<int>(std::lround(1280.0f * monitorScale)),
                               std::max(400, workWidth - 80));
    int windowHeight = std::min(static_cast<int>(std::lround(800.0f * monitorScale)),
                                std::max(300, workHeight - 80));

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    const std::wstring wideTitle = L"Intro Engine 运行 — " + projectRoot.filename().wstring();
    GLFWwindow* window = glfwCreateWindow(windowWidth, windowHeight,
                                          platform::WideToUtf8(wideTitle).c_str(), nullptr,
                                          nullptr);
    if (!window) {
        logLine("[错误] 无法创建运行窗口");
        glfwTerminate();
        destroyRuntime();
        library.Unload();
        return 5;
    }
    g_playerWindow = window;
    glfwSetWindowPos(window, workX + (workWidth - windowWidth) / 2,
                     workY + (workHeight - windowHeight) / 2);
    {
        const std::vector<uint8_t> iconPixels = platform::MakeAppIconRGBA(64);
        GLFWimage image{};
        image.width = 64;
        image.height = 64;
        image.pixels = const_cast<unsigned char*>(iconPixels.data());
        glfwSetWindowIcon(window, 1, &image);
    }

    auto shutdown = [&](int code, const std::string& error) -> int {
        if (!error.empty()) {
            logLine(error);
        }
        destroyRuntime();
        library.Unload();
        g_playerWindow = nullptr;
        glfwDestroyWindow(window);
        glfwTerminate();
        return code;
    };

    FontAtlas fonts;
    if (!fonts.Load()) {
        return shutdown(6, "[错误] 无法加载运行窗口字体");
    }
    auto vulkan = std::make_unique<VulkanContext>();
    if (!vulkan->Initialize(window, false)) {
        return shutdown(6, "[错误] 运行窗口 Vulkan 初始化失败");
    }
    auto renderer = std::make_unique<UiRenderer>(*vulkan);
    if (!renderer->InitializeWindow(window)) {
        renderer.reset();
        vulkan->Shutdown();
        return shutdown(6, "[错误] 运行窗口渲染器初始化失败");
    }
    const Theme theme = MakeTheme(true);
    DrawList drawList;

    if (api->InitRuntime) {
        api->InitRuntime(&PlayerGetKey);
    }
    api->SetDeltaTime(0.0f);
    if (!hiddenWindow) {
        glfwShowWindow(window);
    }

    std::vector<Color> pixels;
    std::vector<float> depth;
    double lastTime = glfwGetTime();
    double fpsStart = lastTime;
    int fpsFrames = 0;
    float fps = 0.0f;
    bool runtimeError = false;
    bool captureWritten = false;

    int frameCount = 0;
    while (!glfwWindowShouldClose(window) && (maxFrames <= 0 || frameCount < maxFrames)) {
        ++frameCount;
        glfwPollEvents();
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            break;
        }
        const double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;
        if (!(dt > 0.0f)) {
            dt = 0.0f;
        }
        if (dt > 0.1f) {
            dt = 0.1f;
        }

        int fbWidth = 0;
        int fbHeight = 0;
        glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
        if (fbWidth <= 0 || fbHeight <= 0) {
            glfwWaitEventsTimeout(0.016);
            continue;
        }

        // ---- Tick script components ------------------------------------
        api->SetDeltaTime(dt);
        for (auto& pointer : runtime) {
            RuntimeInstance& instance = *pointer;
            if (!instance.component) {
                continue;
            }
            try {
                if (!instance.started) {
                    instance.started = true;
                    if (api->CallStart) {
                        api->CallStart(instance.component);
                    }
                }
                if (api->CallUpdate) {
                    api->CallUpdate(instance.component);
                }
            } catch (const std::exception& ex) {
                logLine("[错误] 脚本 " + instance.className + " 运行时异常：" + ex.what());
                runtimeError = true;
                break;
            } catch (...) {
                logLine("[错误] 脚本 " + instance.className + " 抛出未知异常");
                runtimeError = true;
                break;
            }
            SceneObject* object = doc.FindObject(instance.objectId);
            if (object) {
                object->transform.position = {instance.transform.position.x,
                                              instance.transform.position.y,
                                              instance.transform.position.z};
                object->transform.rotation = {instance.transform.rotation.x,
                                              instance.transform.rotation.y,
                                              instance.transform.rotation.z};
                object->transform.scale = {instance.transform.scale.x,
                                           instance.transform.scale.y,
                                           instance.transform.scale.z};
            }
        }
        if (runtimeError) {
            exitCode = 7;
            break;
        }

        // ---- Render the scene through the default camera ---------------
        int renderWidth = std::min(fbWidth, 1280);
        int renderHeight = std::max(1, static_cast<int>(std::lround(
                                            static_cast<double>(fbHeight) * renderWidth / fbWidth)));
        if (renderHeight > 800) {
            renderWidth = std::max(
                1, static_cast<int>(std::lround(static_cast<double>(renderWidth) * 800 /
                                                renderHeight)));
            renderHeight = 800;
        }
        RenderCamera camera;
        if (!BuildCamera(doc, camera)) {
            camera = RenderCamera{};
        }
        RenderScene(doc, camera, renderWidth, renderHeight, pixels, depth);
        if (!capturePath.empty() && !captureWritten &&
            (maxFrames <= 0 || frameCount == maxFrames)) {
            captureWritten = true;
            std::error_code captureEc;
            const std::filesystem::path parent = capturePath.parent_path();
            if (!parent.empty()) {
                std::filesystem::create_directories(parent, captureEc);
            }
            const std::string captureUtf8 = platform::PathToUtf8(capturePath);
            if (stbi_write_png(captureUtf8.c_str(), renderWidth, renderHeight, 4,
                               pixels.data(), renderWidth * 4) == 0) {
                logLine("[警告] 无法写入运行截图：" + captureUtf8);
            } else {
                logLine("[运行] 已写入运行截图：" + captureUtf8);
            }
        }

        float scaleX = 1.0f;
        float scaleY = 1.0f;
        glfwGetWindowContentScale(window, &scaleX, &scaleY);
        const float scale = std::max(1.0f, std::max(scaleX, scaleY));

        fpsFrames += 1;
        const double fpsElapsed = now - fpsStart;
        if (fpsElapsed >= 0.5) {
            fps = static_cast<float>(static_cast<double>(fpsFrames) / fpsElapsed);
            fpsFrames = 0;
            fpsStart = now;
        }

        drawList.Clear();
        drawList.AddImage({0.0f, 0.0f, static_cast<float>(fbWidth),
                           static_cast<float>(fbHeight)},
                          static_cast<uint32_t>(renderWidth),
                          static_cast<uint32_t>(renderHeight), pixels.data());

        char overlay[256]{};
        std::snprintf(overlay, sizeof(overlay), "运行中  ·  %s  ·  Esc 退出  ·  %.0f FPS",
                      sceneName.c_str(), static_cast<double>(fps));
        const int textPx = std::max(11, static_cast<int>(std::lround(14.0f * scale)));
        const float textX = 14.0f * scale;
        const float baseline = 10.0f * scale + fonts.Ascent(FontAtlas::kFaceRegular, textPx);
        drawList.AddText(fonts, textX + 1.2f * scale, baseline + 1.2f * scale, overlay,
                         FontAtlas::kFaceRegular, textPx, Color{0, 0, 0, 150});
        drawList.AddText(fonts, textX, baseline, overlay, FontAtlas::kFaceRegular, textPx,
                         Color{255, 255, 255, 235});

        if (!renderer->RenderWindow(drawList, fonts, theme.editorBg)) {
            // A transient out-of-date swapchain (resize) is retried next frame.
            glfwWaitEventsTimeout(0.016);
        }
    }

    destroyRuntime();
    library.Unload();
    renderer.reset();
    vulkan->Shutdown();
    vulkan.reset();
    g_playerWindow = nullptr;
    glfwDestroyWindow(window);
    glfwTerminate();

    logLine("[运行] 运行窗口已关闭（" + std::to_string(frameCount) + " 帧）");
    if (runLog) {
        runLog.close();
    }
    return exitCode;
}

} // namespace intro
