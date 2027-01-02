#include "player/player.h"

#include "core/common.h"
#include "net/net_transport.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/gpu/gpu_scene_renderer.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "player/mp4_writer.h"
#include "project/project_scene_list.h"
#include "project/project_store.h"
#include "plugin/plugin_manager.h"
#include "scene/scene.h"
#include "physics/physics_world.h"
#include "script/scripting.h"
#include "render/theme.h"
#include "render/ui_widgets.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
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

// FixedUpdate interval from project.intro ("fixedTimestep", seconds). Older
// projects without the key use the default 0.02 s.
float ReadProjectFixedInterval(const std::filesystem::path& projectRoot) {
    constexpr float kDefaultInterval = 0.02f;
    const std::filesystem::path metadataPath = projectRoot / L"project.intro";
    std::error_code ec;
    std::ifstream input(metadataPath, std::ios::binary);
    if (!input) {
        return kDefaultInterval;
    }
    try {
        const json metadata = json::parse(input);
        if (metadata.is_object() && metadata.contains("fixedTimestep") &&
            metadata["fixedTimestep"].is_number()) {
            const double value = metadata["fixedTimestep"].get<double>();
            if (std::isfinite(value) && value > 0.0) {
                return static_cast<float>(std::clamp(value, 0.001, 10.0));
            }
        }
    } catch (...) {
    }
    return kDefaultInterval;
}

// Offline render settings from project.intro ("renderFps" / "renderEndFrame").
int ReadProjectRenderFps(const std::filesystem::path& projectRoot) {
    constexpr int kDefault = 30;
    std::ifstream input(projectRoot / L"project.intro", std::ios::binary);
    if (!input) {
        return kDefault;
    }
    try {
        const json metadata = json::parse(input);
        if (metadata.is_object() && metadata.contains("renderFps") &&
            metadata["renderFps"].is_number()) {
            const double value = metadata["renderFps"].get<double>();
            if (std::isfinite(value)) {
                return std::clamp(static_cast<int>(std::lround(value)), 1, 240);
            }
        }
    } catch (...) {
    }
    return kDefault;
}

int ReadProjectRenderEndFrame(const std::filesystem::path& projectRoot) {
    constexpr int kDefault = 300;
    std::ifstream input(projectRoot / L"project.intro", std::ios::binary);
    if (!input) {
        return kDefault;
    }
    try {
        const json metadata = json::parse(input);
        if (metadata.is_object() && metadata.contains("renderEndFrame") &&
            metadata["renderEndFrame"].is_number()) {
            const double value = metadata["renderEndFrame"].get<double>();
            if (std::isfinite(value)) {
                return std::clamp(static_cast<int>(std::lround(value)), 1, 100000);
            }
        }
    } catch (...) {
    }
    return kDefault;
}

