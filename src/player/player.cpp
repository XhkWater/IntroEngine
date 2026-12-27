#include "player/player.h"

#include "core/common.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/gpu/gpu_scene_renderer.h"
#include "core/log.h"
#include "core/platform.h"
#include "scene/scene.h"
#include "script/scripting.h"
#include "render/theme.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace intro {
namespace {

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// GPU scene camera
// ---------------------------------------------------------------------------

Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale3(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize3(const Vec3& v) {
    const float length = std::sqrt(Dot3(v, v));
    return length > 1.0e-12f ? Scale3(v, 1.0f / length) : Vec3{};
}

bool BuildGpuCamera(const SceneDocument& doc, GpuSceneCamera& out) {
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
    Vec3 forward = Normalize3(Scale3(rawBack, -1.0f));
    if (Dot3(forward, forward) < 0.5f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = Normalize3(Sub3(rawRight, Scale3(forward, Dot3(rawRight, forward))));
    if (Dot3(right, right) < 0.5f) {
        right = Normalize3(Cross3(forward, rawUp));
    }
    if (Dot3(right, right) < 0.5f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = Normalize3(Cross3(right, forward));
    if (Dot3(up, up) < 0.5f) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    out = GpuSceneCamera{};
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
bool g_playerVirtualMouse = false;
float g_playerVirtualMouseX = 0.0f;
float g_playerVirtualMouseY = 0.0f;
std::function<void(const std::string&)> g_playerLogLine;

bool PlayerGetKey(int key) {
    if (!g_playerWindow || key < 0) {
        return false;
    }
    const int state = glfwGetKey(g_playerWindow, key);
    return state == GLFW_PRESS || state == GLFW_REPEAT;
}

void PlayerDebugLog(int level, const char* message) {
    const char* text = message != nullptr ? message : "";
    std::string line;
    if (level == 0) {
        line = "[信息] [脚本] " + std::string(text);
    } else if (level == 1) {
        line = "[警告] [脚本] " + std::string(text);
    } else if (level == 2) {
        line = "[错误] [脚本] " + std::string(text);
    } else {
        return;
    }
    if (g_playerLogLine) {
        g_playerLogLine(line);
    } else if (level == 1) {
        LogWarn("%s", line.c_str());
    } else if (level == 2) {
        LogError("%s", line.c_str());
    } else {
        LogInfo("%s", line.c_str());
    }
}

bool PlayerGetMousePosition(float* x, float* y) {
    if (x == nullptr || y == nullptr) {
        return false;
    }
    if (g_playerVirtualMouse) {
        *x = g_playerVirtualMouseX;
        *y = g_playerVirtualMouseY;
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    double cursorX = 0.0;
    double cursorY = 0.0;
    glfwGetCursorPos(g_playerWindow, &cursorX, &cursorY);
    *x = static_cast<float>(cursorX);
    *y = static_cast<float>(cursorY);
    return true;
}

bool PlayerSetMousePosition(float x, float y) {
    if (!std::isfinite(x) || !std::isfinite(y)) {
        return false;
    }
    if (g_playerVirtualMouse) {
        g_playerVirtualMouseX = x;
        g_playerVirtualMouseY = y;
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwSetCursorPos(g_playerWindow, static_cast<double>(x), static_cast<double>(y));
    return true;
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

std::vector<std::unique_ptr<RuntimeInstance>>* g_componentRuntime = nullptr;

RuntimeInstance* FindRuntimeInstance(IE::Component* component) {
    if (g_componentRuntime == nullptr || component == nullptr) {
        return nullptr;
    }
    for (auto& instance : *g_componentRuntime) {
        if (instance->component == component) {
            return instance.get();
        }
    }
    return nullptr;
}

// Host side of IE::Component::GetComponent<T> / GetComponents<T>. The script
// library owns the class list; the host only knows each instance's runtime
// class name and its scene object, which is enough to answer both queries.
IE::Component* PlayerFindComponent(IE::Component* source, const char* typeName) {
    RuntimeInstance* self = FindRuntimeInstance(source);
    if (self == nullptr || typeName == nullptr || g_componentRuntime == nullptr) {
        return nullptr;
    }
    for (auto& instance : *g_componentRuntime) {
        if (instance->objectId == self->objectId && instance->className == typeName) {
            return instance->component;
        }
    }
    return nullptr;
}

int PlayerFindComponents(IE::Component* source, const char* typeName,
                         IE::Component** out, int capacity) {
    RuntimeInstance* self = FindRuntimeInstance(source);
    if (self == nullptr || g_componentRuntime == nullptr) {
        return 0;
    }
    int count = 0;
    for (auto& instance : *g_componentRuntime) {
        if (instance->objectId != self->objectId) {
            continue;
        }
        if (typeName != nullptr && instance->className != typeName) {
            continue;
        }
        if (out != nullptr && count < capacity) {
            out[count] = instance->component;
        }
        ++count;
    }
    if (out == nullptr) {
        return count;
    }
    return count < capacity ? count : capacity;
}

IE::Vector3 ToIeVector(const Vec3& v) { return IE::Vector3{v.x, v.y, v.z}; }

} // namespace

int RunPlayer(const std::filesystem::path& projectRootIn, bool hiddenWindow, int maxFrames,
              const std::filesystem::path& capturePath, bool enableValidation) {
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
                const int fieldType = api->GetFieldType ? api->GetFieldType(classIndex, f) : 0;
                for (const SceneScriptField& field : script.fields) {
                    if (field.name != fieldName) {
                        continue;
                    }
                    if (fieldType == static_cast<int>(ScriptFieldType::String)) {
                        if (api->SetFieldString) {
                            api->SetFieldString(classIndex, component, f, field.text.c_str());
                        }
                    } else {
                        const double values[4] = {static_cast<double>(field.value[0]),
                                                  static_cast<double>(field.value[1]),
                                                  static_cast<double>(field.value[2]),
                                                  static_cast<double>(field.value[3])};
                        if (api->SetFieldValue) {
                            api->SetFieldValue(classIndex, component, f, values);
                        }
                    }
                    break;
                }
            }
            logLine("[运行] 挂载组件：" + script.className + " → " + object.name);
            runtime.push_back(std::move(instance));
        }
    }
    g_componentRuntime = &runtime;
    if (api->InitComponentLookup) {
        api->InitComponentLookup(&PlayerFindComponent, &PlayerFindComponents);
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
        g_componentRuntime = nullptr;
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
        g_playerLogLine = nullptr;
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
    if (!vulkan->Initialize(window, enableValidation)) {
        return shutdown(6, "[错误] 运行窗口 Vulkan 初始化失败");
    }
    auto renderer = std::make_unique<UiRenderer>(*vulkan);
    if (!renderer->InitializeWindow(window)) {
        renderer.reset();
        vulkan->Shutdown();
        return shutdown(6, "[错误] 运行窗口渲染器初始化失败");
    }
    auto gpuScene = std::make_unique<GpuSceneRenderer>(*vulkan);
    if (!gpuScene->Initialize()) {
        gpuScene.reset();
        renderer.reset();
        vulkan->Shutdown();
        return shutdown(6, "[错误] GPU 场景渲染器初始化失败");
    }
    const Theme theme = MakeTheme(true);
    DrawList drawList;

    if (api->InitRuntime) {
        api->InitRuntime(&PlayerGetKey);
    }
    g_playerLogLine = logLine;
    g_playerVirtualMouse = hiddenWindow;
    g_playerVirtualMouseX = 0.0f;
    g_playerVirtualMouseY = 0.0f;
    if (api->InitDebug) {
        api->InitDebug(&PlayerDebugLog);
    }
    if (api->InitMouse) {
        api->InitMouse(&PlayerGetMousePosition, &PlayerSetMousePosition);
    }
    api->SetDeltaTime(0.0f);
    if (!hiddenWindow) {
        glfwShowWindow(window);
    }

    double lastTime = glfwGetTime();
    double fpsStart = lastTime;
    int fpsFrames = 0;
    float fps = 0.0f;
    bool runtimeError = false;
    bool captureWritten = false;
    bool presentRetryLogged = false;

    int presentedFrames = 0;
    while (!glfwWindowShouldClose(window) &&
           (maxFrames <= 0 || presentedFrames < maxFrames)) {
        glfwPollEvents();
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

        // ---- Prepare the scene for the GPU through the default camera ----
        // Material evaluation / texture uploads happen here, before the UI
        // renderer waits on or acquires a swapchain image. The scene is then
        // recorded into the same command buffer as the UI, so no host wait
        // sits between scene work and presentation.
        GpuSceneCamera camera;
        if (!BuildGpuCamera(doc, camera)) {
            camera = GpuSceneCamera{};
        }
        if (!gpuScene->PrepareFrame(doc, camera, projectRoot, static_cast<uint32_t>(fbWidth),
                                    static_cast<uint32_t>(fbHeight))) {
            logLine("[错误] GPU 场景准备失败");
            exitCode = 8;
            break;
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

        char overlay[256]{};
        std::snprintf(overlay, sizeof(overlay), "运行中  ·  %s  ·  %.0f FPS",
                      sceneName.c_str(), static_cast<double>(fps));
        const int textPx = std::max(11, static_cast<int>(std::lround(14.0f * scale)));
        const float textX = 14.0f * scale;
        const float baseline = 10.0f * scale + fonts.Ascent(FontAtlas::kFaceRegular, textPx);
        drawList.AddText(fonts, textX + 1.2f * scale, baseline + 1.2f * scale, overlay,
                         FontAtlas::kFaceRegular, textPx, Color{0, 0, 0, 150});
        drawList.AddText(fonts, textX, baseline, overlay, FontAtlas::kFaceRegular, textPx,
                         Color{255, 255, 255, 235});

        bool sceneRecorded = false;
        uint32_t sceneFrameIndex = 0;
        const bool presented = renderer->RenderWindow(
            drawList, fonts, theme.editorBg, VK_NULL_HANDLE,
            [&](VkCommandBuffer commandBuffer, uint32_t frameIndex, VkImageView* backgroundView) {
                sceneFrameIndex = frameIndex;
                sceneRecorded =
                    gpuScene->RecordFrame(commandBuffer, frameIndex, backgroundView);
                return sceneRecorded;
            });
        if (!presented) {
            if (renderer->DeviceLost()) {
                logLine("[错误] 运行窗口图形设备已丢失，无法继续渲染");
                exitCode = 9;
                break;
            }
            // A transient out-of-date swapchain (resize) is retried next frame.
            if (!presentRetryLogged) {
                presentRetryLogged = true;
                logLine("[警告] 运行窗口呈现暂不可用，正在重试");
            }
            // Do not spin if presentation is waiting on an occluded/minimized
            // surface. Polling here also keeps the window responsive.
            glfwWaitEventsTimeout(0.001);
            continue;
        }
        if (!sceneRecorded) {
            logLine("[错误] GPU 场景录制失败");
            exitCode = 8;
            break;
        }
        ++presentedFrames;
        if (!capturePath.empty() && !captureWritten &&
            (maxFrames <= 0 || presentedFrames == maxFrames)) {
            captureWritten = true;
            std::error_code captureEc;
            const std::filesystem::path parent = capturePath.parent_path();
            if (!parent.empty()) {
                std::filesystem::create_directories(parent, captureEc);
            }
            const std::string captureUtf8 = platform::PathToUtf8(capturePath);
            std::string captureError;
            if (!gpuScene->CapturePng(sceneFrameIndex, capturePath, &captureError)) {
                logLine("[警告] " + captureError);
            } else {
                logLine("[运行] 已写入运行截图：" + captureUtf8);
            }
        }
    }

    destroyRuntime();
    library.Unload();
    gpuScene.reset();
    renderer.reset();
    vulkan->Shutdown();
    vulkan.reset();
    g_playerWindow = nullptr;
    glfwDestroyWindow(window);
    glfwTerminate();

    logLine("[运行] 运行窗口已关闭（" + std::to_string(presentedFrames) + " 帧）");
    if (runLog) {
        runLog.close();
    }
    return exitCode;
}

} // namespace intro
