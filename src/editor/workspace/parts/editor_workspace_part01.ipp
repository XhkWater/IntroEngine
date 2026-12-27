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