std::filesystem::path DefaultRenderOutputPath(const std::filesystem::path& projectRoot) {
    std::string name = TrimAscii(ReadProjectName(projectRoot));
    if (name.empty()) {
        name = platform::PathToUtf8(projectRoot.filename());
    }
    for (char& c : name) {
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' ||
            c == '|' || c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
        name.pop_back();
    }
    if (name.empty()) {
        name = "render";
    }
    return projectRoot / L"build" / L"render" / platform::PathFromUtf8(name + ".mp4");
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
        line = std::string(Tr("[信息] [脚本] ")) + std::string(text);
    } else if (level == 1) {
        line = std::string(Tr("[警告] [脚本] ")) + std::string(text);
    } else if (level == 2) {
        line = std::string(Tr("[错误] [脚本] ")) + std::string(text);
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

bool g_mouseButtonHeld[8] = {};
bool g_mouseButtonPressed[8] = {};
bool g_mouseButtonReleased[8] = {};

bool PlayerGetMouseButton(int button) {
    return button >= 0 && button < 8 && g_mouseButtonHeld[button];
}

bool PlayerGetMouseButtonDown(int button) {
    return button >= 0 && button < 8 && g_mouseButtonPressed[button];
}

bool PlayerGetMouseButtonUp(int button) {
    return button >= 0 && button < 8 && g_mouseButtonReleased[button];
}

// ---------------------------------------------------------------------------
// Window script API (GLFW + desktop state, or virtual state while hidden)
// ---------------------------------------------------------------------------

struct PlayerWindowState {
    bool hidden = false;
    bool fullscreen = false;
    bool decorated = true;
    std::string title;
    int windowedX = 0;
    int windowedY = 0;
    int windowedW = 1280;
    int windowedH = 800;
    int virtualX = 0;
    int virtualY = 0;
    int virtualW = 1280;
    int virtualH = 800;
};
PlayerWindowState g_playerWindowState;

void PlayerResetWindowState(bool hidden, const std::string& title, int x, int y, int width,
                            int height) {
    g_playerWindowState = PlayerWindowState{};
    g_playerWindowState.hidden = hidden;
    g_playerWindowState.title = title;
    g_playerWindowState.windowedX = x;
    g_playerWindowState.windowedY = y;
    g_playerWindowState.windowedW = std::max(1, width);
    g_playerWindowState.windowedH = std::max(1, height);
    g_playerWindowState.virtualX = g_playerWindowState.windowedX;
    g_playerWindowState.virtualY = g_playerWindowState.windowedY;
    g_playerWindowState.virtualW = g_playerWindowState.windowedW;
    g_playerWindowState.virtualH = g_playerWindowState.windowedH;
}

bool PlayerWindowGetSize(int* width, int* height) {
    if (width == nullptr || height == nullptr) {
        return false;
    }
    if (g_playerWindowState.hidden) {
        *width = g_playerWindowState.virtualW;
        *height = g_playerWindowState.virtualH;
        return *width > 0 && *height > 0;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwGetWindowSize(g_playerWindow, width, height);
    return *width > 0 && *height > 0;
}

bool PlayerWindowGetPosition(int* x, int* y) {
    if (x == nullptr || y == nullptr) {
        return false;
    }
    if (g_playerWindowState.hidden) {
        *x = g_playerWindowState.virtualX;
        *y = g_playerWindowState.virtualY;
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwGetWindowPos(g_playerWindow, x, y);
    return true;
}

const char* PlayerWindowGetTitle() { return g_playerWindowState.title.c_str(); }

bool PlayerWindowSetTitle(const char* title) {
    if (title == nullptr) {
        return false;
    }
    g_playerWindowState.title = title;
    if (!g_playerWindowState.hidden && g_playerWindow != nullptr) {
        glfwSetWindowTitle(g_playerWindow, title);
    }
    return true;
}

bool PlayerWindowSetSize(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (g_playerWindowState.hidden) {
        g_playerWindowState.virtualW = width;
        g_playerWindowState.virtualH = height;
        if (!g_playerWindowState.fullscreen) {
            g_playerWindowState.windowedW = width;
            g_playerWindowState.windowedH = height;
        }
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwSetWindowSize(g_playerWindow, width, height);
    return true;
}

bool PlayerWindowSetPosition(int x, int y) {
    if (g_playerWindowState.hidden) {
        g_playerWindowState.virtualX = x;
        g_playerWindowState.virtualY = y;
        if (!g_playerWindowState.fullscreen) {
            g_playerWindowState.windowedX = x;
            g_playerWindowState.windowedY = y;
        }
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwSetWindowPos(g_playerWindow, x, y);
    return true;
}

bool PlayerWindowIsFullscreen() {
    if (g_playerWindowState.hidden) {
        return g_playerWindowState.fullscreen;
    }
    return g_playerWindow != nullptr && glfwGetWindowMonitor(g_playerWindow) != nullptr;
}

bool PlayerWindowSetFullscreen(bool fullscreen) {
    if (g_playerWindowState.hidden) {
        if (fullscreen == g_playerWindowState.fullscreen) {
            return true;
        }
        if (fullscreen) {
            GLFWmonitor* monitor = glfwGetPrimaryMonitor();
            const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
            g_playerWindowState.windowedX = g_playerWindowState.virtualX;
            g_playerWindowState.windowedY = g_playerWindowState.virtualY;
            g_playerWindowState.windowedW = g_playerWindowState.virtualW;
            g_playerWindowState.windowedH = g_playerWindowState.virtualH;
            g_playerWindowState.virtualX = 0;
            g_playerWindowState.virtualY = 0;
            if (mode != nullptr) {
                g_playerWindowState.virtualW = mode->width;
                g_playerWindowState.virtualH = mode->height;
            } else {
                // A hidden automation run has no real fullscreen window to
                // resize. If Windows cannot report the display mode (for
                // example while the desktop is asleep/locked), use the work
                // area, then a deterministic widescreen size.
                int workX = 0;
                int workY = 0;
                int workWidth = 0;
                int workHeight = 0;
                if (monitor != nullptr) {
                    glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
                }
                g_playerWindowState.virtualW = workWidth > 0 ? workWidth : 1920;
                g_playerWindowState.virtualH = workHeight > 0 ? workHeight : 1080;
            }
            g_playerWindowState.fullscreen = true;
        } else {
            g_playerWindowState.virtualX = g_playerWindowState.windowedX;
            g_playerWindowState.virtualY = g_playerWindowState.windowedY;
            g_playerWindowState.virtualW = g_playerWindowState.windowedW;
            g_playerWindowState.virtualH = g_playerWindowState.windowedH;
            g_playerWindowState.fullscreen = false;
        }
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    if (fullscreen == PlayerWindowIsFullscreen()) {
        return true;
    }
    if (fullscreen) {
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        if (mode == nullptr) {
            return false;
        }
        glfwGetWindowPos(g_playerWindow, &g_playerWindowState.windowedX,
                         &g_playerWindowState.windowedY);
        glfwGetWindowSize(g_playerWindow, &g_playerWindowState.windowedW,
                          &g_playerWindowState.windowedH);
        glfwSetWindowMonitor(g_playerWindow, monitor, 0, 0, mode->width, mode->height,
                             mode->refreshRate);
    } else {
        glfwSetWindowMonitor(g_playerWindow, nullptr, g_playerWindowState.windowedX,
                             g_playerWindowState.windowedY, g_playerWindowState.windowedW,
                             g_playerWindowState.windowedH, 0);
    }
    return true;
}

bool PlayerWindowIsDecorated() {
    if (g_playerWindowState.hidden) {
        return g_playerWindowState.decorated;
    }
    return g_playerWindow != nullptr &&
           glfwGetWindowAttrib(g_playerWindow, GLFW_DECORATED) == GLFW_TRUE;
}

bool PlayerWindowSetDecorated(bool decorated) {
    if (g_playerWindowState.hidden) {
        g_playerWindowState.decorated = decorated;
        return true;
    }
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwSetWindowAttrib(g_playerWindow, GLFW_DECORATED, decorated ? GLFW_TRUE : GLFW_FALSE);
    g_playerWindowState.decorated = decorated;
    return true;
}

bool PlayerWindowRequestClose() {
    // Hidden validation runs also own a GLFW window, so this exercises the
    // exact same clean shutdown path without focusing or showing a window.
    if (g_playerWindow == nullptr) {
        return false;
    }
    glfwSetWindowShouldClose(g_playerWindow, GLFW_TRUE);
    return g_playerWindowState.hidden || glfwWindowShouldClose(g_playerWindow) == GLFW_TRUE;
}

// ---------------------------------------------------------------------------
// Audio script API (MCI for visible runs, silent deterministic state machine
// for hidden validation so automation never makes a sound)
// ---------------------------------------------------------------------------

enum class PlayerAudioBackend { None, Silent, Mci };

struct PlayerAudioState {
    bool initialized = false;
    bool silent = false;
    std::filesystem::path projectRoot;
    PlayerAudioBackend backend = PlayerAudioBackend::None;
    bool playing = false;
    bool paused = false;
    bool looping = false;
    float volume = 1.0f;
    float duration = 0.0f;
    float position = 0.0f;
    double silentElapsed = 0.0;
    std::wstring alias;
    std::string currentPath;
    int aliasSerial = 0;
};
PlayerAudioState g_playerAudio;

MCIERROR SendPlayerAudioMci(const std::wstring& command, std::wstring* response = nullptr) {
    wchar_t buffer[256] = {};
    const MCIERROR error =
        mciSendStringW(command.c_str(), response != nullptr ? buffer : nullptr,
                       response != nullptr ? static_cast<UINT>(256) : 0, nullptr);
    if (error == 0 && response != nullptr) {
        *response = buffer;
    }
    return error;
}

void LogPlayerAudioMciError(const char* action, MCIERROR error) {
    wchar_t message[256] = {};
    if (!g_playerLogLine || error == 0) {
        return;
    }
    if (mciGetErrorStringW(error, message, 256) != FALSE) {
        g_playerLogLine(std::string(Tr("[警告] 音频: ")) + Tr(action) + Tr("失败 — ") +
                        platform::WideToUtf8(message));
    } else {
        g_playerLogLine(std::string(Tr("[警告] 音频: ")) + Tr(action) + Tr("失败"));
    }
}

bool ParsePlayerAudioMciNumber(const std::wstring& response, double& value) {
    std::wstringstream stream(response);
    std::wstring prefix;
    double parsed = 0.0;
    if (!(stream >> prefix >> parsed) || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

// Reads the duration of a RIFF/WAVE file. Used for the silent state machine and
// as a fallback when MCI cannot report the clip length.
float ReadPlayerWavDuration(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return 0.0f;
    }
    char header[12] = {};
    if (!input.read(header, 12) || std::memcmp(header, "RIFF", 4) != 0 ||
        std::memcmp(header + 8, "WAVE", 4) != 0) {
        return 0.0f;
    }
    uint32_t byteRate = 0;
    uint64_t dataSize = 0;
    for (int chunk = 0; chunk < 64 && input; ++chunk) {
        char id[4] = {};
        uint32_t size = 0;
        if (!input.read(id, 4) || !input.read(reinterpret_cast<char*>(&size), 4)) {
            break;
        }
        if (std::memcmp(id, "fmt ", 4) == 0) {
            if (size < 12 || size > (1u << 20)) {
                break;
            }
            std::vector<char> format(size);
            if (!input.read(format.data(), size)) {
                break;
            }
            std::memcpy(&byteRate, format.data() + 8, 4);
            if ((size & 1u) != 0) {
                input.seekg(1, std::ios::cur);
            }
        } else if (std::memcmp(id, "data", 4) == 0) {
            dataSize = size;
            break;
        } else {
            input.seekg(static_cast<std::streamoff>(size) + static_cast<std::streamoff>(size & 1u),
                        std::ios::cur);
        }
    }
    if (byteRate == 0 || dataSize == 0) {
        return 0.0f;
    }
    const double seconds = static_cast<double>(dataSize) / static_cast<double>(byteRate);
    return std::isfinite(seconds) && seconds > 0.0
               ? static_cast<float>(std::min(seconds, 24.0 * 3600.0))
               : 0.0f;
}

std::wstring PlayerAudioMciType(const std::filesystem::path& path) {
    std::wstring extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return c >= L'A' && c <= L'Z' ? c + 32 : c; });
    if (extension == L".wav") {
        return L"waveaudio";
    }
    if (extension == L".mp3" || extension == L".mpeg" || extension == L".mpg" ||
        extension == L".wma" || extension == L".asf") {
        return L"mpegvideo";
    }
    if (extension == L".mid" || extension == L".midi" || extension == L".rmi") {
        return L"sequencer";
    }
    return {};
}

bool PlayerAudioExtensionSupported(const std::filesystem::path& path) {
    std::wstring extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return c >= L'A' && c <= L'Z' ? c + 32 : c; });
    return extension == L".wav" || extension == L".mp3" || extension == L".mpeg" ||
           extension == L".mpg" || extension == L".wma" || extension == L".asf" ||
           extension == L".mid" || extension == L".midi" || extension == L".rmi";
}

void PlayerAudioReleaseBackend() {
    if (g_playerAudio.backend == PlayerAudioBackend::Mci && !g_playerAudio.alias.empty()) {
        (void)SendPlayerAudioMci(L"stop " + g_playerAudio.alias);
        (void)SendPlayerAudioMci(L"close " + g_playerAudio.alias);
    }
    g_playerAudio.alias.clear();
    g_playerAudio.backend = PlayerAudioBackend::None;
}

void PlayerAudioResetPlayback() {
    PlayerAudioReleaseBackend();
    g_playerAudio.playing = false;
    g_playerAudio.paused = false;
    g_playerAudio.looping = false;
    g_playerAudio.duration = 0.0f;
    g_playerAudio.position = 0.0f;
    g_playerAudio.silentElapsed = 0.0;
    g_playerAudio.currentPath.clear();
}

void PlayerInitAudio(const std::filesystem::path& projectRoot, bool hidden) {
    if (g_playerAudio.initialized) {
        PlayerAudioResetPlayback();
    }
    g_playerAudio = PlayerAudioState{};
    g_playerAudio.initialized = true;
    g_playerAudio.silent = hidden;
    g_playerAudio.projectRoot = projectRoot;
    g_playerAudio.volume = 1.0f;
}

void PlayerShutdownAudio() {
    if (g_playerAudio.initialized) {
        PlayerAudioResetPlayback();
    }
    g_playerAudio = PlayerAudioState{};
}

void PlayerAudioApplyVolume() {
    if (g_playerAudio.backend != PlayerAudioBackend::Mci || g_playerAudio.alias.empty()) {
        return;
    }
    const int amount =
        static_cast<int>(std::lround(std::clamp(g_playerAudio.volume, 0.0f, 1.0f) * 1000.0f));
    (void)SendPlayerAudioMci(L"setaudio " + g_playerAudio.alias + L" volume to " +
                             std::to_wstring(amount));
}

float PlayerAudioQueryMci(const wchar_t* field) {
    if (g_playerAudio.alias.empty()) {
        return 0.0f;
    }
    std::wstring response;
    if (SendPlayerAudioMci(L"status " + g_playerAudio.alias + L" " + field, &response) != 0) {
        return 0.0f;
    }
    double value = 0.0;
    return ParsePlayerAudioMciNumber(response, value)
               ? static_cast<float>(value / 1000.0)
               : 0.0f;
}

float PlayerAudioGetDuration() {
    if (!g_playerAudio.initialized) {
        return 0.0f;
    }
    return g_playerAudio.duration;
}

float PlayerAudioGetPosition() {
    if (!g_playerAudio.initialized) {
        return 0.0f;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Mci && g_playerAudio.playing) {
        const float msPosition = PlayerAudioQueryMci(L"position");
        if (msPosition > 0.0f) {
            g_playerAudio.position =
                g_playerAudio.duration > 0.0f
                    ? std::min(msPosition, g_playerAudio.duration)
                    : msPosition;
        }
    }
    return g_playerAudio.position;
}

bool PlayerAudioIsPlaying() {
    return g_playerAudio.initialized && g_playerAudio.playing && !g_playerAudio.paused;
}

bool PlayerAudioIsPaused() {
    return g_playerAudio.initialized && g_playerAudio.playing && g_playerAudio.paused;
}

void PlayerAudioStop() {
    if (!g_playerAudio.initialized) {
        return;
    }
    PlayerAudioResetPlayback();
}

bool PlayerAudioPlay(const char* path, bool loop, float volume) {
    if (!g_playerAudio.initialized || path == nullptr || *path == '\0' ||
        !std::isfinite(volume)) {
        return false;
    }
    std::filesystem::path resolved = platform::PathFromUtf8(path);
    if (resolved.empty()) {
        return false;
    }
    if (resolved.is_relative()) {
        resolved = g_playerAudio.projectRoot / resolved;
    }
    resolved = resolved.lexically_normal();
    std::error_code ec;
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        return false;
    }
    if (!PlayerAudioExtensionSupported(resolved)) {
        return false;
    }
    const float clampedVolume = std::clamp(volume, 0.0f, 1.0f);
    PlayerAudioResetPlayback();

    if (g_playerAudio.silent) {
        g_playerAudio.backend = PlayerAudioBackend::Silent;
        g_playerAudio.playing = true;
        g_playerAudio.looping = loop;
        g_playerAudio.volume = clampedVolume;
        g_playerAudio.duration = ReadPlayerWavDuration(resolved);
        g_playerAudio.currentPath = platform::PathToUtf8(resolved);
        return true;
    }

    std::filesystem::path absolute = std::filesystem::absolute(resolved, ec);
    if (ec) {
        absolute = resolved;
    }
    const std::wstring alias =
        L"intro_audio_" + std::to_wstring(++g_playerAudio.aliasSerial);
    const std::wstring type = PlayerAudioMciType(absolute);
    std::wstring command = L"open \"" + absolute.wstring() + L"\"";
    if (!type.empty()) {
        command += L" type " + type;
    }
    command += L" alias " + alias;
    MCIERROR error = SendPlayerAudioMci(command);
    if (error != 0) {
        LogPlayerAudioMciError("打开", error);
        return false;
    }
    g_playerAudio.alias = alias;
    g_playerAudio.backend = PlayerAudioBackend::Mci;
    g_playerAudio.volume = clampedVolume;
    PlayerAudioApplyVolume();
    command = L"play " + alias + (loop ? L" repeat" : L"");
    error = SendPlayerAudioMci(command);
    if (error != 0) {
        LogPlayerAudioMciError("播放", error);
        PlayerAudioResetPlayback();
        return false;
    }
    g_playerAudio.playing = true;
    g_playerAudio.paused = false;
    g_playerAudio.looping = loop;
    g_playerAudio.duration = PlayerAudioQueryMci(L"length");
    if (!(g_playerAudio.duration > 0.0f)) {
        g_playerAudio.duration = ReadPlayerWavDuration(absolute);
    }
    g_playerAudio.position = 0.0f;
    g_playerAudio.currentPath = platform::PathToUtf8(resolved);
    return true;
}

bool PlayerAudioPause() {
    if (!g_playerAudio.initialized || !g_playerAudio.playing || g_playerAudio.paused) {
        return false;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Mci) {
        const MCIERROR error = SendPlayerAudioMci(L"pause " + g_playerAudio.alias);
        if (error != 0) {
            LogPlayerAudioMciError("暂停", error);
            return false;
        }
    }
    g_playerAudio.paused = true;
    return true;
}

bool PlayerAudioResume() {
    if (!g_playerAudio.initialized || !g_playerAudio.playing || !g_playerAudio.paused) {
        return false;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Mci) {
        const MCIERROR error = SendPlayerAudioMci(L"resume " + g_playerAudio.alias);
        if (error != 0) {
            LogPlayerAudioMciError("继续播放", error);
            return false;
        }
    }
    g_playerAudio.paused = false;
    return true;
}

bool PlayerAudioSetVolume(float volume) {
    if (!g_playerAudio.initialized || !std::isfinite(volume)) {
        return false;
    }
    g_playerAudio.volume = std::clamp(volume, 0.0f, 1.0f);
    PlayerAudioApplyVolume();
    return true;
}

float PlayerAudioGetVolume() {
    return g_playerAudio.initialized ? g_playerAudio.volume : 0.0f;
}

bool PlayerAudioSetPosition(float seconds) {
    if (!g_playerAudio.initialized || !g_playerAudio.playing || !std::isfinite(seconds)) {
        return false;
    }
    const float target =
        std::clamp(seconds, 0.0f, g_playerAudio.duration > 0.0f ? g_playerAudio.duration
                                                                : std::max(0.0f, seconds));
    if (g_playerAudio.backend == PlayerAudioBackend::Silent) {
        g_playerAudio.silentElapsed = target;
        g_playerAudio.position = target;
        if (!g_playerAudio.looping && g_playerAudio.duration > 0.0f &&
            target >= g_playerAudio.duration) {
            g_playerAudio.playing = false;
            g_playerAudio.backend = PlayerAudioBackend::None;
        }
        return true;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Mci) {
        const long long ms = static_cast<long long>(std::llround(target * 1000.0f));
        std::wstring command;
        if (g_playerAudio.paused) {
            command = L"seek " + g_playerAudio.alias + L" to " + std::to_wstring(ms);
        } else {
            command = L"play " + g_playerAudio.alias + L" from " + std::to_wstring(ms);
            if (g_playerAudio.looping) {
                command += L" repeat";
            }
        }
        const MCIERROR error = SendPlayerAudioMci(command);
        if (error != 0) {
            LogPlayerAudioMciError("跳转", error);
            return false;
        }
        g_playerAudio.position = target;
        return true;
    }
    return false;
}

void PlayerAudioUpdate(float deltaSeconds) {
    if (!g_playerAudio.initialized || !g_playerAudio.playing || g_playerAudio.paused ||
        !(deltaSeconds > 0.0f)) {
        return;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Silent) {
        g_playerAudio.silentElapsed += static_cast<double>(deltaSeconds);
        if (g_playerAudio.duration > 0.0f) {
            if (g_playerAudio.silentElapsed >= g_playerAudio.duration) {
                if (g_playerAudio.looping) {
                    g_playerAudio.silentElapsed =
                        std::fmod(g_playerAudio.silentElapsed, g_playerAudio.duration);
                } else {
                    g_playerAudio.silentElapsed = g_playerAudio.duration;
                    g_playerAudio.playing = false;
                    g_playerAudio.backend = PlayerAudioBackend::None;
                }
            }
        }
        g_playerAudio.position = static_cast<float>(g_playerAudio.silentElapsed);
        return;
    }
    if (g_playerAudio.backend == PlayerAudioBackend::Mci) {
        std::wstring mode;
        if (SendPlayerAudioMci(L"status " + g_playerAudio.alias + L" mode", &mode) != 0) {
            return;
        }
        if (mode == L"stopped") {
            if (g_playerAudio.looping) {
                (void)SendPlayerAudioMci(L"play " + g_playerAudio.alias + L" repeat");
            } else {
                g_playerAudio.playing = false;
                if (g_playerAudio.duration > 0.0f) {
                    g_playerAudio.position = g_playerAudio.duration;
                }
            }
            return;
        }
        const float msPosition = PlayerAudioQueryMci(L"position");
        if (msPosition > 0.0f) {
            g_playerAudio.position =
                g_playerAudio.duration > 0.0f
                    ? std::min(msPosition, g_playerAudio.duration)
                    : msPosition;
        }
    }
}

SceneDocument* g_runtimeDoc = nullptr;
const IE::ScriptApi* g_runtimeApi = nullptr;
ScriptLibrary* g_runtimeLibrary = nullptr;
UiWidgetSystem* g_uiRuntime = nullptr;
std::vector<uint32_t> g_playerPendingChars;
std::vector<int> g_playerPendingKeys;

struct RuntimeSceneEntry {
    std::filesystem::path path;
    std::string reference;
    std::string fileName;
};

std::vector<RuntimeSceneEntry> g_runtimeScenes;
size_t g_runtimeSceneIndex = 0;
std::string g_runtimeCurrentScene;
std::string g_runtimePendingScene;
bool g_runtimeSceneSwitchBusy = false;

std::string NormalizedSceneLookup(std::string text) {
    text = TrimAscii(std::move(text));
    for (char& c : text) {
        if (c == '\\') {
            c = '/';
        }
    }
    while (text.rfind("./", 0) == 0) {
        text.erase(0, 2);
    }
    return ToLowerAscii(std::move(text));
}

int FindRuntimeScene(const std::string& sceneName) {
    const std::string lookup = NormalizedSceneLookup(sceneName);
    if (lookup.empty()) {
        return -1;
    }
    for (size_t i = 0; i < g_runtimeScenes.size(); ++i) {
        if (NormalizedSceneLookup(g_runtimeScenes[i].reference) == lookup) {
            return static_cast<int>(i);
        }
    }
    int match = -1;
    for (size_t i = 0; i < g_runtimeScenes.size(); ++i) {
        if (ToLowerAscii(g_runtimeScenes[i].fileName) == lookup) {
            if (match >= 0) {
                return -1; // ambiguous file name: require the relative path
            }
            match = static_cast<int>(i);
        }
    }
    return match;
}

bool PlayerSceneIsIncluded(const char* sceneName) {
    return sceneName != nullptr && FindRuntimeScene(sceneName) >= 0;
}

bool PlayerSceneSwitchTo(const char* sceneName) {
    if (sceneName == nullptr || g_runtimeSceneSwitchBusy || !g_runtimePendingScene.empty()) {
        return false;
    }
    const int index = FindRuntimeScene(sceneName);
    if (index < 0) {
        return false;
    }
    if (static_cast<size_t>(index) == g_runtimeSceneIndex) {
        return true;
    }
    g_runtimePendingScene = g_runtimeScenes[static_cast<size_t>(index)].reference;
    return true;
}

const char* PlayerSceneCurrent() {
    return g_runtimeCurrentScene.c_str();
}

bool PlayerApiSetViewportCamera(int objectId) {
    if (g_runtimeDoc == nullptr || objectId < 0) {
        return false;
    }
    return g_runtimeDoc->SetDefaultCameraId(objectId);
}

int PlayerApiGetViewportCamera() {
    return g_runtimeDoc != nullptr ? g_runtimeDoc->DefaultCameraId() : -1;
}

void PlayerCharCallback(GLFWwindow*, unsigned int codepoint) {
    if (codepoint >= 32 && codepoint != 127) {
        g_playerPendingChars.push_back(codepoint);
    }
}

void PlayerKeyCallback(GLFWwindow*, int key, int, int action, int) {
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        g_playerPendingKeys.push_back(key);
    }
}

bool PlayerUiWasClicked(int objectId) {
    return g_uiRuntime != nullptr && g_uiRuntime->WasClicked(objectId);
}

bool PlayerUiIsDragging(int objectId) {
    return g_uiRuntime != nullptr && g_uiRuntime->IsDragging(objectId);
}

physics::PhysicsWorld* g_physicsWorld = nullptr;
float g_fixedInterval = 0.02f;
float g_fixedTime = 0.0f;
float g_fixedAccumulator = 0.0f;
std::map<int, std::unique_ptr<IE::Collider>>* g_colliderHandles = nullptr;
std::map<int, std::unique_ptr<IE::Rigidbody>>* g_rigidbodyHandles = nullptr;

IE::Collider* GetColliderHandle(int objectId) {
    if (g_colliderHandles == nullptr || g_runtimeDoc == nullptr) {
        return nullptr;
    }
    auto it = g_colliderHandles->find(objectId);
    if (it == g_colliderHandles->end()) {
        auto handle = std::make_unique<IE::Collider>(objectId);
        IE::Collider* pointer = handle.get();
        g_colliderHandles->emplace(objectId, std::move(handle));
        return pointer;
    }
    return it->second.get();
}

IE::Rigidbody* GetRigidbodyHandle(int objectId) {
    if (g_rigidbodyHandles == nullptr || g_runtimeDoc == nullptr) {
        return nullptr;
    }
    auto it = g_rigidbodyHandles->find(objectId);
    if (it == g_rigidbodyHandles->end()) {
        auto handle = std::make_unique<IE::Rigidbody>(objectId);
        IE::Rigidbody* pointer = handle.get();
        g_rigidbodyHandles->emplace(objectId, std::move(handle));
        return pointer;
    }
    return it->second.get();
}

bool PlayerSetFixedInterval(float seconds) {
    if (!std::isfinite(seconds) || !(seconds > 0.0f)) {
        return false;
    }
    g_fixedInterval = std::clamp(seconds, 0.001f, 10.0f);
    if (g_runtimeApi != nullptr && g_runtimeApi->SetFixedInterval != nullptr) {
        g_runtimeApi->SetFixedInterval(g_fixedInterval);
    }
    return true;
}

IE::Vector3 ToIeVector(const Vec3& v) { return IE::Vector3{v.x, v.y, v.z}; }

// Host-side runtime instance of a plugin-registered component. It derives from
// IE::PluginComponent so scripts can fetch it through GetComponent and edit its
// fields through the normal GameObject field API.
class PluginRuntimeComponent : public IE::PluginComponent {
public:
    struct Field {
        std::string name;
        ScriptFieldType type = ScriptFieldType::Float;
        float value[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        std::string text;
    };

    PluginRuntimeComponent(const std::string& componentId, const ScriptClassInfo& definition)
        : IE::PluginComponent(componentId.c_str()) {
        for (const ScriptFieldInfo& source : definition.fields) {
            Field field;
            field.name = source.name;
            field.type = source.type;
            for (int i = 0; i < 4; ++i) field.value[i] = source.defaultValues[i];
            field.text = source.defaultString;
            fields.push_back(std::move(field));
        }
    }

    void ApplySceneFields(const std::vector<SceneScriptField>& saved) {
        for (const SceneScriptField& savedField : saved) {
            Field* field = FindField(savedField.name.c_str());
            if (field == nullptr) continue;
            for (int i = 0; i < 4; ++i) field->value[i] = savedField.value[i];
            field->text = savedField.text;
        }
    }

    Field* FindField(const char* name) {
        if (name == nullptr) return nullptr;
        for (Field& field : fields) {
            if (field.name == name) return &field;
        }
        return nullptr;
    }
    const Field* FindField(const char* name) const {
        if (name == nullptr) return nullptr;
        for (const Field& field : fields) {
            if (field.name == name) return &field;
        }
        return nullptr;
    }

    int FieldTypeCode(const char* name) const {
        const Field* field = FindField(name);
        return field != nullptr ? static_cast<int>(field->type) : -1;
    }

    bool GetNumber(const char* name, double* out) const {
        const Field* field = FindField(name);
        if (field == nullptr || field->type == ScriptFieldType::String || out == nullptr) {
            return false;
        }
        for (int i = 0; i < 4; ++i) out[i] = static_cast<double>(field->value[i]);
        return true;
    }

    bool SetNumber(const char* name, const double* in) {
        Field* field = FindField(name);
        if (field == nullptr || field->type == ScriptFieldType::String || in == nullptr) {
            return false;
        }
        int count = 1;
        if (field->type == ScriptFieldType::Vector2) count = 2;
        else if (field->type == ScriptFieldType::Vector3) count = 3;
        else if (field->type == ScriptFieldType::Vector4) count = 4;
        for (int i = 0; i < count; ++i) {
            double value = in[i];
            if (!std::isfinite(value)) return false;
            if (field->type == ScriptFieldType::Int || field->type == ScriptFieldType::GameObject) {
                value = static_cast<double>(std::lround(value));
            } else if (field->type == ScriptFieldType::Bool) {
                value = value != 0.0 ? 1.0 : 0.0;
            }
            field->value[i] = static_cast<float>(value);
        }
        return true;
    }

    const char* GetText(const char* name) const {
        const Field* field = FindField(name);
        return field != nullptr && field->type == ScriptFieldType::String ? field->text.c_str()
                                                                           : nullptr;
    }

    bool SetText(const char* name, const std::string& text) {
        Field* field = FindField(name);
        if (field == nullptr || field->type != ScriptFieldType::String) return false;
        field->text = text;
        return true;
    }

    std::string BuildFieldsJson() const {
        json result = json::object();
        for (const Field& field : fields) {
            switch (field.type) {
            case ScriptFieldType::String:
                result[field.name] = field.text;
                break;
            case ScriptFieldType::Bool:
                result[field.name] = field.value[0] != 0.0f;
                break;
            case ScriptFieldType::Int:
            case ScriptFieldType::GameObject:
                result[field.name] = static_cast<int>(std::lround(field.value[0]));
                break;
            case ScriptFieldType::Vector2:
                result[field.name] = json::array({field.value[0], field.value[1]});
                break;
            case ScriptFieldType::Vector3:
            case ScriptFieldType::Vector4: {
                json values = json::array({field.value[0], field.value[1], field.value[2]});
                if (field.type == ScriptFieldType::Vector4) values.push_back(field.value[3]);
                result[field.name] = std::move(values);
                break;
            }
            case ScriptFieldType::Float:
            default:
                result[field.name] = field.value[0];
                break;
            }
        }
        return result.dump();
    }

    bool ApplyFieldsJson(const std::string& patchJson) {
        json patch;
        try {
            patch = json::parse(patchJson);
        } catch (...) {
            return false;
        }
        if (!patch.is_object()) return false;
        bool changed = false;
        for (auto it = patch.begin(); it != patch.end(); ++it) {
            Field* field = FindField(it.key().c_str());
            if (field == nullptr) continue;
            const json& value = it.value();
            switch (field->type) {
            case ScriptFieldType::String:
                if (value.is_string()) {
                    field->text = value.get<std::string>();
                    changed = true;
                }
                break;
            case ScriptFieldType::Bool:
                if (value.is_boolean()) {
                    field->value[0] = value.get<bool>() ? 1.0f : 0.0f;
                    changed = true;
                } else if (value.is_number()) {
                    field->value[0] = value.get<double>() != 0.0 ? 1.0f : 0.0f;
                    changed = true;
                }
                break;
            case ScriptFieldType::Int:
            case ScriptFieldType::GameObject:
                if (value.is_number()) {
                    field->value[0] = static_cast<float>(std::llround(value.get<double>()));
                    changed = true;
                }
                break;
            case ScriptFieldType::Float:
                if (value.is_number()) {
                    field->value[0] = static_cast<float>(value.get<double>());
                    changed = true;
                }
                break;
            case ScriptFieldType::Vector2:
            case ScriptFieldType::Vector3:
            case ScriptFieldType::Vector4: {
                if (!value.is_array()) break;
                const int count = field->type == ScriptFieldType::Vector2
                                      ? 2
                                      : (field->type == ScriptFieldType::Vector3 ? 3 : 4);
                for (int i = 0; i < count && i < static_cast<int>(value.size()); ++i) {
                    if (!value[static_cast<size_t>(i)].is_number()) continue;
                    field->value[i] = static_cast<float>(value[static_cast<size_t>(i)].get<double>());
                }
                changed = true;
                break;
            }
            }
        }
        return changed;
    }

    std::vector<Field> fields;
};

struct RuntimeInstance {
    int objectId = -1;
    int scriptIndex = -1;
    int classIndex = -1;
    std::string className;
    std::string scriptPath;
    IE::Component* component = nullptr;
    bool pluginComponent = false;
    bool started = false;
    bool removed = false;
};

std::vector<std::unique_ptr<RuntimeInstance>>* g_componentRuntime = nullptr;

PluginRuntimeComponent* FindPluginRuntimeComponent(int objectId, const char* componentId) {
    if (g_componentRuntime == nullptr || componentId == nullptr) return nullptr;
    for (auto& instance : *g_componentRuntime) {
        if (instance == nullptr || instance->removed || !instance->pluginComponent ||
            instance->component == nullptr || instance->objectId != objectId) {
            continue;
        }
        if (instance->className == componentId) {
            return static_cast<PluginRuntimeComponent*>(instance->component);
        }
    }
    return nullptr;
}

struct ObjectTransformEntry {
    int objectId = -1;
    IE::Transform transform;
};

std::vector<std::unique_ptr<ObjectTransformEntry>>* g_objectTransforms = nullptr;

IE::Transform* GetOrCreateObjectTransform(int objectId) {
    if (g_objectTransforms == nullptr || g_runtimeDoc == nullptr) {
        return nullptr;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return nullptr;
    }
    for (auto& entry : *g_objectTransforms) {
        if (entry->objectId == objectId) {
            return &entry->transform;
        }
    }
    auto entry = std::make_unique<ObjectTransformEntry>();
    entry->objectId = objectId;
    entry->transform.position = ToIeVector(object->transform.position);
    entry->transform.rotation = ToIeVector(object->transform.rotation);
    entry->transform.scale = ToIeVector(object->transform.scale);
    IE::Transform* result = &entry->transform;
    g_objectTransforms->push_back(std::move(entry));
    return result;
}

void SyncObjectTransforms() {
    if (g_objectTransforms == nullptr || g_runtimeDoc == nullptr) {
        return;
    }
    for (auto it = g_objectTransforms->begin(); it != g_objectTransforms->end();) {
        ObjectTransformEntry& entry = **it;
        SceneObject* object = g_runtimeDoc->FindObject(entry.objectId);
        if (object == nullptr) {
            it = g_objectTransforms->erase(it);
            continue;
        }
        object->transform.position = {entry.transform.position.x,
                                      entry.transform.position.y,
                                      entry.transform.position.z};
        object->transform.rotation = {entry.transform.rotation.x,
                                      entry.transform.rotation.y,
                                      entry.transform.rotation.z};
        object->transform.scale = {entry.transform.scale.x,
                                   entry.transform.scale.y,
                                   entry.transform.scale.z};
        ++it;
    }
}

// ---- Runtime action clip playback ----------------------------------------
// Scripts start/stop playbacks through the IE::Action / GameObject API. One
// playback is keyed by the root object it was started on; its target list is
// that object's subtree and its clock is advanced once per player tick.
struct PlayerActionPlayback {
    int rootObjectId = -1;
    std::string clipName;
    bool loop = true;
    double frame = 0.0;
    std::vector<int> targetObjectIds;
};

std::vector<PlayerActionPlayback> g_actionPlaybacks;

// Copies engine transforms back into the cached IE::Transform objects scripts
// see. With `objectIds == nullptr` every cached object is refreshed; a list
// limits the refresh to those objects (used by immediate frame-0 application
// so pending edits of unrelated scripts are not discarded).
void PullObjectTransformsFromDoc(const std::vector<int>* objectIds = nullptr) {
    if (g_objectTransforms == nullptr || g_runtimeDoc == nullptr) {
        return;
    }
    for (auto& entry : *g_objectTransforms) {
        if (objectIds != nullptr &&
            std::find(objectIds->begin(), objectIds->end(), entry->objectId) ==
                objectIds->end()) {
            continue;
        }
        const SceneObject* object = g_runtimeDoc->FindObject(entry->objectId);
        if (object == nullptr) {
            continue;
        }
        entry->transform.position = ToIeVector(object->transform.position);
        entry->transform.rotation = ToIeVector(object->transform.rotation);
        entry->transform.scale = ToIeVector(object->transform.scale);
    }
}

bool PlayerActionPlay(int objectId, const char* actionName, bool loop, bool recursive) {
    if (g_runtimeDoc == nullptr || actionName == nullptr) {
        return false;
    }
    const SceneActionClip* clip = g_runtimeDoc->FindAction(actionName);
    if (clip == nullptr || !g_runtimeDoc->IsObject(objectId)) {
        return false;
    }
    std::vector<int> targets;
    if (recursive) {
        targets = g_runtimeDoc->ObjectSubtreeIds(objectId);
    } else {
        targets.push_back(objectId);
    }
    if (targets.empty()) {
        return false;
    }
    for (size_t i = 0; i < g_actionPlaybacks.size(); ++i) {
        if (g_actionPlaybacks[i].rootObjectId == objectId) {
            g_actionPlaybacks.erase(g_actionPlaybacks.begin() +
                                    static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
    PlayerActionPlayback playback;
    playback.rootObjectId = objectId;
    playback.clipName = actionName;
    playback.loop = loop;
    playback.targetObjectIds = targets;
    g_actionPlaybacks.push_back(std::move(playback));
    if (SceneActionApplyToObjects(*g_runtimeDoc, *clip, 0.0, targets)) {
        PullObjectTransformsFromDoc(&targets);
    }
    return true;
}

bool PlayerActionStop(int objectId) {
    bool stopped = false;
    for (auto it = g_actionPlaybacks.begin(); it != g_actionPlaybacks.end();) {
        if (it->rootObjectId == objectId) {
            it = g_actionPlaybacks.erase(it);
            stopped = true;
        } else {
            ++it;
        }
    }
    return stopped;
}

bool PlayerActionIsPlaying(int objectId) {
    for (const PlayerActionPlayback& playback : g_actionPlaybacks) {
        if (playback.rootObjectId == objectId) {
            return true;
        }
    }
    return false;
}

bool PlayerActionExists(const char* actionName) {
    return g_runtimeDoc != nullptr && actionName != nullptr &&
           g_runtimeDoc->FindAction(actionName) != nullptr;
}

void PlayerActionStopAll() { g_actionPlaybacks.clear(); }

// All object ids belonging to `collectionId`, its nested collections included.
std::vector<int> PlayerCollectionObjectIds(const SceneDocument& doc,
                                           int collectionId) {
    std::vector<int> objectIds;
    if (!doc.IsCollection(collectionId)) {
        return objectIds;
    }
    std::set<int> visitedCollections;
    std::vector<int> collections{collectionId};
    for (size_t i = 0; i < collections.size(); ++i) {
        const int current = collections[i];
        if (!visitedCollections.insert(current).second) {
            continue;
        }
        for (int child : doc.ChildCollectionIds(current)) {
            collections.push_back(child);
        }
        for (const SceneObject& object : doc.Objects()) {
            if (object.collectionId == current) {
                objectIds.push_back(object.id);
            }
        }
    }
    return objectIds;
}

bool PlayerActionPlayCollection(int collectionId, const char* actionName, bool loop) {
    if (g_runtimeDoc == nullptr || actionName == nullptr ||
        g_runtimeDoc->FindAction(actionName) == nullptr) {
        return false;
    }
    const std::vector<int> objectIds =
        PlayerCollectionObjectIds(*g_runtimeDoc, collectionId);
    if (objectIds.empty()) {
        return false;
    }
    const std::set<int> objectSet(objectIds.begin(), objectIds.end());
    bool anyStarted = false;
    for (int objectId : objectIds) {
        const SceneObject* object = g_runtimeDoc->FindObject(objectId);
        if (object == nullptr) {
            continue;
        }
        // Only start on the roots of the object forest inside the collection:
        // their recursive playback already drives every descendant object, so
        // one object is never covered by two competing collection playbacks.
        bool ancestorInside = false;
        int parent = object->parentObjectId;
        size_t guard = 0;
        while (parent >= 0 && guard++ <= objectIds.size()) {
            if (objectSet.count(parent) != 0) {
                ancestorInside = true;
                break;
            }
            const SceneObject* parentObject = g_runtimeDoc->FindObject(parent);
            parent = parentObject != nullptr ? parentObject->parentObjectId : -1;
        }
        if (ancestorInside) {
            continue;
        }
        if (PlayerActionPlay(objectId, actionName, loop, true)) {
            anyStarted = true;
        }
    }
    return anyStarted;
}

bool PlayerActionStopCollection(int collectionId) {
    if (g_runtimeDoc == nullptr) {
        return false;
    }
    const std::vector<int> objectIds =
        PlayerCollectionObjectIds(*g_runtimeDoc, collectionId);
    if (objectIds.empty()) {
        return false;
    }
    const std::set<int> objectSet(objectIds.begin(), objectIds.end());
    bool stopped = false;
    for (auto it = g_actionPlaybacks.begin(); it != g_actionPlaybacks.end();) {
        if (objectSet.count(it->rootObjectId) != 0) {
            it = g_actionPlaybacks.erase(it);
            stopped = true;
        } else {
            ++it;
        }
    }
    return stopped;
}

void PlayerUpdateActionPlaybacks(float dt) {
    if (g_runtimeDoc == nullptr) {
        return;
    }
    bool changed = false;
    for (size_t i = 0; i < g_actionPlaybacks.size();) {
        PlayerActionPlayback& playback = g_actionPlaybacks[i];
        const SceneActionClip* clip = g_runtimeDoc->FindAction(playback.clipName);
        if (clip == nullptr || !g_runtimeDoc->IsObject(playback.rootObjectId)) {
            g_actionPlaybacks.erase(g_actionPlaybacks.begin() +
                                    static_cast<std::ptrdiff_t>(i));
            continue;
        }
        const int fps = std::clamp(clip->fps, 1, kSceneActionMaxFps);
        const int endFrame =
            std::clamp(clip->endFrame, 1, static_cast<int>(kSceneActionMaxFrame));
        playback.frame += static_cast<double>(dt) * static_cast<double>(fps);
        bool finished = false;
        if (playback.loop) {
            const double loopEnd = static_cast<double>(endFrame);
            if (playback.frame > loopEnd) {
                playback.frame = std::fmod(playback.frame, loopEnd + 1.0);
            }
        } else if (playback.frame >= static_cast<double>(endFrame)) {
            playback.frame = static_cast<double>(endFrame);
            finished = true;
        }
        if (SceneActionApplyToObjects(*g_runtimeDoc, *clip, playback.frame,
                                      playback.targetObjectIds)) {
            changed = true;
        }
        if (finished) {
            g_actionPlaybacks.erase(g_actionPlaybacks.begin() +
                                    static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    if (changed) {
        PullObjectTransformsFromDoc();
    }
}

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

void MarkObjectsRemoved(const std::vector<int>& objectIds) {
    if (g_componentRuntime == nullptr) {
        return;
    }
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.removed || instance.component == nullptr) {
            continue;
        }
        if (std::find(objectIds.begin(), objectIds.end(), instance.objectId) !=
            objectIds.end()) {
            instance.removed = true;
        }
    }
}

void CleanupRemovedRuntime() {
    if (g_componentRuntime == nullptr || g_runtimeApi == nullptr) {
        return;
    }
    auto& runtime = *g_componentRuntime;
    for (size_t i = 0; i < runtime.size();) {
        RuntimeInstance& instance = *runtime[i];
        if (!instance.removed) {
            ++i;
            continue;
        }
        if (instance.component != nullptr) {
            if (instance.pluginComponent) {
                auto* pluginComponent =
                    static_cast<PluginRuntimeComponent*>(instance.component);
                try {
                    Plugins().DestroyPluginComponent(pluginComponent->GetComponentId(),
                                                     instance.objectId,
                                                     pluginComponent->BuildFieldsJson());
                } catch (...) {
                }
                delete pluginComponent;
            } else {
                try {
                    if (g_runtimeApi->CallDestroy) {
                        g_runtimeApi->CallDestroy(instance.component);
                    }
                } catch (...) {
                }
                try {
                    if (g_runtimeApi->Destroy) {
                        g_runtimeApi->Destroy(instance.classIndex, instance.component);
                    }
                } catch (...) {
                }
            }
            instance.component = nullptr;
        }
        runtime.erase(runtime.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// Host side of IE::Component::GetComponent<T> / GetComponents<T>. The script
// library owns the class list; the host only knows each instance's runtime
// class name and its scene object, which is enough to answer both queries.
void* PlayerApiGetUiComponent(int objectId, int type);

int PlayerUiComponentTypeFromName(const char* typeName) {
    if (typeName == nullptr) {
        return -1;
    }
    static const struct {
        const char* name;
        int type;
    } kUiTypes[] = {
        {"UIImage", static_cast<int>(IE::BuiltinComponent::UIImage)},
        {"UIText", static_cast<int>(IE::BuiltinComponent::UIText)},
        {"UIButton", static_cast<int>(IE::BuiltinComponent::UIButton)},
        {"UICheckbox", static_cast<int>(IE::BuiltinComponent::UICheckbox)},
        {"UISlider", static_cast<int>(IE::BuiltinComponent::UISlider)},
        {"UIInputField", static_cast<int>(IE::BuiltinComponent::UIInputField)},
        {"UIPanel", static_cast<int>(IE::BuiltinComponent::UIPanel)},
    };
    for (const auto& entry : kUiTypes) {
        if (std::strcmp(typeName, entry.name) == 0) {
            return entry.type;
        }
    }
    return -1;
}

IE::Component* PlayerFindComponent(IE::Component* source, const char* typeName) {
    RuntimeInstance* self = FindRuntimeInstance(source);
    if (self == nullptr || typeName == nullptr || g_componentRuntime == nullptr) {
        return nullptr;
    }
    if (std::strcmp(typeName, "Collider") == 0 || std::strcmp(typeName, "Rigidbody") == 0) {
        const SceneObject* object =
            g_runtimeDoc != nullptr ? g_runtimeDoc->FindObject(self->objectId) : nullptr;
        if (object == nullptr) {
            return nullptr;
        }
        if (std::strcmp(typeName, "Collider") == 0 && object->collider.has_value()) {
            return reinterpret_cast<IE::Component*>(GetColliderHandle(self->objectId));
        }
        if (std::strcmp(typeName, "Rigidbody") == 0 && object->rigidbody.has_value()) {
            return reinterpret_cast<IE::Component*>(GetRigidbodyHandle(self->objectId));
        }
        return nullptr;
    }
    if (const int uiType = PlayerUiComponentTypeFromName(typeName); uiType >= 0) {
        return reinterpret_cast<IE::Component*>(
            PlayerApiGetUiComponent(self->objectId, uiType));
    }
    for (auto& instance : *g_componentRuntime) {
        if (instance->removed || instance->component == nullptr) {
            continue;
        }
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
    if (const int uiType = PlayerUiComponentTypeFromName(typeName); uiType >= 0) {
        void* handle = PlayerApiGetUiComponent(self->objectId, uiType);
        if (handle == nullptr) {
            return 0;
        }
        if (out != nullptr && capacity > 0) {
            out[0] = reinterpret_cast<IE::Component*>(handle);
        }
        return 1;
    }
    int count = 0;
    for (auto& instance : *g_componentRuntime) {
        if (instance->removed || instance->component == nullptr) {
            continue;
        }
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

// ---------------------------------------------------------------------------
// GameObject / Scene script API host
// ---------------------------------------------------------------------------

bool EqualsNoCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<unsigned char>(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<unsigned char>(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

bool CollectionIsWithin(const SceneDocument& doc, int collectionId, int ancestorId) {
    if (ancestorId < 0) {
        return true;
    }
    int current = collectionId;
    for (size_t guard = 0; current != -1 && guard < 100000; ++guard) {
        if (current == ancestorId) {
            return true;
        }
        const SceneCollection* collection = doc.FindCollection(current);
        current = collection != nullptr ? collection->parentCollectionId : -1;
    }
    return false;
}

int PlayerApiFindObject(const char* name, int collectionId) {
    if (g_runtimeDoc == nullptr || name == nullptr) {
        return -1;
    }
    if (collectionId >= 0 && g_runtimeDoc->FindCollection(collectionId) == nullptr) {
        return -1;
    }
    const std::string wanted(name);
    for (const SceneObject& object : g_runtimeDoc->Objects()) {
        if (!EqualsNoCase(object.name, wanted)) {
            continue;
        }
        if (collectionId >= 0 &&
            !CollectionIsWithin(*g_runtimeDoc, object.collectionId, collectionId)) {
            continue;
        }
        return object.id;
    }
    return -1;
}

int PlayerApiCreateObject(const char* name, int parentId, int collectionId) {
    if (g_runtimeDoc == nullptr) {
        return -1;
    }
    int destinationCollection = collectionId;
    if (parentId >= 0) {
        const SceneObject* parent = g_runtimeDoc->FindObject(parentId);
        if (parent == nullptr) {
            return -1;
        }
        destinationCollection = parent->collectionId;
    } else {
        parentId = -1;
        if (!g_runtimeDoc->IsCollection(destinationCollection)) {
            destinationCollection = g_runtimeDoc->RootCollection();
        }
    }
    const int objectId = g_runtimeDoc->AddEmptyObject(destinationCollection);
    if (objectId < 0) {
        return -1;
    }
    const std::string requested = name != nullptr ? std::string(name) : std::string();
    if (!requested.empty()) {
        std::string error;
        const std::string unique = g_runtimeDoc->UniqueObjectName(requested);
        (void)g_runtimeDoc->RenameObject(objectId, unique, error);
    }
    if (parentId >= 0) {
        g_runtimeDoc->SetObjectParent(objectId, parentId, SceneParentMode::Object);
    }
    return objectId;
}

int PlayerApiDuplicateObject(int sourceId, int parentId, int collectionId) {
    if (g_runtimeDoc == nullptr) {
        return -1;
    }
    const SceneObject* source = g_runtimeDoc->FindObject(sourceId);
    if (source == nullptr) {
        return -1;
    }
    int destinationParent = -1;
    int destinationCollection = -1;
    if (parentId >= 0) {
        const SceneObject* parent = g_runtimeDoc->FindObject(parentId);
        if (parent == nullptr || parentId == sourceId ||
            g_runtimeDoc->IsAncestorObject(sourceId, parentId)) {
            return -1;
        }
        destinationParent = parentId;
        destinationCollection = parent->collectionId;
    } else if (collectionId >= 0) {
        if (g_runtimeDoc->FindCollection(collectionId) == nullptr) {
            return -1;
        }
        destinationCollection = collectionId;
    } else {
        destinationParent = source->parentObjectId;
        destinationCollection = source->collectionId;
    }
    SceneClipboard clipboard;
    g_runtimeDoc->CopySelectionToClipboard({sourceId}, clipboard);
    if (clipboard.Empty()) {
        return -1;
    }
    const std::vector<int> roots = g_runtimeDoc->PasteClipboard(
        clipboard, destinationCollection, destinationParent);
    return roots.empty() ? -1 : roots.front();
}

bool PlayerApiIsObject(int objectId) {
    return g_runtimeDoc != nullptr && g_runtimeDoc->IsObject(objectId);
}

const char* PlayerApiGetObjectName(int objectId) {
    if (g_runtimeDoc == nullptr) {
        return nullptr;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    return object != nullptr ? object->name.c_str() : nullptr;
}

bool PlayerApiSetObjectName(int objectId, const char* name) {
    if (g_runtimeDoc == nullptr || name == nullptr) {
        return false;
    }
    std::string error;
    return g_runtimeDoc->RenameObject(objectId, name, error);
}

int PlayerApiGetObjectParent(int objectId) {
    if (g_runtimeDoc == nullptr) {
        return -1;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    return object != nullptr ? object->parentObjectId : -1;
}

bool PlayerApiSetObjectParent(int objectId, int parentId, bool keepWorldTransform) {
    if (g_runtimeDoc == nullptr || !g_runtimeDoc->IsObject(objectId)) {
        return false;
    }
    if (parentId < 0) {
        return g_runtimeDoc->ClearObjectParent(objectId);
    }
    if (!g_runtimeDoc->IsObject(parentId) || parentId == objectId ||
        g_runtimeDoc->IsAncestorObject(objectId, parentId)) {
        return false;
    }
    return g_runtimeDoc->SetObjectParent(
        objectId, parentId,
        keepWorldTransform ? SceneParentMode::KeepTransform : SceneParentMode::Object);
}

int PlayerApiGetObjectCollection(int objectId) {
    if (g_runtimeDoc == nullptr) {
        return -1;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    return object != nullptr ? object->collectionId : -1;
}

bool PlayerApiSetObjectCollection(int objectId, int collectionId) {
    if (g_runtimeDoc == nullptr || !g_runtimeDoc->FindCollection(collectionId)) {
        return false;
    }
    return g_runtimeDoc->MoveObjectToCollection(objectId, collectionId);
}

bool PlayerApiDeleteObject(int objectId) {
    if (g_runtimeDoc == nullptr || !g_runtimeDoc->IsObject(objectId)) {
        return false;
    }
    const std::vector<int> subtree = g_runtimeDoc->ObjectSubtreeIds(objectId);
    MarkObjectsRemoved(subtree);
    if (g_objectTransforms != nullptr) {
        auto& entries = *g_objectTransforms;
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&](const std::unique_ptr<ObjectTransformEntry>& entry) {
                                         return std::find(subtree.begin(), subtree.end(),
                                                          entry->objectId) != subtree.end();
                                     }),
                      entries.end());
    }
    return g_runtimeDoc->DeleteObject(objectId);
}

int PlayerApiGetRootCollection() {
    return g_runtimeDoc != nullptr ? g_runtimeDoc->RootCollection() : -1;
}

int PlayerApiFindCollection(const char* name, int parentCollectionId) {
    if (g_runtimeDoc == nullptr || name == nullptr) {
        return -1;
    }
    if (parentCollectionId >= 0 &&
        g_runtimeDoc->FindCollection(parentCollectionId) == nullptr) {
        return -1;
    }
    const std::string wanted(name);
    for (const SceneCollection& collection : g_runtimeDoc->Collections()) {
        if (!EqualsNoCase(collection.name, wanted)) {
            continue;
        }
        if (parentCollectionId >= 0 &&
            !CollectionIsWithin(*g_runtimeDoc, collection.id, parentCollectionId)) {
            continue;
        }
        return collection.id;
    }
    return -1;
}

int PlayerApiCreateCollection(const char* name, int parentCollectionId) {
    if (g_runtimeDoc == nullptr) {
        return -1;
    }
    if (parentCollectionId < 0 ||
        g_runtimeDoc->FindCollection(parentCollectionId) == nullptr) {
        parentCollectionId = g_runtimeDoc->RootCollection();
    }
    const int collectionId = g_runtimeDoc->AddCollection(parentCollectionId);
    if (collectionId < 0) {
        return -1;
    }
    const std::string requested = name != nullptr ? std::string(name) : std::string();
    if (!requested.empty()) {
        std::string error;
        const std::string unique = g_runtimeDoc->UniqueCollectionName(requested);
        (void)g_runtimeDoc->RenameCollection(collectionId, unique, error);
    }
    return collectionId;
}

const char* PlayerApiGetCollectionName(int collectionId) {
    if (g_runtimeDoc == nullptr) {
        return nullptr;
    }
    const SceneCollection* collection = g_runtimeDoc->FindCollection(collectionId);
    return collection != nullptr ? collection->name.c_str() : nullptr;
}

IE::Transform* PlayerApiGetTransform(int objectId) {
    return GetOrCreateObjectTransform(objectId);
}

bool PlayerApiHasBuiltinComponent(int objectId, int type) {
    if (g_runtimeDoc == nullptr || type < 0 || type > 11) {
        return false;
    }
    return g_runtimeDoc->HasComponent(objectId, static_cast<SceneComponentType>(type));
}

bool PlayerApiAddBuiltinComponent(int objectId, int type) {
    if (g_runtimeDoc == nullptr || type <= 0 || type > 11) {
        return false;
    }
    std::string error;
    return g_runtimeDoc->AddComponent(objectId, static_cast<SceneComponentType>(type), error);
}

bool PlayerApiRemoveBuiltinComponent(int objectId, int type) {
    if (g_runtimeDoc == nullptr || type <= 0 || type > 11) {
        return false;
    }
    std::string error;
    return g_runtimeDoc->RemoveComponent(objectId, static_cast<SceneComponentType>(type),
                                         error);
}

bool PlayerApiGetObjectVisible(int objectId) {
    if (g_runtimeDoc == nullptr) {
        return false;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    return object != nullptr && object->visible;
}

bool PlayerApiSetObjectVisible(int objectId, bool visible) {
    if (g_runtimeDoc == nullptr) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return false;
    }
    object->visible = visible;
    return true;
}

int PlayerApiGetMeshRendererCount(int objectId) {
    if (g_runtimeDoc == nullptr) {
        return 0;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    return object != nullptr ? static_cast<int>(object->meshRenderers.size()) : 0;
}

int PlayerApiGetFaceRenderer(int objectId, int polygonIndex) {
    if (g_runtimeDoc == nullptr || polygonIndex < 0) {
        return -1;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr || !object->mesh.has_value() ||
        static_cast<size_t>(polygonIndex) >= object->mesh->polygons.size() ||
        object->meshRenderers.empty()) {
        return -1;
    }
    return SceneMeshRendererIndexForFace(*object, static_cast<size_t>(polygonIndex));
}

bool PlayerApiSetFaceRenderer(int objectId, int polygonIndex, int rendererIndex) {
    if (g_runtimeDoc == nullptr || polygonIndex < 0 || rendererIndex < 0) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr || !object->mesh.has_value() ||
        static_cast<size_t>(polygonIndex) >= object->mesh->polygons.size() ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    return g_runtimeDoc->AssignFacesToMeshRenderer(objectId, rendererIndex,
                                                   {polygonIndex});
}

bool PlayerApiSetFaceRenderers(int objectId, const int* polygonIndices, int count,
                               int rendererIndex) {
    if (g_runtimeDoc == nullptr || count < 0 || rendererIndex < 0 ||
        (count > 0 && polygonIndices == nullptr)) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr || !object->mesh.has_value() ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    const size_t polygonCount = object->mesh->polygons.size();
    std::vector<int> faces;
    faces.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const int face = polygonIndices[i];
        if (face < 0 || static_cast<size_t>(face) >= polygonCount) {
            return false;
        }
        faces.push_back(face);
    }
    return g_runtimeDoc->AssignFacesToMeshRenderer(objectId, rendererIndex, faces);
}

void* PlayerApiGetUiComponent(int objectId, int type) {
    if (g_runtimeDoc == nullptr) {
        return nullptr;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr || !object->ui.has_value() ||
        static_cast<int>(SceneUiComponentType(object->ui->type)) != type) {
        return nullptr;
    }
    static thread_local IE::UIImage image;
    static thread_local IE::UIText text;
    static thread_local IE::UIButton button;
    static thread_local IE::UICheckbox checkbox;
    static thread_local IE::UISlider slider;
    static thread_local IE::UIInputField input;
    static thread_local IE::UIPanel panel;
    switch (type) {
    case static_cast<int>(IE::BuiltinComponent::UIImage):
        image = IE::UIImage(objectId);
        return &image;
    case static_cast<int>(IE::BuiltinComponent::UIText):
        text = IE::UIText(objectId);
        return &text;
    case static_cast<int>(IE::BuiltinComponent::UIButton):
        button = IE::UIButton(objectId);
        return &button;
    case static_cast<int>(IE::BuiltinComponent::UICheckbox):
        checkbox = IE::UICheckbox(objectId);
        return &checkbox;
    case static_cast<int>(IE::BuiltinComponent::UISlider):
        slider = IE::UISlider(objectId);
        return &slider;
    case static_cast<int>(IE::BuiltinComponent::UIInputField):
        input = IE::UIInputField(objectId);
        return &input;
    case static_cast<int>(IE::BuiltinComponent::UIPanel):
        panel = IE::UIPanel(objectId);
        return &panel;
    default:
        return nullptr;
    }
}

// Implemented by the runtime UI system below.
bool PlayerUiWasClicked(int objectId);
bool PlayerUiIsDragging(int objectId);

IE::Component* PlayerApiFindScriptComponent(int objectId, const char* className) {
    if (g_componentRuntime == nullptr) {
        return nullptr;
    }
    for (auto& instance : *g_componentRuntime) {
        if (instance->removed || instance->component == nullptr ||
            instance->objectId != objectId) {
            continue;
        }
        if (className == nullptr || instance->className == className) {
            return instance->component;
        }
    }
    return nullptr;
}

int PlayerApiFindScriptComponents(int objectId, const char* className, IE::Component** out,
                                  int capacity) {
    if (g_componentRuntime == nullptr) {
        return 0;
    }
    int count = 0;
    for (auto& instance : *g_componentRuntime) {
        if (instance->removed || instance->component == nullptr ||
            instance->objectId != objectId) {
            continue;
        }
        if (className != nullptr && instance->className != className) {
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

IE::Component* PlayerApiAddScriptComponent(int objectId, const char* className) {
    if (g_runtimeDoc == nullptr || g_runtimeApi == nullptr || g_runtimeLibrary == nullptr ||
        g_componentRuntime == nullptr || className == nullptr) {
        return nullptr;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return nullptr;
    }
    const int classIndex = g_runtimeLibrary->FindClass(className);
    if (classIndex < 0 || g_runtimeApi->Create == nullptr) {
        return nullptr;
    }
    IE::Component* component = g_runtimeApi->Create(classIndex);
    if (component == nullptr) {
        return nullptr;
    }
    IE::Transform* transform = GetOrCreateObjectTransform(objectId);
    if (transform == nullptr) {
        if (g_runtimeApi->Destroy != nullptr) {
            g_runtimeApi->Destroy(classIndex, component);
        }
        return nullptr;
    }
    if (g_runtimeApi->AttachTransform != nullptr) {
        g_runtimeApi->AttachTransform(component, transform);
    }

    SceneScriptInstance script;
    script.className = className;
    if (g_runtimeApi->GetClassSourcePath != nullptr) {
        const char* path = g_runtimeApi->GetClassSourcePath(classIndex);
        script.path = path != nullptr ? path : "";
    }
    const int fieldCount =
        g_runtimeApi->GetFieldCount != nullptr ? g_runtimeApi->GetFieldCount(classIndex) : 0;
    for (int f = 0; f < fieldCount; ++f) {
        const char* fieldName =
            g_runtimeApi->GetFieldName != nullptr
                ? g_runtimeApi->GetFieldName(classIndex, f)
                : nullptr;
        if (fieldName == nullptr) {
            continue;
        }
        SceneScriptField field;
        field.name = fieldName;
        field.type = g_runtimeApi->GetFieldType != nullptr
                         ? g_runtimeApi->GetFieldType(classIndex, f)
                         : 0;
        if (field.type == static_cast<int>(ScriptFieldType::String)) {
            const char* text = g_runtimeApi->GetFieldString != nullptr
                                   ? g_runtimeApi->GetFieldString(classIndex, component, f)
                                   : nullptr;
            field.text = text != nullptr ? text : "";
        } else {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (g_runtimeApi->GetFieldValue != nullptr) {
                g_runtimeApi->GetFieldValue(classIndex, component, f, values);
            }
            for (int i = 0; i < 4; ++i) {
                field.value[i] = static_cast<float>(values[i]);
            }
        }
        script.fields.push_back(std::move(field));
    }
    object->scripts.push_back(std::move(script));

    auto instance = std::make_unique<RuntimeInstance>();
    instance->objectId = objectId;
    instance->scriptIndex = static_cast<int>(object->scripts.size()) - 1;
    instance->classIndex = classIndex;
    instance->className = className;
    instance->scriptPath = object->scripts.back().path;
    instance->component = component;
    g_componentRuntime->push_back(std::move(instance));
    return component;
}

bool PlayerApiRemoveScriptComponent(IE::Component* component) {
    if (g_componentRuntime == nullptr || g_runtimeDoc == nullptr || component == nullptr) {
        return false;
    }
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.component != component) {
            continue;
        }
        if (instance.removed) {
            return false;
        }
        instance.removed = true;
        if (SceneObject* object = g_runtimeDoc->FindObject(instance.objectId)) {
            for (auto it = object->scripts.begin(); it != object->scripts.end(); ++it) {
                if (it->className == instance.className &&
                    it->path == instance.scriptPath) {
                    object->scripts.erase(it);
                    break;
                }
            }
        }
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Multiplayer runtime (server-authoritative TCP networking)
// ---------------------------------------------------------------------------

std::function<void(const std::string&)> g_networkLog;

void NetLog(const std::string& message) {
    if (g_networkLog) {
        g_networkLog(std::string(Tr("[网络] ")) + message);
    }
}

namespace netmsg {
constexpr uint8_t Hello = 1;
constexpr uint8_t RequestOwnership = 2;
constexpr uint8_t ServerRpc = 3;
constexpr uint8_t ClientTransform = 4;

constexpr uint8_t Welcome = 10;
constexpr uint8_t Spawn = 11;
constexpr uint8_t Despawn = 12;
constexpr uint8_t ObjectUpdate = 13;
constexpr uint8_t Ownership = 14;
constexpr uint8_t ClientRpc = 15;
constexpr uint8_t TargetRpc = 16;
} // namespace netmsg

struct NetWriter {
    std::string data;

    void U8(uint8_t value) { data.push_back(static_cast<char>(value)); }
    void Bool(bool value) { U8(value ? 1 : 0); }
    void I32(int32_t value) {
        data.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    void U32(uint32_t value) {
        data.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    void F32(float value) {
        data.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    void F64(double value) {
        data.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    void Str(const std::string& value) {
        U32(static_cast<uint32_t>(value.size()));
        data.append(value);
    }
    void Bytes(const char* bytes, int size) {
        I32(size);
        if (bytes != nullptr && size > 0) {
            data.append(bytes, static_cast<size_t>(size));
        }
    }
};

struct NetReader {
    const char* data = nullptr;
    size_t size = 0;
    size_t offset = 0;
    bool ok = true;

    NetReader() = default;
    NetReader(const void* bytes, size_t length)
        : data(static_cast<const char*>(bytes)), size(length) {}

    bool Ensure(size_t count) {
        if (!ok || count > size - offset) {
            ok = false;
            return false;
        }
        return true;
    }
    uint8_t U8() {
        if (!Ensure(1)) return 0;
        return static_cast<uint8_t>(data[offset++]);
    }
    bool Bool() { return U8() != 0; }
    int32_t I32() {
        int32_t value = 0;
        if (!Ensure(sizeof(value))) return 0;
        std::memcpy(&value, data + offset, sizeof(value));
        offset += sizeof(value);
        return value;
    }
    uint32_t U32() {
        uint32_t value = 0;
        if (!Ensure(sizeof(value))) return 0;
        std::memcpy(&value, data + offset, sizeof(value));
        offset += sizeof(value);
        return value;
    }
    float F32() {
        float value = 0.0f;
        if (!Ensure(sizeof(value))) return 0.0f;
        std::memcpy(&value, data + offset, sizeof(value));
        offset += sizeof(value);
        return value;
    }
    double F64() {
        double value = 0.0;
        if (!Ensure(sizeof(value))) return 0.0;
        std::memcpy(&value, data + offset, sizeof(value));
        offset += sizeof(value);
        return value;
    }
    std::string Str() {
        const uint32_t length = U32();
        if (!ok || length > 16u * 1024u * 1024u || !Ensure(length)) {
            ok = false;
            return {};
        }
        std::string value(data + offset, length);
        offset += length;
        return value;
    }
    std::string Bytes() {
        const int32_t length = I32();
        if (!ok || length < 0 || length > 16 * 1024 * 1024 ||
            !Ensure(static_cast<size_t>(length))) {
            ok = false;
            return {};
        }
        std::string value(data + offset, static_cast<size_t>(length));
        offset += static_cast<size_t>(length);
        return value;
    }
};

struct NetObjectState {
    int networkId = -1;
    int objectId = -1;
    int owner = 0;
    bool dynamicObject = false;
    bool hasSentTransform = false;
    Vec3 sentPosition{};
    Vec3 sentRotation{};
    Vec3 sentScale{};
    bool hasClientSentTransform = false;
    Vec3 clientPosition{};
    Vec3 clientRotation{};
    Vec3 clientScale{};
    // Indexed by component slot, then network variable index.
    std::vector<std::vector<std::string>> serverBlobs;
    std::vector<std::vector<std::string>> seenBlobs;
};

intro::net::TcpServer g_netServer;
intro::net::TcpClient g_netClient;
int g_netRole = 0; // 0 none, 1 server, 2 client, 3 host
bool g_netServerRunning = false;
bool g_netConnected = false;
bool g_netShuttingDown = false;
int g_netLocalClientId = 0;
int g_netPort = 0;
std::string g_netAddress = "127.0.0.1";
std::string g_netLastError;
int g_netTickRate = 20;
float g_netTickAccumulator = 0.0f;
int g_netNextNetworkId = 1000000;
std::set<int> g_netInitialObjects;
std::map<int, NetObjectState> g_netObjects; // keyed by network id
std::map<int, int> g_netIdByObject;
std::vector<int> g_netSpawnOrder;

bool NetIsServerSide() { return g_netRole == 1 || g_netRole == 3; }
bool NetIsClientSide() { return g_netRole == 2 || g_netRole == 3; }

std::vector<RuntimeInstance*> NetObjectComponents(int objectId) {
    std::vector<RuntimeInstance*> result;
    if (g_componentRuntime == nullptr) {
        return result;
    }
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.removed || instance.component == nullptr ||
            instance.objectId != objectId) {
            continue;
        }
        result.push_back(&instance);
    }
    return result;
}

RuntimeInstance* NetComponentBySlot(int objectId, int slot) {
    if (slot < 0 || g_componentRuntime == nullptr) {
        return nullptr;
    }
    int index = 0;
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.removed || instance.component == nullptr ||
            instance.objectId != objectId) {
            continue;
        }
        if (index == slot) {
            return &instance;
        }
        ++index;
    }
    return nullptr;
}

int NetComponentSlot(RuntimeInstance* target) {
    if (target == nullptr || g_componentRuntime == nullptr) {
        return -1;
    }
    int index = 0;
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.removed || instance.component == nullptr ||
            instance.objectId != target->objectId) {
            continue;
        }
        if (&instance == target) {
            return index;
        }
        ++index;
    }
    return -1;
}

int NetClassFlags(int classIndex) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetClassFlags == nullptr) {
        return 0;
    }
    return g_runtimeApi->GetClassFlags(classIndex);
}

bool NetObjectHasNetworkBehaviour(int objectId) {
    for (RuntimeInstance* instance : NetObjectComponents(objectId)) {
        if ((NetClassFlags(instance->classIndex) & 1) != 0) {
            return true;
        }
    }
    return false;
}

int NetObjectSyncFlags(int objectId) {
    int flags = 0;
    if (g_runtimeApi == nullptr || g_runtimeApi->GetNetworkBehaviourFlags == nullptr) {
        return 0;
    }
    for (RuntimeInstance* instance : NetObjectComponents(objectId)) {
        if ((NetClassFlags(instance->classIndex) & 1) == 0) {
            continue;
        }
        flags |= g_runtimeApi->GetNetworkBehaviourFlags(instance->classIndex,
                                                        instance->component) &
                 7;
    }
    return flags;
}

bool NetObjectRequiresOwnership(int objectId) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetNetworkBehaviourFlags == nullptr) {
        return true;
    }
    for (RuntimeInstance* instance : NetObjectComponents(objectId)) {
        if ((NetClassFlags(instance->classIndex) & 1) == 0) {
            continue;
        }
        const int flags = g_runtimeApi->GetNetworkBehaviourFlags(instance->classIndex,
                                                                 instance->component);
        if ((flags & 8) != 0) {
            return true;
        }
        return false;
    }
    return true;
}

void NetCallEventOnInstance(RuntimeInstance* instance, int event, int a = 0, int b = 0,
                            const char* text = nullptr) {
    if (instance == nullptr || instance->component == nullptr || instance->removed ||
        g_runtimeApi == nullptr || g_runtimeApi->CallNetworkEvent == nullptr) {
        return;
    }
    if ((NetClassFlags(instance->classIndex) & 1) == 0) {
        return;
    }
    try {
        g_runtimeApi->CallNetworkEvent(instance->classIndex, instance->component, event, a, b,
                                       text != nullptr ? text : "");
    } catch (const std::exception& ex) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" 网络事件异常：") + ex.what());
    } catch (...) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" 网络事件抛出未知异常"));
    }
}

void NetEmitEventAll(int event, int a = 0, int b = 0, const char* text = nullptr) {
    if (g_componentRuntime == nullptr) {
        return;
    }
    std::vector<std::pair<int, RuntimeInstance*>> targets;
    for (auto& pointer : *g_componentRuntime) {
        RuntimeInstance& instance = *pointer;
        if (instance.removed || instance.component == nullptr ||
            (NetClassFlags(instance.classIndex) & 1) == 0) {
            continue;
        }
        targets.emplace_back(instance.classIndex, &instance);
    }
    for (auto& entry : targets) {
        RuntimeInstance* instance = entry.second;
        if (instance->removed || instance->component == nullptr) {
            continue;
        }
        NetCallEventOnInstance(instance, event, a, b, text);
    }
}

void NetEmitEventToObject(int objectId, int event, int a = 0, int b = 0) {
    for (RuntimeInstance* instance : NetObjectComponents(objectId)) {
        NetCallEventOnInstance(instance, event, a, b);
    }
}

std::string NetGetVarBlob(int classIndex, IE::Component* component, int variableIndex) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetNetworkVariableBlob == nullptr ||
        component == nullptr) {
        return {};
    }
    int size = 0;
    const char* data = g_runtimeApi->GetNetworkVariableBlob(classIndex, component, variableIndex,
                                                            &size);
    if (data == nullptr || size <= 0) {
        return {};
    }
    return std::string(data, static_cast<size_t>(size));
}

int NetClassNetworkVarCount(int classIndex) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetNetworkVariableCount == nullptr) {
        return 0;
    }
    return g_runtimeApi->GetNetworkVariableCount(classIndex);
}

void NetWriteFields(NetWriter& writer, RuntimeInstance* instance) {
    const int count = g_runtimeApi != nullptr && g_runtimeApi->GetFieldCount != nullptr
                          ? g_runtimeApi->GetFieldCount(instance->classIndex)
                          : 0;
    writer.I32(count);
    for (int f = 0; f < count; ++f) {
        const int type = g_runtimeApi->GetFieldType != nullptr
                             ? g_runtimeApi->GetFieldType(instance->classIndex, f)
                             : 0;
        writer.I32(type);
        if (type == static_cast<int>(ScriptFieldType::String)) {
            const char* text = g_runtimeApi->GetFieldString != nullptr
                                   ? g_runtimeApi->GetFieldString(instance->classIndex,
                                                                  instance->component, f)
                                   : nullptr;
            writer.Str(text != nullptr ? text : "");
        } else {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (g_runtimeApi->GetFieldValue != nullptr) {
                g_runtimeApi->GetFieldValue(instance->classIndex, instance->component, f,
                                            values);
            }
            for (double value : values) {
                writer.F64(value);
            }
        }
    }
}

void NetReadApplyFields(NetReader& reader, RuntimeInstance* instance) {
    const int count = reader.I32();
    if (!reader.ok || count < 0 || count > 4096) {
        reader.ok = false;
        return;
    }
    const int fieldCount =
        instance != nullptr && g_runtimeApi != nullptr && g_runtimeApi->GetFieldCount != nullptr
            ? g_runtimeApi->GetFieldCount(instance->classIndex)
            : 0;
    for (int f = 0; f < count; ++f) {
        const int type = reader.I32();
        if (!reader.ok) {
            return;
        }
        if (type == static_cast<int>(ScriptFieldType::String)) {
            const std::string text = reader.Str();
            if (reader.ok && instance != nullptr && f < fieldCount &&
                g_runtimeApi->SetFieldString != nullptr) {
                g_runtimeApi->SetFieldString(instance->classIndex, instance->component, f,
                                             text.c_str());
            }
        } else {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            for (double& value : values) {
                value = reader.F64();
            }
            if (reader.ok && instance != nullptr && f < fieldCount &&
                g_runtimeApi->SetFieldValue != nullptr) {
                g_runtimeApi->SetFieldValue(instance->classIndex, instance->component, f,
                                            values);
            }
        }
    }
}

void NetGetObjectTransformValue(int objectId, Vec3& position, Vec3& rotation, Vec3& scale) {
    IE::Transform* transform = GetOrCreateObjectTransform(objectId);
    if (transform != nullptr) {
        position = {transform->position.x, transform->position.y, transform->position.z};
        rotation = {transform->rotation.x, transform->rotation.y, transform->rotation.z};
        scale = {transform->scale.x, transform->scale.y, transform->scale.z};
        return;
    }
    if (g_runtimeDoc != nullptr) {
        if (const SceneObject* object = g_runtimeDoc->FindObject(objectId)) {
            position = object->transform.position;
            rotation = object->transform.rotation;
            scale = object->transform.scale;
            return;
        }
    }
    position = {};
    rotation = {};
    scale = {1.0f, 1.0f, 1.0f};
}

void NetSetObjectTransform(int objectId, int flags, const Vec3& position, const Vec3& rotation,
                           const Vec3& scale) {
    IE::Transform* transform = GetOrCreateObjectTransform(objectId);
    if (transform == nullptr) {
        return;
    }
    if ((flags & 1) != 0) {
        transform->position = {position.x, position.y, position.z};
    }
    if ((flags & 2) != 0) {
        transform->rotation = {rotation.x, rotation.y, rotation.z};
    }
    if ((flags & 4) != 0) {
        transform->scale = {scale.x, scale.y, scale.z};
    }
    if (g_runtimeDoc != nullptr) {
        if (SceneObject* object = g_runtimeDoc->FindObject(objectId)) {
            object->transform.position = {transform->position.x, transform->position.y,
                                          transform->position.z};
            object->transform.rotation = {transform->rotation.x, transform->rotation.y,
                                          transform->rotation.z};
            object->transform.scale = {transform->scale.x, transform->scale.y,
                                       transform->scale.z};
        }
    }
}

bool NetRpcExists(int classIndex, const std::string& method, int expectedKind) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetRpcCount == nullptr ||
        g_runtimeApi->GetRpcName == nullptr) {
        return false;
    }
    const int count = g_runtimeApi->GetRpcCount(classIndex);
    for (int r = 0; r < count; ++r) {
        const char* name = g_runtimeApi->GetRpcName(classIndex, r);
        if (name == nullptr || method != name) {
            continue;
        }
        if (expectedKind >= 0 && g_runtimeApi->GetRpcKind != nullptr &&
            g_runtimeApi->GetRpcKind(classIndex, r) != expectedKind) {
            return false;
        }
        return true;
    }
    return false;
}

