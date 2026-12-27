#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "log.h"
#include "material_editor.h"
#include "platform.h"
#include "scene_material.h"
#include "scene_projection.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
namespace {

using json = nlohmann::json;

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr float kPanelHeaderHeight = 34.0f;
constexpr float kExplorerRowHeight = 26.0f;
constexpr float kExplorerBaseIndent = 10.0f;
constexpr float kExplorerIndent = 14.0f;
constexpr float kMinPanelWidth = 160.0f;
constexpr float kMinPanelHeight = 110.0f;
constexpr float kPanelDragThreshold = 5.0f;
// Fly navigation tuning. Speeds are scene units per second; look sensitivity
// is radians per logical (DPI-independent) pixel of pointer travel.
constexpr float kSceneFlyDefaultSpeed = 4.0f;
constexpr float kSceneFlyMinSpeed = 0.25f;
constexpr float kSceneFlyMaxSpeed = 200.0f;
constexpr float kSceneFlyWheelFactor = 1.2f;
constexpr float kSceneFlyLookSensitivity = 0.0025f;
constexpr float kSceneFlyBoost = 4.0f;
constexpr float kSceneFlySlow = 0.2f;
constexpr float kSceneFlyMaxPitch = kPi * 0.5f - 0.001f;
constexpr float kSceneFlyMaxStepSeconds = 0.25f;
constexpr double kDoubleClickSeconds = 0.45;
constexpr double kExplorerTypeAheadSeconds = 1.0;
constexpr size_t kExplorerTypeAheadMaxCodepoints = 64;
constexpr float kMenuOpenSeconds = 0.16f;
constexpr float kMenuCloseSeconds = 0.13f;
constexpr float kMenuHoverSeconds = 0.08f;
constexpr size_t kMaxEntryNameCodepoints = 120;
constexpr size_t kMaxRootPathCodepoints = 512;
constexpr const wchar_t* kPendingEntryKey = L"\x0001inline-new-entry";

Rect MaterialBodyArea(const Rect& panelRect, const Rect& headerRect) {
    const float top = headerRect.h > 0.0f ? headerRect.bottom() : panelRect.y;
    return {panelRect.x, top, panelRect.w, std::max(0.0f, panelRect.bottom() - top)};
}

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

bool ContainsHeldKey(const UiInput& input, int key) {
    return std::find(input.keysHeld.begin(), input.keysHeld.end(), key) !=
           input.keysHeld.end();
}

bool StartsWithIgnoreCase(const std::string& name, const std::string& prefix) {
    if (prefix.empty() || prefix.size() > name.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        auto lower = [](char c) -> char {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        };
        if (lower(name[i]) != lower(prefix[i])) {
            return false;
        }
    }
    return true;
}

const char* PanelBaseLabel(PanelType type) {
    switch (type) {
    case PanelType::FileExplorer:
        return "文件资源管理器";
    case PanelType::CodeEditor:
        return "代码编辑器";
    case PanelType::SceneEditor:
        return "场景编辑器";
    case PanelType::MaterialGraph:
        return "材质编辑器";
    }
    return "";
}

const char* ExplorerActionLabel(ExplorerAction action) {
    switch (action) {
    case ExplorerAction::NewFile:
        return "新建文件";
    case ExplorerAction::NewFolder:
        return "新建文件夹";
    case ExplorerAction::Copy:
        return "复制";
    case ExplorerAction::Cut:
        return "剪切";
    case ExplorerAction::Paste:
        return "粘贴";
    case ExplorerAction::Rename:
        return "重命名";
    case ExplorerAction::Delete:
        return "删除";
    case ExplorerAction::Refresh:
        return "刷新";
    case ExplorerAction::EditRoot:
        return "编辑根目录";
    case ExplorerAction::Count:
        break;
    }
    return "";
}

const char* ExplorerActionShortcut(ExplorerAction action) {
    switch (action) {
    case ExplorerAction::NewFile:
        return "Ctrl+Alt+N";
    case ExplorerAction::NewFolder:
        return "Ctrl+Alt+M";
    case ExplorerAction::Copy:
        return "Ctrl+C";
    case ExplorerAction::Cut:
        return "Ctrl+X";
    case ExplorerAction::Paste:
        return "Ctrl+V";
    case ExplorerAction::Rename:
        return "F2";
    case ExplorerAction::Delete:
        return "Delete";
    case ExplorerAction::Refresh:
        return "";
    case ExplorerAction::EditRoot:
        return "F2";
    case ExplorerAction::Count:
        break;
    }
    return "";
}

bool ActionHasSeparatorAfter(int index) {
    return index == static_cast<int>(ExplorerAction::NewFolder) ||
           index == static_cast<int>(ExplorerAction::Paste) ||
           index == static_cast<int>(ExplorerAction::Delete);
}

size_t Utf8CodepointCount(const std::string& text) {
    size_t count = 0;
    size_t index = 0;
    while (index < text.size()) {
        (void)Utf8Decode(text, index);
        ++count;
    }
    return count;
}

bool ValidateEntryName(const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "名称不能为空";
        return false;
    }
    if (name == "." || name == "..") {
        error = "名称无效";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            error = "名称包含无效字符";
            return false;
        }
    }
    if (name.back() == ' ' || name.back() == '.') {
        error = "名称不能以空格或点结尾";
        return false;
    }
    const std::wstring wide = platform::Utf8ToWide(name);
    if (wide.empty()) {
        error = "名称无效";
        return false;
    }
    if (wide.size() > 255) {
        error = "名称过长";
        return false;
    }
    const size_t dot = name.find('.');
    const std::string base = ToLowerAscii(name.substr(0, dot));
    static const char* kReservedNames[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2",
                                           "com3", "com4", "com5", "com6", "com7", "com8",
                                           "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
                                           "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char* reserved : kReservedNames) {
        if (base == reserved) {
            error = "该名称为系统保留名称";
            return false;
        }
    }
    error.clear();
    return true;
}

bool SamePathIgnoringCase(const std::filesystem::path& a, const std::filesystem::path& b) {
    return _wcsicmp(a.wstring().c_str(), b.wstring().c_str()) == 0;
}

void EraseExpandedPrefix(std::set<std::wstring>& expanded,
                         const std::filesystem::path& path) {
    const std::wstring key = path.wstring();
    std::wstring prefix = key;
    prefix.push_back(std::filesystem::path::preferred_separator);
    for (auto it = expanded.begin(); it != expanded.end();) {
        if (*it == key || (it->size() > prefix.size() &&
                           it->compare(0, prefix.size(), prefix) == 0)) {
            it = expanded.erase(it);
        } else {
            ++it;
        }
    }
}

std::filesystem::path UniqueCopyTarget(const std::filesystem::path& source,
                                       const std::filesystem::path& directory) {
    std::error_code ec;
    const std::filesystem::path direct = directory / source.filename();
    if (!std::filesystem::exists(direct, ec)) {
        return direct;
    }
    const bool isDirectory = std::filesystem::is_directory(source, ec);
    const std::filesystem::path stem = source.stem();
    const std::filesystem::path extension = source.extension();
    for (int index = 2; index < 1000; ++index) {
        std::filesystem::path name;
        if (isDirectory) {
            name = source.filename().wstring() + L" (" + std::to_wstring(index) + L")";
        } else {
            name = stem.wstring() + L" (" + std::to_wstring(index) + L")" +
                   extension.wstring();
        }
        const std::filesystem::path candidate = directory / name;
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return {};
}

bool PathIsInsideOrEqual(const std::filesystem::path& candidate,
                         const std::filesystem::path& directory) {
    const std::wstring candidateKey = candidate.lexically_normal().wstring();
    const std::wstring directoryKey = directory.lexically_normal().wstring();
    if (candidateKey == directoryKey) {
        return true;
    }
    std::wstring prefix = directoryKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    return candidateKey.size() > prefix.size() &&
           candidateKey.compare(0, prefix.size(), prefix) == 0;
}

bool WideHasPrefix(const std::wstring& value, const std::wstring& prefix) {
    if (value.size() < prefix.size()) {
        return false;
    }
    return _wcsnicmp(value.c_str(), prefix.c_str(), prefix.size()) == 0;
}

std::filesystem::path TranslatePathPrefix(const std::filesystem::path& path,
                                          const std::filesystem::path& oldPrefix,
                                          const std::filesystem::path& newPrefix) {
    const std::wstring key = path.lexically_normal().wstring();
    const std::wstring oldKey = oldPrefix.lexically_normal().wstring();
    if (SamePathIgnoringCase(path, oldPrefix)) {
        return newPrefix;
    }
    std::wstring prefix = oldKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    if (key.size() > prefix.size() && WideHasPrefix(key, prefix)) {
        return std::filesystem::path(newPrefix.wstring() + key.substr(oldKey.size()));
    }
    return path;
}

bool PathIsSame(const std::filesystem::path& a, const std::filesystem::path& b) {
    return SamePathIgnoringCase(a.lexically_normal(), b.lexically_normal());
}

bool IsSceneFilePath(const std::filesystem::path& path) {
    return ToLowerAscii(platform::PathToUtf8(path.extension())) == ".iscene";
}

bool IsMaterialFilePath(const std::filesystem::path& path) {
    return ToLowerAscii(platform::PathToUtf8(path.extension())) == ".imaterial";
}

bool IsScriptFilePath(const std::filesystem::path& path) {
    return ToLowerAscii(platform::PathToUtf8(path.extension())) == ".cpp";
}

bool IsImageFilePath(const std::filesystem::path& path) {
    const std::string ext = ToLowerAscii(platform::PathToUtf8(path.extension()));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".gif" ||
           ext == ".tif" || ext == ".tiff";
}

constexpr Color kSceneAxisXColor{0xE5, 0x48, 0x4D, 255};
constexpr Color kSceneAxisYColor{0x5F, 0xBF, 0x4A, 255};
constexpr Color kSceneAxisZColor{0x4A, 0x80, 0xE0, 255};
// Fixed world-space rendering distance of the perspective viewport grid.
// These are intentionally independent of SceneViewState::distance (the wheel
// / trackpad / +/- orbit zoom): scrolling must only change the camera
// position, never how far the ground grid is rendered or where it fades out.
constexpr float kSceneGridRenderStart = 80.0f;
constexpr float kSceneGridRenderEnd = 320.0f;
// Ground lines may pass very close beneath the camera when zoomed in; keep
// them until then so the near ground does not vanish at the orbit minimum.
constexpr float kSceneGridNearClip = 0.01f;
// A perspective grid LOD level is only drawn while its projected line spacing
// is at least this many pixels; coarser levels then take over, so the far
// horizon never piles up into sub-pixel lines. The grid is emitted as plain
// 1-pixel quads without per-fragment antialiasing, so lines packed closer than
// a few pixels beat against the pixel raster and read as wavy moire bands. Fade
// a level before it falls below this spacing, while it is still faint enough
// that its disappearance is a gentle transition rather than a visible patch.
constexpr float kSceneGridMinLineSpacingPixels = 4.0f;
// Perspective LOD levels subdivide by decades like Blender's grid: each level
// draws the lines that subdivide the next (10x coarser) level. Its lines are
// faint minor lines while a finer level is still visible, and crossfade to the
// bold major weight as that finer level fades out with distance.
constexpr float kSceneGridLodRatio = 10.0f;
constexpr int kSceneGridLodStep = 10;
constexpr int kSceneGridMaxPerspectiveLevels = 16;
// Smallest world-space ground cell the grid may subdivide down to. Zooming in
// past this point keeps the finest lines as a fixed 0.5 x 0.5 cell instead of
// growing ever finer sub-grids. Coarser LOD levels still step by the same 10x
// ratio above it (0.5, 5, 50, ...).
constexpr float kSceneGridMinCellSize = 0.5f;
constexpr float kSceneGridMinorLineAlpha = 34.0f;
constexpr float kSceneGridMajorLineAlpha = 64.0f;

Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct ViewportCamera {
    Vec3 eye{};
    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};
    Vec2 center{};
    float focal = 1.0f;
    float orthoScale = 1.0f;
    bool perspective = true;
    float nearPlane = kSceneNearPlane;
};

float WrapSceneOrbitPitch(float pitch) {
    const float fullTurn = kPi * 2.0f;
    float wrapped = std::fmod(pitch + kPi, fullTurn);
    if (wrapped < 0.0f) {
        wrapped += fullTurn;
    }
    return wrapped - kPi;
}

ViewportCamera BuildViewportCamera(const SceneViewState& view, const Rect& body) {
    ViewportCamera camera;
    if (view.cameraPreview.active) {
        // Look through the selected Camera component: its Transform gives the
        // basis and its lens / projection replaces the observation camera's
        // fixed 45 degree perspective and orbit distance.
        const SceneCameraPreviewState& preview = view.cameraPreview;
        camera.eye = preview.eye;
        camera.forward = preview.forward;
        camera.right = preview.right;
        camera.up = preview.up;
        const Rect frame = preview.FrameRect(body);
        camera.center = frame.center();
        camera.perspective = preview.perspective;
        if (preview.perspective) {
            camera.focal = std::max(1.0f, frame.h * 0.5f /
                                             std::max(preview.tanHalfFov, 1.0e-5f));
        } else {
            camera.orthoScale = std::max(frame.h * 0.5f /
                                             std::max(preview.orthoSize, 1.0e-5f),
                                         1.0e-6f);
        }
        camera.nearPlane = preview.nearPlane;
        return camera;
    }
    camera.center = body.center();
    const float cp = std::cos(view.pitch);
    const float sp = std::sin(view.pitch);
    const float cy = std::cos(view.yaw);
    const float sy = std::sin(view.yaw);
    const Vec3 dir{cp * sy, -cp * cy, sp};
    camera.eye = view.target + dir * view.distance;
    camera.forward = dir * -1.0f;
    camera.right = {cy, sy, 0.0f};
    // Cross product stays well-defined exactly at the poles (cp = 0), where
    // the explicit {-sy*sp, cy*sp, cp} formula would collapse to zero.
    camera.up = Cross(camera.right, camera.forward);
    camera.perspective = view.perspective;
    const float fov = kPi * 0.25f; // 45 degrees, close to Blender's default lens.
    camera.focal = std::max(1.0f, body.h * 0.5f / std::tan(fov * 0.5f));
    camera.orthoScale = camera.focal / std::max(view.distance, 0.01f);
    return camera;
}

Vec3 ToCameraSpace(const ViewportCamera& camera, const Vec3& p) {
    const Vec3 rel = p - camera.eye;
    return {Dot(rel, camera.right), Dot(rel, camera.up), Dot(rel, camera.forward)};
}

Vec2 ProjectCameraPoint(const ViewportCamera& camera, const Vec3& p) {
    if (camera.perspective) {
        const float inv = 1.0f / p.z;
        return {camera.center.x + p.x * inv * camera.focal,
                camera.center.y - p.y * inv * camera.focal};
    }
    return {camera.center.x + p.x * camera.orthoScale,
            camera.center.y - p.y * camera.orthoScale};
}

bool ProjectSceneSegment(const ViewportCamera& camera, const Vec3& a, const Vec3& b, Vec2& outA,
                         Vec2& outB, float nearClip = 0.05f) {
    Vec3 ca = ToCameraSpace(camera, a);
    Vec3 cb = ToCameraSpace(camera, b);
    if (camera.perspective) {
        const float kNear = nearClip;
        if (ca.z < kNear && cb.z < kNear) {
            return false;
        }
        if (ca.z < kNear) {
            const float t = (kNear - ca.z) / (cb.z - ca.z);
            ca = ca + (cb - ca) * t;
        }
        if (cb.z < kNear) {
            const float t = (kNear - cb.z) / (ca.z - cb.z);
            cb = cb + (ca - cb) * t;
        }
    }
    outA = ProjectCameraPoint(camera, ca);
    outB = ProjectCameraPoint(camera, cb);
    return true;
}

// Same projection as ProjectSceneSegment, additionally returning the
// camera-space depth of both projected endpoints (after near-plane clipping).
// The depth-tested ground grid needs them to compare its own depth against the
// shaded scene's depth buffer along every visible line span.
bool ProjectSceneSegmentWithDepth(const ViewportCamera& camera, const Vec3& a, const Vec3& b,
                                  Vec2& outA, Vec2& outB, float& depthA, float& depthB,
                                  float nearClip) {
    Vec3 ca = ToCameraSpace(camera, a);
    Vec3 cb = ToCameraSpace(camera, b);
    if (camera.perspective) {
        if (ca.z < nearClip && cb.z < nearClip) {
            return false;
        }
        if (ca.z < nearClip) {
            const float t = (nearClip - ca.z) / (cb.z - ca.z);
            ca = ca + (cb - ca) * t;
        }
        if (cb.z < nearClip) {
            const float t = (nearClip - cb.z) / (ca.z - cb.z);
            cb = cb + (ca - cb) * t;
        }
    }
    outA = ProjectCameraPoint(camera, ca);
    outB = ProjectCameraPoint(camera, cb);
    depthA = ca.z;
    depthB = cb.z;
    return true;
}

constexpr float kSceneZoomInStepFactor = 0.75f;

// Zooms the orbit distance in log space. Zooming in takes a larger step per
// wheel notch (25% closer) than zooming out (10% farther), so reaching a
// close-up of a small object takes only a handful of notches. The soft limits
// only engage in the last few percent before either bound; the lower bound is
// especially gentle so approaching the minimum never feels like zoom stalled.
void ZoomSceneViewDistance(SceneViewState& view, float amount) {
    constexpr float kZoomOutStep = 0.9f;
    constexpr float kNearSoftness = 0.1f;
    constexpr float kFarSoftness = 0.3f;
    const float uMin = std::log(kSceneViewMinDistance);
    const float uMax = std::log(kSceneViewMaxDistance);
    float u = std::log(std::clamp(view.distance, kSceneViewMinDistance, kSceneViewMaxDistance));
    const float du = amount >= 0.0f ? -amount * std::log(1.0f / kSceneZoomInStepFactor)
                                    : -amount * std::log(1.0f / kZoomOutStep);
    float factor = 0.0f;
    if (du < 0.0f) {
        const float gap = std::max(0.0f, u - uMin);
        factor = gap / (gap + kNearSoftness);
    } else if (du > 0.0f) {
        const float gap = std::max(0.0f, uMax - u);
        factor = gap / (gap + kFarSoftness);
    }
    u = std::clamp(u + du * factor, uMin, uMax);
    view.distance = std::clamp(std::exp(u), kSceneViewMinDistance, kSceneViewMaxDistance);
}

// ---- Matrices used by the modal G / R / S transform -----------------------
Mat4 TranslationMat4(const Vec3& translation) {
    Mat4 result = IdentityMat4();
    result.m[0][3] = translation.x;
    result.m[1][3] = translation.y;
    result.m[2][3] = translation.z;
    return result;
}

Mat4 ScaleMat4(const Vec3& scale) {
    Mat4 result = IdentityMat4();
    result.m[0][0] = scale.x;
    result.m[1][1] = scale.y;
    result.m[2][2] = scale.z;
    return result;
}

// Right-handed rotation about an arbitrary axis (Rodrigues' formula).
Mat4 RotationAxisAngleMat4(Vec3 axis, float radians) {
    const float length = std::sqrt(Dot(axis, axis));
    if (length > 1.0e-8f) {
        axis = axis * (1.0f / length);
    } else {
        axis = {0.0f, 0.0f, 1.0f};
    }
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    const float t = 1.0f - c;
    const float x = axis.x;
    const float y = axis.y;
    const float z = axis.z;
    Mat4 result = IdentityMat4();
    result.m[0][0] = t * x * x + c;
    result.m[0][1] = t * x * y - s * z;
    result.m[0][2] = t * x * z + s * y;
    result.m[1][0] = t * x * y + s * z;
    result.m[1][1] = t * y * y + c;
    result.m[1][2] = t * y * z - s * x;
    result.m[2][0] = t * x * z - s * y;
    result.m[2][1] = t * y * z + s * x;
    result.m[2][2] = t * z * z + c;
    return result;
}

bool SameSceneTransform(const SceneTransform& a, const SceneTransform& b, float epsilon = 1.0e-5f) {
    auto differs = [epsilon](float x, float y) { return std::fabs(x - y) > epsilon; };
    return !differs(a.position.x, b.position.x) && !differs(a.position.y, b.position.y) &&
           !differs(a.position.z, b.position.z) && !differs(a.rotation.x, b.rotation.x) &&
           !differs(a.rotation.y, b.rotation.y) && !differs(a.rotation.z, b.rotation.z) &&
           !differs(a.scale.x, b.scale.x) && !differs(a.scale.y, b.scale.y) &&
           !differs(a.scale.z, b.scale.z);
}

bool SameSceneAreaLightDimensions(const SceneLight& a, const SceneLight& b,
                                  float epsilon = 1.0e-6f) {
    return std::fabs(a.areaWidth - b.areaWidth) <= epsilon &&
           std::fabs(a.areaHeight - b.areaHeight) <= epsilon &&
           std::fabs(a.areaRadius - b.areaRadius) <= epsilon;
}

bool PathIsInsideOrEqualIgnoringCase(const std::filesystem::path& candidate,
                                     const std::filesystem::path& directory) {
    const std::wstring candidateKey = candidate.lexically_normal().wstring();
    const std::wstring directoryKey = directory.lexically_normal().wstring();
    if (SamePathIgnoringCase(candidate, directory)) {
        return true;
    }
    std::wstring prefix = directoryKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    return candidateKey.size() > prefix.size() && WideHasPrefix(candidateKey, prefix);
}

// The explorer title row names the root relative to the project, prefixed by
// the project folder name (for example "MyProject\src") so a nested root is
// never displayed as a bare leaf such as "src".
std::string ExplorerRootDisplayName(const std::filesystem::path& root,
                                    const std::filesystem::path& projectRoot) {
    if (root.empty()) {
        return {};
    }
    const std::filesystem::path normalizedRoot = root.lexically_normal();
    if (!projectRoot.empty() &&
        PathIsInsideOrEqualIgnoringCase(normalizedRoot, projectRoot)) {
        const std::filesystem::path normalizedProject = projectRoot.lexically_normal();
        const std::filesystem::path projectName = normalizedProject.filename();
        std::string display =
            platform::PathToUtf8(projectName.empty() ? normalizedProject : projectName);
        if (!SamePathIgnoringCase(normalizedRoot, normalizedProject)) {
            const std::wstring rootKey = normalizedRoot.wstring();
            const std::wstring baseKey = normalizedProject.wstring();
            const wchar_t separator = std::filesystem::path::preferred_separator;
            std::wstring relative;
            if (rootKey.size() > baseKey.size() && WideHasPrefix(rootKey, baseKey) &&
                rootKey[baseKey.size()] == separator) {
                relative = rootKey.substr(baseKey.size() + 1);
            } else {
                relative = normalizedRoot.lexically_relative(normalizedProject).wstring();
            }
            if (!relative.empty() && relative != L".") {
                std::string rel = platform::PathToUtf8(std::filesystem::path(relative));
                for (char& c : rel) {
                    if (c == '/') {
                        c = '\\';
                    }
                }
                if (!display.empty()) {
                    display += '\\';
                }
                display += rel;
            }
        }
        return display;
    }
    const std::filesystem::path namePath =
        normalizedRoot.filename().empty() ? normalizedRoot : normalizedRoot.filename();
    return platform::PathToUtf8(namePath);
}

std::vector<std::filesystem::path> TopLevelPaths(
    const std::vector<std::filesystem::path>& paths) {
    std::vector<std::filesystem::path> result;
    for (size_t i = 0; i < paths.size(); ++i) {
        const std::filesystem::path& candidate = paths[i];
        if (candidate.empty()) {
            continue;
        }
        bool covered = false;
        for (size_t j = 0; j < paths.size() && !covered; ++j) {
            if (i == j) {
                continue;
            }
            const std::filesystem::path& other = paths[j];
            if (other.empty()) {
                continue;
            }
            if (SamePathIgnoringCase(candidate, other)) {
                covered = j < i;
            } else if (PathIsInsideOrEqualIgnoringCase(candidate, other)) {
                covered = true;
            }
        }
        if (!covered) {
            result.push_back(candidate);
        }
    }
    return result;
}

} // namespace

EditorWorkspace::EditorWorkspace(FontAtlas& fonts, std::filesystem::path projectRoot)
    : fonts_(fonts), projectRoot_(NormalizeRoot(projectRoot)) {}

void EditorWorkspace::SetPreferencesPath(const std::filesystem::path& path) {
    preferencesPath_ = path;
    skipPermanentDeleteWarning_ = false;
    if (preferencesPath_.empty()) {
        return;
    }
    LoadPreferences();
}

void EditorWorkspace::LoadPreferences() {
    if (preferencesPath_.empty()) {
        return;
    }
    std::ifstream in(preferencesPath_, std::ios::binary);
    if (!in) {
        return;
    }
    json document;
    try {
        in >> document;
    } catch (const std::exception&) {
        return;
    }
    if (document.is_object()) {
        const auto it = document.find("skipPermanentDeleteWarning");
        if (it != document.end() && it->is_boolean()) {
            skipPermanentDeleteWarning_ = it->get<bool>();
        }
    }
}

void EditorWorkspace::SavePreferences() const {
    if (preferencesPath_.empty()) {
        return;
    }
    // explorer.json is shared by every running instance; serialise updates
    // and replace it atomically so a concurrent reader never sees half a file.
    platform::NamedMutex lock(L"Local\\IntroEngine.ExplorerPreferences.v1");
    if (!lock.Lock()) {
        LogWarn("Could not lock explorer preferences for saving");
        return;
    }
    json document = json::object();
    document["skipPermanentDeleteWarning"] = skipPermanentDeleteWarning_;
    std::string error;
    if (!platform::WriteFileAtomically(preferencesPath_, document.dump(2) + "\n", &error)) {
        LogWarn("Could not save explorer preferences to '%s': %s",
                platform::PathToUtf8(preferencesPath_).c_str(), error.c_str());
    }
}

std::filesystem::path EditorWorkspace::NormalizeRoot(const std::filesystem::path& root) {
    if (root.empty()) {
        return {};
    }
    std::filesystem::path normalized = root.lexically_normal();
    while (!normalized.has_filename() && normalized.has_parent_path() &&
           normalized != normalized.root_path()) {
        normalized = normalized.parent_path();
    }
    return normalized;
}

float EditorWorkspace::S(float value) const { return std::round(value * scale_); }

int EditorWorkspace::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float EditorWorkspace::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

const ShortcutManager& EditorWorkspace::Shortcuts() const {
    return shortcuts_ ? *shortcuts_ : fallbackShortcuts_;
}

bool EditorWorkspace::MatchesShortcut(const UiInput& input, ShortcutAction action,
                                      bool allowExtraShift, bool allowExtraCtrl) const {
    const KeyBinding binding = Shortcuts().Binding(action);
    if (!binding.Valid()) {
        return false;
    }
    if (input.alt != binding.alt || !ContainsKey(input, binding.key)) {
        return false;
    }
    if (input.ctrl != binding.ctrl) {
        if (!(allowExtraCtrl && input.ctrl && !binding.ctrl)) {
            return false;
        }
    }
    if (input.shift != binding.shift) {
        if (!(allowExtraShift && input.shift && !binding.shift)) {
            return false;
        }
    }
    if (input.shift == binding.shift || (allowExtraShift && input.shift && !binding.shift)) {
        return true;
    }
    return false;
}

void EditorWorkspace::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            ClampExplorerScroll(*panel);
        } else if (panel->type == PanelType::MaterialGraph && panel->material) {
            panel->material->SetScale(scale_);
        }
    }
}

void EditorWorkspace::SetTheme(const Theme& theme) {
    theme_ = theme;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::MaterialGraph && panel->material) {
            panel->material->SetTheme(theme_);
        } else if (panel->type == PanelType::CodeEditor && panel->code) {
            panel->code->SetTheme(theme_);
        }
    }
}

void EditorWorkspace::SetProjectRoot(const std::filesystem::path& root) {
    const std::filesystem::path normalized = NormalizeRoot(root);
    if (normalized == projectRoot_) {
        return;
    }
    if (runProcess_) {
        // Closing the handle does not stop the player. It simply belongs to
        // the previous project and must not receive this project's log lines.
        CloseHandle(static_cast<HANDLE>(runProcess_));
        runProcess_ = nullptr;
    }
    runLogPath_.clear();
    runLogOffset_ = 0;
    runLogPending_.clear();
    projectRoot_ = normalized;
    ClearInlineEdit();
    clipboardPaths_.clear();
    clipboardCut_ = false;
    clipboardSequenceAtCopy_ = 0;
    scriptDiskState_.clear();
    lastScriptDiskPollTime_ = -1000.0;
    InvalidateScriptInfoCache();
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            InitExplorer(*panel);
        } else if (panel->type == PanelType::MaterialGraph && panel->material) {
            panel->material->SetProjectRoot(projectRoot_);
        }
    }
}

CodeEditor* EditorWorkspace::CodePanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::CodeEditor ? panel->code.get() : nullptr;
}

const CodeEditor* EditorWorkspace::CodePanel(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::CodeEditor ? panel->code.get() : nullptr;
}

bool EditorWorkspace::OpenCodeFile(int panelId, const std::filesystem::path& path) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::CodeEditor || !panel->code) {
        return false;
    }
    std::string error;
    if (!panel->code->OpenFile(path, &error)) {
        LogWarn("Could not open code file '%s': %s", platform::PathToUtf8(path).c_str(),
                error.c_str());
        return false;
    }
    activePanelId_ = panel->id;
    RenumberTitles();
    ComputeLayout();
    return true;
}

int EditorWorkspace::OpenCodeFileInPanel(const std::filesystem::path& path) {
    Panel* target = FindPanel(activePanelId_);
    if (!target || target->type != PanelType::CodeEditor || !target->code) {
        target = nullptr;
        for (auto& panel : panels_) {
            if (panel->type == PanelType::CodeEditor && panel->code) {
                target = panel.get();
                break;
            }
        }
    }
    bool created = false;
    int panelId = target ? target->id : -1;
    if (panelId < 0) {
        panelId = OpenPanel(PanelType::CodeEditor);
        created = true;
    }
    if (panelId < 0 || !OpenCodeFile(panelId, path)) {
        if (created) {
            ClosePanelInternal(panelId);
        }
        return -1;
    }
    return panelId;
}

bool EditorWorkspace::CodeDirty(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::CodeEditor || !panel->code) {
        return false;
    }
    for (int i = 0; i < panel->code->TabCount(); ++i) {
        if (panel->code->TabDirty(i)) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::HasDirtyCodePanels() const {
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            for (int i = 0; i < panel->code->TabCount(); ++i) {
                if (panel->code->TabDirty(i)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool EditorWorkspace::SaveCodePanelTabs(Panel& panel, int onlyTab) {
    if (panel.type != PanelType::CodeEditor || !panel.code) {
        return false;
    }
    bool allSaved = true;
    const int count = onlyTab >= 0 ? 1 : panel.code->TabCount();
    for (int i = 0; i < count; ++i) {
        const int index = onlyTab >= 0 ? onlyTab : i;
        if (index < 0 || index >= panel.code->TabCount() || !panel.code->TabDirty(index)) {
            continue;
        }
        std::string error;
        if (!panel.code->SaveTab(index, &error)) {
            LogWarn("Could not save code file: %s", error.c_str());
            allSaved = false;
        }
    }
    return allSaved;
}

bool EditorWorkspace::SaveCode(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::CodeEditor && SaveCodePanelTabs(*panel);
}

bool EditorWorkspace::SaveActiveCode() {
    Panel* active = FindPanel(activePanelId_);
    if (active && active->type == PanelType::CodeEditor) {
        return SaveCodePanelTabs(*active);
    }
    return false;
}

bool EditorWorkspace::SaveAllForPackage() {
    bool allSaved = true;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            if (!SaveCodePanelTabs(*panel)) {
                allSaved = false;
            }
        } else if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
                   !panel->scenePath.empty()) {
            if (!SaveScenePanel(*panel)) {
                allSaved = false;
            }
        }
    }
    return allSaved;
}

void EditorWorkspace::StartUnsavedCodeModal(Panel& panel, int tabIndex) {
    if (panel.type != PanelType::CodeEditor || !panel.code) {
        return;
    }
    std::vector<std::string> names;
    if (tabIndex >= 0) {
        if (tabIndex >= panel.code->TabCount() || !panel.code->TabDirty(tabIndex)) {
            return;
        }
        names.push_back(panel.code->TabTitle(tabIndex));
    } else {
        for (int i = 0; i < panel.code->TabCount(); ++i) {
            if (panel.code->TabDirty(i)) {
                names.push_back(panel.code->TabTitle(i));
            }
        }
    }
    if (names.empty()) {
        return;
    }
    ModalState modal;
    modal.kind = ModalKind::UnsavedCodeChanges;
    modal.panelId = panel.id;
    modal.codeTabIndex = tabIndex;
    modal.title = "未保存的文件";
    if (names.size() == 1) {
        modal.description = "文件 “" + names.front() + "” 有未保存的更改。";
    } else {
        std::string joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i > 0) {
                joined += "、";
            }
            joined += names[i];
        }
        modal.description = "有 " + std::to_string(names.size()) +
                            " 个文件有未保存的更改：" + joined + "。";
    }
    modal.detail = "是否在关闭前保存更改？";
    modal.confirmLabel = "保存";
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
}

void EditorWorkspace::StartUnsavedCodeExitModal() {
    int count = 0;
    std::string first;
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::CodeEditor || !panel->code) {
            continue;
        }
        for (int i = 0; i < panel->code->TabCount(); ++i) {
            if (!panel->code->TabDirty(i)) {
                continue;
            }
            if (first.empty()) {
                first = panel->code->TabTitle(i);
            }
            ++count;
        }
    }
    if (count == 0) {
        return;
    }
    ModalState modal;
    modal.kind = ModalKind::UnsavedCodeChanges;
    modal.panelId = -1;
    modal.codeTabIndex = -1;
    modal.title = "未保存的文件";
    if (count == 1) {
        modal.description = "文件 “" + first + "” 有未保存的更改。";
    } else {
        modal.description = "有 " + std::to_string(count) + " 个文件有未保存的更改。";
    }
    modal.detail = "是否在退出前保存更改？";
    modal.confirmLabel = "保存";
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
}

namespace {

uint64_t SceneFileOrderTime(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        const uint64_t created =
            (static_cast<uint64_t>(info.ftCreationTime.dwHighDateTime) << 32) |
            static_cast<uint64_t>(info.ftCreationTime.dwLowDateTime);
        if (created != 0) {
            return created;
        }
    }
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    if (ec) {
        return 0;
    }
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
}

std::string ProjectSceneStorageString(const std::filesystem::path& root,
                                      const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path absolutePath = std::filesystem::absolute(path, ec);
    const std::filesystem::path normalizedPath =
        ec ? path.lexically_normal() : absolutePath.lexically_normal();
    std::filesystem::path stored = normalizedPath;
    if (PathIsInsideOrEqual(normalizedPath, root)) {
        stored = normalizedPath.lexically_relative(root.lexically_normal());
    }
    std::string text = platform::PathToUtf8(stored);
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

} // namespace

std::vector<std::filesystem::path> EditorWorkspace::ProjectSceneFiles() const {
    std::vector<std::filesystem::path> scenes;
    if (projectRoot_.empty()) {
        return scenes;
    }
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        projectRoot_, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    if (!ec) {
        while (it != end) {
            std::error_code entryEc;
            const std::filesystem::directory_entry& entry = *it;
            if (entry.is_regular_file(entryEc) && IsSceneFilePath(entry.path())) {
                scenes.push_back(entry.path().lexically_normal());
            }
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(scenes.begin(), scenes.end(),
              [](const std::filesystem::path& a, const std::filesystem::path& b) {
                  const uint64_t timeA = SceneFileOrderTime(a);
                  const uint64_t timeB = SceneFileOrderTime(b);
                  if (timeA != timeB) {
                      return timeA < timeB;
                  }
                  const std::string nameA = platform::PathToUtf8(a);
                  const std::string nameB = platform::PathToUtf8(b);
                  return nameA < nameB;
              });
    return scenes;
}

std::filesystem::path EditorWorkspace::DefaultScenePath() const {
    if (projectRoot_.empty()) {
        return {};
    }
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    std::ifstream input(metadataPath, std::ios::binary);
    if (input) {
        try {
            const json metadata = json::parse(input);
            if (metadata.is_object() && metadata.contains("defaultScene") &&
                metadata["defaultScene"].is_string()) {
                std::filesystem::path stored =
                    platform::PathFromUtf8(metadata["defaultScene"].get<std::string>());
                if (stored.is_relative()) {
                    stored = projectRoot_ / stored;
                }
                stored = stored.lexically_normal();
                std::error_code ec;
                if (IsSceneFilePath(stored) && std::filesystem::is_regular_file(stored, ec)) {
                    return stored;
                }
            }
        } catch (...) {
        }
    }
    const std::vector<std::filesystem::path> scenes = ProjectSceneFiles();
    return scenes.empty() ? std::filesystem::path{} : scenes.front();
}

bool EditorWorkspace::SetDefaultScenePath(const std::filesystem::path& path) {
    if (projectRoot_.empty() || path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    json metadata = json::object();
    {
        std::ifstream input(metadataPath, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                }
            } catch (...) {
            }
        }
    }
    metadata["defaultScene"] = ProjectSceneStorageString(projectRoot_, path);
    std::string error;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &error)) {
        LogWarn("Could not save project default scene to '%s': %s",
                platform::PathToUtf8(metadataPath).c_str(), error.c_str());
        return false;
    }
    return true;
}

EditorWorkspace::~EditorWorkspace() {
    if (runProcess_) {
        CloseHandle(static_cast<HANDLE>(runProcess_));
        runProcess_ = nullptr;
    }
}

MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
}

const MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
}

void EditorWorkspace::PreloadFonts() {
    const float dips[] = {11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
        fonts_.PrebakeAscii(FontAtlas::kFaceMono, px);
    }
}

Rect EditorWorkspace::WorkArea() const {
    const float top = S(kEditorMenuBarHeight);
    return {0.0f, top, width_, std::max(0.0f, height_ - top)};
}

EditorWorkspace::Panel* EditorWorkspace::FindPanel(int panelId) {
    for (auto& panel : panels_) {
        if (panel->id == panelId) {
            return panel.get();
        }
    }
    return nullptr;
}

const EditorWorkspace::Panel* EditorWorkspace::FindPanel(int panelId) const {
    for (const auto& panel : panels_) {
        if (panel->id == panelId) {
            return panel.get();
        }
    }
    return nullptr;
}

EditorWorkspace::Panel* EditorWorkspace::PanelAt(float x, float y) {
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->rect.contains(x, y)) {
            return it->get();
        }
    }
    return nullptr;
}

const EditorWorkspace::Panel* EditorWorkspace::PanelAt(float x, float y) const {
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->rect.contains(x, y)) {
            return it->get();
        }
    }
    return nullptr;
}

int EditorWorkspace::PanelIndex(int panelId) const {
    for (int i = 0; i < static_cast<int>(panels_.size()); ++i) {
        if (panels_[i]->id == panelId) {
            return i;
        }
    }
    return -1;
}

EditorWorkspace::LayoutNode* EditorWorkspace::FindLeafNode(int panelId) {
    if (!root_) {
        return nullptr;
    }
    std::vector<LayoutNode*> stack;
    stack.push_back(root_.get());
    while (!stack.empty()) {
        LayoutNode* node = stack.back();
        stack.pop_back();
        if (!node) {
            continue;
        }
        if (node->leaf) {
            if (node->panelId == panelId) {
                return node;
            }
            continue;
        }
        if (node->first) {
            stack.push_back(node->first.get());
        }
        if (node->second) {
            stack.push_back(node->second.get());
        }
    }
    return nullptr;
}

void EditorWorkspace::ComputeLayout() {
    splitters_.clear();
    for (auto& panel : panels_) {
        panel->rect = {};
        panel->headerRect = {};
        panel->closeRect = {};
    }
    if (root_) {
        ComputeRects(root_.get(), WorkArea());
        CollectSplitters(root_.get());
    }
    for (auto& panel : panels_) {
        const Rect& rect = panel->rect;
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            continue;
        }
        if (panel->type == PanelType::FileExplorer) {
            // File explorers have no separate header: the pinned project-root
            // row doubles as the title bar, so the close button lives there.
            panel->headerRect = {};
            const float titleHeight = std::min(S(kExplorerRowHeight), rect.h);
            const float closeSize =
                std::min(S(26.0f), std::max(0.0f, titleHeight - S(2.0f)));
            if (closeSize > 0.0f) {
                panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                    rect.y + (titleHeight - closeSize) * 0.5f, closeSize,
                                    closeSize};
            }
            continue;
        }
        if (panel->type == PanelType::SceneEditor || panel->type == PanelType::MaterialGraph ||
            panel->type == PanelType::CodeEditor) {
            // The scene editor, material blueprint and code editor share one
            // short pinned title row like the explorer's root row: same
            // background colour and 26 DIP height, with an icon on the left
            // and the document name on the right.
            const float titleHeight = std::min(S(kExplorerRowHeight), rect.h);
            panel->headerRect = {rect.x, rect.y, rect.w, std::max(0.0f, titleHeight)};
            const float closeSize =
                std::min(S(26.0f), std::max(0.0f, titleHeight - S(2.0f)));
            if (closeSize > 0.0f) {
                panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                    rect.y + (titleHeight - closeSize) * 0.5f, closeSize,
                                    closeSize};
            }
            continue;
        }
        const float headerHeight = std::min(S(kPanelHeaderHeight), rect.h);
        panel->headerRect = {rect.x, rect.y, rect.w, headerHeight};
        const float closeSize = std::min(S(26.0f), std::max(0.0f, headerHeight - S(2.0f)));
        if (closeSize > 0.0f) {
            panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                rect.y + (headerHeight - closeSize) * 0.5f, closeSize,
                                closeSize};
        }
    }
}

void EditorWorkspace::ComputeRects(LayoutNode* node, const Rect& bounds) {
    if (!node) {
        return;
    }
    node->bounds = bounds;
    if (node->leaf) {
        if (Panel* panel = FindPanel(node->panelId)) {
            panel->rect = bounds;
        }
        return;
    }
    const float ratio = ClampSplitRatio(node, node->ratio, bounds);
    if (node->horizontal) {
        const float firstWidth = bounds.w * ratio;
        const Rect firstRect{bounds.x, bounds.y, firstWidth, bounds.h};
        const Rect secondRect{bounds.x + firstWidth, bounds.y,
                              std::max(0.0f, bounds.w - firstWidth), bounds.h};
        ComputeRects(node->first.get(), firstRect);
        ComputeRects(node->second.get(), secondRect);
    } else {
        const float firstHeight = bounds.h * ratio;
        const Rect firstRect{bounds.x, bounds.y, bounds.w, firstHeight};
        const Rect secondRect{bounds.x, bounds.y + firstHeight, bounds.w,
                              std::max(0.0f, bounds.h - firstHeight)};
        ComputeRects(node->first.get(), firstRect);
        ComputeRects(node->second.get(), secondRect);
    }
}

float EditorWorkspace::MinNodeWidth(const LayoutNode* node) const {
    if (!node) {
        return 0.0f;
    }
    if (node->leaf) {
        return S(kMinPanelWidth);
    }
    if (node->horizontal) {
        return MinNodeWidth(node->first.get()) + MinNodeWidth(node->second.get());
    }
    return std::max(MinNodeWidth(node->first.get()), MinNodeWidth(node->second.get()));
}

float EditorWorkspace::MinNodeHeight(const LayoutNode* node) const {
    if (!node) {
        return 0.0f;
    }
    if (node->leaf) {
        return S(kMinPanelHeight);
    }
    if (node->horizontal) {
        return std::max(MinNodeHeight(node->first.get()), MinNodeHeight(node->second.get()));
    }
    return MinNodeHeight(node->first.get()) + MinNodeHeight(node->second.get());
}

float EditorWorkspace::ClampSplitRatio(const LayoutNode* node, float ratio,
                                       const Rect& bounds) const {
    if (!node || node->leaf) {
        return 0.5f;
    }
    const float total = node->horizontal ? bounds.w : bounds.h;
    if (total <= 0.0f) {
        return 0.5f;
    }
    float clamped = std::clamp(ratio, 0.05f, 0.95f);
    const float firstMin =
        (node->horizontal ? MinNodeWidth(node->first.get()) : MinNodeHeight(node->first.get())) /
        total;
    const float secondMin =
        (node->horizontal ? MinNodeWidth(node->second.get()) : MinNodeHeight(node->second.get())) /
        total;
    if (firstMin + secondMin <= 1.0f) {
        return std::clamp(clamped, firstMin, 1.0f - secondMin);
    }
    const float sum = firstMin + secondMin;
    if (sum > 0.0f) {
        return firstMin / sum;
    }
    return 0.5f;
}

void EditorWorkspace::CollectSplitters(LayoutNode* node) {
    if (!node || node->leaf) {
        return;
    }
    const Rect& bounds = node->bounds;
    if (bounds.w > 0.0f && bounds.h > 0.0f) {
        const float ratio = ClampSplitRatio(node, node->ratio, bounds);
        const float hitSize = S(8.0f);
        if (node->horizontal) {
            const float dividerX = bounds.x + bounds.w * ratio;
            const float width = std::min(hitSize, bounds.w);
            splitters_.push_back({node, true, bounds,
                                  {dividerX - width * 0.5f, bounds.y, width, bounds.h},
                                  0.0f});
        } else {
            const float dividerY = bounds.y + bounds.h * ratio;
            const float height = std::min(hitSize, bounds.h);
            splitters_.push_back({node, false, bounds,
                                  {bounds.x, dividerY - height * 0.5f, bounds.w, height},
                                  0.0f});
        }
    }
    CollectSplitters(node->first.get());
    CollectSplitters(node->second.get());
}

std::unique_ptr<EditorWorkspace::LayoutNode> EditorWorkspace::DetachLeaf(int panelId) {
    LayoutNode* leaf = FindLeafNode(panelId);
    if (!leaf) {
        return nullptr;
    }
    LayoutNode* parent = leaf->parent;
    if (!parent) {
        leaf->parent = nullptr;
        return std::move(root_);
    }
    LayoutNode* grand = parent->parent;
    const bool parentWasFirst = grand && grand->first.get() == parent;
    const bool leafWasFirst = parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    std::unique_ptr<LayoutNode> sibling;
    if (leafWasFirst) {
        leafHolder = std::move(parent->first);
        sibling = std::move(parent->second);
    } else {
        leafHolder = std::move(parent->second);
        sibling = std::move(parent->first);
    }
    leafHolder->parent = nullptr;
    sibling->parent = grand;
    if (!grand) {
        root_ = std::move(sibling);
    } else if (parentWasFirst) {
        grand->first = std::move(sibling);
    } else {
        grand->second = std::move(sibling);
    }
    return leafHolder;
}

void EditorWorkspace::SurroundLeaf(LayoutNode* leaf, std::unique_ptr<LayoutNode> sibling,
                                   bool siblingBefore, bool horizontal) {
    if (!leaf || !sibling) {
        return;
    }
    LayoutNode* parent = leaf->parent;
    const bool leafWasFirst = parent && parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    if (!parent) {
        leafHolder = std::move(root_);
    } else if (leafWasFirst) {
        leafHolder = std::move(parent->first);
    } else {
        leafHolder = std::move(parent->second);
    }

    auto split = std::make_unique<LayoutNode>();
    split->leaf = false;
    split->horizontal = horizontal;
    split->ratio = 0.5f;
    split->parent = parent;
    leafHolder->parent = split.get();
    sibling->parent = split.get();
    if (siblingBefore) {
        split->first = std::move(sibling);
        split->second = std::move(leafHolder);
    } else {
        split->first = std::move(leafHolder);
        split->second = std::move(sibling);
    }

    if (!parent) {
        root_ = std::move(split);
    } else if (leafWasFirst) {
        parent->first = std::move(split);
    } else {
        parent->second = std::move(split);
    }
}

void EditorWorkspace::RenumberTitles() {
    int counts[4] = {0, 0, 0, 0};
    for (auto& panel : panels_) {
        const int typeIndex = static_cast<int>(panel->type);
        ++counts[typeIndex];
        if (panel->type == PanelType::SceneEditor) {
            panel->title = ScenePanelTitle(*panel);
            continue;
        }
        if (panel->type == PanelType::MaterialGraph) {
            const std::filesystem::path materialPath =
                panel->material ? panel->material->MaterialFilePath()
                                : std::filesystem::path{};
            panel->title = materialPath.empty()
                               ? std::string(PanelBaseLabel(panel->type))
                               : platform::PathToUtf8(materialPath.filename());
            continue;
        }
        if (panel->type == PanelType::CodeEditor) {
            if (panel->code && panel->code->TabCount() > 0) {
                panel->title = panel->code->ActiveTitle();
                continue;
            }
        }
        std::string title = PanelBaseLabel(panel->type);
        if (counts[typeIndex] > 1) {
            title += " " + std::to_string(counts[typeIndex]);
        }
        panel->title = std::move(title);
    }
}

void EditorWorkspace::BindScene(Panel& panel, const std::filesystem::path& scenePath) {
    if (panel.type != PanelType::SceneEditor || scenePath.empty()) {
        return;
    }
    if (!panel.scenePath.empty()) {
        // Binding another file leaves the previous scene editor view.
        (void)PersistSceneEditorCamera(panel);
    }
    panel.scenePath = scenePath.lexically_normal();
    CancelScenePropertyEdit();
    ClearInlineEdit();
    if (outlinerDragPanelId_ == panel.id) {
        outlinerDragPanelId_ = -1;
        outlinerDragIds_.clear();
        outlinerDropTargetId_ = -1;
        outlinerDropValid_ = false;
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
    LoadSceneDocument(panel);
    RenumberTitles();
}

void EditorWorkspace::PruneMissingScenes() {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            continue;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(panel->scenePath, ec)) {
            if (propertyEdit_.panelId == panel->id) {
                propertyEdit_ = PropertyEditState{};
            }
            if (inlineEdit_.panelId == panel->id) {
                ClearInlineEdit();
            }
            if (outlinerDragPanelId_ == panel->id) {
                outlinerDragPanelId_ = -1;
                outlinerDragIds_.clear();
                outlinerDropTargetId_ = -1;
                outlinerDropValid_ = false;
            }
            panel->scenePath.clear();
            ResetSceneState(*panel);
            panel->lastTitleClickTime = -10000.0;
            changed = true;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::BrowseSceneFile(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !onBrowseSceneFile) {
        return;
    }
    std::filesystem::path initial = projectRoot_;
    if (!panel.scenePath.empty() && !panel.scenePath.parent_path().empty()) {
        initial = panel.scenePath.parent_path();
    }
    onBrowseSceneFile(panel.id, initial);
}

void EditorWorkspace::BrowseMaterialFile(Panel& panel) {
    if (panel.type != PanelType::MaterialGraph || !panel.material || !onBrowseMaterialFile) {
        return;
    }
    std::filesystem::path initial = panel.material->MaterialFilePath();
    std::error_code ec;
    if (initial.empty()) {
        initial = projectRoot_ / L"Materials";
    } else if (!std::filesystem::is_regular_file(initial, ec)) {
        // The built-in example is virtual until saved; start in Materials/.
        initial = initial.parent_path();
    }
    onBrowseMaterialFile(panel.id, initial);
}

void EditorWorkspace::BrowseSceneMaterialFile(Panel& panel, int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        !onBrowseSceneMaterialFile) {
        return;
    }
    SceneObject* object = panel.scene.doc.FindObject(panel.scene.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return;
    }
    const SceneMeshRenderer& renderer =
        object->meshRenderers[static_cast<size_t>(rendererIndex)];
    std::filesystem::path initial = projectRoot_.empty()
                                        ? std::filesystem::path{}
                                        : (projectRoot_ / L"Materials");
    std::error_code ec;
    const std::filesystem::path resolved =
        ResolveSceneMaterialPath(projectRoot_, renderer.materialFile);
    if (!resolved.empty() && std::filesystem::is_regular_file(resolved, ec)) {
        initial = resolved;
    } else if (!resolved.empty() &&
               std::filesystem::is_directory(resolved.parent_path(), ec)) {
        initial = resolved.parent_path();
    }
    onBrowseSceneMaterialFile(panel.id, panel.scene.activeObject, rendererIndex, initial);
}

bool EditorWorkspace::SetSceneMeshRendererMaterialFile(
    int panelId, int objectId, int rendererIndex, const std::filesystem::path& path,
    std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return fail("场景编辑器不可用");
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return fail("物体已不存在");
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return fail("Mesh Renderer 已不存在");
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return fail("请选择 .imaterial 材质文件");
    }
    std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    absolute = absolute.lexically_normal();
    std::string stored = absolute.generic_u8string();
    if (!projectRoot_.empty()) {
        const std::filesystem::path root = projectRoot_.lexically_normal();
        if (PathIsInsideOrEqualIgnoringCase(absolute, root / L"Materials")) {
            stored = absolute.lexically_relative(root).generic_u8string();
        }
    }
    SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    if (renderer.materialFile == stored) {
        return true;
    }
    renderer.materialFile = stored;
    if (propertyEdit_.panelId == panelId && propertyEdit_.objectId == objectId &&
        propertyEdit_.rendererIndex == rendererIndex &&
        propertyEdit_.field == ScenePropertyField::MeshRendererMaterialFile) {
        propertyEdit_ = PropertyEditState{};
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "修改材质文件");
    LogInfo("Assigned material '%s' to Mesh Renderer %d of object %d",
            platform::PathToUtf8(absolute).c_str(), rendererIndex, objectId);
    return true;
}

bool EditorWorkspace::BindSceneFile(int panelId, const std::filesystem::path& path) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    activePanelId_ = panel->id;
    BindScene(*panel, path);
    return true;
}

bool EditorWorkspace::BindMaterialFile(int panelId, const std::filesystem::path& path) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::MaterialGraph || !panel->material) {
        return false;
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    std::string error;
    if (!panel->material->OpenMaterialFile(path, &error)) {
        return false;
    }
    activePanelId_ = panel->id;
    // Clear any pending title double-click so opening via drag/dialog does not
    // pair with an earlier single click on the title.
    panel->lastTitleClickTime = -10000.0;
    RenumberTitles();
    return true;
}

bool EditorWorkspace::SetMaterialImagePath(int panelId, int nodeId,
                                           const std::filesystem::path& path,
                                           std::string* error) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::MaterialGraph || !panel->material) {
        if (error) {
            *error = "材质编辑器已关闭";
        }
        return false;
    }
    activePanelId_ = panel->id;
    return panel->material->SetNodeImagePath(nodeId, path, error);
}

int EditorWorkspace::OpenSceneEditor(const std::filesystem::path& scenePath) {
    ComputeLayout();
    Panel* target = nullptr;
    if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && active->scenePath.empty()) {
            target = active;
        }
    }
    if (!target) {
        for (auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor && panel->scenePath.empty()) {
                target = panel.get();
                break;
            }
        }
    }
    int panelId = -1;
    if (!target) {
        panelId = OpenPanel(PanelType::SceneEditor);
        target = FindPanel(panelId);
    } else {
        panelId = target->id;
    }
    if (target) {
        activePanelId_ = target->id;
        if (!scenePath.empty() && IsSceneFilePath(scenePath)) {
            BindScene(*target, scenePath);
        }
    }
    RefreshOtherExplorers(-1);
    ComputeLayout();
    return panelId;
}

bool EditorWorkspace::DropSceneFileAt(float x, float y, const std::filesystem::path& path) {
    ComputeLayout();
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor ||
        !panel->headerRect.contains(x, y)) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    BindScene(*panel, path);
    // Clear any pending title double-click so opening via drop does not pair
    // with an earlier single click on the title.
    panel->lastTitleClickTime = -10000.0;
    activePanelId_ = panel->id;
    return true;
}

bool EditorWorkspace::DropMaterialFileAt(float x, float y, const std::filesystem::path& path) {
    ComputeLayout();
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::MaterialGraph ||
        !panel->rect.contains(x, y)) {
        return false;
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    return BindMaterialFile(panel->id, path);
}

bool EditorWorkspace::DropScriptFileOnSceneObjectAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded || paths.empty()) {
        return false;
    }
    const int hitObject = PickSceneObject(panel, x, y);
    if (hitObject < 0) {
        return false;
    }
    for (const std::filesystem::path& source : paths) {
        std::error_code ec;
        if (!IsScriptFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
            continue;
        }
        return AttachScriptFileToSceneObject(panel, hitObject, source);
    }
    return false;
}

bool EditorWorkspace::AttachScriptFileForPreview(int panelId, int objectId,
                                                 const std::filesystem::path& source) {
    Panel* panel = FindPanel(panelId);
    return panel && AttachScriptFileToSceneObject(*panel, objectId, source);
}

bool EditorWorkspace::AttachScriptFileToSceneObject(Panel& panel, int objectId,
                                                    const std::filesystem::path& source) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(objectId);
    if (!object) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(source, ec)) {
        return false;
    }

    // Scripts dropped from outside the project are copied into Assets/Scripts
    // first, so the scene always references a project-relative file. Files
    // already inside the project keep their own path instead of being copied
    // into a numbered duplicate.
    std::filesystem::path storedPath = source;
    const std::filesystem::path scriptsDir = projectRoot_ / L"Assets" / L"Scripts";
    if (!PathIsInsideOrEqualIgnoringCase(source, projectRoot_)) {
        std::filesystem::create_directories(scriptsDir, ec);
        const std::filesystem::path destination = UniqueCopyTarget(source, scriptsDir);
        if (destination.empty()) {
            LogWarn("Could not copy dropped script '%s' into Assets/Scripts",
                    platform::PathToUtf8(source).c_str());
            return false;
        }
        std::filesystem::copy_file(source, destination,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            LogWarn("Could not copy dropped script '%s': %s",
                    platform::PathToUtf8(source).c_str(), ec.message().c_str());
            return false;
        }
        storedPath = destination;
    }

    std::ifstream scriptIn(storedPath, std::ios::binary);
    if (!scriptIn) {
        LogWarn("Could not read script '%s'", platform::PathToUtf8(storedPath).c_str());
        return false;
    }
    std::ostringstream scriptBuffer;
    scriptBuffer << scriptIn.rdbuf();
    std::filesystem::path relativePath = std::filesystem::relative(storedPath, projectRoot_, ec);
    if (ec || relativePath.empty()) {
        relativePath = storedPath.filename();
    }
    std::string relative = platform::PathToUtf8(relativePath.generic_wstring());
    const intro::ScriptParseResult parsed =
        intro::ParseScriptSource(scriptBuffer.str(), relative);
    if (!parsed.errors.empty()) {
        lastScriptBuild_ = intro::ScriptBuildResult{};
        lastScriptBuild_.success = false;
        lastScriptBuild_.summary = "脚本解析失败";
        scriptDebugLog_.clear();
        for (const std::string& error : parsed.errors) {
            lastScriptBuild_.messages.push_back({intro::ScriptMessage::Kind::Error, error});
            scriptDebugLog_.push_back("[错误] " + error);
            LogWarn("Script parse error: %s", error.c_str());
        }
        InvalidateScriptInfoCache();
        return false;
    }

    int attached = 0;
    for (const intro::ScriptClassInfo& cls : parsed.classes) {
        bool duplicate = false;
        for (const SceneScriptInstance& existing : object->scripts) {
            if (existing.path == relative && existing.className == cls.name) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }
        SceneScriptInstance instance;
        instance.path = relative;
        instance.className = cls.name;
        for (const intro::ScriptFieldInfo& fieldInfo : cls.fields) {
            SceneScriptField field;
            field.name = fieldInfo.name;
            field.type = static_cast<int>(fieldInfo.type);
            for (int i = 0; i < 4; ++i) {
                field.value[i] = fieldInfo.defaultValues[i];
            }
            field.text = fieldInfo.defaultString;
            instance.fields.push_back(std::move(field));
        }
        object->scripts.push_back(std::move(instance));
        ++attached;
    }
    InvalidateScriptInfoCache();
    if (attached == 0) {
        LogInfo("Script '%s' is already attached to object %d", relative.c_str(), objectId);
        return false;
    }
    MarkSceneDirty(panel);
    CommitSceneHistory(panel, "挂载脚本组件");
    activePanelId_ = panel.id;
    LogInfo("Attached %d script component(s) from '%s' to '%s'", attached, relative.c_str(),
            object->name.c_str());
    CompileProjectScriptsForPanel(panel);
    return true;
}

void EditorWorkspace::CompileProjectScriptsForPanel(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    CompileProjectScriptsForDocument(panel.scene.doc);
}

void EditorWorkspace::CompileProjectScriptsForDocument(const SceneDocument& doc) {
    InvalidateScriptInfoCache();
    lastScriptBuild_ = intro::CompileProjectScripts(projectRoot_, doc);
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[" + lastScriptBuild_.summary + "]");
    for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
        std::string line;
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            line = "[错误] " + message.text;
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = "[警告] " + message.text;
        } else {
            line = "[信息] " + message.text;
        }
        scriptDebugLog_.push_back(line);
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            LogWarn("Script compile error: %s", message.text.c_str());
        } else {
            LogInfo("Script compile: %s", message.text.c_str());
        }
    }

    // The player always starts the project's default scene through that
    // scene's default camera. Block "编译" (and therefore "运行") when there is
    // no such scene or camera, instead of letting the player fail at startup.
    // Prefer the in-memory copy so an explicit default-camera change works
    // before the scene has been saved again.
    const auto addRunBlockingError = [&](const std::string& text) {
        if (lastScriptBuild_.summary.empty() ||
            lastScriptBuild_.summary.rfind("编译成功", 0) == 0) {
            lastScriptBuild_.summary = "编译失败：默认场景未就绪";
        }
        lastScriptBuild_.success = false;
        lastScriptBuild_.messages.push_back({intro::ScriptMessage::Kind::Error, text});
        scriptDebugLog_.push_back("[错误] " + text);
        LogWarn("Script compile blocked: %s", text.c_str());
    };
    const std::filesystem::path defaultScene = DefaultScenePath();
    if (defaultScene.empty()) {
        addRunBlockingError("项目没有默认场景，无法运行；请先在项目中添加场景并设置默认场景");
    } else {
        const SceneDocument* defaultDoc = nullptr;
        SceneDocument loadedDefault;
        for (const auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
                SamePathIgnoringCase(panel->scenePath, defaultScene)) {
                defaultDoc = &panel->scene.doc;
                break;
            }
        }
        if (!defaultDoc) {
            if (loadedDefault.LoadFromFile(defaultScene)) {
                defaultDoc = &loadedDefault;
            } else {
                addRunBlockingError("默认场景加载失败：" +
                                    platform::PathToUtf8(defaultScene));
            }
        }
        if (defaultDoc && defaultDoc->DefaultCameraId() < 0) {
            addRunBlockingError("默认场景 " +
                                platform::PathToUtf8(defaultScene.filename()) +
                                " 没有默认相机，无法运行；请在场景属性中设置默认相机后重新编译");
        }
    }

    if (!scriptDebugLog_.empty()) {
        scriptDebugLog_.front() = "[" + lastScriptBuild_.summary + "]";
    }
    LogInfo("Script build finished: %s", lastScriptBuild_.summary.c_str());
    ShowScriptOutput(0);
}

void EditorWorkspace::CompileLoadedSceneScripts(bool showOnFailure) {
    InvalidateScriptInfoCache();
    std::vector<const SceneDocument*> documents;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            documents.push_back(&panel->scene.doc);
        }
    }
    lastScriptBuild_ = intro::CompileProjectScripts(projectRoot_, documents);
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[" + lastScriptBuild_.summary + "]");
    for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
        std::string line;
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            line = "[错误] " + message.text;
            LogWarn("Script compile error: %s", message.text.c_str());
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = "[警告] " + message.text;
            LogInfo("Script compile: %s", message.text.c_str());
        } else {
            line = "[信息] " + message.text;
            LogInfo("Script compile: %s", message.text.c_str());
        }
        scriptDebugLog_.push_back(std::move(line));
    }
    if (!scriptDebugLog_.empty()) {
        scriptDebugLog_.front() = "[" + lastScriptBuild_.summary + "]";
    }
    LogInfo("Script rebuild finished: %s", lastScriptBuild_.summary.c_str());
    if (!lastScriptBuild_.success && showOnFailure) {
        ShowScriptOutput(0);
    }
}

void EditorWorkspace::RemoveScriptComponentsForDeletedPaths(
    const std::vector<std::filesystem::path>& targets) {
    if (projectRoot_.empty() || targets.empty()) {
        return;
    }
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    std::vector<std::filesystem::path> normalizedTargets;
    for (const std::filesystem::path& target : targets) {
        if (target.empty()) {
            continue;
        }
        std::error_code targetError;
        std::filesystem::path absolute = std::filesystem::absolute(target, targetError);
        if (targetError) {
            absolute = target;
        }
        normalizedTargets.push_back(absolute.lexically_normal());
    }
    if (normalizedTargets.empty()) {
        return;
    }

    bool removedAny = false;
    std::vector<std::string> removedRelativePaths;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        struct PendingRemoval {
            int objectId = -1;
            std::vector<std::string> scriptPaths;
        };
        std::vector<PendingRemoval> removals;
        for (const SceneObject& snapshot : panel->scene.doc.Objects()) {
            PendingRemoval removal;
            removal.objectId = snapshot.id;
            for (const SceneScriptInstance& script : snapshot.scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path scriptPath =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                for (const std::filesystem::path& target : normalizedTargets) {
                    if (PathIsSame(scriptPath, target) ||
                        PathIsInsideOrEqualIgnoringCase(scriptPath, target)) {
                        removal.scriptPaths.push_back(script.path);
                        break;
                    }
                }
            }
            if (!removal.scriptPaths.empty()) {
                removals.push_back(std::move(removal));
            }
        }
        if (removals.empty()) {
            continue;
        }
        if (propertyEdit_.scriptInstance >= 0) {
            CancelScenePropertyEdit();
        }
        bool panelChanged = false;
        for (const PendingRemoval& removal : removals) {
            SceneObject* object = panel->scene.doc.FindObject(removal.objectId);
            if (!object) {
                continue;
            }
            const size_t before = object->scripts.size();
            object->scripts.erase(
                std::remove_if(object->scripts.begin(), object->scripts.end(),
                               [&](const SceneScriptInstance& script) {
                                   const std::filesystem::path scriptPath =
                                       (root / platform::PathFromUtf8(script.path))
                                           .lexically_normal();
                                   for (const std::filesystem::path& target :
                                        normalizedTargets) {
                                       if (PathIsSame(scriptPath, target) ||
                                           PathIsInsideOrEqualIgnoringCase(scriptPath, target)) {
                                           return true;
                                       }
                                   }
                                   return false;
                               }),
                object->scripts.end());
            if (object->scripts.size() != before) {
                panelChanged = true;
                removedAny = true;
                for (const std::string& path : removal.scriptPaths) {
                    if (std::find(removedRelativePaths.begin(), removedRelativePaths.end(),
                                  path) == removedRelativePaths.end()) {
                        removedRelativePaths.push_back(path);
                    }
                }
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
            CommitSceneHistory(*panel, "移除脚本组件");
        }
    }
    if (!removedAny) {
        return;
    }
    for (const std::string& path : removedRelativePaths) {
        scriptDiskState_.erase(path);
    }
    InvalidateScriptInfoCache();
    CompileLoadedSceneScripts(true);
}

void EditorWorkspace::ShowScriptOutput(int tab) {
    scriptOutputVisible_ = true;
    scriptOutputTab_ = std::clamp(tab, 0, 1);
    scriptOutputScroll_ = 0.0f;
}

EditorWorkspace::ScriptDiskState EditorWorkspace::ReadScriptDiskState(
    const std::filesystem::path& path) {
    EditorWorkspace::ScriptDiskState state;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        return state;
    }
    state.writeTime = (static_cast<std::uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) |
                      static_cast<std::uint64_t>(info.ftLastWriteTime.dwLowDateTime);
    state.size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) |
                 static_cast<std::uint64_t>(info.nFileSizeLow);
    return state;
}

void EditorWorkspace::RemountSceneScriptFields(
    const std::vector<intro::ScriptClassInfo>& classes) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        bool panelChanged = false;
        for (const SceneObject& snapshot : panel->scene.doc.Objects()) {
            SceneObject* object = panel->scene.doc.FindObject(snapshot.id);
            if (!object) {
                continue;
            }
            for (SceneScriptInstance& script : object->scripts) {
                const intro::ScriptClassInfo* info = nullptr;
                for (const intro::ScriptClassInfo& cls : classes) {
                    if (cls.name == script.className &&
                        PathIsSame(platform::PathFromUtf8(cls.sourcePath),
                                   platform::PathFromUtf8(script.path))) {
                        info = &cls;
                        break;
                    }
                }
                if (!info) {
                    continue;
                }
                std::vector<SceneScriptField> merged;
                merged.reserve(info->fields.size());
                for (const intro::ScriptFieldInfo& fieldInfo : info->fields) {
                    SceneScriptField field;
                    field.name = fieldInfo.name;
                    field.type = static_cast<int>(fieldInfo.type);
                    for (int k = 0; k < 4; ++k) {
                        field.value[k] = fieldInfo.defaultValues[k];
                    }
                    field.text = fieldInfo.defaultString;
                    // Preserve inspector values only when both name and type
                    // are unchanged; a type change starts from the new default.
                    for (const SceneScriptField& old : script.fields) {
                        if (old.name != field.name) {
                            continue;
                        }
                        if (old.type == field.type || old.type < 0) {
                            for (int k = 0; k < 4; ++k) {
                                field.value[k] = old.value[k];
                            }
                            if (field.type == static_cast<int>(intro::ScriptFieldType::String)) {
                                field.text = old.text;
                            }
                        }
                        break;
                    }
                    merged.push_back(std::move(field));
                }
                bool same = merged.size() == script.fields.size();
                if (same) {
                    for (size_t i = 0; i < merged.size(); ++i) {
                        const SceneScriptField& a = merged[i];
                        const SceneScriptField& b = script.fields[i];
                        if (a.name != b.name || a.type != b.type ||
                            a.value[0] != b.value[0] || a.value[1] != b.value[1] ||
                            a.value[2] != b.value[2] || a.value[3] != b.value[3] ||
                            a.text != b.text) {
                            same = false;
                            break;
                        }
                    }
                }
                if (!same) {
                    script.fields = std::move(merged);
                    panelChanged = true;
                }
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
        }
    }
}

void EditorWorkspace::HandleSavedScriptFiles(
    const std::vector<std::filesystem::path>& savedPaths) {
    if (projectRoot_.empty() || savedPaths.empty()) {
        return;
    }
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    for (const std::filesystem::path& saved : savedPaths) {
        if (saved.empty() || !IsScriptFilePath(saved)) {
            continue;
        }
        std::error_code ec;
        const std::filesystem::path absolute =
            std::filesystem::absolute(saved, ec).lexically_normal();
        if (ec || !PathIsInsideOrEqualIgnoringCase(absolute, root)) {
            continue;
        }
        const std::filesystem::path relative =
            std::filesystem::relative(absolute, root, ec).lexically_normal();
        if (ec || relative.empty() || relative.begin()->wstring() == L"..") {
            continue;
        }
        const std::string relativeUtf8 = platform::PathToUtf8(relative.generic_wstring());
        scriptDiskState_[relativeUtf8] = ReadScriptDiskState(absolute);
        bool attached = false;
        for (const auto& panel : panels_) {
            if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
                continue;
            }
            for (const SceneObject& object : panel->scene.doc.Objects()) {
                for (const SceneScriptInstance& script : object.scripts) {
                    if (PathIsSame(platform::PathFromUtf8(script.path), relative)) {
                        attached = true;
                        break;
                    }
                }
                if (attached) {
                    break;
                }
            }
            if (attached) {
                break;
            }
        }
        // Saving a stand-alone helper file not attached to any loaded scene
        // does not schedule a rebuild.
        if (attached) {
            pendingScriptSyncPaths_.insert(relativeUtf8);
        }
    }
    if (pendingScriptSyncPaths_.empty()) {
        return;
    }
    RequestPendingScriptSync();
}

void EditorWorkspace::RequestPendingScriptSync() {
    if (pendingScriptSyncPaths_.empty() || !editorWindowFocused_) {
        return;
    }
    Panel* active = FindPanel(activePanelId_);
    if (!active || active->type != PanelType::SceneEditor || !active->scene.loaded) {
        return;
    }
    FlushPendingScriptSync();
}

void EditorWorkspace::FlushPendingScriptSync() {
    if (pendingScriptSyncPaths_.empty() || !editorWindowFocused_) {
        return;
    }
    Panel* active = FindPanel(activePanelId_);
    if (!active || active->type != PanelType::SceneEditor || !active->scene.loaded) {
        return;
    }
    if (propertyEdit_.scriptInstance >= 0) {
        ConfirmScenePropertyEdit(true);
    }
    const size_t pendingCount = pendingScriptSyncPaths_.size();
    pendingScriptSyncPaths_.clear();
    LogInfo("Rebuilding %zu pending script file(s) after scene focus",
            pendingCount);
    CompileLoadedSceneScripts(true);
    // Only a successful compile may remount components. A failed build keeps
    // the previous field metadata so user-edited inspector values survive.
    if (lastScriptBuild_.success) {
        RemountSceneScriptFields(lastScriptBuild_.classes);
    }
}

void EditorWorkspace::NotifyEditorWindowFocus(bool focused) {
    if (editorWindowFocused_ == focused) {
        return;
    }
    editorWindowFocused_ = focused;
    if (focused) {
        RequestPendingScriptSync();
    }
}

void EditorWorkspace::FocusPanelForPreview(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel) {
        return;
    }
    activePanelId_ = panelId;
    editorWindowFocused_ = true;
    lastFocusedScenePanelId_ =
        panel->type == PanelType::SceneEditor && panel->scene.loaded ? panel->id : -1;
    RequestPendingScriptSync();
}

void EditorWorkspace::PollScriptFileChanges(double time) {
    if (projectRoot_.empty()) {
        return;
    }
    if (lastScriptDiskPollTime_ >= 0.0 && time >= lastScriptDiskPollTime_ &&
        time - lastScriptDiskPollTime_ < 0.4) {
        return;
    }
    lastScriptDiskPollTime_ = time;
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    // A first sighting normally only seeds the baseline, but the scene may
    // carry stale fields if the script was changed before the poller saw it
    // (for example while the scene was closed). Queue those for remount.
    auto sourceDiffersFromScene = [](const std::filesystem::path& absolute,
                                     const SceneScriptInstance& script) {
        std::ifstream input(absolute, std::ios::binary);
        if (!input) {
            return false;
        }
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const intro::ScriptParseResult parsed =
            intro::ParseScriptSource(buffer.str(), script.path);
        if (!parsed.errors.empty()) {
            return true;
        }
        const intro::ScriptClassInfo* info = nullptr;
        for (const intro::ScriptClassInfo& cls : parsed.classes) {
            if (cls.name == script.className) {
                info = &cls;
                break;
            }
        }
        if (!info || info->fields.size() != script.fields.size()) {
            return true;
        }
        // Saved scenes serialize script fields alphabetically, so compare the
        // metadata by field name rather than by declaration order.
        for (const intro::ScriptFieldInfo& parsedField : info->fields) {
            const SceneScriptField* sceneField = nullptr;
            for (const SceneScriptField& field : script.fields) {
                if (field.name == parsedField.name) {
                    sceneField = &field;
                    break;
                }
            }
            if (!sceneField ||
                sceneField->type != static_cast<int>(parsedField.type)) {
                return true;
            }
        }
        return false;
    };
    std::vector<std::filesystem::path> changed;
    std::vector<std::filesystem::path> deleted;
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        for (const SceneObject& object : panel->scene.doc.Objects()) {
            for (const SceneScriptInstance& script : object.scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path absolute =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                const ScriptDiskState state = ReadScriptDiskState(absolute);
                const auto it = scriptDiskState_.find(script.path);
                if (state.writeTime == 0 && state.size == 0) {
                    // A file present on an earlier poll that has disappeared was
                    // deleted or moved externally. Never-before-seen missing
                    // files stay untouched until an explicit compile.
                    if (it != scriptDiskState_.end() && it->second.writeTime != 0 &&
                        std::find(deleted.begin(), deleted.end(), absolute) == deleted.end()) {
                        deleted.push_back(absolute);
                    }
                    continue;
                }
                if (it == scriptDiskState_.end()) {
                    // First sighting seeds the baseline; only fields that
                    // already disagree with the current source schedule a sync.
                    scriptDiskState_[script.path] = state;
                    if (sourceDiffersFromScene(absolute, script) &&
                        std::find(changed.begin(), changed.end(), absolute) ==
                            changed.end()) {
                        changed.push_back(absolute);
                    }
                    continue;
                }
                if (it->second.writeTime == state.writeTime &&
                    it->second.size == state.size) {
                    continue;
                }
                scriptDiskState_[script.path] = state;
                if (std::find(changed.begin(), changed.end(), absolute) == changed.end()) {
                    changed.push_back(absolute);
                }
            }
        }
    }
    if (!changed.empty()) {
        HandleSavedScriptFiles(changed);
    }
    if (!deleted.empty()) {
        RemoveScriptComponentsForDeletedPaths(deleted);
    }
}

void EditorWorkspace::CompileProjectScriptsFromMenu() {
    const std::filesystem::path defaultScene = DefaultScenePath();
    Panel* target = nullptr;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
            SamePathIgnoringCase(panel->scenePath, defaultScene)) {
            target = panel.get();
            break;
        }
    }
    if (target) {
        CompileProjectScriptsForPanel(*target);
        return;
    }
    SceneDocument defaultDoc;
    if (!defaultScene.empty() && defaultDoc.LoadFromFile(defaultScene)) {
        CompileProjectScriptsForDocument(defaultDoc);
        return;
    }
    lastScriptBuild_ = intro::ScriptBuildResult{};
    lastScriptBuild_.success = false;
    lastScriptBuild_.summary = "编译失败";
    lastScriptBuild_.messages.push_back(
        {intro::ScriptMessage::Kind::Error,
         defaultScene.empty() ? "项目没有默认场景，无法确定要编译和运行的场景"
                              : "默认场景加载失败：" + platform::PathToUtf8(defaultScene)});
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[编译失败] " + lastScriptBuild_.messages.back().text);
    ShowScriptOutput(0);
}

void EditorWorkspace::AppendRunLogLine(const std::string& rawLine) {
    std::string line = rawLine;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line.empty()) {
        return;
    }
    // The player already starts its semantic lines with [运行] / [警告] /
    // [错误]; preserve those so the debug tab can colour them.
    if (line.front() != '[') {
        line = "[运行] " + line;
    }
    scriptDebugLog_.push_back(std::move(line));
}

void EditorWorkspace::PollRunProcessLog() {
    if (runLogPath_.empty()) {
        return;
    }

    std::ifstream input(runLogPath_, std::ios::binary);
    if (input) {
        input.seekg(0, std::ios::end);
        const std::streamoff end = input.tellg();
        if (end >= 0) {
            const std::uint64_t size = static_cast<std::uint64_t>(end);
            if (size < runLogOffset_) {
                // The player truncates run.log when it starts. Start over on
                // the fresh file instead of waiting for it to catch up.
                runLogOffset_ = 0;
                runLogPending_.clear();
            }
            if (size > runLogOffset_) {
                input.seekg(static_cast<std::streamoff>(runLogOffset_), std::ios::beg);
                std::string chunk(static_cast<size_t>(size - runLogOffset_), '\0');
                input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                const size_t read = static_cast<size_t>(input.gcount());
                runLogOffset_ += read;
                runLogPending_.append(chunk.data(), read);
                size_t newline = 0;
                while ((newline = runLogPending_.find('\n')) != std::string::npos) {
                    AppendRunLogLine(runLogPending_.substr(0, newline));
                    runLogPending_.erase(0, newline + 1);
                }
            }
        }
    }

    if (!runProcess_) {
        return;
    }
    if (WaitForSingleObject(static_cast<HANDLE>(runProcess_), 0) != WAIT_OBJECT_0) {
        return;
    }
    DWORD exitCode = 0;
    if (!GetExitCodeProcess(static_cast<HANDLE>(runProcess_), &exitCode)) {
        exitCode = 1;
    }
    if (!runLogPending_.empty()) {
        AppendRunLogLine(runLogPending_);
        runLogPending_.clear();
    }
    CloseHandle(static_cast<HANDLE>(runProcess_));
    runProcess_ = nullptr;
    scriptDebugLog_.push_back("[运行] 运行进程已退出（退出码 " +
                              std::to_string(static_cast<unsigned long>(exitCode)) + "）");
    if (exitCode != 0) {
        scriptDebugLog_.push_back(
            "[错误] 运行进程异常退出（退出码 " +
            std::to_string(static_cast<unsigned long>(exitCode)) +
            "），请查看上方日志");
    }
}

void EditorWorkspace::RunProjectScriptsFromMenu() {
    if (runProcess_) {
        if (WaitForSingleObject(static_cast<HANDLE>(runProcess_), 0) == WAIT_TIMEOUT) {
            scriptDebugLog_.push_back("[运行] 已有一个运行窗口正在运行，请先关闭它再重新运行");
            ShowScriptOutput(1);
            return;
        }
        CloseHandle(static_cast<HANDLE>(runProcess_));
        runProcess_ = nullptr;
    }

    // Always rebuild the default scene's scripts first. A failed compile
    // (including a missing default camera) leaves the output tab visible and
    // never launches a stale DLL.
    CompileProjectScriptsFromMenu();
    if (!lastScriptBuild_.success) {
        return;
    }

    std::error_code ec;
    const std::filesystem::path runRoot =
        std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    if (ec) {
        scriptDebugLog_.push_back("[错误] 无法解析项目目录，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    wchar_t modulePath[32768]{};
    const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
    if (moduleLength == 0 || moduleLength >= 32768) {
        scriptDebugLog_.push_back("[错误] 无法取得编辑器可执行文件路径，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    const std::filesystem::path buildDir = runRoot / L".intro_build";
    std::filesystem::create_directories(buildDir, ec);
    const std::filesystem::path logPath = buildDir / L"run.log";
    {
        // Remove the previous run's log before the player opens a fresh one.
        // Its process may still be starting, so truncating here prevents the
        // debug tab from briefly replaying old run lines.
        std::ofstream truncate(logPath, std::ios::binary | std::ios::trunc);
    }
    runLogPath_ = logPath;
    runLogOffset_ = 0;
    runLogPending_.clear();

    std::wstring command = L"\"" + std::wstring(modulePath) + L"\" --run \"" +
                           runRoot.wstring() + L"\"";
    // Automation hook for the smoke harness: launch the real player normally
    // on the desktop, or (when this is set to a frame count) create the same
    // window hidden for N frames so launch + log streaming can be verified
    // without popping anything up. Unset in normal use.
    wchar_t hiddenFrames[32]{};
    const DWORD hiddenFramesLength = GetEnvironmentVariableW(
        L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", hiddenFrames, 32);
    if (hiddenFramesLength > 0 && hiddenFramesLength < 32) {
        const int frames = _wtoi(hiddenFrames);
        if (frames > 0) {
            command += L" --headless --run-frames " + std::to_wstring(frames);
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    // The player's GLFW window is created hidden and shown without activating
    // it; the editor never steals focus for a run.
    startup.wShowWindow = SW_SHOWNOACTIVATE;
    PROCESS_INFORMATION process{};
    const BOOL started =
        CreateProcessW(std::wstring(modulePath).c_str(), command.data(), nullptr, nullptr,
                       FALSE, CREATE_UNICODE_ENVIRONMENT, nullptr, runRoot.c_str(),
                       &startup, &process);
    if (!started) {
        const DWORD error = GetLastError();
        scriptDebugLog_.push_back("[错误] 无法启动运行窗口（Win32 错误 " +
                                  std::to_string(static_cast<unsigned long>(error)) + "）");
        ShowScriptOutput(1);
        return;
    }
    CloseHandle(process.hThread);
    runProcess_ = process.hProcess;
    scriptDebugLog_.push_back("[运行] 已启动运行窗口，正在读取 .intro_build/run.log…");
    ShowScriptOutput(1);
}

EditorWorkspace::ScriptOutputLayout EditorWorkspace::ComputeScriptOutputLayout() const {
    const Rect work = WorkArea();
    ScriptOutputLayout layout;
    const float w = std::min(S(720.0f), std::max(S(260.0f), work.w - S(24.0f)));
    const float h = std::min(S(212.0f), std::max(S(120.0f), work.h - S(24.0f)));
    layout.drawer = {work.right() - w - S(12.0f), work.bottom() - h - S(12.0f), w, h};
    layout.header = {layout.drawer.x, layout.drawer.y, w, S(38.0f)};
    layout.tabCompile = {layout.drawer.x + S(68.0f), layout.drawer.y + S(7.0f), S(58.0f),
                         S(24.0f)};
    layout.tabDebug = {layout.tabCompile.right() + S(4.0f), layout.drawer.y + S(7.0f),
                       S(58.0f), S(24.0f)};
    layout.close = {layout.drawer.right() - S(30.0f), layout.drawer.y + S(8.0f), S(22.0f),
                    S(22.0f)};
    layout.content = {layout.drawer.x + S(14.0f), layout.header.bottom() + S(6.0f),
                      layout.drawer.w - S(28.0f), std::max(0.0f, layout.drawer.h - S(50.0f))};
    return layout;
}

void EditorWorkspace::UpdateScriptOutputInput(const UiInput& input) {
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    if (input.mousePressed) {
        if (layout.tabCompile.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 0;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.tabDebug.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 1;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.close.contains(input.mouseX, input.mouseY)) {
            scriptOutputVisible_ = false;
        }
    }
    if (std::fabs(input.scrollY) > 0.001f && layout.content.contains(input.mouseX, input.mouseY)) {
        scriptOutputScroll_ = std::max(0.0f, scriptOutputScroll_ - input.scrollY * 3.0f);
    }
}

void EditorWorkspace::DrawScriptOutput(DrawList& drawList) {
    if (!scriptOutputVisible_) {
        return;
    }
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    const Rect drawer = layout.drawer;
    if (drawer.w <= 1.0f || drawer.h <= 1.0f) {
        return;
    }
    // Soft shadow, surface and hairline border.
    drawList.AddRoundedRect({drawer.x + S(2.0f), drawer.y + S(8.0f), drawer.w, drawer.h},
                            S(12.0f), WithAlpha(theme_.shadow, 70));
    drawList.AddRoundedRect(drawer, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(drawer, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);
    drawList.AddRect({drawer.x + S(1.0f), layout.header.bottom() - S(1.0f),
                      drawer.w - S(2.0f), std::max(1.0f, S(1.0f))}, theme_.divider);

    const int titlePx = Px(13.0f);
    drawList.AddText(fonts_, drawer.x + S(14.0f),
                     BaselineInRect(layout.header, kFaceBold, titlePx), "输出", kFaceBold,
                     titlePx, theme_.text);

    const int tabPx = Px(12.0f);
    auto drawTab = [&](const Rect& rect, const char* label, int index) {
        const bool active = scriptOutputTab_ == index;
        const bool hovered = drawer.contains(mouseX_, mouseY_) &&
                             rect.contains(mouseX_, mouseY_);
        if (active) {
            drawList.AddRoundedRect(rect, S(6.0f), Mix(theme_.fieldBg, theme_.accent, 0.16f));
            drawList.AddRoundedRectOutline(rect, S(6.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 170));
        } else if (hovered) {
            drawList.AddRoundedRect(rect, S(6.0f), theme_.rowHover);
        }
        const float textWidth = fonts_.Measure(label, active ? kFaceBold : kFaceRegular, tabPx);
        drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                         BaselineInRect(rect, active ? kFaceBold : kFaceRegular, tabPx), label,
                         active ? kFaceBold : kFaceRegular, tabPx,
                         active ? theme_.accent : theme_.textDim);
    };
    drawTab(layout.tabCompile, "编译", 0);
    drawTab(layout.tabDebug, "调试", 1);

    const bool closeHover = drawer.contains(mouseX_, mouseY_) &&
                            layout.close.contains(mouseX_, mouseY_);
    if (closeHover) {
        drawList.AddRoundedRect(layout.close, S(5.0f), theme_.rowHover);
    }
    icons::Close(drawList, layout.close.inset(S(4.0f)),
                 closeHover ? theme_.text : theme_.textDim);

    // Collect the visible lines with a semantic colour.
    struct Line {
        std::string text;
        Color color;
    };
    std::vector<Line> lines;
    if (scriptOutputTab_ == 0) {
        if (lastScriptBuild_.summary.empty() && lastScriptBuild_.messages.empty()) {
            lines.push_back(
                {"尚无编译记录。将 .cpp 拖到场景物体上，或使用 运行 → 编译。", theme_.textFaint});
        } else {
            if (!lastScriptBuild_.summary.empty()) {
                lines.push_back({lastScriptBuild_.summary,
                                 lastScriptBuild_.success ? Color{0x3F, 0xB9, 0x50, 255}
                                                          : theme_.danger});
            }
            for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
                Color color = theme_.textDim;
                std::string prefix;
                if (message.kind == intro::ScriptMessage::Kind::Error) {
                    color = theme_.danger;
                    prefix = "错误  ";
                } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                    prefix = "警告  ";
                } else {
                    prefix = "信息  ";
                }
                lines.push_back({prefix + message.text, color});
            }
        }
    } else {
        if (scriptDebugLog_.empty()) {
            lines.push_back({"暂无调试信息。运行场景后，脚本日志会显示在这里。", theme_.textFaint});
        } else {
            for (const std::string& entry : scriptDebugLog_) {
                Color color = theme_.textDim;
                if (entry.rfind("[错误]", 0) == 0 || entry.rfind("[编译失败]", 0) == 0) {
                    color = theme_.danger;
                } else if (entry.rfind("[警告]", 0) == 0) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                } else if (entry.rfind("[运行]", 0) == 0) {
                    color = theme_.accent;
                }
                lines.push_back({entry, color});
            }
        }
    }
    const Rect content = layout.content;
    const float lineH = S(20.0f);
    const int visibleLines = std::max(1, static_cast<int>(content.h / lineH));
    const float maxScroll =
        static_cast<float>(std::max(0, static_cast<int>(lines.size()) - visibleLines));
    scriptOutputScroll_ = std::clamp(scriptOutputScroll_, 0.0f, maxScroll);
    drawList.SetScissor(content);
    const int px = Px(12.0f);
    const int first = static_cast<int>(scriptOutputScroll_);
    for (int row = 0; row < visibleLines && first + row < static_cast<int>(lines.size());
         ++row) {
        const Line& line = lines[static_cast<size_t>(first + row)];
        const Rect rowRect{content.x, content.y + static_cast<float>(row) * lineH, content.w,
                           lineH};
        drawList.AddTextEllipsized(fonts_, rowRect.x,
                                   BaselineInRect(rowRect, kFaceRegular, px), line.text,
                                   kFaceRegular, px, line.color, rowRect.w - S(8.0f));
    }
    drawList.ResetScissor();
    if (maxScroll > 0.0f) {
        const float trackX = content.right() + S(4.0f);
        const float trackTop = content.y;
        const float trackH = content.h;
        drawList.AddRoundedRect({trackX, trackTop, S(3.0f), trackH}, S(1.5f),
                                WithAlpha(theme_.divider, 130));
        const float thumbH = std::max(S(16.0f), trackH * static_cast<float>(visibleLines) /
                                                          static_cast<float>(lines.size()));
        const float thumbY =
            trackTop + (trackH - thumbH) * (scriptOutputScroll_ / maxScroll);
        drawList.AddRoundedRect({trackX, thumbY, S(3.0f), thumbH}, S(1.5f), theme_.textDim);
    }
}

bool EditorWorkspace::DropMaterialFileOnSceneRendererAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded || paths.empty()) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return false;
    }
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f || !prop.contains(x, y)) {
        return false;
    }
    for (size_t r = 0; r < object->meshRenderers.size() &&
                       r < state.propertyLayout.meshRenderers.size();
         ++r) {
        const SceneMeshRendererLayout& rendererLayout =
            state.propertyLayout.meshRenderers[r];
        const Rect& field =
            rendererLayout.fields[static_cast<int>(ScenePropertyField::MeshRendererMaterialFile)];
        const Rect& button = rendererLayout.materialFileButton;
        const bool onField = field.w > 1.0f && field.h > 1.0f && field.contains(x, y);
        const bool onButton = button.w > 1.0f && button.h > 1.0f && button.contains(x, y);
        if (!onField && !onButton) {
            continue;
        }
        for (const std::filesystem::path& source : paths) {
            std::error_code ec;
            if (!IsMaterialFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
                continue;
            }
            std::string error;
            if (SetSceneMeshRendererMaterialFile(panel.id, state.activeObject,
                                                 static_cast<int>(r), source, &error)) {
                return true;
            }
            LogWarn("Could not apply dropped material '%s': %s",
                    platform::PathToUtf8(source).c_str(), error.c_str());
            return false;
        }
        return false;
    }
    return false;
}

bool EditorWorkspace::DropImageFileOnMaterialInspectorAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::MaterialGraph || !panel.material || paths.empty()) {
        return false;
    }
    const Rect target = panel.material->InspectorImageDropRect();
    if (target.w <= 1.0f || target.h <= 1.0f || !target.contains(x, y)) {
        return false;
    }
    const int nodeId = panel.material->SelectedNodeId();
    for (const std::filesystem::path& source : paths) {
        std::error_code ec;
        if (!IsImageFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
            continue;
        }
        std::string error;
        if (SetMaterialImagePath(panel.id, nodeId, source, &error)) {
            return true;
        }
        LogWarn("Could not apply dropped image '%s': %s",
                platform::PathToUtf8(source).c_str(), error.c_str());
        return false;
    }
    return false;
}

bool EditorWorkspace::DropExternalFilesAt(float x, float y,
                                          const std::vector<std::filesystem::path>& paths) {
    ComputeLayout();
    if (paths.empty()) {
        return false;
    }
    Panel* panel = PanelAt(x, y);
    if (panel && panel->type == PanelType::CodeEditor && panel->code) {
        // Files dropped from Windows Explorer / the desktop onto a code
        // editor's title row or body open as tabs in that panel.
        bool openedAny = false;
        for (const std::filesystem::path& source : paths) {
            std::error_code sourceEc;
            if (!std::filesystem::is_regular_file(source, sourceEc)) {
                continue;
            }
            std::string error;
            if (panel->code->OpenFile(source, &error)) {
                openedAny = true;
            } else {
                LogWarn("Could not open dropped code file '%s': %s",
                        platform::PathToUtf8(source).c_str(), error.c_str());
            }
        }
        if (openedAny) {
            activePanelId_ = panel->id;
            RenumberTitles();
            return true;
        }
        return false;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropMaterialFileOnSceneRendererAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropScriptFileOnSceneObjectAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph &&
        DropImageFileOnMaterialInspectorAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph && paths.size() == 1 &&
        DropMaterialFileAt(x, y, paths.front())) {
        return true;
    }
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    // Dropping onto a folder row copies into that folder; dropping onto a file
    // row (or blank space) uses its parent / the explorer's current target.
    std::filesystem::path targetDirectory;
    const int row = ExplorerRowAt(*panel, x, y);
    if (row >= 0 && row < static_cast<int>(panel->explorer.rows.size())) {
        const VisibleRow& info = panel->explorer.rows[static_cast<size_t>(row)];
        if (!info.pendingCreate) {
            const std::filesystem::path rowPath =
                info.root ? panel->explorer.root : std::filesystem::path(info.key);
            targetDirectory = info.isDirectory ? rowPath : rowPath.parent_path();
        }
    }
    if (targetDirectory.empty()) {
        targetDirectory = ExplorerTargetDirectory(*panel);
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }

    const std::vector<std::filesystem::path> sources = TopLevelPaths(paths);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& rawSource : sources) {
        std::filesystem::path source = rawSource;
        std::error_code absoluteEc;
        const std::filesystem::path absolute = std::filesystem::absolute(source, absoluteEc);
        if (!absoluteEc) {
            source = absolute.lexically_normal();
        }
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            LogWarn("Dropped path does not exist: '%s'",
                    platform::PathToUtf8(source).c_str());
            continue;
        }
        // Never copy a folder into itself, and skip items already sitting in
        // the destination folder (that would only create a ' (2)' duplicate).
        if (PathIsInsideOrEqualIgnoringCase(targetDirectory, source) ||
            PathIsSame(targetDirectory, source.parent_path())) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code copyEc;
        std::filesystem::copy(source, destination,
                              std::filesystem::copy_options::recursive, copyEc);
        if (copyEc) {
            LogWarn("Failed to copy dropped '%s' to '%s': %s",
                    platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(),
                    copyEc.message().c_str());
            std::error_code cleanupEc;
            std::filesystem::remove_all(destination, cleanupEc);
            continue;
        }
        destinations.push_back(destination);
    }
    if (destinations.empty()) {
        return false;
    }
    FinishPaste(*panel, targetDirectory, destinations);
    LogInfo("Imported %zu dropped item(s) into '%s'", destinations.size(),
            platform::PathToUtf8(targetDirectory).c_str());
    return true;
}

const std::filesystem::path& EditorWorkspace::ScenePath(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    static const std::filesystem::path kEmpty;
    return panel && panel->type == PanelType::SceneEditor ? panel->scenePath : kEmpty;
}

float EditorWorkspace::SceneViewYaw(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.yaw : 0.0f;
}

float EditorWorkspace::SceneViewPitch(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.pitch : 0.0f;
}

float EditorWorkspace::SceneViewDistance(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.distance : 0.0f;
}

bool EditorWorkspace::SceneViewPerspective(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.perspective : false;
}

float EditorWorkspace::SceneViewRatio(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0.0f;
    }
    return ClampSceneViewRatio(*panel, panel->sceneViewRatio);
}

Vec3 EditorWorkspace::SceneViewTarget(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.target : Vec3{};
}

bool EditorWorkspace::SceneViewAnimating(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->view.animating;
}

bool EditorWorkspace::SceneCameraPreviewActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor &&
           panel->view.cameraPreview.active;
}

int EditorWorkspace::SceneCameraPreviewObject(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        !panel->view.cameraPreview.active) {
        return -1;
    }
    return panel->view.cameraPreview.objectId;
}

void EditorWorkspace::SetSceneViewForPreview(int panelId, float yaw, float pitch, float distance,
                                             const Vec3& target, bool perspective) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    SceneViewState& view = panel->view;
    view.animating = false;
    view.yaw = yaw;
    view.pitch = std::clamp(pitch, -kPi * 0.5f, kPi * 0.5f);
    view.distance = std::max(0.01f, distance);
    view.target = target;
    view.perspective = perspective;
}

void EditorWorkspace::AnimateSceneViewTo(Panel& panel, float targetYaw, float targetPitch) {
    SceneViewState& view = panel.view;
    float delta = targetYaw - view.yaw;
    while (delta > kPi) {
        delta -= 2.0f * kPi;
    }
    while (delta < -kPi) {
        delta += 2.0f * kPi;
    }
    view.animating = true;
    view.animFromYaw = view.yaw;
    view.animFromPitch = view.pitch;
    view.animToYaw = view.yaw + delta;
    view.animToPitch = std::clamp(targetPitch, -kPi * 0.5f, kPi * 0.5f);
    view.animFinalYaw = targetYaw;
    view.animElapsed = 0.0f;
    view.animLastTime = time_;
}

void EditorWorkspace::AdvanceSceneViewAnimations(double time) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->view.animating) {
            continue;
        }
        SceneViewState& view = panel->view;
        const float dt = static_cast<float>(std::max(0.0, time - view.animLastTime));
        view.animLastTime = time;
        view.animElapsed += dt;
        const float progress =
            view.animDuration > 0.0f
                ? std::clamp(view.animElapsed / view.animDuration, 0.0f, 1.0f)
                : 1.0f;
        const float eased = progress * progress * (3.0f - 2.0f * progress);
        if (progress >= 1.0f) {
            view.yaw = view.animFinalYaw;
            view.pitch = view.animToPitch;
            view.animating = false;
        } else {
            view.yaw = view.animFromYaw + (view.animToYaw - view.animFromYaw) * eased;
            view.pitch = view.animFromPitch + (view.animToPitch - view.animFromPitch) * eased;
        }
    }
}

Rect EditorWorkspace::SceneFullBodyRect(const Panel& panel) const {
    const float top = panel.headerRect.bottom();
    return {panel.rect.x, top, panel.rect.w, std::max(0.0f, panel.rect.bottom() - top)};
}

float EditorWorkspace::ClampSceneViewRatio(const Panel& panel, float ratio) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f) {
        return 0.5f;
    }
    // Keep both the 3D view and the properties panel usable in narrow panels.
    const float minView = std::min(S(160.0f), full.w * 0.4f);
    const float minProperties = std::min(S(160.0f), full.w * 0.4f);
    const float lo = minView / full.w;
    const float hi = 1.0f - minProperties / full.w;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneBodyRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return full;
    }
    const float ratio = ClampSceneViewRatio(panel, panel.sceneViewRatio);
    return {full.x, full.y, full.w * ratio, full.h};
}

Rect EditorWorkspace::ScenePropertyRect(const Panel& panel) const {
    return ScenePropertiesRect(panel);
}

Rect EditorWorkspace::SceneSplitterRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return {};
    }
    const float dividerX =
        full.x + full.w * ClampSceneViewRatio(panel, panel.sceneViewRatio);
    const float width = S(8.0f);
    return {dividerX - width * 0.5f, full.y, width, full.h};
}

int EditorWorkspace::SceneSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor) {
            continue;
        }
        const Rect hit = SceneSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        activeSceneSplitter_ = SceneSplitterState{};
        return;
    }
    const Rect full = SceneFullBodyRect(*panel);
    if (full.w <= 0.0f) {
        return;
    }
    const float dividerX = input.mouseX - activeSceneSplitter_.grabOffset;
    const float raw = (dividerX - full.x) / full.w;
    panel->sceneViewRatio = ClampSceneViewRatio(*panel, raw);
}

bool EditorWorkspace::SceneGizmoHit(const Panel& panel, float x, float y, Vec3& dir) const {
    if (panel.view.cameraPreview.active) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const float radius = std::min(S(34.0f), std::min(body.w, body.h) * 0.12f);
    if (radius <= S(12.0f)) {
        return false;
    }
    const Vec2 center{body.right() - S(12.0f) - radius, body.y + S(12.0f) + radius};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    struct GizmoAxis {
        Vec3 dir;
        bool positive;
    };
    const GizmoAxis axes[6] = {
        {{1.0f, 0.0f, 0.0f}, true},  {{-1.0f, 0.0f, 0.0f}, false},
        {{0.0f, 1.0f, 0.0f}, true},  {{0.0f, -1.0f, 0.0f}, false},
        {{0.0f, 0.0f, 1.0f}, true},  {{0.0f, 0.0f, -1.0f}, false},
    };
    const float cp = std::cos(panel.view.pitch);
    const Vec3 viewDir{cp * std::sin(panel.view.yaw), -cp * std::cos(panel.view.yaw),
                       std::sin(panel.view.pitch)};
    float bestDistance = 1.0e9f;
    float bestDepth = -1.0e9f;
    bool found = false;
    for (const GizmoAxis& axis : axes) {
        const Vec2 pos{center.x + Dot(axis.dir, camera.right) * radius,
                       center.y - Dot(axis.dir, camera.up) * radius};
        const float hitRadius = S(11.0f);
        const float dx = x - pos.x;
        const float dy = y - pos.y;
        const float distance = dx * dx + dy * dy;
        if (distance > hitRadius * hitRadius) {
            continue;
        }
        // When the two ends of an axis overlap (viewing straight down that
        // axis), the handle facing the camera wins instead of the positive one.
        const float depth = Dot(axis.dir, viewDir);
        if (distance < bestDistance - 0.01f ||
            (distance <= bestDistance + 0.01f && depth > bestDepth)) {
            bestDistance = distance;
            bestDepth = depth;
            dir = axis.dir;
            found = true;
        }
    }
    return found;
}

// ---------------------------------------------------------------------------
// 3D viewport object picking and marquee selection.
// ---------------------------------------------------------------------------

bool EditorWorkspace::SceneMarqueeActive() const {
    return sceneMarquee_.pressed && sceneMarquee_.dragging;
}

Rect EditorWorkspace::SceneMarqueeRect() const {
    if (!sceneMarquee_.pressed || !sceneMarquee_.dragging) {
        return {};
    }
    const Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const Rect body = SceneBodyRect(*panel);
    const float left = std::clamp(std::min(sceneMarquee_.startX, sceneMarquee_.currentX),
                                  body.x, body.right());
    const float right = std::clamp(std::max(sceneMarquee_.startX, sceneMarquee_.currentX),
                                   body.x, body.right());
    const float top = std::clamp(std::min(sceneMarquee_.startY, sceneMarquee_.currentY),
                                 body.y, body.bottom());
    const float bottom = std::clamp(std::max(sceneMarquee_.startY, sceneMarquee_.currentY),
                                    body.y, body.bottom());
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

bool EditorWorkspace::SceneObjectScreenPosition(const Panel& panel, int objectId, Vec2& out,
                                                float& depth) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    const SceneDocument& doc = panel.scene.doc;
    if (!doc.IsObject(objectId)) {
        return false;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return false;
    }
    const Mat4 world = doc.WorldMatrix(objectId);
    const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const Vec3 cameraPoint = ToCameraSpace(camera, position);
    if (camera.perspective && cameraPoint.z < 0.05f) {
        return false;
    }
    out = ProjectCameraPoint(camera, cameraPoint);
    depth = cameraPoint.z;
    return true;
}

float EditorWorkspace::SceneObjectIconSize(const Panel& panel,
                                           const SceneObject& object) const {
    const SceneUiState& state = panel.scene;
    const bool selected =
        state.selected.count(object.id) > 0 || state.activeObject == object.id;
    const bool hovered = hoverSceneObjectId_ == object.id;
    if (object.light.has_value() || object.camera.has_value()) {
        return selected ? S(26.0f) : (hovered ? S(23.0f) : S(21.0f));
    }
    // Empties get a compact Blender-like plain-axes marker so they can be
    // seen and clicked directly in the viewport.
    return selected ? S(24.0f) : (hovered ? S(22.0f) : S(19.0f));
}

Rect EditorWorkspace::SceneObjectViewportRect(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return {};
    }
    Vec2 center{};
    float depth = 0.0f;
    if (!SceneObjectScreenPosition(*panel, objectId, center, depth)) {
        return {};
    }
    const float size = SceneObjectIconSize(*panel, *object);
    return {center.x - size * 0.5f, center.y - size * 0.5f, size, size};
}

int EditorWorkspace::PickSceneObject(const Panel& panel, float x, float y,
                                     Vec3* hitPoint) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return -1;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f || !body.contains(x, y)) {
        return -1;
    }
    const SceneDocument& doc = panel.scene.doc;
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    // Markers (lights, empties and unrendered meshes) are drawn after all
    // shaded geometry and therefore sit on top of it, without a depth test.
    // Keep marker and mesh hits separate so a visible marker always wins over
    // a face behind it; within each group pick by on-screen distance / depth.
    int bestMarkerId = -1;
    float bestMarkerDistanceSq = 1.0e30f;
    float bestMarkerDepth = 1.0e30f;
    Vec3 bestMarkerWorld{};
    auto betterMarker = [&](float distanceSq, float depth, int id, const Vec3& world) {
        if (distanceSq < bestMarkerDistanceSq - 0.01f ||
            (std::fabs(distanceSq - bestMarkerDistanceSq) <= 0.01f &&
             depth < bestMarkerDepth - 0.0001f)) {
            bestMarkerDistanceSq = distanceSq;
            bestMarkerDepth = depth;
            bestMarkerId = id;
            bestMarkerWorld = world;
        }
    };
    int bestMeshId = -1;
    float bestMeshDepth = 1.0e30f;
    Vec3 bestMeshWorld{};
    // Reconstructs the world-space point that projected onto (x, y) at the
    // given camera-forward depth, for both perspective and orthographic views.
    const auto worldAtScreen = [&](float depth) {
        Vec3 cameraPoint{};
        if (camera.perspective) {
            cameraPoint.x = (x - camera.center.x) / camera.focal * depth;
            cameraPoint.y = -(y - camera.center.y) / camera.focal * depth;
        } else {
            cameraPoint.x = (x - camera.center.x) / camera.orthoScale;
            cameraPoint.y = -(y - camera.center.y) / camera.orthoScale;
        }
        cameraPoint.z = depth;
        return camera.eye + camera.right * cameraPoint.x + camera.up * cameraPoint.y +
               camera.forward * cameraPoint.z;
    };
    auto insideTriangle = [](float px, float py, const Vec2& a, const Vec2& b, const Vec2& c) {
        auto edge = [&](const Vec2& u, const Vec2& v) {
            return (px - u.x) * (v.y - u.y) - (py - u.y) * (v.x - u.x);
        };
        const float e0 = edge(a, b);
        const float e1 = edge(b, c);
        const float e2 = edge(c, a);
        const bool negative = e0 < -1.0e-4f || e1 < -1.0e-4f || e2 < -1.0e-4f;
        const bool positive = e0 > 1.0e-4f || e1 > 1.0e-4f || e2 > 1.0e-4f;
        return !(negative && positive);
    };
    auto hitDepth = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c, float za,
                       float zb, float zc, bool perspective) {
        const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
            return (v.x - u.x) * (q.y - u.y) - (v.y - u.y) * (q.x - u.x);
        };
        const float area = edge(a, b, c);
        if (std::fabs(area) < 1.0e-8f) {
            return std::numeric_limits<float>::max();
        }
        const float w0 = std::max(0.0f, edge(b, c, p) / area);
        const float w1 = std::max(0.0f, edge(c, a, p) / area);
        const float w2 = std::max(0.0f, edge(a, b, p) / area);
        if (!perspective) {
            return w0 * za + w1 * zb + w2 * zc;
        }
        const float inverse = w0 / za + w1 / zb + w2 / zc;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    };
    for (const SceneObject& object : doc.Objects()) {
        // Shaded meshes are picked against their actual projected triangles,
        // not just a marker at the pivot.
        if (object.mesh.has_value() && SceneObjectHasEnabledMeshRenderer(object) &&
            SceneMeshValidTriangleCount(*object.mesh) > 0) {
            const SceneMesh& mesh = *object.mesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            const auto determinant = [&]() {
                return world.m[0][0] * (world.m[1][1] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][1]) -
                       world.m[0][1] * (world.m[1][0] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][0]) +
                       world.m[0][2] * (world.m[1][0] * world.m[2][1] -
                                        world.m[1][1] * world.m[2][0]);
            };
            const float determinantSign = determinant() < 0.0f ? -1.0f : 1.0f;
            // Polygons are triangulated only for this hit test; a concave face
            // still counts only where its own surface is.
            const std::vector<uint32_t> triangles = SceneMeshTriangles(mesh);
            for (size_t t = 0; t * 3 + 2 < triangles.size(); ++t) {
                const uint32_t ia = triangles[t * 3];
                const uint32_t ib = triangles[t * 3 + 1];
                const uint32_t ic = triangles[t * 3 + 2];
                if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                    ic >= mesh.vertices.size() || ia == ib || ib == ic || ia == ic) {
                    continue;
                }
                const Mat4& m = world;
                auto transformPoint = [&](const Vec3& p) {
                    return Vec3{m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
                                m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
                                m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
                };
                const Vec3 wa = transformPoint(mesh.vertices[ia]);
                const Vec3 wb = transformPoint(mesh.vertices[ib]);
                const Vec3 wc = transformPoint(mesh.vertices[ic]);
                Vec3 normal = Cross(wb - wa, wc - wa);
                const float normalLength = std::sqrt(Dot(normal, normal));
                if (normalLength < 1.0e-8f) {
                    continue;
                }
                normal = normal * (determinantSign / normalLength);
                const Vec3 centroid = (wa + wb + wc) * (1.0f / 3.0f);
                Vec3 toEye = camera.eye - centroid;
                const float eyeLength = std::sqrt(Dot(toEye, toEye));
                if (eyeLength < 1.0e-8f || Dot(normal, toEye) <= 0.0f) {
                    continue;
                }
                // Clip against the near plane before hit-testing: the visible
                // part of a wall that extends behind the camera is still part
                // of the object under the pointer.
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& ca = clipped[0];
                    const SceneClippedVertex& cb = clipped[k];
                    const SceneClippedVertex& cc = clipped[k + 1];
                    const Vec2 pa = ProjectCameraPoint(camera, ca.camera);
                    const Vec2 pb = ProjectCameraPoint(camera, cb.camera);
                    const Vec2 pc = ProjectCameraPoint(camera, cc.camera);
                    if (!insideTriangle(x, y, pa, pb, pc)) {
                        continue;
                    }
                    const float depth = hitDepth({x, y}, pa, pb, pc, ca.camera.z, cb.camera.z,
                                                 cc.camera.z, camera.perspective);
                    if (bestMeshId < 0 || depth < bestMeshDepth - 0.0001f) {
                        bestMeshDepth = depth;
                        bestMeshId = object.id;
                        bestMeshWorld = worldAtScreen(depth);
                    }
                }
            }
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        const float iconSize = SceneObjectIconSize(panel, object);
        const float hitRadius = std::max(iconSize * 0.5f, S(12.0f));
        const float dx = x - screen.x;
        const float dy = y - screen.y;
        const float distanceSq = dx * dx + dy * dy;
        if (distanceSq > hitRadius * hitRadius) {
            continue;
        }
        // Nearest marker to the pointer wins; overlapping markers fall back
        // to the one closest to the camera (the visually front-most icon).
        betterMarker(distanceSq, cameraPoint.z, object.id, position);
    }
    if (bestMarkerId >= 0) {
        if (hitPoint != nullptr) {
            *hitPoint = bestMarkerWorld;
        }
        return bestMarkerId;
    }
    if (bestMeshId >= 0 && hitPoint != nullptr) {
        *hitPoint = bestMeshWorld;
    }
    return bestMeshId;
}

void EditorWorkspace::UpdateSceneViewportHover() {
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.pressed) {
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return;
    }
    if (panel->view.cameraPreview.active) {
        return;
    }
    if (!SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
        return;
    }
    if (panel->scene.materialMode) {
        const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
        if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
            panel->scene.editHover = -1;
            return;
        }
    }
    Vec3 gizmoDir;
    if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
        return;
    }
    for (int i = 0; i < 3; ++i) {
        const Rect segment =
            SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
        if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
            return;
        }
    }
    if (panel->scene.editMode || panel->scene.materialMode) {
        for (int i = 0; i < 3; ++i) {
            const Rect tab =
                SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
            if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                return;
            }
        }
        if (panel->scene.materialMode) {
            for (int i = 0;; ++i) {
                const Rect button = SceneMaterialButtonRect(panel->id, i);
                if (button.w <= 0.0f || button.h <= 0.0f) {
                    break;
                }
                if (button.contains(mouseX_, mouseY_)) {
                    return;
                }
            }
        }
        const SceneMeshSelectMode selectMode =
            panel->scene.materialMode ? SceneMeshSelectMode::Face
                                      : panel->scene.editSelectMode;
        panel->scene.editHover = PickSceneMeshEditElement(
            *panel, mouseX_, mouseY_, selectMode);
        if (panel->scene.editHover >= 0) {
            hoverSceneObjectId_ = panel->scene.editObjectId;
        }
        return;
    }
    hoverSceneObjectId_ = PickSceneObject(*panel, mouseX_, mouseY_);
}

void EditorWorkspace::BeginSceneViewportSelection(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    sceneMarquee_ = SceneMarqueeState{};
    sceneMarquee_.pressed = true;
    sceneMarquee_.panelId = panel.id;
    sceneMarquee_.startX = input.mouseX;
    sceneMarquee_.startY = input.mouseY;
    sceneMarquee_.currentX = input.mouseX;
    sceneMarquee_.currentY = input.mouseY;
    sceneMarquee_.shift = input.shift;
    sceneMarquee_.ctrl = input.ctrl;
}

void EditorWorkspace::UpdateSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed) {
        return;
    }
    Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        sceneMarquee_ = SceneMarqueeState{};
        return;
    }
    if (input.mouseDown) {
        if (!sceneMarquee_.dragging) {
            const float dx = mouseX_ - sceneMarquee_.startX;
            const float dy = mouseY_ - sceneMarquee_.startY;
            const float threshold = S(kPanelDragThreshold);
            if (dx * dx + dy * dy >= threshold * threshold) {
                sceneMarquee_.dragging = true;
            }
        }
        if (sceneMarquee_.dragging) {
            const Rect body = SceneBodyRect(*panel);
            sceneMarquee_.currentX = std::clamp(mouseX_, body.x, body.right());
            sceneMarquee_.currentY = std::clamp(mouseY_, body.y, body.bottom());
        }
    } else if (!input.mouseReleased) {
        // The button was released outside the window or focus was lost.
        sceneMarquee_ = SceneMarqueeState{};
    }
}

void EditorWorkspace::FinishSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed || !input.mouseReleased) {
        return;
    }
    SceneMarqueeState finished = sceneMarquee_;
    sceneMarquee_ = SceneMarqueeState{};
    Panel* panel = FindPanel(finished.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return;
    }
    if (finished.meshEdit) {
        if (!panel->scene.editMode && !panel->scene.materialMode) {
            return;
        }
        if (finished.dragging) {
            const Rect body = SceneBodyRect(*panel);
            finished.currentX = std::clamp(input.mouseX, body.x, body.right());
            finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
            const float left = std::min(finished.startX, finished.currentX);
            const float right = std::max(finished.startX, finished.currentX);
            const float top = std::min(finished.startY, finished.currentY);
            const float bottom = std::max(finished.startY, finished.currentY);
            ApplySceneMeshEditBox(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
        } else {
            ApplySceneMeshEditClick(*panel, finished.currentX, finished.currentY,
                                    finished.shift, finished.ctrl);
        }
        return;
    }
    if (finished.dragging) {
        const Rect body = SceneBodyRect(*panel);
        finished.currentX = std::clamp(input.mouseX, body.x, body.right());
        finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
        const float left = std::min(finished.startX, finished.currentX);
        const float right = std::max(finished.startX, finished.currentX);
        const float top = std::min(finished.startY, finished.currentY);
        const float bottom = std::max(finished.startY, finished.currentY);
        ApplySceneViewportMarquee(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
    } else {
        ApplySceneViewportClick(*panel, finished.startX, finished.startY, finished.shift,
                                finished.ctrl);
    }
}

void EditorWorkspace::FinalizeSceneViewportSelection(Panel& panel,
                                                     const std::set<int>& selection,
                                                     int activeObject) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    std::set<int> valid;
    for (int id : selection) {
        if (doc.IsObject(id)) {
            valid.insert(id);
        }
    }
    int active = -1;
    if (activeObject >= 0 && valid.count(activeObject) > 0) {
        active = activeObject;
    } else if (!valid.empty()) {
        active = *valid.rbegin();
    }
    state.selected = valid;
    state.activeObject = active;
    state.activeCollection = doc.RootCollection();
    state.selectionAnchor = active >= 0 ? active : -1;
    if (active >= 0) {
        if (const SceneObject* object = doc.FindObject(active)) {
            state.activeCollection = object->collectionId;
        }
        ExpandOutlinerAncestors(panel, active);
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    if (active >= 0) {
        EnsureOutlinerRowVisible(panel, active);
    } else {
        ClampOutlinerScroll(panel);
    }
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
}

void EditorWorkspace::ApplySceneViewportClick(Panel& panel, float x, float y, bool shift,
                                              bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    const int hit = PickSceneObject(panel, x, y);
    if (hit < 0) {
        if (shift || ctrl) {
            return; // Additive clicks on empty space keep the current selection.
        }
        FinalizeSceneViewportSelection(panel, {}, -1);
        return;
    }
    const SceneObject* object = doc.FindObject(hit);
    if (!object) {
        return;
    }
    std::set<int> base;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            base.insert(id);
        }
    }
    if (ctrl) {
        // Ctrl+click toggles the picked object and makes a newly added object
        // active. Removing the active object falls back to another selection.
        if (base.count(hit) > 0) {
            base.erase(hit);
            const int active = base.count(state.activeObject) > 0 ? state.activeObject : -1;
            FinalizeSceneViewportSelection(panel, base, active);
        } else {
            base.insert(hit);
            FinalizeSceneViewportSelection(panel, base, hit);
        }
        return;
    }
    if (shift) {
        // Shift+click adds the object without dropping the existing objects
        // and makes it the active object shown in the properties panel.
        base.insert(hit);
        FinalizeSceneViewportSelection(panel, base, hit);
        return;
    }
    base.clear();
    base.insert(hit);
    FinalizeSceneViewportSelection(panel, base, hit);
}

void EditorWorkspace::ApplySceneViewportMarquee(Panel& panel, const Rect& box, bool shift,
                                                bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    struct Hit {
        int id = -1;
        float depth = 0.0f;
    };
    std::vector<Hit> hits;
    for (const SceneObject& object : doc.Objects()) {
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        // A box selects every object whose projected pivot / marker centre
        // lies inside it, including objects behind fully enclosing boxes that
        // are hidden under collapsed outliner branches.
        if (screen.x >= box.x && screen.x <= box.right() && screen.y >= box.y &&
            screen.y <= box.bottom()) {
            hits.push_back({object.id, cameraPoint.z});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (std::fabs(a.depth - b.depth) > 0.0001f) {
            return a.depth < b.depth;
        }
        return a.id < b.id;
    });
    std::set<int> result;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            result.insert(id);
        }
    }
    if (shift) {
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    } else if (ctrl) {
        for (const Hit& hit : hits) {
            if (result.count(hit.id) > 0) {
                result.erase(hit.id);
            } else {
                result.insert(hit.id);
            }
        }
    } else {
        result.clear();
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    }
    const int frontmost = hits.empty() ? -1 : hits.front().id;
    int active = -1;
    if (shift) {
        active = frontmost >= 0 ? frontmost
                                : (result.count(state.activeObject) > 0 ? state.activeObject
                                                                        : -1);
    } else if (ctrl) {
        if (result.empty()) {
            active = -1;
        } else if (result.count(state.activeObject) > 0) {
            active = state.activeObject;
        } else if (frontmost >= 0 && result.count(frontmost) > 0) {
            active = frontmost;
        } else {
            active = -1; // Finalize falls back to another selected object.
        }
    } else {
        active = frontmost;
    }
    FinalizeSceneViewportSelection(panel, result, active);
}

void EditorWorkspace::ApplySceneViewKeys(Panel& panel, const UiInput& input) {
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active && ContainsKey(input, GLFW_KEY_ESCAPE)) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneCameraPreview)) {
        const bool wasActive = view.cameraPreview.active;
        ToggleSceneCameraPreview(panel);
        // Only consume the key when it actually toggled the preview, so an
        // older custom binding sharing '.' (for example 复位视角) still works
        // when there is no selected camera to look through.
        if (wasActive || view.cameraPreview.active) {
            return;
        }
    }
    if (view.cameraPreview.active) {
        // A preview is a read-only look through the scene Camera: orbit,
        // pan, zoom and axis shortcuts must not change the hidden editor view
        // or the camera being previewed.
        return;
    }
    const float step = kPi / 12.0f; // 15 degrees per key, like Blender's numpad orbit.
    const Rect body = SceneBodyRect(panel);
    const ViewportCamera camera = BuildViewportCamera(view, body);
    const float panStep = std::max(0.1f, view.distance * 0.08f);
    if (MatchesShortcut(input, ShortcutAction::ScenePerspective, true)) {
        view.perspective = !view.perspective;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewFront, true)) {
        AnimateSceneViewTo(panel, 0.0f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBack, true)) {
        AnimateSceneViewTo(panel, kPi, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewRight, true)) {
        AnimateSceneViewTo(panel, kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewLeft, true)) {
        AnimateSceneViewTo(panel, -kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewTop, true)) {
        AnimateSceneViewTo(panel, 0.0f, kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBottom, true)) {
        AnimateSceneViewTo(panel, 0.0f, -kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitLeft, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.right * panStep;
        } else {
            view.yaw += step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitRight, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.right * panStep;
        } else {
            view.yaw -= step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitUp, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch + step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitDown, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch - step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomIn, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, 1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomOut, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, -1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneResetView, true) ||
        MatchesShortcut(input, ShortcutAction::SceneResetViewHome, true)) {
        view.animating = false;
        view.target = {};
        view.distance = 14.0f;
    }
}

void EditorWorkspace::ToggleSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode) {
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = state.activeObject;
    if (objectId < 0 || state.selected.count(objectId) == 0) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return;
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    if (sceneDragPanelId_ == panel.id) {
        sceneDragPanelId_ = -1;
        sceneDragMode_ = SceneDragMode::None;
    }
    view.animating = false;
    view.cameraPreview = SceneCameraPreviewState{};
    view.cameraPreview.active = true;
    view.cameraPreview.objectId = objectId;
    RefreshSceneCameraPreview(panel);
}

void EditorWorkspace::RefreshSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor) {
        return;
    }
    SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const auto endPreview = [&]() { preview = SceneCameraPreviewState{}; };
    if (panel.scenePath.empty() || !panel.scene.loaded) {
        endPreview();
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = preview.objectId;
    // Edit / UV Material modes own the viewport for mesh editing; switching to
    // them ends the look-through preview. Changing the selection away from the
    // previewed camera (or removing its Camera component) does the same.
    if (state.editMode || state.materialMode || state.activeObject != objectId ||
        state.selected.count(objectId) == 0) {
        endPreview();
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        endPreview();
        return;
    }
    const auto normalize = [](const Vec3& value) {
        const float length = std::sqrt(Dot(value, value));
        return length > 1.0e-8f && std::isfinite(length) ? value * (1.0f / length) : Vec3{};
    };
    const Mat4 world = state.doc.WorldMatrix(objectId);
    const Vec3 rawRight{world.m[0][0], world.m[1][0], world.m[2][0]};
    const Vec3 rawUp{world.m[0][1], world.m[1][1], world.m[2][1]};
    const Vec3 rawBack{world.m[0][2], world.m[1][2], world.m[2][2]};
    // Camera convention: local -Z looks forward, +Y is up. Normalize the
    // Transform columns so object scale only affects the frustum drawing and
    // never stretches the rendered image.
    Vec3 forward = normalize(rawBack * -1.0f);
    if (Dot(forward, forward) < 0.5f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = normalize(rawRight - forward * Dot(rawRight, forward));
    if (Dot(right, right) < 0.5f) {
        right = normalize(Cross(forward, rawUp));
    }
    if (Dot(right, right) < 0.5f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = normalize(Cross(right, forward));
    if (Dot(up, up) < 0.5f) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    const SceneCamera& camera = *object->camera;
    preview.eye = {world.m[0][3], world.m[1][3], world.m[2][3]};
    preview.right = right;
    preview.up = up;
    preview.forward = forward;
    preview.perspective = camera.projection != SceneCameraProjection::Orthographic;
    const float fov =
        std::clamp(finiteOr(camera.fieldOfView, 60.0f), 1.0f, 179.0f);
    preview.tanHalfFov =
        std::max(1.0e-4f, std::tan(fov * 0.5f * kPi / 180.0f));
    preview.orthoSize =
        std::max(finiteOr(camera.orthographicSize, 5.0f), 1.0e-4f);
    preview.nearPlane =
        std::max(finiteOr(camera.nearClipPlane, kSceneNearPlane), 1.0e-4f);
    preview.background = {finiteOr(camera.backgroundColor.x, 0.19215687f),
                          finiteOr(camera.backgroundColor.y, 0.30196078f),
                          finiteOr(camera.backgroundColor.z, 0.47450980f)};
    preview.viewportX = finiteOr(camera.rect.x, 0.0f);
    preview.viewportY = finiteOr(camera.rect.y, 0.0f);
    preview.viewportWidth = finiteOr(camera.rect.width, 1.0f);
    preview.viewportHeight = finiteOr(camera.rect.height, 1.0f);
}

void EditorWorkspace::HandleSceneViewportInput(const UiInput& input) {
    Panel* scenePanel = nullptr;
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::SceneEditor && !hovered->scenePath.empty()) {
            scenePanel = hovered;
        }
    } else if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && !active->scenePath.empty()) {
            scenePanel = active;
        }
    }
    if (scenePanel && !input.keys.empty()) {
        ApplySceneViewKeys(*scenePanel, input);
    }

    if (input.mousePressed) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active) {
            Vec3 dir;
            if (SceneGizmoHit(*panel, mouseX_, mouseY_, dir)) {
                activePanelId_ = panel->id;
                // Clicking the handle that already faces the camera switches
                // to the opposite view, like Blender's orientation gizmo.
                const SceneViewState& view = panel->view;
                const float cp = std::cos(view.pitch);
                const Vec3 viewDir{cp * std::sin(view.yaw), -cp * std::cos(view.yaw),
                                   std::sin(view.pitch)};
                if (Dot(dir, viewDir) > 0.9f) {
                    dir = dir * -1.0f;
                }
                if (std::fabs(dir.x) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.x > 0.0f ? kPi * 0.5f : -kPi * 0.5f,
                                       0.0f);
                } else if (std::fabs(dir.y) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.y > 0.0f ? kPi : 0.0f, 0.0f);
                } else {
                    AnimateSceneViewTo(*panel, 0.0f,
                                       dir.z > 0.0f ? kPi * 0.5f : -kPi * 0.5f);
                }
            }
        }
    }

    if (input.mousePressedMiddle) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            activePanelId_ = panel->id;
            panel->view.animating = false;
            sceneDragPanelId_ = panel->id;
            sceneDragMode_ = input.shift ? SceneDragMode::Pan : SceneDragMode::Orbit;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
        }
    }
    if (sceneDragPanelId_ >= 0) {
        Panel* panel = FindPanel(sceneDragPanelId_);
        if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        } else if (input.mouseDownMiddle) {
            const float dx = mouseX_ - sceneDragLastX_;
            const float dy = mouseY_ - sceneDragLastY_;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
            if (std::fabs(dx) > 0.0001f || std::fabs(dy) > 0.0001f) {
                panel->view.animating = false;
                if (sceneDragMode_ == SceneDragMode::Orbit) {
                    panel->view.yaw -= dx * 0.008f;
                    panel->view.pitch =
                        WrapSceneOrbitPitch(panel->view.pitch + dy * 0.008f);
                } else if (sceneDragMode_ == SceneDragMode::Pan) {
                    const ViewportCamera camera =
                        BuildViewportCamera(panel->view, SceneBodyRect(*panel));
                    const float panScale =
                        panel->view.distance / std::max(camera.focal, 1.0f);
                    panel->view.target = panel->view.target -
                                         camera.right * (dx * panScale) +
                                         camera.up * (dy * panScale);
                }
            }
        } else {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        }
    }

    const bool hasScroll =
        std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f;
    if (hasScroll && sceneDragPanelId_ < 0) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            const double dt = input.time - lastScrollEventTime_;
            lastScrollEventTime_ = input.time;
            // A mouse wheel gives whole vertical lines only (no horizontal
            // component), while a trackpad reports fractional values or a
            // horizontal axis. Windows delivers the two axes of a diagonal
            // touchpad swipe as separate messages, so a trackpad gesture stays
            // active for the following vertical events of the same swipe.
            // Wheel clicks arriving in quick succession keep their own state
            // and therefore never turn into an orbit near the zoom limit.
            const float wheelFraction =
                std::fabs(input.scrollY) - std::floor(std::fabs(input.scrollY));
            const bool trackpadSignal =
                std::fabs(input.scrollX) > 0.0001f || wheelFraction > 0.01f;
            if (trackpadSignal) {
                scrollGestureTrackpad_ = true;
            } else if (dt < 0.0 || dt > 0.08) {
                scrollGestureTrackpad_ = false;
            }
            SceneViewState& view = panel->view;
            view.animating = false;
            // Wheel zoom is anchored to the shaded surface under the pointer.
            // Advancing both the eye and the orbit target toward that point
            // keeps it under the cursor while the view closes in, like
            // Blender's zoom-to-mouse. This also walks a panned orbit pivot
            // back onto the hovered object, so zooming in can never stall with
            // the object merely off-axis while the distance is already tiny.
            const auto zoomTowardPointer = [&](float amount) {
                if (amount <= 0.0f || !view.perspective) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float before = view.distance;
                Vec3 anchor{};
                const bool hasAnchor =
                    PickSceneObject(*panel, mouseX_, mouseY_, &anchor) >= 0;
                if (!hasAnchor || before <= 1.0e-8f) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float cp = std::cos(view.pitch);
                const float sp = std::sin(view.pitch);
                const Vec3 offset{cp * std::sin(view.yaw), -cp * std::cos(view.yaw), sp};
                const Vec3 eyeBefore = view.target + offset * before;
                ZoomSceneViewDistance(view, amount);
                float progress = 1.0f - view.distance / before;
                if (progress < 1.0e-4f) {
                    // Already at the near limit: keep walking the pivot and
                    // eye toward the hovered surface by the nominal step.
                    progress = 1.0f - std::pow(kSceneZoomInStepFactor, amount);
                }
                progress = Clamp01(progress);
                view.target = eyeBefore + (anchor - eyeBefore) * progress - offset * view.distance;
            };
            if (scrollGestureTrackpad_) {
                // Blender trackpad gestures: two-finger drag orbits, Shift
                // + two-finger drag pans and Ctrl + two-finger drag zooms.
                if (input.shift) {
                    const ViewportCamera camera =
                        BuildViewportCamera(view, SceneBodyRect(*panel));
                    const float panScale =
                        view.distance / std::max(camera.focal, 1.0f);
                    const float panPixels = 28.0f;
                    view.target = view.target -
                                  camera.right * (input.scrollX * panPixels * panScale) +
                                  camera.up * (input.scrollY * panPixels * panScale);
                } else if (input.ctrl) {
                    zoomTowardPointer(input.scrollY);
                } else {
                    view.yaw -= input.scrollX * 0.06f;
                    view.pitch = WrapSceneOrbitPitch(view.pitch + input.scrollY * 0.06f);
                }
            } else {
                zoomTowardPointer(input.scrollY);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Blender-style Fly Navigation (Shift+` by default).
//
// While the mode is active the host window hides and captures the pointer and
// feeds relative motion through UiInput::pointerDeltaX/Y. The pointer steers
// the camera's facing direction (yaw / pitch), W / S travel along that facing
// direction, A / D strafe horizontally, E / Q rise and descend along world Z,
// and the wheel changes travel speed. Only the observation camera changes:
// nothing is selected, transformed, or written to the scene document.
// ---------------------------------------------------------------------------

void EditorWorkspace::FinishSceneFlyNavigation(bool keepView) {
    if (!sceneFly_.active) {
        return;
    }
    Panel* panel = FindPanel(sceneFly_.panelId);
    if (panel && panel->type == PanelType::SceneEditor) {
        SceneViewState& view = panel->view;
        view.animating = false;
        if (!keepView) {
            view.yaw = sceneFly_.viewBefore.yaw;
            view.pitch = sceneFly_.viewBefore.pitch;
            view.distance = sceneFly_.viewBefore.distance;
            view.target = sceneFly_.viewBefore.target;
            view.perspective = sceneFly_.viewBefore.perspective;
        }
    }
    sceneFly_ = SceneFlyState{};
}

void EditorWorkspace::CancelSceneFlyNavigation() { FinishSceneFlyNavigation(false); }

bool EditorWorkspace::ConsumeSceneCursorWarp(float* x, float* y) {
    if (!sceneWrapPendingWarp_) {
        return false;
    }
    sceneWrapPendingWarp_ = false;
    if (x != nullptr) {
        *x = sceneWrapPendingX_;
    }
    if (y != nullptr) {
        *y = sceneWrapPendingY_;
    }
    return true;
}

void EditorWorkspace::CancelScenePointerWrap() {
    sceneWrapPanelId_ = -1;
    sceneWrapButtons_ = 0;
    sceneWrapPendingWarp_ = false;
}

void EditorWorkspace::UpdateScenePointerWrap(const UiInput& input) {
    // Retire buttons that are no longer held. Presses captured in this frame
    // are added after this step so an edge-only synthetic input still starts.
    if (sceneWrapButtons_ != 0) {
        int bits = sceneWrapButtons_;
        if (!input.mouseDown) {
            bits &= ~1;
        }
        if (!input.mouseDownRight) {
            bits &= ~2;
        }
        if (!input.mouseDownMiddle) {
            bits &= ~4;
        }
        sceneWrapButtons_ = bits;
    }
    const auto pressPanel = [&](float x, float y) -> int {
        Panel* panel = PanelAt(x, y);
        if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
            !panel->scene.loaded) {
            return -1;
        }
        return SceneBodyRect(*panel).contains(x, y) ? panel->id : -1;
    };
    const auto capture = [&](bool pressed, int bit) {
        if (!pressed) {
            return;
        }
        const int id = pressPanel(mouseX_, mouseY_);
        if (id >= 0) {
            sceneWrapPanelId_ = id;
            sceneWrapButtons_ |= bit;
        }
    };
    capture(input.mousePressed, 1);
    capture(input.mousePressedRight, 2);
    capture(input.mousePressedMiddle, 4);

    int panelId = sceneWrapPanelId_;
    const bool modalActive = transformModal_.active;
    if (modalActive) {
        panelId = transformModal_.panelId;
    }
    if (sceneWrapButtons_ == 0 && !modalActive) {
        sceneWrapPanelId_ = -1;
        sceneWrapPendingWarp_ = false;
        return;
    }
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        CancelScenePointerWrap();
        return;
    }
    const Rect body = SceneBodyRect(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        sceneWrapPendingWarp_ = false;
        return;
    }
    const auto wrapAxis = [](float value, float origin, float extent) {
        const float rel = value - origin;
        if (rel >= 0.0f && rel < extent) {
            return value;
        }
        float wrapped = std::fmod(rel, extent);
        if (wrapped < 0.0f) {
            wrapped += extent;
        }
        return origin + wrapped;
    };
    const float rawX = mouseX_;
    const float rawY = mouseY_;
    const float wrappedX = wrapAxis(rawX, body.x, body.w);
    const float wrappedY = wrapAxis(rawY, body.y, body.h);
    const float shiftX = wrappedX - rawX;
    const float shiftY = wrappedY - rawY;
    if (shiftX == 0.0f && shiftY == 0.0f) {
        sceneWrapPendingWarp_ = false;
        return;
    }
    mouseX_ = wrappedX;
    mouseY_ = wrappedY;
    // Shift every stored drag anchor by the same wrap delta so movement stays
    // continuous instead of jumping by one viewport width / height.
    sceneDragLastX_ += shiftX;
    sceneDragLastY_ += shiftY;
    if (sceneMarquee_.pressed) {
        sceneMarquee_.startX += shiftX;
        sceneMarquee_.startY += shiftY;
        sceneMarquee_.currentX += shiftX;
        sceneMarquee_.currentY += shiftY;
    }
    if (sceneUvBox_.active) {
        sceneUvBox_.startX += shiftX;
        sceneUvBox_.startY += shiftY;
        sceneUvBox_.currentX += shiftX;
        sceneUvBox_.currentY += shiftY;
    }
    if (transformModal_.active) {
        transformModal_.startMouseX += shiftX;
        transformModal_.startMouseY += shiftY;
    }
    sceneWrapPendingX_ = wrappedX;
    sceneWrapPendingY_ = wrappedY;
    sceneWrapPendingWarp_ = true;
}

bool EditorWorkspace::TryStartSceneFlyNavigation(const UiInput& input) {
    if (!MatchesShortcut(input, ShortcutAction::SceneFlyNavigation)) {
        return false;
    }
    // Only start from an idle viewport: never steal the keys from a drag,
    // menu, modal operator or text field.
    if (press_.kind != PressKind::None || draggingPanelId_ >= 0 ||
        draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
        sceneDragPanelId_ >= 0 || activeSplitter_.node != nullptr ||
        activeSceneSplitter_.panelId >= 0 || activeSceneSideSplitter_.panelId >= 0 ||
        activeSceneUvSplitter_.panelId >= 0 ||
        sceneMarquee_.pressed) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        return false;
    }
    if (panel->view.cameraPreview.active) {
        return false;
    }
    if (!SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
        return false;
    }
    panel->view.animating = false;
    CancelScenePointerWrap();
    sceneFly_ = SceneFlyState{};
    sceneFly_.active = true;
    sceneFly_.chordHeld = true;
    sceneFly_.panelId = panel->id;
    sceneFly_.lastTime = input.time;
    sceneFly_.speed = kSceneFlyDefaultSpeed;
    sceneFly_.anchorMouseX = mouseX_;
    sceneFly_.anchorMouseY = mouseY_;
    sceneFly_.viewBefore = panel->view;
    activePanelId_ = panel->id;
    hoverSceneObjectId_ = -1;
    panel->scene.editHover = -1;
    return true;
}

void EditorWorkspace::UpdateSceneFlyNavigation(const UiInput& input) {
    Panel* panel = FindPanel(sceneFly_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        FinishSceneFlyNavigation(false);
        return;
    }

    const KeyBinding binding = Shortcuts().Binding(ShortcutAction::SceneFlyNavigation);
    const int chordKey = binding.Valid() ? binding.key : 0;
    const bool chordDown = MatchesShortcut(input, ShortcutAction::SceneFlyNavigation);
    const bool toggleConfirm = chordDown && !sceneFly_.chordHeld;
    if (chordKey != 0 && !chordDown && !ContainsKey(input, chordKey) &&
        !ContainsHeldKey(input, chordKey)) {
        // The shortcut confirms the view only on a fresh press after release;
        // key auto-repeat while it is still held never toggles the mode.
        sceneFly_.chordHeld = false;
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        CancelSceneFlyNavigation();
        return;
    }
    if (input.mousePressed || toggleConfirm || ContainsKey(input, GLFW_KEY_ENTER) ||
        ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        FinishSceneFlyNavigation(true);
        return;
    }

    SceneViewState& view = panel->view;
    const float dpiScale = std::max(scale_, 0.5f);
    const float lookX = input.pointerDeltaX / dpiScale;
    const float lookY = input.pointerDeltaY / dpiScale;
    // Moving the mouse right turns right (clockwise yaw), moving it down
    // lowers the gaze; the two axes never couple, like a first-person camera.
    // The eye stays fixed while the head turns: changing yaw / pitch in the
    // orbit representation would otherwise circle the eye around the target
    // like a middle-mouse orbit. Re-anchor the target on the same view ray so
    // the camera really rotates in place.
    if (lookX != 0.0f || lookY != 0.0f) {
        const Vec3 eyeBefore = BuildViewportCamera(view, SceneBodyRect(*panel)).eye;
        view.yaw -= lookX * kSceneFlyLookSensitivity;
        view.pitch = std::clamp(view.pitch + lookY * kSceneFlyLookSensitivity,
                                -kSceneFlyMaxPitch, kSceneFlyMaxPitch);
        const float cp = std::cos(view.pitch);
        const Vec3 viewOffset{cp * std::sin(view.yaw), -cp * std::cos(view.yaw),
                              std::sin(view.pitch)};
        view.target = eyeBefore - viewOffset * view.distance;
    }

    if (std::fabs(input.scrollY) > 0.0001f) {
        const float steps = std::clamp(input.scrollY, -10.0f, 10.0f);
        sceneFly_.speed = std::clamp(sceneFly_.speed * std::pow(kSceneFlyWheelFactor, steps),
                                     kSceneFlyMinSpeed, kSceneFlyMaxSpeed);
    }

    float dt = static_cast<float>(input.time - sceneFly_.lastTime);
    sceneFly_.lastTime = input.time;
    if (!(dt > 0.0f)) {
        dt = 0.0f;
    }
    dt = std::min(dt, kSceneFlyMaxStepSeconds);

    auto held = [&](int key) { return ContainsKey(input, key) || ContainsHeldKey(input, key); };
    const float forward = (held(GLFW_KEY_W) ? 1.0f : 0.0f) - (held(GLFW_KEY_S) ? 1.0f : 0.0f);
    const float strafe = (held(GLFW_KEY_D) ? 1.0f : 0.0f) - (held(GLFW_KEY_A) ? 1.0f : 0.0f);
    const float lift = (held(GLFW_KEY_E) ? 1.0f : 0.0f) - (held(GLFW_KEY_Q) ? 1.0f : 0.0f);
    if (dt > 0.0f && (forward != 0.0f || strafe != 0.0f || lift != 0.0f)) {
        const ViewportCamera camera = BuildViewportCamera(view, SceneBodyRect(*panel));
        Vec3 direction = camera.forward * forward + camera.right * strafe +
                         Vec3{0.0f, 0.0f, 1.0f} * lift;
        const float length = std::sqrt(Dot(direction, direction));
        if (length > 1.0e-6f) {
            direction = direction * (1.0f / length);
            float speed = sceneFly_.speed;
            if (input.shift) {
                speed *= kSceneFlyBoost;
            }
            if (input.ctrl) {
                speed *= kSceneFlySlow;
            }
            // The orbit camera looks at target from target + dir * distance.
            // Translating the target translates the eye by the same vector
            // while the facing direction and distance stay untouched.
            view.target = view.target + direction * (speed * dt);
        }
    }
    view.animating = false;
}

// ---------------------------------------------------------------------------
// Blender-style modal transform: G (grab / move), R (rotate) and S (scale).
// The operator starts on the key press, previews live while the mouse moves,
// confirms on LMB / Enter and cancels (restoring the exact starting local
// Transforms) on RMB / Esc. X / Y / Z constrain the operation to a world axis.
// ---------------------------------------------------------------------------

bool EditorWorkspace::TryStartSceneTransformModal(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    SceneTransformMode mode = SceneTransformMode::None;
    if (MatchesShortcut(input, ShortcutAction::SceneGrab)) {
        mode = SceneTransformMode::Grab;
    } else if (MatchesShortcut(input, ShortcutAction::SceneRotate)) {
        mode = SceneTransformMode::Rotate;
    } else if (MatchesShortcut(input, ShortcutAction::SceneScale)) {
        mode = SceneTransformMode::Scale;
    }
    if (mode == SceneTransformMode::None) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    if (panel->view.cameraPreview.active) {
        return false;
    }
    const Rect body = SceneBodyRect(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneDocument& doc = state.doc;
    if (state.materialMode) {
        // Material Mode: G / R / S transforms the UV selection when the
        // pointer is over the docked UV editor. The 3D side still only
        // assigns materials and never moves geometry.
        const Rect uvDock = SceneMaterialUvPanelRect(*panel);
        if (uvDock.w > 0.0f && uvDock.contains(mouseX_, mouseY_)) {
            return StartSceneUvTransformModal(*panel, mode);
        }
        return false;
    }
    if (state.editMode) {
        // Edit Mode G / R / S acts on the selected mesh elements in world
        // space around the bounding-box center of the affected vertices,
        // then stores the result back in the object's local mesh vertices.
        const SceneObject* object = doc.FindObject(state.editObjectId);
        const std::vector<int> vertices = SceneMeshEditAffectedVertices(*panel);
        if (!object || !object->mesh.has_value() || vertices.empty()) {
            return false;
        }
        const Mat4 world = doc.WorldMatrix(object->id);
        Mat4 worldInverse = IdentityMat4();
        if (!InvertMat4(world, worldInverse)) {
            return false;
        }
        auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
            return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                            matrix.m[0][3],
                        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                            matrix.m[1][3],
                        matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                            matrix.m[2][3]};
        };
        // Blender's Bounding Box pivot is the midpoint of the world-space
        // axis-aligned bounds of the selected vertices. This is deliberately
        // not their arithmetic mean: for two adjacent cube faces the mean
        // sits inside the selected corner, while Blender's pivot stays at
        // the centre of the selection's bounds (the world origin for the
        // top + side face pair of a unit cube).
        bool haveBounds = false;
        Vec3 boundsMin{};
        Vec3 boundsMax{};
        for (int index : vertices) {
            const Vec3 point =
                transformPoint(world, object->mesh->vertices[static_cast<size_t>(index)]);
            if (!haveBounds) {
                boundsMin = point;
                boundsMax = point;
                haveBounds = true;
            } else {
                boundsMin = {std::min(boundsMin.x, point.x), std::min(boundsMin.y, point.y),
                             std::min(boundsMin.z, point.z)};
                boundsMax = {std::max(boundsMax.x, point.x), std::max(boundsMax.y, point.y),
                             std::max(boundsMax.z, point.z)};
            }
        }
        const Vec3 pivot = (boundsMin + boundsMax) * 0.5f;
        const ViewportCamera camera = BuildViewportCamera(panel->view, body);
        SceneTransformModalState modal;
        modal.active = true;
        modal.panelId = panel->id;
        modal.target = SceneTransformTarget::MeshVertices;
        modal.mode = mode;
        modal.axis = SceneTransformAxis::None;
        modal.startMouseX = mouseX_;
        modal.startMouseY = mouseY_;
        modal.pivot = pivot;
        modal.cameraRight = camera.right;
        modal.cameraUp = camera.up;
        modal.cameraForward = camera.forward;
        if (camera.perspective) {
            const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
            modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
        } else {
            modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
        }
        modal.dirtyBefore = state.dirty;
        modal.meshObjectId = object->id;
        modal.meshWorld = world;
        modal.meshWorldInverse = worldInverse;
        modal.meshVertexIndices = vertices;
        for (int index : vertices) {
            modal.meshVerticesOriginal.push_back(object->mesh->vertices[static_cast<size_t>(index)]);
        }
        transformModal_ = std::move(modal);
        return true;
    }
    // Transform selected objects; a selected parent already moves its
    // children, so only top-level selected roots are transformed directly.
    std::vector<int> ids;
    for (const SceneObject& object : doc.Objects()) {
        if (state.selected.count(object.id) == 0) {
            continue;
        }
        bool ancestorSelected = false;
        for (int parent = object.parentObjectId; parent != -1;) {
            if (state.selected.count(parent) > 0) {
                ancestorSelected = true;
                break;
            }
            const SceneObject* parentObject = doc.FindObject(parent);
            parent = parentObject ? parentObject->parentObjectId : -1;
        }
        if (!ancestorSelected) {
            ids.push_back(object.id);
        }
    }
    if (ids.empty() && state.activeObject >= 0 && doc.IsObject(state.activeObject)) {
        ids.push_back(state.activeObject);
    }
    if (ids.empty()) {
        return false;
    }
    // S on a selection made up only of area lights scales what the light
    // emits (Rectangle Width / Height, Disc Radius). The object's Transform
    // stays untouched, so moving or rotating the light afterwards still
    // works exactly as before. Other lights, meshes and mixed selections keep
    // the regular Transform scale below.
    bool areaEmitterScale = mode == SceneTransformMode::Scale && !ids.empty();
    if (areaEmitterScale) {
        for (int id : ids) {
            const SceneObject* object = doc.FindObject(id);
            if (!object || !object->light.has_value() ||
                object->light->type != SceneLightType::Area) {
                areaEmitterScale = false;
                break;
            }
        }
    }
    // Pivot: median of the transformed objects' world origins (Blender's
    // default Median Point pivot).
    Vec3 pivot{};
    for (int id : ids) {
        const Mat4 world = doc.WorldMatrix(id);
        pivot = pivot + Vec3{world.m[0][3], world.m[1][3], world.m[2][3]};
    }
    pivot = pivot * (1.0f / static_cast<float>(ids.size()));
    const ViewportCamera camera = BuildViewportCamera(panel->view, body);
    SceneTransformModalState modal;
    modal.active = true;
    modal.panelId = panel->id;
    modal.target = areaEmitterScale ? SceneTransformTarget::AreaLightEmitter
                                    : SceneTransformTarget::Objects;
    modal.mode = mode;
    modal.axis = SceneTransformAxis::None;
    modal.startMouseX = mouseX_;
    modal.startMouseY = mouseY_;
    modal.pivot = pivot;
    modal.cameraRight = camera.right;
    modal.cameraUp = camera.up;
    modal.cameraForward = camera.forward;
    if (camera.perspective) {
        const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
        modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
    } else {
        modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
    }
    modal.dirtyBefore = state.dirty;
    for (int id : ids) {
        const SceneObject* object = doc.FindObject(id);
        if (!object) {
            continue;
        }
        modal.objectIds.push_back(id);
        modal.originals.push_back(object->transform);
        if (areaEmitterScale && object->light.has_value()) {
            modal.lightOriginals.push_back(*object->light);
        }
    }
    if (modal.objectIds.empty()) {
        return false;
    }
    transformModal_ = std::move(modal);
    return true;
}

void EditorWorkspace::ApplySceneTransformModalDelta(const Vec3& delta, float angle, float factor,
                                                    bool identityDelta) {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        transformModal_ = SceneTransformModalState{};
        return;
    }
    SceneUiState& state = panel->scene;
    SceneDocument& doc = state.doc;
    const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                ? Vec3{1.0f, 0.0f, 0.0f}
                                : (transformModal_.axis == SceneTransformAxis::Y
                                       ? Vec3{0.0f, 1.0f, 0.0f}
                                       : (transformModal_.axis == SceneTransformAxis::Z
                                              ? Vec3{0.0f, 0.0f, 1.0f}
                                              : Vec3{}));
    Mat4 deltaMatrix = IdentityMat4();
    Vec3 appliedDelta{};
    float appliedAngle = 0.0f;
    float appliedFactor = 1.0f;
    if (transformModal_.mode == SceneTransformMode::Grab ||
        transformModal_.mode == SceneTransformMode::Extrude) {
        appliedDelta = delta;
        appliedAngle = 0.0f;
        appliedFactor = 1.0f;
        identityDelta = Dot(delta, delta) < 1.0e-16f;
        deltaMatrix = TranslationMat4(delta);
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        const Vec3 axisWorld = transformModal_.axis == SceneTransformAxis::None
                                   ? transformModal_.cameraForward
                                   : axisVector;
        appliedAngle = angle;
        appliedDelta = {};
        appliedFactor = 1.0f;
        identityDelta = std::fabs(angle) < 1.0e-9f;
        const Mat4 rotation = RotationAxisAngleMat4(axisWorld, angle);
        deltaMatrix = MultiplyMat4(
            TranslationMat4(transformModal_.pivot),
            MultiplyMat4(rotation, TranslationMat4(transformModal_.pivot * -1.0f)));
    } else {
        appliedDelta = {};
        appliedAngle = 0.0f;
        appliedFactor = factor;
        identityDelta = std::fabs(factor - 1.0f) < 1.0e-9f;
        if (transformModal_.target == SceneTransformTarget::AreaLightEmitter) {
            // Emitter dimensions must stay positive like the Light Inspector
            // fields. The mouse path already clamps to the same minimum;
            // numeric input such as "0" or a negative value is clamped too.
            appliedFactor = std::isfinite(factor) ? std::max(factor, 0.001f) : 1.0f;
            identityDelta = std::fabs(appliedFactor - 1.0f) < 1.0e-9f;
        }
        Vec3 scale{1.0f, 1.0f, 1.0f};
        if (transformModal_.axis == SceneTransformAxis::None) {
            scale = {factor, factor, factor};
        } else if (transformModal_.axis == SceneTransformAxis::X) {
            scale.x = factor;
        } else if (transformModal_.axis == SceneTransformAxis::Y) {
            scale.y = factor;
        } else {
            scale.z = factor;
        }
        deltaMatrix = MultiplyMat4(
            TranslationMat4(transformModal_.pivot),
            MultiplyMat4(ScaleMat4(scale), TranslationMat4(transformModal_.pivot * -1.0f)));
    }
    transformModal_.lastDelta = appliedDelta;
    transformModal_.lastAngle = appliedAngle;
    transformModal_.lastFactor = appliedFactor;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        SceneObject* object = doc.FindObject(transformModal_.meshObjectId);
        bool changed = false;
        if (object && object->mesh.has_value()) {
            SceneMesh& mesh = *object->mesh;
            const Vec2 pivot = transformModal_.uvPivot;
            for (size_t i = 0; i < transformModal_.uvCorners.size(); ++i) {
                const int face = transformModal_.uvCorners[i].first;
                const int corner = transformModal_.uvCorners[i].second;
                if (face < 0 || corner < 0 ||
                    static_cast<size_t>(face) >= mesh.polygonUVs.size() ||
                    static_cast<size_t>(corner) >=
                        mesh.polygonUVs[static_cast<size_t>(face)].size() ||
                    i >= transformModal_.uvOriginals.size()) {
                    continue;
                }
                const Vec2 original = transformModal_.uvOriginals[i];
                Vec2 next = original;
                if (!identityDelta) {
                    if (transformModal_.mode == SceneTransformMode::Grab) {
                        next = {original.x + appliedDelta.x, original.y + appliedDelta.y};
                    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
                        const float c = std::cos(appliedAngle);
                        const float s = std::sin(appliedAngle);
                        const float x = original.x - pivot.x;
                        const float y = original.y - pivot.y;
                        next = {pivot.x + x * c - y * s, pivot.y + x * s + y * c};
                    } else {
                        const float sx = (transformModal_.axis == SceneTransformAxis::None ||
                                          transformModal_.axis == SceneTransformAxis::X)
                                             ? appliedFactor
                                             : 1.0f;
                        const float sy = (transformModal_.axis == SceneTransformAxis::None ||
                                          transformModal_.axis == SceneTransformAxis::Y)
                                             ? appliedFactor
                                             : 1.0f;
                        next = {pivot.x + (original.x - pivot.x) * sx,
                                pivot.y + (original.y - pivot.y) * sy};
                    }
                    if (!std::isfinite(next.x) || !std::isfinite(next.y)) {
                        next = original;
                    }
                }
                mesh.polygonUVs[static_cast<size_t>(face)][static_cast<size_t>(corner)] = next;
                if (std::fabs(next.x - original.x) > 1.0e-6f ||
                    std::fabs(next.y - original.y) > 1.0e-6f) {
                    changed = true;
                }
            }
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::MeshVertices) {
        SceneObject* object = doc.FindObject(transformModal_.meshObjectId);
        bool changed = false;
        if (object && object->mesh.has_value()) {
            auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
                return Vec3{
                    matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
            };
            for (size_t i = 0; i < transformModal_.meshVertexIndices.size(); ++i) {
                const int index = transformModal_.meshVertexIndices[i];
                if (index < 0 ||
                    static_cast<size_t>(index) >= object->mesh->vertices.size()) {
                    continue;
                }
                const Vec3& original = transformModal_.meshVerticesOriginal[i];
                Vec3 next = original;
                if (!identityDelta) {
                    const Vec3 worldOriginal =
                        transformPoint(transformModal_.meshWorld, original);
                    const Vec3 worldNext = transformPoint(deltaMatrix, worldOriginal);
                    next = transformPoint(transformModal_.meshWorldInverse, worldNext);
                    if (!std::isfinite(next.x) || !std::isfinite(next.y) ||
                        !std::isfinite(next.z)) {
                        next = original;
                    }
                }
                object->mesh->vertices[static_cast<size_t>(index)] = next;
                if (std::fabs(next.x - original.x) > 1.0e-6f ||
                    std::fabs(next.y - original.y) > 1.0e-6f ||
                    std::fabs(next.z - original.z) > 1.0e-6f) {
                    changed = true;
                }
            }
        }
        // Extrude already changed the topology when it started, so even a
        // zero distance confirmation is a real, undoable edit.
        transformModal_.changed = changed || transformModal_.mode == SceneTransformMode::Extrude;
        const bool dirty = transformModal_.dirtyBefore || transformModal_.changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::AreaLightEmitter) {
        bool changed = false;
        const size_t count =
            std::min(transformModal_.objectIds.size(), transformModal_.lightOriginals.size());
        for (size_t i = 0; i < count; ++i) {
            SceneObject* object = doc.FindObject(transformModal_.objectIds[i]);
            if (!object || !object->light.has_value()) {
                continue;
            }
            const SceneLight& original = transformModal_.lightOriginals[i];
            SceneLight next = original;
            if (!identityDelta && transformModal_.mode == SceneTransformMode::Scale) {
                // The emitter lies in local XY: X / Y constrain a Rectangle's
                // Width / Height. A Disc has one Radius, so either in-plane
                // axis scales it uniformly. Z adds no thickness and is a
                // no-op, just like scaling an infinitely thin surface along
                // its normal.
                auto scaled = [&](float value) {
                    const float result = value * appliedFactor;
                    return std::isfinite(result) && result > 0.0f ? result : value;
                };
                if (original.areaShape == SceneAreaLightShape::Rectangle) {
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::X) {
                        next.areaWidth = scaled(original.areaWidth);
                    }
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::Y) {
                        next.areaHeight = scaled(original.areaHeight);
                    }
                } else if (transformModal_.axis != SceneTransformAxis::Z) {
                    next.areaRadius = scaled(original.areaRadius);
                }
            }
            *object->light = next;
            if (!SameSceneAreaLightDimensions(next, original)) {
                changed = true;
            }
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    bool changed = false;
    for (size_t i = 0; i < transformModal_.objectIds.size(); ++i) {
        SceneObject* object = doc.FindObject(transformModal_.objectIds[i]);
        if (!object) {
            continue;
        }
        const SceneTransform& original = transformModal_.originals[i];
        if (identityDelta) {
            object->transform = original;
            continue;
        }
        SceneTransform next;
        if (transformModal_.mode == SceneTransformMode::Grab &&
            object->parentObjectId < 0) {
            // Root objects translate directly in world space.
            next = original;
            next.position = original.position + appliedDelta;
        } else {
            // world = parentWorld * parentInverse * local. The object's world
            // transform is moved by deltaMatrix around the pivot; convert that
            // back into a local Transform. Parents are not transformed
            // themselves here (selected ancestors are excluded above), so the
            // basis between local and world stays constant during the drag.
            Mat4 basis = IdentityMat4();
            if (object->parentObjectId >= 0 && doc.IsObject(object->parentObjectId)) {
                basis = MultiplyMat4(doc.WorldMatrix(object->parentObjectId),
                                     object->parentInverse);
            }
            Mat4 basisInverse = IdentityMat4();
            if (!InvertMat4(basis, basisInverse)) {
                basisInverse = IdentityMat4();
            }
            const Mat4 local = SceneLocalMatrix(original);
            const Mat4 localNext = MultiplyMat4(
                MultiplyMat4(MultiplyMat4(basisInverse, deltaMatrix), basis), local);
            next = DecomposeSceneMatrix(localNext);
            const auto finite = [](float v) { return std::isfinite(v); };
            if (!finite(next.position.x) || !finite(next.position.y) ||
                !finite(next.position.z) || !finite(next.rotation.x) ||
                !finite(next.rotation.y) || !finite(next.rotation.z) ||
                !finite(next.scale.x) || !finite(next.scale.y) || !finite(next.scale.z)) {
                next = original;
            }
        }
        object->transform = next;
        if (!SameSceneTransform(next, original)) {
            changed = true;
        }
    }
    transformModal_.changed = changed;
    const bool dirty = transformModal_.dirtyBefore || changed;
    if (state.dirty != dirty) {
        state.dirty = dirty;
        RefreshSceneTitle(*panel);
    }
}

void EditorWorkspace::ApplySceneTransformModalAt(float mouseX, float mouseY) {
    if (!transformModal_.active) {
        return;
    }
    const float dx = mouseX - transformModal_.startMouseX;
    const float dy = mouseY - transformModal_.startMouseY;
    const float units = transformModal_.unitsPerPixel;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        Panel* panel = FindPanel(transformModal_.panelId);
        if (!panel || panel->type != PanelType::SceneEditor) {
            return;
        }
        const Rect canvas = SceneMaterialUvCanvasRect(*panel);
        // Screen travel maps through the current UV zoom so grabbed UV
        // vertices stay under the pointer at every zoom / pan position.
        const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, panel->uvView);
        const float du = dx / pixelsPerUnit;
        const float dv = -dy / pixelsPerUnit;
        if (transformModal_.mode == SceneTransformMode::Grab) {
            Vec2 delta{du, dv};
            if (transformModal_.axis == SceneTransformAxis::X) {
                delta.y = 0.0f; // X locks to the horizontal U axis.
            } else if (transformModal_.axis == SceneTransformAxis::Y) {
                delta.x = 0.0f; // Y locks to the vertical V axis.
            } else if (transformModal_.axis == SceneTransformAxis::Z) {
                delta = {};
            }
            ApplySceneTransformModalDelta({delta.x, delta.y, 0.0f}, 0.0f, 1.0f,
                                          std::fabs(delta.x) < 1.0e-9f &&
                                              std::fabs(delta.y) < 1.0e-9f);
        } else if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float angle = dx * (kPi / 360.0f);
            ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
        } else {
            const float factor = std::max(0.001f, 1.0f + dx * 0.01f);
            ApplySceneTransformModalDelta({}, 0.0f, factor, std::fabs(factor - 1.0f) < 1.0e-9f);
        }
        return;
    }
    Vec3 delta{};
    float angle = 0.0f;
    float factor = 1.0f;
    if (transformModal_.mode == SceneTransformMode::Extrude) {
        // Extrude moves the new region along its averaged normal. Moving the
        // mouse along that direction on screen pushes the region outward;
        // typing a number or locking X / Y / Z uses the same direction vector.
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const float sx = Dot(direction, transformModal_.cameraRight) / std::max(units, 1.0e-8f);
        const float sy = -Dot(direction, transformModal_.cameraUp) / std::max(units, 1.0e-8f);
        const float lengthSq = sx * sx + sy * sy;
        float distance = 0.0f;
        if (lengthSq > 1.0e-6f) {
            distance = (dx * sx + dy * sy) / lengthSq;
        } else {
            // The extrude direction points straight at or away from the
            // camera. Fall back to vertical mouse travel so dragging up still
            // extrudes positively.
            distance = -dy * units;
        }
        delta = direction * distance;
        ApplySceneTransformModalDelta(delta, 0.0f, 1.0f, Dot(delta, delta) < 1.0e-16f);
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        if (transformModal_.axis == SceneTransformAxis::None) {
            // Translation parallel to the view plane through the pivot.
            delta = transformModal_.cameraRight * (dx * units) +
                    transformModal_.cameraUp * (-dy * units);
        } else {
            const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                        ? Vec3{1.0f, 0.0f, 0.0f}
                                        : (transformModal_.axis == SceneTransformAxis::Y
                                               ? Vec3{0.0f, 1.0f, 0.0f}
                                               : Vec3{0.0f, 0.0f, 1.0f});
            // Project the world axis onto the screen and move along it so the
            // pivot follows the mouse as closely as possible.
            const float sx =
                Dot(axisVector, transformModal_.cameraRight) / std::max(units, 1.0e-8f);
            const float sy =
                -Dot(axisVector, transformModal_.cameraUp) / std::max(units, 1.0e-8f);
            const float lengthSq = sx * sx + sy * sy;
            float t = 0.0f;
            if (lengthSq > 1.0e-6f) {
                t = (dx * sx + dy * sy) / lengthSq;
            } else {
                // The axis points straight at the camera: fall back to
                // horizontal mouse movement.
                t = dx * units;
            }
            delta = axisVector * t;
        }
        ApplySceneTransformModalDelta(delta, 0.0f, 1.0f, Dot(delta, delta) < 1.0e-16f);
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        angle = dx * (kPi / 360.0f); // 0.5 degree per horizontal pixel
        ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
    } else {
        factor = std::max(0.001f, 1.0f + dx * 0.01f);
        ApplySceneTransformModalDelta({}, 0.0f, factor, std::fabs(factor - 1.0f) < 1.0e-9f);
    }
}

void EditorWorkspace::ApplySceneTransformModalNumeric() {
    if (!transformModal_.active) {
        return;
    }
    // Parse the typed increment. Incomplete input such as "-" or "." counts
    // as zero until more characters arrive.
    double parsed = 0.0;
    const std::string& text = transformModal_.numericText;
    if (!text.empty()) {
        char* end = nullptr;
        const double candidate = std::strtod(text.c_str(), &end);
        if (end != text.c_str() && end && *end == '\0' && std::isfinite(candidate)) {
            parsed = candidate;
        }
    }
    float value = static_cast<float>(parsed);
    if (!std::isfinite(value)) {
        value = 0.0f;
    }
    Vec3 delta{};
    float angle = 0.0f;
    float factor = 1.0f;
    bool identityDelta = true;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        if (transformModal_.mode == SceneTransformMode::Grab) {
            // Typing a number after G uses U unless Y (V) was pressed,
            // mirroring the 3D view's default numeric X increment.
            Vec2 delta{};
            if (transformModal_.axis == SceneTransformAxis::None ||
                transformModal_.axis == SceneTransformAxis::X) {
                delta.x = value;
            } else if (transformModal_.axis == SceneTransformAxis::Y) {
                delta.y = value;
            }
            ApplySceneTransformModalDelta({delta.x, delta.y, 0.0f}, 0.0f, 1.0f,
                                          std::fabs(delta.x) < 1.0e-9f &&
                                              std::fabs(delta.y) < 1.0e-9f);
        } else if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float angle = value * kPi / 180.0f;
            ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
        } else {
            ApplySceneTransformModalDelta({}, 0.0f, value, std::fabs(value - 1.0f) < 1.0e-9f);
        }
        return;
    }
    if (transformModal_.mode == SceneTransformMode::Extrude) {
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        delta = direction * value;
        identityDelta = Dot(delta, delta) < 1.0e-16f;
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        if (transformModal_.axis == SceneTransformAxis::None) {
            // A bare numeric grab moves along all three world axes. Press X,
            // Y or Z explicitly to constrain the typed increment to one axis.
            delta = {value, value, value};
        } else {
            const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                        ? Vec3{1.0f, 0.0f, 0.0f}
                                        : (transformModal_.axis == SceneTransformAxis::Y
                                               ? Vec3{0.0f, 1.0f, 0.0f}
                                               : Vec3{0.0f, 0.0f, 1.0f});
            delta = axisVector * value;
        }
        identityDelta = Dot(delta, delta) < 1.0e-16f;
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        // Typed rotation values are degrees around the active axis (view axis
        // when no X / Y / Z constraint is active).
        angle = value * kPi / 180.0f;
        identityDelta = std::fabs(angle) < 1.0e-9f;
    } else {
        factor = value;
        identityDelta = std::fabs(factor - 1.0f) < 1.0e-9f;
    }
    ApplySceneTransformModalDelta(delta, angle, factor, identityDelta);
}

void EditorWorkspace::ConfirmSceneTransformModal() {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    const bool changed = transformModal_.changed;
    const SceneTransformMode mode = transformModal_.mode;
    const size_t objectCount = transformModal_.objectIds.size();
    const bool meshTarget = transformModal_.target == SceneTransformTarget::MeshVertices;
    const bool uvTarget = transformModal_.target == SceneTransformTarget::UvElements;
    const bool areaLightTarget =
        transformModal_.target == SceneTransformTarget::AreaLightEmitter;
    const size_t vertexCount = transformModal_.meshVertexIndices.size();
    const std::string extrudeLabel = transformModal_.extrudeLabel;
    transformModal_ = SceneTransformModalState{};
    if (panel && changed) {
        MarkSceneDirty(*panel);
        std::string historyLabel;
        if (mode == SceneTransformMode::Extrude && !extrudeLabel.empty()) {
            historyLabel = extrudeLabel;
        } else if (uvTarget) {
            historyLabel = mode == SceneTransformMode::Grab
                               ? "移动 UV"
                               : (mode == SceneTransformMode::Rotate ? "旋转 UV" : "缩放 UV");
        } else if (areaLightTarget) {
            historyLabel = objectCount > 1 ? "缩放 " + std::to_string(objectCount) + " 个区域光"
                                           : "缩放发光区域";
        } else if (meshTarget) {
            historyLabel = mode == SceneTransformMode::Grab
                               ? "移动顶点"
                               : (mode == SceneTransformMode::Rotate ? "旋转顶点" : "缩放顶点");
            if (vertexCount > 1) {
                historyLabel = (mode == SceneTransformMode::Grab
                                    ? "移动 "
                                    : (mode == SceneTransformMode::Rotate ? "旋转 " : "缩放 ")) +
                               std::to_string(vertexCount) + " 个顶点";
            }
        } else {
            historyLabel = mode == SceneTransformMode::Grab
                               ? "移动"
                               : (mode == SceneTransformMode::Rotate ? "旋转" : "缩放");
            if (objectCount > 1) {
                historyLabel += " " + std::to_string(objectCount) + " 个物体";
            } else {
                historyLabel += "物体";
            }
        }
        CommitSceneHistory(*panel, historyLabel);
    }
}

void EditorWorkspace::CancelSceneTransformModal() {
    if (!transformModal_.active) {
        return;
    }
    if (Panel* panel = FindPanel(transformModal_.panelId)) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            SceneUiState& state = panel->scene;
            for (size_t i = 0; i < transformModal_.objectIds.size(); ++i) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.objectIds[i])) {
                    object->transform = transformModal_.originals[i];
                    if (i < transformModal_.lightOriginals.size()) {
                        // Area-light S leaves the Transform alone and edits
                        // the Light component, so restore its exact emitter
                        // dimensions here.
                        object->light = transformModal_.lightOriginals[i];
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::UvElements) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.meshObjectId)) {
                    if (object->mesh.has_value()) {
                        SceneMesh& mesh = *object->mesh;
                        for (size_t i = 0; i < transformModal_.uvCorners.size(); ++i) {
                            const int face = transformModal_.uvCorners[i].first;
                            const int corner = transformModal_.uvCorners[i].second;
                            if (face >= 0 && corner >= 0 &&
                                static_cast<size_t>(face) < mesh.polygonUVs.size() &&
                                static_cast<size_t>(corner) <
                                    mesh.polygonUVs[static_cast<size_t>(face)].size() &&
                                i < transformModal_.uvOriginals.size()) {
                                mesh.polygonUVs[static_cast<size_t>(face)]
                                               [static_cast<size_t>(corner)] =
                                    transformModal_.uvOriginals[i];
                            }
                        }
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::MeshVertices) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.meshObjectId)) {
                    if (transformModal_.mode == SceneTransformMode::Extrude) {
                        // Undo the topology itself: vertices, faces, wire
                        // edges, renderer ownership and the element selection
                        // all return to their exact pre-extrude state.
                        if (object->mesh.has_value()) {
                            *object->mesh = transformModal_.extrudeOriginalMesh;
                            object->meshRenderers = transformModal_.extrudeOriginalRenderers;
                        }
                        state.editSelected = transformModal_.extrudeOriginalSelection;
                        state.editHover = transformModal_.extrudeOriginalHover;
                    } else if (object->mesh.has_value()) {
                        for (size_t i = 0; i < transformModal_.meshVertexIndices.size(); ++i) {
                            const int index = transformModal_.meshVertexIndices[i];
                            if (index >= 0 &&
                                static_cast<size_t>(index) < object->mesh->vertices.size()) {
                                object->mesh->vertices[static_cast<size_t>(index)] =
                                    transformModal_.meshVerticesOriginal[i];
                            }
                        }
                    }
                }
            }
            if (state.dirty != transformModal_.dirtyBefore) {
                state.dirty = transformModal_.dirtyBefore;
                RefreshSceneTitle(*panel);
            }
        }
    }
    transformModal_ = SceneTransformModalState{};
}

void EditorWorkspace::UpdateSceneTransformModal(const UiInput& input) {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        transformModal_ = SceneTransformModalState{};
        return;
    }
    if (input.mousePressedRight || ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelSceneTransformModal();
        return;
    }
    const bool confirm = input.mousePressed || ContainsKey(input, GLFW_KEY_ENTER) ||
                         ContainsKey(input, GLFW_KEY_KP_ENTER);
    if (MatchesShortcut(input, ShortcutAction::SceneAxisX)) {
        transformModal_.axis = SceneTransformAxis::X;
    } else if (MatchesShortcut(input, ShortcutAction::SceneAxisY)) {
        transformModal_.axis = SceneTransformAxis::Y;
    } else if (MatchesShortcut(input, ShortcutAction::SceneAxisZ)) {
        transformModal_.axis = SceneTransformAxis::Z;
    }
    if (!input.ctrl && !input.alt) {
        constexpr size_t kMaxNumericChars = 24;
        std::string& text = transformModal_.numericText;
        size_t& cursor = transformModal_.numericCursor;
        const auto minimumCursor = [&]() {
            return !text.empty() && text.front() == '-' ? size_t{1} : size_t{0};
        };
        const auto clampCursor = [&]() {
            if (text.empty()) {
                cursor = 0;
                return;
            }
            cursor = std::clamp(cursor, minimumCursor(), text.size());
        };
        // Escape already cancelled above; Enter confirms after applying.
        // Arrow keys move the insertion bar, Home / End jump to its ends and
        // Backspace removes the character immediately before the bar.
        for (int key : input.keys) {
            if (key == GLFW_KEY_LEFT) {
                if (cursor > minimumCursor()) {
                    --cursor;
                }
            } else if (key == GLFW_KEY_RIGHT) {
                if (cursor < text.size()) {
                    ++cursor;
                }
            } else if (key == GLFW_KEY_HOME) {
                cursor = minimumCursor();
            } else if (key == GLFW_KEY_END) {
                cursor = text.size();
            } else if (key == GLFW_KEY_BACKSPACE && cursor > 0) {
                text.erase(cursor - 1, 1);
                --cursor;
            }
        }
        clampCursor();
        // Blender-style numeric input: digits and a decimal point are inserted
        // at the bar; '-' toggles the sign of the whole value. The text stays
        // editable until the transform is confirmed or cancelled.
        const auto insertNumericChar = [&](char c) {
            if (c >= '0' && c <= '9') {
                if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin() + static_cast<std::ptrdiff_t>(cursor), c);
                    ++cursor;
                }
            } else if (c == '.' || c == ',') {
                if (text.find('.') != std::string::npos) {
                    return;
                }
                if (text.empty()) {
                    text = "0.";
                    cursor = text.size();
                    return;
                }
                // Keep a leading minus attached to the number when the bar is
                // right after it. A decimal typed at the very start of an
                // unsigned number inserts the conventional "0." prefix.
                const bool afterSign = cursor == minimumCursor() && text.front() == '-';
                const bool atStart = cursor == 0;
                if (afterSign || atStart) {
                    if (text.size() + 2 > kMaxNumericChars) {
                        return;
                    }
                    const size_t insertAt = afterSign ? 1 : 0;
                    text.insert(insertAt, "0.");
                    cursor = insertAt + 2;
                } else if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin() + static_cast<std::ptrdiff_t>(cursor), '.');
                    ++cursor;
                }
            } else if (c == '-') {
                if (!text.empty() && text.front() == '-') {
                    text.erase(text.begin());
                    if (cursor > 0) {
                        --cursor;
                    }
                } else if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin(), '-');
                    ++cursor;
                }
            }
            clampCursor();
        };
        if (!input.chars.empty()) {
            // Real keyboards deliver printable characters through GLFW's
            // character callback and key codes through its key callback in the
            // same frame. Prefer the characters so a key is never added twice.
            for (uint32_t codepoint : input.chars) {
                if (codepoint == '\b') {
                    if (cursor > 0) {
                        text.erase(cursor - 1, 1);
                        --cursor;
                    }
                    continue;
                }
                if (codepoint > 0x7F) {
                    continue;
                }
                const char c = static_cast<char>(codepoint);
                if ((c >= '0' && c <= '9') || c == '.' || c == ',' || c == '-') {
                    insertNumericChar(c);
                }
            }
        } else {
            // Automation and synthetic input sometimes provide key codes only.
            for (int key : input.keys) {
                char c = '\0';
                if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
                    c = static_cast<char>('0' + (key - GLFW_KEY_0));
                } else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
                    c = static_cast<char>('0' + (key - GLFW_KEY_KP_0));
                } else if (key == GLFW_KEY_PERIOD || key == GLFW_KEY_KP_DECIMAL) {
                    c = '.';
                } else if (key == GLFW_KEY_MINUS || key == GLFW_KEY_KP_SUBTRACT) {
                    c = '-';
                }
                if (c != '\0') {
                    insertNumericChar(c);
                }
            }
        }
        clampCursor();
    }
    if (!transformModal_.numericText.empty()) {
        ApplySceneTransformModalNumeric();
    } else {
        ApplySceneTransformModalAt(input.mouseX, input.mouseY);
    }
    if (confirm) {
        ConfirmSceneTransformModal();
    }
}

void EditorWorkspace::DrawSceneTransformHud(DrawList& drawList, const Panel& panel) {
    if (!transformModal_.active || transformModal_.panelId != panel.id) {
        return;
    }
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        // UV editor modal transform HUD: 2D guides / pivot live inside the UV
        // canvas instead of the 3D viewport.
        const Rect dock = SceneMaterialUvPanelRect(panel);
        const Rect canvas = SceneMaterialUvCanvasRect(panel);
        if (dock.w <= 1.0f || canvas.w <= 1.0f) {
            return;
        }
        drawList.SetScissor(dock);
        const bool numericInput = !transformModal_.numericText.empty();
        const bool grab = transformModal_.mode == SceneTransformMode::Grab;
        const bool rotate = transformModal_.mode == SceneTransformMode::Rotate;
        SceneTransformAxis guideAxis = transformModal_.axis;
        if (numericInput && grab && guideAxis == SceneTransformAxis::None) {
            guideAxis = SceneTransformAxis::X;
        }
        Vec2 pivot = transformModal_.uvPivot;
        if (grab) {
            pivot.x += transformModal_.lastDelta.x;
            pivot.y += transformModal_.lastDelta.y;
        }
        const Vec2 pivotScreen = UvEditorToCanvas(canvas, panel.uvView, pivot);
        if (grab) {
            if (guideAxis == SceneTransformAxis::X) {
                drawList.AddLine({canvas.x, pivotScreen.y}, {canvas.right(), pivotScreen.y},
                                 std::max(1.5f, S(1.8f)), Color{0xF5, 0xC5, 0x5A, 220});
            } else if (guideAxis == SceneTransformAxis::Y) {
                drawList.AddLine({pivotScreen.x, canvas.y}, {pivotScreen.x, canvas.bottom()},
                                 std::max(1.5f, S(1.8f)), Color{0x7A, 0xD7, 0xA6, 220});
            }
        } else if (rotate) {
            drawList.AddRing(pivotScreen, S(30.0f), std::max(1.0f, S(1.3f)),
                             WithAlpha(theme_.accent, 210), 40);
            const float c = std::cos(transformModal_.lastAngle);
            const float s = std::sin(transformModal_.lastAngle);
            const Vec2 start{pivotScreen.x + S(30.0f), pivotScreen.y};
            const Vec2 end{pivotScreen.x + c * S(30.0f),
                           pivotScreen.y - s * S(30.0f)};
            drawList.AddLine(pivotScreen, start, std::max(1.0f, S(1.2f)),
                             WithAlpha(theme_.accent, 140));
            drawList.AddLine(pivotScreen, end, std::max(1.8f, S(2.0f)),
                             Color{0xFF, 0xB2, 0x5C, 250});
        } else {
            const float factor = transformModal_.lastFactor;
            const float sx = (guideAxis == SceneTransformAxis::Y) ? 1.0f : factor;
            const float sy = (guideAxis == SceneTransformAxis::X) ? 1.0f : factor;
            const float rw = S(30.0f) * std::clamp(sx, 0.05f, 8.0f);
            const float rh = S(30.0f) * std::clamp(sy, 0.05f, 8.0f);
            const Rect guide{pivotScreen.x - rw, pivotScreen.y - rh, rw * 2.0f, rh * 2.0f};
            drawList.AddRoundedRectOutline(guide, S(3.0f), std::max(1.2f, S(1.5f)),
                                           Color{0xFF, 0xB2, 0x5C, 235});
        }
        drawList.AddCircle(pivotScreen, S(4.5f), Color{255, 255, 255, 240}, 24);
        drawList.AddRing(pivotScreen, S(7.5f), S(5.5f), WithAlpha(theme_.accent, 240), 24);
        const std::string title =
            std::string(grab ? "移动 UV" : (rotate ? "旋转 UV" : "缩放 UV")) + " (" +
            Shortcuts().Display(grab ? ShortcutAction::SceneGrab
                                     : (rotate ? ShortcutAction::SceneRotate
                                               : ShortcutAction::SceneScale)) +
            ")";
        char buffer[256]{};
        const char* axisName = guideAxis == SceneTransformAxis::X
                                   ? "U"
                                   : (guideAxis == SceneTransformAxis::Y ? "V" : "自由");
        if (grab) {
            std::snprintf(buffer, sizeof(buffer), "%s   轴: %s   \xCE\x94U %.3f  \xCE\x94V %.3f",
                          title.c_str(), axisName, static_cast<double>(transformModal_.lastDelta.x),
                          static_cast<double>(transformModal_.lastDelta.y));
        } else if (rotate) {
            std::snprintf(buffer, sizeof(buffer), "%s   %.1f\xC2\xB0", title.c_str(),
                          static_cast<double>(transformModal_.lastAngle * 180.0f / kPi));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s   轴: %s   倍率 %.3f", title.c_str(),
                          axisName, static_cast<double>(transformModal_.lastFactor));
        }
        std::string status = buffer;
        if (numericInput) {
            status += "   输入: " + SceneTransformModalNumericField();
        }
        const std::string hint =
            "Enter/LMB 确认 · Esc/RMB 取消 · X=U / Y=V 约束轴 · 数字键输入增量";
        const int titlePx = Px(11.5f);
        const int hintPx = Px(10.0f);
        const Rect info{dock.x + S(10.0f), canvas.bottom() - S(56.0f), dock.w - S(20.0f),
                        S(48.0f)};
        drawList.AddRoundedRect(info, S(7.0f), Color{0x10, 0x18, 0x26, 238});
        drawList.AddRoundedRectOutline(info, S(7.0f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.accent, 220));
        const Rect statusRect{info.x + S(10.0f), info.y + S(5.0f), info.w - S(20.0f), S(18.0f)};
        const Rect hintRect{info.x + S(10.0f), info.y + S(25.0f), info.w - S(20.0f), S(16.0f)};
        drawList.AddTextEllipsized(fonts_, statusRect.x, BaselineInRect(statusRect, kFaceBold, titlePx),
                                   status, kFaceBold, titlePx, Color{0xF4, 0xF7, 0xFB, 255},
                                   statusRect.w);
        drawList.AddTextEllipsized(fonts_, hintRect.x, BaselineInRect(hintRect, kFaceRegular, hintPx),
                                   hint, kFaceRegular, hintPx, Color{0xBF, 0xCE, 0xE0, 255},
                                   hintRect.w);
        drawList.SetScissor(SceneMeshViewportBody(panel));
        return;
    }
    const Rect body = SceneBodyRect(panel);
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const bool numericInput = !transformModal_.numericText.empty();
    const bool extrude = transformModal_.mode == SceneTransformMode::Extrude;
    // A typed Grab without an explicit axis moves along X, Y and Z together:
    // keep the guide off and show XYZ instead of pretending the user pressed X.
    const SceneTransformAxis guideAxis = transformModal_.axis;
    const char* axisName =
        guideAxis == SceneTransformAxis::X
            ? "X"
            : (guideAxis == SceneTransformAxis::Y
                   ? "Y"
                   : (guideAxis == SceneTransformAxis::Z
                          ? "Z"
                          : (extrude ? "法线"
                                     : (transformModal_.mode == SceneTransformMode::Scale
                                            ? "均匀"
                                            : (numericInput &&
                                                       transformModal_.mode ==
                                                           SceneTransformMode::Grab
                                                   ? "XYZ"
                                                   : "视图")))));
    // Constraint guide through the pivot, coloured like the viewport axes.
    if (guideAxis != SceneTransformAxis::None || extrude) {
        const Vec3 axisVector =
            guideAxis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (guideAxis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (guideAxis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const Color axisColor =
            guideAxis == SceneTransformAxis::X
                ? kSceneAxisXColor
                : (guideAxis == SceneTransformAxis::Y
                       ? kSceneAxisYColor
                       : (guideAxis == SceneTransformAxis::Z
                              ? kSceneAxisZColor
                              : Color{0xE8, 0x82, 0x22, 235}));
        const float extent = std::max(panel.view.distance * 3.0f, 8.0f);
        Vec2 a;
        Vec2 b;
        if (ProjectSceneSegment(camera, transformModal_.pivot - axisVector * extent,
                                transformModal_.pivot + axisVector * extent, a, b)) {
            if (extrude) {
                // The extrusion guide is an editor overlay, not scene geometry:
                // it is emitted after every shaded mesh surface (including the
                // faces it crosses or lies on), with an opaque orange core over
                // a dark casing so a selected face can never hide or wash it out.
                Color core = axisColor;
                core.a = 255;
                if (guideAxis == SceneTransformAxis::None) {
                    core = Color{0xFF, 0x8C, 0x26, 255};
                }
                const float coreThickness = std::max(2.2f, S(2.4f));
                const float casingThickness = coreThickness + std::max(2.0f, S(2.2f));
                drawList.AddLine(a, b, casingThickness, Color{0x16, 0x12, 0x0E, 205});
                drawList.AddLine(a, b, coreThickness, core);
            } else {
                drawList.AddLine(a, b, std::max(1.5f, S(1.8f)), WithAlpha(axisColor, 230));
            }
        }
    }
    // Pivot marker.
    const Vec3 pivotCamera = ToCameraSpace(camera, transformModal_.pivot);
    if (!camera.perspective || pivotCamera.z > 0.05f) {
        const Vec2 pivotScreen = ProjectCameraPoint(camera, pivotCamera);
        drawList.AddCircle(pivotScreen, S(4.5f), Color{255, 255, 255, 240}, 24);
        drawList.AddRing(pivotScreen, S(7.5f), S(5.5f), WithAlpha(theme_.accent, 240), 24);
    }
    char buffer[256]{};
    const bool meshTarget = transformModal_.target == SceneTransformTarget::MeshVertices;
    const bool areaLightTarget =
        transformModal_.target == SceneTransformTarget::AreaLightEmitter;
    const auto withKey = [this](const std::string& name, ShortcutAction action) {
        return name + " (" + Shortcuts().Display(action) + ")";
    };
    std::string title;
    if (areaLightTarget) {
        title = withKey("缩放发光区域", ShortcutAction::SceneScale);
    } else if (extrude) {
        title = withKey(transformModal_.extrudeLabel, ShortcutAction::MeshEditExtrude);
    } else if (meshTarget) {
        title = withKey(transformModal_.mode == SceneTransformMode::Grab
                            ? "移动顶点"
                            : (transformModal_.mode == SceneTransformMode::Rotate ? "旋转顶点"
                                                                                 : "缩放顶点"),
                        transformModal_.mode == SceneTransformMode::Grab
                            ? ShortcutAction::SceneGrab
                            : (transformModal_.mode == SceneTransformMode::Rotate
                                   ? ShortcutAction::SceneRotate
                                   : ShortcutAction::SceneScale));
    } else {
        title = withKey(transformModal_.mode == SceneTransformMode::Grab
                            ? "移动"
                            : (transformModal_.mode == SceneTransformMode::Rotate ? "旋转"
                                                                                 : "缩放"),
                        transformModal_.mode == SceneTransformMode::Grab
                            ? ShortcutAction::SceneGrab
                            : (transformModal_.mode == SceneTransformMode::Rotate
                                   ? ShortcutAction::SceneRotate
                                   : ShortcutAction::SceneScale));
    }
    if (extrude) {
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const float distance = Dot(transformModal_.lastDelta, direction);
        std::snprintf(buffer, sizeof(buffer), "%s   方向: %s   距离 %.3f", title.c_str(),
                      axisName, static_cast<double>(distance));
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        std::snprintf(buffer, sizeof(buffer), "%s   轴: %s   ΔX %.3f  ΔY %.3f  ΔZ %.3f",
                      title.c_str(), axisName, static_cast<double>(transformModal_.lastDelta.x),
                      static_cast<double>(transformModal_.lastDelta.y),
                      static_cast<double>(transformModal_.lastDelta.z));
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        std::snprintf(buffer, sizeof(buffer), "%s   轴: %s   %.1f°", title.c_str(), axisName,
                      static_cast<double>(transformModal_.lastAngle * 180.0f / kPi));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s   轴: %s   倍率 %.3f", title.c_str(), axisName,
                      static_cast<double>(transformModal_.lastFactor));
    }
    std::string status = buffer;
    const std::string axisHint = Shortcuts().Display(ShortcutAction::SceneAxisX) + "/" +
                                 Shortcuts().Display(ShortcutAction::SceneAxisY) + "/" +
                                 Shortcuts().Display(ShortcutAction::SceneAxisZ);
    if (numericInput) {
        status += "   键盘输入: " + SceneTransformModalNumericField();
        status += "   Enter/LMB 确认 · Esc/RMB 取消 · ←/→ 光标 · Backspace 删除 · " +
                  axisHint + " 轴";
    } else {
        status += "   Enter/LMB 确认 · Esc/RMB 取消 · " + axisHint +
                  " 约束轴 · 数字键输入增量";
    }
    const int hudPx = Px(13.0f);
    const float textWidth = fonts_.Measure(status, kFaceRegular, hudPx);
    const Rect hud{body.x + S(12.0f), body.bottom() - S(46.0f),
                   std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
                   S(32.0f)};
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x1C, 0x1C, 0x22, 235});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 220));
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kFaceRegular, hudPx), status, kFaceRegular,
                               hudPx, Color{0xF4, 0xF5, 0xF8, 255}, hud.w - S(24.0f));
}

void EditorWorkspace::DrawSceneFlyHud(DrawList& drawList, const Panel& panel) {
    if (!sceneFly_.active || sceneFly_.panelId != panel.id) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    char speedText[32]{};
    std::snprintf(speedText, sizeof(speedText), "%.1f",
                  static_cast<double>(sceneFly_.speed));
    const std::string title = std::string("飞行导航   速度 ") + speedText +
                              " 单位/秒 · Shift 加速 · Ctrl 减速";
    const std::string hint =
        "W/A/S/D 移动 · E/Q 升降 · 鼠标 转向 · 滚轮 调速 · 左键/Enter 确认 · "
        "右键/Esc 取消";
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 240});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}

void EditorWorkspace::DrawSceneCameraPreviewHud(DrawList& drawList, const Panel& panel) {
    const SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    std::string name;
    if (const SceneObject* object = panel.scene.doc.FindObject(preview.objectId)) {
        name = object->name;
    }
    const std::string title =
        name.empty() ? std::string("相机预览") : "相机预览  " + name;
    const std::string key = Shortcuts().Display(ShortcutAction::SceneCameraPreview);
    const std::string hint =
        (key.empty() ? std::string("相机预览快捷键") : "按 " + key) + " 或 Esc 退出预览";
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 235});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}

int EditorWorkspace::OpenPanel(PanelType type) {
    ComputeLayout();
    if (type == PanelType::MaterialGraph) {
        for (const auto& existing : panels_) {
            if (existing->type == PanelType::MaterialGraph) {
                activePanelId_ = existing->id;
                return existing->id;
            }
        }
    }

    auto panel = std::make_unique<Panel>();
    panel->id = nextPanelId_++;
    panel->type = type;
    if (type == PanelType::MaterialGraph) {
        panel->material = std::make_unique<MaterialEditor>(fonts_);
        panel->material->SetTheme(theme_);
        panel->material->SetScale(scale_);
        panel->material->SetProjectRoot(projectRoot_);
        const int materialPanelId = panel->id;
        panel->material->SetImagePickerHandler(
            [this, materialPanelId](int nodeId, const std::string& currentStoredPath) {
                if (onBrowseImageFile) {
                    onBrowseImageFile(materialPanelId, nodeId, currentStoredPath);
                }
            });
    }
    if (type == PanelType::CodeEditor) {
        panel->code = std::make_unique<CodeEditor>(fonts_);
        panel->code->SetTheme(theme_);
        panel->code->SetScale(scale_);
        panel->code->SetProjectRoot(projectRoot_);
        panel->code->onFileSaved = [this](const std::filesystem::path& savedPath) {
            HandleSavedScriptFiles(std::vector<std::filesystem::path>{savedPath});
        };
    }
    const int newId = panel->id;
    panels_.push_back(std::move(panel));
    RenumberTitles();

    if (!root_) {
        auto leaf = std::make_unique<LayoutNode>();
        leaf->leaf = true;
        leaf->panelId = newId;
        root_ = std::move(leaf);
    } else {
        LayoutNode* targetLeaf = FindLeafNode(activePanelId_);
        if (!targetLeaf) {
            for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
                if ((*it)->id == newId) {
                    continue;
                }
                targetLeaf = FindLeafNode((*it)->id);
                if (targetLeaf) {
                    break;
                }
            }
        }
        if (targetLeaf) {
            const Rect bounds = targetLeaf->bounds;
            const bool horizontal = bounds.w >= bounds.h * 1.15f;
            auto newLeaf = std::make_unique<LayoutNode>();
            newLeaf->leaf = true;
            newLeaf->panelId = newId;
            SurroundLeaf(targetLeaf, std::move(newLeaf), false, horizontal);
        }
    }

    activePanelId_ = newId;
    ComputeLayout();
    if (Panel* created = FindPanel(newId)) {
        if (created->type == PanelType::FileExplorer) {
            InitExplorer(*created);
        }
    }
    return newId;
}

void EditorWorkspace::ClosePanelInternal(int panelId) {
    Panel* closing = FindPanel(panelId);
    if (!closing) {
        return;
    }
    if (closing->type == PanelType::SceneEditor) {
        // Closing a scene editor keeps its observation camera for the next
        // open. Only the camera record is written when the document itself
        // is clean or its unsaved edits are being discarded.
        (void)PersistSceneEditorCamera(*closing);
    }
    if (activeSceneSplitter_.panelId == panelId) {
        activeSceneSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneSplitterPanelId_ == panelId) {
        hoverSceneSplitterPanelId_ = -1;
    }
    if (activeSceneUvSplitter_.panelId == panelId) {
        activeSceneUvSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneUvSplitterPanelId_ == panelId) {
        hoverSceneUvSplitterPanelId_ = -1;
    }
    if (draggingPanelId_ == panelId) {
        draggingPanelId_ = -1;
        dropTargetId_ = -1;
        dropZone_ = DropZone::None;
    }
    if (press_.panelId == panelId) {
        press_ = PressState{};
    }
    if (actionMenu_.panelId == panelId) {
        DismissActionMenu();
    }
    if (inlineEdit_.panelId == panelId) {
        ClearInlineEdit();
    }
    if (modal_.panelId == panelId) {
        CloseModal();
    }
    if (sceneDragPanelId_ == panelId) {
        sceneDragPanelId_ = -1;
        sceneDragMode_ = SceneDragMode::None;
    }
    if (sceneMarquee_.panelId == panelId) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
    activeSplitter_ = SplitterHit{};
    hoverSplitterIndex_ = -1;

    std::unique_ptr<LayoutNode> detached = DetachLeaf(panelId);
    detached.reset();

    const int index = PanelIndex(panelId);
    if (index >= 0) {
        panels_.erase(panels_.begin() + index);
    }
    if (activePanelId_ == panelId) {
        activePanelId_ = panels_.empty() ? -1 : panels_.back()->id;
    }
    if (activePanelId_ < 0 && !panels_.empty()) {
        activePanelId_ = panels_.back()->id;
    }
    RenumberTitles();
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            ClampExplorerScroll(*panel);
        }
    }
}

void EditorWorkspace::ResetPanelsForPreview() {
    panels_.clear();
    root_.reset();
    splitters_.clear();
    nextPanelId_ = 1;
    activePanelId_ = -1;
    press_ = PressState{};
    draggingPanelId_ = -1;
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    draggingFilesPanelId_ = -1;
    draggingFiles_.clear();
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    rowDragStartX_ = 0.0f;
    rowDragStartY_ = 0.0f;
    sceneDragPanelId_ = -1;
    sceneDragMode_ = SceneDragMode::None;
    sceneDragLastX_ = 0.0f;
    sceneDragLastY_ = 0.0f;
    lastScrollEventTime_ = -1000.0;
    scrollGestureTrackpad_ = false;
    activeSceneSplitter_ = SceneSplitterState{};
    hoverSceneSplitterPanelId_ = -1;
    activeSceneSideSplitter_ = SceneSideSplitterState{};
    hoverSceneSideSplitterPanelId_ = -1;
    activeSceneUvSplitter_ = SceneSplitterState{};
    hoverSceneUvSplitterPanelId_ = -1;
    fps_ = 0.0f;
    lastFpsTime_ = -1.0;
    activeSplitter_ = SplitterHit{};
    hoverSplitterIndex_ = -1;
    cursor_ = CursorType::Arrow;
    actionMenu_ = ActionMenuState{};
    inlineEdit_ = InlineEditState{};
    modal_ = ModalState{};
    modalPressed_ = ModalButton::None;
    time_ = 0.0;
    lastAnimTime_ = 0.0;
    hasAnimTime_ = false;
    clipboardPaths_.clear();
    clipboardCut_ = false;
    clipboardSequenceAtCopy_ = 0;
    outlinerClipboard_ = SceneClipboard{};
    propertyEdit_ = PropertyEditState{};
    propertyPopup_ = PropertyPopupState{};
    transformModal_ = SceneTransformModalState{};
    sceneMarquee_ = SceneMarqueeState{};
    hoverSceneObjectId_ = -1;
    outlinerDragPanelId_ = -1;
    outlinerDragIds_.clear();
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    ComputeLayout();
}

void EditorWorkspace::CancelDragState() {
    press_ = PressState{};
    draggingPanelId_ = -1;
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    draggingFilesPanelId_ = -1;
    draggingFiles_.clear();
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    sceneDragPanelId_ = -1;
    sceneDragMode_ = SceneDragMode::None;
    activeSplitter_ = SplitterHit{};
    activeSceneSplitter_ = SceneSplitterState{};
    hoverSceneSplitterPanelId_ = -1;
    activeSceneSideSplitter_ = SceneSideSplitterState{};
    hoverSceneSideSplitterPanelId_ = -1;
    activeSceneUvSplitter_ = SceneSplitterState{};
    hoverSceneUvSplitterPanelId_ = -1;
    outlinerDragPanelId_ = -1;
    outlinerDragIds_.clear();
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    sceneMarquee_ = SceneMarqueeState{};
    hoverSceneObjectId_ = -1;
}

std::string EditorWorkspace::SerializeLayout() const {
    int activeLeaf = -1;
    int leafIndex = 0;
    std::function<json(const LayoutNode*)> encode = [&](const LayoutNode* node) -> json {
        if (!node) {
            return nullptr;
        }
        if (node->leaf) {
            const Panel* panel = FindPanel(node->panelId);
            if (!panel) {
                return nullptr;
            }
            json leaf;
            switch (panel->type) {
            case PanelType::FileExplorer:
                leaf["panel"] = "explorer";
                break;
            case PanelType::CodeEditor:
                leaf["panel"] = "code";
                if (panel->code) {
                    json files = json::array();
                    int activeFile = 0;
                    for (int i = 0; i < panel->code->TabCount(); ++i) {
                        const std::filesystem::path path = panel->code->TabPath(i);
                        if (path.empty()) {
                            continue;
                        }
                        if (i == panel->code->ActiveTab()) {
                            activeFile = static_cast<int>(files.size());
                        }
                        files.push_back(platform::PathToUtf8(path));
                    }
                    if (!files.empty()) {
                        leaf["files"] = std::move(files);
                        leaf["activeFile"] = activeFile;
                    }
                }
                break;
            case PanelType::SceneEditor:
                leaf["panel"] = "scene";
                if (!panel->scenePath.empty()) {
                    leaf["scene"] = platform::PathToUtf8(panel->scenePath);
                }
                leaf["viewRatio"] = panel->sceneViewRatio;
                leaf["outlineRatio"] = panel->sceneOutlineRatio;
                leaf["materialUvRatio"] = panel->sceneMaterialUvRatio;
                break;
            case PanelType::MaterialGraph:
                leaf["panel"] = "material";
                if (panel->material) {
                    const std::filesystem::path materialPath =
                        panel->material->MaterialFilePath();
                    if (!materialPath.empty()) {
                        leaf["material"] = platform::PathToUtf8(materialPath);
                    }
                }
                break;
            }
            if (node->panelId == activePanelId_) {
                activeLeaf = leafIndex;
            }
            ++leafIndex;
            return leaf;
        }
        json split;
        split["split"] = node->horizontal ? "h" : "v";
        split["ratio"] = node->ratio;
        split["first"] = encode(node->first.get());
        split["second"] = encode(node->second.get());
        return split;
    };

    json document;
    document["version"] = 1;
    document["root"] = root_ ? encode(root_.get()) : json(nullptr);
    document["active"] = activeLeaf;
    return document.dump();
}

bool EditorWorkspace::RestoreLayout(const std::string& layoutJson) {
    json document;
    try {
        document = json::parse(layoutJson);
    } catch (...) {
        return false;
    }
    if (!document.is_object()) {
        return false;
    }
    if (!document.contains("root")) {
        return false;
    }
    if (document["root"].is_null()) {
        ResetPanelsForPreview();
        return true;
    }

    struct ParsedNode {
        bool leaf = false;
        PanelType type = PanelType::FileExplorer;
        std::filesystem::path scenePath;
        std::filesystem::path materialPath;
        std::vector<std::filesystem::path> codeFiles;
        int activeCodeTab = 0;
        float viewRatio = 0.76f;
        float outlineRatio = 0.5f;
        float materialUvRatio = -1.0f;
        bool horizontal = true;
        float ratio = 0.5f;
        std::unique_ptr<ParsedNode> first;
        std::unique_ptr<ParsedNode> second;
    };

    bool valid = true;
    int leafCount = 0;
    std::function<std::unique_ptr<ParsedNode>(const json&, int)> parse =
        [&](const json& nodeJson, int depth) -> std::unique_ptr<ParsedNode> {
        if (!valid || depth > 32 || !nodeJson.is_object()) {
            valid = false;
            return nullptr;
        }
        auto node = std::make_unique<ParsedNode>();
        if (nodeJson.contains("panel")) {
            if (!nodeJson["panel"].is_string()) {
                valid = false;
                return nullptr;
            }
            const std::string type = nodeJson["panel"].get<std::string>();
            node->leaf = true;
            if (type == "explorer") {
                node->type = PanelType::FileExplorer;
            } else if (type == "code") {
                node->type = PanelType::CodeEditor;
                if (nodeJson.contains("files") && nodeJson["files"].is_array()) {
                    for (const json& file : nodeJson["files"]) {
                        if (file.is_string()) {
                            node->codeFiles.push_back(
                                platform::PathFromUtf8(file.get<std::string>()));
                        }
                    }
                }
                if (nodeJson.contains("activeFile") && nodeJson["activeFile"].is_number_integer()) {
                    node->activeCodeTab = nodeJson["activeFile"].get<int>();
                }
            } else if (type == "scene") {
                node->type = PanelType::SceneEditor;
                if (nodeJson.contains("scene") && nodeJson["scene"].is_string()) {
                    node->scenePath =
                        platform::PathFromUtf8(nodeJson["scene"].get<std::string>());
                }
                if (nodeJson.contains("viewRatio") && nodeJson["viewRatio"].is_number()) {
                    node->viewRatio =
                        std::clamp(nodeJson["viewRatio"].get<float>(), 0.05f, 0.95f);
                }
                if (nodeJson.contains("outlineRatio") && nodeJson["outlineRatio"].is_number()) {
                    node->outlineRatio =
                        std::clamp(nodeJson["outlineRatio"].get<float>(), 0.05f, 0.95f);
                }
                if (nodeJson.contains("materialUvRatio") &&
                    nodeJson["materialUvRatio"].is_number()) {
                    const float ratio = nodeJson["materialUvRatio"].get<float>();
                    if (ratio > 0.0f) {
                        node->materialUvRatio = std::clamp(ratio, 0.05f, 0.95f);
                    }
                }
            } else if (type == "material") {
                node->type = PanelType::MaterialGraph;
                if (nodeJson.contains("material") && nodeJson["material"].is_string()) {
                    node->materialPath =
                        platform::PathFromUtf8(nodeJson["material"].get<std::string>());
                }
            } else {
                valid = false;
                return nullptr;
            }
            if (++leafCount > 64) {
                valid = false;
                return nullptr;
            }
            return node;
        }
        if (!nodeJson.contains("split") || !nodeJson["split"].is_string() ||
            !nodeJson.contains("ratio") || !nodeJson["ratio"].is_number() ||
            !nodeJson.contains("first") || !nodeJson.contains("second")) {
            valid = false;
            return nullptr;
        }
        const std::string split = nodeJson["split"].get<std::string>();
        if (split != "h" && split != "v") {
            valid = false;
            return nullptr;
        }
        node->leaf = false;
        node->horizontal = split == "h";
        node->ratio = std::clamp(nodeJson["ratio"].get<float>(), 0.05f, 0.95f);
        node->first = parse(nodeJson["first"], depth + 1);
        node->second = parse(nodeJson["second"], depth + 1);
        if (!valid || !node->first || !node->second) {
            valid = false;
            return nullptr;
        }
        return node;
    };

    std::unique_ptr<ParsedNode> parsed = parse(document["root"], 0);
    if (!valid || !parsed) {
        return false;
    }
    int activeIndex = -1;
    if (document.contains("active") && document["active"].is_number_integer()) {
        activeIndex = document["active"].get<int>();
    }

    ResetPanelsForPreview();
    int leafOrdinal = 0;
    int activePanelId = -1;
    std::function<std::unique_ptr<LayoutNode>(ParsedNode*)> build =
        [&](ParsedNode* parsedNode) -> std::unique_ptr<LayoutNode> {
        auto node = std::make_unique<LayoutNode>();
        if (parsedNode->leaf) {
            auto panel = std::make_unique<Panel>();
            panel->id = nextPanelId_++;
            panel->type = parsedNode->type;
            if (panel->type == PanelType::MaterialGraph) {
                panel->material = std::make_unique<MaterialEditor>(fonts_);
                panel->material->SetTheme(theme_);
                panel->material->SetScale(scale_);
                panel->material->SetProjectRoot(projectRoot_);
                const int materialPanelId = panel->id;
                panel->material->SetImagePickerHandler(
                    [this, materialPanelId](int nodeId, const std::string& currentStoredPath) {
                        if (onBrowseImageFile) {
                            onBrowseImageFile(materialPanelId, nodeId, currentStoredPath);
                        }
                    });
                if (!parsedNode->materialPath.empty()) {
                    std::error_code materialEc;
                    if (IsMaterialFilePath(parsedNode->materialPath) &&
                        std::filesystem::is_regular_file(parsedNode->materialPath, materialEc)) {
                        std::string materialError;
                        if (!panel->material->OpenMaterialFile(parsedNode->materialPath,
                                                               &materialError)) {
                            LogWarn("Could not restore material panel document '%s': %s",
                                    platform::PathToUtf8(parsedNode->materialPath).c_str(),
                                    materialError.c_str());
                        }
                    }
                }
            }
            if (panel->type == PanelType::SceneEditor) {
                panel->sceneViewRatio = parsedNode->viewRatio;
                panel->sceneOutlineRatio = parsedNode->outlineRatio;
                panel->sceneMaterialUvRatio = parsedNode->materialUvRatio;
                if (!parsedNode->scenePath.empty()) {
                    std::error_code sceneEc;
                    if (IsSceneFilePath(parsedNode->scenePath) &&
                        std::filesystem::is_regular_file(parsedNode->scenePath, sceneEc)) {
                        panel->scenePath = parsedNode->scenePath.lexically_normal();
                    }
                }
            }
            if (panel->type == PanelType::CodeEditor) {
                panel->code = std::make_unique<CodeEditor>(fonts_);
                panel->code->SetTheme(theme_);
                panel->code->SetScale(scale_);
                panel->code->SetProjectRoot(projectRoot_);
                panel->code->onFileSaved = [this](const std::filesystem::path& savedPath) {
                    HandleSavedScriptFiles(std::vector<std::filesystem::path>{savedPath});
                };
                for (const std::filesystem::path& file : parsedNode->codeFiles) {
                    std::string error;
                    if (!panel->code->OpenFile(file, &error)) {
                        LogWarn("Could not restore code panel file '%s': %s",
                                platform::PathToUtf8(file).c_str(), error.c_str());
                    }
                }
                if (panel->code->TabCount() > 0) {
                    panel->code->SetActiveTab(
                        std::clamp(parsedNode->activeCodeTab, 0, panel->code->TabCount() - 1));
                }
            }
            const int id = panel->id;
            panels_.push_back(std::move(panel));
            node->leaf = true;
            node->panelId = id;
            if (leafOrdinal == activeIndex) {
                activePanelId = id;
            }
            ++leafOrdinal;
            return node;
        }
        node->leaf = false;
        node->horizontal = parsedNode->horizontal;
        node->ratio = parsedNode->ratio;
        node->first = build(parsedNode->first.get());
        node->second = build(parsedNode->second.get());
        if (node->first) {
            node->first->parent = node.get();
        }
        if (node->second) {
            node->second->parent = node.get();
        }
        return node;
    };
    root_ = build(parsed.get());
    RenumberTitles();
    activePanelId_ = activePanelId >= 0 ? activePanelId
                                        : (panels_.empty() ? -1 : panels_.front()->id);
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            InitExplorer(*panel);
        } else if (panel->type == PanelType::SceneEditor) {
            if (!panel->scenePath.empty()) {
                LoadSceneDocument(*panel);
            } else {
                ResetSceneState(*panel);
            }
        }
    }
    RenumberTitles();
    return true;
}

void EditorWorkspace::AdvanceAnimations(double time) {
    float dt = 0.0f;
    if (!hasAnimTime_) {
        dt = 0.25f;
        hasAnimTime_ = true;
    } else {
        dt = static_cast<float>(std::clamp(time - lastAnimTime_, 0.0, 0.25));
    }
    lastAnimTime_ = time;

    const int count = ContextMenuItemCount();
    actionMenu_.anim = Approach(actionMenu_.anim, actionMenu_.open ? 1.0f : 0.0f, dt,
                                actionMenu_.open ? kMenuOpenSeconds : kMenuCloseSeconds);
    for (int i = 0; i < count; ++i) {
        const bool hovered = actionMenu_.open && actionMenu_.enabled[i] &&
                             actionMenu_.items[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.itemHover[i] =
            Approach(actionMenu_.itemHover[i], hovered ? 1.0f : 0.0f, dt, kMenuHoverSeconds);
    }
    const bool submenuShown = actionMenu_.open && actionMenu_.submenuOpen &&
                              ContextMenuSubmenuCount() > 0;
    actionMenu_.submenuAnim =
        Approach(actionMenu_.submenuAnim, submenuShown ? 1.0f : 0.0f, dt,
                 submenuShown ? kMenuOpenSeconds : kMenuCloseSeconds);
    const int subCount = ContextMenuSubmenuCount();
    for (int i = 0; i < subCount; ++i) {
        const bool hovered = submenuShown && actionMenu_.enabled[i] &&
                             actionMenu_.submenuItems[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.submenuItemHover[i] =
            Approach(actionMenu_.submenuItemHover[i], hovered ? 1.0f : 0.0f, dt,
                     kMenuHoverSeconds);
    }
    const bool childShown =
        actionMenu_.open && actionMenu_.submenuOpen && actionMenu_.childOpen &&
        ContextMenuChildCount() > 0;
    actionMenu_.childAnim =
        Approach(actionMenu_.childAnim, childShown ? 1.0f : 0.0f, dt,
                 childShown ? kMenuOpenSeconds : kMenuCloseSeconds);
    const int childCount = ContextMenuChildCount();
    for (int i = 0; i < childCount; ++i) {
        const bool hovered = childShown && actionMenu_.childEnabled[i] &&
                             actionMenu_.childItems[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.childItemHover[i] =
            Approach(actionMenu_.childItemHover[i], hovered ? 1.0f : 0.0f, dt,
                     kMenuHoverSeconds);
    }
    if (!actionMenu_.open && actionMenu_.anim <= 0.001f) {
        actionMenu_ = ActionMenuState{};
    }
}

int EditorWorkspace::ExplorerCount() const {
    int count = 0;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            ++count;
        }
    }
    return count;
}

int EditorWorkspace::PanelIdAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return -1;
    }
    return panels_[index]->id;
}

PanelType EditorWorkspace::PanelTypeAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return PanelType::FileExplorer;
    }
    return panels_[index]->type;
}

std::string EditorWorkspace::PanelTitleAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return {};
    }
    return panels_[index]->title;
}

Rect EditorWorkspace::PanelRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->rect : Rect{};
}

Rect EditorWorkspace::PanelHeaderRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->headerRect : Rect{};
}

Rect EditorWorkspace::PanelTitleRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel) {
        return {};
    }
    if (panel->type == PanelType::FileExplorer) {
        return ExplorerTitleRect(*panel);
    }
    return panel->headerRect;
}

Rect EditorWorkspace::PanelCloseRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->closeRect : Rect{};
}

void EditorWorkspace::SceneContextShadeState(bool& canSmooth, bool& canFlatten) const {
    canSmooth = false;
    canFlatten = false;
    const Panel* panel = FindPanel(actionMenu_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.editMode || panel->scene.materialMode) {
        return;
    }
    const SceneUiState& state = panel->scene;
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    for (int id : targets) {
        const SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        if (object->mesh->smoothShading) {
            canFlatten = true;
        } else {
            canSmooth = true;
        }
    }
}

int EditorWorkspace::ContextMenuItemCount() const {
    switch (actionMenu_.kind) {
    case ContextMenuKind::Scene: {
        // 添加 / 追加 / 关联 / 可用的着色操作 / 场景设置. Disabled shade
        // entries are omitted entirely instead of being shown faded out.
        bool canSmooth = false;
        bool canFlatten = false;
        SceneContextShadeState(canSmooth, canFlatten);
        return 4 + (canSmooth ? 1 : 0) + (canFlatten ? 1 : 0);
    }
    case ContextMenuKind::SceneDrop:
        return 2;
    case ContextMenuKind::SceneAdd:
        return 4;
    case ContextMenuKind::OutlinerParent:
        return 4;
    case ContextMenuKind::Outliner:
        return static_cast<int>(OutlinerAction::Count);
    case ContextMenuKind::Explorer:
        break;
    }
    return static_cast<int>(ExplorerAction::Count);
}

const char* EditorWorkspace::ContextMenuLabel(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (index < 0 || index >= static_cast<int>(OutlinerAction::Count)) {
            return "";
        }
        switch (static_cast<OutlinerAction>(index)) {
        case OutlinerAction::AddObject:
            return "添加物体";
        case OutlinerAction::NewCollection:
            return "新建集合";
        case OutlinerAction::SetChildObject:
            return "设置子物体";
        case OutlinerAction::Copy:
            return "复制";
        case OutlinerAction::Cut:
            return "剪切";
        case OutlinerAction::Paste:
            return "粘贴";
        case OutlinerAction::Rename:
            return "重命名";
        case OutlinerAction::Delete:
            return "删除";
        case OutlinerAction::Count:
            break;
        }
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd) {
        return SceneAddChoiceLabel(index);
    }
    if (actionMenu_.kind == ContextMenuKind::OutlinerParent) {
        switch (index) {
        case 0:
            return "物体";
        case 1:
            return "物体（保持变换）";
        case 2:
            return "物体（无反向）";
        case 3:
            return "物体（保持变换无反向）";
        default:
            return "";
        }
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        if (index == 0) {
            return "添加";
        }
        if (index == 1) {
            return "追加";
        }
        if (index == 2) {
            return "关联";
        }
        bool canSmooth = false;
        bool canFlatten = false;
        SceneContextShadeState(canSmooth, canFlatten);
        int cursor = 3;
        if (canSmooth) {
            if (index == cursor) {
                return "平滑着色";
            }
            ++cursor;
        }
        if (canFlatten) {
            if (index == cursor) {
                return "平直着色";
            }
            ++cursor;
        }
        if (index == cursor) {
            return "场景设置";
        }
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneDrop) {
        switch (index) {
        case 0:
            return "追加";
        case 1:
            return "关联";
        default:
            return "";
        }
    }
    if (index < 0 || index >= static_cast<int>(ExplorerAction::Count)) {
        return "";
    }
    return ExplorerActionLabel(static_cast<ExplorerAction>(index));
}

const char* EditorWorkspace::ContextMenuShortcut(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner ||
        actionMenu_.kind == ContextMenuKind::SceneAdd ||
        actionMenu_.kind == ContextMenuKind::OutlinerParent) {
        // Outliner shortcuts are resolved live from the ShortcutManager so
        // rebinding them in Settings updates the context menu as well.
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneDrop) {
        return "";
    }
    if (index < 0 || index >= static_cast<int>(ExplorerAction::Count)) {
        return "";
    }
    return ExplorerActionShortcut(static_cast<ExplorerAction>(index));
}

bool EditorWorkspace::ContextMenuHasSeparatorAfter(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        return index == static_cast<int>(OutlinerAction::NewCollection) ||
               index == static_cast<int>(OutlinerAction::Paste);
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        // Separate the file-style placeholder entries, the mesh shading
        // actions and the scene settings entry into their own groups.
        const int count = ContextMenuItemCount();
        if (index == 2 && count > 3) {
            return true;
        }
        if (index > 2 && index == count - 2) {
            return true;
        }
        return false;
    }
    if (actionMenu_.kind != ContextMenuKind::Explorer) {
        return false;
    }
    return ActionHasSeparatorAfter(index);
}

Rect EditorWorkspace::ActionMenuItemRect(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    return actionMenu_.items[index];
}

bool EditorWorkspace::ActionMenuItemEnabled(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return false;
    }
    return actionMenu_.enabled[index];
}

std::string EditorWorkspace::ActionMenuLabelAt(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    return ContextMenuLabel(index);
}

std::string EditorWorkspace::ActionMenuShortcutAt(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        switch (static_cast<OutlinerAction>(index)) {
        case OutlinerAction::AddObject:
            return Shortcuts().Display(ShortcutAction::OutlinerAddObject);
        case OutlinerAction::NewCollection:
            return Shortcuts().Display(ShortcutAction::OutlinerNewCollection);
        case OutlinerAction::SetChildObject:
            return Shortcuts().Display(ShortcutAction::OutlinerSetChildObject);
        case OutlinerAction::Copy:
            return Shortcuts().Display(ShortcutAction::OutlinerCopy);
        case OutlinerAction::Cut:
            return Shortcuts().Display(ShortcutAction::OutlinerCut);
        case OutlinerAction::Paste:
            return Shortcuts().Display(ShortcutAction::OutlinerPaste);
        case OutlinerAction::Rename:
            return Shortcuts().Display(ShortcutAction::OutlinerRename);
        case OutlinerAction::Delete:
            return Shortcuts().Display(ShortcutAction::OutlinerDelete);
        case OutlinerAction::Count:
            break;
        }
        return {};
    }
    return ContextMenuShortcut(index);
}

void EditorWorkspace::DismissActionMenu() {
    if (!actionMenu_.open) {
        if (actionMenu_.anim <= 0.001f) {
            actionMenu_ = ActionMenuState{};
        }
        return;
    }
    // Keep the menu geometry around while it fades out.
    actionMenu_.open = false;
    actionMenu_.pressedItem = -1;
    actionMenu_.dismissPressed = false;
    if (actionMenu_.anim <= 0.001f) {
        actionMenu_ = ActionMenuState{};
    }
}

std::vector<Rect> EditorWorkspace::SplitterRects() const {
    std::vector<Rect> rects;
    rects.reserve(splitters_.size());
    for (const SplitterHit& splitter : splitters_) {
        rects.push_back(splitter.hit);
    }
    return rects;
}

bool EditorWorkspace::SplitterHorizontalAt(int index) const {
    if (index < 0 || index >= static_cast<int>(splitters_.size())) {
        return false;
    }
    return splitters_[index].horizontal;
}

int EditorWorkspace::ExplorerRowCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    return static_cast<int>(panel->explorer.rows.size());
}

std::string EditorWorkspace::ExplorerRowName(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return {};
    }
    return rows[row].name;
}

bool EditorWorkspace::ExplorerRowIsDirectory(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].isDirectory;
}

bool EditorWorkspace::ExplorerRowExpanded(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].expanded;
}

bool EditorWorkspace::ExplorerRowSelected(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return panel->explorer.selectedKeys.count(rows[row].key) > 0;
}

int EditorWorkspace::ExplorerSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    int count = 0;
    for (const VisibleRow& row : panel->explorer.rows) {
        if (!row.root && !row.pendingCreate && !row.key.empty() &&
            panel->explorer.selectedKeys.count(row.key) > 0) {
            ++count;
        }
    }
    return count;
}

Rect EditorWorkspace::ExplorerRowRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return {};
    }
    if (row == 0) {
        return ExplorerTitleRect(*panel);
    }
    const Rect list = ExplorerListRect(*panel);
    const float rowHeight = S(kExplorerRowHeight);
    return {panel->rect.x, list.y + static_cast<float>(row - 1) * rowHeight - state.scroll,
            panel->rect.w, rowHeight};
}

Rect EditorWorkspace::ExplorerChevronRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size()) ||
        !state.rows[row].isDirectory) {
        return {};
    }
    const Rect rowRect = ExplorerRowRect(panelId, row);
    const float size = S(18.0f);
    const float x = panel->rect.x + S(kExplorerBaseIndent) +
                    static_cast<float>(state.rows[row].depth) * S(kExplorerIndent) - S(2.0f);
    return {x, rowRect.y + (rowRect.h - size) * 0.5f, size, size};
}

void EditorWorkspace::InitExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state = ExplorerState{};
    state.root = projectRoot_;
    if (state.root.empty()) {
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    state.rootKey = state.root.wstring();
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rootName = ExplorerRootDisplayName(state.root, projectRoot_);
    if (state.rootValid) {
        state.expanded.insert(state.rootKey);
        EnsureDirectoryLoaded(state, state.root);
    }
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
}

std::vector<EditorWorkspace::FileEntry> EditorWorkspace::ReadExplorerDirectory(
    const std::filesystem::path& directory) const {
    std::vector<FileEntry> entries;
    std::error_code ec;
    std::filesystem::directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::directory_iterator end;
    if (!ec) {
        while (iterator != end) {
            const std::filesystem::directory_entry& entry = *iterator;
            std::error_code typeError;
            const bool isDirectory = entry.is_directory(typeError);
            if (!typeError) {
                FileEntry file;
                file.path = entry.path();
                file.name = platform::PathToUtf8(entry.path().filename());
                file.isDirectory = isDirectory;
                entries.push_back(std::move(file));
            }
            iterator.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.isDirectory != b.isDirectory) {
            return a.isDirectory > b.isDirectory;
        }
        const std::string lowerA = ToLowerAscii(a.name);
        const std::string lowerB = ToLowerAscii(b.name);
        if (lowerA != lowerB) {
            return lowerA < lowerB;
        }
        return a.name < b.name;
    });
    return entries;
}

void EditorWorkspace::EnsureDirectoryLoaded(ExplorerState& state,
                                            const std::filesystem::path& directory) {
    const std::wstring key = directory.wstring();
    if (state.cache.find(key) != state.cache.end()) {
        return;
    }
    state.cache.emplace(key, ReadExplorerDirectory(directory));
}

void EditorWorkspace::PollExplorerChanges(double time) {
    if (lastExplorerSyncTime_ >= 0.0 && time >= lastExplorerSyncTime_ &&
        time - lastExplorerSyncTime_ < 0.2) {
        return;
    }
    lastExplorerSyncTime_ = time;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        if (SyncExplorerWithDisk(*panel)) {
            RebuildExplorerRows(*panel);
        }
    }
}

bool EditorWorkspace::SyncExplorerWithDisk(Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (state.root.empty()) {
        return false;
    }
    std::error_code ec;
    const bool hasRoot = std::filesystem::exists(state.root, ec);
    const bool rootValid = hasRoot && std::filesystem::is_directory(state.root, ec);
    bool changed = false;
    if (hasRoot != state.hasRoot || rootValid != state.rootValid) {
        state.hasRoot = hasRoot;
        state.rootValid = rootValid;
        changed = true;
    }
    if (!state.rootValid) {
        if (!state.cache.empty()) {
            state.cache.clear();
            changed = true;
        }
        return changed;
    }
    // Check the root and every expanded directory. Collapsed directories are
    // rescanned when expanded, so watching them would only add I/O.
    std::vector<std::filesystem::path> directories;
    directories.push_back(state.root);
    for (auto it = state.expanded.begin(); it != state.expanded.end();) {
        if (*it == state.rootKey) {
            ++it;
            continue;
        }
        const std::filesystem::path directory(*it);
        if (std::filesystem::is_directory(directory, ec)) {
            directories.push_back(directory);
            ++it;
        } else {
            // Removed directories should not auto-expand again if recreated.
            it = state.expanded.erase(it);
            changed = true;
        }
    }
    for (const std::filesystem::path& directory : directories) {
        std::vector<FileEntry> entries = ReadExplorerDirectory(directory);
        const std::wstring key = directory.wstring();
        auto found = state.cache.find(key);
        if (found == state.cache.end()) {
            state.cache.emplace(key, std::move(entries));
            changed = true;
            continue;
        }
        const std::vector<FileEntry>& old = found->second;
        bool same = old.size() == entries.size();
        if (same) {
            for (std::size_t i = 0; i < old.size(); ++i) {
                if (old[i].isDirectory != entries[i].isDirectory ||
                    !SamePathIgnoringCase(old[i].path, entries[i].path)) {
                    same = false;
                    break;
                }
            }
        }
        if (!same) {
            found->second = std::move(entries);
            changed = true;
        }
    }
    if (changed) {
        state.rowsDirty = true;
    }
    return changed;
}

void EditorWorkspace::AppendExplorerRows(Panel& panel, const std::filesystem::path& directory,
                                         int depth) {
    ExplorerState& state = panel.explorer;
    EnsureDirectoryLoaded(state, directory);
    const auto found = state.cache.find(directory.wstring());
    if (found == state.cache.end()) {
        return;
    }
    const std::vector<FileEntry>& entries = found->second;
    for (const FileEntry& entry : entries) {
        const std::wstring key = entry.path.wstring();
        const bool expanded = entry.isDirectory && state.expanded.count(key) > 0;
        state.rows.push_back(
            {key, entry.name, entry.isDirectory, expanded, depth, false, false});
        if (expanded) {
            AppendExplorerRows(panel, entry.path, depth + 1);
        }
    }
}

void EditorWorkspace::RebuildExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.rows.clear();
    state.rowsDirty = false;
    if (!state.rootValid) {
        ClampExplorerScroll(panel);
        return;
    }
    const bool rootExpanded = state.expanded.count(state.rootKey) > 0;
    state.rows.push_back(
        {state.rootKey, state.rootName, true, rootExpanded, 0, true, false});
    if (rootExpanded) {
        AppendExplorerRows(panel, state.root, 1);
    }
    AppendPendingInlineRow(panel);
    PruneExplorerSelection(panel);
    ClampExplorerScroll(panel);
}

void EditorWorkspace::AppendPendingInlineRow(Panel& panel) {
    if (inlineEdit_.kind != InlineEditKind::NewFile &&
        inlineEdit_.kind != InlineEditKind::NewFolder) {
        return;
    }
    if (inlineEdit_.panelId != panel.id) {
        return;
    }
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return;
    }

    const std::filesystem::path& directory = inlineEdit_.targetPath;
    int depth = 1;
    size_t insertAt = state.rows.size();
    if (directory.lexically_normal() != state.root.lexically_normal()) {
        const std::wstring key = directory.wstring();
        int directoryRow = -1;
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
            if (!state.rows[i].pendingCreate && state.rows[i].key == key) {
                directoryRow = i;
                break;
            }
        }
        if (directoryRow >= 0) {
            depth = state.rows[directoryRow].depth + 1;
            insertAt = static_cast<size_t>(directoryRow + 1);
            while (insertAt < state.rows.size() &&
                   state.rows[insertAt].depth > state.rows[directoryRow].depth) {
                ++insertAt;
            }
        }
    }
    VisibleRow pending;
    pending.key = kPendingEntryKey;
    pending.name = inlineEdit_.text;
    pending.isDirectory = inlineEdit_.kind == InlineEditKind::NewFolder;
    pending.depth = depth;
    pending.pendingCreate = true;
    state.rows.insert(state.rows.begin() + static_cast<std::ptrdiff_t>(insertAt),
                      std::move(pending));
}

Rect EditorWorkspace::ExplorerListRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    const float top = panel.rect.y + titleHeight;
    return {panel.rect.x, top, panel.rect.w, std::max(0.0f, panel.rect.bottom() - top)};
}

Rect EditorWorkspace::ExplorerTitleRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    return {panel.rect.x, panel.rect.y, panel.rect.w, std::max(0.0f, titleHeight)};
}

void EditorWorkspace::ClampExplorerScroll(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float content =
        rowHeight * static_cast<float>(state.rows.empty() ? 0 : state.rows.size() - 1);
    const float maxScroll = std::max(0.0f, content - std::max(0.0f, list.h));
    state.scroll = std::clamp(state.scroll, 0.0f, maxScroll);
}

void EditorWorkspace::ScrollExplorer(Panel& panel, float delta) {
    panel.explorer.scroll += delta;
    ClampExplorerScroll(panel);
}

int EditorWorkspace::FindExplorerRow(const Panel& panel, const std::wstring& key) const {
    const auto& rows = panel.explorer.rows;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (rows[i].key == key) {
            return i;
        }
    }
    return -1;
}

int EditorWorkspace::ExplorerRowAt(const Panel& panel, float x, float y) const {
    if (panel.explorer.rows.empty()) {
        return -1;
    }
    const Rect title = ExplorerTitleRect(panel);
    if (title.contains(x, y)) {
        if (panel.closeRect.w > 0.0f && panel.closeRect.contains(x, y)) {
            return -1;
        }
        return 0;
    }
    const Rect list = ExplorerListRect(panel);
    if (!list.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(kExplorerRowHeight);
    if (rowHeight <= 0.0f) {
        return -1;
    }
    const float localY = y - list.y + panel.explorer.scroll;
    const int row = static_cast<int>(std::floor(localY / rowHeight)) + 1;
    if (row < 0 || row >= static_cast<int>(panel.explorer.rows.size())) {
        return -1;
    }
    return row;
}

void EditorWorkspace::ToggleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const VisibleRow info = state.rows[row];
    if (!info.isDirectory) {
        return;
    }
    if (state.expanded.count(info.key) > 0) {
        state.expanded.erase(info.key);
    } else {
        state.expanded.insert(info.key);
        const std::filesystem::path directory =
            info.root ? state.root : std::filesystem::path(info.key);
        EnsureDirectoryLoaded(state, directory);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    RebuildExplorerRows(panel);
}

void EditorWorkspace::HandleExplorerPress(Panel& panel, const UiInput& input) {
    const int row = ExplorerRowAt(panel, input.mouseX, input.mouseY);
    if (row < 0) {
        if (ExplorerListRect(panel).contains(input.mouseX, input.mouseY)) {
            ClearExplorerSelection(panel);
        }
        return;
    }
    if (panel.explorer.rows[row].isDirectory) {
        const Rect chevron = ExplorerChevronRect(panel.id, row);
        if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Chevron;
            press_.panelId = panel.id;
            press_.rowKey = panel.explorer.rows[row].key;
            return;
        }
    }
    press_.kind = PressKind::Row;
    press_.panelId = panel.id;
    press_.rowKey = panel.explorer.rows[row].key;
    press_.shift = input.shift;
    press_.ctrl = input.ctrl;
    rowDragStartX_ = input.mouseX;
    rowDragStartY_ = input.mouseY;
}

void EditorWorkspace::CompletePress(const UiInput& input) {
    if (press_.kind == PressKind::Header) {
        Panel* headerPanel = FindPanel(press_.panelId);
        if (headerPanel &&
            (headerPanel->type == PanelType::SceneEditor ||
             headerPanel->type == PanelType::MaterialGraph) &&
            headerPanel->headerRect.contains(input.mouseX, input.mouseY) &&
            !headerPanel->closeRect.contains(input.mouseX, input.mouseY)) {
            const bool doubleClick =
                input.time >= headerPanel->lastTitleClickTime &&
                input.time - headerPanel->lastTitleClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                headerPanel->lastTitleClickTime = -10000.0;
                if (headerPanel->type == PanelType::SceneEditor) {
                    BrowseSceneFile(*headerPanel);
                } else {
                    BrowseMaterialFile(*headerPanel);
                }
            } else {
                headerPanel->lastTitleClickTime = input.time;
            }
        }
        return;
    }
    Panel* panel = FindPanel(press_.panelId);
    if (!panel) {
        return;
    }
    switch (press_.kind) {
    case PressKind::Close:
        if (panel->closeRect.contains(input.mouseX, input.mouseY)) {
            // A dirty scene editor asks before its document is discarded.
            (void)RequestClosePanel(panel->id);
        }
        break;
    case PressKind::ExplorerTitle: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        if (!ExplorerTitleRect(*panel).contains(input.mouseX, input.mouseY) ||
            panel->closeRect.contains(input.mouseX, input.mouseY)) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row != 0) {
            break;
        }
        ExplorerState& state = panel->explorer;
        const VisibleRow info = state.rows[row];
        SelectSingleExplorerRow(*panel, row);
        const bool doubleClick =
            info.isDirectory && state.lastClickKey == info.key &&
            input.time >= state.lastClickTime &&
            input.time - state.lastClickTime <= kDoubleClickSeconds;
        if (doubleClick) {
            state.lastClickKey.clear();
            state.lastClickTime = -10000.0;
            if (info.root) {
                StartInlineRootEdit(*panel);
            } else {
                ToggleExplorerRow(*panel, row);
            }
        } else {
            state.lastClickKey = info.key;
            state.lastClickTime = input.time;
        }
        break;
    }
    case PressKind::Chevron: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0) {
            const Rect chevron = ExplorerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleExplorerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::Row: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0 && ExplorerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            ExplorerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            ExplorerState& state = panel->explorer;
            const VisibleRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = FindExplorerRow(*panel, state.selectionAnchorKey);
                if (state.shiftAnchorPending && anchorRow >= 0) {
                    // The second Shift+click of a pair completes the range
                    // started by the first one, keeping earlier groups.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else if (anchorRow >= 0) {
                    // A plain or Ctrl click left an anchor: Shift+click
                    // extends from it once, then the next Shift+click starts
                    // a fresh range pair.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else {
                    // First Shift+click of a pair: remember the anchor and
                    // keep already completed groups selected.
                    state.rangeBaseKeys = state.selectedKeys;
                    state.rangeBaseValid = !state.rangeBaseKeys.empty();
                    state.selectedKeys.clear();
                    for (const std::wstring& key : state.rangeBaseKeys) {
                        state.selectedKeys.insert(key);
                    }
                    const std::wstring key = state.rows[row].key;
                    if (!key.empty()) {
                        state.selectedKeys.insert(key);
                        state.selectedKey = key;
                        state.selectionAnchorKey = key;
                        state.shiftAnchorPending = true;
                    }
                }
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            if (press_.ctrl) {
                ToggleExplorerRowSelection(*panel, row);
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            SelectSingleExplorerRow(*panel, row);
            const bool doubleClick =
                state.lastClickKey == info.key &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                if (info.isDirectory) {
                    ToggleExplorerRow(*panel, row);
                }
                // Files are opened by dragging them onto a code editor (title
                // row or body); double-clicking a file no longer opens it.
            } else {
                state.lastClickKey = info.key;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    case PressKind::OutlinerChevron: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0) {
            const Rect chevron = OutlinerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleOutlinerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::OutlinerRow: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0 && OutlinerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            OutlinerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            SceneUiState& state = panel->scene;
            const OutlinerRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = state.selectionAnchor >= 0
                                    ? FindOutlinerRow(*panel, state.selectionAnchor)
                                    : -1;
                if (anchorRow < 0) {
                    anchorRow = row;
                }
                SelectOutlinerRange(*panel, anchorRow, row);
                state.selectionAnchor = state.rows[anchorRow].id;
                break;
            }
            if (press_.ctrl) {
                ToggleOutlinerRowSelection(*panel, row);
                break;
            }
            SelectSingleOutlinerRow(*panel, row);
            const bool doubleClick =
                info.expandable && state.lastClickId == info.id &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ToggleOutlinerRow(*panel, row);
            } else {
                state.lastClickId = info.id;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    default:
        break;
    }
}

int EditorWorkspace::FindSplitterAt(float x, float y) const {
    for (int i = 0; i < static_cast<int>(splitters_.size()); ++i) {
        if (splitters_[i].hit.contains(x, y)) {
            return i;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSplitterDrag(const UiInput& input) {
    LayoutNode* node = activeSplitter_.node;
    if (!node || node->leaf) {
        activeSplitter_ = SplitterHit{};
        return;
    }
    const Rect bounds = activeSplitter_.parent;
    float ratio = node->ratio;
    if (activeSplitter_.horizontal) {
        if (bounds.w <= 0.0f) {
            return;
        }
        const float position = input.mouseX - activeSplitter_.grabOffset;
        ratio = (position - bounds.x) / bounds.w;
    } else {
        if (bounds.h <= 0.0f) {
            return;
        }
        const float position = input.mouseY - activeSplitter_.grabOffset;
        ratio = (position - bounds.y) / bounds.h;
    }
    node->ratio = ClampSplitRatio(node, ratio, bounds);
}

void EditorWorkspace::UpdateDropTarget() {
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    if (draggingPanelId_ < 0) {
        return;
    }
    Panel* target = nullptr;
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->id == draggingPanelId_) {
            continue;
        }
        if ((*it)->rect.contains(mouseX_, mouseY_)) {
            target = it->get();
            break;
        }
    }
    if (!target) {
        return;
    }
    const Rect& rect = target->rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const float left = (mouseX_ - rect.x) / rect.w;
    const float right = (rect.right() - mouseX_) / rect.w;
    const float top = (mouseY_ - rect.y) / rect.h;
    const float bottom = (rect.bottom() - mouseY_) / rect.h;
    const float nearest = std::min(std::min(left, right), std::min(top, bottom));
    DropZone zone = DropZone::Center;
    if (nearest < 0.25f) {
        if (nearest == left) {
            zone = DropZone::Left;
        } else if (nearest == right) {
            zone = DropZone::Right;
        } else if (nearest == top) {
            zone = DropZone::Top;
        } else {
            zone = DropZone::Bottom;
        }
    }
    dropTargetId_ = target->id;
    dropZone_ = zone;
}

void EditorWorkspace::PerformDrop(int draggedId, int targetId, DropZone zone) {
    if (draggedId == targetId || targetId < 0 || zone == DropZone::None) {
        return;
    }
    LayoutNode* draggedLeaf = FindLeafNode(draggedId);
    LayoutNode* targetLeaf = FindLeafNode(targetId);
    if (!draggedLeaf || !targetLeaf) {
        return;
    }
    if (zone == DropZone::Center) {
        std::swap(draggedLeaf->panelId, targetLeaf->panelId);
        activePanelId_ = draggedId;
        ComputeLayout();
        return;
    }
    if (!FindLeafNode(targetId)) {
        return;
    }
    std::unique_ptr<LayoutNode> draggedHolder = DetachLeaf(draggedId);
    if (!draggedHolder) {
        return;
    }
    const bool horizontal = zone == DropZone::Left || zone == DropZone::Right;
    const bool before = zone == DropZone::Left || zone == DropZone::Top;
    SurroundLeaf(targetLeaf, std::move(draggedHolder), before, horizontal);
    activePanelId_ = draggedId;
    ComputeLayout();
}

bool EditorWorkspace::UpdateFileDropTarget() {
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    if (draggingFilesPanelId_ < 0 || draggingFiles_.empty()) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        return false;
    }
    auto singleValidFile = [&](bool (*accept)(const std::filesystem::path&))
        -> const std::filesystem::path* {
        if (draggingFiles_.size() != 1) {
            return nullptr;
        }
        const std::filesystem::path& source = draggingFiles_.front();
        std::error_code sourceEc;
        if (!accept(source) || !std::filesystem::is_regular_file(source, sourceEc)) {
            return nullptr;
        }
        return &source;
    };
    if (panel->type == PanelType::SceneEditor) {
        // Binding a scene only accepts drops on the scene editor's title bar.
        // This must be checked before the loaded-document guard: an unbound
        // scene editor has no scene yet, and dropping an .iscene onto its
        // title is exactly how the user opens the first scene in it.
        if (panel->headerRect.contains(mouseX_, mouseY_) &&
            singleValidFile(IsSceneFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::ScenePanel;
            return true;
        }
        if (!panel->scene.loaded) {
            return false;
        }
        // A C++ script dropped on an object in the 3D view attaches to it and
        // starts a script build.
        if (singleValidFile(IsScriptFilePath) != nullptr) {
            const int hitObject = PickSceneObject(*panel, mouseX_, mouseY_);
            if (hitObject >= 0) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::SceneScript;
                fileDropObjectId_ = hitObject;
                return true;
            }
        }
        // A material file dropped on a Mesh Renderer's read-only filename or
        // its 选择 button assigns that material to the renderer.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            ClampScenePropertiesScroll(*panel);
            SceneUiState& state = panel->scene;
            const SceneObject* object = state.doc.FindObject(state.activeObject);
            const Rect prop = ScenePropertiesRect(*panel);
            if (object && prop.w > 0.0f && prop.contains(mouseX_, mouseY_)) {
                for (size_t r = 0; r < object->meshRenderers.size() &&
                                   r < state.propertyLayout.meshRenderers.size();
                     ++r) {
                    const SceneMeshRendererLayout& rendererLayout =
                        state.propertyLayout.meshRenderers[r];
                    const Rect& field = rendererLayout.fields[static_cast<int>(
                        ScenePropertyField::MeshRendererMaterialFile)];
                    const Rect& button = rendererLayout.materialFileButton;
                    if ((field.w > 1.0f && field.h > 1.0f && field.contains(mouseX_, mouseY_)) ||
                        (button.w > 1.0f && button.h > 1.0f &&
                         button.contains(mouseX_, mouseY_))) {
                        fileDropPanelId_ = panel->id;
                        fileDropKind_ = FileDropKind::SceneRendererMaterial;
                        fileDropRendererIndex_ = static_cast<int>(r);
                        fileDropObjectId_ = state.activeObject;
                        return true;
                    }
                }
            }
        }
        return false;
    }
    if (panel->type == PanelType::MaterialGraph) {
        if (!panel->material) {
            return false;
        }
        // An image file dropped on the Image Texture node's inspector card or
        // its choose button becomes that node's image.
        if (singleValidFile(IsImageFilePath) != nullptr) {
            const Rect target = panel->material->InspectorImageDropRect();
            if (target.w > 1.0f && target.h > 1.0f && target.contains(mouseX_, mouseY_)) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::MaterialImage;
                fileDropNodeId_ = panel->material->SelectedNodeId();
                return true;
            }
        }
        // A material file can be dropped anywhere on the material panel,
        // including the toolbar, node canvas and inspector pane.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::MaterialPanel;
            return true;
        }
        return false;
    }
    if (panel->type == PanelType::CodeEditor) {
        if (!panel->code) {
            return false;
        }
        // Dropping files on the title row or anywhere in the editor body opens
        // them as tabs in this code editor. Non-text files are accepted too.
        if (!panel->headerRect.contains(mouseX_, mouseY_) &&
            !CodeBodyRect(*panel).contains(mouseX_, mouseY_)) {
            return false;
        }
        bool anyRegularFile = false;
        for (const std::filesystem::path& source : draggingFiles_) {
            std::error_code sourceEc;
            if (std::filesystem::is_regular_file(source, sourceEc)) {
                anyRegularFile = true;
                break;
            }
        }
        if (!anyRegularFile) {
            return false;
        }
        fileDropPanelId_ = panel->id;
        fileDropKind_ = FileDropKind::CodePanel;
        return true;
    }
    if (panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
    if (row < 0) {
        return false;
    }
    const VisibleRow& info = panel->explorer.rows[row];
    if (!info.isDirectory || info.pendingCreate) {
        return false;
    }
    const std::filesystem::path directory =
        info.root ? panel->explorer.root : std::filesystem::path(info.key);
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }
    bool anyValid = false;
    for (const std::filesystem::path& source : draggingFiles_) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(directory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(directory, source)) {
            continue;
        }
        anyValid = true;
        break;
    }
    if (!anyValid) {
        return false;
    }
    fileDropPanelId_ = panel->id;
    fileDropKind_ = FileDropKind::ExplorerDirectory;
    fileDropKey_ = info.key;
    fileDropDir_ = directory;
    return true;
}

void EditorWorkspace::PerformFileDrop(Panel& targetPanel,
                                      const std::filesystem::path& targetDirectory) {
    if (draggingFiles_.empty() || targetPanel.type != PanelType::FileExplorer ||
        !targetPanel.explorer.rootValid) {
        return;
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const std::vector<std::filesystem::path> sources = TopLevelPaths(draggingFiles_);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& source : sources) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(targetDirectory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code moveEc;
        std::filesystem::rename(source, destination, moveEc);
        if (moveEc) {
            LogWarn("Failed to move '%s' to '%s': %s", platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(), moveEc.message().c_str());
            continue;
        }
        for (auto& other : panels_) {
            if (other->type == PanelType::FileExplorer) {
                EraseExpandedPrefix(other->explorer.expanded, source);
            }
        }
        EraseExplorerSelectionPaths(source);
        SyncCodeTabsForRename(source, destination);
        SyncScriptPathsForRename(source, destination);
        destinations.push_back(destination);
    }
    if (!destinations.empty()) {
        FinishPaste(targetPanel, targetDirectory, destinations);
    }
}

void EditorWorkspace::UpdateHoverSplitter() {
    hoverSplitterIndex_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                              ? -1
                              : FindSplitterAt(mouseX_, mouseY_);
    hoverSceneSplitterPanelId_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                                     ? -1
                                     : SceneSplitterAt(mouseX_, mouseY_);
    hoverSceneSideSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0)
            ? -1
            : SceneHorizontalSplitterAt(mouseX_, mouseY_);
    hoverSceneUvSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0)
            ? -1
            : SceneMaterialUvSplitterAt(mouseX_, mouseY_);
}

void EditorWorkspace::UpdateCursor() {
    if (inlineEdit_.kind != InlineEditKind::None) {
        const Rect field = InlineEditRect();
        cursor_ = (field.w > 0.0f && field.h > 0.0f &&
                   field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (HasScenePropertyEdit()) {
        const Panel* editPanel = FindPanel(propertyEdit_.panelId);
        Rect field;
        if (editPanel && editPanel->type == PanelType::SceneEditor) {
            field = ScenePropertyEditFieldRect(*editPanel);
        }
        cursor_ = (field.w > 0.0f && field.h > 0.0f && field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (modal_.kind != ModalKind::None) {
        if (modal_.confirmRect.contains(mouseX_, mouseY_) ||
            modal_.cancelRect.contains(mouseX_, mouseY_) ||
            modal_.discardRect.contains(mouseX_, mouseY_) ||
            (modal_.kind == ModalKind::PermanentDeleteConfirm &&
             modal_.checkboxRect.contains(mouseX_, mouseY_))) {
            cursor_ = CursorType::Hand;
        } else {
            cursor_ = CursorType::Arrow;
        }
        return;
    }
    if (actionMenu_.open) {
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (actionMenu_.enabled[i] &&
                actionMenu_.items[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        if (actionMenu_.submenuOpen) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (actionMenu_.submenuEnabled[i] &&
                    actionMenu_.submenuItems[i].contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
        }
        cursor_ = CursorType::Arrow;
        return;
    }
    if (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneMarquee_.pressed) {
        cursor_ = sceneMarquee_.dragging ? CursorType::Hand : CursorType::Arrow;
        return;
    }
    if (sceneUvBox_.active) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (activeSceneSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSceneSideSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (activeSceneUvSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSplitter_.node) {
        cursor_ = activeSplitter_.horizontal ? CursorType::ResizeHorizontal
                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSplitterIndex_ >= 0 && hoverSplitterIndex_ < static_cast<int>(splitters_.size())) {
        cursor_ = splitters_[hoverSplitterIndex_].horizontal ? CursorType::ResizeHorizontal
                                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (hoverSceneSideSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneUvSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        cursor_ = CursorType::Arrow;
        return;
    }
    if (panel->closeRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (panel->type == PanelType::MaterialGraph && panel->material) {
        const Rect materialBody = MaterialBodyArea(panel->rect, panel->headerRect);
        if (materialBody.contains(mouseX_, mouseY_)) {
            cursor_ = panel->material->Cursor();
            return;
        }
    }
    if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty()) {
        if (sceneSubdivide_.active) {
            // The cut count is typed, not clicked: keep the plain arrow cursor
            // while the modal bottom bar owns the input.
            cursor_ = CursorType::Arrow;
            return;
        }
        Vec3 gizmoDir;
        if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (panel->scene.loaded) {
            for (int i = 0; i < 3; ++i) {
                const Rect segment =
                    SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
                if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.editMode) {
                for (int i = 0; i < 3; ++i) {
                    const Rect tab =
                        SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
                    if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect extrude = SceneEditExtrudeButtonRect(panel->id);
                if (extrude.w > 0.0f && extrude.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
                const Rect subdivide = SceneEditSubdivideButtonRect(panel->id);
                if (subdivide.w > 0.0f && subdivide.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.materialMode) {
                for (int i = 0;; ++i) {
                    const Rect button = SceneMaterialButtonRect(panel->id, i);
                    if (button.w <= 0.0f || button.h <= 0.0f) {
                        break;
                    }
                    if (button.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
                if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
                    bool overButton = false;
                    for (int index = 0; index < 3; ++index) {
                        const Rect button = index == 0   ? SceneMaterialUvResetRect(panel->id)
                                             : index == 1 ? SceneMaterialUvFitRect(panel->id)
                                                          : SceneMaterialUvRotateRect(panel->id);
                        if (button.w > 1.0f && button.contains(mouseX_, mouseY_)) {
                            overButton = true;
                            break;
                        }
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect button = SceneMaterialUvToolRect(panel->id, index);
                        overButton = button.w > 1.0f && button.contains(mouseX_, mouseY_);
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect tab = SceneMaterialUvModeRect(panel->id, index);
                        overButton = tab.w > 1.0f && tab.contains(mouseX_, mouseY_);
                    }
                    const Rect uvCanvas = SceneMaterialUvCanvasRect(panel->id);
                    const bool overCanvas =
                        uvCanvas.w > 1.0f && uvCanvas.h > 1.0f &&
                        uvCanvas.inset(-S(8.0f)).contains(mouseX_, mouseY_);
                    cursor_ = (overButton || overCanvas) ? CursorType::Hand : CursorType::Arrow;
                    return;
                }
            }
            if (SceneBodyRect(*panel).contains(mouseX_, mouseY_) &&
                hoverSceneObjectId_ >= 0) {
                cursor_ = CursorType::Hand;
                return;
            }
            if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                cursor_ = OutlinerRowAt(*panel, mouseX_, mouseY_) >= 0 ? CursorType::Hand
                                                                      : CursorType::Arrow;
                return;
            }
            if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                const SceneUiState& state = panel->scene;
                bool interactive = state.propertyLayout.componentsHeader.contains(mouseX_, mouseY_) ||
                                   (state.componentsExpanded &&
                                    state.propertyLayout.transformHeader.contains(mouseX_, mouseY_));
                for (int i = 0; !interactive && i < static_cast<int>(ScenePropertyField::Count); ++i) {
                    const Rect field = state.propertyLayout.fields[i];
                    if (field.w > 1.0f && field.h > 1.0f &&
                        field.contains(mouseX_, mouseY_)) {
                        interactive = true;
                    }
                }
                for (size_t r = 0; !interactive &&
                                   r < state.propertyLayout.meshRenderers.size(); ++r) {
                    const SceneMeshRendererLayout& layout =
                        state.propertyLayout.meshRenderers[r];
                    if ((layout.header.w > 1.0f &&
                         layout.header.contains(mouseX_, mouseY_)) ||
                        (layout.removeButton.w > 1.0f &&
                         layout.removeButton.contains(mouseX_, mouseY_))) {
                        interactive = true;
                        break;
                    }
                    for (int i = 0; i < static_cast<int>(ScenePropertyField::Count); ++i) {
                        const Rect& field = layout.fields[i];
                        if (field.w > 1.0f && field.h > 1.0f &&
                            field.contains(mouseX_, mouseY_)) {
                            interactive = true;
                            break;
                        }
                    }
                }
                cursor_ = interactive ? CursorType::Hand : CursorType::Arrow;
                return;
            }
        }
    }
    if (panel->type == PanelType::FileExplorer) {
        if (ExplorerTitleRect(*panel).contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Arrow;
            return;
        }
        const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
        if (row >= 0) {
            cursor_ = CursorType::Hand;
            return;
        }
    } else if (panel->type == PanelType::CodeEditor && panel->code) {
        panel->code->UpdateCursorAt(mouseX_, mouseY_);
        cursor_ = panel->code->Cursor();
        return;
    } else if (panel->headerRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Arrow;
        return;
    }
    cursor_ = CursorType::Arrow;
}

const EditorWorkspace::VisibleRow* EditorWorkspace::SelectedExplorerRow(
    const Panel& panel) const {
    if (panel.type != PanelType::FileExplorer) {
        return nullptr;
    }
    const ExplorerState& state = panel.explorer;
    if (state.selectedKey.empty()) {
        return nullptr;
    }
    for (const VisibleRow& row : state.rows) {
        if (!row.key.empty() && row.key == state.selectedKey) {
            return &row;
        }
    }
    return nullptr;
}

std::filesystem::path EditorWorkspace::ExplorerRowPath(const Panel& panel,
                                                       const VisibleRow& row) const {
    return row.root ? panel.explorer.root : std::filesystem::path(row.key);
}

bool EditorWorkspace::IsExplorerRowSelected(const Panel& panel,
                                            const std::wstring& key) const {
    return !key.empty() && panel.explorer.selectedKeys.count(key) > 0;
}

std::vector<const EditorWorkspace::VisibleRow*> EditorWorkspace::SelectedExplorerRows(
    const Panel& panel) const {
    std::vector<const VisibleRow*> rows;
    if (panel.type != PanelType::FileExplorer) {
        return rows;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            rows.push_back(&row);
        }
    }
    return rows;
}

std::vector<std::filesystem::path> EditorWorkspace::SelectedExplorerPaths(
    const Panel& panel) const {
    std::vector<std::filesystem::path> paths;
    if (panel.type != PanelType::FileExplorer) {
        return paths;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            paths.push_back(ExplorerRowPath(panel, row));
        }
    }
    return TopLevelPaths(paths);
}

void EditorWorkspace::SelectSingleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    state.selectedKeys.clear();
    state.selectedKeys.insert(key);
    state.selectedKey = key;
    state.selectionAnchorKey = key;
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
}

void EditorWorkspace::ClearExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::SelectExplorerRange(Panel& panel, int anchorRow, int row) {
    ExplorerState& state = panel.explorer;
    if (state.rows.empty()) {
        return;
    }
    const int lastRow = static_cast<int>(state.rows.size()) - 1;
    if (lastRow < 1) {
        return;
    }
    row = std::clamp(row, 1, lastRow);
    anchorRow = std::clamp(anchorRow <= 0 ? 1 : anchorRow, 1, lastRow);
    const int first = std::min(anchorRow, row);
    const int last = std::max(anchorRow, row);
    state.selectedKeys.clear();
    if (state.rangeBaseValid) {
        for (const std::wstring& key : state.rangeBaseKeys) {
            if (!key.empty() && FindExplorerRow(panel, key) >= 0) {
                state.selectedKeys.insert(key);
            }
        }
    }
    for (int i = first; i <= last && i <= lastRow; ++i) {
        if (state.rows[i].pendingCreate || state.rows[i].key.empty()) {
            continue;
        }
        state.selectedKeys.insert(state.rows[i].key);
    }
    if (!state.rows[row].key.empty()) {
        state.selectedKey = state.rows[row].key;
    }
    if (row < 1 || row > lastRow) {
        state.selectedKey.clear();
    }
}

void EditorWorkspace::ToggleExplorerRowSelection(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 1 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    const bool wasSelected = state.selectedKeys.count(key) > 0;
    if (wasSelected) {
        state.selectedKeys.erase(key);
        if (state.selectedKey == key) {
            state.selectedKey = state.selectedKeys.empty()
                                    ? std::wstring{}
                                    : *state.selectedKeys.begin();
        }
        state.selectionAnchorKey = key;
    } else {
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        state.selectionAnchorKey = key;
    }
    state.rangeBaseKeys = state.selectedKeys;
    state.rangeBaseValid = !state.rangeBaseKeys.empty();
    state.shiftAnchorPending = false;
}

void EditorWorkspace::HandleExplorerTypeAhead(Panel& panel, const UiInput& input) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || input.ctrl || input.alt) {
        return;
    }

    const double time = input.time;
    if (state.typeAheadTime > time ||
        time - state.typeAheadTime > kExplorerTypeAheadSeconds) {
        state.typeAheadPrefix.clear();
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        state.typeAheadPrefix.clear();
        state.typeAheadTime = -10000.0;
        return;
    }
    if (ContainsKey(input, GLFW_KEY_BACKSPACE) && !state.typeAheadPrefix.empty()) {
        const size_t previous = Utf8PrevIndex(state.typeAheadPrefix, state.typeAheadPrefix.size());
        state.typeAheadPrefix.resize(previous);
    }
    for (uint32_t cp : input.chars) {
        if (cp < 0x20 || cp == 0x7F) {
            continue;
        }
        if (Utf8CodepointCount(state.typeAheadPrefix) >= kExplorerTypeAheadMaxCodepoints) {
            break;
        }
        state.typeAheadPrefix += Utf8Encode(cp);
    }
    if (state.typeAheadPrefix.empty()) {
        return;
    }

    state.typeAheadTime = time;
    int matchRow = -1;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (StartsWithIgnoreCase(row.name, state.typeAheadPrefix)) {
            matchRow = i;
            break;
        }
    }
    if (matchRow < 0) {
        return;
    }
    SelectSingleExplorerRow(panel, matchRow);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    EnsureExplorerRowVisible(panel, state.selectedKey);
}

void EditorWorkspace::HandleExplorerArrowKey(Panel& panel, bool down, bool shift) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || state.rows.empty()) {
        return;
    }
    const int last = static_cast<int>(state.rows.size()) - 1;
    auto selectable = [&](int row) {
        if (row < 0 || row > last) {
            return false;
        }
        return !state.rows[row].pendingCreate && !state.rows[row].key.empty();
    };
    const int current =
        state.selectedKey.empty() ? -1 : FindExplorerRow(panel, state.selectedKey);
    const int step = down ? 1 : -1;

    if (current < 0) {
        int target = down ? 1 : last;
        if (target > last) {
            target = last;
        }
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else if (!shift) {
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else {
        if (last < 1) {
            return;
        }
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        int anchorRow = state.selectionAnchorKey.empty()
                            ? current
                            : FindExplorerRow(panel, state.selectionAnchorKey);
        if (anchorRow < 0) {
            anchorRow = current;
        }
        const int effectiveAnchor = std::clamp(anchorRow, 1, last);
        const int effectiveTarget = std::clamp(target, 1, last);
        state.rangeBaseKeys.clear();
        state.rangeBaseValid = false;
        state.shiftAnchorPending = false;
        SelectExplorerRange(panel, effectiveAnchor, effectiveTarget);
        state.selectionAnchorKey = state.rows[anchorRow].key;
        state.selectedKey = state.rows[effectiveTarget].key;
        EnsureExplorerRowVisible(panel, state.selectedKey);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
}

void EditorWorkspace::SelectAllExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const bool keepFocus =
        !state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) > 0;
    state.selectedKeys.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.pendingCreate || row.key.empty()) {
            continue;
        }
        state.selectedKeys.insert(row.key);
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = row.key;
        }
    }
    if (!keepFocus) {
        state.selectedKey = state.selectedKeys.empty()
                                ? std::wstring{}
                                : *state.selectedKeys.begin();
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::PruneExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    std::set<std::wstring> valid;
    for (const VisibleRow& row : state.rows) {
        if (!row.pendingCreate && !row.key.empty()) {
            valid.insert(row.key);
        }
    }
    for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.selectedKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (!state.selectedKey.empty() && state.selectedKeys.count(state.selectedKey) == 0) {
        state.selectedKey =
            state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
    }
    if (!state.selectionAnchorKey.empty() && valid.count(state.selectionAnchorKey) == 0) {
        state.selectionAnchorKey.clear();
        state.shiftAnchorPending = false;
    }
    for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.rangeBaseKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (state.rangeBaseKeys.empty()) {
        state.rangeBaseValid = false;
    }
}

void EditorWorkspace::SetExplorerSelectionPaths(
    Panel& panel, const std::vector<std::filesystem::path>& paths) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    for (const std::filesystem::path& path : paths) {
        const std::wstring key = path.wstring();
        if (FindExplorerRow(panel, key) < 0) {
            continue;
        }
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = key;
        }
    }
}

void EditorWorkspace::RenameExplorerSelectionPaths(const std::filesystem::path& oldPath,
                                                   const std::filesystem::path& newPath) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        std::set<std::wstring> updated;
        for (const std::wstring& key : state.selectedKeys) {
            updated.insert(TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath)
                               .wstring());
        }
        state.selectedKeys = std::move(updated);
        if (!state.selectedKey.empty()) {
            state.selectedKey =
                TranslatePathPrefix(std::filesystem::path(state.selectedKey), oldPath, newPath)
                    .wstring();
        }
        if (!state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey =
                TranslatePathPrefix(std::filesystem::path(state.selectionAnchorKey), oldPath,
                                    newPath)
                    .wstring();
        }
        if (state.rangeBaseValid) {
            std::set<std::wstring> updatedBase;
            for (const std::wstring& key : state.rangeBaseKeys) {
                updatedBase.insert(
                    TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath).wstring());
            }
            state.rangeBaseKeys = std::move(updatedBase);
        }
    }
}

void EditorWorkspace::EraseExplorerSelectionPaths(const std::filesystem::path& path) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.selectedKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (!state.selectedKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectedKey), path)) {
            state.selectedKey.clear();
        }
        if (!state.selectionAnchorKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectionAnchorKey),
                                            path)) {
            state.selectionAnchorKey.clear();
            state.shiftAnchorPending = false;
        }
        for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.rangeBaseKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (state.rangeBaseKeys.empty()) {
            state.rangeBaseValid = false;
        }
        if (state.selectedKey.empty() && !state.selectedKeys.empty()) {
            state.selectedKey =
                state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
        }
    }
}

bool EditorWorkspace::ExplorerClipboardHas(const std::wstring& key) const {
    if (key.empty()) {
        return false;
    }
    const std::filesystem::path rowPath(key);
    for (const std::filesystem::path& clip : clipboardPaths_) {
        if (SamePathIgnoringCase(rowPath, clip)) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::CanPastePathInto(const std::filesystem::path& source,
                                       const std::filesystem::path& targetDirectory,
                                       bool cut) const {
    if (source.empty() || targetDirectory.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec) ||
        !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    std::error_code typeEc;
    if (std::filesystem::is_directory(source, typeEc) &&
        PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
        return false;
    }
    if (cut && PathIsSame(targetDirectory, source.parent_path())) {
        return false;
    }
    return true;
}

void EditorWorkspace::CopyOrCutExplorerSelection(Panel& panel, bool cut) {
    const std::vector<std::filesystem::path> paths = SelectedExplorerPaths(panel);
    if (paths.empty()) {
        return;
    }
    clipboardPaths_ = paths;
    clipboardCut_ = cut;
    clipboardSequenceAtCopy_ = platform::ClipboardSequenceNumber();
}

std::filesystem::path EditorWorkspace::ExplorerTargetDirectory(const Panel& panel) const {
    const ExplorerState& state = panel.explorer;
    const VisibleRow* selected = SelectedExplorerRow(panel);
    if (!selected) {
        return state.root;
    }
    const std::filesystem::path selectedPath = ExplorerRowPath(panel, *selected);
    if (selected->isDirectory) {
        return selectedPath;
    }
    return selectedPath.parent_path();
}

void EditorWorkspace::RefreshExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    if (state.root.empty()) {
        state.hasRoot = false;
        state.rootValid = false;
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    if (!state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) < 0) {
        state.selectedKey.clear();
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::RefreshOtherExplorers(int exceptPanelId) {
    for (auto& panel : panels_) {
        if (panel->id != exceptPanelId && panel->type == PanelType::FileExplorer) {
            RefreshExplorer(*panel);
        }
    }
}

void EditorWorkspace::EnsureExplorerRowVisible(Panel& panel, const std::wstring& key) {
    const int row = FindExplorerRow(panel, key);
    if (row <= 0) {
        return;
    }
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float top = static_cast<float>(row - 1) * rowHeight;
    const float bottom = top + rowHeight;
    if (top < state.scroll) {
        state.scroll = top;
    } else if (bottom > state.scroll + list.h) {
        state.scroll = bottom - list.h;
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::OpenContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Explorer;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Scene;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.contextCollectionId =
        panel.scene.doc.IsCollection(panel.scene.activeCollection)
            ? panel.scene.activeCollection
            : panel.scene.doc.RootCollection();
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneDropMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::SceneDrop;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    LayoutActionMenu();
}

bool EditorWorkspace::TryOpenSceneContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !SceneBodyRect(*panel).contains(x, y)) {
        return false;
    }
    activePanelId_ = panel->id;
    press_ = PressState{};
    // Like Blender, right-clicking a rendered mesh that is not selected yet
    // makes it the selection so the context-menu actions (平滑着色 / 平直着色)
    // apply to the object under the pointer. Right-clicking empty space or an
    // already selected object keeps the current (possibly multi-object)
    // selection untouched.
    SceneUiState& state = panel->scene;
    if (state.loaded && !state.editMode && !state.materialMode) {
        const int hit = PickSceneObject(*panel, x, y);
        if (hit >= 0 && state.selected.count(hit) == 0) {
            const SceneObject* object = state.doc.FindObject(hit);
            if (object && object->mesh.has_value() && !object->mesh->polygons.empty() &&
                SceneObjectHasEnabledMeshRenderer(*object)) {
                FinalizeSceneViewportSelection(*panel, {hit}, hit);
            }
        }
    }
    OpenSceneContextMenu(*panel, x, y);
    return actionMenu_.open;
}

std::vector<int> EditorWorkspace::SceneCameraObjectIds(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    std::vector<int> ids;
    for (const SceneObject& object : panel->scene.doc.Objects()) {
        if (object.camera.has_value()) {
            ids.push_back(object.id);
        }
    }
    return ids;
}

int EditorWorkspace::SceneDefaultCameraId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return panel->scene.doc.DefaultCameraId();
}

std::string EditorWorkspace::SceneDefaultCameraName(int panelId) const {
    const int id = SceneDefaultCameraId(panelId);
    return id >= 0 ? SceneObjectName(panelId, id) : std::string();
}

bool EditorWorkspace::SetSceneDefaultCamera(int panelId, int objectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneDocument& doc = panel->scene.doc;
    const SceneObject* object = doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return false;
    }
    // Choosing the automatic first camera does not change the resolved default
    // and does not need an explicit override or a history entry.
    if (doc.ExplicitDefaultCameraId() < 0 && doc.DefaultCameraId() == objectId) {
        return false;
    }
    bool changed = false;
    if (!doc.SetDefaultCameraId(objectId, &changed) || !changed) {
        return false;
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "设置默认相机");
    return true;
}

bool EditorWorkspace::SetSelectedSceneObjectsSmoothShading(int panelId, bool smooth) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    // Edit Mode and UV 材质 mode are transient element / face modes; Shade
    // Smooth is an Object Mode operation, exactly like in Blender.
    if (state.editMode || state.materialMode) {
        return false;
    }
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    bool changed = false;
    for (int id : targets) {
        SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        if (object->mesh->smoothShading != smooth) {
            object->mesh->smoothShading = smooth;
            changed = true;
        }
    }
    if (!changed) {
        return false;
    }
    CommitSceneHistory(*panel, smooth ? "平滑着色" : "平直着色");
    return true;
}

bool EditorWorkspace::TryOpenContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, x, y);
    if (row < 0) {
        return false;
    }
    ExplorerState& state = panel->explorer;
    const std::wstring clickedKey = state.rows[row].key;
    if (row == 0 || state.selectedKeys.count(clickedKey) == 0) {
        SelectSingleExplorerRow(*panel, row);
    } else {
        state.selectedKey = clickedKey;
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    activePanelId_ = panel->id;
    press_ = PressState{};
    OpenContextMenu(*panel, x, y);
    return actionMenu_.open;
}

void EditorWorkspace::LayoutActionMenu() {
    if (!actionMenu_.open) {
        return;
    }
    Panel* panel = FindPanel(actionMenu_.panelId);
    const bool explorerMenu = actionMenu_.kind == ContextMenuKind::Explorer;
    const bool sceneMenu = !explorerMenu;
    const bool outlinerMenu = actionMenu_.kind == ContextMenuKind::Outliner;
    const bool outlinerParentMenu = actionMenu_.kind == ContextMenuKind::OutlinerParent;
    const bool validPanel =
        panel && (explorerMenu
                      ? panel->type == PanelType::FileExplorer
                      : (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                         (outlinerMenu || actionMenu_.kind == ContextMenuKind::SceneAdd ||
                                  outlinerParentMenu
                              ? panel->scene.loaded
                              : true)));
    if (!validPanel) {
        DismissActionMenu();
        return;
    }
    const int count = ContextMenuItemCount();
    const float itemHeight = S(32.0f);
    const float padding = S(6.0f);
    const float separator = S(9.0f);
    const float preferredWidth =
        actionMenu_.kind == ContextMenuKind::SceneAdd
            ? 168.0f
            : (outlinerParentMenu ? 232.0f : (outlinerMenu ? 214.0f : 196.0f));
    const float menuWidth =
        std::min(S(preferredWidth), std::max(S(120.0f), width_ - S(12.0f)));
    float menuHeight = padding * 2.0f + itemHeight * static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
        if (ContextMenuHasSeparatorAfter(i)) {
            menuHeight += separator;
        }
    }
    const Rect area = WorkArea();
    float x = actionMenu_.anchorX + S(2.0f);
    if (x + menuWidth > area.right() - S(6.0f)) {
        x = actionMenu_.anchorX - menuWidth - S(2.0f);
    }
    float y = actionMenu_.anchorY + S(2.0f);
    if (y + menuHeight > area.bottom() - S(6.0f)) {
        y = actionMenu_.anchorY - menuHeight - S(2.0f);
    }
    const float minX = area.x + S(6.0f);
    const float maxX = std::max(minX, area.right() - menuWidth - S(6.0f));
    const float minY = area.y + S(4.0f);
    const float maxY = std::max(minY, area.bottom() - menuHeight - S(6.0f));
    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    actionMenu_.rect = {x, y, menuWidth, menuHeight};
    float itemY = y + padding;
    for (int i = 0; i < kMaxActionMenuItems; ++i) {
        actionMenu_.items[i] = {};
        actionMenu_.enabled[i] = false;
    }
    for (int i = 0; i < kMaxSubmenuItems; ++i) {
        actionMenu_.submenuItems[i] = {};
        actionMenu_.submenuEnabled[i] = false;
        actionMenu_.childItems[i] = {};
        actionMenu_.childEnabled[i] = false;
    }
    for (int i = 0; i < count; ++i) {
        actionMenu_.items[i] = {x + padding, itemY, menuWidth - padding * 2.0f, itemHeight};
        itemY += itemHeight;
        if (ContextMenuHasSeparatorAfter(i)) {
            itemY += separator;
        }
    }
    const int subCount = ContextMenuSubmenuCount();
    if (actionMenu_.submenuOpen && subCount > 0 && actionMenu_.submenuParentItem >= 0 &&
        actionMenu_.submenuParentItem < count) {
        float desiredSubWidth = S(156.0f);
        for (int i = 0; i < subCount; ++i) {
            desiredSubWidth =
                std::max(desiredSubWidth,
                         fonts_.Measure(ContextMenuSubmenuLabel(i), kFaceRegular, Px(13.0f)) +
                             S(34.0f));
        }
        const float subWidth =
            std::min(desiredSubWidth, std::max(S(100.0f), width_ - S(12.0f)));
        const float subHeight = padding * 2.0f + itemHeight * static_cast<float>(subCount);
        // Flyouts sit flush against the panel they come from, so the first and
        // second level read as one connected surface instead of two floating
        // panels separated by a slit.
        float subX = actionMenu_.rect.right();
        if (subX + subWidth > area.right() - S(6.0f)) {
            subX = actionMenu_.rect.x - subWidth;
        }
        subX = std::clamp(subX, area.x + S(4.0f),
                          std::max(area.x + S(4.0f), area.right() - subWidth - S(6.0f)));
        // Line the submenu's first row up with the parent item's row. The
        // panel frame has its own top padding, so subtract it from the
        // anchor row instead of aligning the two frames.
        float subY = actionMenu_.items[actionMenu_.submenuParentItem].y - padding;
        subY = std::clamp(subY, area.y + S(4.0f),
                          std::max(area.y + S(4.0f), area.bottom() - subHeight - S(6.0f)));
        actionMenu_.submenuRect = {subX, subY, subWidth, subHeight};
        float subItemY = subY + padding;
        for (int i = 0; i < subCount; ++i) {
            actionMenu_.submenuItems[i] = {subX + padding, subItemY,
                                           subWidth - padding * 2.0f, itemHeight};
            actionMenu_.submenuEnabled[i] = true;
            subItemY += itemHeight;
        }
        const int childCount = ContextMenuChildCount();
        if (actionMenu_.childOpen && childCount > 0 &&
            actionMenu_.childParentSubItem >= 0 &&
            actionMenu_.childParentSubItem < subCount) {
            float desiredChildWidth = S(148.0f);
            for (int i = 0; i < childCount; ++i) {
                desiredChildWidth =
                    std::max(desiredChildWidth,
                             fonts_.Measure(ContextMenuChildLabel(i), kFaceRegular, Px(13.0f)) +
                                 S(34.0f));
            }
            const float childWidth =
                std::min(desiredChildWidth, std::max(S(100.0f), width_ - S(12.0f)));
            const float childHeight =
                padding * 2.0f + itemHeight * static_cast<float>(childCount);
            // Keep the third-level flyout on the far side of the submenu
            // from the primary menu. When the submenu had to open to the
            // left, opening the child to the right would draw it on top of
            // the primary menu instead of continuing outward to the left.
            const bool submenuLeftOfPrimary =
                actionMenu_.submenuRect.right() <= actionMenu_.rect.x + S(0.5f);
            float childX = S(0.0f);
            if (submenuLeftOfPrimary) {
                childX = actionMenu_.submenuRect.x - childWidth;
            } else {
                childX = actionMenu_.submenuRect.right();
                if (childX + childWidth > area.right() - S(6.0f)) {
                    childX = actionMenu_.submenuRect.x - childWidth;
                }
            }
            childX = std::clamp(childX, area.x + S(4.0f),
                                std::max(area.x + S(4.0f),
                                         area.right() - childWidth - S(6.0f)));
            float childY =
                actionMenu_.submenuItems[actionMenu_.childParentSubItem].y - padding;
            childY = std::clamp(childY, area.y + S(4.0f),
                                std::max(area.y + S(4.0f),
                                         area.bottom() - childHeight - S(6.0f)));
            actionMenu_.childRect = {childX, childY, childWidth, childHeight};
            float childItemY = childY + padding;
            for (int i = 0; i < childCount; ++i) {
                actionMenu_.childItems[i] = {childX + padding, childItemY,
                                             childWidth - padding * 2.0f, itemHeight};
                actionMenu_.childEnabled[i] = true;
                childItemY += itemHeight;
            }
        } else {
            actionMenu_.childRect = {};
        }
    } else {
        actionMenu_.submenuRect = {};
        actionMenu_.childRect = {};
    }
    if (outlinerMenu) {
        SceneUiState& state = panel->scene;
        const bool canEdit = OutlinerCanEditSelection(*panel);
        actionMenu_.enabled[static_cast<int>(OutlinerAction::AddObject)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::NewCollection)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::SetChildObject)] =
            !actionMenu_.parentChildIds.empty() && actionMenu_.parentTargetId >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Copy)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Cut)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Paste)] =
            !outlinerClipboard_.Empty();
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Rename)] =
            OutlinerRenameTarget(*panel) >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Delete)] = canEdit;
        (void)state;
        return;
    }
    if (sceneMenu) {
        if (outlinerParentMenu) {
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = !actionMenu_.parentChildIds.empty() &&
                                         actionMenu_.parentTargetId >= 0;
            }
            return;
        }
        for (int i = 0; i < count; ++i) {
            actionMenu_.enabled[i] = true;
        }
        if (actionMenu_.kind == ContextMenuKind::Scene) {
            // Unavailable shade actions are omitted from the menu entirely
            // (ContextMenuItemCount / ContextMenuLabel), so every visible
            // entry is enabled.
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = true;
            }
        }
        return;
    }
    const VisibleRow* selected = SelectedExplorerRow(*panel);
    const std::vector<std::filesystem::path> selectedPaths = SelectedExplorerPaths(*panel);
    const bool canEdit = !selectedPaths.empty();
    const bool canRename = SelectedExplorerRows(*panel).size() == 1 && selected &&
                           !selected->root;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFile)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFolder)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Copy)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Cut)] = canEdit;
    bool canPaste = false;
    if (!clipboardPaths_.empty() && panel->explorer.rootValid) {
        const std::filesystem::path targetDirectory = ExplorerTargetDirectory(*panel);
        for (const std::filesystem::path& source : clipboardPaths_) {
            if (CanPastePathInto(source, targetDirectory, clipboardCut_)) {
                canPaste = true;
                break;
            }
        }
    }
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Paste)] = canPaste;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Rename)] = canRename;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Delete)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Refresh)] = true;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::EditRoot)] =
        panel->explorer.rootValid && selected && selected->root;
}

void EditorWorkspace::UpdateActionMenuInput(const UiInput& input) {
    Panel* panel = FindPanel(actionMenu_.panelId);
    if (!panel) {
        DismissActionMenu();
        return;
    }
    LayoutActionMenu();
    if (!actionMenu_.open) {
        return;
    }
    // Keyboard shortcuts keep working while their context menu is still on
    // screen (for example pressing Ctrl+Alt+M right after opening the
    // outliner menu instead of clicking the entry).
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (MatchesShortcut(input, ShortcutAction::OutlinerNewCollection)) {
            Panel* target = panel;
            const int targetCollection = actionMenu_.contextCollectionId;
            DismissActionMenu();
            if (target) {
                (void)AddOutlinerNewCollection(*target, targetCollection);
            }
            return;
        }
        if (MatchesShortcut(input, ShortcutAction::OutlinerAddObject)) {
            Panel* target = panel;
            const float x = mouseX_;
            const float y = mouseY_;
            DismissActionMenu();
            if (target) {
                OpenOutlinerObjectMenu(*target, x, y);
            }
            return;
        }
    } else if (actionMenu_.kind == ContextMenuKind::Explorer) {
        if (MatchesShortcut(input, ShortcutAction::ExplorerNewFile) ||
            MatchesShortcut(input, ShortcutAction::ExplorerNewFolder)) {
            const bool newFile = MatchesShortcut(input, ShortcutAction::ExplorerNewFile);
            Panel* target = panel;
            DismissActionMenu();
            if (target) {
                (void)StartExplorerAction(*target, newFile ? ExplorerAction::NewFile
                                                           : ExplorerAction::NewFolder);
            }
            return;
        }
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        DismissActionMenu();
        return;
    }
    const float mx = input.mouseX;
    const float my = input.mouseY;
    auto inside = [&](const Rect& rect) {
        return rect.w > 0.0f && rect.h > 0.0f && rect.contains(mx, my);
    };
    const bool hasSubmenus = actionMenu_.kind == ContextMenuKind::Scene ||
                             actionMenu_.kind == ContextMenuKind::SceneAdd ||
                             actionMenu_.kind == ContextMenuKind::Outliner;
    if (hasSubmenus) {
        int desiredParent = -1;
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (ContextMenuItemHasSubmenu(i) && inside(actionMenu_.items[i])) {
                desiredParent = i;
                break;
            }
        }
        if (actionMenu_.submenuOpen && actionMenu_.submenuParentItem >= 0 &&
            actionMenu_.submenuParentItem < ContextMenuItemCount()) {
            const Rect anchor = actionMenu_.items[actionMenu_.submenuParentItem];
            const Rect submenu = actionMenu_.submenuRect;
            const bool overSub = inside(submenu);
            // Corridor between the hovered primary row and the submenu.
            // The submenu may open on either side of the primary menu, so
            // the bridge has to start at the submenu's real edge instead of
            // assuming it is always on the right. Otherwise the gap between
            // a left-hand submenu and the primary menu belongs to neither
            // rect, and the submenu closes just before the pointer reaches it.
            bool overBridge = false;
            if (submenu.w > 0.0f && submenu.h > 0.0f && anchor.w > 0.0f) {
                const float yMin = std::min(anchor.y, submenu.y) - S(4.0f);
                const float yMax =
                    std::max(anchor.bottom(), submenu.bottom()) + S(4.0f);
                if (submenu.x >= anchor.right() - S(1.0f)) {
                    overBridge = mx >= anchor.right() - S(6.0f) &&
                                 mx <= submenu.x + S(2.0f) &&
                                 my >= yMin && my <= yMax;
                } else if (submenu.right() <= anchor.x + S(1.0f)) {
                    overBridge = mx >= submenu.right() - S(2.0f) &&
                                 mx <= anchor.x + S(6.0f) &&
                                 my >= yMin && my <= yMax;
                }
            }
            const bool overChild =
                actionMenu_.childOpen && inside(actionMenu_.childRect);
            if (overSub || overBridge || overChild) {
                desiredParent = actionMenu_.submenuParentItem;
            }
        }
        if (desiredParent >= 0) {
            if (!actionMenu_.submenuOpen ||
                actionMenu_.submenuParentItem != desiredParent) {
                actionMenu_.submenuOpen = true;
                actionMenu_.submenuParentItem = desiredParent;
                actionMenu_.pressedSubmenuItem = -1;
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.submenuOpen) {
            actionMenu_.submenuOpen = false;
            actionMenu_.submenuParentItem = -1;
            actionMenu_.pressedSubmenuItem = -1;
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
        // Third level: the four light types under the 光源 category entry of
        // the object chooser.
        if (actionMenu_.submenuOpen && ContextMenuSubmenuCount() > 0) {
            int desiredChildParent = -1;
            if (actionMenu_.childOpen && actionMenu_.childParentSubItem >= 0 &&
                actionMenu_.childParentSubItem < ContextMenuSubmenuCount()) {
                const Rect anchor = actionMenu_.submenuItems[actionMenu_.childParentSubItem];
                const bool overChild = inside(actionMenu_.childRect);
                const bool verticalOverlap =
                    my >= std::min(anchor.y, actionMenu_.childRect.y) - S(4.0f) &&
                    my <= std::max(anchor.bottom(), actionMenu_.childRect.bottom()) + S(4.0f);
                const bool horizontalBridge =
                    actionMenu_.childRect.x >= actionMenu_.submenuRect.right() - S(1.0f)
                        ? (mx >= actionMenu_.submenuRect.right() - S(6.0f) &&
                           mx <= actionMenu_.childRect.x + S(2.0f))
                        : (mx <= actionMenu_.submenuRect.x + S(6.0f) &&
                           mx >= actionMenu_.childRect.right() - S(2.0f));
                if (overChild || (verticalOverlap && horizontalBridge)) {
                    desiredChildParent = actionMenu_.childParentSubItem;
                }
            }
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (ContextMenuSubmenuItemHasChild(i) && inside(actionMenu_.submenuItems[i])) {
                    desiredChildParent = i;
                    break;
                }
            }
            if (desiredChildParent >= 0) {
                if (!actionMenu_.childOpen ||
                    actionMenu_.childParentSubItem != desiredChildParent) {
                    actionMenu_.childOpen = true;
                    actionMenu_.childParentSubItem = desiredChildParent;
                    actionMenu_.pressedChildItem = -1;
                    LayoutActionMenu();
                }
            } else if (actionMenu_.childOpen) {
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.childOpen) {
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
    }
    if (input.mousePressed) {
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        actionMenu_.dismissPressed = !inPrimary && !inSubmenu && !inChild;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        if (inChild) {
            for (int i = 0; i < ContextMenuChildCount(); ++i) {
                if (inside(actionMenu_.childItems[i])) {
                    actionMenu_.pressedChildItem = i;
                    break;
                }
            }
        } else if (inSubmenu) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (inside(actionMenu_.submenuItems[i])) {
                    if (ContextMenuSubmenuItemHasChild(i)) {
                        // Clicking 光源 opens its right-hand light flyout.
                        actionMenu_.childOpen = true;
                        actionMenu_.childParentSubItem = i;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedSubmenuItem = i;
                    }
                    break;
                }
            }
        } else if (inPrimary) {
            for (int i = 0; i < ContextMenuItemCount(); ++i) {
                if (inside(actionMenu_.items[i])) {
                    if (ContextMenuItemHasSubmenu(i)) {
                        // Clicking a submenu entry opens its right-hand flyout.
                        actionMenu_.submenuOpen = true;
                        actionMenu_.submenuParentItem = i;
                        actionMenu_.pressedSubmenuItem = -1;
                        actionMenu_.childOpen = false;
                        actionMenu_.childParentSubItem = -1;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedItem = i;
                    }
                    break;
                }
            }
        }
    }
    if (input.mouseReleased) {
        const bool dismissPressed = actionMenu_.dismissPressed;
        const int pressedItem = actionMenu_.pressedItem;
        const int pressedSubmenuItem = actionMenu_.pressedSubmenuItem;
        const int pressedChildItem = actionMenu_.pressedChildItem;
        actionMenu_.dismissPressed = false;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        if (dismissPressed && !inPrimary && !inSubmenu && !inChild) {
            DismissActionMenu();
            return;
        }
        if (pressedChildItem >= 0 && pressedChildItem < ContextMenuChildCount() &&
            actionMenu_.childItems[pressedChildItem].contains(mx, my) &&
            actionMenu_.childEnabled[pressedChildItem]) {
            // Child menu entries: 光源 lists the four lights (choices 1..4),
            // 形状 lists 正方体 (choice 5) and 球体 (choice 6).
            const int choice =
                actionMenu_.childParentSubItem == 2
                    ? (pressedChildItem == 0 ? 5 : (pressedChildItem == 1 ? 6 : -1))
                    : 1 + pressedChildItem;
            const int targetCollection = actionMenu_.contextCollectionId;
            Panel* targetPanel = FindPanel(actionMenu_.panelId);
            DismissActionMenu();
            if (targetPanel && choice >= 0) {
                ExecuteSceneAdd(*targetPanel, targetCollection, choice);
            }
            return;
        }
        if (pressedSubmenuItem >= 0 && pressedSubmenuItem < ContextMenuSubmenuCount() &&
            actionMenu_.submenuItems[pressedSubmenuItem].contains(mx, my) &&
            actionMenu_.submenuEnabled[pressedSubmenuItem]) {
            const ContextMenuKind kind = actionMenu_.kind;
            const int parentItem = actionMenu_.submenuParentItem;
            if (kind == ContextMenuKind::SceneAdd) {
                // Ctrl+Alt+N opens the object chooser: 光源 directly lists the
                // four lights and 形状 directly lists 正方体 / 球体.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                int choice = -1;
                if (parentItem == 1) {
                    choice = pressedSubmenuItem >= 0 && pressedSubmenuItem < 4
                                 ? 1 + pressedSubmenuItem
                                 : -1;
                } else if (parentItem == 2) {
                    choice = pressedSubmenuItem == 0
                                 ? 5
                                 : (pressedSubmenuItem == 1 ? 6 : -1);
                }
                DismissActionMenu();
                if (targetPanel && choice >= 0) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, choice);
                }
            } else if (kind == ContextMenuKind::Scene ||
                       (kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::AddObject))) {
                // Object chooser submenu: entry 0 is 空物体 and entry 3 is the
                // ungrouped 相机. Entries 1 (光源) and 2 (形状) are handled by
                // the child flyout above.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel && (pressedSubmenuItem == 0 || pressedSubmenuItem == 3)) {
                    ExecuteSceneAdd(*targetPanel, targetCollection,
                                    pressedSubmenuItem == 0 ? 0 : 7);
                }
            } else if ((kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::SetChildObject)) ||
                       kind == ContextMenuKind::OutlinerParent) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedSubmenuItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        switch (actionMenu_.kind) {
        case ContextMenuKind::Scene: {
            const int count = ContextMenuItemCount();
            bool canSmooth = false;
            bool canFlatten = false;
            SceneContextShadeState(canSmooth, canFlatten);
            if (pressedItem >= 1 && pressedItem < count &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                if (pressedItem == count - 1) {
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (onOpenSceneSettings) {
                        onOpenSceneSettings(targetPanel);
                    }
                    return;
                }
                if (pressedItem >= 3) {
                    const bool smooth = canSmooth && pressedItem == 3;
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (Panel* target = FindPanel(targetPanel)) {
                        (void)SetSelectedSceneObjectsSmoothShading(target->id, smooth);
                    }
                    return;
                }
                // "追加" and "关联" remain placeholders.
                DismissActionMenu();
            }
            return;
        }
        case ContextMenuKind::SceneAdd: {
            if ((pressedItem == 0 || pressedItem == 3) && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, pressedItem == 0 ? 0 : 7);
                }
            }
            return;
        }
        case ContextMenuKind::Outliner: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const OutlinerAction action = static_cast<OutlinerAction>(pressedItem);
                DismissActionMenu();
                if (Panel* targetPanel = FindPanel(panel->id)) {
                    ExecuteOutlinerAction(*targetPanel, action);
                }
            }
            return;
        }
        case ContextMenuKind::OutlinerParent: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        case ContextMenuKind::SceneDrop: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                DismissActionMenu();
            }
            return;
        }
        case ContextMenuKind::Explorer:
            break;
        }
        if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
            actionMenu_.items[pressedItem].contains(mx, my) &&
            actionMenu_.enabled[pressedItem]) {
            const ExplorerAction action = static_cast<ExplorerAction>(pressedItem);
            DismissActionMenu();
            ExecuteExplorerAction(*panel, action);
        }
    }
}

void EditorWorkspace::ExecuteExplorerAction(Panel& panel, ExplorerAction action) {
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    if (action == ExplorerAction::Refresh) {
        RefreshExplorer(panel);
        return;
    }
    if (action == ExplorerAction::Copy || action == ExplorerAction::Cut) {
        CopyOrCutExplorerSelection(panel, action == ExplorerAction::Cut);
        return;
    }
    if (action == ExplorerAction::Paste) {
        PasteExplorerClipboard(panel);
        return;
    }
    StartExplorerAction(panel, action);
}

bool EditorWorkspace::StartExplorerAction(Panel& panel, ExplorerAction action) {
    switch (action) {
    case ExplorerAction::NewFile:
        return StartInlineNewEntry(panel, InlineEditKind::NewFile);
    case ExplorerAction::NewFolder:
        return StartInlineNewEntry(panel, InlineEditKind::NewFolder);
    case ExplorerAction::Rename:
        return StartInlineRename(panel);
    case ExplorerAction::Delete:
        DeleteExplorerSelection(panel, false);
        return true;
    case ExplorerAction::Copy:
    case ExplorerAction::Cut:
    case ExplorerAction::Paste:
    case ExplorerAction::Refresh:
        break;
    case ExplorerAction::EditRoot:
        return StartInlineRootEdit(panel);
    case ExplorerAction::Count:
        break;
    }
    return false;
}

int EditorWorkspace::InlineEditRowIndex(const Panel& panel) const {
    if (inlineEdit_.kind == InlineEditKind::None || inlineEdit_.panelId != panel.id ||
        panel.type != PanelType::FileExplorer) {
        return -1;
    }
    const auto& rows = panel.explorer.rows;
    if (inlineEdit_.kind == InlineEditKind::EditRoot) {
        return panel.explorer.rootValid && !rows.empty() ? 0 : -1;
    }
    if (inlineEdit_.kind == InlineEditKind::NewFile ||
        inlineEdit_.kind == InlineEditKind::NewFolder) {
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            if (rows[i].pendingCreate) {
                return i;
            }
        }
        return -1;
    }
    const std::wstring key = inlineEdit_.targetPath.wstring();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (!rows[i].pendingCreate && rows[i].key == key) {
            return i;
        }
    }
    return -1;
}

Rect EditorWorkspace::ExplorerInlineEditRect(const Panel& panel, int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(panel.explorer.rows.size())) {
        return {};
    }
    const VisibleRow& row = panel.explorer.rows[rowIndex];
    const Rect rowRect = ExplorerRowRect(panel.id, rowIndex);
    const float indentX = rowRect.x + S(kExplorerBaseIndent) +
                          static_cast<float>(row.depth) * S(kExplorerIndent);
    const float iconX = indentX + S(18.0f);
    const float textX = iconX + S(16.0f) + S(7.0f);
    const float fieldX = textX - S(4.0f);
    float fieldRight = rowRect.right() - S(8.0f);
    if (row.root && panel.closeRect.w > 0.0f) {
        fieldRight = std::min(fieldRight, panel.closeRect.x - S(8.0f));
    }
    const float fieldWidth = std::max(0.0f, fieldRight - fieldX);
    return {fieldX, rowRect.y + S(2.0f), fieldWidth, std::max(0.0f, rowRect.h - S(4.0f))};
}

Rect EditorWorkspace::InlineEditRect() const {
    const Panel* panel = FindPanel(inlineEdit_.panelId);
    if (!panel) {
        return {};
    }
    if (inlineEdit_.kind == InlineEditKind::SceneRename &&
        panel->type == PanelType::SceneEditor) {
        const int row = OutlinerInlineRowIndex(*panel);
        if (row < 0) {
            return {};
        }
        return OutlinerInlineEditRect(*panel, row);
    }
    if (panel->type != PanelType::FileExplorer) {
        return {};
    }
    const int row = InlineEditRowIndex(*panel);
    if (row < 0) {
        return {};
    }
    return ExplorerInlineEditRect(*panel, row);
}

void EditorWorkspace::ClearInlineEdit() { inlineEdit_ = InlineEditState{}; }

void EditorWorkspace::CancelInlineEdit() {
    const int panelId = inlineEdit_.panelId;
    const bool hadPendingRow = inlineEdit_.kind == InlineEditKind::NewFile ||
                               inlineEdit_.kind == InlineEditKind::NewFolder;
    ClearInlineEdit();
    if (hadPendingRow) {
        Panel* panel = FindPanel(panelId);
        if (panel && panel->type == PanelType::FileExplorer) {
            panel->explorer.rowsDirty = true;
            RebuildExplorerRows(*panel);
            ClampExplorerScroll(*panel);
        }
    }
}

bool EditorWorkspace::StartInlineNewEntry(Panel& panel, InlineEditKind kind) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return false;
    }
    const std::filesystem::path targetDirectory = ExplorerTargetDirectory(panel);
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = kind;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = targetDirectory;
    inlineEdit_.text.clear();
    inlineEdit_.SetCaret(0);
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;

    state.expanded.insert(targetDirectory.wstring());
    EnsureDirectoryLoaded(state, targetDirectory);
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    const int row = InlineEditRowIndex(panel);
    if (row < 0) {
        ClearInlineEdit();
        return false;
    }
    EnsureExplorerRowVisible(panel, state.rows[row].key);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    return true;
}

bool EditorWorkspace::StartInlineRename(Panel& panel) {
    const VisibleRow* selected = SelectedExplorerRow(panel);
    if (!selected || selected->root) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::Rename;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = ExplorerRowPath(panel, *selected);
    inlineEdit_.text = selected->name;
    inlineEdit_.SelectAll();
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    EnsureExplorerRowVisible(panel, selected->key);
    return true;
}

bool EditorWorkspace::StartInlineRootEdit(Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || state.root.empty()) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::EditRoot;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = state.root;
    std::string text;
    if (!projectRoot_.empty() &&
        PathIsInsideOrEqualIgnoringCase(state.root, projectRoot_)) {
        // Show the same project-qualified name as the explorer root row
        // (for example "MyProject\src") while editing.
        text = ExplorerRootDisplayName(state.root, projectRoot_);
    }
    if (text.empty()) {
        text = platform::PathToUtf8(state.root);
    }
    inlineEdit_.text = std::move(text);
    inlineEdit_.SelectAll();
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    return true;
}

void EditorWorkspace::SetExplorerRoot(Panel& panel, const std::filesystem::path& root) {
    const std::filesystem::path normalized = NormalizeRoot(root);
    ExplorerState& state = panel.explorer;
    state = ExplorerState{};
    state.root = normalized;
    state.rootKey = state.root.wstring();
    state.rootName = ExplorerRootDisplayName(state.root, projectRoot_);
    std::error_code ec;
    state.hasRoot = !state.root.empty() && std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    if (state.rootValid) {
        state.expanded.insert(state.rootKey);
        EnsureDirectoryLoaded(state, state.root);
    }
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    ClampExplorerScroll(panel);
}

std::vector<std::filesystem::path> EditorWorkspace::PermanentlyDeletePaths(
    Panel& panel, const std::vector<std::filesystem::path>& targets) {
    std::vector<std::filesystem::path> failed;
    for (const std::filesystem::path& target : targets) {
        if (target.empty() || PathIsSame(target, panel.explorer.root)) {
            continue;
        }
        std::error_code ec;
        if (std::filesystem::exists(target, ec)) {
            const bool isDirectory = std::filesystem::is_directory(target, ec);
            if (isDirectory) {
                std::filesystem::remove_all(target, ec);
            } else {
                std::filesystem::remove(target, ec);
            }
            if (ec) {
                LogWarn("Failed to permanently delete '%s': %s",
                        platform::PathToUtf8(target).c_str(), ec.message().c_str());
                failed.push_back(target);
                continue;
            }
        }
        FinishDelete(panel, target);
    }
    return failed;
}

void EditorWorkspace::DeleteExplorerSelection(Panel& panel, bool permanent) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return;
    }
    const std::vector<std::filesystem::path> targets = SelectedExplorerPaths(panel);
    if (targets.empty() || targets.front().empty()) {
        return;
    }
    if (permanent) {
        if (!skipPermanentDeleteWarning_) {
            StartPermanentDeleteModal(panel, targets);
            return;
        }
        (void)PermanentlyDeletePaths(panel, targets);
        return;
    }
    std::vector<std::filesystem::path> recycled;
    for (const std::filesystem::path& target : targets) {
        if (target.empty() || PathIsSame(target, state.root)) {
            continue;
        }
        std::error_code existsEc;
        if (std::filesystem::exists(target, existsEc)) {
            const bool moved = recycleBinHandler_ ? recycleBinHandler_(target)
                                                   : platform::MoveToRecycleBin(target);
            if (!moved) {
                LogWarn("Failed to move '%s' to the Recycle Bin",
                        platform::PathToUtf8(target).c_str());
                continue;
            }
        }
        recycled.push_back(target);
    }
    for (const std::filesystem::path& target : recycled) {
        FinishDelete(panel, target);
    }
}

void EditorWorkspace::StartPermanentDeleteModal(
    Panel& panel, const std::vector<std::filesystem::path>& targets) {
    if (targets.empty() || targets.front().empty()) {
        return;
    }
    ModalState modal;
    modal.kind = ModalKind::PermanentDeleteConfirm;
    modal.panelId = panel.id;
    modal.targetPaths = targets;
    modal.title = "永久删除";
    if (targets.size() == 1) {
        const VisibleRow* selected = SelectedExplorerRow(panel);
        if (selected && !selected->root) {
            modal.description =
                selected->isDirectory
                    ? "确定要永久删除文件夹 “" + selected->name + "” 及其中的所有内容吗？"
                    : "确定要永久删除文件 “" + selected->name + "” 吗？";
        } else {
            const std::string name = platform::PathToUtf8(targets.front().filename());
            std::error_code ec;
            const bool isDirectory = std::filesystem::is_directory(targets.front(), ec);
            modal.description =
                isDirectory
                    ? "确定要永久删除文件夹 “" + name + "” 及其中的所有内容吗？"
                    : "确定要永久删除文件 “" + name + "” 吗？";
        }
    } else {
        modal.description =
            "确定要永久删除选中的 " + std::to_string(targets.size()) + " 个项目吗？";
    }
    modal.detail = "此操作无法撤销。";
    modal.confirmLabel = "永久删除";
    modal.danger = true;
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
}

void EditorWorkspace::CloseModal() {
    modal_ = ModalState{};
    modalPressed_ = ModalButton::None;
}

void EditorWorkspace::LayoutModal() {
    if (modal_.kind == ModalKind::None) {
        return;
    }
    const Rect area = WorkArea();
    const float dialogWidth = std::min(S(modal_.kind == ModalKind::UnsavedSceneChanges ||
                                                modal_.kind == ModalKind::UnsavedCodeChanges
                                            ? 480.0f
                                            : 440.0f),
                                       std::max(S(260.0f), area.w - S(24.0f)));
    const float dialogHeight =
        std::min(S(196.0f), std::max(S(176.0f), area.h - S(16.0f)));
    modal_.dialogRect = {area.x + (area.w - dialogWidth) * 0.5f,
                         area.y + std::max(S(8.0f), (area.h - dialogHeight) * 0.5f),
                         dialogWidth, dialogHeight};
    const Rect& dialog = modal_.dialogRect;
    const float padding = S(20.0f);
    modal_.titleRect = {dialog.x + padding, dialog.y + S(16.0f), dialog.w - padding * 2.0f,
                        S(24.0f)};
    modal_.descRect = {dialog.x + padding, modal_.titleRect.bottom() + S(2.0f),
                       dialog.w - padding * 2.0f, S(24.0f)};
    modal_.errorRect = {dialog.x + padding, modal_.descRect.bottom() + S(2.0f),
                        dialog.w - padding * 2.0f, S(18.0f)};
    modal_.checkboxRect = {dialog.x + padding, modal_.errorRect.bottom() + S(6.0f),
                           S(200.0f), S(24.0f)};
    const float buttonHeight = S(32.0f);
    const float buttonY = dialog.bottom() - padding - buttonHeight;
    const float confirmWidth = S(96.0f);
    const float cancelWidth = S(72.0f);
    const float gap = S(10.0f);
    modal_.confirmRect = {dialog.right() - padding - confirmWidth, buttonY, confirmWidth,
                          buttonHeight};
    modal_.discardRect = {};
    if (modal_.kind == ModalKind::UnsavedSceneChanges ||
        modal_.kind == ModalKind::UnsavedCodeChanges) {
        const float discardWidth = S(88.0f);
        modal_.discardRect = {modal_.confirmRect.x - gap - discardWidth, buttonY, discardWidth,
                              buttonHeight};
        modal_.cancelRect = {modal_.discardRect.x - gap - cancelWidth, buttonY, cancelWidth,
                             buttonHeight};
    } else {
        modal_.cancelRect = {modal_.confirmRect.x - gap - cancelWidth, buttonY, cancelWidth,
                             buttonHeight};
    }
}

void EditorWorkspace::UpdateModalInput(const UiInput& input) {
    LayoutModal();
    const bool unsavedPrompt = modal_.kind == ModalKind::UnsavedSceneChanges ||
                               modal_.kind == ModalKind::UnsavedCodeChanges;
    if (input.mousePressed) {
        if (modal_.confirmRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Confirm;
        } else if (modal_.cancelRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Cancel;
        } else if (unsavedPrompt && modal_.discardRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Discard;
        } else if (!unsavedPrompt &&
                   modal_.checkboxRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Checkbox;
        } else if (!modal_.dialogRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Outside;
        } else {
            modalPressed_ = ModalButton::None;
        }
    }
    if (input.mouseReleased) {
        const ModalButton pressed = modalPressed_;
        modalPressed_ = ModalButton::None;
        if (pressed == ModalButton::Confirm &&
            modal_.confirmRect.contains(input.mouseX, input.mouseY)) {
            ConfirmModal();
            return;
        }
        if (pressed == ModalButton::Cancel &&
            modal_.cancelRect.contains(input.mouseX, input.mouseY)) {
            CloseModal();
            return;
        }
        if (pressed == ModalButton::Discard &&
            modal_.discardRect.contains(input.mouseX, input.mouseY)) {
            DiscardModal();
            return;
        }
        if (pressed == ModalButton::Checkbox &&
            !unsavedPrompt &&
            modal_.checkboxRect.contains(input.mouseX, input.mouseY)) {
            modal_.skipChecked = !modal_.skipChecked;
            return;
        }
        if (pressed == ModalButton::Outside &&
            !modal_.dialogRect.contains(input.mouseX, input.mouseY)) {
            CloseModal();
            return;
        }
    }
    if (input.keys.empty() && input.chars.empty()) {
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseModal();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        ConfirmModal();
        return;
    }
    if (!unsavedPrompt && ContainsKey(input, GLFW_KEY_SPACE)) {
        modal_.skipChecked = !modal_.skipChecked;
        return;
    }
}

void EditorWorkspace::ConfirmModal() {
    if (modal_.kind == ModalKind::UnsavedCodeChanges) {
        const bool exitRequest = modal_.panelId < 0;
        const int panelId = modal_.panelId;
        const int tabIndex = modal_.codeTabIndex;
        bool allSaved = true;
        if (exitRequest) {
            for (auto& panel : panels_) {
                if (panel->type == PanelType::CodeEditor && panel->code &&
                    !SaveCodePanelTabs(*panel)) {
                    allSaved = false;
                }
            }
        } else if (Panel* target = FindPanel(panelId)) {
            if (target->type != PanelType::CodeEditor || !target->code) {
                CloseModal();
                return;
            }
            allSaved = SaveCodePanelTabs(*target, tabIndex >= 0 ? tabIndex : -1);
        }
        if (!allSaved) {
            modal_.error = "保存失败（请检查文件是否可写）";
            LayoutModal();
            return;
        }
        CloseModal();
        if (exitRequest) {
            PersistSceneEditorCamerasOnExit();
            exitApproved_ = true;
            return;
        }
        if (Panel* target = FindPanel(panelId)) {
            if (target->type == PanelType::CodeEditor && target->code) {
                if (tabIndex >= 0) {
                    target->code->ForceCloseTab(tabIndex);
                    RenumberTitles();
                    ComputeLayout();
                } else {
                    ClosePanelInternal(panelId);
                }
            }
        }
        return;
    }
    if (modal_.kind == ModalKind::UnsavedSceneChanges) {
        const bool exitRequest = modal_.panelId < 0;
        std::vector<int> targets;
        if (exitRequest) {
            for (const auto& panel : panels_) {
                if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                    panel->scene.loaded && panel->scene.dirty) {
                    targets.push_back(panel->id);
                }
            }
        } else if (FindPanel(modal_.panelId)) {
            targets.push_back(modal_.panelId);
        }
        bool allSaved = true;
        for (int panelId : targets) {
            Panel* target = FindPanel(panelId);
            if (!target || target->type != PanelType::SceneEditor ||
                target->scenePath.empty() || !target->scene.loaded) {
                continue;
            }
            if (target->scene.dirty && !SaveScenePanel(*target)) {
                allSaved = false;
            }
        }
        if (!allSaved) {
            modal_.error = "保存失败（请检查文件是否可写）";
            LayoutModal();
            return;
        }
        const int panelId = modal_.panelId;
        CloseModal();
        if (exitRequest) {
            PersistSceneEditorCamerasOnExit();
            if (HasDirtyCodePanels()) {
                StartUnsavedCodeExitModal();
            } else {
                exitApproved_ = true;
            }
        } else if (panelId >= 0) {
            ClosePanelInternal(panelId);
        }
        return;
    }
    if (modal_.kind != ModalKind::PermanentDeleteConfirm) {
        CloseModal();
        return;
    }
    Panel* panel = FindPanel(modal_.panelId);
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid ||
        modal_.targetPaths.empty()) {
        CloseModal();
        return;
    }
    if (modal_.skipChecked && !skipPermanentDeleteWarning_) {
        skipPermanentDeleteWarning_ = true;
        SavePreferences();
    }
    const std::vector<std::filesystem::path> failed =
        PermanentlyDeletePaths(*panel, modal_.targetPaths);
    if (!failed.empty()) {
        modal_.targetPaths = failed;
        modal_.error = "删除失败（请检查权限或文件是否被占用）";
        LayoutModal();
        return;
    }
    CloseModal();
}

void EditorWorkspace::DiscardModal() {
    if (modal_.kind == ModalKind::UnsavedCodeChanges) {
        const int panelId = modal_.panelId;
        const int tabIndex = modal_.codeTabIndex;
        CloseModal();
        if (panelId < 0) {
            PersistSceneEditorCamerasOnExit();
            exitApproved_ = true;
            return;
        }
        if (Panel* target = FindPanel(panelId)) {
            if (target->type == PanelType::CodeEditor && target->code) {
                if (tabIndex >= 0) {
                    target->code->ForceCloseTab(tabIndex);
                    RenumberTitles();
                    ComputeLayout();
                } else {
                    ClosePanelInternal(panelId);
                }
            }
        }
        return;
    }
    if (modal_.kind != ModalKind::UnsavedSceneChanges) {
        CloseModal();
        return;
    }
    const int panelId = modal_.panelId;
    CloseModal();
    if (panelId < 0) {
        // Unsaved document edits are discarded, but the observation camera
        // is view state and is still stored for the next open.
        PersistSceneEditorCamerasOnExit();
        if (HasDirtyCodePanels()) {
            StartUnsavedCodeExitModal();
        } else {
            exitApproved_ = true;
        }
    } else {
        ClosePanelInternal(panelId);
    }
}

TextEditLimits EditorWorkspace::InlineEditLimits() const {
    TextEditLimits limits;
    limits.maxCodepoints = inlineEdit_.kind == InlineEditKind::EditRoot
                               ? kMaxRootPathCodepoints
                               : kMaxEntryNameCodepoints;
    limits.tabToSpace = false;
    return limits;
}

size_t EditorWorkspace::InlineEditCaretFromMouse(float mouseX) const {
    const Rect field = InlineEditRect();
    if (field.w <= 0.0f || field.h <= 0.0f) {
        return inlineEdit_.caret;
    }
    const int inputPx = Px(13.0f);
    const float padX = S(5.0f);
    const float local = mouseX - field.x - padX + inlineEdit_.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < inlineEdit_.text.size()) {
        const size_t next = Utf8NextIndex(inlineEdit_.text, index);
        const float width =
            fonts_.MeasurePrefix(inlineEdit_.text, next, kFaceRegular, inputPx);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void EditorWorkspace::RefreshInlineEditScroll() {
    const Rect field = InlineEditRect();
    if (field.w <= 0.0f || field.h <= 0.0f) {
        inlineEdit_.scrollX = 0.0f;
        return;
    }
    const int inputPx = Px(13.0f);
    const float padX = S(5.0f);
    const float maxWidth = std::max(0.0f, field.w - padX * 2.0f);
    const float caretX =
        fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret, kFaceRegular, inputPx);
    if (caretX - inlineEdit_.scrollX > maxWidth) {
        inlineEdit_.scrollX = caretX - maxWidth;
    } else if (caretX - inlineEdit_.scrollX < 0.0f) {
        inlineEdit_.scrollX = caretX;
    }
    const float textWidth = fonts_.Measure(inlineEdit_.text, kFaceRegular, inputPx);
    const float maxScroll = std::max(0.0f, textWidth - maxWidth);
    inlineEdit_.scrollX = std::clamp(inlineEdit_.scrollX, 0.0f, maxScroll);
}

void EditorWorkspace::UpdateInlineEditInput(const UiInput& input) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }

    if (input.mousePressed || input.mousePressedRight) {
        const Rect field = InlineEditRect();
        if (!input.mousePressedRight && field.w > 0.0f && field.h > 0.0f &&
            field.contains(input.mouseX, input.mouseY)) {
            const size_t clicked = InlineEditCaretFromMouse(input.mouseX);
            if (input.shift) {
                inlineEdit_.caret = clicked;
            } else {
                inlineEdit_.SetCaret(clicked);
            }
            inlineEdit_.blinkStart = time_;
            inlineEdit_.mouseSelecting = true;
            RefreshInlineEditScroll();
            return;
        }
        inlineEdit_.mouseSelecting = false;
        ConfirmInlineEdit(true);
        return;
    }

    if (input.mouseReleased) {
        inlineEdit_.mouseSelecting = false;
    }
    if (inlineEdit_.mouseSelecting && input.mouseDown) {
        inlineEdit_.caret = InlineEditCaretFromMouse(input.mouseX);
        inlineEdit_.blinkStart = time_;
    }

    if (input.keys.empty() && input.chars.empty()) {
        RefreshInlineEditScroll();
        return;
    }
    if (inlineEdit_.kind == InlineEditKind::SceneRename &&
        MatchesShortcut(input, ShortcutAction::Save)) {
        const int panelId = inlineEdit_.panelId;
        ConfirmInlineEdit(false);
        if (inlineEdit_.kind == InlineEditKind::None) {
            if (Panel* target = FindPanel(panelId)) {
                (void)SaveScenePanel(*target);
            }
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        inlineEdit_.mouseSelecting = false;
        CancelInlineEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        inlineEdit_.mouseSelecting = false;
        ConfirmInlineEdit(false);
        return;
    }

    const std::string beforeText = inlineEdit_.text;
    const size_t beforeCaret = inlineEdit_.caret;
    const size_t beforeAnchor = inlineEdit_.anchor;
    const TextEditLimits limits = InlineEditLimits();
    bool changed = TextEditHandleKeys(inlineEdit_, input, limits);
    changed = TextEditHandleChars(inlineEdit_, input, limits) || changed;
    if (inlineEdit_.text != beforeText || inlineEdit_.caret != beforeCaret ||
        inlineEdit_.anchor != beforeAnchor) {
        inlineEdit_.blinkStart = time_;
    }
    if (changed) {
        inlineEdit_.error.clear();
    }
    RefreshInlineEditScroll();
}

void EditorWorkspace::FinishNewEntry(Panel& panel, const std::filesystem::path& target,
                                     const std::filesystem::path& directory) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    state.expanded.insert(directory.wstring());
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    SetExplorerSelectionPaths(panel, {target});
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
}

void EditorWorkspace::FinishRename(Panel& panel, const std::filesystem::path& oldPath,
                                   const std::filesystem::path& newPath) {
    ExplorerState& state = panel.explorer;
    for (std::filesystem::path& clip : clipboardPaths_) {
        clip = TranslatePathPrefix(clip, oldPath, newPath);
    }
    RenameExplorerSelectionPaths(oldPath, newPath);
    state.cache.clear();
    EraseExpandedPrefix(state.expanded, oldPath);
    if (newPath.has_parent_path()) {
        state.expanded.insert(newPath.parent_path().wstring());
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    const std::wstring newKey = newPath.wstring();
    if (FindExplorerRow(panel, newKey) >= 0) {
        state.selectedKeys.insert(newKey);
        state.selectedKey = newKey;
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = newKey;
        }
    }
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
    SyncCodeTabsForRename(oldPath, newPath);
    SyncScriptPathsForRename(oldPath, newPath);
}

void EditorWorkspace::FinishDelete(Panel& panel, const std::filesystem::path& target) {
    RemoveScriptComponentsForDeletedPaths({target});
    ExplorerState& state = panel.explorer;
    for (auto it = clipboardPaths_.begin(); it != clipboardPaths_.end();) {
        if (PathIsInsideOrEqualIgnoringCase(*it, target)) {
            it = clipboardPaths_.erase(it);
        } else {
            ++it;
        }
    }
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    EraseExplorerSelectionPaths(target);
    state.cache.clear();
    EraseExpandedPrefix(state.expanded, target);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    ClampExplorerScroll(panel);
    RefreshOtherExplorers(panel.id);
    SyncCodeTabsForRemoval(target);
}

void EditorWorkspace::SyncScriptPathsForRename(const std::filesystem::path& oldPath,
                                               const std::filesystem::path& newPath) {
    if (projectRoot_.empty() || oldPath.empty() || newPath.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    if (ec) {
        return;
    }
    const std::filesystem::path oldAbsolute =
        std::filesystem::absolute(oldPath, ec).lexically_normal();
    if (ec) {
        return;
    }
    const std::filesystem::path newAbsolute =
        std::filesystem::absolute(newPath, ec).lexically_normal();
    if (ec) {
        return;
    }
    std::vector<std::filesystem::path> movedScripts;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        bool panelChanged = false;
        for (const SceneObject& snapshot : panel->scene.doc.Objects()) {
            SceneObject* object = panel->scene.doc.FindObject(snapshot.id);
            if (!object) {
                continue;
            }
            for (SceneScriptInstance& script : object->scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path scriptAbsolute =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                const std::filesystem::path mapped =
                    TranslatePathPrefix(scriptAbsolute, oldAbsolute, newAbsolute).lexically_normal();
                if (SamePathIgnoringCase(mapped, scriptAbsolute)) {
                    continue;
                }
                std::error_code relativeEc;
                const std::filesystem::path relative =
                    std::filesystem::relative(mapped, root, relativeEc).lexically_normal();
                if (relativeEc || relative.empty() || relative.begin()->wstring() == L"..") {
                    continue;
                }
                scriptDiskState_.erase(script.path);
                script.path = platform::PathToUtf8(relative.generic_wstring());
                movedScripts.push_back(mapped);
                panelChanged = true;
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
            CommitSceneHistory(*panel, "重命名脚本");
        }
    }
    if (!movedScripts.empty()) {
        HandleSavedScriptFiles(movedScripts);
    }
}

void EditorWorkspace::SyncCodeTabsForRename(const std::filesystem::path& oldPath,
                                            const std::filesystem::path& newPath) {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->NotifyFilesRenamed(oldPath, newPath) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::SyncCodeTabsForRemoval(const std::filesystem::path& path) {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->NotifyFilesRemoved(path) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::PruneCodeFiles() {
    if (time_ - lastCodeFileSyncTime_ < 0.4) {
        return;
    }
    lastCodeFileSyncTime_ = time_;
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->SyncMissingFiles(projectRoot_) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::FinishPaste(Panel& panel, const std::filesystem::path& targetDirectory,
                                  const std::vector<std::filesystem::path>& destinations) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    if (!targetDirectory.empty()) {
        state.expanded.insert(targetDirectory.wstring());
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    SetExplorerSelectionPaths(panel, destinations);
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
}

void EditorWorkspace::PasteExplorerClipboard(Panel& panel) {
    if (panel.type != PanelType::FileExplorer || !panel.explorer.rootValid) {
        return;
    }
    const std::filesystem::path targetDirectory = ExplorerTargetDirectory(panel);
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const uint32_t sequence = platform::ClipboardSequenceNumber();
    const bool internalUnchanged =
        !clipboardPaths_.empty() && sequence == clipboardSequenceAtCopy_;
    const bool systemChangedSinceInternal =
        clipboardSequenceAtCopy_ == 0 || sequence != clipboardSequenceAtCopy_;
    if (!internalUnchanged && systemChangedSinceInternal) {
        const std::vector<std::filesystem::path> external = platform::GetClipboardFilePaths();
        if (!external.empty()) {
            // Files/folders copied or cut in Windows Explorer are pasted as
            // recursive copies with unique names; the system clipboard is
            // left untouched so the user can paste them again.
            clipboardPaths_.clear();
            clipboardCut_ = false;
            clipboardSequenceAtCopy_ = 0;
            const std::vector<std::filesystem::path> sources = TopLevelPaths(external);
            std::vector<std::filesystem::path> destinations;
            for (const std::filesystem::path& rawSource : sources) {
                std::filesystem::path source = rawSource;
                std::error_code absoluteEc;
                const std::filesystem::path absolute =
                    std::filesystem::absolute(source, absoluteEc);
                if (!absoluteEc) {
                    source = absolute.lexically_normal();
                }
                std::error_code sourceEc;
                if (!std::filesystem::exists(source, sourceEc)) {
                    continue;
                }
                if (PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
                    // Never paste a folder into itself or one of its descendants.
                    continue;
                }
                const std::filesystem::path destination =
                    UniqueCopyTarget(source, targetDirectory);
                if (destination.empty()) {
                    continue;
                }
                std::error_code copyEc;
                std::filesystem::copy(source, destination,
                                      std::filesystem::copy_options::recursive, copyEc);
                if (copyEc) {
                    LogWarn("Failed to paste '%s' to '%s': %s",
                            platform::PathToUtf8(source).c_str(),
                            platform::PathToUtf8(destination).c_str(), copyEc.message().c_str());
                    std::error_code cleanupEc;
                    std::filesystem::remove_all(destination, cleanupEc);
                    continue;
                }
                destinations.push_back(destination);
            }
            if (!destinations.empty()) {
                FinishPaste(panel, targetDirectory, destinations);
                LogInfo("Pasted %zu item(s) from the system clipboard into '%s'",
                        destinations.size(), platform::PathToUtf8(targetDirectory).c_str());
            }
            return;
        }
    }
    if (clipboardPaths_.empty()) {
        return;
    }
    const bool cut = clipboardCut_;
    const std::vector<std::filesystem::path> sources = TopLevelPaths(clipboardPaths_);
    std::vector<std::filesystem::path> destinations;
    std::vector<std::filesystem::path> remaining;
    for (const std::filesystem::path& source : sources) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (!CanPastePathInto(source, targetDirectory, cut)) {
            remaining.push_back(source);
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            remaining.push_back(source);
            continue;
        }
        std::error_code opEc;
        if (cut) {
            std::filesystem::rename(source, destination, opEc);
            if (opEc) {
                LogWarn("Failed to move '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                remaining.push_back(source);
                continue;
            }
            for (auto& other : panels_) {
                if (other->type == PanelType::FileExplorer) {
                    EraseExpandedPrefix(other->explorer.expanded, source);
                }
            }
            EraseExplorerSelectionPaths(source);
            SyncCodeTabsForRename(source, destination);
            SyncScriptPathsForRename(source, destination);
        } else {
            std::filesystem::copy(source, destination,
                                  std::filesystem::copy_options::recursive, opEc);
            if (opEc) {
                LogWarn("Failed to copy '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                std::error_code cleanupEc;
                std::filesystem::remove_all(destination, cleanupEc);
                remaining.push_back(source);
                continue;
            }
            remaining.push_back(source);
        }
        destinations.push_back(destination);
    }
    clipboardPaths_ = std::move(remaining);
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    if (!destinations.empty()) {
        FinishPaste(panel, targetDirectory, destinations);
    }
}

void EditorWorkspace::ConfirmInlineEdit(bool blur) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }
    Panel* panel = FindPanel(inlineEdit_.panelId);
    if (inlineEdit_.kind == InlineEditKind::SceneRename) {
        if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            ClearInlineEdit();
            return;
        }
        const int targetId = inlineEdit_.sceneTargetId;
        const std::string newName = inlineEdit_.text;
        std::string previousName;
        if (const SceneObject* object = panel->scene.doc.FindObject(targetId)) {
            previousName = object->name;
        } else if (const SceneCollection* collection = panel->scene.doc.FindCollection(targetId)) {
            previousName = collection->name;
        } else {
            ClearInlineEdit();
            return;
        }
        std::string error;
        bool renamed = false;
        if (panel->scene.doc.FindObject(targetId)) {
            renamed = panel->scene.doc.RenameObject(targetId, newName, error);
        } else {
            renamed = panel->scene.doc.RenameCollection(targetId, newName, error);
        }
        if (!renamed) {
            if (blur) {
                ClearInlineEdit();
            } else {
                inlineEdit_.error = error.empty() ? "重命名失败" : error;
            }
            return;
        }
        ClearInlineEdit();
        const SceneObject* renamedObject = panel->scene.doc.FindObject(targetId);
        const SceneCollection* renamedCollection = panel->scene.doc.FindCollection(targetId);
        const std::string finalName =
            renamedObject ? renamedObject->name
                          : (renamedCollection ? renamedCollection->name : previousName);
        if (finalName != previousName) {
            MarkSceneDirty(*panel);
            panel->scene.rowsDirty = true;
            RebuildOutlinerRows(*panel);
            EnsureOutlinerRowVisible(*panel, targetId);
            // Renaming through the inline outliner editor already committed
            // the new name, so an open name field must not overwrite it with
            // stale text on blur.
            if (propertyEdit_.panelId == panel->id &&
                propertyEdit_.objectId == targetId &&
                propertyEdit_.field == ScenePropertyField::Name) {
                propertyEdit_ = PropertyEditState{};
            }
            CommitSceneHistory(*panel, "重命名");
        }
        (void)panel->scene.lastClickTime;
        return;
    }
    if (!panel || panel->type != PanelType::FileExplorer) {
        ClearInlineEdit();
        return;
    }

    auto fail = [&](std::string message) {
        if (blur) {
            CancelInlineEdit();
        } else {
            inlineEdit_.error = std::move(message);
        }
    };

    const InlineEditKind kind = inlineEdit_.kind;
    if (kind == InlineEditKind::EditRoot) {
        const std::string trimmed = TrimAscii(inlineEdit_.text);
        if (trimmed.empty()) {
            fail("根目录路径不能为空");
            return;
        }
        const std::filesystem::path typed = platform::PathFromUtf8(trimmed);
        if (typed.empty()) {
            fail("根目录路径无效");
            return;
        }
        std::filesystem::path candidate;
        if (typed.is_absolute()) {
            candidate = NormalizeRoot(typed);
        } else {
            // Accept both paths relative to the project root ("src") and the
            // project-qualified form shown in the editor
            // ("MyProject\src", relative to the project's parent folder).
            bool projectQualified = false;
            if (!projectRoot_.empty() && !projectRoot_.filename().empty()) {
                const std::filesystem::path first = *typed.begin();
                if (SamePathIgnoringCase(first, projectRoot_.filename()) &&
                    !projectRoot_.parent_path().empty()) {
                    projectQualified = true;
                }
            }
            candidate = NormalizeRoot(projectQualified ? (projectRoot_.parent_path() / typed)
                                                       : (projectRoot_ / typed));
        }
        if (projectRoot_.empty() ||
            !PathIsInsideOrEqualIgnoringCase(candidate, projectRoot_)) {
            fail("根目录必须位于项目根目录内");
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_directory(candidate, ec)) {
            fail("目标目录不存在");
            return;
        }
        ClearInlineEdit();
        SetExplorerRoot(*panel, candidate);
        return;
    }

    std::string error;
    if (!ValidateEntryName(inlineEdit_.text, error)) {
        fail(std::move(error));
        return;
    }

    const std::filesystem::path namePath = platform::PathFromUtf8(inlineEdit_.text);
    if (kind == InlineEditKind::NewFile || kind == InlineEditKind::NewFolder) {
        const std::filesystem::path directory = inlineEdit_.targetPath;
        std::error_code ec;
        if (directory.empty() || !std::filesystem::is_directory(directory, ec)) {
            fail("目标文件夹不存在");
            return;
        }
        const std::filesystem::path target = directory / namePath;
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        if (kind == InlineEditKind::NewFile) {
            std::ofstream file(target, std::ios::binary);
            if (!file) {
                LogWarn("Failed to create file '%s'", platform::PathToUtf8(target).c_str());
                fail("无法创建文件（请检查名称或权限）");
                return;
            }
        } else if (!std::filesystem::create_directory(target, ec) || ec) {
            LogWarn("Failed to create folder '%s': %s", platform::PathToUtf8(target).c_str(),
                    ec.message().c_str());
            fail("无法创建文件夹（请检查名称或权限）");
            return;
        }
        ClearInlineEdit();
        FinishNewEntry(*panel, target, directory);
        return;
    }

    if (kind == InlineEditKind::Rename) {
        const std::filesystem::path oldPath = inlineEdit_.targetPath;
        std::error_code ec;
        if (!std::filesystem::exists(oldPath, ec)) {
            fail("原文件或文件夹已不存在");
            return;
        }
        const std::filesystem::path newPath = oldPath.parent_path() / namePath;
        if (newPath == oldPath) {
            CancelInlineEdit();
            return;
        }
        if (std::filesystem::exists(newPath, ec) && !SamePathIgnoringCase(oldPath, newPath)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        std::filesystem::rename(oldPath, newPath, ec);
        if (ec) {
            LogWarn("Failed to rename '%s' to '%s': %s", platform::PathToUtf8(oldPath).c_str(),
                    platform::PathToUtf8(newPath).c_str(), ec.message().c_str());
            fail("重命名失败（请检查权限或名称冲突）");
            return;
        }
        ClearInlineEdit();
        FinishRename(*panel, oldPath, newPath);
    }
}

bool EditorWorkspace::ExpandExplorerPathForPreview(int panelId,
                                                   const std::filesystem::path& directory) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }
    ExplorerState& state = panel->explorer;
    state.expanded.insert(directory.wstring());
    EnsureDirectoryLoaded(state, directory);
    RebuildExplorerRows(*panel);
    return true;
}

EditorWorkspace::Panel* EditorWorkspace::ShortcutTargetPanel() {
    // Keyboard shortcuts act on the panel under the pointer first (like
    // Blender editors), falling back to the focused panel. This keeps scene
    // outliner shortcuts working after clicking or right-clicking in another
    // panel (for example an explorer beside the scene editor) without
    // requiring an extra click inside the outliner first.
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::FileExplorer ||
            hovered->type == PanelType::SceneEditor) {
            return hovered;
        }
    }
    return FindPanel(activePanelId_);
}

bool EditorWorkspace::HandleCodeEditorInput(const UiInput& input) {
    if (input.mousePressedRight) {
        return false;
    }
    // A press on a panel divider is a layout drag, never a caret placement or
    // text-selection gesture. Let the splitter handler below start the resize.
    if (input.mousePressed && FindSplitterAt(mouseX_, mouseY_) >= 0) {
        return false;
    }
    Panel* pressedBodyCode = nullptr;
    if (input.mousePressed) {
        Panel* hit = PanelAt(mouseX_, mouseY_);
        if (hit && hit->type == PanelType::CodeEditor && hit->code &&
            CodeBodyRect(*hit).contains(mouseX_, mouseY_)) {
            pressedBodyCode = hit;
        }
    }
    Panel* target = pressedBodyCode ? pressedBodyCode : FindPanel(activePanelId_);
    if (!target || target->type != PanelType::CodeEditor || !target->code) {
        return false;
    }
    if (input.mousePressed && !pressedBodyCode) {
        // The press belongs to another panel or to this panel's drag title row.
        target->code->NotifyFocusLost();
        return false;
    }
    if (pressedBodyCode) {
        activePanelId_ = target->id;
    }
    const bool handled = target->code->Update(input, CodeBodyRect(*target), true);
    if (!handled) {
        return false;
    }
    RenumberTitles();
    ComputeLayout();
    LayoutActionMenu();
    LayoutModal();
    hoverSplitterIndex_ = -1;
    const int dirtyTab = target->code->TakePendingDirtyClose();
    if (dirtyTab >= 0) {
        StartUnsavedCodeModal(*target, dirtyTab);
    }
    cursor_ = target->code->Cursor();
    return true;
}

CursorType EditorWorkspace::Update(const UiInput& input) {
    PollRunProcessLog();
    {
        Panel* focusedPanel = FindPanel(activePanelId_);
        const int focusedSceneId =
            focusedPanel && focusedPanel->type == PanelType::SceneEditor &&
                    focusedPanel->scene.loaded
                ? focusedPanel->id
                : -1;
        if (focusedSceneId != lastFocusedScenePanelId_) {
            lastFocusedScenePanelId_ = focusedSceneId;
            if (focusedSceneId >= 0) {
                RequestPendingScriptSync();
            }
        }
    }
    PollScriptFileChanges(input.time);
    PollExplorerChanges(input.time);
    if (!pendingScriptSyncPaths_.empty()) {
        // Flush as soon as the window and a loaded scene editor are focused,
        // independently of how the panel/window focus transition happened.
        RequestPendingScriptSync();
    }
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    hoverSceneObjectId_ = -1;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            panel->scene.editHover = -1;
            panel->scene.uvHover = -1;
        }
    }
    time_ = input.time;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            RefreshSceneCameraPreview(*panel);
        }
    }
    if (lastFpsTime_ >= 0.0) {
        const double dt = input.time - lastFpsTime_;
        if (dt > 1.0e-4 && dt < 2.0) {
            const float instant = static_cast<float>(1.0 / dt);
            fps_ = fps_ <= 0.0f ? instant : fps_ + (instant - fps_) * 0.15f;
        }
    }
    lastFpsTime_ = input.time;
    if (sceneFly_.active) {
        // The pointer is captured while flying, so absolute cursor coordinates
        // are virtual and unrelated to the UI. Keep the UI anchored where the
        // mode started and consume every event in the navigation handler.
        mouseX_ = sceneFly_.anchorMouseX;
        mouseY_ = sceneFly_.anchorMouseY;
        hoverSceneObjectId_ = -1;
        for (auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor) {
                panel->scene.editHover = -1;
                panel->scene.uvHover = -1;
            }
        }
        UpdateSceneFlyNavigation(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        cursor_ = CursorType::Arrow;
        return cursor_;
    }
    AdvanceSceneViewAnimations(input.time);
    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    UpdateScenePointerWrap(input);
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer && panel->explorer.rowsDirty) {
            RebuildExplorerRows(*panel);
        } else if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            NormalizeSceneMeshEditState(*panel);
            if (panel->scene.rowsDirty) {
                RebuildOutlinerRows(*panel);
            }
            ClampScenePropertiesScroll(*panel);
            ClampOutlinerScroll(*panel);
        }
    }
    LayoutActionMenu();
    LayoutModal();
    AdvanceAnimations(input.time);

    if (inlineEdit_.kind != InlineEditKind::None) {
        UpdateInlineEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (HasScenePropertyEdit()) {
        UpdateScenePropertyEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (propertyPopup_.kind != PropertyPopupKind::None) {
        UpdatePropertyPopupInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (modal_.kind != ModalKind::None) {
        UpdateModalInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (scriptOutputVisible_) {
        const ScriptOutputLayout outputLayout = ComputeScriptOutputLayout();
        if (outputLayout.drawer.contains(input.mouseX, input.mouseY)) {
            UpdateScriptOutputInput(input);
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            cursor_ = (outputLayout.tabCompile.contains(mouseX_, mouseY_) ||
                       outputLayout.tabDebug.contains(mouseX_, mouseY_) ||
                       outputLayout.close.contains(mouseX_, mouseY_))
                          ? CursorType::Hand
                          : CursorType::Arrow;
            return cursor_;
        }
    }

    if (actionMenu_.open) {
        if (input.mousePressedRight) {
            DismissActionMenu();
            if (!TryOpenContextMenu(mouseX_, mouseY_) &&
                !TryOpenOutlinerContextMenu(mouseX_, mouseY_)) {
                (void)TryOpenSceneContextMenu(mouseX_, mouseY_);
            }
        } else {
            UpdateActionMenuInput(input);
        }
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneSubdivide_.active) {
        UpdateSceneSubdivideInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (transformModal_.active) {
        UpdateSceneTransformModal(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneTransformModal(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneExtrudeModal(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneSubdivide(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneFlyNavigation(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        cursor_ = CursorType::Arrow;
        return cursor_;
    }

    if (HandleSceneMeshEditInput(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    HandleSceneViewportInput(input);

    if (ContainsKey(input, GLFW_KEY_ESCAPE) &&
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
         sceneDragPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         activeSplitter_.node != nullptr || activeSceneSplitter_.panelId >= 0 ||
         activeSceneSideSplitter_.panelId >= 0 || activeSceneUvSplitter_.panelId >= 0 ||
         sceneMarquee_.pressed ||
         press_.kind != PressKind::None)) {
        CancelDragState();
    }

    if (press_.kind == PressKind::None && MatchesShortcut(input, ShortcutAction::Save)) {
        Panel* target = nullptr;
        if (Panel* active = FindPanel(activePanelId_)) {
            if (active->type == PanelType::SceneEditor && !active->scenePath.empty() &&
                active->scene.loaded) {
                target = active;
            }
        }
        if (!target) {
            if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
                if (hovered->type == PanelType::SceneEditor && !hovered->scenePath.empty() &&
                    hovered->scene.loaded) {
                    target = hovered;
                }
            }
        }
        if (target) {
            (void)SaveScenePanel(*target);
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            UpdateHoverSplitter();
            UpdateCursor();
            return cursor_;
        }
    }

    // Scene editing history: Ctrl+Z undoes and Ctrl+Y redoes the latest
    // committed edit of the scene editor under the pointer (or the focused
    // one). Text fields and modal transforms consume their own keys first, so
    // these only fire between committed edits.
    if (press_.kind == PressKind::None && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 && outlinerDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr && activeSceneSplitter_.panelId < 0 &&
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        const bool sceneHistoryTarget =
            panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded;
        const bool materialHistoryTarget =
            panel && panel->type == PanelType::MaterialGraph && panel->material;
        if (sceneHistoryTarget || materialHistoryTarget) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::Undo)) {
                handled = UndoSceneHistory(panel->id);
            } else if (MatchesShortcut(input, ShortcutAction::Redo)) {
                handled = RedoSceneHistory(panel->id);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::ExplorerNewFile)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                handled = StartExplorerAction(*panel, ExplorerAction::NewFile);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerNewFolder)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                handled = StartExplorerAction(*panel, ExplorerAction::NewFolder);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerAddObject)) {
                // Like Blender's add menu: choose an object type first; no
                // object is created until an entry is clicked.
                float x = mouseX_;
                float y = mouseY_;
                if (!SceneFullBodyRect(*panel).contains(x, y)) {
                    const Rect outliner = SceneOutlinerRect(*panel);
                    x = outliner.center().x;
                    y = outliner.center().y;
                }
                press_ = PressState{};
                OpenOutlinerObjectMenu(*panel, x, y);
                handled = actionMenu_.open;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerNewCollection)) {
                handled = AddOutlinerNewCollection(*panel, -1) >= 0;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerSetChildObject)) {
                handled = TryOpenOutlinerParentMenu(*panel, mouseX_, mouseY_);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            if (MatchesShortcut(input, ShortcutAction::ExplorerSelectAll)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                SelectAllExplorerRows(*panel);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerCopy)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Copy);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerCut)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Cut);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerPaste)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Paste);
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerSelectAll)) {
                SelectAllOutlinerRows(*panel);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerCopy)) {
                CopyOrCutOutlinerSelection(*panel, false);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerCut)) {
                CopyOrCutOutlinerSelection(*panel, true);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerPaste)) {
                PasteOutlinerClipboard(*panel);
                handled = true;
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::ExplorerRename)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                const VisibleRow* selected = SelectedExplorerRow(*panel);
                if (selected) {
                    if (selected->root) {
                        StartInlineRootEdit(*panel);
                    } else {
                        StartInlineRename(*panel);
                    }
                    handled = inlineEdit_.kind != InlineEditKind::None;
                }
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerDelete, true)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                if (!SelectedExplorerPaths(*panel).empty()) {
                    DeleteExplorerSelection(*panel, input.shift);
                    handled = true;
                }
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerRename)) {
                handled = StartOutlinerRename(*panel, -1);
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerDelete, true)) {
                if (OutlinerCanEditSelection(*panel)) {
                    DeleteOutlinerSelection(*panel);
                    handled = true;
                }
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if ((ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) &&
        !input.ctrl && !input.alt && draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr && press_.kind == PressKind::None &&
        !input.mousePressed && !input.mousePressedRight) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            const VisibleRow* selected = SelectedExplorerRow(*panel);
            if (selected && selected->isDirectory) {
                const std::wstring key = selected->key;
                const int row = FindExplorerRow(*panel, key);
                if (row >= 0) {
                    panel->explorer.typeAheadPrefix.clear();
                    panel->explorer.typeAheadTime = -10000.0;
                    ToggleExplorerRow(*panel, row);
                }
            } else if (selected) {
                const std::filesystem::path path = ExplorerRowPath(*panel, *selected);
                (void)OpenCodeFileInPanel(path);
            }
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            const SceneUiState& state = panel->scene;
            int targetId = -1;
            if (state.activeObject >= 0 && state.selected.count(state.activeObject) > 0) {
                targetId = state.activeObject;
            } else if (state.activeCollection >= 0 &&
                       state.selected.count(state.activeCollection) > 0) {
                targetId = state.activeCollection;
            }
            const int row = targetId >= 0 ? FindOutlinerRow(*panel, targetId) : -1;
            if (row >= 0 && state.rows[row].expandable) {
                panel->scene.typeAheadPrefix.clear();
                panel->scene.typeAheadTime = -10000.0;
                ToggleOutlinerRow(*panel, row);
            }
        }
    }

    if ((ContainsKey(input, GLFW_KEY_UP) || ContainsKey(input, GLFW_KEY_DOWN)) &&
        !input.ctrl && !input.alt && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 && activeSplitter_.node == nullptr &&
        press_.kind == PressKind::None && !input.mousePressed && !input.mousePressedRight) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            for (int key : input.keys) {
                if (key == GLFW_KEY_UP) {
                    HandleExplorerArrowKey(*panel, false, input.shift);
                } else if (key == GLFW_KEY_DOWN) {
                    HandleExplorerArrowKey(*panel, true, input.shift);
                }
            }
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            for (int key : input.keys) {
                if (key == GLFW_KEY_UP) {
                    HandleOutlinerArrowKey(*panel, false, input.shift);
                } else if (key == GLFW_KEY_DOWN) {
                    HandleOutlinerArrowKey(*panel, true, input.shift);
                }
            }
        }
    }

    const bool explorerTypeAheadInput =
        !input.chars.empty() || ContainsKey(input, GLFW_KEY_BACKSPACE) ||
        ContainsKey(input, GLFW_KEY_ESCAPE);
    if (explorerTypeAheadInput && draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr && press_.kind == PressKind::None &&
        !input.mousePressed && !input.mousePressedRight && !input.ctrl && !input.alt) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            HandleExplorerTypeAhead(*panel, input);
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            HandleOutlinerTypeAhead(*panel, input);
        }
    }

    // Material blueprint panels own their pointer/keyboard editing (wires,
    // sliders, text fields, popup menus). A handled event short-circuits the
    // workspace handlers below so the two editors never react to one gesture.
    const bool materialGestureFree =
        draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 && outlinerDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr && activeSceneSplitter_.panelId < 0 &&
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0 &&
        press_.kind == PressKind::None && inlineEdit_.kind == InlineEditKind::None &&
        !HasScenePropertyEdit() &&
        propertyPopup_.kind == PropertyPopupKind::None && modal_.kind == ModalKind::None &&
        !actionMenu_.open && !transformModal_.active;
    if (materialGestureFree) {
        for (auto& materialPanel : panels_) {
            if (materialPanel->type != PanelType::MaterialGraph || !materialPanel->material) {
                continue;
            }
            const Rect materialBody = MaterialBodyArea(materialPanel->rect, materialPanel->headerRect);
            if (input.mousePressed && materialBody.contains(mouseX_, mouseY_)) {
                activePanelId_ = materialPanel->id;
            }
            const bool handled = materialPanel->material->Update(input, materialBody);
            if (handled) {
                RenumberTitles();
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                cursor_ = materialPanel->material->Cursor();
                return cursor_;
            }
        }
        // Saving the blueprint under another file name switches its autosave
        // target; keep the panel title (file name with extension) in sync.
        RenumberTitles();
        if (HandleCodeEditorInput(input)) {
            return cursor_;
        }
    }

    if (input.mousePressedRight) {
        CancelDragState();
        for (auto& panel : panels_) {
            if (panel->type == PanelType::FileExplorer) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
            }
        }
        if (TryOpenContextMenu(mouseX_, mouseY_) ||
            TryOpenOutlinerContextMenu(mouseX_, mouseY_) ||
            TryOpenSceneContextMenu(mouseX_, mouseY_)) {
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            UpdateCursor();
            return cursor_;
        }
    }

    if (input.mousePressed) {
        CancelDragState();
        for (auto& panel : panels_) {
            if (panel->type == PanelType::FileExplorer) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
            }
        }
        const int splitterIndex = FindSplitterAt(mouseX_, mouseY_);
        const int sceneSplitPanel = splitterIndex >= 0 ? -1 : SceneSplitterAt(mouseX_, mouseY_);
        const int sceneSideSplitPanel =
            (splitterIndex >= 0 || sceneSplitPanel >= 0) ? -1
                                                         : SceneHorizontalSplitterAt(mouseX_, mouseY_);
        const int sceneUvSplitPanel =
            (splitterIndex >= 0 || sceneSplitPanel >= 0 || sceneSideSplitPanel >= 0)
                ? -1
                : SceneMaterialUvSplitterAt(mouseX_, mouseY_);
        if (splitterIndex >= 0) {
            activeSplitter_ = splitters_[splitterIndex];
            if (activeSplitter_.horizontal) {
                const float dividerX =
                    activeSplitter_.hit.x + activeSplitter_.hit.w * 0.5f;
                activeSplitter_.grabOffset = mouseX_ - dividerX;
            } else {
                const float dividerY =
                    activeSplitter_.hit.y + activeSplitter_.hit.h * 0.5f;
                activeSplitter_.grabOffset = mouseY_ - dividerY;
            }
        } else if (sceneSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneSplitPanel)) {
                activePanelId_ = panel->id;
                const Rect full = SceneFullBodyRect(*panel);
                const float dividerX =
                    full.x + full.w * ClampSceneViewRatio(*panel, panel->sceneViewRatio);
                activeSceneSplitter_.panelId = panel->id;
                activeSceneSplitter_.grabOffset = mouseX_ - dividerX;
            }
        } else if (sceneSideSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneSideSplitPanel)) {
                activePanelId_ = panel->id;
                const float dividerY = SceneOutlinerRect(*panel).bottom();
                activeSceneSideSplitter_.panelId = panel->id;
                activeSceneSideSplitter_.grabOffset = mouseY_ - dividerY;
            }
        } else if (sceneUvSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneUvSplitPanel)) {
                activePanelId_ = panel->id;
                const Rect dock = SceneMaterialUvPanelRect(*panel);
                activeSceneUvSplitter_.panelId = panel->id;
                activeSceneUvSplitter_.grabOffset = mouseX_ - dock.x;
            }
        } else if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
            activePanelId_ = panel->id;
            if (panel->closeRect.contains(mouseX_, mouseY_)) {
                press_.kind = PressKind::Close;
                press_.panelId = panel->id;
            } else if (panel->headerRect.contains(mouseX_, mouseY_)) {
                press_.kind = PressKind::Header;
                press_.panelId = panel->id;
                headerDragStartX_ = mouseX_;
                headerDragStartY_ = mouseY_;
            } else if (panel->type == PanelType::FileExplorer &&
                       ExplorerTitleRect(*panel).contains(mouseX_, mouseY_)) {
                bool chevronPressed = false;
                if (!panel->explorer.rows.empty() &&
                    panel->explorer.rows[0].isDirectory) {
                    const Rect chevron = ExplorerChevronRect(panel->id, 0);
                    if (!chevron.empty() && chevron.contains(mouseX_, mouseY_)) {
                        press_.kind = PressKind::Chevron;
                        press_.panelId = panel->id;
                        press_.rowKey = panel->explorer.rows[0].key;
                        chevronPressed = true;
                    }
                }
                if (!chevronPressed) {
                    press_.kind = PressKind::ExplorerTitle;
                    press_.panelId = panel->id;
                    press_.rowKey = panel->explorer.rows.empty()
                                        ? std::wstring{}
                                        : panel->explorer.rows[0].key;
                    headerDragStartX_ = mouseX_;
                    headerDragStartY_ = mouseY_;
                }
            } else if (panel->type == PanelType::FileExplorer) {
                HandleExplorerPress(*panel, input);
            } else if (panel->type == PanelType::SceneEditor &&
                       !panel->scenePath.empty() && panel->scene.loaded) {
                if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                    HandleOutlinerPress(*panel, input);
                } else if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                    HandleScenePropertiesPress(*panel, input);
                } else if (SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
                    Vec3 gizmoDir;
                    if (!panel->view.cameraPreview.active &&
                        !SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
                        BeginSceneViewportSelection(*panel, input);
                    }
                }
            }
        }
    }

    if (activeSceneSplitter_.panelId >= 0) {
        if (input.mouseDown) {
            UpdateSceneSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneSplitter_ = SceneSplitterState{};
        }
    }
    if (activeSplitter_.node) {
        if (input.mouseDown) {
            UpdateSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSplitter_ = SplitterHit{};
        }
    }
    if (activeSceneSideSplitter_.panelId >= 0) {
        if (input.mouseDown) {
            UpdateSceneHorizontalSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneSideSplitter_ = SceneSideSplitterState{};
        }
    }
    if (activeSceneUvSplitter_.panelId >= 0) {
        if (input.mouseDown) {
            UpdateSceneMaterialUvSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneUvSplitter_ = SceneSplitterState{};
        }
    }

    if ((press_.kind == PressKind::Header || press_.kind == PressKind::ExplorerTitle) &&
        input.mouseDown) {
        const float dx = mouseX_ - headerDragStartX_;
        const float dy = mouseY_ - headerDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                draggingPanelId_ = panel->id;
                press_ = PressState{};
            }
        }
    }

    if (press_.kind == PressKind::Row && input.mouseDown) {
        const float dx = mouseX_ - rowDragStartX_;
        const float dy = mouseY_ - rowDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                if (panel->type == PanelType::FileExplorer) {
                    const int row = FindExplorerRow(*panel, press_.rowKey);
                    if (row >= 1 &&
                        panel->explorer.selectedKeys.count(press_.rowKey) == 0) {
                        SelectSingleExplorerRow(*panel, row);
                    }
                    draggingFiles_ = SelectedExplorerPaths(*panel);
                    if (!draggingFiles_.empty()) {
                        draggingFilesPanelId_ = panel->id;
                        UpdateFileDropTarget();
                    }
                }
                press_ = PressState{};
            }
        }
    }

    if (press_.kind == PressKind::OutlinerRow && input.mouseDown &&
        outlinerDragPanelId_ < 0) {
        const float dx = mouseX_ - rowDragStartX_;
        const float dy = mouseY_ - rowDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
                    StartOutlinerDrag(*panel);
                }
            }
            press_ = PressState{};
        }
    }

    if (draggingPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateDropTarget();
    }
    if (draggingFilesPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateFileDropTarget();
    }
    if (outlinerDragPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateOutlinerDropTarget();
    }

    UpdateSceneViewportSelection(input);
    if (input.mouseReleased) {
        FinishSceneViewportSelection(input);
    }

    if (std::fabs(input.scrollY) > 0.0001f && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
            if (panel->type == PanelType::FileExplorer) {
                ScrollExplorer(*panel, -input.scrollY * S(64.0f));
            } else if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                       panel->scene.loaded) {
                if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                    ScrollOutliner(*panel, -input.scrollY * S(64.0f));
                } else if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                    ScrollSceneProperties(*panel, -input.scrollY * S(48.0f));
                }
            }
        }
    }

    if (input.mouseReleased) {
        if (activeSceneSplitter_.panelId >= 0) {
            activeSceneSplitter_ = SceneSplitterState{};
            press_ = PressState{};
        } else if (activeSceneSideSplitter_.panelId >= 0) {
            activeSceneSideSplitter_ = SceneSideSplitterState{};
            press_ = PressState{};
        } else if (activeSceneUvSplitter_.panelId >= 0) {
            activeSceneUvSplitter_ = SceneSplitterState{};
            press_ = PressState{};
        } else if (activeSplitter_.node) {
            activeSplitter_ = SplitterHit{};
            press_ = PressState{};
        } else if (draggingPanelId_ >= 0) {
            const int draggedId = draggingPanelId_;
            const int targetId = dropTargetId_;
            const DropZone zone = dropZone_;
            draggingPanelId_ = -1;
            dropTargetId_ = -1;
            dropZone_ = DropZone::None;
            press_ = PressState{};
            if (targetId >= 0 && zone != DropZone::None) {
                PerformDrop(draggedId, targetId, zone);
            }
        } else if (draggingFilesPanelId_ >= 0) {
            const int targetPanelId = fileDropPanelId_;
            const std::filesystem::path targetDir = fileDropDir_;
            const FileDropKind targetKind = fileDropKind_;
            const int targetRendererIndex = fileDropRendererIndex_;
            const int targetObjectId = fileDropObjectId_;
            const int targetNodeId = fileDropNodeId_;
            fileDropPanelId_ = -1;
            fileDropKey_.clear();
            fileDropDir_.clear();
            fileDropKind_ = FileDropKind::None;
            fileDropRendererIndex_ = -1;
            fileDropObjectId_ = -1;
            fileDropNodeId_ = -1;
            Panel* sceneViewDropPanel = nullptr;
            const bool singleSceneFile =
                draggingFiles_.size() == 1 && IsSceneFilePath(draggingFiles_.front());
            if (targetPanelId >= 0) {
                if (Panel* targetPanel = FindPanel(targetPanelId)) {
                    if (targetKind == FileDropKind::SceneRendererMaterial &&
                        targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsMaterialFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                std::string error;
                                if (SetSceneMeshRendererMaterialFile(
                                        targetPanel->id, targetObjectId, targetRendererIndex,
                                        source, &error)) {
                                    activePanelId_ = targetPanel->id;
                                } else {
                                    LogWarn("Could not assign dragged material '%s': %s",
                                            platform::PathToUtf8(source).c_str(), error.c_str());
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::SceneScript &&
                               targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsScriptFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                if (AttachScriptFileToSceneObject(*targetPanel, targetObjectId,
                                                                  source)) {
                                    activePanelId_ = targetPanel->id;
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::MaterialImage &&
                               targetPanel->type == PanelType::MaterialGraph &&
                               targetPanel->material) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsImageFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                std::string error;
                                if (!SetMaterialImagePath(targetPanel->id, targetNodeId, source,
                                                          &error)) {
                                    LogWarn("Could not apply dragged image '%s': %s",
                                            platform::PathToUtf8(source).c_str(), error.c_str());
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::CodePanel &&
                               targetPanel->type == PanelType::CodeEditor &&
                               targetPanel->code) {
                        // Files dragged from the explorer onto a code editor
                        // open as tabs there (the double-click shortcut is
                        // intentionally gone).
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (!std::filesystem::is_regular_file(source, sourceEc)) {
                                continue;
                            }
                            std::string error;
                            if (targetPanel->code->OpenFile(source, &error)) {
                                activePanelId_ = targetPanel->id;
                            } else {
                                LogWarn("Could not open dropped code file '%s': %s",
                                        platform::PathToUtf8(source).c_str(), error.c_str());
                            }
                        }
                    } else if (targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsSceneFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                BindScene(*targetPanel, source);
                                activePanelId_ = targetPanel->id;
                                break;
                            }
                        }
                    } else if (targetPanel->type == PanelType::MaterialGraph) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsMaterialFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                BindMaterialFile(targetPanel->id, source);
                                break;
                            }
                        }
                    } else if (targetPanel->type == PanelType::FileExplorer &&
                               !targetDir.empty()) {
                        PerformFileDrop(*targetPanel, targetDir);
                    }
                }
            } else if (singleSceneFile) {
                // Dropping a scene file on the 3D view opens the append/link
                // menu instead of binding the panel.
                if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
                    if (panel->type == PanelType::SceneEditor &&
                        !panel->scenePath.empty() &&
                        SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
                        sceneViewDropPanel = panel;
                    }
                }
            }
            draggingFilesPanelId_ = -1;
            draggingFiles_.clear();
            press_ = PressState{};
            if (sceneViewDropPanel) {
                activePanelId_ = sceneViewDropPanel->id;
                OpenSceneDropMenu(*sceneViewDropPanel, mouseX_, mouseY_);
            }
        } else if (outlinerDragPanelId_ >= 0) {
            const int dragPanelId = outlinerDragPanelId_;
            const int targetId = outlinerDropTargetId_;
            const bool valid = outlinerDropValid_;
            Panel* dragPanel = FindPanel(dragPanelId);
            int pendingParentId = -1;
            std::vector<int> pendingParentChildren;
            if (valid && dragPanel && dragPanel->type == PanelType::SceneEditor) {
                SceneDocument& doc = dragPanel->scene.doc;
                if (doc.IsObject(targetId)) {
                    // Dropping objects onto an object is "Set Child Object":
                    // show the four Blender modes and bind only after one is
                    // chosen. Nothing changes while the menu is open.
                    const SceneObject* targetObject = doc.FindObject(targetId);
                    for (int id : outlinerDragIds_) {
                        const SceneObject* child = doc.FindObject(id);
                        if (!child || !doc.CanMoveObjectToObject(id, targetId)) {
                            continue;
                        }
                        if (child->parentObjectId == targetId && targetObject &&
                            child->collectionId == targetObject->collectionId) {
                            continue;
                        }
                        pendingParentChildren.push_back(id);
                    }
                    if (!pendingParentChildren.empty()) {
                        pendingParentId = targetId;
                    }
                } else {
                    PerformOutlinerDrop(*dragPanel, targetId);
                }
            }
            outlinerDragPanelId_ = -1;
            outlinerDragIds_.clear();
            outlinerDropTargetId_ = -1;
            outlinerDropValid_ = false;
            press_ = PressState{};
            if (pendingParentId >= 0 && !pendingParentChildren.empty()) {
                if (Panel* targetPanel = FindPanel(dragPanelId)) {
                    OpenOutlinerParentMenu(*targetPanel, mouseX_, mouseY_, pendingParentId,
                                           std::move(pendingParentChildren));
                }
            }
        } else if (press_.kind != PressKind::None) {
            CompletePress(input);
            press_ = PressState{};
        }
    }

    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    LayoutActionMenu();
    LayoutModal();
    UpdateHoverSplitter();
    UpdateSceneViewportHover();
    UpdateCursor();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            RefreshSceneCameraPreview(*panel);
        }
    }
    return cursor_;
}

void EditorWorkspace::Draw(DrawList& drawList) {
    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    drawList.AddRect(WorkArea(), theme_.editorBg);
    for (auto& panel : panels_) {
        DrawPanel(drawList, *panel);
    }
    DrawSplitters(drawList);
    if (draggingPanelId_ >= 0) {
        DrawDragOverlay(drawList);
    }
    if (draggingFilesPanelId_ >= 0) {
        DrawFileDragOverlay(drawList);
    }
    if (outlinerDragPanelId_ >= 0) {
        DrawOutlinerDragOverlay(drawList);
    }
    DrawActionOverlay(drawList);
    DrawScriptOutput(drawList);
    DrawModal(drawList);
}

void EditorWorkspace::DrawPanel(DrawList& drawList, Panel& panel) {
    const Rect& rect = panel.rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    drawList.AddRect(rect, theme_.editorBg);
    if (panel.type == PanelType::FileExplorer) {
        DrawFileExplorer(drawList, panel);
    } else if (panel.type == PanelType::SceneEditor) {
        DrawSceneTitleBar(drawList, panel);
        if (panel.scenePath.empty()) {
            DrawPlaceholder(drawList, panel);
        } else {
            DrawSceneViewport(drawList, panel);
        }
        DrawSceneProperties(drawList, panel);
    } else if (panel.type == PanelType::MaterialGraph && panel.material) {
        DrawMaterialTitleBar(drawList, panel);
        drawList.ResetScissor();
        panel.material->Draw(drawList, MaterialBodyArea(panel.rect, panel.headerRect));
    } else if (panel.type == PanelType::CodeEditor && panel.code) {
        DrawCodeTitleBar(drawList, panel);
        drawList.ResetScissor();
        panel.code->Draw(drawList, CodeBodyRect(panel));
    } else {
        DrawPanelHeader(drawList, panel);
        DrawPlaceholder(drawList, panel);
    }
    DrawPanelCloseButton(drawList, panel);
}

void EditorWorkspace::DrawSceneTitleBar(DrawList& drawList, Panel& panel) {
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }

    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    icons::Cube(drawList, iconBox, hovered ? theme_.accent : theme_.textDim);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawMaterialTitleBar(DrawList& drawList, Panel& panel) {
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }

    // Same pinned title row as the scene editor: graph glyph, bold file name.
    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    const Color iconColor = hovered ? theme_.accent : theme_.textDim;
    const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
    const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
    const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
    const float line = std::max(1.2f, S(1.3f));
    drawList.AddLine(a, b, line, iconColor);
    drawList.AddLine(a, c, line, iconColor);
    drawList.AddCircle(a, S(2.4f), iconColor, 12);
    drawList.AddCircle(b, S(2.4f), iconColor, 12);
    drawList.AddCircle(c, S(2.4f), iconColor, 12);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

Rect EditorWorkspace::CodeBodyRect(const Panel& panel) const {
    return MaterialBodyArea(panel.rect, panel.headerRect);
}

void EditorWorkspace::DrawCodeTitleBar(DrawList& drawList, Panel& panel) {
    // Same pinned 26 DIP row as the scene editor: the panel body colour shows
    // through at rest and the row only lifts to rowHover under the pointer.
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }
    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    icons::Code(drawList, iconBox, hovered ? theme_.accent : theme_.textDim);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawSceneProperties(DrawList& drawList, Panel& panel) {
    const Rect full = SceneFullBodyRect(panel);
    const Rect splitter = SceneSplitterRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return;
    }
    const Rect side = SceneSideRect(panel);
    if (side.w > 0.0f && side.h > 0.0f) {
        DrawSceneOutliner(drawList, panel);
        DrawScenePropertiesPanel(drawList, panel);
        const Rect horizontal = SceneHorizontalSplitterRect(panel);
        const bool sideActive = activeSceneSideSplitter_.panelId == panel.id ||
                                hoverSceneSideSplitterPanelId_ == panel.id;
        const Color sideColor = sideActive ? theme_.accent : theme_.divider;
        const float sideThickness =
            sideActive ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
        const float dividerY = SceneOutlinerRect(panel).bottom();
        drawList.AddRect({side.x, dividerY - sideThickness * 0.5f, side.w, sideThickness},
                         sideColor);
        (void)horizontal;
    }

    if (splitter.w <= 0.0f) {
        return;
    }
    const bool active =
        activeSceneSplitter_.panelId == panel.id || hoverSceneSplitterPanelId_ == panel.id;
    const Color color = active ? theme_.accent : theme_.divider;
    const float thickness = active ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
    const float dividerX = splitter.x + splitter.w * 0.5f;
    drawList.AddRect({dividerX - thickness * 0.5f, full.y, thickness, full.h}, color);
}

namespace {

// Per-frame acceleration structure for depth-testing ground grid lines against
// the shaded scene. Only cells covered by a rendered surface can hide a grid
// line, so an 8x8-cell tile bitmap lets lines that do not touch any object take
// the original untouched fast path; just the lines crossing an object are
// sampled against the exact depth buffer.
struct SceneGridOccluder {
    const SceneViewportDepthView* view = nullptr;
    int tileSize = 8;
    int tilesX = 0;
    int tilesY = 0;
    bool active = false;
    std::vector<uint8_t> coveredTiles;

    void Build(const SceneViewportDepthView* depthView) {
        view = depthView;
        active = false;
        tilesX = 0;
        tilesY = 0;
        coveredTiles.clear();
        if (view == nullptr || !view->Valid()) {
            view = nullptr;
            return;
        }
        tilesX = (view->width + tileSize - 1) / tileSize;
        tilesY = (view->height + tileSize - 1) / tileSize;
        coveredTiles.assign(static_cast<size_t>(tilesX) * static_cast<size_t>(tilesY), 0);
        for (int iy = 0; iy < view->height; ++iy) {
            const float* row =
                view->depth + static_cast<size_t>(iy) * static_cast<size_t>(view->width);
            uint8_t* tileRow =
                coveredTiles.data() + static_cast<size_t>(iy / tileSize) *
                                          static_cast<size_t>(tilesX);
            for (int ix = 0; ix < view->width; ++ix) {
                if (std::isfinite(row[ix])) {
                    tileRow[ix / tileSize] = 1;
                    active = true;
                }
            }
        }
    }

    // True when the axis-aligned cell rectangle intersects a tile that holds
    // at least one shaded scene pixel. Conservative: false positives only
    // send the line through the exact per-sample depth path below.
    bool HasSurfaceInCells(int x0, int y0, int x1, int y1) const {
        if (!active) {
            return false;
        }
        x0 = std::max(0, x0 / tileSize);
        y0 = std::max(0, y0 / tileSize);
        x1 = std::min(tilesX - 1, x1 / tileSize);
        y1 = std::min(tilesY - 1, y1 / tileSize);
        for (int ty = y0; ty <= y1; ++ty) {
            const uint8_t* row = coveredTiles.data() +
                                 static_cast<size_t>(ty) * static_cast<size_t>(tilesX);
            for (int tx = x0; tx <= x1; ++tx) {
                if (row[tx] != 0) {
                    return true;
                }
            }
        }
        return false;
    }

    bool HasSurfaceNearScreenRect(float minX, float minY, float maxX, float maxY) const {
        if (!active) {
            return false;
        }
        const float inverseCell = 1.0f / view->cell;
        const float lx0 = (minX - view->body.x) * inverseCell;
        const float lx1 = (maxX - view->body.x) * inverseCell;
        const float ly0 = (minY - view->body.y) * inverseCell;
        const float ly1 = (maxY - view->body.y) * inverseCell;
        if (!(lx1 >= 0.0f && ly1 >= 0.0f && lx0 <= static_cast<float>(view->width) &&
              ly0 <= static_cast<float>(view->height))) {
            return false;
        }
        const int x0 = static_cast<int>(std::floor(std::max(lx0, 0.0f)));
        const int y0 = static_cast<int>(std::floor(std::max(ly0, 0.0f)));
        const int x1 =
            std::min(view->width - 1, static_cast<int>(std::floor(std::max(lx1, 0.0f))));
        const int y1 =
            std::min(view->height - 1, static_cast<int>(std::floor(std::max(ly1, 0.0f))));
        if (x1 < x0 || y1 < y0) {
            return false;
        }
        return HasSurfaceInCells(x0, y0, x1, y1);
    }

    // A grid fragment at `gridDepth` is hidden only by a strictly nearer (or
    // coplanar) shaded surface; the tiny relative guard absorbs float
    // round-off between the grid plane and geometry resting on it.
    bool FragmentHidden(float x, float y, float gridDepth) const {
        const float lx = (x - view->body.x) / view->cell;
        const float ly = (y - view->body.y) / view->cell;
        if (!(lx >= 0.0f && ly >= 0.0f)) {
            return false;
        }
        const int ix = static_cast<int>(std::floor(lx));
        const int iy = static_cast<int>(std::floor(ly));
        if (ix >= view->width || iy >= view->height) {
            return false;
        }
        const float surface =
            view->depth[static_cast<size_t>(iy) * static_cast<size_t>(view->width) +
                        static_cast<size_t>(ix)];
        if (!std::isfinite(surface)) {
            return false;
        }
        const float guard = 1.0e-4f * std::max(1.0f, std::fabs(surface));
        return !(gridDepth < surface - guard);
    }

    // Tests the five points spanning the line's half-thickness across its
    // normal: if any covered pixel belongs to a nearer surface the line is
    // hidden there, so the grid never bleeds over the front object's pixels.
    bool LineVisibleAt(float x, float y, float normalX, float normalY, float gridDepth) const {
        static constexpr float kOffsets[5] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
        for (float offset : kOffsets) {
            if (FragmentHidden(x + normalX * offset, y + normalY * offset, gridDepth)) {
                return false;
            }
        }
        return true;
    }
};

// Ground grid renderer. Kept in its own function so the large perspective LOD /
// clipping locals do not enlarge DrawSceneViewport's Debug stack frame.
void DrawSceneGrid(DrawList& drawList, const ViewportCamera& camera, const SceneViewState& view,
                    const Rect& body, float scale, const SceneViewportDepthView* depthView) {
    auto S = [scale](float value) { return std::round(value * scale); };
    auto smoothStep = [](float edge0, float edge1, float value) {
        const float t = Clamp01((value - edge0) / (edge1 - edge0));
        return t * t * (3.0f - 2.0f * t);
    };
    static thread_local SceneGridOccluder occluder;
    occluder.Build(depthView);
    static thread_local std::vector<uint8_t> visibilitySamples;
    // Emits one gradient grid quad, clipped against the scene depth buffer.
    // With no scene surfaces the original quad is emitted untouched. Lines
    // that only pass near an object take the same fast path; a line crossing
    // an object is sampled along the screen span inside the viewport and only
    // the parts where the grid is strictly in front of (or clear of) every
    // shaded surface are kept.
    auto emitLine = [&](const Vec2& pa, const Vec2& pb, float thickness, Color colorA,
                        Color colorB, float depthA, float depthB) {
        if (!occluder.active) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        const float dx = pb.x - pa.x;
        const float dy = pb.y - pa.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.001f) {
            return;
        }
        const float half = thickness * 0.5f;
        const float normalX = -dy / length * half;
        const float normalY = dx / length * half;
        const float minX = std::min(pa.x, pb.x) - std::fabs(normalX);
        const float maxX = std::max(pa.x, pb.x) + std::fabs(normalX);
        const float minY = std::min(pa.y, pb.y) - std::fabs(normalY);
        const float maxY = std::max(pa.y, pb.y) + std::fabs(normalY);
        if (!occluder.HasSurfaceNearScreenRect(minX, minY, maxX, maxY)) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        // Only the part inside the viewport can be visible. Liang-Barsky
        // clips the screen segment centreline to the viewport so huge projected
        // spans near the camera stay bounded work and the margin outside the
        // body never produces depth-test samples that no surface covers.
        float tLo = 0.0f;
        float tHi = 1.0f;
        const auto clipAxis = [&](float origin, float delta, float lo, float hi) {
            if (std::fabs(delta) < 1.0e-9f) {
                return origin >= lo && origin <= hi;
            }
            float a = (lo - origin) / delta;
            float b = (hi - origin) / delta;
            if (a > b) {
                std::swap(a, b);
            }
            tLo = std::max(tLo, a);
            tHi = std::min(tHi, b);
            return tHi >= tLo;
        };
        if (!clipAxis(pa.x, dx, body.x, body.right()) ||
            !clipAxis(pa.y, dy, body.y, body.bottom())) {
            return;
        }
        const float sampleStep = std::max(0.5f, occluder.view->cell * 0.5f);
        const int samples =
            std::max(1, static_cast<int>(std::ceil((tHi - tLo) * length / sampleStep)));
        visibilitySamples.resize(static_cast<size_t>(samples) + 1);
        auto depthAlong = [&](float t) {
            if (camera.perspective) {
                const float inverse = (1.0f - t) / depthA + t / depthB;
                return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
            }
            return depthA + (depthB - depthA) * t;
        };
        bool anyHidden = false;
        for (int i = 0; i <= samples; ++i) {
            const float t = tLo + (tHi - tLo) * (static_cast<float>(i) / samples);
            const Vec2 point{pa.x + dx * t, pa.y + dy * t};
            const bool visible = occluder.LineVisibleAt(point.x, point.y, normalX, normalY,
                                                         depthAlong(t));
            visibilitySamples[static_cast<size_t>(i)] = visible ? 1u : 0u;
            anyHidden = anyHidden || !visible;
        }
        if (!anyHidden) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        const auto mixChannel = [](uint8_t from, uint8_t to, float amount) {
            return static_cast<uint8_t>(std::lround(
                static_cast<float>(from) +
                (static_cast<float>(to) - static_cast<float>(from)) * amount));
        };
        const auto colorAt = [&](float t) {
            Color mixed;
            mixed.r = mixChannel(colorA.r, colorB.r, t);
            mixed.g = mixChannel(colorA.g, colorB.g, t);
            mixed.b = mixChannel(colorA.b, colorB.b, t);
            mixed.a = mixChannel(colorA.a, colorB.a, t);
            return mixed;
        };
        const auto emitRun = [&](int first, int last) {
            const float t0 =
                tLo + (tHi - tLo) * (static_cast<float>(first) / static_cast<float>(samples));
            const float t1 =
                tLo + (tHi - tLo) * (static_cast<float>(last) / static_cast<float>(samples));
            if (t1 - t0 <= 1.0e-7f) {
                return;
            }
            const Vec2 start{pa.x + dx * t0, pa.y + dy * t0};
            const Vec2 end{pa.x + dx * t1, pa.y + dy * t1};
            drawList.AddLineGradient(start, end, thickness, colorAt(t0), colorAt(t1));
        };
        int runStart = -1;
        for (int i = 0; i <= samples; ++i) {
            const bool visible = visibilitySamples[static_cast<size_t>(i)] != 0;
            if (visible && runStart < 0) {
                runStart = i;
            } else if (!visible && runStart >= 0) {
                emitRun(runStart, i - 1);
                runStart = -1;
            }
        }
        if (runStart >= 0) {
            emitRun(runStart, samples);
        }
    };
    // Lines fade with depth so the dense far end of the perspective grid melts
    // into the viewport background instead of piling up into a bright horizon.
    // `styleStart..styleEnd` optionally fades a line from its full color weight
    // down to `styleMinorFactor` of it with depth (major -> minor transition).
    auto drawFadedLine = [&](const Vec3& a, const Vec3& b, float thickness, Color color,
                             float fadeStart, float fadeEnd, float styleStart,
                             float styleEnd, float styleMinorFactor) {
        int segments = 1;
        const bool styled = styleEnd > styleStart && styleMinorFactor < 0.9999f;
        if (camera.perspective) {
            const float depthA = ToCameraSpace(camera, a).z;
            const float depthB = ToCameraSpace(camera, b).z;
            const float nearDepth = std::min(depthA, depthB);
            const float farDepth = std::max(depthA, depthB);
            const float constantUntil = styled ? std::min(fadeStart, styleStart) : fadeStart;
            if (farDepth <= constantUntil) {
                // The whole segment is in the fully opaque range: one gradient
                // quad with identical end colours is enough. This keeps the
                // near fine-LOD grid cheap even though it now spans the fixed
                // render distance with several LOD levels.
                segments = 1;
            } else if (nearDepth >= fadeEnd) {
                return;
            } else {
                segments = styled ? 16 : 10;
            }
        }
        auto depthFade = [&](const Vec3& point) {
            if (!camera.perspective) {
                return 1.0f;
            }
            const float depth = ToCameraSpace(camera, point).z;
            float fade = 1.0f - smoothStep(fadeStart, fadeEnd, depth);
            if (styled) {
                const float styleT = smoothStep(styleStart, styleEnd, depth);
                fade *= 1.0f - (1.0f - styleMinorFactor) * styleT;
            }
            return fade;
        };
        auto scaledColor = [&](float fade) {
            Color faded = color;
            faded.a = static_cast<uint8_t>(
                std::lround(static_cast<float>(color.a) * std::max(0.0f, fade)));
            return faded;
        };
        Vec3 previous = a;
        float previousFade = depthFade(a);
        for (int segment = 1; segment <= segments; ++segment) {
            const float t = static_cast<float>(segment) / static_cast<float>(segments);
            const Vec3 next = a + (b - a) * t;
            const float nextFade = depthFade(next);
            if (previousFade > 0.001f || nextFade > 0.001f) {
                Vec2 pa;
                Vec2 pb;
                float depthPrevious = 0.0f;
                float depthNext = 0.0f;
                if (ProjectSceneSegmentWithDepth(camera, previous, next, pa, pb, depthPrevious,
                                                 depthNext, kSceneGridNearClip)) {
                    // A single gradient quad per segment: no round end caps and
                    // no per-vertex alpha stepping, so the dense grid stays cheap.
                    emitLine(pa, pb, thickness, scaledColor(previousFade),
                             scaledColor(nextFade), depthPrevious, depthNext);
                }
            }
            previous = next;
            previousFade = nextFade;
        }
    };

    // Infinite ground grid: the finest cell size follows the camera distance so
    // spacing stays readable at the orbit target, but never goes below the
    // fixed 0.5 x 0.5 world-unit minimum cell. In perspective each level is
    // replaced by the next (10x coarser) one before its lines become too
    // dense to rasterize cleanly, and the levels always cover the same fixed
    // world-space render distance (kSceneGridRenderStart/End), independent of
    // the wheel zoom. The orthographic branch keeps the classic 10-way
    // minor/major grid below.
    const float focal = std::max(camera.focal, 1.0f);
    const float worldPerPixel = view.distance / focal;
    const float rawCell = 60.0f * worldPerPixel;
    // Anchor the decade ladder at the minimum cell: its finest rung is the
    // fixed 0.5 unit cell, and zooming closer clamps the level at zero with
    // the finest lines held fully visible instead of adding smaller cells.
    const float logCell = std::log10(std::max(rawCell / kSceneGridMinCellSize, 1.0e-6f));
    const float cellLevel = std::max(0.0f, std::floor(logCell));
    const float baseCell = kSceneGridMinCellSize * std::pow(10.0f, cellLevel);
    const float cellFraction = logCell - cellLevel;
    const float fineFade = 1.0f - smoothStep(0.55f, 0.95f, cellFraction);
    const float minorAlpha = kSceneGridMinorLineAlpha * fineFade;
    const float majorAlpha = kSceneGridMajorLineAlpha;
    const float minorThickness = std::max(1.0f, S(1.0f));
    const float majorThickness = std::max(1.0f, S(1.35f));
    const float axisThickness = std::max(1.5f, S(1.8f));
    float extent = 0.0f;
    if (camera.perspective) {
        extent = std::max(kSceneGridRenderEnd, baseCell * 40.0f);
        const float eyeX = camera.eye.x;
        const float eyeY = camera.eye.y;
        const float eyeZ = camera.eye.z;
        const float fwdX = camera.forward.x;
        const float fwdY = camera.forward.y;
        const float fwdZ = camera.forward.z;
        const float tanHalfFovX = body.w > 0.0f ? (body.w * 0.5f) / focal : 1.0f;
        const float zClipNear = kSceneGridNearClip;
        auto clipLineToDepth = [](float& lo, float& hi, float zAtZero, float slope,
                                  float zNear, float zFar) {
            if (std::fabs(slope) < 1.0e-7f) {
                return zAtZero >= zNear && zAtZero <= zFar;
            }
            float a = (zNear - zAtZero) / slope;
            float b = (zFar - zAtZero) / slope;
            if (a > b) {
                std::swap(a, b);
            }
            lo = std::max(lo, a);
            hi = std::min(hi, b);
            return hi > lo + 1.0e-5f;
        };
        // The projected spacing of a ground line is largest along the view
        // direction (C * focal / depth) and shrinks with the vertical
        // foreshortening of the ground plane (C * focal * |eye.z| / depth^2).
        // Both keep shrinking towards the horizon; drawing every level out to
        // the fixed fade distance either piled thousands of faint lines into
        // a white horizon band or produced wavy moire ripples where the rows
        // beat against the pixel grid. Limit every level to the camera depth
        // where its lines are still separated by kSceneGridMinLineSpacingPixels,
        // then fade it out. As in Blender's grid, a level is a faint minor
        // sub-grid while the next finer level is still visible, and crossfades
        // to a bold major line as that finer level fades with distance. The
        // result is a consistent hierarchy (bold major lines with faint
        // subdivisions) whose details dissolve smoothly instead of jumping
        // between dense and sparse patches or piling up sub-pixel lines.
        const double eyeHeight = std::fabs(static_cast<double>(camera.eye.z));
        float levelCell = baseCell;
        for (int level = 0; level < kSceneGridMaxPerspectiveLevels; ++level) {
            const double axisScale =
                static_cast<double>(levelCell) * focal / kSceneGridMinLineSpacingPixels;
            const double spacingLimit =
                std::min(axisScale, std::sqrt(axisScale * eyeHeight));
            const double densityDepth =
                std::min(static_cast<double>(kSceneGridRenderEnd), spacingLimit);
            const float maxDepth = static_cast<float>(densityDepth);
            // Fade a level out as its lines approach the density limit:
            // otherwise a level that runs out before the fixed world fade
            // distance would visibly stop while still opaque. Levels that
            // reach the world fade distance keep the 80..320 fade.
            const float levelFadeEnd = static_cast<float>(densityDepth);
            const float levelFadeStart =
                std::min(kSceneGridRenderStart, levelFadeEnd * 0.25f);
            const bool coverageComplete = maxDepth >= kSceneGridRenderEnd - 1.0e-3f;
            const bool lastLevel =
                level >= kSceneGridMaxPerspectiveLevels - 1 || coverageComplete;
            if (maxDepth > zClipNear) {
                const float thickness = majorThickness;
                float lineAlpha = minorAlpha;
                float styleStart = -1.0f;
                float styleEnd = -1.0f;
                float styleMinorFactor = 1.0f;
                if (level > 0) {
                    const double previousAxis =
                        static_cast<double>(levelCell / kSceneGridLodRatio) * focal /
                        kSceneGridMinLineSpacingPixels;
                    const double previousEnd =
                        std::min(static_cast<double>(kSceneGridRenderEnd),
                                 std::min(previousAxis, std::sqrt(previousAxis * eyeHeight)));
                    styleStart = static_cast<float>(previousEnd) * 0.25f;
                    styleEnd = static_cast<float>(previousEnd);
                    // While the finest level is fading by zoom, the next decade
                    // becomes the new minor grid: its lines crossfade from bold
                    // to the raw minor weight instead of popping at the decade
                    // boundary. Only level 1 has a finer level to compare with;
                    // all coarser levels stay at the major weight nearby.
                    const float rawMinor = kSceneGridMinorLineAlpha;
                    const float nearAlpha =
                        level == 1 ? rawMinor + (majorAlpha - rawMinor) * fineFade
                                   : majorAlpha;
                    lineAlpha = nearAlpha;
                    styleMinorFactor = rawMinor / std::max(1.0f, nearAlpha);
                }
                const Color color = WithAlpha(
                    Color{0xD2, 0xD2, 0xD2, 255},
                    static_cast<uint8_t>(std::lround(lineAlpha)));
                const float sideRadius =
                    maxDepth * (1.0f + tanHalfFovX) + levelCell;
                const float xLo = std::max(-extent, eyeX - sideRadius);
                const float xHi = std::min(extent, eyeX + sideRadius);
                const float yLo = std::max(-extent, eyeY - sideRadius);
                const float yHi = std::min(extent, eyeY + sideRadius);
                if (yHi > yLo) {
                    // Lines parallel to the X axis: fixed y = k * cell.
                    const int first = static_cast<int>(std::ceil(yLo / levelCell));
                    const int last = static_cast<int>(std::floor(yHi / levelCell));
                    for (int k = first; k <= last; ++k) {
                        if (k == 0 || (!lastLevel && k % kSceneGridLodStep == 0)) {
                            continue;
                        }
                        const float y = static_cast<float>(k) * levelCell;
                        float lo = xLo;
                        float hi = xHi;
                        const float zAtZero =
                            -eyeX * fwdX + (y - eyeY) * fwdY - eyeZ * fwdZ;
                        if (!clipLineToDepth(lo, hi, zAtZero, fwdX, zClipNear, maxDepth)) {
                            continue;
                        }
                        drawFadedLine({lo, y, 0.0f}, {hi, y, 0.0f}, thickness, color,
                                      levelFadeStart, levelFadeEnd, styleStart, styleEnd,
                                      styleMinorFactor);
                    }
                }
                if (xHi > xLo) {
                    // Lines parallel to the Y axis: fixed x = k * cell.
                    const int first = static_cast<int>(std::ceil(xLo / levelCell));
                    const int last = static_cast<int>(std::floor(xHi / levelCell));
                    for (int k = first; k <= last; ++k) {
                        if (k == 0 || (!lastLevel && k % kSceneGridLodStep == 0)) {
                            continue;
                        }
                        const float x = static_cast<float>(k) * levelCell;
                        float lo = yLo;
                        float hi = yHi;
                        const float zAtZero =
                            (x - eyeX) * fwdX - eyeY * fwdY - eyeZ * fwdZ;
                        if (!clipLineToDepth(lo, hi, zAtZero, fwdY, zClipNear, maxDepth)) {
                            continue;
                        }
                        drawFadedLine({x, lo, 0.0f}, {x, hi, 0.0f}, thickness, color,
                                      levelFadeStart, levelFadeEnd, styleStart, styleEnd,
                                      styleMinorFactor);
                    }
                }
            }
            if (lastLevel) {
                break;
            }
            levelCell *= kSceneGridLodRatio;
        }
    } else {
        // Orthographic views are not depth-faded: keep the historical grid
        // whose extent scales with the ortho zoom, so its on-screen coverage
        // stays constant instead of clipping into a visible square.
        const float cell = baseCell;
        extent = std::max(view.distance * 6.0f, cell * 40.0f);
        const int firstLine = static_cast<int>(std::ceil(-extent / cell));
        const int lastLine = static_cast<int>(std::floor(extent / cell));
        for (int i = firstLine; i <= lastLine; ++i) {
            if (i == 0) {
                continue;
            }
            const bool major = (std::abs(i) % 10) == 0;
            const float alpha = major ? majorAlpha : minorAlpha;
            if (alpha <= 0.5f) {
                continue;
            }
            const float thickness = major ? majorThickness : minorThickness;
            const Color color = WithAlpha(major ? Color{0xD2, 0xD2, 0xD2, 255}
                                                : Color{0xC8, 0xC8, 0xC8, 255},
                                          static_cast<uint8_t>(std::lround(alpha)));
            const float coordinate = static_cast<float>(i) * cell;
            drawFadedLine({-extent, coordinate, 0.0f}, {extent, coordinate, 0.0f},
                          thickness, color, kSceneGridRenderStart, kSceneGridRenderEnd,
                          -1.0f, -1.0f, 1.0f);
            drawFadedLine({coordinate, -extent, 0.0f}, {coordinate, extent, 0.0f},
                          thickness, color, kSceneGridRenderStart, kSceneGridRenderEnd,
                          -1.0f, -1.0f, 1.0f);
        }
    }

    drawFadedLine({-extent, 0.0f, 0.0f}, {extent, 0.0f, 0.0f}, axisThickness,
                  kSceneAxisXColor, kSceneGridRenderStart, kSceneGridRenderEnd,
                  -1.0f, -1.0f, 1.0f);
    drawFadedLine({0.0f, -extent, 0.0f}, {0.0f, extent, 0.0f}, axisThickness,
                  kSceneAxisYColor, kSceneGridRenderStart, kSceneGridRenderEnd,
                  -1.0f, -1.0f, 1.0f);

}

} // namespace

void EditorWorkspace::DrawSceneViewport(DrawList& drawList, Panel& panel) {
    RefreshSceneCameraPreview(panel);
    const Rect fullBody = SceneBodyRect(panel);
    if (fullBody.w <= 0.0f || fullBody.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(fullBody);
    const bool cameraPreview = panel.view.cameraPreview.active;
    if (cameraPreview) {
        // Camera look-through: the Camera component's background fills its
        // normalized viewport rect; any letterbox bars stay neutral charcoal.
        const SceneCameraPreviewState& preview = panel.view.cameraPreview;
        const auto channel = [](float value) {
            return static_cast<uint8_t>(
                std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
        };
        drawList.AddRect(fullBody, Color{0x1E, 0x1E, 0x1E, 255});
        drawList.AddRect(preview.FrameRect(fullBody),
                         Color{channel(preview.background.x), channel(preview.background.y),
                               channel(preview.background.z), 255});
    } else {
        // Blender's default 3D viewport grey, independent of the UI theme.
        drawList.AddRect(fullBody, Color{0x3D, 0x3D, 0x3D, 255});
    }
    // Material Mode docks a UV editor on the right; the 3D view above uses
    // the remaining left area for its camera, grid, gizmo and overlays.
    const Rect body = cameraPreview ? fullBody : SceneMeshViewportBody(panel);
    drawList.SetScissor(body);

    const ViewportCamera camera = BuildViewportCamera(panel.view, body);

    // Unity-style shape objects: MeshRenderer surfaces shaded from the
    // stored mesh data. Their depth buffer lets the ground grid pass below
    // decide per pixel whether it is in front of an object or hidden by it.
    SceneViewportDepthView depthView;
    DrawSceneMeshObjects(drawList, panel, &depthView);
    if (cameraPreview) {
        // A clean look through the scene Camera: no grid, markers, selection
        // outlines, orientation gizmo or edit tools obscure the framing. Only
        // the small preview badge identifies the mode and how to leave it.
        DrawSceneCameraPreviewHud(drawList, panel);
        drawList.ResetScissor();
        return;
    }
    DrawSceneGrid(drawList, camera, panel.view, body, scale_, &depthView);
    // Editor outlines stay on top of both the shaded surfaces and the grid.
    DrawSceneMeshOutlines(drawList, panel);

    // -----------------------------------------------------------------------
    // Object markers. Empties draw a compact plain-axes marker; each light
    // draws the icon of its Unity type at its world position in the light's
    // own colour. Meshes without an active renderer fall back to a muted cube
    // marker. Selected lights also show their influence shape (range circles
    // / spot cone / area emitter) and hovering any marker brightens it.
    // -----------------------------------------------------------------------
    {
        const SceneDocument& doc = panel.scene.doc;
        auto liftChannel = [](float value) {
            const float channel = std::clamp(value, 0.0f, 1.0f);
            return static_cast<uint8_t>(
                std::lround((channel * 0.76f + 0.24f) * 255.0f));
        };
        auto gizmoColor = [&](const SceneLight& light, bool selected, bool hovered) -> Color {
            return {liftChannel(light.color.x), liftChannel(light.color.y),
                    liftChannel(light.color.z),
                    static_cast<uint8_t>(selected ? 245 : (hovered ? 235 : 175))};
        };
        auto colorWithAlpha = [](Color color, uint8_t alpha) {
            color.a = alpha;
            return color;
        };
        auto projectPoint = [&](const Vec3& point, Vec2& out) {
            const Vec3 cameraPoint = ToCameraSpace(camera, point);
            if (camera.perspective && cameraPoint.z < 0.05f) {
                return false;
            }
            out = ProjectCameraPoint(camera, cameraPoint);
            return true;
        };
        auto drawSegment = [&](const Vec3& a, const Vec3& b, float thickness, Color color) {
            Vec2 pa;
            Vec2 pb;
            if (ProjectSceneSegment(camera, a, b, pa, pb)) {
                drawList.AddLine(pa, pb, thickness, color);
            }
        };
        auto drawLoop = [&](const std::vector<Vec3>& points, float thickness, Color color) {
            const size_t count = points.size();
            if (count < 2) {
                return;
            }
            for (size_t i = 0; i < count; ++i) {
                drawSegment(points[i], points[(i + 1) % count], thickness, color);
            }
        };
        auto drawArrow = [&](const Vec3& origin, const Vec3& direction, float length,
                             float thickness, Color color) {
            const Vec3 tip = origin + direction * length;
            drawSegment(origin, tip, thickness, color);
            const float head = std::min(length * 0.24f, std::max(length * 0.6f, 0.15f));
            const Vec3 back = direction * (-head);
            const Vec3 wing = camera.right * (head * 0.42f);
            drawSegment(tip, tip + back + wing, thickness, color);
            drawSegment(tip, tip + back - wing, thickness, color);
        };
        auto unitOr = [](const Vec3& value, const Vec3& fallback) {
            const float length = std::sqrt(Dot(value, value));
            return length > 1.0e-6f ? value * (1.0f / length) : fallback;
        };

        for (const SceneObject& object : doc.Objects()) {
            if (!object.light.has_value()) {
                const bool editing = (panel.scene.editMode || panel.scene.materialMode) &&
                                     panel.scene.editObjectId == object.id;
                const bool renderedMesh =
                    object.mesh.has_value() && SceneObjectHasEnabledMeshRenderer(object) &&
                    SceneMeshValidTriangleCount(*object.mesh) > 0;
                if ((renderedMesh || editing) && object.IsMeshLike()) {
                    continue; // Drawn as shaded geometry (and overlay in Edit Mode).
                }
                const Mat4 world = doc.WorldMatrix(object.id);
                const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
                Vec2 screenCenter;
                if (!projectPoint(position, screenCenter)) {
                    continue;
                }
                const bool selected = panel.scene.selected.count(object.id) > 0 ||
                                      panel.scene.activeObject == object.id;
                const bool hovered = hoverSceneObjectId_ == object.id;
                const Color emptyColor = selected ? Color{0x6E, 0xA8, 0xFF, 255}
                                                 : (hovered ? Color{0xEA, 0xF1, 0xFB, 245}
                                                            : Color{0xC6, 0xCB, 0xD4, 175});
                const float iconSize = SceneObjectIconSize(panel, object);
                if (object.camera.has_value() && selected && !object.IsMeshLike()) {
                    // Selected camera: draw its view frustum in world space so
                    // perspective / orthographic projection, FOV (or size),
                    // clipping planes and aspect are visible in the editor.
                    const SceneCamera& objectCamera = *object.camera;
                    const Vec3 camRight =
                        unitOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                               {1.0f, 0.0f, 0.0f});
                    const Vec3 camUp =
                        unitOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                               {0.0f, 1.0f, 0.0f});
                    const Vec3 camForward =
                        unitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                               {0.0f, 0.0f, -1.0f});
                    float aspect = 1.0f;
                    if (body.h > 1.0f && body.w > 1.0f) {
                        aspect = body.w / body.h;
                    }
                    if (objectCamera.rect.height > 1.0e-4f) {
                        aspect *= objectCamera.rect.width / objectCamera.rect.height;
                    }
                    const bool perspective =
                        objectCamera.projection == SceneCameraProjection::Perspective;
                    const float tanHalfFov =
                        std::tan(std::clamp(objectCamera.fieldOfView, 1.0f, 179.0f) *
                                 0.5f * kPi / 180.0f);
                    const float nearDistance = objectCamera.nearClipPlane;
                    // Keep the illustrated frustum readable in the editor; the
                    // true clip planes remain untouched in the component data.
                    const float farDistance =
                        std::min(objectCamera.farClipPlane,
                                 std::max(nearDistance + 0.25f, panel.view.distance * 0.8f));
                    const auto cornersAt = [&](float distance) {
                        const float halfHeight =
                            perspective ? distance * tanHalfFov : objectCamera.orthographicSize;
                        const float halfWidth = halfHeight * aspect;
                        const Vec3 center = position + camForward * distance;
                        return std::vector<Vec3>{
                            center - camRight * halfWidth - camUp * halfHeight,
                            center + camRight * halfWidth - camUp * halfHeight,
                            center + camRight * halfWidth + camUp * halfHeight,
                            center - camRight * halfWidth + camUp * halfHeight,
                        };
                    };
                    if (nearDistance > 0.0f && farDistance > nearDistance) {
                        const std::vector<Vec3> nearCorners = cornersAt(nearDistance);
                        const std::vector<Vec3> farCorners = cornersAt(farDistance);
                        const Color frustumColor = WithAlpha(emptyColor, 190);
                        const float frustumThickness = std::max(1.0f, S(1.15f));
                        drawLoop(nearCorners, frustumThickness, frustumColor);
                        drawLoop(farCorners, frustumThickness, frustumColor);
                        for (size_t i = 0; i < nearCorners.size(); ++i) {
                            drawSegment(nearCorners[i], farCorners[i], frustumThickness,
                                        frustumColor);
                        }
                    }
                }
                if (selected) {
                    drawList.AddCircle(screenCenter, S(11.0f), WithAlpha(emptyColor, 34), 24);
                    drawList.AddRing(screenCenter, S(15.0f), S(13.5f),
                                     WithAlpha(emptyColor, 165), 28);
                } else if (hovered) {
                    drawList.AddCircle(screenCenter, S(12.0f), Color{255, 255, 255, 22}, 24);
                }
                const Rect iconBox{screenCenter.x - iconSize * 0.5f,
                                   screenCenter.y - iconSize * 0.5f, iconSize, iconSize};
                if (object.camera.has_value()) {
                    icons::Camera(drawList, iconBox, emptyColor);
                } else if (object.IsMeshLike()) {
                    icons::Cube(drawList, iconBox, emptyColor);
                } else {
                    icons::Empty(drawList, iconBox, emptyColor);
                }
                continue;
            }
            const SceneLight& light = *object.light;
            const bool selected = panel.scene.selected.count(object.id) > 0 ||
                                  panel.scene.activeObject == object.id;
            const bool hovered = hoverSceneObjectId_ == object.id;
            const Mat4 world = doc.WorldMatrix(object.id);
            const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
            const Vec3 localRight =
                unitOr({world.m[0][0], world.m[1][0], world.m[2][0]}, {1.0f, 0.0f, 0.0f});
            const Vec3 localUp =
                unitOr({world.m[0][1], world.m[1][1], world.m[2][1]}, {0.0f, 1.0f, 0.0f});
            // Like Unity lights, these are oriented by their Transform. In
            // this Z-up scene the emission axis is the object's local -Z
            // (which points straight down at identity rotation); the same
            // axis orients spot cones, area emitters and direction arrows.
            const Vec3 forward =
                unitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]}, {0.0f, 0.0f, -1.0f});
            Vec2 screenCenter;
            if (!projectPoint(position, screenCenter)) {
                continue;
            }
            const Color color = gizmoColor(light, selected, hovered);
            const Color softColor = colorWithAlpha(color, static_cast<uint8_t>(selected ? 95 : 60));
            const float thickness = std::max(1.0f, S(selected ? 1.55f : 1.2f));
            const float iconSize = SceneObjectIconSize(panel, object);
            const Rect iconBox{screenCenter.x - iconSize * 0.5f,
                               screenCenter.y - iconSize * 0.5f, iconSize, iconSize};

            if (light.type == SceneLightType::Point && selected) {
                // Selected point light: its Range as three great circles
                // through the light's world position.
                const float radius = std::max(light.range, 0.01f);
                const Vec3 axes[3][2] = {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
                                         {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
                                         {{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}}};
                std::vector<Vec3> circle;
                circle.reserve(48);
                for (const auto& pair : axes) {
                    circle.clear();
                    for (int i = 0; i < 48; ++i) {
                        const float angle = static_cast<float>(i) * (2.0f * kPi / 48.0f);
                        circle.push_back(position +
                                         pair[0] * (std::cos(angle) * radius) +
                                         pair[1] * (std::sin(angle) * radius));
                    }
                    drawLoop(circle, std::max(1.0f, S(1.1f)), softColor);
                }
            } else if (light.type == SceneLightType::Spot) {
                // Spot cone: apex at the light, base disc at Range with the
                // half-angle taken from Spot Angle (degrees).
                const float range = std::max(light.range, 0.01f);
                const float halfAngle =
                    std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
                const float baseRadius = std::min(range * std::tan(halfAngle), range * 4.0f);
                const Vec3 baseCenter = position + forward * range;
                std::vector<Vec3> base;
                base.reserve(40);
                for (int i = 0; i < 40; ++i) {
                    const float angle = static_cast<float>(i) * (2.0f * kPi / 40.0f);
                    base.push_back(baseCenter + localRight * (std::cos(angle) * baseRadius) +
                                   localUp * (std::sin(angle) * baseRadius));
                }
                drawLoop(base, thickness, colorWithAlpha(color, static_cast<uint8_t>(selected ? 210 : 120)));
                const uint8_t edgeAlpha = static_cast<uint8_t>(selected ? 210 : 110);
                for (int i = 0; i < 4; ++i) {
                    drawSegment(position, base[static_cast<size_t>(i * 10)], thickness,
                                colorWithAlpha(color, edgeAlpha));
                }
                if (selected) {
                    drawArrow(position, forward, std::min(range, std::max(1.0f, panel.view.distance * 0.18f)),
                              thickness, softColor);
                }
            } else if (light.type == SceneLightType::Area) {
                // Area emitter: Rectangle (Width x Height) or Disc (Radius),
                // lying in the light's local XY plane.
                std::vector<Vec3> outline;
                if (light.areaShape == SceneAreaLightShape::Rectangle) {
                    const Vec3 halfWidth = localRight * (std::max(light.areaWidth, 0.001f) * 0.5f);
                    const Vec3 halfHeight = localUp * (std::max(light.areaHeight, 0.001f) * 0.5f);
                    outline = {position - halfWidth - halfHeight, position + halfWidth - halfHeight,
                               position + halfWidth + halfHeight, position - halfWidth + halfHeight};
                } else {
                    const float radius = std::max(light.areaRadius, 0.001f);
                    for (int i = 0; i < 48; ++i) {
                        const float angle = static_cast<float>(i) * (2.0f * kPi / 48.0f);
                        outline.push_back(position +
                                          localRight * (std::cos(angle) * radius) +
                                          localUp * (std::sin(angle) * radius));
                    }
                }
                const Color outlineColor =
                    colorWithAlpha(color, static_cast<uint8_t>(selected ? 235 : 150));
                if (selected && outline.size() >= 3) {
                    std::vector<Vec2> projected;
                    projected.reserve(outline.size());
                    bool visible = true;
                    for (const Vec3& point : outline) {
                        Vec2 screen;
                        if (!projectPoint(point, screen)) {
                            visible = false;
                            break;
                        }
                        projected.push_back(screen);
                    }
                    if (visible) {
                        drawList.AddPolygonFan(projected.data(),
                                               static_cast<int>(projected.size()),
                                               colorWithAlpha(color, 32));
                    }
                }
                drawLoop(outline, thickness, outlineColor);
                if (selected) {
                    const float extent = light.areaShape == SceneAreaLightShape::Rectangle
                                             ? std::max(light.areaWidth, light.areaHeight)
                                             : light.areaRadius * 2.0f;
                    drawArrow(position, forward,
                              std::max(0.75f, std::min(extent * 0.75f, 2.5f)), thickness,
                              softColor);
                }
            } else if (selected) {
                // Selected directional light: emission direction arrow.
                drawArrow(position, forward, std::max(1.5f, panel.view.distance * 0.22f),
                          thickness, colorWithAlpha(color, 200));
            }

            switch (light.type) {
            case SceneLightType::Directional:
                icons::Sun(drawList, iconBox, color);
                break;
            case SceneLightType::Point:
                icons::LightBulb(drawList, iconBox, color);
                break;
            case SceneLightType::Spot:
                icons::SpotLight(drawList, iconBox, color);
                break;
            case SceneLightType::Area:
                icons::AreaLight(drawList, iconBox, color);
                break;
            }
        }

        // Blender-style marquee feedback: translucent blue fill with a crisp
        // border, drawn above the gizmos and clipped to the 3D view.
        if (sceneMarquee_.pressed && sceneMarquee_.dragging &&
            sceneMarquee_.panelId == panel.id) {
            const Rect box = SceneMarqueeRect();
            if (box.w > 0.0f || box.h > 0.0f) {
                if (sceneMarquee_.meshEdit) {
                    drawList.AddRect(box, Color{0xFF, 0x99, 0x2E, 34});
                    drawList.AddRoundedRectOutline(box, S(1.5f), std::max(1.0f, S(1.4f)),
                                                   Color{0xFF, 0xB4, 0x5C, 245});
                } else {
                    drawList.AddRect(box, Color{0x4C, 0x9A, 0xFF, 42});
                    drawList.AddRoundedRectOutline(box, S(1.5f), std::max(1.0f, S(1.4f)),
                                                   Color{0x6A, 0xB0, 0xFF, 235});
                }
            }
        }
    }

    // Edit Mode draws its wireframe and orange element selection above the
    // shaded surfaces, then the mode toolbar / status sits above the scene.
    DrawSceneMeshEditOverlay(drawList, panel);

    // Blender-style orientation gizmo in the top-right corner: coloured X/Y/Z
    // handles plus darker opposite handles, sorted back to front.
    const float gizmoRadius = std::min(S(34.0f), std::min(body.w, body.h) * 0.12f);
    if (gizmoRadius > S(12.0f)) {
        const Vec2 gizmoCenter{body.right() - S(12.0f) - gizmoRadius,
                               body.y + S(12.0f) + gizmoRadius};
        struct GizmoAxis {
            Vec3 dir;
            Color color;
            const char* label;
            bool positive;
        };
        const GizmoAxis axes[6] = {
            {{1.0f, 0.0f, 0.0f}, kSceneAxisXColor, "X", true},
            {{0.0f, 1.0f, 0.0f}, kSceneAxisYColor, "Y", true},
            {{0.0f, 0.0f, 1.0f}, kSceneAxisZColor, "Z", true},
            {{-1.0f, 0.0f, 0.0f}, kSceneAxisXColor, "-X", false},
            {{0.0f, -1.0f, 0.0f}, kSceneAxisYColor, "-Y", false},
            {{0.0f, 0.0f, -1.0f}, kSceneAxisZColor, "-Z", false},
        };
        auto handlePosition = [&](const Vec3& dir) {
            return Vec2{gizmoCenter.x + Dot(dir, camera.right) * gizmoRadius,
                        gizmoCenter.y - Dot(dir, camera.up) * gizmoRadius};
        };
        for (int i = 0; i < 3; ++i) {
            drawList.AddLine(gizmoCenter, handlePosition(axes[i].dir),
                             std::max(1.0f, S(1.2f)), WithAlpha(axes[i].color, 220));
        }
        const float gizmoCp = std::cos(panel.view.pitch);
        const Vec3 viewDir{gizmoCp * std::sin(panel.view.yaw),
                           -gizmoCp * std::cos(panel.view.yaw),
                           std::sin(panel.view.pitch)};
        int order[6] = {0, 1, 2, 3, 4, 5};
        // Far handles first, the handle facing the camera last so it sits on top.
        std::sort(order, order + 6, [&](int a, int b) {
            return Dot(axes[a].dir, camera.forward) > Dot(axes[b].dir, camera.forward);
        });
        Vec3 hoveredDir{};
        const bool gizmoHovered =
            !sceneFly_.active && SceneGizmoHit(panel, mouseX_, mouseY_, hoveredDir);
        for (int index : order) {
            const GizmoAxis& axis = axes[index];
            const Vec2 pos = handlePosition(axis.dir);
            const float radius = S(9.0f);
            const bool hovered =
                gizmoHovered && Dot(axis.dir, hoveredDir) > 0.5f;
            // Whichever end of an axis faces the camera is drawn as the solid,
            // labelled handle (so viewing from -X shows a solid "-X" handle
            // instead of the hidden +X one covering it). Edge-on pairs keep the
            // positive handle solid.
            const float facing = Dot(axis.dir, viewDir);
            const bool front = facing > 0.001f ||
                               (std::fabs(facing) <= 0.001f && axis.positive);
            auto drawLabel = [&](const char* text) {
                const int labelPx = Px(11.0f);
                const std::string label = text;
                const float width = fonts_.Measure(label, kFaceBold, labelPx);
                const Rect labelRect{pos.x - radius, pos.y - radius, radius * 2.0f,
                                     radius * 2.0f};
                drawList.AddText(fonts_, pos.x - width * 0.5f,
                                 BaselineInRect(labelRect, kFaceBold, labelPx), label,
                                 kFaceBold, labelPx, Color{255, 255, 255, 255});
            };
            if (front) {
                drawList.AddCircle(pos, radius, axis.color, 32);
                drawLabel(axis.label);
            } else {
                drawList.AddCircle(pos, radius, WithAlpha(axis.color, hovered ? 170 : 90), 24);
                drawList.AddRing(pos, radius, radius - std::max(1.0f, S(1.3f)),
                                 WithAlpha(axis.color, hovered ? 255 : 210), 24);
                if (hovered) {
                    drawLabel(axis.label);
                }
            }
        }
    }
    // FPS counter in the top-left corner of the viewport.
    {
        const int fpsPx = Px(12.0f);
        const std::string fpsText =
            "FPS: " + std::to_string(static_cast<int>(std::lround(fps_)));
        const Rect fpsRect{body.x + S(10.0f), body.y + S(8.0f), S(180.0f), S(22.0f)};
        drawList.AddText(fonts_, fpsRect.x,
                         BaselineInRect(fpsRect, kFaceBold, fpsPx), fpsText,
                         kFaceBold, fpsPx, Color{255, 255, 255, 255});
    }
    DrawSceneMeshModeBar(drawList, panel);
    DrawSceneEditToolbar(drawList, panel);
    DrawSceneMaterialPalette(drawList, panel);
    if (!sceneFly_.active) {
        DrawSceneMeshHud(drawList, panel);
    }
    DrawSceneMaterialUvEditor(drawList, panel);
    DrawSceneTransformHud(drawList, panel);
    DrawSceneFlyHud(drawList, panel);
    DrawSceneSubdivideHud(drawList, panel);
    drawList.ResetScissor();
}

void EditorWorkspace::DrawPanelHeader(DrawList& drawList, Panel& panel) {
    const Rect& header = panel.headerRect;
    if (header.w <= 0.0f || header.h <= 0.0f) {
        return;
    }
    drawList.AddRect(header, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({header.x, header.bottom() - line, header.w, line}, theme_.divider);

    const float iconSize = std::min(S(16.0f), header.h);
    const Rect iconBox{header.x + S(12.0f), header.y + (header.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    const Color iconColor = theme_.textDim;
    switch (panel.type) {
    case PanelType::FileExplorer:
        icons::Folder(drawList, iconBox, iconColor);
        break;
    case PanelType::CodeEditor:
        icons::Code(drawList, iconBox, iconColor);
        break;
    case PanelType::SceneEditor:
        icons::Cube(drawList, iconBox, iconColor);
        break;
    case PanelType::MaterialGraph: {
        const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
        const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
        const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
        const float line = std::max(1.2f, S(1.3f));
        drawList.AddLine(a, b, line, iconColor);
        drawList.AddLine(a, c, line, iconColor);
        drawList.AddCircle(a, S(2.4f), iconColor, 12);
        drawList.AddCircle(b, S(2.4f), iconColor, 12);
        drawList.AddCircle(c, S(2.4f), iconColor, 12);
        break;
    }
    }

    const float titleX = iconBox.right() + S(8.0f);
    float titleRight = header.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - titleX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, titleX, BaselineInRect(header, kFaceRegular, titlePx),
                                   panel.title, kFaceRegular, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawPanelCloseButton(DrawList& drawList, const Panel& panel) {
    const bool overlayOpen = modal_.kind != ModalKind::None || actionMenu_.open ||
                             inlineEdit_.kind != InlineEditKind::None;
    if (panel.closeRect.w > 2.0f && panel.closeRect.h > 2.0f) {
        const bool closeHover = draggingPanelId_ < 0 && !overlayOpen &&
                                panel.closeRect.contains(mouseX_, mouseY_);
        const bool closePressed =
            press_.kind == PressKind::Close && press_.panelId == panel.id;
        if (closeHover || closePressed) {
            drawList.AddRoundedRect(panel.closeRect, S(6.0f),
                                    closePressed ? theme_.menuHover
                                                 : WithAlpha(theme_.navHover, 235));
        }
        const float inset = std::min(S(7.0f), std::min(panel.closeRect.w, panel.closeRect.h) * 0.3f);
        icons::Close(drawList, panel.closeRect.inset(inset),
                     (closeHover || closePressed) ? theme_.text : theme_.textDim);
    }
}

void EditorWorkspace::DrawFileExplorer(DrawList& drawList, Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (state.rowsDirty) {
        RebuildExplorerRows(panel);
    }
    const float rowHeight = S(kExplorerRowHeight);
    if (state.rootValid && !state.rows.empty()) {
        const Rect title = ExplorerTitleRect(panel);
        if (title.w > 0.0f && title.h > 0.0f) {
            drawList.SetScissor(title);
            DrawExplorerRow(drawList, panel, 0, title);
            drawList.ResetScissor();
        }
    }
    const Rect list = ExplorerListRect(panel);
    if (list.w <= 0.0f || list.h <= 0.0f) {
        return;
    }

    if (!state.rootValid) {
        drawList.SetScissor(list);
        const int titlePx = Px(14.0f);
        const std::string title = state.root.empty()
                                      ? "未打开项目文件夹"
                                      : (state.hasRoot ? "无法读取项目文件夹"
                                                       : "项目文件夹不存在");
        const float titleWidth = fonts_.Measure(title, kFaceRegular, titlePx);
        const Rect titleRect{list.x, list.y + list.h * 0.5f - S(28.0f), list.w, S(24.0f)};
        if (list.w > S(20.0f)) {
            const float titleX = list.x + std::max(S(10.0f), (list.w - titleWidth) * 0.5f);
            drawList.AddTextEllipsized(fonts_, titleX,
                                       BaselineInRect(titleRect, kFaceRegular, titlePx), title,
                                       kFaceRegular, titlePx, theme_.textDim,
                                       std::max(0.0f, list.w - S(20.0f)));
        }
        if (!state.root.empty()) {
            const int subPx = Px(12.0f);
            const float subWidth = fonts_.Measure(platform::PathToUtf8(state.root),
                                                  kFaceRegular, subPx);
            const float maxSubWidth = std::max(0.0f, list.w - S(24.0f));
            const float visibleWidth = std::min(subWidth, maxSubWidth);
            const Rect subRect{list.x, titleRect.bottom() + S(2.0f), list.w, S(22.0f)};
            const float subX = list.x + std::max(S(12.0f), (list.w - visibleWidth) * 0.5f);
            drawList.AddTextEllipsized(fonts_, subX, BaselineInRect(subRect, kFaceRegular, subPx),
                                       platform::PathToUtf8(state.root), kFaceRegular, subPx,
                                       theme_.textFaint, maxSubWidth);
        }
        drawList.ResetScissor();
        return;
    }

    drawList.SetScissor(list);
    if (rowHeight > 0.0f && state.rows.size() > 1) {
        const int contentRows = static_cast<int>(state.rows.size()) - 1;
        const float top = std::max(0.0f, state.scroll);
        const int firstRow =
            std::clamp(static_cast<int>(std::floor(top / rowHeight)), 0, contentRows - 1);
        const int lastRow = std::min(
            contentRows - 1, std::max(0, static_cast<int>(std::floor((top + list.h) / rowHeight))));
        for (int row = firstRow; row <= lastRow; ++row) {
            // Row offset 0 is the pinned project-root title row.
            const int rowIndex = row + 1;
            if (rowIndex >= static_cast<int>(state.rows.size())) {
                break;
            }
            DrawExplorerRow(drawList, panel, rowIndex, list);
        }
    }

    if (inlineEdit_.kind != InlineEditKind::None && inlineEdit_.panelId == panel.id &&
        !inlineEdit_.error.empty()) {
        const int editRow = InlineEditRowIndex(panel);
        if (editRow >= 0) {
            const Rect rowRect = ExplorerRowRect(panel.id, editRow);
            const Rect field = ExplorerInlineEditRect(panel, editRow);
            const int errorPx = Px(12.0f);
            const float errorWidth = fonts_.Measure(inlineEdit_.error, kFaceRegular, errorPx);
            const float boxWidth = std::min(
                std::max(S(48.0f), errorWidth + S(14.0f)), std::max(S(48.0f), list.w - S(8.0f)));
            const float boxHeight = S(24.0f);
            const float minX = list.x + S(4.0f);
            const float maxX = std::max(minX, list.right() - boxWidth - S(8.0f));
            const float boxX = std::clamp(field.x, minX, maxX);
            float boxY = rowRect.bottom() + S(2.0f);
            if (boxY + boxHeight > list.bottom() - S(2.0f)) {
                boxY = rowRect.y - boxHeight - S(2.0f);
            }
            boxY = std::max(list.y + S(2.0f), boxY);
            const Rect box{boxX, boxY, boxWidth, boxHeight};
            drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)),
                                           theme_.danger);
            drawList.AddTextEllipsized(
                fonts_, box.x + S(7.0f),
                BaselineInRect(box, kFaceRegular, errorPx), inlineEdit_.error,
                kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
        }
    }

    const float content = rowHeight *
                          static_cast<float>(state.rows.size() > 0 ? state.rows.size() - 1 : 0);
    if (content > list.h + 0.5f) {
        const float trackWidth = S(6.0f);
        const float trackX = list.right() - S(6.0f) - trackWidth;
        const float trackY = list.y + S(4.0f);
        const float trackHeight = std::max(0.0f, list.h - S(8.0f));
        if (trackHeight > 0.0f && trackWidth > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.rowSeparator, 180));
            const float thumbHeight =
                std::min(trackHeight, std::max(S(26.0f), trackHeight * list.h / content));
            const float maxScroll = std::max(1.0f, content - list.h);
            const float thumbY =
                trackY + (trackHeight - thumbHeight) * Clamp01(state.scroll / maxScroll);
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.scrollThumb);
        }
    }
    drawList.ResetScissor();
}

void EditorWorkspace::DrawExplorerRow(DrawList& drawList, const Panel& panel, int rowIndex,
                                      const Rect& listRect) {
    const ExplorerState& state = panel.explorer;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(state.rows.size())) {
        return;
    }
    const VisibleRow& row = state.rows[rowIndex];
    const float rowHeight = S(kExplorerRowHeight);
    const Rect rowRect = ExplorerRowRect(panel.id, rowIndex);
    if (rowRect.bottom() < listRect.y || rowRect.y > listRect.bottom()) {
        return;
    }

    const bool editingRow = inlineEdit_.kind != InlineEditKind::None &&
                            inlineEdit_.panelId == panel.id &&
                            InlineEditRowIndex(panel) == rowIndex;
    const bool selected =
        editingRow || IsExplorerRowSelected(panel, row.key);
    const bool overClose = row.root && panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None &&
                         inlineEdit_.kind == InlineEditKind::None && !actionMenu_.open &&
                         !overClose &&
                         rowRect.contains(mouseX_, mouseY_) &&
                         listRect.contains(mouseX_, mouseY_);
    if (selected) {
        drawList.AddRect(rowRect, theme_.navSelectedBg);
        drawList.AddRect({rowRect.x, rowRect.y + S(4.0f), S(2.0f), rowRect.h - S(8.0f)},
                         theme_.accent);
    } else if (hovered) {
        drawList.AddRect(rowRect, theme_.rowHover);
    }

    const bool cutPending = clipboardCut_ && !clipboardPaths_.empty() &&
                            ExplorerClipboardHas(row.key);
    const Color textColor =
        cutPending ? theme_.textFaint : (selected ? theme_.navSelectedText : theme_.text);
    const float indentX = rowRect.x + S(kExplorerBaseIndent) +
                          static_cast<float>(row.depth) * S(kExplorerIndent);
    const float iconX = indentX + S(18.0f);
    const float iconSize = std::min(S(16.0f), rowRect.h);
    const float textX = iconX + S(16.0f) + S(7.0f);
    float maxTextWidth = std::max(0.0f, rowRect.right() - S(16.0f) - textX);
    if (row.root && panel.closeRect.w > 0.0f) {
        maxTextWidth = std::max(0.0f, panel.closeRect.x - S(8.0f) - textX);
    }
    const int textPx = Px(13.0f);
    const int textFace = row.root ? kFaceBold : kFaceRegular;

    if (row.isDirectory) {
        const Rect chevronRect = ExplorerChevronRect(panel.id, rowIndex);
        if (!chevronRect.empty()) {
            if (hovered && chevronRect.contains(mouseX_, mouseY_)) {
                drawList.AddRoundedRect(chevronRect, S(5.0f), WithAlpha(theme_.navHover, 200));
            }
            const float inset = std::min(S(3.0f), std::min(chevronRect.w, chevronRect.h) * 0.25f);
            icons::Chevron(drawList, chevronRect.inset(inset), row.expanded,
                           cutPending ? theme_.textFaint
                                      : (selected ? theme_.navSelectedText : theme_.textDim));
        }
        if (iconSize > 2.0f) {
            const Rect iconBox{iconX, rowRect.y + (rowRect.h - iconSize) * 0.5f, iconSize,
                               iconSize};
            icons::Folder(drawList, iconBox,
                          cutPending ? theme_.textFaint
                                     : (selected ? theme_.navSelectedIcon : theme_.accent));
        }
    } else if (iconSize > 2.0f) {
        const float fileSize = std::min(S(15.0f), rowRect.h);
        const Rect iconBox{iconX, rowRect.y + (rowRect.h - fileSize) * 0.5f, fileSize, fileSize};
        icons::File(drawList, iconBox,
                    cutPending ? theme_.textFaint
                               : (selected ? theme_.navSelectedText : theme_.textDim));
    }

    if (editingRow) {
        const Rect field = ExplorerInlineEditRect(panel, rowIndex);
        if (field.w > 1.0f && field.h > 1.0f) {
            drawList.AddRoundedRect(field, S(4.0f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(
                field, S(4.0f), std::max(1.0f, S(1.0f)),
                inlineEdit_.error.empty() ? theme_.fieldBorderFocus : theme_.danger);
            const int inputPx = Px(13.0f);
            const float padX = S(5.0f);
            RefreshInlineEditScroll();
            const float textStart = field.x + padX - inlineEdit_.scrollX;
            const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
            drawList.SetScissor(field.inset(S(1.0f)));
            if (!inlineEdit_.text.empty() && inlineEdit_.HasSelection()) {
                const float startX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX,
                                      field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!inlineEdit_.text.empty()) {
                drawList.AddText(fonts_, textStart, baseline, inlineEdit_.text,
                                 kFaceRegular, inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - inlineEdit_.blinkStart);
            const bool caretVisible =
                elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (caretVisible) {
                const float caretX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret,
                                                     kFaceRegular, inputPx);
                drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(8.0f)},
                                 theme_.accent);
            }
            drawList.ResetScissor();
            drawList.SetScissor(listRect);
        }
    } else if (maxTextWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(rowRect, textFace, textPx), row.name, textFace,
                                   textPx, textColor, maxTextWidth);
    }
}

void EditorWorkspace::DrawPlaceholder(DrawList& drawList, const Panel& panel) {
    const Rect& rect = panel.rect;
    const float top = panel.headerRect.bottom();
    const Rect body = panel.type == PanelType::SceneEditor
                          ? SceneBodyRect(panel)
                          : Rect{rect.x, top, rect.w, std::max(0.0f, rect.bottom() - top)};
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(body);

    const float centerY = body.y + body.h * 0.5f;
    const float iconSize = std::min(S(44.0f), std::min(body.w, body.h) * 0.3f);
    if (iconSize > S(10.0f)) {
        const Rect iconBox{body.x + (body.w - iconSize) * 0.5f,
                           centerY - S(34.0f) - iconSize * 0.5f, iconSize, iconSize};
        if (panel.type == PanelType::CodeEditor) {
            icons::Code(drawList, iconBox, theme_.textFaint);
        } else {
            icons::Cube(drawList, iconBox, theme_.textFaint);
        }
    }

    auto drawCentered = [&](const std::string& text, int face, int pixelSize, Color color,
                            float lineY, float lineHeight) {
        if (body.w <= S(16.0f)) {
            return;
        }
        const Rect lineRect{body.x, lineY, body.w, lineHeight};
        const float width = fonts_.Measure(text, face, pixelSize);
        const float maxWidth = body.w - S(16.0f);
        if (width <= maxWidth) {
            const float x = body.x + std::max(S(8.0f), (body.w - width) * 0.5f);
            drawList.AddText(fonts_, x, BaselineInRect(lineRect, face, pixelSize), text, face,
                             pixelSize, color);
        } else {
            drawList.AddTextEllipsized(fonts_, body.x + S(8.0f),
                                       BaselineInRect(lineRect, face, pixelSize), text, face,
                                       pixelSize, color, maxWidth);
        }
    };

    const int titlePx = Px(15.0f);
    const int subPx = Px(12.0f);
    const std::string title = PanelBaseLabel(panel.type);
    std::string subtitle;
    if (panel.type == PanelType::CodeEditor) {
        subtitle = "尚未打开文件";
    } else if (panel.type == PanelType::SceneEditor && !panel.scenePath.empty()) {
        subtitle = platform::PathToUtf8(panel.scenePath);
    } else {
        subtitle = "尚未创建场景";
    }
    const float titleY = centerY - S(4.0f);
    drawCentered(title, kFaceRegular, titlePx, theme_.textDim, titleY, S(26.0f));
    drawCentered(subtitle, kFaceRegular, subPx, theme_.textFaint, titleY + S(28.0f), S(20.0f));

    drawList.ResetScissor();
}

void EditorWorkspace::DrawSplitters(DrawList& drawList) {
    for (int i = 0; i < static_cast<int>(splitters_.size()); ++i) {
        const SplitterHit& splitter = splitters_[i];
        if (!splitter.node || splitter.node->bounds.w <= 0.0f ||
            splitter.node->bounds.h <= 0.0f) {
            continue;
        }
        const bool hovered =
            draggingPanelId_ < 0 &&
            (i == hoverSplitterIndex_ ||
             (activeSplitter_.node != nullptr && activeSplitter_.node == splitter.node));
        const Color color = hovered ? theme_.accent : theme_.divider;
        const float thickness = hovered ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
        const Rect& bounds = splitter.node->bounds;
        const float ratio = ClampSplitRatio(splitter.node, splitter.node->ratio, bounds);
        if (splitter.horizontal) {
            const float x = bounds.x + bounds.w * ratio;
            drawList.AddRect({x - thickness * 0.5f, bounds.y, thickness, bounds.h}, color);
        } else {
            const float y = bounds.y + bounds.h * ratio;
            drawList.AddRect({bounds.x, y - thickness * 0.5f, bounds.w, thickness}, color);
        }
    }
}

void EditorWorkspace::DrawDragOverlay(DrawList& drawList) {
    if (dropTargetId_ >= 0 && dropZone_ != DropZone::None) {
        const Panel* target = FindPanel(dropTargetId_);
        if (target && target->rect.w > S(12.0f) && target->rect.h > S(12.0f)) {
            const Rect& rect = target->rect;
            const float pad = S(5.0f);
            const float innerW = std::max(0.0f, rect.w - pad * 2.0f);
            const float innerH = std::max(0.0f, rect.h - pad * 2.0f);
            Rect highlight = rect.inset(pad);
            bool showLabel = true;
            const char* label = "";
            switch (dropZone_) {
            case DropZone::Left:
                highlight = {rect.x + pad, rect.y + pad, innerW * 0.5f, innerH};
                label = "停靠到左侧";
                break;
            case DropZone::Right:
                highlight = {rect.x + pad + innerW * 0.5f, rect.y + pad, innerW * 0.5f, innerH};
                label = "停靠到右侧";
                break;
            case DropZone::Top:
                highlight = {rect.x + pad, rect.y + pad, innerW, innerH * 0.5f};
                label = "停靠到上方";
                break;
            case DropZone::Bottom:
                highlight = {rect.x + pad, rect.y + pad + innerH * 0.5f, innerW, innerH * 0.5f};
                label = "停靠到下方";
                break;
            case DropZone::Center:
                highlight = rect.inset(pad);
                label = "交换位置";
                break;
            default:
                showLabel = false;
                break;
            }
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                const float radius = S(6.0f);
                drawList.AddRoundedRect(highlight, radius, WithAlpha(theme_.accent, 48));
                drawList.AddRoundedRectOutline(highlight, radius, std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 230));
                const int labelPx = Px(12.0f);
                const float textWidth = fonts_.Measure(label, kFaceRegular, labelPx);
                const float pillWidth = textWidth + S(20.0f);
                const float pillHeight = S(26.0f);
                if (showLabel && pillWidth < highlight.w - S(8.0f) &&
                    pillHeight < highlight.h - S(8.0f)) {
                    const Rect pill{highlight.center().x - pillWidth * 0.5f,
                                    highlight.center().y - pillHeight * 0.5f, pillWidth,
                                    pillHeight};
                    drawList.AddRoundedRect(pill, pillHeight * 0.5f, theme_.accent);
                    drawList.AddText(fonts_, pill.x + S(10.0f),
                                     BaselineInRect(pill, kFaceRegular, labelPx), label,
                                     kFaceRegular, labelPx, theme_.accentText);
                }
            }
        }
    }

    const Panel* dragged = FindPanel(draggingPanelId_);
    if (!dragged) {
        return;
    }
    const float ghostWidth = S(228.0f);
    const float ghostHeight = S(34.0f);
    float ghostX = mouseX_ + S(12.0f);
    float ghostY = mouseY_ + S(10.0f);
    if (ghostX + ghostWidth > width_ - S(6.0f)) {
        ghostX = mouseX_ - S(12.0f) - ghostWidth;
    }
    if (ghostY + ghostHeight > height_ - S(6.0f)) {
        ghostY = height_ - S(6.0f) - ghostHeight;
    }
    ghostX = std::max(S(6.0f), ghostX);
    ghostY = std::max(S(6.0f), ghostY);
    const float maxGhostWidth = std::max(0.0f, width_ - ghostX - S(4.0f));
    const Rect ghost{ghostX, ghostY, std::min(ghostWidth, maxGhostWidth),
                     std::min(ghostHeight, std::max(0.0f, height_ - ghostY - S(4.0f)))};
    if (ghost.w <= 0.0f || ghost.h <= 0.0f) {
        return;
    }
    drawList.AddRoundedRect(ghost, S(8.0f), WithAlpha(theme_.menuBg, 245));
    drawList.AddRoundedRectOutline(ghost, S(8.0f), std::max(1.0f, S(1.0f)), theme_.menuBorder);

    const float iconSize = std::min(S(16.0f), ghost.h);
    const Rect iconBox{ghost.x + S(10.0f), ghost.y + (ghost.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    switch (dragged->type) {
    case PanelType::FileExplorer:
        icons::Folder(drawList, iconBox, theme_.textDim);
        break;
    case PanelType::CodeEditor:
        icons::Code(drawList, iconBox, theme_.textDim);
        break;
    case PanelType::SceneEditor:
        icons::Cube(drawList, iconBox, theme_.textDim);
        break;
    }
    const float titleX = iconBox.right() + S(8.0f);
    const float titleWidth = std::max(0.0f, ghost.right() - S(10.0f) - titleX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, titleX, BaselineInRect(ghost, kFaceRegular, titlePx),
                                   dragged->title, kFaceRegular, titlePx, theme_.text,
                                   titleWidth);
    }
}

void EditorWorkspace::DrawFileDragOverlay(DrawList& drawList) {
    if (draggingFilesPanelId_ < 0 || draggingFiles_.empty()) {
        return;
    }
    bool dropTargetsScene = false;
    bool dropTargetsMaterial = false;
    if (fileDropPanelId_ >= 0) {
        Panel* target = FindPanel(fileDropPanelId_);
        if (target && fileDropKind_ == FileDropKind::SceneRendererMaterial &&
            target->type == PanelType::SceneEditor) {
            const SceneUiState& state = target->scene;
            const int index = fileDropRendererIndex_;
            if (index >= 0 &&
                static_cast<size_t>(index) < state.propertyLayout.meshRenderers.size()) {
                const SceneMeshRendererLayout& rendererLayout =
                    state.propertyLayout.meshRenderers[static_cast<size_t>(index)];
                const Rect& field = rendererLayout.fields[static_cast<int>(
                    ScenePropertyField::MeshRendererMaterialFile)];
                const Rect& button = rendererLayout.materialFileButton;
                if (field.w > 1.0f && button.w > 1.0f) {
                    const Rect highlight{field.x - S(2.0f), field.y - S(2.0f),
                                         button.right() - field.x + S(4.0f),
                                         std::max(field.h, button.h) + S(4.0f)};
                    drawList.SetScissor(target->rect);
                    drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 45));
                    drawList.AddRoundedRectOutline(highlight, S(7.0f),
                                                   std::max(2.0f, S(2.0f)),
                                                   WithAlpha(theme_.accent, 235));
                    drawList.ResetScissor();
                }
            }
        } else if (target && fileDropKind_ == FileDropKind::SceneScript &&
                   target->type == PanelType::SceneEditor) {
            const Rect highlight = SceneBodyRect(*target).inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 30));
                drawList.AddRoundedRectOutline(highlight, S(7.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && fileDropKind_ == FileDropKind::MaterialImage &&
                   target->type == PanelType::MaterialGraph && target->material) {
            const Rect targetRect = target->material->InspectorImageDropRect();
            const Rect highlight = targetRect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 40));
                drawList.AddRoundedRectOutline(highlight, S(7.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && fileDropKind_ == FileDropKind::CodePanel &&
                   target->type == PanelType::CodeEditor) {
            // Highlight the whole code panel (title row + editor body) to show
            // that the file will be opened in this panel.
            const Rect highlight = target->rect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(6.0f), WithAlpha(theme_.accent, 35));
                drawList.AddRoundedRectOutline(highlight, S(6.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && (target->type == PanelType::SceneEditor ||
                              target->type == PanelType::MaterialGraph)) {
            dropTargetsScene = target->type == PanelType::SceneEditor;
            dropTargetsMaterial = target->type == PanelType::MaterialGraph;
            const Rect highlight = dropTargetsMaterial
                                       ? target->rect.inset(S(2.0f))
                                       : target->headerRect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(6.0f),
                                        WithAlpha(theme_.accent, 45));
                drawList.AddRoundedRectOutline(highlight, S(6.0f),
                                               std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && target->type == PanelType::FileExplorer &&
                   !fileDropKey_.empty()) {
            const int row = FindExplorerRow(*target, fileDropKey_);
            if (row >= 0) {
                const Rect rowRect = ExplorerRowRect(target->id, row);
                const Rect clipRect =
                    row == 0 ? ExplorerTitleRect(*target) : ExplorerListRect(*target);
                const Rect highlight = rowRect.intersect(clipRect).inset(S(2.0f));
                if (highlight.w > 1.0f && highlight.h > 1.0f) {
                    drawList.SetScissor(target->rect);
                    drawList.AddRoundedRect(highlight, S(5.0f),
                                            WithAlpha(theme_.accent, 55));
                    drawList.AddRoundedRectOutline(highlight, S(5.0f),
                                                   std::max(2.0f, S(2.0f)),
                                                   WithAlpha(theme_.accent, 235));
                    drawList.ResetScissor();
                }
            }
        }
    }

    const int count = static_cast<int>(draggingFiles_.size());
    const bool sceneDrop = dropTargetsScene && count == 1 &&
                           IsSceneFilePath(draggingFiles_.front());
    const bool materialDrop = dropTargetsMaterial && count == 1 &&
                              IsMaterialFilePath(draggingFiles_.front());
    std::string label;
    if (fileDropKind_ == FileDropKind::SceneRendererMaterial) {
        label = "指定材质 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (fileDropKind_ == FileDropKind::MaterialImage) {
        label = "设置图片 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (fileDropKind_ == FileDropKind::CodePanel) {
        label = count == 1
                    ? "打开 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”"
                    : "打开 " + std::to_string(count) + " 个文件";
    } else if (sceneDrop) {
        label = "绑定 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (materialDrop) {
        label = "打开 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (count > 1) {
        label = "移动 " + std::to_string(count) + " 个项目";
    } else {
        label = "移动 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    }
    const int labelPx = Px(12.0f);
    const float maxLabelWidth = std::max(S(40.0f), width_ - S(12.0f) - S(24.0f));
    const std::string displayLabel =
        drawList.Ellipsize(fonts_, label, kFaceRegular, labelPx, maxLabelWidth);
    const float textWidth = fonts_.Measure(displayLabel, kFaceRegular, labelPx);
    const float pillWidth = textWidth + S(24.0f);
    const float pillHeight = S(28.0f);
    float x = mouseX_ + S(14.0f);
    float y = mouseY_ + S(12.0f);
    if (x + pillWidth > width_ - S(6.0f)) {
        x = mouseX_ - S(14.0f) - pillWidth;
    }
    if (y + pillHeight > height_ - S(6.0f)) {
        y = height_ - S(6.0f) - pillHeight;
    }
    x = std::max(S(6.0f), x);
    y = std::max(S(6.0f), y);
    const Rect pill{x, y, pillWidth, pillHeight};
    drawList.AddRoundedRect(pill, S(8.0f), WithAlpha(theme_.menuBg, 245));
    drawList.AddRoundedRectOutline(pill, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 200));
    drawList.AddText(fonts_, pill.x + S(12.0f),
                     BaselineInRect(pill, kFaceRegular, labelPx), displayLabel, kFaceRegular,
                     labelPx, theme_.text);
}

void EditorWorkspace::DrawActionOverlay(DrawList& drawList) {
    if (modal_.kind != ModalKind::None) {
        return;
    }
    if (!actionMenu_.open && actionMenu_.anim <= 0.001f) {
        return;
    }

    const float alpha = EaseOutCubic(actionMenu_.anim);
    if (alpha <= 0.001f) {
        return;
    }
    const float slide = (1.0f - alpha) * S(7.0f);
    Rect menu = actionMenu_.rect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const int itemPx = Px(13.0f);
    const int shortcutPx = Px(12.0f);
    for (int i = 0; i < ContextMenuItemCount(); ++i) {
        Rect item = actionMenu_.items[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.enabled[i];
        const bool pressed = enabled && actionMenu_.pressedItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.itemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * alpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx),
                         ContextMenuLabel(i), kFaceRegular,
                         itemPx, WithOpacity(textColor, alpha));
        const bool hasSubmenuArrow = ContextMenuItemHasSubmenu(i);
        const std::string shortcutText = ActionMenuShortcutAt(i);
        if (!shortcutText.empty()) {
            const float shortcutWidth = fonts_.Measure(shortcutText, kFaceRegular, shortcutPx);
            const Color shortcutColor = enabled ? theme_.textDim : theme_.textFaint;
            const float shortcutRight = item.right() - (hasSubmenuArrow ? S(24.0f) : S(10.0f));
            drawList.AddText(fonts_, shortcutRight - shortcutWidth,
                             BaselineInRect(item, kFaceRegular, shortcutPx), shortcutText,
                             kFaceRegular, shortcutPx, WithOpacity(shortcutColor, alpha));
        }
        if (hasSubmenuArrow) {
            const std::string arrow = ">";
            const float arrowWidth = fonts_.Measure(arrow, kFaceBold, shortcutPx);
            drawList.AddText(fonts_, item.right() - S(12.0f) - arrowWidth,
                             BaselineInRect(item, kFaceBold, shortcutPx), arrow, kFaceBold,
                             shortcutPx, WithOpacity(theme_.textDim, alpha));
        }
        if (ContextMenuHasSeparatorAfter(i)) {
            const float separatorY = item.bottom() + S(4.5f);
            drawList.AddRect({menu.x + S(8.0f), separatorY, menu.w - S(16.0f),
                              std::max(1.0f, S(1.0f))},
                             WithOpacity(theme_.divider, alpha));
        }
    }
    DrawActionSubmenu(drawList, alpha, slide);
    DrawActionChildSubmenu(drawList, alpha, slide);
}

void EditorWorkspace::DrawModal(DrawList& drawList) {
    if (modal_.kind == ModalKind::None) {
        return;
    }
    drawList.AddRect(WorkArea(), theme_.overlay);
    const Rect& dialog = modal_.dialogRect;
    if (dialog.w <= 0.0f || dialog.h <= 0.0f) {
        return;
    }
    drawList.AddRoundedRect({dialog.x + S(2.0f), dialog.y + S(8.0f), dialog.w, dialog.h},
                            S(12.0f), WithAlpha(theme_.shadow, 135));
    drawList.AddRoundedRect(dialog, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(dialog, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);

    const int titlePx = Px(15.0f);
    const int descPx = Px(13.0f);
    const int hintPx = Px(12.0f);
    drawList.AddTextEllipsized(fonts_, modal_.titleRect.x,
                               BaselineInRect(modal_.titleRect, kFaceBold, titlePx), modal_.title,
                               kFaceBold, titlePx, theme_.text, modal_.titleRect.w);
    drawList.AddTextEllipsized(
        fonts_, modal_.descRect.x,
        BaselineInRect({modal_.descRect.x, modal_.descRect.y, modal_.descRect.w, S(22.0f)},
                       kFaceRegular, descPx),
        modal_.description, kFaceRegular, descPx, theme_.textDim, modal_.descRect.w);
    if (!modal_.error.empty()) {
        drawList.AddTextEllipsized(fonts_, modal_.errorRect.x,
                                   BaselineInRect(modal_.errorRect, kFaceRegular, hintPx),
                                   modal_.error, kFaceRegular, hintPx, theme_.danger,
                                   modal_.errorRect.w);
    } else if (!modal_.detail.empty()) {
        drawList.AddTextEllipsized(fonts_, modal_.errorRect.x,
                                   BaselineInRect(modal_.errorRect, kFaceRegular, hintPx),
                                   modal_.detail, kFaceRegular, hintPx, theme_.textFaint,
                                   modal_.errorRect.w);
    }

    if (modal_.kind == ModalKind::PermanentDeleteConfirm) {
        const float boxSize = S(16.0f);
        const Rect box{modal_.checkboxRect.x,
                       modal_.checkboxRect.y + (modal_.checkboxRect.h - boxSize) * 0.5f, boxSize,
                       boxSize};
        const bool checkboxHover = modal_.checkboxRect.contains(mouseX_, mouseY_);
        const bool checkboxPressed = modalPressed_ == ModalButton::Checkbox &&
                                     modal_.checkboxRect.contains(mouseX_, mouseY_);
        if (modal_.skipChecked) {
            drawList.AddRoundedRect(box, S(4.0f),
                                    checkboxPressed ? theme_.accentPressed : theme_.accent);
            icons::Check(drawList, box.inset(S(3.0f)), theme_.accentText);
        } else {
            drawList.AddRoundedRect(box, S(4.0f),
                                    checkboxHover ? theme_.menuHover : theme_.fieldBg);
            drawList.AddRoundedRectOutline(box, S(4.0f), std::max(1.0f, S(1.0f)),
                                           checkboxHover ? theme_.accent : theme_.fieldBorder);
        }
        const int checkPx = Px(12.0f);
        drawList.AddText(fonts_, modal_.checkboxRect.x + boxSize + S(8.0f),
                         BaselineInRect(modal_.checkboxRect, kFaceRegular, checkPx), "下次不警告",
                         kFaceRegular, checkPx, theme_.text);
    }

    const int buttonPx = Px(13.0f);
    auto drawButton = [&](const Rect& rect, const std::string& label, bool primary, bool danger,
                          bool hovered, bool pressed) {
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            return;
        }
        const float radius = S(7.0f);
        Color textColor = theme_.text;
        if (primary) {
            Color background = theme_.accent;
            if (danger) {
                background = pressed ? Mix(theme_.danger, theme_.shadow, 0.18f)
                                     : hovered ? Mix(theme_.danger, Color{255, 255, 255, 255},
                                                     0.12f)
                                               : theme_.danger;
            } else {
                background = pressed ? theme_.accentPressed
                                     : hovered ? theme_.accentHover : theme_.accent;
            }
            drawList.AddRoundedRect(rect, radius, background);
            textColor = theme_.accentText;
        } else {
            if (hovered || pressed) {
                drawList.AddRoundedRect(rect, radius,
                                        pressed ? theme_.menuHover
                                                : WithAlpha(theme_.navHover, 235));
            }
            drawList.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorder);
            if (danger) {
                textColor = theme_.danger;
            }
        }
        const float width = fonts_.Measure(label, kFaceRegular, buttonPx);
        const float x = rect.x + std::max(0.0f, (rect.w - width) * 0.5f);
        drawList.AddText(fonts_, x, BaselineInRect(rect, kFaceRegular, buttonPx), label,
                         kFaceRegular, buttonPx, textColor);
    };

    const bool cancelHover = modal_.cancelRect.contains(mouseX_, mouseY_);
    const bool confirmHover = modal_.confirmRect.contains(mouseX_, mouseY_);
    const bool discardHover = modal_.discardRect.contains(mouseX_, mouseY_);
    drawButton(modal_.cancelRect, "取消", false, false, cancelHover,
               modalPressed_ == ModalButton::Cancel &&
                   modal_.cancelRect.contains(mouseX_, mouseY_));
    if (modal_.kind == ModalKind::UnsavedSceneChanges ||
        modal_.kind == ModalKind::UnsavedCodeChanges) {
        drawButton(modal_.discardRect, "不保存", false, true, discardHover,
                   modalPressed_ == ModalButton::Discard &&
                       modal_.discardRect.contains(mouseX_, mouseY_));
    }
    drawButton(modal_.confirmRect, modal_.confirmLabel, true, modal_.danger, confirmHover,
               modalPressed_ == ModalButton::Confirm &&
                   modal_.confirmRect.contains(mouseX_, mouseY_));
}

} // namespace intro