void NetBroadcastToClients(const std::string& payload) {
    if (g_netServerRunning && !payload.empty()) {
        g_netServer.Broadcast(payload.data(), payload.size());
    }
}

bool NetSendToClient(int clientId, const std::string& payload) {
    if (!g_netServerRunning || clientId <= 0 || payload.empty()) {
        return false;
    }
    return g_netServer.Send(clientId, payload.data(), payload.size());
}

std::string NetBuildSpawnMessage(const NetObjectState& state) {
    NetWriter writer;
    writer.U8(netmsg::Spawn);
    writer.I32(state.networkId);
    writer.I32(state.owner);
    writer.Bool(state.dynamicObject);
    const SceneObject* object =
        g_runtimeDoc != nullptr ? g_runtimeDoc->FindObject(state.objectId) : nullptr;
    writer.Str(object != nullptr ? object->name : std::string());
    int parentNetId = -1;
    int parentObjectId = -1;
    if (object != nullptr && object->parentObjectId >= 0) {
        parentObjectId = object->parentObjectId;
        auto it = g_netIdByObject.find(parentObjectId);
        if (it != g_netIdByObject.end()) {
            parentNetId = it->second;
        }
    }
    writer.I32(parentNetId);
    writer.I32(parentObjectId);
    writer.Bool(object != nullptr ? object->visible : true);
    Vec3 position;
    Vec3 rotation;
    Vec3 scale;
    NetGetObjectTransformValue(state.objectId, position, rotation, scale);
    writer.F32(position.x);
    writer.F32(position.y);
    writer.F32(position.z);
    writer.F32(rotation.x);
    writer.F32(rotation.y);
    writer.F32(rotation.z);
    writer.F32(scale.x);
    writer.F32(scale.y);
    writer.F32(scale.z);
    const std::vector<RuntimeInstance*> components = NetObjectComponents(state.objectId);
    writer.I32(static_cast<int32_t>(components.size()));
    for (RuntimeInstance* instance : components) {
        writer.I32(instance->classIndex);
        writer.Str(instance->className);
        NetWriteFields(writer, instance);
        const int varCount = NetClassNetworkVarCount(instance->classIndex);
        writer.I32(varCount);
        for (int v = 0; v < varCount; ++v) {
            writer.Str(NetGetVarBlob(instance->classIndex, instance->component, v));
        }
    }
    return writer.data;
}

void NetRefreshServerBlobs(NetObjectState& state) {
    const std::vector<RuntimeInstance*> components = NetObjectComponents(state.objectId);
    state.serverBlobs.resize(components.size());
    for (size_t slot = 0; slot < components.size(); ++slot) {
        RuntimeInstance* instance = components[slot];
        const int varCount = NetClassNetworkVarCount(instance->classIndex);
        state.serverBlobs[slot].resize(static_cast<size_t>(varCount));
        for (int v = 0; v < varCount; ++v) {
            state.serverBlobs[slot][static_cast<size_t>(v)] =
                NetGetVarBlob(instance->classIndex, instance->component, v);
        }
    }
}

void NetCaptureServerTransform(NetObjectState& state) {
    NetGetObjectTransformValue(state.objectId, state.sentPosition, state.sentRotation,
                               state.sentScale);
    state.hasSentTransform = true;
}

void NetCaptureClientTransform(NetObjectState& state) {
    NetGetObjectTransformValue(state.objectId, state.clientPosition, state.clientRotation,
                               state.clientScale);
    state.hasClientSentTransform = true;
}

void NetClearState() {
    g_netObjects.clear();
    g_netIdByObject.clear();
    g_netSpawnOrder.clear();
    g_netInitialObjects.clear();
    g_netNextNetworkId = 1000000;
    g_netTickAccumulator = 0.0f;
}

bool NetServerSpawnObject(int objectId, int owner, bool autoSpawn);

bool NetServerSetOwner(int networkId, int newOwner) {
    auto it = g_netObjects.find(networkId);
    if (it == g_netObjects.end() || !NetIsServerSide()) {
        return false;
    }
    if (newOwner < 0) {
        newOwner = 0;
    }
    if (newOwner != 0 && !g_netServer.IsClientConnected(newOwner)) {
        g_netLastError = Tr("目标客户端未连接");
        return false;
    }
    const int previous = it->second.owner;
    if (previous == newOwner) {
        return true;
    }
    const int objectId = it->second.objectId;
    it->second.owner = newOwner;
    NetEmitEventToObject(objectId, 6, previous, newOwner);
    NetWriter writer;
    writer.U8(netmsg::Ownership);
    writer.I32(networkId);
    writer.I32(newOwner);
    NetBroadcastToClients(writer.data);
    return true;
}

bool NetServerDespawnObject(int objectId, bool destroyObject, bool emitEvents) {
    auto mapIt = g_netIdByObject.find(objectId);
    if (mapIt == g_netIdByObject.end()) {
        g_netLastError = Tr("对象未生成或不是网络对象");
        return false;
    }
    const int networkId = mapIt->second;
    if (emitEvents) {
        const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
        for (RuntimeInstance* instance : components) {
            NetCallEventOnInstance(instance, 1); // OnNetworkDespawn
        }
        for (RuntimeInstance* instance : components) {
            if (!instance->removed) {
                NetCallEventOnInstance(instance, 4); // OnStopServer
            }
        }
        if (NetIsClientSide()) {
            for (RuntimeInstance* instance : components) {
                if (!instance->removed) {
                    NetCallEventOnInstance(instance, 5); // OnStopClient (host)
                }
            }
        }
    }
    NetWriter writer;
    writer.U8(netmsg::Despawn);
    writer.I32(networkId);
    writer.Bool(destroyObject);
    NetBroadcastToClients(writer.data);
    g_netObjects.erase(networkId);
    g_netIdByObject.erase(objectId);
    g_netSpawnOrder.erase(std::remove(g_netSpawnOrder.begin(), g_netSpawnOrder.end(), networkId),
                          g_netSpawnOrder.end());
    if (destroyObject && g_runtimeDoc != nullptr && g_runtimeDoc->IsObject(objectId)) {
        PlayerApiDeleteObject(objectId);
    }
    return true;
}

bool NetServerSpawnObject(int objectId, int owner, bool autoSpawn) {
    (void)autoSpawn;
    if (!NetIsServerSide() || g_runtimeDoc == nullptr) {
        g_netLastError = Tr("只有服务器可以生成网络对象");
        return false;
    }
    if (g_netIdByObject.find(objectId) != g_netIdByObject.end()) {
        return true;
    }
    if (!g_runtimeDoc->IsObject(objectId)) {
        g_netLastError = Tr("要生成的对象不存在");
        return false;
    }
    if (owner < 0) {
        owner = 0;
    }
    if (owner != 0 && !g_netServer.IsClientConnected(owner)) {
        g_netLastError = Tr("目标客户端未连接");
        return false;
    }
    int networkId = -1;
    const bool sceneObject = g_netInitialObjects.count(objectId) != 0;
    if (sceneObject && g_netObjects.find(objectId) == g_netObjects.end()) {
        networkId = objectId;
    } else {
        while (g_netObjects.find(g_netNextNetworkId) != g_netObjects.end() ||
               g_netNextNetworkId < 1000000) {
            ++g_netNextNetworkId;
        }
        networkId = g_netNextNetworkId++;
    }
    NetObjectState state;
    state.networkId = networkId;
    state.objectId = objectId;
    state.owner = owner;
    state.dynamicObject = !sceneObject || networkId != objectId;
    auto inserted = g_netObjects.emplace(networkId, state);
    g_netIdByObject[objectId] = networkId;
    g_netSpawnOrder.push_back(networkId);
    NetRefreshServerBlobs(inserted.first->second);
    NetCaptureServerTransform(inserted.first->second);

    const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
    for (RuntimeInstance* instance : components) {
        NetCallEventOnInstance(instance, 2); // OnStartServer
    }
    if (NetIsClientSide()) {
        for (RuntimeInstance* instance : components) {
            if (!instance->removed) {
                NetCallEventOnInstance(instance, 3); // OnStartClient (host)
            }
        }
    }
    for (RuntimeInstance* instance : components) {
        if (!instance->removed) {
            NetCallEventOnInstance(instance, 0); // OnNetworkSpawn
        }
    }
    auto live = g_netObjects.find(networkId);
    if (live == g_netObjects.end()) {
        return true; // despawned from a lifecycle callback
    }
    NetRefreshServerBlobs(live->second);
    NetCaptureServerTransform(live->second);
    NetBroadcastToClients(NetBuildSpawnMessage(live->second));
    return true;
}

void NetClientHandleWelcome(NetReader& reader) {
    const int assignedId = reader.I32();
    const int tickRate = reader.I32();
    if (!reader.ok) {
        return;
    }
    g_netLocalClientId = assignedId;
    if (tickRate > 0) {
        g_netTickRate = std::clamp(tickRate, 1, 120);
    }
    g_netConnected = true;
    NetEmitEventAll(11); // OnConnectedToServer
}

void NetClientApplyVarBlob(int objectId, NetObjectState& state, int slot, int variableIndex,
                           const std::string& blob) {
    if (slot < 0 || variableIndex < 0) {
        return;
    }
    if (state.seenBlobs.size() <= static_cast<size_t>(slot)) {
        state.seenBlobs.resize(static_cast<size_t>(slot) + 1);
    }
    std::vector<std::string>& row = state.seenBlobs[static_cast<size_t>(slot)];
    if (row.size() <= static_cast<size_t>(variableIndex)) {
        row.resize(static_cast<size_t>(variableIndex) + 1);
    }
    if (row[static_cast<size_t>(variableIndex)] == blob) {
        return;
    }
    row[static_cast<size_t>(variableIndex)] = blob;
    RuntimeInstance* instance = NetComponentBySlot(objectId, slot);
    if (instance == nullptr || g_runtimeApi == nullptr ||
        g_runtimeApi->SetNetworkVariableBlob == nullptr) {
        return;
    }
    try {
        g_runtimeApi->SetNetworkVariableBlob(instance->classIndex, instance->component,
                                             variableIndex, blob.data(),
                                             static_cast<int>(blob.size()));
    } catch (const std::exception& ex) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" 网络变量回调异常：") + ex.what());
    } catch (...) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" 网络变量回调抛出未知异常"));
    }
}

void NetClientHandleSpawn(NetReader& reader) {
    const int networkId = reader.I32();
    const int owner = reader.I32();
    const bool dynamicObject = reader.Bool();
    const std::string name = reader.Str();
    const int parentNetId = reader.I32();
    const int parentObjectId = reader.I32();
    const bool visible = reader.Bool();
    const float px = reader.F32();
    const float py = reader.F32();
    const float pz = reader.F32();
    const float rx = reader.F32();
    const float ry = reader.F32();
    const float rz = reader.F32();
    const float sx = reader.F32();
    const float sy = reader.F32();
    const float sz = reader.F32();
    const int componentCount = reader.I32();
    if (!reader.ok || networkId < 0 || componentCount < 0 || componentCount > 4096 ||
        g_runtimeDoc == nullptr) {
        return;
    }
    if (g_netObjects.find(networkId) != g_netObjects.end()) {
        // Already known: ignore duplicate spawn.
        return;
    }
    int objectId = -1;
    if (!dynamicObject && g_runtimeDoc->IsObject(networkId)) {
        objectId = networkId;
    } else {
        int parentLocal = -1;
        if (parentNetId >= 0) {
            auto parentIt = g_netObjects.find(parentNetId);
            if (parentIt != g_netObjects.end()) {
                parentLocal = parentIt->second.objectId;
            }
        }
        if (parentLocal < 0 && parentObjectId >= 0 &&
            g_runtimeDoc->IsObject(parentObjectId)) {
            parentLocal = parentObjectId;
        }
        objectId = PlayerApiCreateObject(name.c_str(), parentLocal,
                                         g_runtimeDoc->RootCollection());
        if (objectId < 0) {
            NetLog(std::string(Tr("无法在客户端创建网络对象：")) + name);
            return;
        }
        std::string renameError;
        g_runtimeDoc->RenameObject(objectId, name, renameError);
    }
    PlayerApiSetObjectVisible(objectId, visible);
    NetSetObjectTransform(objectId, 7, {px, py, pz}, {rx, ry, rz}, {sx, sy, sz});

    NetObjectState state;
    state.networkId = networkId;
    state.objectId = objectId;
    state.owner = owner;
    state.dynamicObject = dynamicObject;

    std::set<RuntimeInstance*> used;
    for (int slot = 0; slot < componentCount; ++slot) {
        const int classIndex = reader.I32();
        const std::string className = reader.Str();
        if (!reader.ok) {
            return;
        }
        std::vector<RuntimeInstance*> existing = NetObjectComponents(objectId);
        RuntimeInstance* target = nullptr;
        if (slot < static_cast<int>(existing.size()) &&
            existing[static_cast<size_t>(slot)]->className == className &&
            used.count(existing[static_cast<size_t>(slot)]) == 0) {
            target = existing[static_cast<size_t>(slot)];
        }
        if (target == nullptr) {
            for (RuntimeInstance* candidate : existing) {
                if (used.count(candidate) == 0 && candidate->className == className) {
                    target = candidate;
                    break;
                }
            }
        }
        if (target == nullptr) {
            IE::Component* component = PlayerApiAddScriptComponent(objectId, className.c_str());
            if (component != nullptr) {
                target = FindRuntimeInstance(component);
            }
        }
        (void)classIndex;
        if (target != nullptr) {
            used.insert(target);
        }
        NetReadApplyFields(reader, target);
        if (!reader.ok) {
            return;
        }
        const int varCount = reader.I32();
        if (!reader.ok || varCount < 0 || varCount > 4096) {
            return;
        }
        std::vector<std::string> blobs;
        blobs.reserve(static_cast<size_t>(varCount));
        for (int v = 0; v < varCount; ++v) {
            blobs.push_back(reader.Str());
            if (!reader.ok) {
                return;
            }
        }
        if (target != nullptr && g_runtimeApi != nullptr &&
            g_runtimeApi->SetNetworkVariableBlob != nullptr) {
            // Store the blob first so the setter's change callback does not
            // trigger a redundant update comparison.
            while (state.seenBlobs.size() <= static_cast<size_t>(slot)) {
                state.seenBlobs.emplace_back();
            }
            state.seenBlobs[static_cast<size_t>(slot)] = blobs;
            for (int v = 0; v < varCount; ++v) {
                try {
                    g_runtimeApi->SetNetworkVariableBlob(
                        target->classIndex, target->component, v,
                        blobs[static_cast<size_t>(v)].data(),
                        static_cast<int>(blobs[static_cast<size_t>(v)].size()));
                } catch (...) {
                }
            }
        } else {
            while (state.seenBlobs.size() <= static_cast<size_t>(slot)) {
                state.seenBlobs.emplace_back();
            }
            state.seenBlobs[static_cast<size_t>(slot)] = blobs;
        }
    }
    NetCaptureClientTransform(state);
    NetObjectState& stored = g_netObjects.emplace(networkId, std::move(state)).first->second;
    g_netIdByObject[objectId] = networkId;
    g_netSpawnOrder.push_back(networkId);

    const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
    for (RuntimeInstance* instance : components) {
        NetCallEventOnInstance(instance, 3); // OnStartClient
    }
    for (RuntimeInstance* instance : components) {
        if (!instance->removed) {
            NetCallEventOnInstance(instance, 0); // OnNetworkSpawn
        }
    }
    (void)stored;
}

void NetClientHandleDespawn(NetReader& reader) {
    const int networkId = reader.I32();
    const bool destroyObject = reader.Bool();
    if (!reader.ok) {
        return;
    }
    auto it = g_netObjects.find(networkId);
    if (it == g_netObjects.end()) {
        return;
    }
    const int objectId = it->second.objectId;
    const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
    for (RuntimeInstance* instance : components) {
        NetCallEventOnInstance(instance, 1); // OnNetworkDespawn
    }
    for (RuntimeInstance* instance : components) {
        if (!instance->removed) {
            NetCallEventOnInstance(instance, 5); // OnStopClient
        }
    }
    g_netObjects.erase(it);
    g_netIdByObject.erase(objectId);
    g_netSpawnOrder.erase(std::remove(g_netSpawnOrder.begin(), g_netSpawnOrder.end(), networkId),
                          g_netSpawnOrder.end());
    if (destroyObject && g_runtimeDoc != nullptr && g_runtimeDoc->IsObject(objectId)) {
        PlayerApiDeleteObject(objectId);
    }
}

void NetClientHandleObjectUpdate(NetReader& reader) {
    const int networkId = reader.I32();
    const uint8_t transformFlags = reader.U8();
    Vec3 position;
    Vec3 rotation;
    Vec3 scale;
    if ((transformFlags & 1) != 0) {
        position.x = reader.F32();
        position.y = reader.F32();
        position.z = reader.F32();
    }
    if ((transformFlags & 2) != 0) {
        rotation.x = reader.F32();
        rotation.y = reader.F32();
        rotation.z = reader.F32();
    }
    if ((transformFlags & 4) != 0) {
        scale.x = reader.F32();
        scale.y = reader.F32();
        scale.z = reader.F32();
    }
    const int varCount = reader.I32();
    if (!reader.ok || varCount < 0 || varCount > 4096) {
        return;
    }
    struct VarUpdate {
        int slot = 0;
        int variable = 0;
        std::string blob;
    };
    std::vector<VarUpdate> updates;
    updates.reserve(static_cast<size_t>(varCount));
    for (int i = 0; i < varCount; ++i) {
        VarUpdate update;
        update.slot = reader.I32();
        update.variable = reader.I32();
        update.blob = reader.Str();
        if (!reader.ok) {
            return;
        }
        updates.push_back(std::move(update));
    }
    auto it = g_netObjects.find(networkId);
    if (it == g_netObjects.end()) {
        return;
    }
    NetObjectState& state = it->second;
    const int objectId = state.objectId;
    if (g_runtimeDoc == nullptr || !g_runtimeDoc->IsObject(objectId)) {
        return;
    }
    const bool isLocalOwner = g_netRole == 2 && state.owner == g_netLocalClientId;
    if (transformFlags != 0) {
        if (!isLocalOwner) {
            NetSetObjectTransform(objectId, transformFlags, position, rotation, scale);
            NetCaptureClientTransform(state);
        }
    }
    for (const VarUpdate& update : updates) {
        NetClientApplyVarBlob(objectId, state, update.slot, update.variable, update.blob);
    }
}

void NetClientHandleOwnership(NetReader& reader) {
    const int networkId = reader.I32();
    const int newOwner = reader.I32();
    if (!reader.ok) {
        return;
    }
    auto it = g_netObjects.find(networkId);
    if (it == g_netObjects.end()) {
        return;
    }
    const int previous = it->second.owner;
    it->second.owner = newOwner;
    if (newOwner == g_netLocalClientId) {
        NetCaptureClientTransform(it->second);
    }
    if (previous != newOwner) {
        NetEmitEventToObject(it->second.objectId, 6, previous, newOwner);
    }
}

void NetClientHandleRpc(NetReader& reader, int expectedKind) {
    const int networkId = reader.I32();
    const int classIndex = reader.I32();
    const int slot = reader.I32();
    const std::string method = reader.Str();
    const std::string payload = reader.Bytes();
    if (!reader.ok) {
        return;
    }
    auto it = g_netObjects.find(networkId);
    if (it == g_netObjects.end()) {
        return;
    }
    RuntimeInstance* instance = NetComponentBySlot(it->second.objectId, slot);
    if (instance == nullptr || instance->classIndex != classIndex ||
        g_runtimeApi == nullptr || g_runtimeApi->CallRpc == nullptr) {
        return;
    }
    if (!NetRpcExists(classIndex, method, expectedKind)) {
        return;
    }
    try {
        g_runtimeApi->CallRpc(classIndex, instance->component, method.c_str(), payload.data(),
                              static_cast<int>(payload.size()));
    } catch (const std::exception& ex) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" RPC 异常：") + ex.what());
    } catch (...) {
        NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" RPC 抛出未知异常"));
    }
}

void NetClientHandleDisconnect(const char* reason) {
    if (g_netRole != 2) {
        return;
    }
    std::vector<int> dynamicIds;
    for (auto& entry : g_netObjects) {
        if (entry.second.dynamicObject) {
            dynamicIds.push_back(entry.second.objectId);
        }
    }
    const std::vector<int> order = g_netSpawnOrder;
    for (int networkId : order) {
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            continue;
        }
        const int objectId = it->second.objectId;
        const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
        for (RuntimeInstance* instance : components) {
            NetCallEventOnInstance(instance, 1); // OnNetworkDespawn
        }
        for (RuntimeInstance* instance : components) {
            if (!instance->removed) {
                NetCallEventOnInstance(instance, 5); // OnStopClient
            }
        }
    }
    g_netObjects.clear();
    g_netIdByObject.clear();
    g_netSpawnOrder.clear();
    g_netLocalClientId = 0;
    g_netConnected = false;
    g_netRole = 0;
    g_netPort = 0;
    g_netClient.Disconnect();
    NetEmitEventAll(12, 0, 0, reason); // OnDisconnectedFromServer
    for (int objectId : dynamicIds) {
        if (g_runtimeDoc != nullptr && g_runtimeDoc->IsObject(objectId)) {
            PlayerApiDeleteObject(objectId);
        }
    }
}

void NetServerHandleClientDisconnected(int clientId) {
    if (!NetIsServerSide() || clientId <= 0) {
        return;
    }
    std::vector<int> changedObjects;
    for (auto& entry : g_netObjects) {
        if (entry.second.owner == clientId) {
            changedObjects.push_back(entry.first);
        }
    }
    for (int networkId : changedObjects) {
        NetServerSetOwner(networkId, 0);
    }
    NetEmitEventAll(10, clientId); // OnClientDisconnected
    NetLog(std::string(Tr("客户端断开连接：")) + std::to_string(clientId));
}

void NetServerHandleMessage(int clientId, const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) {
        return;
    }
    NetReader reader(bytes.data(), bytes.size());
    const uint8_t type = reader.U8();
    if (type == netmsg::Hello) {
        return;
    }
    if (type == netmsg::RequestOwnership) {
        const int networkId = reader.I32();
        if (!reader.ok) {
            return;
        }
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            return;
        }
        if (it->second.owner == clientId || it->second.owner == 0) {
            NetServerSetOwner(networkId, clientId);
        }
        return;
    }
    if (type == netmsg::ServerRpc) {
        const int networkId = reader.I32();
        const int classIndex = reader.I32();
        const int slot = reader.I32();
        const std::string method = reader.Str();
        const std::string payload = reader.Bytes();
        if (!reader.ok) {
            return;
        }
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            return;
        }
        const int objectId = it->second.objectId;
        if (NetObjectRequiresOwnership(objectId) && it->second.owner != clientId) {
            NetLog(std::string(Tr("拒绝未拥有对象的 ServerRpc：")) + method);
            return;
        }
        RuntimeInstance* instance = NetComponentBySlot(objectId, slot);
        if (instance == nullptr || instance->classIndex != classIndex ||
            g_runtimeApi == nullptr || g_runtimeApi->CallRpc == nullptr) {
            return;
        }
        if (!NetRpcExists(classIndex, method, 0)) {
            return;
        }
        try {
            g_runtimeApi->CallRpc(classIndex, instance->component, method.c_str(),
                                  payload.data(), static_cast<int>(payload.size()));
        } catch (const std::exception& ex) {
            NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" ServerRpc 异常：") + ex.what());
        } catch (...) {
            NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" ServerRpc 抛出未知异常"));
        }
        return;
    }
    if (type == netmsg::ClientTransform) {
        const int networkId = reader.I32();
        const uint8_t flags = reader.U8();
        Vec3 position;
        Vec3 rotation;
        Vec3 scale;
        if ((flags & 1) != 0) {
            position.x = reader.F32();
            position.y = reader.F32();
            position.z = reader.F32();
        }
        if ((flags & 2) != 0) {
            rotation.x = reader.F32();
            rotation.y = reader.F32();
            rotation.z = reader.F32();
        }
        if ((flags & 4) != 0) {
            scale.x = reader.F32();
            scale.y = reader.F32();
            scale.z = reader.F32();
        }
        if (!reader.ok) {
            return;
        }
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end() || it->second.owner != clientId) {
            return;
        }
        NetSetObjectTransform(it->second.objectId, flags, position, rotation, scale);
        return;
    }
}

void NetServerPoll() {
    if (!g_netServerRunning) {
        return;
    }
    std::vector<int> connected;
    std::vector<int> disconnected;
    std::vector<std::pair<int, std::vector<uint8_t>>> messages;
    g_netServer.Poll(connected, disconnected, messages);

    for (int clientId : connected) {
        NetWriter welcome;
        welcome.U8(netmsg::Welcome);
        welcome.I32(clientId);
        welcome.I32(g_netTickRate);
        NetSendToClient(clientId, welcome.data);
        const std::vector<int> order = g_netSpawnOrder;
        for (int networkId : order) {
            auto it = g_netObjects.find(networkId);
            if (it != g_netObjects.end()) {
                NetSendToClient(clientId, NetBuildSpawnMessage(it->second));
            }
        }
        NetLog(std::string(Tr("客户端已连接：")) + std::to_string(clientId));
        NetEmitEventAll(9, clientId); // OnClientConnected
    }
    for (const auto& message : messages) {
        if (g_netServer.IsClientConnected(message.first) ||
            std::find(connected.begin(), connected.end(), message.first) != connected.end()) {
            NetServerHandleMessage(message.first, message.second);
        }
    }
    for (int clientId : disconnected) {
        NetServerHandleClientDisconnected(clientId);
    }
}

void NetClientPoll() {
    if (g_netRole != 2) {
        return;
    }
    std::vector<std::vector<uint8_t>> messages;
    bool disconnected = false;
    g_netClient.Poll(messages, disconnected);
    for (const std::vector<uint8_t>& bytes : messages) {
        if (bytes.empty()) {
            continue;
        }
        NetReader reader(bytes.data(), bytes.size());
        const uint8_t type = reader.U8();
        switch (type) {
        case netmsg::Welcome:
            NetClientHandleWelcome(reader);
            break;
        case netmsg::Spawn:
            NetClientHandleSpawn(reader);
            break;
        case netmsg::Despawn:
            NetClientHandleDespawn(reader);
            break;
        case netmsg::ObjectUpdate:
            NetClientHandleObjectUpdate(reader);
            break;
        case netmsg::Ownership:
            NetClientHandleOwnership(reader);
            break;
        case netmsg::ClientRpc:
            NetClientHandleRpc(reader, 1);
            break;
        case netmsg::TargetRpc:
            NetClientHandleRpc(reader, 2);
            break;
        default:
            break;
        }
        if (g_netRole != 2) {
            return;
        }
    }
    if (disconnected || !g_netClient.Connected()) {
        NetClientHandleDisconnect(Tr("与服务器断开连接"));
    }
}

void NetServerTick() {
    if (!NetIsServerSide() || !g_runtimeDoc) {
        return;
    }
    const std::vector<int> order = g_netSpawnOrder;
    for (int networkId : order) {
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            continue;
        }
        const int objectId = it->second.objectId;
        if (!g_runtimeDoc->IsObject(objectId)) {
            NetWriter writer;
            writer.U8(netmsg::Despawn);
            writer.I32(networkId);
            writer.Bool(true);
            NetBroadcastToClients(writer.data);
            g_netObjects.erase(it);
            g_netIdByObject.erase(objectId);
            g_netSpawnOrder.erase(
                std::remove(g_netSpawnOrder.begin(), g_netSpawnOrder.end(), networkId),
                g_netSpawnOrder.end());
            continue;
        }
        NetObjectState& state = it->second;
        const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
        if (state.serverBlobs.size() != components.size()) {
            state.serverBlobs.resize(components.size());
        }
        struct VarUpdate {
            int slot = 0;
            int variable = 0;
            std::string blob;
        };
        std::vector<VarUpdate> updates;
        for (size_t slot = 0; slot < components.size(); ++slot) {
            RuntimeInstance* instance = components[slot];
            const int varCount = NetClassNetworkVarCount(instance->classIndex);
            std::vector<std::string>& row = state.serverBlobs[slot];
            if (row.size() != static_cast<size_t>(varCount)) {
                row.resize(static_cast<size_t>(varCount));
            }
            for (int v = 0; v < varCount; ++v) {
                std::string blob = NetGetVarBlob(instance->classIndex, instance->component, v);
                if (row[static_cast<size_t>(v)] == blob) {
                    continue;
                }
                row[static_cast<size_t>(v)] = blob;
                VarUpdate update;
                update.slot = static_cast<int>(slot);
                update.variable = v;
                update.blob = std::move(blob);
                updates.push_back(std::move(update));
            }
        }
        int transformFlags = 0;
        const int syncFlags = NetObjectSyncFlags(objectId);
        Vec3 currentPos;
        Vec3 currentRot;
        Vec3 currentScale;
        NetGetObjectTransformValue(objectId, currentPos, currentRot, currentScale);
        if (!state.hasSentTransform) {
            transformFlags = syncFlags & 7;
        } else {
            if ((syncFlags & 1) != 0 &&
                (currentPos.x != state.sentPosition.x || currentPos.y != state.sentPosition.y ||
                 currentPos.z != state.sentPosition.z)) {
                transformFlags |= 1;
            }
            if ((syncFlags & 2) != 0 &&
                (currentRot.x != state.sentRotation.x || currentRot.y != state.sentRotation.y ||
                 currentRot.z != state.sentRotation.z)) {
                transformFlags |= 2;
            }
            if ((syncFlags & 4) != 0 &&
                (currentScale.x != state.sentScale.x ||
                 currentScale.y != state.sentScale.y ||
                 currentScale.z != state.sentScale.z)) {
                transformFlags |= 4;
            }
        }
        if (transformFlags != 0 || !state.hasSentTransform) {
            state.sentPosition = currentPos;
            state.sentRotation = currentRot;
            state.sentScale = currentScale;
            state.hasSentTransform = true;
        }
        if (updates.empty() && transformFlags == 0) {
            continue;
        }
        NetWriter writer;
        writer.U8(netmsg::ObjectUpdate);
        writer.I32(networkId);
        writer.U8(static_cast<uint8_t>(transformFlags));
        if ((transformFlags & 1) != 0) {
            writer.F32(currentPos.x);
            writer.F32(currentPos.y);
            writer.F32(currentPos.z);
        }
        if ((transformFlags & 2) != 0) {
            writer.F32(currentRot.x);
            writer.F32(currentRot.y);
            writer.F32(currentRot.z);
        }
        if ((transformFlags & 4) != 0) {
            writer.F32(currentScale.x);
            writer.F32(currentScale.y);
            writer.F32(currentScale.z);
        }
        writer.I32(static_cast<int32_t>(updates.size()));
        for (const VarUpdate& update : updates) {
            writer.I32(update.slot);
            writer.I32(update.variable);
            writer.Str(update.blob);
        }
        NetBroadcastToClients(writer.data);
        if (NetIsClientSide() && !updates.empty() && g_runtimeApi != nullptr &&
            g_runtimeApi->SetNetworkVariableBlob != nullptr) {
            // Host local client shares the server component: invoke local
            // change callbacks for variables that changed on the server.
            for (const VarUpdate& update : updates) {
                auto live = g_netObjects.find(networkId);
                if (live == g_netObjects.end() ||
                    !g_runtimeDoc->IsObject(live->second.objectId)) {
                    break;
                }
                RuntimeInstance* instance =
                    NetComponentBySlot(live->second.objectId, update.slot);
                if (instance == nullptr) {
                    continue;
                }
                try {
                    g_runtimeApi->SetNetworkVariableBlob(
                        instance->classIndex, instance->component, update.variable,
                        update.blob.data(), static_cast<int>(update.blob.size()));
                } catch (...) {
                }
                if (g_netObjects.find(networkId) == g_netObjects.end()) {
                    break;
                }
            }
        }
    }
}

void NetClientTick() {
    if (g_netRole != 2 || !g_netClient.Connected() || g_runtimeDoc == nullptr ||
        g_netLocalClientId <= 0) {
        return;
    }
    const std::vector<int> order = g_netSpawnOrder;
    for (int networkId : order) {
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            continue;
        }
        NetObjectState& state = it->second;
        if (state.owner != g_netLocalClientId) {
            continue;
        }
        if (!g_runtimeDoc->IsObject(state.objectId)) {
            continue;
        }
        const int syncFlags = NetObjectSyncFlags(state.objectId);
        if ((syncFlags & 7) == 0) {
            continue;
        }
        Vec3 currentPos;
        Vec3 currentRot;
        Vec3 currentScale;
        NetGetObjectTransformValue(state.objectId, currentPos, currentRot, currentScale);
        int flags = 0;
        if (!state.hasClientSentTransform) {
            flags = syncFlags & 7;
        } else {
            if ((syncFlags & 1) != 0 &&
                (currentPos.x != state.clientPosition.x ||
                 currentPos.y != state.clientPosition.y ||
                 currentPos.z != state.clientPosition.z)) {
                flags |= 1;
            }
            if ((syncFlags & 2) != 0 &&
                (currentRot.x != state.clientRotation.x ||
                 currentRot.y != state.clientRotation.y ||
                 currentRot.z != state.clientRotation.z)) {
                flags |= 2;
            }
            if ((syncFlags & 4) != 0 &&
                (currentScale.x != state.clientScale.x ||
                 currentScale.y != state.clientScale.y ||
                 currentScale.z != state.clientScale.z)) {
                flags |= 4;
            }
        }
        if (flags == 0) {
            continue;
        }
        state.clientPosition = currentPos;
        state.clientRotation = currentRot;
        state.clientScale = currentScale;
        state.hasClientSentTransform = true;
        NetWriter writer;
        writer.U8(netmsg::ClientTransform);
        writer.I32(networkId);
        writer.U8(static_cast<uint8_t>(flags));
        if ((flags & 1) != 0) {
            writer.F32(currentPos.x);
            writer.F32(currentPos.y);
            writer.F32(currentPos.z);
        }
        if ((flags & 2) != 0) {
            writer.F32(currentRot.x);
            writer.F32(currentRot.y);
            writer.F32(currentRot.z);
        }
        if ((flags & 4) != 0) {
            writer.F32(currentScale.x);
            writer.F32(currentScale.y);
            writer.F32(currentScale.z);
        }
        g_netClient.Send(writer.data.data(), writer.data.size());
    }
}

void NetDispatchNetworkTick(float dt) {
    if (g_netRole == 0) {
        return;
    }
    float value = dt;
    int bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const std::vector<int> order = g_netSpawnOrder;
    for (int networkId : order) {
        auto it = g_netObjects.find(networkId);
        if (it == g_netObjects.end()) {
            continue;
        }
        const int objectId = it->second.objectId;
        const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
        for (RuntimeInstance* instance : components) {
            NetCallEventOnInstance(instance, 14, bits); // OnNetworkTick
        }
    }
}

void PlayerNetTick(float dt) {
    if (g_netRole == 0) {
        return;
    }
    if (NetIsServerSide()) {
        NetServerPoll();
    }
    if (g_netRole == 2) {
        NetClientPoll();
    }
    if (g_netRole == 0) {
        return;
    }
    const float interval = 1.0f / static_cast<float>(std::clamp(g_netTickRate, 1, 120));
    g_netTickAccumulator += dt;
    int steps = 0;
    while (g_netTickAccumulator >= interval && steps < 4) {
        g_netTickAccumulator -= interval;
        if (NetIsServerSide()) {
            NetServerTick();
        }
        if (g_netRole == 2) {
            NetClientTick();
        }
        if (g_netRole != 0) {
            NetDispatchNetworkTick(interval);
        }
        ++steps;
    }
    if (g_netTickAccumulator > interval * 4.0f) {
        g_netTickAccumulator = 0.0f;
    }
}

void NetShutdownInternal(bool destroyRuntimeSide) {
    if (g_netShuttingDown || g_netRole == 0) {
        return;
    }
    g_netShuttingDown = true;
    const int role = g_netRole;
    if (role == 1 || role == 3) {
        const std::vector<int> order = g_netSpawnOrder;
        for (int networkId : order) {
            auto it = g_netObjects.find(networkId);
            if (it == g_netObjects.end()) {
                continue;
            }
            const int objectId = it->second.objectId;
            const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
            for (RuntimeInstance* instance : components) {
                NetCallEventOnInstance(instance, 1); // OnNetworkDespawn
            }
            for (RuntimeInstance* instance : components) {
                if (!instance->removed) {
                    NetCallEventOnInstance(instance, 4); // OnStopServer
                }
            }
            if (role == 3) {
                for (RuntimeInstance* instance : components) {
                    if (!instance->removed) {
                        NetCallEventOnInstance(instance, 5); // OnStopClient (host)
                    }
                }
            }
        }
        g_netObjects.clear();
        g_netIdByObject.clear();
        g_netSpawnOrder.clear();
        g_netServer.Stop();
        g_netServerRunning = false;
        if (role == 3) {
            NetEmitEventAll(12); // OnDisconnectedFromServer (host local client)
        }
        NetEmitEventAll(8); // OnServerStopped
    } else if (role == 2) {
        std::vector<int> dynamicIds;
        const std::vector<int> order = g_netSpawnOrder;
        for (int networkId : order) {
            auto it = g_netObjects.find(networkId);
            if (it == g_netObjects.end()) {
                continue;
            }
            if (it->second.dynamicObject) {
                dynamicIds.push_back(it->second.objectId);
            }
            const int objectId = it->second.objectId;
            const std::vector<RuntimeInstance*> components = NetObjectComponents(objectId);
            for (RuntimeInstance* instance : components) {
                NetCallEventOnInstance(instance, 1); // OnNetworkDespawn
            }
            for (RuntimeInstance* instance : components) {
                if (!instance->removed) {
                    NetCallEventOnInstance(instance, 5); // OnStopClient
                }
            }
        }
        g_netObjects.clear();
        g_netIdByObject.clear();
        g_netSpawnOrder.clear();
        g_netClient.Disconnect();
        NetEmitEventAll(12); // OnDisconnectedFromServer
        if (!destroyRuntimeSide) {
            for (int objectId : dynamicIds) {
                if (g_runtimeDoc != nullptr && g_runtimeDoc->IsObject(objectId)) {
                    PlayerApiDeleteObject(objectId);
                }
            }
        }
    }
    g_netRole = 0;
    g_netConnected = false;
    g_netLocalClientId = 0;
    g_netPort = 0;
    g_netTickAccumulator = 0.0f;
    g_netInitialObjects.clear();
    g_netNextNetworkId = 1000000;
    g_netShuttingDown = false;
}

void PlayerNetShutdownRuntime(bool destroyRuntimeSide) { NetShutdownInternal(destroyRuntimeSide); }

bool PlayerNetStartServerInternal(int port, int maxConnections, bool host) {
    if (g_netRole != 0) {
        NetShutdownInternal(false);
    }
    g_netLastError.clear();
    if (port < 0 || port > 65535) {
        g_netLastError = Tr("端口超出范围");
        return false;
    }
    maxConnections = std::clamp(maxConnections <= 0 ? 16 : maxConnections, 1, 64);
    std::string error;
    if (!g_netServer.Start(static_cast<std::uint16_t>(port), maxConnections, &error)) {
        g_netLastError = error.empty() ? std::string(Tr("无法启动服务器")) : error;
        NetLog(g_netLastError);
        return false;
    }
    NetClearState();
    g_netRole = host ? 3 : 1;
    g_netServerRunning = true;
    g_netConnected = true;
    g_netPort = static_cast<int>(g_netServer.Port());
    g_netAddress = "0.0.0.0";
    g_netLocalClientId = 0;
    g_netTickRate = std::clamp(g_netTickRate, 1, 120);
    if (g_runtimeDoc != nullptr) {
        for (const SceneObject& object : g_runtimeDoc->Objects()) {
            g_netInitialObjects.insert(object.id);
        }
    }
    NetLog(std::string(host ? Tr("主机已启动，端口 ") : Tr("服务器已启动，端口 ")) +
           std::to_string(g_netPort));
    NetEmitEventAll(7); // OnServerStarted

    std::vector<int> sceneIds;
    if (g_runtimeDoc != nullptr) {
        for (const SceneObject& object : g_runtimeDoc->Objects()) {
            sceneIds.push_back(object.id);
        }
    }
    for (int objectId : sceneIds) {
        if (g_netRole == 0) {
            return true;
        }
        if (!NetObjectHasNetworkBehaviour(objectId)) {
            continue;
        }
        if (g_netIdByObject.find(objectId) != g_netIdByObject.end()) {
            continue;
        }
        NetServerSpawnObject(objectId, 0, true);
    }
    if (host && g_netRole == 3) {
        NetEmitEventAll(11); // OnConnectedToServer (host local client)
    }
    return true;
}

bool PlayerNetStartServer(int port, int maxConnections) {
    return PlayerNetStartServerInternal(port, maxConnections, false);
}

bool PlayerNetStartHost(int port, int maxConnections) {
    return PlayerNetStartServerInternal(port, maxConnections, true);
}

bool PlayerNetStartClient(const char* address, int port) {
    if (g_netRole != 0) {
        NetShutdownInternal(false);
    }
    g_netLastError.clear();
    if (port <= 0 || port > 65535) {
        g_netLastError = Tr("端口超出范围");
        return false;
    }
    const std::string hostAddress =
        address != nullptr && address[0] != '\0' ? std::string(address) : std::string("127.0.0.1");
    std::string error;
    if (!g_netClient.Connect(hostAddress.c_str(), static_cast<std::uint16_t>(port), &error)) {
        g_netLastError = error.empty() ? std::string(Tr("连接服务器失败")) : error;
        NetLog(g_netLastError);
        return false;
    }
    NetClearState();
    g_netRole = 2;
    g_netConnected = true;
    g_netLocalClientId = 0;
    g_netPort = port;
    g_netAddress = hostAddress;
    NetLog(std::string(Tr("正在连接服务器 ")) + hostAddress + ":" + std::to_string(port));
    NetWriter hello;
    hello.U8(netmsg::Hello);
    hello.I32(1);
    g_netClient.Send(hello.data.data(), hello.data.size());
    return true;
}

void PlayerNetShutdown() {
    if (g_netShuttingDown) {
        return;
    }
    NetShutdownInternal(false);
}

void PlayerNetResetRuntime() {
    g_netServer.Stop();
    g_netClient.Disconnect();
    g_netRole = 0;
    g_netServerRunning = false;
    g_netConnected = false;
    g_netShuttingDown = false;
    g_netLocalClientId = 0;
    g_netPort = 0;
    g_netAddress = "127.0.0.1";
    g_netTickRate = 20;
    g_netLastError.clear();
    NetClearState();
}

int PlayerNetGetComponentObjectId(IE::Component* component) {
    RuntimeInstance* instance = FindRuntimeInstance(component);
    return instance != nullptr ? instance->objectId : -1;
}

int PlayerNetGetRole() { return g_netRole; }
bool PlayerNetIsServer() { return g_netRole == 1 || g_netRole == 3; }
bool PlayerNetIsClient() { return g_netRole == 2 || g_netRole == 3; }
bool PlayerNetIsHost() { return g_netRole == 3; }
bool PlayerNetIsRunning() { return g_netRole != 0; }
bool PlayerNetIsConnected() { return g_netRole != 0 && g_netConnected; }
int PlayerNetGetLocalClientId() {
    return g_netRole == 0 ? -1 : g_netLocalClientId;
}
int PlayerNetGetPort() { return g_netPort; }
const char* PlayerNetGetServerAddress() { return g_netAddress.c_str(); }
int PlayerNetGetTickRate() { return g_netTickRate; }
bool PlayerNetSetTickRate(int tickRate) {
    if (tickRate < 1 || tickRate > 120) {
        return false;
    }
    g_netTickRate = tickRate;
    return true;
}

int PlayerNetGetConnectionCount() {
    if (g_netRole == 1 || g_netRole == 3) {
        return static_cast<int>(g_netServer.Clients().size()) + (g_netRole == 3 ? 1 : 0);
    }
    return (g_netRole == 2 && g_netClient.Connected()) ? 1 : 0;
}

int PlayerNetGetConnectionIds(int* out, int capacity) {
    if (out == nullptr || capacity <= 0) {
        return 0;
    }
    int count = 0;
    if (g_netRole == 3) {
        out[count++] = 0;
    }
    if (g_netRole == 1 || g_netRole == 3) {
        const std::vector<int> clients = g_netServer.Clients();
        for (int id : clients) {
            if (count >= capacity) {
                break;
            }
            out[count++] = id;
        }
    } else if (g_netRole == 2 && g_netConnected && count < capacity) {
        out[count++] = g_netLocalClientId;
    }
    return count;
}

bool PlayerNetIsClientConnected(int clientId) {
    if (g_netRole == 0) {
        return false;
    }
    if (clientId == 0) {
        return g_netRole == 3 || g_netRole == 1;
    }
    if (g_netRole == 1 || g_netRole == 3) {
        return g_netServer.IsClientConnected(clientId);
    }
    return g_netRole == 2 && g_netLocalClientId == clientId && g_netConnected;
}

void PlayerNetDisconnectClient(int clientId) {
    if (!NetIsServerSide() || clientId <= 0) {
        return;
    }
    if (!g_netServer.IsClientConnected(clientId)) {
        return;
    }
    g_netServer.Disconnect(clientId);
    NetServerHandleClientDisconnected(clientId);
}

bool PlayerNetSpawn(int objectId, int ownerClientId) {
    return NetServerSpawnObject(objectId, ownerClientId, false);
}

bool PlayerNetDespawn(int objectId, bool destroyObject) {
    return NetServerDespawnObject(objectId, destroyObject, true);
}

bool PlayerNetSetOwner(int objectId, int clientId) {
    auto it = g_netIdByObject.find(objectId);
    if (it == g_netIdByObject.end()) {
        g_netLastError = Tr("对象未生成或不是网络对象");
        return false;
    }
    return NetServerSetOwner(it->second, clientId);
}

bool PlayerNetRemoveOwnership(int objectId) { return PlayerNetSetOwner(objectId, 0); }

int PlayerNetGetOwner(int objectId) {
    auto it = g_netIdByObject.find(objectId);
    if (it == g_netIdByObject.end()) {
        return -1;
    }
    auto state = g_netObjects.find(it->second);
    return state != g_netObjects.end() ? state->second.owner : -1;
}

int PlayerNetGetNetworkId(int objectId) {
    auto it = g_netIdByObject.find(objectId);
    return it != g_netIdByObject.end() ? it->second : -1;
}

int PlayerNetGetObjectIdFromNetworkId(int networkId) {
    auto it = g_netObjects.find(networkId);
    return it != g_netObjects.end() ? it->second.objectId : -1;
}

int PlayerNetGetLocalPlayerObjectId() {
    if (g_netRole == 0) {
        return -1;
    }
    const std::vector<int> order = g_netSpawnOrder;
    for (int networkId : order) {
        auto it = g_netObjects.find(networkId);
        if (it != g_netObjects.end() && it->second.owner == g_netLocalClientId) {
            return it->second.objectId;
        }
    }
    return -1;
}

bool PlayerNetRequestOwnership(int objectId) {
    auto it = g_netIdByObject.find(objectId);
    if (it == g_netIdByObject.end()) {
        g_netLastError = Tr("对象未生成或不是网络对象");
        return false;
    }
    if (NetIsServerSide()) {
        return NetServerSetOwner(it->second, g_netLocalClientId);
    }
    if (g_netRole != 2 || !g_netClient.Connected()) {
        return false;
    }
    NetWriter writer;
    writer.U8(netmsg::RequestOwnership);
    writer.I32(it->second);
    return g_netClient.Send(writer.data.data(), writer.data.size());
}

bool PlayerNetSendRpc(IE::Component* component, const char* method, int mode, int targetClientId,
                      const char* data, int size) {
    if (method == nullptr || component == nullptr) {
        g_netLastError = Tr("RPC 参数无效");
        return false;
    }
    RuntimeInstance* instance = FindRuntimeInstance(component);
    if (instance == nullptr || instance->removed) {
        g_netLastError = Tr("RPC 所属组件不存在");
        return false;
    }
    auto mapIt = g_netIdByObject.find(instance->objectId);
    if (mapIt == g_netIdByObject.end()) {
        g_netLastError = Tr("对象尚未生成，无法发送 RPC");
        return false;
    }
    const int networkId = mapIt->second;
    const int slot = NetComponentSlot(instance);
    const std::string payload(data != nullptr && size > 0 ? std::string(data, static_cast<size_t>(size))
                                                          : std::string());
    auto dispatchLocal = [&]() {
        if (g_runtimeApi == nullptr || g_runtimeApi->CallRpc == nullptr) {
            return false;
        }
        try {
            g_runtimeApi->CallRpc(instance->classIndex, instance->component, method,
                                  payload.data(), static_cast<int>(payload.size()));
            return true;
        } catch (const std::exception& ex) {
            NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" RPC 异常：") + ex.what());
        } catch (...) {
            NetLog(std::string(Tr("脚本 ")) + instance->className + Tr(" RPC 抛出未知异常"));
        }
        return false;
    };
    if (mode == 0) {
        if (NetIsServerSide()) {
            auto state = g_netObjects.find(networkId);
            if (state == g_netObjects.end()) {
                return false;
            }
            if (NetObjectRequiresOwnership(instance->objectId) &&
                state->second.owner != g_netLocalClientId) {
                g_netLastError = Tr("当前客户端不拥有该对象，无法调用 ServerRpc");
                return false;
            }
            return dispatchLocal();
        }
        if (g_netRole != 2 || !g_netClient.Connected()) {
            return false;
        }
        NetWriter writer;
        writer.U8(netmsg::ServerRpc);
        writer.I32(networkId);
        writer.I32(instance->classIndex);
        writer.I32(slot);
        writer.Str(method);
        writer.Bytes(payload.data(), static_cast<int>(payload.size()));
        return g_netClient.Send(writer.data.data(), writer.data.size());
    }
    if (!NetIsServerSide()) {
        g_netLastError = Tr("只有服务器可以发送 ClientRpc / TargetRpc");
        return false;
    }
    bool delivered = false;
    if (mode == 1) {
        NetWriter writer;
        writer.U8(netmsg::ClientRpc);
        writer.I32(networkId);
        writer.I32(instance->classIndex);
        writer.I32(slot);
        writer.Str(method);
        writer.Bytes(payload.data(), static_cast<int>(payload.size()));
        NetBroadcastToClients(writer.data);
        delivered = !g_netServer.Clients().empty();
        if (g_netRole == 3) {
            delivered = dispatchLocal() || delivered;
        }
        return delivered;
    }
    if (mode == 2) {
        if (g_netRole == 3 && targetClientId == 0) {
            return dispatchLocal();
        }
        if (targetClientId <= 0) {
            return false;
        }
        NetWriter writer;
        writer.U8(netmsg::TargetRpc);
        writer.I32(networkId);
        writer.I32(instance->classIndex);
        writer.I32(slot);
        writer.Str(method);
        writer.Bytes(payload.data(), static_cast<int>(payload.size()));
        return NetSendToClient(targetClientId, writer.data);
    }
    return false;
}

const char* PlayerNetGetLastError() { return g_netLastError.c_str(); }

const IE::Detail::NetworkApi g_playerNetworkApi = {
    &PlayerNetGetComponentObjectId,
    &PlayerNetStartServer,
    &PlayerNetStartHost,
    &PlayerNetStartClient,
    &PlayerNetShutdown,
    &PlayerNetGetRole,
    &PlayerNetIsServer,
    &PlayerNetIsClient,
    &PlayerNetIsHost,
    &PlayerNetIsRunning,
    &PlayerNetIsConnected,
    &PlayerNetGetLocalClientId,
    &PlayerNetGetPort,
    &PlayerNetGetServerAddress,
    &PlayerNetGetTickRate,
    &PlayerNetSetTickRate,
    &PlayerNetGetConnectionCount,
    &PlayerNetGetConnectionIds,
    &PlayerNetIsClientConnected,
    &PlayerNetDisconnectClient,
    &PlayerNetSpawn,
    &PlayerNetDespawn,
    &PlayerNetSetOwner,
    &PlayerNetRemoveOwnership,
    &PlayerNetGetOwner,
    &PlayerNetGetNetworkId,
    &PlayerNetGetObjectIdFromNetworkId,
    &PlayerNetGetLocalPlayerObjectId,
    &PlayerNetRequestOwnership,
    &PlayerNetSendRpc,
    &PlayerNetGetLastError,
};

void RefreshRigidbodyScriptTransforms() {
    if (g_runtimeDoc == nullptr) {
        return;
    }
    std::vector<int> ids;
    for (const SceneObject& object : g_runtimeDoc->Objects()) {
        if (object.rigidbody.has_value()) {
            ids.push_back(object.id);
        }
    }
    PullObjectTransformsFromDoc(&ids);
}

// Rigidbody-owned objects cannot be moved through Transform from scripts:
// physics is authoritative and rewrites position / rotation after every tick.
void EnforceRigidbodyTransformLock() {
    if (g_physicsWorld == nullptr || g_runtimeDoc == nullptr) {
        return;
    }
    g_physicsWorld->SyncToDocument(*g_runtimeDoc);
    RefreshRigidbodyScriptTransforms();
}

void* PlayerApiGetPhysicsComponent(int objectId, int type) {
    if (g_runtimeDoc == nullptr) {
        return nullptr;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return nullptr;
    }
    if (type == static_cast<int>(SceneComponentType::Collider) && object->collider.has_value()) {
        return GetColliderHandle(objectId);
    }
    if (type == static_cast<int>(SceneComponentType::Rigidbody) && object->rigidbody.has_value()) {
        return GetRigidbodyHandle(objectId);
    }
    return nullptr;
}

bool PlayerPhysicsApply(int objectId, int kind, float x, float y, float z, float px, float py,
                        float pz, float radius, float upward, int mode) {
    if (g_physicsWorld == nullptr) {
        return false;
    }
    return g_physicsWorld->Apply(objectId, kind, {x, y, z}, {px, py, pz}, radius, upward, mode);
}

bool PlayerPhysicsMove(int objectId, bool rotation, float x, float y, float z) {
    if (g_physicsWorld == nullptr || g_runtimeDoc == nullptr) {
        return false;
    }
    if (!g_physicsWorld->HasBody(objectId)) {
        return false;
    }
    if (rotation) {
        g_physicsWorld->SetRotation(*g_runtimeDoc, objectId, {x, y, z});
    } else {
        g_physicsWorld->SetPosition(*g_runtimeDoc, objectId, {x, y, z});
    }
    RefreshRigidbodyScriptTransforms();
    return true;
}

int ScriptFieldIndex(int classIndex, const std::string& fieldName) {
    if (g_runtimeApi == nullptr || g_runtimeApi->GetFieldCount == nullptr ||
        g_runtimeApi->GetFieldName == nullptr) {
        return -1;
    }
    const int fieldCount = g_runtimeApi->GetFieldCount(classIndex);
    for (int f = 0; f < fieldCount; ++f) {
        const char* name = g_runtimeApi->GetFieldName(classIndex, f);
        if (name != nullptr && fieldName == name) {
            return f;
        }
    }
    return -1;
}

bool UiFieldAllowed(const SceneUiElement& ui, const std::string& name) {
    // Common fields. HUD placement and the panel rectangle belong to panels;
    // all remaining fields are widget content/state.
    if (name == "visible" || name == "backgroundColor" || name == "cornerRadius" ||
        name == "opacity") {
        return true;
    }
    if (ui.type == SceneUiWidgetType::Panel) {
        return name == "hud" || name == "hudDesignSize" || name == "panelSize";
    }
    if (name == "hud" || name == "hudDesignSize" || name == "panelSize") {
        return false;
    }
    if (name == "textRectTopLeft" || name == "textRectBottomRight") {
        return ui.type == SceneUiWidgetType::Text || ui.type == SceneUiWidgetType::InputField;
    }
    if (name == "checked" || name == "multiline" || name == "password" ||
        name == "showValue" || name == "maxLength" || name == "imageFile" || name == "text" ||
        name == "placeholder" || name == "fontFile" || name == "inputText" ||
        name == "textColor" || name == "hoverColor" || name == "pressedColor" ||
        name == "accentColor" || name == "fontSize" || name == "padding" ||
        name == "value" || name == "minValue" || name == "maxValue" || name == "step") {
        return true;
    }
    return false;
}

int UiFieldTypeCode(const SceneUiElement& ui, const std::string& name) {
    if (!UiFieldAllowed(ui, name)) {
        return -1;
    }
    if (name == "visible" || name == "hud" || name == "checked" || name == "multiline" ||
        name == "password" || name == "showValue") {
        return static_cast<int>(ScriptFieldType::Bool);
    }
    if (name == "maxLength") {
        return static_cast<int>(ScriptFieldType::Int);
    }
    if (name == "imageFile" || name == "text" || name == "placeholder" ||
        name == "fontFile" || name == "inputText") {
        return static_cast<int>(ScriptFieldType::String);
    }
    if (name == "hudDesignSize" || name == "panelSize" || name == "textRectTopLeft" ||
        name == "textRectBottomRight") {
        return static_cast<int>(ScriptFieldType::Vector2);
    }
    if (name == "backgroundColor" || name == "textColor" || name == "hoverColor" ||
        name == "pressedColor" || name == "accentColor") {
        return static_cast<int>(ScriptFieldType::Vector4);
    }
    return static_cast<int>(ScriptFieldType::Float);
}

const SceneUiElement* FindUiElementForComponent(const SceneObject& object,
                                                const std::string& component) {
    if (!object.ui.has_value() ||
        component != SceneUiWidgetTypeName(object.ui->type)) {
        return nullptr;
    }
    return &*object.ui;
}

bool UiFieldNumber(const SceneUiElement& ui, const std::string& name, double* out) {
    if (name == "visible") { out[0] = ui.visible ? 1.0 : 0.0; return true; }
    if (name == "hud") { out[0] = ui.hud ? 1.0 : 0.0; return true; }
    if (name == "checked") { out[0] = ui.checked ? 1.0 : 0.0; return true; }
    if (name == "multiline") { out[0] = ui.multiline ? 1.0 : 0.0; return true; }
    if (name == "password") { out[0] = ui.password ? 1.0 : 0.0; return true; }
    if (name == "showValue") { out[0] = ui.showValue ? 1.0 : 0.0; return true; }
    if (name == "maxLength") { out[0] = ui.maxLength; return true; }
    if (name == "hudDesignSize") {
        out[0] = ui.hudDesignSize.x;
        out[1] = ui.hudDesignSize.y;
        return true;
    }
    if (name == "panelSize") {
        out[0] = ui.panelSize.x;
        out[1] = ui.panelSize.y;
        return true;
    }
    if (name == "textRectTopLeft") {
        out[0] = ui.textRectTopLeft.x;
        out[1] = ui.textRectTopLeft.y;
        return true;
    }
    if (name == "textRectBottomRight") {
        out[0] = ui.textRectBottomRight.x;
        out[1] = ui.textRectBottomRight.y;
        return true;
    }
    const Color* color = nullptr;
    if (name == "backgroundColor") color = &ui.backgroundColor;
    else if (name == "textColor") color = &ui.textColor;
    else if (name == "hoverColor") color = &ui.hoverColor;
    else if (name == "pressedColor") color = &ui.pressedColor;
    else if (name == "accentColor") color = &ui.accentColor;
    if (color != nullptr) {
        out[0] = color->r;
        out[1] = color->g;
        out[2] = color->b;
        out[3] = color->a;
        return true;
    }
    if (name == "fontSize") { out[0] = ui.fontSize; return true; }
    if (name == "cornerRadius") { out[0] = ui.cornerRadius; return true; }
    if (name == "padding") { out[0] = ui.padding; return true; }
    if (name == "opacity") { out[0] = ui.opacity; return true; }
    if (name == "value") { out[0] = ui.value; return true; }
    if (name == "minValue") { out[0] = ui.minValue; return true; }
    if (name == "maxValue") { out[0] = ui.maxValue; return true; }
    if (name == "step") { out[0] = ui.step; return true; }
    return false;
}

const std::string* UiFieldString(const SceneUiElement& ui, const std::string& name) {
    if (name == "imageFile") return &ui.imageFile;
    if (name == "text") {
        return ui.type == SceneUiWidgetType::InputField ? &ui.inputText : &ui.text;
    }
    if (name == "placeholder") return &ui.placeholder;
    if (name == "fontFile") return &ui.fontFile;
    if (name == "inputText") return &ui.inputText;
    return nullptr;
}

void SetUiFieldNumber(SceneUiElement& ui, const std::string& name, const double* in) {
    const auto boolean = [&]() { return in[0] != 0.0; };
    const auto number = [&]() { return static_cast<float>(in[0]); };
    if (name == "visible") ui.visible = boolean();
    else if (name == "hud") ui.hud = boolean();
    else if (name == "checked") ui.checked = boolean();
    else if (name == "multiline") ui.multiline = boolean();
    else if (name == "password") ui.password = boolean();
    else if (name == "showValue") ui.showValue = boolean();
    else if (name == "maxLength") ui.maxLength = static_cast<int>(std::lround(in[0]));
    else if (name == "hudDesignSize") ui.hudDesignSize = {static_cast<float>(in[0]), static_cast<float>(in[1])};
    else if (name == "panelSize") ui.panelSize = {static_cast<float>(in[0]), static_cast<float>(in[1])};
    else if (name == "textRectTopLeft") ui.textRectTopLeft = {static_cast<float>(in[0]), static_cast<float>(in[1])};
    else if (name == "textRectBottomRight") ui.textRectBottomRight = {static_cast<float>(in[0]), static_cast<float>(in[1])};
    else if (name == "fontSize") ui.fontSize = number();
    else if (name == "cornerRadius") ui.cornerRadius = number();
    else if (name == "padding") ui.padding = number();
    else if (name == "opacity") ui.opacity = number();
    else if (name == "value") ui.value = number();
    else if (name == "minValue") ui.minValue = number();
    else if (name == "maxValue") ui.maxValue = number();
    else if (name == "step") ui.step = number();
    else {
        Color* color = nullptr;
        if (name == "backgroundColor") color = &ui.backgroundColor;
        else if (name == "textColor") color = &ui.textColor;
        else if (name == "hoverColor") color = &ui.hoverColor;
        else if (name == "pressedColor") color = &ui.pressedColor;
        else if (name == "accentColor") color = &ui.accentColor;
        if (color != nullptr) {
            const auto channel = [&](int i) {
                return static_cast<uint8_t>(std::clamp(
                    static_cast<int>(std::lround(in[i])), 0, 255));
            };
            color->r = channel(0);
            color->g = channel(1);
            color->b = channel(2);
            color->a = channel(3);
        }
    }
    NormalizeSceneUiElement(ui);
}

int PlayerApiGetFieldType(int objectId, const char* component, const char* field) {
    if (g_runtimeDoc == nullptr || component == nullptr || field == nullptr) {
        return -1;
    }
    const SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return -1;
    }
    const std::string comp(component);
    const std::string name(field);
    SceneUiWidgetType uiType = SceneUiWidgetType::Image;
    if (comp == "Transform") {
        if (name == "position" || name == "rotation" || name == "scale") {
            return 3;
        }
        return -1;
    }
    if (comp == "Mesh") {
        if (name == "smoothShading") {
            return 2;
        }
        if (name == "autoSmoothAngle") {
            return 0;
        }
        if (name == "shapeKind" || name == "vertexCount" || name == "polygonCount") {
            return 1;
        }
        return -1;
    }
    if (comp == "MeshRenderer") {
        if (name == "id" || name == "materialFile") {
            return 4;
        }
        if (name == "materialMode") {
            return 1;
        }
        return -1;
    }
    if (comp == "Light") {
        if (name == "color") {
            return 3;
        }
        if (name == "type" || name == "mode" || name == "areaShape" || name == "shadowType") {
            return 1;
        }
        if (name == "intensity" || name == "indirectMultiplier" || name == "range" ||
            name == "spotAngle" || name == "innerSpotAngle" || name == "areaWidth" ||
            name == "areaHeight" || name == "areaRadius" || name == "shadowStrength" ||
            name == "shadowBias" || name == "shadowNormalBias" ||
            name == "shadowNearPlane") {
            return 0;
        }
        return -1;
    }
    if (comp == "Camera") {
        if (name == "backgroundColor") {
            return 3;
        }
        if (name == "projection") {
            return 1;
        }
        if (name == "fieldOfView" || name == "orthographicSize" || name == "nearClipPlane" ||
            name == "farClipPlane") {
            return 0;
        }
        return -1;
    }
    if (comp == "Collider") {
        if (!object->collider.has_value()) {
            return -1;
        }
        if (name == "isTrigger") return 2;
        if (name == "shape" || name == "capsuleDirection") return 1;
        if (name == "boxPosition" || name == "boxRotation" || name == "boxScale" ||
            name == "capsulePosition") {
            return 3;
        }
        if (name == "friction" || name == "bounciness" || name == "capsuleRadius" ||
            name == "capsuleHeight") {
            return 0;
        }
        return -1;
    }
    if (comp == "Rigidbody") {
        if (!object->rigidbody.has_value()) {
            return -1;
        }
        if (name == "useGravity" || name == "interpolate") return 2;
        if (name == "position" || name == "rotation" || name == "velocity" ||
            name == "angularVelocity") {
            return 3;
        }
        if (name == "mass" || name == "drag" || name == "angularDrag") return 0;
        return -1;
    }
    if (SceneUiWidgetTypeFromName(comp, uiType) && object->ui.has_value() &&
        object->ui->type == uiType) {
        return UiFieldTypeCode(*object->ui, name);
    }
    if (PluginRuntimeComponent* plugin = FindPluginRuntimeComponent(objectId, component)) {
        return plugin->FieldTypeCode(field);
    }
    const int classIndex = g_runtimeLibrary != nullptr ? g_runtimeLibrary->FindClass(comp)
                                                       : -1;
    if (classIndex < 0) {
        return -1;
    }
    const int fieldIndex = ScriptFieldIndex(classIndex, name);
    if (fieldIndex < 0) {
        return -1;
    }
    return g_runtimeApi->GetFieldType != nullptr
               ? g_runtimeApi->GetFieldType(classIndex, fieldIndex)
               : 0;
}

bool PlayerApiGetFieldValue(int objectId, const char* component, const char* field,
                            double* out) {
    if (g_runtimeDoc == nullptr || component == nullptr || field == nullptr || out == nullptr) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return false;
    }
    const std::string comp(component);
    const std::string name(field);
    if (comp == "Transform") {
        IE::Transform* transform = GetOrCreateObjectTransform(objectId);
        if (transform == nullptr) {
            return false;
        }
        const IE::Vector3* value = nullptr;
        if (name == "position") {
            value = &transform->position;
        } else if (name == "rotation") {
            value = &transform->rotation;
        } else if (name == "scale") {
            value = &transform->scale;
        } else {
            return false;
        }
        out[0] = value->x;
        out[1] = value->y;
        out[2] = value->z;
        return true;
    }
    if (comp == "Mesh") {
        if (name == "shapeKind") {
            out[0] = object->shapeKind.has_value()
                         ? static_cast<double>(static_cast<int>(*object->shapeKind))
                         : -1.0;
            return true;
        }
        if (!object->mesh.has_value()) {
            return false;
        }
        if (name == "smoothShading") {
            out[0] = object->mesh->smoothShading ? 1.0 : 0.0;
            return true;
        }
        if (name == "autoSmoothAngle") {
            out[0] = object->mesh->autoSmoothAngle;
            return true;
        }
        if (name == "vertexCount") {
            out[0] = static_cast<double>(object->mesh->vertices.size());
            return true;
        }
        if (name == "polygonCount") {
            out[0] = static_cast<double>(object->mesh->polygons.size());
            return true;
        }
        return false;
    }
    if (comp == "MeshRenderer") {
        if (object->meshRenderers.empty() || name != "materialMode") {
            return false;
        }
        out[0] = static_cast<double>(static_cast<int>(object->meshRenderers[0].materialMode));
        return true;
    }
    if (comp == "Light") {
        if (!object->light.has_value()) {
            return false;
        }
        const SceneLight& light = *object->light;
        if (name == "color") {
            out[0] = light.color.x;
            out[1] = light.color.y;
            out[2] = light.color.z;
            return true;
        }
        if (name == "type") { out[0] = static_cast<int>(light.type); return true; }
        if (name == "mode") { out[0] = static_cast<int>(light.mode); return true; }
        if (name == "areaShape") { out[0] = static_cast<int>(light.areaShape); return true; }
        if (name == "shadowType") { out[0] = static_cast<int>(light.shadowType); return true; }
        if (name == "intensity") { out[0] = light.intensity; return true; }
        if (name == "indirectMultiplier") { out[0] = light.indirectMultiplier; return true; }
        if (name == "range") { out[0] = light.range; return true; }
        if (name == "spotAngle") { out[0] = light.spotAngle; return true; }
        if (name == "innerSpotAngle") { out[0] = light.innerSpotAngle; return true; }
        if (name == "areaWidth") { out[0] = light.areaWidth; return true; }
        if (name == "areaHeight") { out[0] = light.areaHeight; return true; }
        if (name == "areaRadius") { out[0] = light.areaRadius; return true; }
        if (name == "shadowStrength") { out[0] = light.shadowStrength; return true; }
        if (name == "shadowBias") { out[0] = light.shadowBias; return true; }
        if (name == "shadowNormalBias") { out[0] = light.shadowNormalBias; return true; }
        if (name == "shadowNearPlane") { out[0] = light.shadowNearPlane; return true; }
        return false;
    }
    if (comp == "Camera") {
        if (!object->camera.has_value()) {
            return false;
        }
        const SceneCamera& camera = *object->camera;
        if (name == "backgroundColor") {
            out[0] = camera.backgroundColor.x;
            out[1] = camera.backgroundColor.y;
            out[2] = camera.backgroundColor.z;
            return true;
        }
        if (name == "projection") { out[0] = static_cast<int>(camera.projection); return true; }
        if (name == "fieldOfView") { out[0] = camera.fieldOfView; return true; }
        if (name == "orthographicSize") { out[0] = camera.orthographicSize; return true; }
        if (name == "nearClipPlane") { out[0] = camera.nearClipPlane; return true; }
        if (name == "farClipPlane") { out[0] = camera.farClipPlane; return true; }
        return false;
    }
    if (comp == "Collider") {
        if (!object->collider.has_value()) {
            return false;
        }
        const SceneCollider& collider = *object->collider;
        if (name == "isTrigger") { out[0] = collider.isTrigger ? 1.0 : 0.0; return true; }
        if (name == "shape") { out[0] = static_cast<double>(static_cast<int>(collider.shape)); return true; }
        if (name == "capsuleDirection") {
            out[0] = static_cast<double>(static_cast<int>(collider.capsuleDirection));
            return true;
        }
        if (name == "friction") { out[0] = collider.friction; return true; }
        if (name == "bounciness") { out[0] = collider.bounciness; return true; }
        if (name == "capsuleRadius") { out[0] = collider.capsuleRadius; return true; }
        if (name == "capsuleHeight") { out[0] = collider.capsuleHeight; return true; }
        const Vec3* vector = nullptr;
        if (name == "boxPosition") vector = &collider.boxPosition;
        else if (name == "boxRotation") vector = &collider.boxRotation;
        else if (name == "boxScale") vector = &collider.boxScale;
        else if (name == "capsulePosition") vector = &collider.capsulePosition;
        else return false;
        out[0] = vector->x; out[1] = vector->y; out[2] = vector->z;
        return true;
    }
    if (comp == "Rigidbody") {
        if (!object->rigidbody.has_value() || g_physicsWorld == nullptr) {
            return false;
        }
        const SceneRigidbody& rigidbody = *object->rigidbody;
        if (name == "mass") { out[0] = rigidbody.mass; return true; }
        if (name == "drag") { out[0] = rigidbody.drag; return true; }
        if (name == "angularDrag") { out[0] = rigidbody.angularDrag; return true; }
        if (name == "useGravity") { out[0] = rigidbody.useGravity ? 1.0 : 0.0; return true; }
        if (name == "interpolate") { out[0] = rigidbody.interpolate ? 1.0 : 0.0; return true; }
        if (name == "position") {
            out[0] = object->transform.position.x;
            out[1] = object->transform.position.y;
            out[2] = object->transform.position.z;
            return true;
        }
        if (name == "rotation") {
            out[0] = object->transform.rotation.x;
            out[1] = object->transform.rotation.y;
            out[2] = object->transform.rotation.z;
            return true;
        }
        const Vec3 value = name == "velocity" ? g_physicsWorld->GetVelocity(objectId)
                           : name == "angularVelocity" ? g_physicsWorld->GetAngularVelocity(objectId)
                                                       : Vec3{};
        if (name != "velocity" && name != "angularVelocity") {
            return false;
        }
        out[0] = value.x; out[1] = value.y; out[2] = value.z;
        return true;
    }
    if (const SceneUiElement* ui = FindUiElementForComponent(*object, comp)) {
        return UiFieldAllowed(*ui, name) && UiFieldNumber(*ui, name, out);
    }
    if (PluginRuntimeComponent* plugin = FindPluginRuntimeComponent(objectId, component)) {
        return plugin->GetNumber(field, out);
    }
    const int classIndex = g_runtimeLibrary != nullptr ? g_runtimeLibrary->FindClass(comp)
                                                       : -1;
    if (classIndex < 0 || g_runtimeApi == nullptr ||
        g_runtimeApi->GetFieldValue == nullptr) {
        return false;
    }
    const int fieldIndex = ScriptFieldIndex(classIndex, name);
    if (fieldIndex < 0) {
        return false;
    }
    IE::Component* scriptComponent =
        PlayerApiFindScriptComponent(objectId, component);
    if (scriptComponent == nullptr) {
        return false;
    }
    g_runtimeApi->GetFieldValue(classIndex, scriptComponent, fieldIndex, out);
    return true;
}

bool PlayerApiSetFieldValue(int objectId, const char* component, const char* field,
                            const double* in) {
    if (g_runtimeDoc == nullptr || component == nullptr || field == nullptr || in == nullptr) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return false;
    }
    const std::string comp(component);
    const std::string name(field);
    if (comp == "Transform") {
        // A Rigidbody owns position / rotation: direct Transform writes are
        // rejected. Use Rigidbody.SetPosition / SetRotation / MovePosition or
        // apply forces instead.
        if (object->rigidbody.has_value() && (name == "position" || name == "rotation")) {
            return false;
        }
        IE::Transform* transform = GetOrCreateObjectTransform(objectId);
        if (transform == nullptr) {
            return false;
        }
        if (name == "position") {
            transform->position = {static_cast<float>(in[0]), static_cast<float>(in[1]),
                                   static_cast<float>(in[2])};
            return true;
        }
        if (name == "rotation") {
            transform->rotation = {static_cast<float>(in[0]), static_cast<float>(in[1]),
                                   static_cast<float>(in[2])};
            return true;
        }
        if (name == "scale") {
            transform->scale = {static_cast<float>(in[0]), static_cast<float>(in[1]),
                                static_cast<float>(in[2])};
            return true;
        }
        return false;
    }
    if (comp == "Mesh") {
        if (name == "shapeKind" || name == "vertexCount" || name == "polygonCount") {
            return false;
        }
        if (!object->mesh.has_value()) {
            return false;
        }
        if (name == "smoothShading") {
            object->mesh->smoothShading = in[0] != 0.0;
            return true;
        }
        if (name == "autoSmoothAngle") {
            object->mesh->autoSmoothAngle = static_cast<float>(in[0]);
            return true;
        }
        return false;
    }
    if (comp == "MeshRenderer") {
        if (object->meshRenderers.empty() || name != "materialMode") {
            return false;
        }
        const int mode = static_cast<int>(in[0]);
        if (mode != static_cast<int>(SceneMaterialMode::Realtime) &&
            mode != static_cast<int>(SceneMaterialMode::Baked)) {
            return false;
        }
        object->meshRenderers[0].materialMode = static_cast<SceneMaterialMode>(mode);
        return true;
    }
    if (comp == "Light") {
        if (!object->light.has_value()) {
            return false;
        }
        SceneLight& light = *object->light;
        if (name == "color") {
            light.color = {static_cast<float>(in[0]), static_cast<float>(in[1]),
                           static_cast<float>(in[2])};
            return true;
        }
        if (name == "type") {
            const int value = static_cast<int>(in[0]);
            if (value < 0 || value > 3) { return false; }
            light.type = static_cast<SceneLightType>(value);
            return true;
        }
        if (name == "mode") {
            const int value = static_cast<int>(in[0]);
            if (value < 0 || value > 2) { return false; }
            light.mode = static_cast<SceneLightMode>(value);
            return true;
        }
        if (name == "areaShape") {
            const int value = static_cast<int>(in[0]);
            if (value < 0 || value > 1) { return false; }
            light.areaShape = static_cast<SceneAreaLightShape>(value);
            return true;
        }
        if (name == "shadowType") {
            const int value = static_cast<int>(in[0]);
            if (value < 0 || value > 2) { return false; }
            light.shadowType = static_cast<SceneShadowType>(value);
            return true;
        }
        const auto assign = [&](float& target) {
            target = static_cast<float>(in[0]);
            return true;
        };
        if (name == "intensity") { return assign(light.intensity); }
        if (name == "indirectMultiplier") { return assign(light.indirectMultiplier); }
        if (name == "range") { return assign(light.range); }
        if (name == "spotAngle") { return assign(light.spotAngle); }
        if (name == "innerSpotAngle") { return assign(light.innerSpotAngle); }
        if (name == "areaWidth") { return assign(light.areaWidth); }
        if (name == "areaHeight") { return assign(light.areaHeight); }
        if (name == "areaRadius") { return assign(light.areaRadius); }
        if (name == "shadowStrength") { return assign(light.shadowStrength); }
        if (name == "shadowBias") { return assign(light.shadowBias); }
        if (name == "shadowNormalBias") { return assign(light.shadowNormalBias); }
        if (name == "shadowNearPlane") { return assign(light.shadowNearPlane); }
        return false;
    }
    if (comp == "Camera") {
        if (!object->camera.has_value()) {
            return false;
        }
        SceneCamera& camera = *object->camera;
        if (name == "backgroundColor") {
            camera.backgroundColor = {static_cast<float>(in[0]), static_cast<float>(in[1]),
                                      static_cast<float>(in[2])};
            return true;
        }
        if (name == "projection") {
            const int value = static_cast<int>(in[0]);
            if (value < 0 || value > 1) { return false; }
            camera.projection = static_cast<SceneCameraProjection>(value);
            return true;
        }
        const auto assign = [&](float& target) {
            target = static_cast<float>(in[0]);
            return true;
        };
        if (name == "fieldOfView") { return assign(camera.fieldOfView); }
        if (name == "orthographicSize") { return assign(camera.orthographicSize); }
        if (name == "nearClipPlane") { return assign(camera.nearClipPlane); }
        if (name == "farClipPlane") { return assign(camera.farClipPlane); }
        return false;
    }
    if (comp == "Collider") {
        if (!object->collider.has_value()) {
            return false;
        }
        SceneCollider& collider = *object->collider;
        if (name == "isTrigger") { collider.isTrigger = in[0] != 0.0; return true; }
        if (name == "shape") {
            const int shape = static_cast<int>(in[0]);
            if (shape < 0 || shape > 2) return false;
            collider.shape = static_cast<SceneColliderShape>(shape);
            if (collider.shape == SceneColliderShape::Auto) {
                collider.boxPosition = {};
                collider.boxRotation = {};
                collider.boxScale = {1.0f, 1.0f, 1.0f};
            }
            return true;
        }
        if (name == "capsuleDirection") {
            const int direction = static_cast<int>(in[0]);
            if (direction < 0 || direction > 2) return false;
            collider.capsuleDirection = static_cast<SceneCapsuleDirection>(direction);
            return true;
        }
        if (name == "friction") {
            if (!std::isfinite(in[0]) || in[0] < 0.0) return false;
            collider.friction = static_cast<float>(std::min(in[0], 10.0));
            return true;
        }
        if (name == "bounciness") {
            if (!std::isfinite(in[0])) return false;
            collider.bounciness = static_cast<float>(std::clamp(in[0], 0.0, 1.0));
            return true;
        }
        if (name == "capsuleRadius") {
            if (!std::isfinite(in[0]) || in[0] <= 0.0) return false;
            collider.capsuleRadius = static_cast<float>(in[0]);
            return true;
        }
        if (name == "capsuleHeight") {
            if (!std::isfinite(in[0]) || in[0] < 0.0) return false;
            collider.capsuleHeight = static_cast<float>(in[0]);
            return true;
        }
        Vec3* vector = nullptr;
        bool scaleVector = false;
        if (collider.shape == SceneColliderShape::Auto &&
            (name == "boxPosition" || name == "boxRotation" || name == "boxScale")) {
            // An auto (mesh) collider follows the mesh and has no independent
            // relative transform, matching the editor's inspector rules.
            return false;
        }
        if (name == "boxPosition") vector = &collider.boxPosition;
        else if (name == "boxRotation") vector = &collider.boxRotation;
        else if (name == "boxScale") { vector = &collider.boxScale; scaleVector = true; }
        else if (name == "capsulePosition") vector = &collider.capsulePosition;
        else return false;
        const float x = static_cast<float>(in[0]);
        const float y = static_cast<float>(in[1]);
        const float z = static_cast<float>(in[2]);
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        if (scaleVector) {
            vector->x = std::max(x, 0.001f);
            vector->y = std::max(y, 0.001f);
            vector->z = std::max(z, 0.001f);
        } else {
            *vector = {x, y, z};
        }
        return true;
    }
    if (comp == "Rigidbody") {
        if (!object->rigidbody.has_value() || g_physicsWorld == nullptr) {
            return false;
        }
        SceneRigidbody& rigidbody = *object->rigidbody;
        if (name == "mass") {
            if (!std::isfinite(in[0]) || in[0] <= 0.0) return false;
            rigidbody.mass = static_cast<float>(std::min(in[0], 1000000.0));
            return true;
        }
        if (name == "drag") {
            if (!std::isfinite(in[0]) || in[0] < 0.0) return false;
            rigidbody.drag = static_cast<float>(in[0]);
            return true;
        }
        if (name == "angularDrag") {
            if (!std::isfinite(in[0]) || in[0] < 0.0) return false;
            rigidbody.angularDrag = static_cast<float>(in[0]);
            return true;
        }
        if (name == "useGravity") { rigidbody.useGravity = in[0] != 0.0; return true; }
        if (name == "interpolate") { rigidbody.interpolate = in[0] != 0.0; return true; }
        const float x = static_cast<float>(in[0]);
        const float y = static_cast<float>(in[1]);
        const float z = static_cast<float>(in[2]);
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        if (name == "position") {
            g_physicsWorld->SetPosition(*g_runtimeDoc, objectId, {x, y, z});
            RefreshRigidbodyScriptTransforms();
            return true;
        }
        if (name == "rotation") {
            g_physicsWorld->SetRotation(*g_runtimeDoc, objectId, {x, y, z});
            RefreshRigidbodyScriptTransforms();
            return true;
        }
        if (name == "velocity") { g_physicsWorld->SetVelocity(objectId, {x, y, z}); return true; }
        if (name == "angularVelocity") {
            g_physicsWorld->SetAngularVelocity(objectId, {x, y, z});
            return true;
        }
        return false;
    }
    if (const SceneUiElement* ui = FindUiElementForComponent(*object, comp)) {
        if (!UiFieldAllowed(*ui, name)) {
            return false;
        }
        SetUiFieldNumber(*object->ui, name, in);
        if (name == "textRectTopLeft" || name == "textRectBottomRight") {
            NormalizeSceneUiElement(*object->ui);
        }
        return true;
    }
    if (PluginRuntimeComponent* plugin = FindPluginRuntimeComponent(objectId, component)) {
        return plugin->SetNumber(field, in);
    }
    const int classIndex = g_runtimeLibrary != nullptr ? g_runtimeLibrary->FindClass(comp)
                                                       : -1;
    if (classIndex < 0 || g_runtimeApi == nullptr ||
        g_runtimeApi->SetFieldValue == nullptr) {
        return false;
    }
    const int fieldIndex = ScriptFieldIndex(classIndex, name);
    if (fieldIndex < 0) {
        return false;
    }
    IE::Component* scriptComponent =
        PlayerApiFindScriptComponent(objectId, component);
    if (scriptComponent == nullptr) {
        return false;
    }
    g_runtimeApi->SetFieldValue(classIndex, scriptComponent, fieldIndex, in);
    return true;
}

const char* PlayerApiGetFieldString(int objectId, const char* component, const char* field) {
    if (g_runtimeDoc == nullptr || component == nullptr || field == nullptr) {
        return nullptr;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return nullptr;
    }
    const std::string comp(component);
    const std::string name(field);
    if (comp == "MeshRenderer") {
        if (object->meshRenderers.empty()) {
            return nullptr;
        }
        if (name == "id") {
            return object->meshRenderers[0].id.c_str();
        }
        if (name == "materialFile") {
            return object->meshRenderers[0].materialFile.c_str();
        }
        return nullptr;
    }
    if (const SceneUiElement* ui = FindUiElementForComponent(*object, comp)) {
        if (ui->type == SceneUiWidgetType::Panel) {
            return nullptr;
        }
        const std::string* value = UiFieldString(*ui, name);
        return value != nullptr ? value->c_str() : nullptr;
    }
    if (PluginRuntimeComponent* plugin = FindPluginRuntimeComponent(objectId, component)) {
        return plugin->GetText(field);
    }
    const int classIndex = g_runtimeLibrary != nullptr ? g_runtimeLibrary->FindClass(comp)
                                                       : -1;
    if (classIndex < 0 || g_runtimeApi == nullptr || g_runtimeApi->GetFieldString == nullptr) {
        return nullptr;
    }
    const int fieldIndex = ScriptFieldIndex(classIndex, name);
    if (fieldIndex < 0) {
        return nullptr;
    }
    IE::Component* scriptComponent =
        PlayerApiFindScriptComponent(objectId, component);
    if (scriptComponent == nullptr) {
        return nullptr;
    }
    return g_runtimeApi->GetFieldString(classIndex, scriptComponent, fieldIndex);
}

bool PlayerApiSetFieldString(int objectId, const char* component, const char* field,
                             const char* value) {
    if (g_runtimeDoc == nullptr || component == nullptr || field == nullptr) {
        return false;
    }
    SceneObject* object = g_runtimeDoc->FindObject(objectId);
    if (object == nullptr) {
        return false;
    }
    const std::string comp(component);
    const std::string name(field);
    const std::string text = value != nullptr ? value : "";
    if (comp == "MeshRenderer") {
        if (object->meshRenderers.empty()) {
            return false;
        }
        if (name == "id") {
            std::string error;
            return g_runtimeDoc->RenameMeshRenderer(objectId, 0, text, error);
        }
        if (name == "materialFile") {
            object->meshRenderers[0].materialFile = text;
            return true;
        }
        return false;
    }
    if (SceneUiElement* ui = object->ui.has_value() &&
                                    comp == SceneUiWidgetTypeName(object->ui->type)
                                ? &*object->ui
                                : nullptr) {
        if (ui->type == SceneUiWidgetType::Panel) {
            return false;
        }
        if (name == "imageFile") ui->imageFile = text;
        else if (name == "text") {
            if (ui->type == SceneUiWidgetType::InputField) {
                ui->inputText = text;
            } else {
                ui->text = text;
            }
        } else if (name == "placeholder") ui->placeholder = text;
        else if (name == "fontFile") ui->fontFile = text;
        else if (name == "inputText") ui->inputText = text;
        else return false;
        NormalizeSceneUiElement(*ui);
        return true;
    }
    if (PluginRuntimeComponent* plugin = FindPluginRuntimeComponent(objectId, component)) {
        return plugin->SetText(field, text);
    }
    const int classIndex = g_runtimeLibrary != nullptr ? g_runtimeLibrary->FindClass(comp)
                                                       : -1;
    if (classIndex < 0 || g_runtimeApi == nullptr || g_runtimeApi->SetFieldString == nullptr) {
        return false;
    }
    const int fieldIndex = ScriptFieldIndex(classIndex, name);
    if (fieldIndex < 0) {
        return false;
    }
    IE::Component* scriptComponent =
        PlayerApiFindScriptComponent(objectId, component);
    if (scriptComponent == nullptr) {
        return false;
    }
    g_runtimeApi->SetFieldString(classIndex, scriptComponent, fieldIndex, text.c_str());
    return true;
}

} // namespace

int RunPlayer(const std::filesystem::path& projectRootIn, bool hiddenWindow, int maxFrames,
              const std::filesystem::path& capturePath, bool enableValidation,
              bool autoStartServer, int autoStartPort, bool renderMode, int renderFps,
              int renderEndFrame, const std::filesystem::path& renderOutput) {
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
        logLine(std::string(Tr("[错误] 项目目录不存在：")) + platform::PathToUtf8(projectRoot));
        return 1;
    }

    const ProjectSceneList projectScenes = LoadProjectSceneList(projectRoot);
    const fs::path scenePath = projectScenes.defaultScene;
    if (scenePath.empty()) {
        logLine("[错误] 项目中没有可运行的默认场景（.iscene）");
        return 2;
    }
    const std::string sceneName = platform::PathToUtf8(scenePath.filename());
    SceneDocument doc;
    if (!doc.LoadFromFile(scenePath)) {
        logLine(std::string(Tr("[错误] 默认场景加载失败：")) + platform::PathToUtf8(scenePath));
        return 2;
    }
    if (doc.DefaultCameraId() < 0) {
        logLine("[错误] 场景没有默认相机，无法运行");
        return 3;
    }
    logLine(std::string(Tr("[运行] 启动场景：")) + sceneName);
    const int effectiveRenderFps =
        renderMode
            ? (renderFps > 0 ? std::clamp(renderFps, 1, 240) : ReadProjectRenderFps(projectRoot))
            : 30;
    const int effectiveRenderEndFrame =
        renderMode ? (renderEndFrame > 0 ? std::clamp(renderEndFrame, 1, 100000)
                                         : ReadProjectRenderEndFrame(projectRoot))
                   : 300;
    const int renderFrameLimit =
        renderMode ? (maxFrames > 0 ? maxFrames : effectiveRenderEndFrame) : 0;
    const float renderStep = renderMode ? 1.0f / static_cast<float>(effectiveRenderFps) : 0.0f;
    const fs::path resolvedRenderOutput =
        renderMode ? (renderOutput.empty() ? DefaultRenderOutputPath(projectRoot) : renderOutput)
                   : fs::path();
    if (autoStartServer) {
        logLine("[服务器] 专用服务器模式（无客户端窗口）");
    } else if (hiddenWindow) {
        logLine("[运行] 隐藏窗口验证模式");
    }
    if (renderMode) {
        logLine(std::string(Tr("[运行] 渲染模式：")) + std::to_string(effectiveRenderFps) +
                Tr(" FPS，共 ") + std::to_string(renderFrameLimit) + Tr(" 帧，输出 ") +
                platform::PathToUtf8(resolvedRenderOutput));
    }
    g_runtimeScenes.clear();
    for (const fs::path& included : projectScenes.includedScenes) {
        RuntimeSceneEntry entry;
        entry.path = included;
        entry.reference = ProjectSceneFileReference(projectRoot, included);
        entry.fileName = platform::PathToUtf8(included.filename());
        g_runtimeScenes.push_back(std::move(entry));
    }
    g_runtimeSceneIndex = 0;
    g_runtimeCurrentScene = ProjectSceneFileReference(projectRoot, scenePath);
    for (size_t i = 0; i < g_runtimeScenes.size(); ++i) {
        if (NormalizedSceneLookup(g_runtimeScenes[i].reference) ==
            NormalizedSceneLookup(g_runtimeCurrentScene)) {
            g_runtimeSceneIndex = i;
            g_runtimeCurrentScene = g_runtimeScenes[i].reference;
            break;
        }
    }
    g_runtimePendingScene.clear();
    g_runtimeSceneSwitchBusy = false;

    // Native plugins provide runtime plugin components. A packaged game loads
    // the plugin folders bundled next to its project files; an editor-launched
    // `--run` uses the user's installed (enabled) plugins.
    const bool packagedProject =
        fs::is_regular_file(projectRoot / L".intro_packaged", ec);
    ec.clear();
    Plugins().InitializeRuntime(packagedProject ? (projectRoot / L"plugins")
                                                : fs::path{});
    struct PluginRuntimeShutdown {
        ~PluginRuntimeShutdown() { Plugins().Shutdown(); }
    } pluginRuntimeShutdown;

    ScriptLibrary library;
    std::string libraryError;
    if (!library.Load(ScriptLibraryPath(projectRoot), &libraryError)) {
        logLine(std::string(Tr("[错误] ")) + libraryError);
        return 4;
    }
    const IE::ScriptApi* api = library.Api();
    logLine(std::string(Tr("[运行] 已加载脚本库：")) + std::to_string(api->GetClassCount ? api->GetClassCount() : 0) +
            Tr(" 个组件类"));

    g_fixedInterval = renderMode ? renderStep : ReadProjectFixedInterval(projectRoot);
    g_fixedTime = 0.0f;
    g_fixedAccumulator = 0.0f;

    std::vector<std::unique_ptr<RuntimeInstance>> runtime;
    std::vector<std::unique_ptr<ObjectTransformEntry>> objectTransforms;
    std::map<int, std::unique_ptr<IE::Collider>> colliderHandles;
    std::map<int, std::unique_ptr<IE::Rigidbody>> rigidbodyHandles;
    std::unique_ptr<physics::PhysicsWorld> physicsWorld;
    g_runtimeDoc = &doc;
    g_runtimeApi = api;
    g_runtimeLibrary = &library;
    g_componentRuntime = &runtime;
    g_objectTransforms = &objectTransforms;
    g_colliderHandles = &colliderHandles;
    g_rigidbodyHandles = &rigidbodyHandles;
    g_networkLog = logLine;
    PlayerNetResetRuntime();
    if (api->InitNetwork) {
        api->InitNetwork(&g_playerNetworkApi);
    }
    const auto mountSceneRuntime = [&](SceneDocument& source) {
        physicsWorld = std::make_unique<physics::PhysicsWorld>();
        g_physicsWorld = physicsWorld.get();
        physicsWorld->Initialize(source);
        g_actionPlaybacks.clear();
        for (const SceneObject& object : source.Objects()) {
            for (size_t s = 0; s < object.scripts.size(); ++s) {
                const SceneScriptInstance& script = object.scripts[s];
                const bool isPluginPath = script.path.rfind("@plugin/", 0) == 0;
                std::string runtimeClassName = script.className;
                if (isPluginPath && runtimeClassName.empty()) {
                    runtimeClassName = script.path.substr(std::strlen("@plugin/"));
                }
                if (script.path.empty() || runtimeClassName.empty()) {
                    continue;
                }
                if (isPluginPath) {
                    const ScriptClassInfo* info =
                        Plugins().FindComponentClassInfo(runtimeClassName);
                    if (info == nullptr) {
                        logLine(std::string(Tr("[警告] 未找到插件组件：")) + runtimeClassName);
                        continue;
                    }
                    auto* component = new PluginRuntimeComponent(runtimeClassName, *info);
                    component->ApplySceneFields(script.fields);
                    auto instance = std::make_unique<RuntimeInstance>();
                    instance->objectId = object.id;
                    instance->scriptIndex = static_cast<int>(s);
                    instance->className = runtimeClassName;
                    instance->scriptPath = script.path;
                    instance->component = component;
                    instance->pluginComponent = true;
                    logLine(std::string(Tr("[运行] 挂载组件：")) + runtimeClassName + " → " +
                            object.name);
                    runtime.push_back(std::move(instance));
                    continue;
                }
                const int classIndex = library.FindClass(runtimeClassName);
                if (classIndex < 0) {
                    logLine(std::string(Tr("[警告] 未找到脚本组件类 ")) + script.className + Tr("（") +
                            script.path + Tr("）"));
                    continue;
                }
                IE::Component* component = api->Create ? api->Create(classIndex) : nullptr;
                if (!component) {
                    logLine(std::string(Tr("[警告] 无法创建脚本组件 ")) + script.className);
                    continue;
                }
                auto instance = std::make_unique<RuntimeInstance>();
                instance->objectId = object.id;
                instance->scriptIndex = static_cast<int>(s);
                instance->classIndex = classIndex;
                instance->className = script.className;
                instance->scriptPath = script.path;
                instance->component = component;
                IE::Transform* transform = GetOrCreateObjectTransform(object.id);
                if (api->AttachTransform && transform != nullptr) {
                    api->AttachTransform(component, transform);
                }
                // Push the inspector's field values (including user edits) into
                // the freshly created component before Start / Update run.
                const int fieldCount = api->GetFieldCount ? api->GetFieldCount(classIndex) : 0;
                for (int f = 0; f < fieldCount; ++f) {
                    const char* fieldName =
                        api->GetFieldName ? api->GetFieldName(classIndex, f) : nullptr;
                    if (!fieldName) {
                        continue;
                    }
                    const int fieldType =
                        api->GetFieldType ? api->GetFieldType(classIndex, f) : 0;
                    for (const SceneScriptField& field : script.fields) {
                        if (field.name != fieldName) {
                            continue;
                        }
                        if (fieldType == static_cast<int>(ScriptFieldType::String)) {
                            if (api->SetFieldString) {
                                api->SetFieldString(classIndex, component, f,
                                                    field.text.c_str());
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
                logLine(std::string(Tr("[运行] 挂载组件：")) + script.className + " → " + object.name);
                runtime.push_back(std::move(instance));
            }
        }
    };
    mountSceneRuntime(doc);
    if (api->InitComponentLookup) {
        api->InitComponentLookup(&PlayerFindComponent, &PlayerFindComponents);
    }

    int exitCode = 0;
    const auto destroySceneRuntime = [&]() {
        PlayerNetShutdownRuntime(true);
        if (!api) {
            return;
        }
        for (auto it = runtime.rbegin(); it != runtime.rend(); ++it) {
            RuntimeInstance& instance = **it;
            if (!instance.component) {
                continue;
            }
            if (instance.pluginComponent) {
                auto* pluginComponent =
                    static_cast<PluginRuntimeComponent*>(instance.component);
                try {
                    Plugins().DestroyPluginComponent(pluginComponent->GetComponentId(),
                                                     instance.objectId,
                                                     pluginComponent->BuildFieldsJson());
                } catch (...) {
                }
                delete pluginComponent;
            } else {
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
            }
            instance.component = nullptr;
        }
        runtime.clear();
        g_actionPlaybacks.clear();
        objectTransforms.clear();
        colliderHandles.clear();
        rigidbodyHandles.clear();
        physicsWorld.reset();
        g_physicsWorld = nullptr;
    };
    const auto destroyRuntime = [&]() {
        destroySceneRuntime();
        g_componentRuntime = nullptr;
        g_objectTransforms = nullptr;
        g_colliderHandles = nullptr;
        g_rigidbodyHandles = nullptr;
        g_runtimeDoc = nullptr;
        g_runtimeApi = nullptr;
        g_runtimeLibrary = nullptr;
        g_networkLog = nullptr;
        g_runtimeScenes.clear();
        g_runtimeCurrentScene.clear();
        g_runtimePendingScene.clear();
        g_runtimeSceneSwitchBusy = false;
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
    if (renderMode) {
        // The video frame size is fixed for the whole recording (H.264 needs
        // even dimensions), so the render window cannot be resized.
        windowWidth = std::max(2, windowWidth & ~1);
        windowHeight = std::max(2, windowHeight & ~1);
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, renderMode ? GLFW_FALSE : GLFW_TRUE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    const std::wstring wideTitle = platform::Utf8ToWide(
        std::string(Tr(renderMode ? "Intro Engine 渲染 — " : "Intro Engine 运行 — ")) +
        platform::PathToUtf8(projectRoot.filename()));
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
    PlayerResetWindowState(hiddenWindow, platform::WideToUtf8(wideTitle),
                           workX + (workWidth - windowWidth) / 2,
                           workY + (workHeight - windowHeight) / 2, windowWidth,
                           windowHeight);
    glfwSetCharCallback(window, &PlayerCharCallback);
    glfwSetKeyCallback(window, &PlayerKeyCallback);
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
        g_uiRuntime = nullptr;
        if (!error.empty()) {
            logLine(error);
        }
        destroyRuntime();
        PlayerShutdownAudio();
        library.Unload();
        g_playerLogLine = nullptr;
        g_playerWindow = nullptr;
        g_playerWindowState = PlayerWindowState{};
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
    UiWidgetSystem uiRuntime;
    uiRuntime.Reset();
    g_uiRuntime = &uiRuntime;
    PlayerInitAudio(projectRoot, hiddenWindow);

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
    if (api->InitMouseButtons) {
        api->InitMouseButtons(&PlayerGetMouseButton, &PlayerGetMouseButtonDown,
                              &PlayerGetMouseButtonUp);
    }
    static const IE::Detail::PhysicsApi physicsApi = {
        &PlayerPhysicsApply,
        &PlayerPhysicsMove,
    };
    static const IE::Detail::GameObjectApi gameObjectApi = {
        &PlayerApiFindObject,
        &PlayerApiCreateObject,
        &PlayerApiDuplicateObject,
        &PlayerApiIsObject,
        &PlayerApiGetObjectName,
        &PlayerApiSetObjectName,
        &PlayerApiGetObjectParent,
        &PlayerApiSetObjectParent,
        &PlayerApiGetObjectCollection,
        &PlayerApiSetObjectCollection,
        &PlayerApiDeleteObject,
        &PlayerApiGetRootCollection,
        &PlayerApiFindCollection,
        &PlayerApiCreateCollection,
        &PlayerApiGetCollectionName,
        &PlayerApiGetTransform,
        &PlayerApiHasBuiltinComponent,
        &PlayerApiAddBuiltinComponent,
        &PlayerApiRemoveBuiltinComponent,
        &PlayerApiFindScriptComponent,
        &PlayerApiFindScriptComponents,
        &PlayerApiAddScriptComponent,
        &PlayerApiRemoveScriptComponent,
        &PlayerApiGetFieldType,
        &PlayerApiGetFieldValue,
        &PlayerApiSetFieldValue,
        &PlayerApiGetFieldString,
        &PlayerApiSetFieldString,
        &PlayerApiGetObjectVisible,
        &PlayerApiSetObjectVisible,
        &PlayerApiGetUiComponent,
        &PlayerUiWasClicked,
        &PlayerUiIsDragging,
        &PlayerApiGetMeshRendererCount,
        &PlayerApiGetFaceRenderer,
        &PlayerApiSetFaceRenderer,
        &PlayerApiSetFaceRenderers,
        &PlayerActionPlay,
        &PlayerActionStop,
        &PlayerActionIsPlaying,
        &PlayerActionExists,
        &PlayerActionStopAll,
        &PlayerActionPlayCollection,
        &PlayerActionStopCollection,
        &PlayerApiGetPhysicsComponent,
        &physicsApi,
        &PlayerApiSetViewportCamera,
        &PlayerApiGetViewportCamera,
    };
    if (api->InitGameObject) {
        api->InitGameObject(&gameObjectApi);
    }
    api->SetDeltaTime(0.0f);
    if (api->SetFPS) {
        api->SetFPS(0.0f);
    }
    if (api->InitFixedInterval) {
        api->InitFixedInterval(&PlayerSetFixedInterval);
    }
    if (api->SetFixedInterval) {
        api->SetFixedInterval(g_fixedInterval);
    }
    if (api->SetFixedTime) {
        api->SetFixedTime(0.0f);
    }
    static const IE::Detail::AudioApi audioApi = {
        &PlayerAudioPlay,
        &PlayerAudioStop,
        &PlayerAudioPause,
        &PlayerAudioResume,
        &PlayerAudioIsPlaying,
        &PlayerAudioIsPaused,
        &PlayerAudioSetVolume,
        &PlayerAudioGetVolume,
        &PlayerAudioGetDuration,
        &PlayerAudioGetPosition,
        &PlayerAudioSetPosition,
    };
    static const IE::Detail::WindowApi windowApi = {
        &PlayerWindowGetSize,
        &PlayerWindowGetPosition,
        &PlayerWindowGetTitle,
        &PlayerWindowSetSize,
        &PlayerWindowSetPosition,
        &PlayerWindowSetTitle,
        &PlayerWindowIsFullscreen,
        &PlayerWindowSetFullscreen,
        &PlayerWindowIsDecorated,
        &PlayerWindowSetDecorated,
        &PlayerWindowRequestClose,
    };
    if (api->InitAudio) {
        api->InitAudio(&audioApi);
    }
    if (api->InitWindow) {
        api->InitWindow(&windowApi);
    }
    static const IE::Detail::SceneApi sceneApi = {
        &PlayerSceneIsIncluded,
        &PlayerSceneSwitchTo,
        &PlayerSceneCurrent,
    };
    if (api->InitScene) {
        api->InitScene(&sceneApi);
    }
    if (autoStartServer) {
        if (!PlayerNetStartServer(autoStartPort, 16)) {
            const std::string message =
                std::string(Tr("[错误] 专用服务器启动失败：")) + PlayerNetGetLastError();
            logLine(message);
            return shutdown(10, std::string());
        }
        logLine(std::string(Tr("[运行] 专用服务器已自动启动，端口 ")) + std::to_string(PlayerNetGetPort()));
    }
    if (!hiddenWindow) {
        glfwShowWindow(window);
    }

    // Applies a scene-switch request queued by IE::Scene::SwitchTo. Called only
    // after a script callback has returned, so the old components can be
    // destroyed and the new scene mounted without invalidating the call stack.
    const auto performPendingSceneSwitch = [&]() -> bool {
        if (g_runtimePendingScene.empty()) {
            return false;
        }
        const std::string requested = g_runtimePendingScene;
        g_runtimePendingScene.clear();
        int targetIndex = -1;
        for (size_t i = 0; i < g_runtimeScenes.size(); ++i) {
            if (NormalizedSceneLookup(g_runtimeScenes[i].reference) ==
                NormalizedSceneLookup(requested)) {
                targetIndex = static_cast<int>(i);
                break;
            }
        }
        if (targetIndex < 0) {
            logLine(std::string(Tr("[错误] 切换场景失败：该场景不在包含场景中：")) + requested);
            return false;
        }
        RuntimeSceneEntry& target = g_runtimeScenes[static_cast<size_t>(targetIndex)];
        SceneDocument nextDoc;
        if (!nextDoc.LoadFromFile(target.path)) {
            logLine(std::string(Tr("[错误] 切换场景失败：无法加载 ")) + target.reference);
            return false;
        }
        if (nextDoc.DefaultCameraId() < 0) {
            logLine(std::string(Tr("[错误] 切换场景失败：")) + target.reference + Tr(" 没有默认相机"));
            return false;
        }

        g_runtimeSceneSwitchBusy = true;
        destroySceneRuntime();
        doc = std::move(nextDoc);
        g_fixedAccumulator = 0.0f;
        g_fixedTime = 0.0f;
        if (api->SetFixedTime) {
            api->SetFixedTime(0.0f);
        }
        uiRuntime.Reset();
        g_playerPendingChars.clear();
        g_playerPendingKeys.clear();
        mountSceneRuntime(doc);
        g_runtimeSceneIndex = static_cast<size_t>(targetIndex);
        g_runtimeCurrentScene = target.reference;
        g_runtimeSceneSwitchBusy = false;
        logLine(std::string(Tr("[运行] 切换场景：")) + target.reference);
        return true;
    };

    Mp4Writer videoWriter;
    bool videoReady = true;
    if (renderMode) {
        int initialFbWidth = 0;
        int initialFbHeight = 0;
        glfwGetFramebufferSize(window, &initialFbWidth, &initialFbHeight);
        std::string videoError;
        if (!videoWriter.Open(resolvedRenderOutput,
                              static_cast<uint32_t>(std::max(0, initialFbWidth)),
                              static_cast<uint32_t>(std::max(0, initialFbHeight)),
                              static_cast<uint32_t>(effectiveRenderFps), &videoError)) {
            logLine(std::string(Tr("[错误] ")) + videoError);
            videoReady = false;
            exitCode = 11;
        }
    }
    std::vector<uint8_t> capturedFrame;

    double lastTime = glfwGetTime();
    double fpsStart = lastTime;
    int fpsFrames = 0;
    float fps = renderMode ? static_cast<float>(effectiveRenderFps) : 0.0f;
    bool runtimeError = false;
    bool captureWritten = false;
    bool presentRetryLogged = false;

    int presentedFrames = 0;
    while (videoReady && !glfwWindowShouldClose(window) &&
           (renderMode ? presentedFrames < renderFrameLimit
                       : (maxFrames <= 0 || presentedFrames < maxFrames))) {
        glfwPollEvents();
        const double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;
        if (renderMode) {
            // Offline render clock: every output frame advances the simulation
            // by exactly 1 / renderFps. A slow frame only delays the next one
            // (no catch-up steps).
            dt = renderStep;
        } else {
            if (!(dt > 0.0f)) {
                dt = 0.0f;
            }
            if (dt > 0.1f) {
                dt = 0.1f;
            }
            if (hiddenWindow) {
                // Deterministic automation clock: hidden validation runs always
                // advance exactly 1/60 s per frame regardless of machine speed.
                dt = 1.0f / 60.0f;
            }
        }

        int fbWidth = 0;
        int fbHeight = 0;
        glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
        if (fbWidth <= 0 || fbHeight <= 0) {
            glfwWaitEventsTimeout(0.016);
            continue;
        }

        // Refresh the smoothed FPS before scripts run so Time::GetFPS()
        // returns the value scripts would read.
        if (renderMode) {
            fps = static_cast<float>(effectiveRenderFps);
        } else {
            fpsFrames += 1;
            const double fpsElapsed = now - fpsStart;
            if (fpsElapsed >= 0.5) {
                fps = static_cast<float>(static_cast<double>(fpsFrames) / fpsElapsed);
                fpsFrames = 0;
                fpsStart = now;
            }
        }

        // ---- Tick script components ------------------------------------
        api->SetDeltaTime(dt);
        if (api->SetFPS) {
            api->SetFPS(fps);
        }
        for (int button = 0; button < 8; ++button) {
            bool down = false;
            if (!hiddenWindow && g_playerWindow != nullptr) {
                down = glfwGetMouseButton(g_playerWindow, button) == GLFW_PRESS;
            }
            g_mouseButtonPressed[button] = down && !g_mouseButtonHeld[button];
            g_mouseButtonReleased[button] = !down && g_mouseButtonHeld[button];
            g_mouseButtonHeld[button] = down;
        }
        GpuSceneCamera camera;
        if (!BuildGpuCamera(doc, camera)) {
            camera = GpuSceneCamera{};
        }
        UiWidgetCamera uiCamera;
        uiCamera.eye = camera.eye;
        uiCamera.right = camera.right;
        uiCamera.up = camera.up;
        uiCamera.forward = camera.forward;
        uiCamera.perspective = camera.perspective;
        uiCamera.tanHalfFov = camera.tanHalfFov;
        uiCamera.orthoSize = camera.orthoSize;
        uiCamera.nearPlane = camera.nearPlane;
        uiCamera.farPlane = camera.farPlane;
        UiWidgetInput uiInput;
        (void)PlayerGetMousePosition(&uiInput.mouseX, &uiInput.mouseY);
        uiInput.mouseDown = g_mouseButtonHeld[0];
        uiInput.mousePressed = g_mouseButtonPressed[0];
        uiInput.mouseReleased = g_mouseButtonReleased[0];
        uiInput.chars.swap(g_playerPendingChars);
        uiInput.keys.swap(g_playerPendingKeys);
        uiInput.ctrl = glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
                       glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;
        uiInput.shift = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        uiInput.alt = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS ||
                      glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
        uiRuntime.Update(doc, {static_cast<float>(fbWidth), static_cast<float>(fbHeight)},
                         uiCamera, uiInput, dt, &fonts, projectRoot);

        // ---- Fixed timestep: FixedUpdate + physics -----------------------
        // Accumulate real frame time; every time the configured interval
        // (project settings "fixedTimestep", default 0.02 s) is reached, run
        // each component's FixedUpdate and then one physics step. In offline
        // render mode FixedUpdate runs exactly once per frame at the render
        // frame rate, matching Update.
        if (renderMode) {
            g_fixedInterval = renderStep;
            if (api->SetFixedInterval) {
                api->SetFixedInterval(g_fixedInterval);
            }
            g_fixedAccumulator = g_fixedInterval;
        } else {
            g_fixedAccumulator += dt;
        }
        int fixedStepsThisFrame = 0;
        constexpr int kMaxFixedStepsPerFrame = 8;
        while (g_fixedInterval > 0.0f &&
               g_fixedAccumulator + 1.0e-6f >= g_fixedInterval &&
               fixedStepsThisFrame < kMaxFixedStepsPerFrame &&
               g_runtimePendingScene.empty()) {
            g_fixedAccumulator -= g_fixedInterval;
            if (g_fixedAccumulator < 0.0f) {
                g_fixedAccumulator = 0.0f;
            }
            g_fixedTime += g_fixedInterval;
            if (api->SetFixedTime) {
                api->SetFixedTime(g_fixedTime);
            }
            for (size_t index = 0; index < runtime.size(); ++index) {
                RuntimeInstance* pointer = runtime[index].get();
                if (pointer == nullptr || !pointer->component || pointer->removed) {
                    continue;
                }
                RuntimeInstance& instance = *pointer;
                if (doc.FindObject(instance.objectId) == nullptr) {
                    instance.removed = true;
                    continue;
                }
                try {
                    if (!instance.started) {
                        instance.started = true;
                        if (instance.pluginComponent) {
                            Plugins().StartPluginComponent(instance.className,
                                                           instance.objectId);
                        } else if (api->CallStart) {
                            api->CallStart(instance.component);
                        }
                    }
                    if (!instance.removed && instance.component) {
                        if (instance.pluginComponent) {
                            auto* pluginComponent =
                                static_cast<PluginRuntimeComponent*>(instance.component);
                            std::string patch;
                            if (Plugins().FixedUpdatePluginComponent(
                                    instance.className, instance.objectId, g_fixedInterval,
                                    pluginComponent->BuildFieldsJson(), &patch)) {
                                pluginComponent->ApplyFieldsJson(patch);
                            }
                        } else if (api->CallFixedUpdate) {
                            api->CallFixedUpdate(instance.component);
                        }
                    }
                } catch (const std::exception& ex) {
                    logLine(std::string(Tr("[错误] 脚本 ")) + instance.className + Tr(" FixedUpdate 异常：") +
                            ex.what());
                    runtimeError = true;
                    break;
                } catch (...) {
                    logLine(std::string(Tr("[错误] 脚本 ")) + instance.className + Tr(" FixedUpdate 抛出未知异常"));
                    runtimeError = true;
                    break;
                }
            }
            if (!g_runtimePendingScene.empty()) {
                CleanupRemovedRuntime();
                break;
            }
            CleanupRemovedRuntime();
            SyncObjectTransforms();
            if (runtimeError) {
                break;
            }
            physicsWorld->Step(doc, renderMode ? renderStep : g_fixedInterval);
            RefreshRigidbodyScriptTransforms();

            // Deliver collision / trigger callbacks. Both the collider owner
            // object and the Rigidbody object that owns it (when different)
            // receive the event, matching Unity's message routing.
            const std::vector<physics::PhysicsWorld::Event> events = physicsWorld->TakeEvents();
            for (const physics::PhysicsWorld::Event& event : events) {
                const int colliderIds[2] = {event.colliderA, event.colliderB};
                for (int side = 0; side < 2 && !runtimeError &&
                                      g_runtimePendingScene.empty();
                     ++side) {
                    const int otherObject = colliderIds[1 - side];
                    IE::Collider* other = GetColliderHandle(otherObject);
                    int receivers[2] = {colliderIds[side], -1};
                    const SceneObject* receiverObject = doc.FindObject(colliderIds[side]);
                    if (receiverObject != nullptr) {
                        const SceneObject* ancestor = receiverObject;
                        size_t guard = 0;
                        while (ancestor != nullptr && guard++ < 4096) {
                            if (ancestor->rigidbody.has_value()) {
                                if (ancestor->id != colliderIds[side]) {
                                    receivers[1] = ancestor->id;
                                }
                                break;
                            }
                            if (ancestor->parentObjectId < 0) break;
                            ancestor = doc.FindObject(ancestor->parentObjectId);
                        }
                    }
                    for (int receiver : receivers) {
                        if (receiver < 0 || receiver == otherObject || runtimeError ||
                            !g_runtimePendingScene.empty()) {
                            continue;
                        }
                        for (size_t index = 0; index < runtime.size(); ++index) {
                            RuntimeInstance* pointer = runtime[index].get();
                            if (pointer == nullptr || pointer->removed ||
                                pointer->component == nullptr ||
                                pointer->objectId != receiver) {
                                continue;
                            }
                            try {
                                if (pointer->pluginComponent) {
                                    auto* pluginComponent = static_cast<PluginRuntimeComponent*>(
                                        pointer->component);
                                    Plugins().PhysicsPluginComponent(
                                        pointer->className, pointer->objectId,
                                        pluginComponent->BuildFieldsJson(), event.type,
                                        otherObject);
                                } else if (api->CallPhysicsEvent) {
                                    api->CallPhysicsEvent(pointer->component, event.type, other);
                                }
                            } catch (const std::exception& ex) {
                                logLine(std::string(Tr("[错误] 脚本 ")) + pointer->className + Tr(" 物理回调异常：") +
                                        ex.what());
                                runtimeError = true;
                                break;
                            } catch (...) {
                                logLine(std::string(Tr("[错误] 脚本 ")) + pointer->className + Tr(" 物理回调抛出未知异常"));
                                runtimeError = true;
                                break;
                            }
                            if (!g_runtimePendingScene.empty()) {
                                break;
                            }
                        }
                        if (!g_runtimePendingScene.empty()) {
                            break;
                        }
                    }
                }
            }
            CleanupRemovedRuntime();
            if (runtimeError || !g_runtimePendingScene.empty()) {
                break;
            }
            ++fixedStepsThisFrame;
        }
        if (runtimeError) {
            exitCode = 7;
            break;
        }
        if (!g_runtimePendingScene.empty()) {
            (void)performPendingSceneSwitch();
        }

        for (size_t index = 0; index < runtime.size(); ++index) {
            RuntimeInstance* pointer = runtime[index].get();
            if (pointer == nullptr) {
                continue;
            }
            RuntimeInstance& instance = *pointer;
            if (!instance.component || instance.removed) {
                continue;
            }
            if (doc.FindObject(instance.objectId) == nullptr) {
                instance.removed = true;
                continue;
            }
            try {
                if (!instance.started) {
                    instance.started = true;
                    if (instance.pluginComponent) {
                        Plugins().StartPluginComponent(instance.className, instance.objectId);
                    } else if (api->CallStart) {
                        api->CallStart(instance.component);
                    }
                }
                if (!instance.removed && instance.component) {
                    if (instance.pluginComponent) {
                        auto* pluginComponent =
                            static_cast<PluginRuntimeComponent*>(instance.component);
                        std::string patch;
                        if (Plugins().UpdatePluginComponent(
                                instance.className, instance.objectId, dt,
                                pluginComponent->BuildFieldsJson(), &patch)) {
                            pluginComponent->ApplyFieldsJson(patch);
                        }
                    } else if (api->CallUpdate) {
                        api->CallUpdate(instance.component);
                    }
                }
            } catch (const std::exception& ex) {
                logLine(std::string(Tr("[错误] 脚本 ")) + instance.className + Tr(" 运行时异常：") + ex.what());
                runtimeError = true;
                break;
            } catch (...) {
                logLine(std::string(Tr("[错误] 脚本 ")) + instance.className + Tr(" 抛出未知异常"));
                runtimeError = true;
                break;
            }
            if (!g_runtimePendingScene.empty()) {
                break;
            }
        }
        CleanupRemovedRuntime();
        SyncObjectTransforms();
        PlayerNetTick(dt);
        CleanupRemovedRuntime();
        // Physics owns the Transform of every Rigidbody object: discard any
        // direct position / rotation writes scripts made during Update.
        EnforceRigidbodyTransformLock();
        if (runtimeError) {
            exitCode = 7;
            break;
        }
        if (!g_runtimePendingScene.empty()) {
            (void)performPendingSceneSwitch();
        }
        PlayerUpdateActionPlaybacks(dt);
        PlayerAudioUpdate(dt);

        // ---- Rigidbody automatic interpolation (自动补帧) ------------------
        // A Rigidbody with interpolation enabled is rendered between its pose
        // before the last fixed step and its current pose, sampled by how far
        // the fixed-step accumulator is into the next step. The simulation
        // document keeps the real stepped transforms; the overrides are
        // presentation-only and are cleared again right after RenderWindow.
        const float interpolationAlpha =
            g_fixedInterval > 0.0f
                ? std::clamp(g_fixedAccumulator / g_fixedInterval, 0.0f, 1.0f)
                : 0.0f;
        if (g_physicsWorld != nullptr) {
            g_physicsWorld->ApplyPresentationOverrides(doc, interpolationAlpha);
        }

        // Rebuild the camera from the (possibly interpolated) scene: a Camera
        // parented below an interpolating Rigidbody then sees a smooth parent
        // transform, and the drawn UI / 3D view share the same camera.
        if (!BuildGpuCamera(doc, camera)) {
            camera = GpuSceneCamera{};
        }
        uiCamera = UiWidgetCamera{};
        uiCamera.eye = camera.eye;
        uiCamera.right = camera.right;
        uiCamera.up = camera.up;
        uiCamera.forward = camera.forward;
        uiCamera.perspective = camera.perspective;
        uiCamera.tanHalfFov = camera.tanHalfFov;
        uiCamera.orthoSize = camera.orthoSize;
        uiCamera.nearPlane = camera.nearPlane;
        uiCamera.farPlane = camera.farPlane;

        // ---- Prepare the scene for the GPU through the default camera ----
        // Material evaluation / texture uploads happen here, before the UI
        // renderer waits on or acquires a swapchain image. The scene is then
        // recorded into the same command buffer as the UI, so no host wait
        // sits between scene work and presentation.
        if (!gpuScene->PrepareFrame(doc, camera, projectRoot, static_cast<uint32_t>(fbWidth),
                                    static_cast<uint32_t>(fbHeight))) {
            doc.ClearPresentationOverrides();
            logLine("[错误] GPU 场景准备失败");
            exitCode = 8;
            break;
        }

        drawList.Clear();

        uiRuntime.Draw(doc, {static_cast<float>(fbWidth), static_cast<float>(fbHeight)},
                       uiCamera, fonts, drawList, projectRoot, true);

        bool sceneRecorded = false;
        uint32_t sceneFrameIndex = 0;
        const bool presented = renderer->RenderWindow(
            drawList, fonts, theme.editorBg, VK_NULL_HANDLE,
            [&](VkCommandBuffer commandBuffer, uint32_t frameIndex, VkImageView* backgroundView) {
                sceneFrameIndex = frameIndex;
                sceneRecorded =
                    gpuScene->RecordFrame(commandBuffer, frameIndex, backgroundView);
                return sceneRecorded;
            },
            {}, renderMode ? &capturedFrame : nullptr);
        // The presentation overrides must never leak into physics or scripts
        // (they are only meaningful to the frame that was just recorded).
        doc.ClearPresentationOverrides();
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
        if (renderMode) {
            const VkExtent2D capturedExtent = renderer->Extent();
            std::string frameError;
            const bool writeOk = videoWriter.WriteFrame(capturedFrame.data(), capturedExtent.width,
                                        capturedExtent.height, &frameError);
            if (!writeOk) {
                logLine(std::string(Tr("[错误] ")) + frameError);
                exitCode = 12;
                break;
            }
            if (!hiddenWindow) {
                // Real-time pacing for the visible render window: if the frame
                // finished early, wait until its 1 / renderFps slot ends; a slow
                // frame simply starts the next one late (no catch-up).
                const double target = now + static_cast<double>(renderStep);
                const double current = glfwGetTime();
                if (target > current) {
                    std::this_thread::sleep_for(
                        std::chrono::duration<double>(target - current));
                }
            }
        }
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
                logLine(std::string(Tr("[警告] ")) + captureError);
            } else {
                logLine(std::string(Tr("[运行] 已写入运行截图：")) + captureUtf8);
            }
        }
    }

    if (renderMode && videoWriter.IsOpen()) {
        const uint32_t videoFrames = videoWriter.FrameCount();
        std::string closeError;
        if (!videoWriter.Close(&closeError)) {
            logLine(std::string(Tr("[错误] ")) + closeError);
            if (exitCode == 0) {
                exitCode = 12;
            }
        } else {
            logLine(std::string(Tr("[运行] 渲染完成：")) +
                    platform::PathToUtf8(resolvedRenderOutput) + Tr("（") +
                    std::to_string(videoFrames) + Tr(" 帧）"));
        }
    }
    g_uiRuntime = nullptr;
    destroyRuntime();
    PlayerShutdownAudio();
    library.Unload();
    gpuScene.reset();
    renderer.reset();
    vulkan->Shutdown();
    vulkan.reset();
    g_playerWindow = nullptr;
    g_playerWindowState = PlayerWindowState{};
    glfwDestroyWindow(window);
    glfwTerminate();

    logLine(std::string(Tr("[运行] 运行窗口已关闭（")) + std::to_string(presentedFrames) + Tr(" 帧）"));
    if (runLog) {
        runLog.close();
    }
    return exitCode;
}

} // namespace intro
