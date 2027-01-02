#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/common.h"
#include "editor/code/code_editor.h"
#include "scene/scene.h"
#include "script/scripting.h"
#include "ui/shortcuts.h"
#include "ui/text_edit.h"
#include "render/theme.h"
#include "render/ui_widgets.h"
#include "core/ui_types.h"
#include "plugin/plugin_manager.h"

namespace intro {

class DrawList;
class FontAtlas;
class MaterialEditor;
class Terminal;
struct SceneMaterialRuntime;

enum class PanelType {
    FileExplorer,
    CodeEditor,
    SceneEditor,
    MaterialGraph,
    Terminal,
    Plugin,
};

enum class DropZone {
    None,
    Left,
    Right,
    Top,
    Bottom,
    Center,
};

enum class ExplorerAction {
    NewFile = 0,
    NewFolder = 1,
    Copy = 2,
    Cut = 3,
    Paste = 4,
    Rename = 5,
    Delete = 6,
    Refresh = 7,
    EditRoot = 8,
    ShowInExplorer = 9,
    Count = 10,
};

enum class OutlinerAction {
    AddObject = 0,
    NewCollection = 1,
    SetChildObject = 2,
    Copy = 3,
    Cut = 4,
    Paste = 5,
    SelectAll = 6,
    Rename = 7,
    Delete = 8,
    Count = 9,
};

// Editable fields of the scene properties panel. Name is an object property
// rather than a component; Position..Scale belong to Transform and the
// Light... / Shadow... fields belong to the Unity-style Light component.
// Camera... fields belong to Unity's Camera component.
enum class ScenePropertyField : int {
    None = -1,
    Name = 0,
    PositionX = 1,
    PositionY = 2,
    PositionZ = 3,
    RotationX = 4,
    RotationY = 5,
    RotationZ = 6,
    ScaleX = 7,
    ScaleY = 8,
    ScaleZ = 9,
    LightType = 10,
    LightColor = 11,
    LightMode = 12,
    LightIntensity = 13,
    LightIndirectMultiplier = 14,
    LightRange = 15,
    LightSpotAngle = 16,
    LightInnerSpotAngle = 17,
    LightAreaShape = 18,
    LightWidth = 19,
    LightHeight = 20,
    LightRadius = 21,
    ShadowType = 22,
    ShadowStrength = 23,
    ShadowBias = 24,
    ShadowNormalBias = 25,
    ShadowNearPlane = 26,
    MeshRendererId = 27,
    MeshRendererMaterialFile = 28,
    MeshRendererMaterialMode = 29,
    CameraBackgroundColor = 30,
    CameraProjection = 31,
    CameraFieldOfView = 32,
    CameraOrthographicSize = 33,
    CameraNearClipPlane = 34,
    CameraFarClipPlane = 35,
    CameraViewportX = 36,
    CameraViewportY = 37,
    CameraViewportWidth = 38,
    CameraViewportHeight = 39,
    BoneHeadX = 40,
    BoneHeadY = 41,
    BoneHeadZ = 42,
    BoneTailX = 43,
    BoneTailY = 44,
    BoneTailZ = 45,
    BoneRotationX = 46,
    BoneRotationY = 47,
    BoneRotationZ = 48,
    BoneConstraintEnabled = 49,
    BoneConstraintTargetObject = 50,
    BoneConstraintTargetBone = 51,
    BoneConstraintInfluence = 52,
    BoneConstraintSetInverse = 53,
    BoneConstraintClearInverse = 54,
    ColliderIsTrigger = 55,
    ColliderFriction = 56,
    ColliderBounciness = 57,
    ColliderShape = 58,
    ColliderBoxPositionX = 59,
    ColliderBoxPositionY = 60,
    ColliderBoxPositionZ = 61,
    ColliderBoxRotationX = 62,
    ColliderBoxRotationY = 63,
    ColliderBoxRotationZ = 64,
    ColliderBoxScaleX = 65,
    ColliderBoxScaleY = 66,
    ColliderBoxScaleZ = 67,
    ColliderCapsulePositionX = 68,
    ColliderCapsulePositionY = 69,
    ColliderCapsulePositionZ = 70,
    ColliderCapsuleRadius = 71,
    ColliderCapsuleHeight = 72,
    ColliderCapsuleDirection = 73,
    RigidbodyMass = 74,
    RigidbodyDrag = 75,
    RigidbodyAngularDrag = 76,
    RigidbodyUseGravity = 77,
    RigidbodyInterpolate = 78,
    Count = 79,
};

// Top-left mode capsule of the 3D viewport. Object Mode selects whole objects,
// Edit Mode edits geometry and Material Mode assigns faces to Mesh Renderers.
enum class SceneViewportMode {
    Object = 0,
    Edit = 1,
    Material = 2,
    Pose = 3,
};
constexpr int kSceneViewportModeCount = 4;

// One selected skeleton joint in Object Mode. `tail == false` is the bone's
// rest head (起点), `tail == true` its rest tail (终点). G in Object Mode moves
// this joint without touching the owning object's Transform.
struct SceneBoneJointSelection {
    int objectId = -1;
    int boneIndex = -1;
    bool tail = false;

    bool Valid() const { return objectId >= 0 && boneIndex >= 0; }
};

// One rest joint captured when a multi-joint G starts. `inversePose` maps the
// pointer delta back through the bone's evaluated pose into rest space.
struct SceneBoneJointSnapshot {
    int objectId = -1;
    int boneIndex = -1;
    bool tail = false;
    Vec3 original{};
    Mat4 inversePose = IdentityMat4();
};

// Live look-through state of the selected Camera component. Previewing never
// edits the observation camera below: the orbit view is left untouched and
// becomes visible again as soon as the preview ends.
struct SceneCameraPreviewState {
    bool active = false;
    int objectId = -1;
    // Resolved world-space camera basis from the object's Transform.
    Vec3 eye{};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, -1.0f};
    // Resolved lens / projection settings of the Camera component.
    bool perspective = true;
    float tanHalfFov = 1.0f;
    float orthoSize = 5.0f;
    float nearPlane = 0.05f;
    Vec3 background{0.19215687f, 0.30196078f, 0.47450980f};
    float viewportX = 0.0f;
    float viewportY = 0.0f;
    float viewportWidth = 1.0f;
    float viewportHeight = 1.0f;

    // Screen-space rectangle of the Camera component's normalized viewport
    // rect inside the 3D pane. Unity's rect starts at the bottom-left.
    Rect FrameRect(const Rect& body) const {
        if (!(viewportWidth > 1.0e-4f) || !(viewportHeight > 1.0e-4f)) {
            return body;
        }
        const float x = std::clamp(viewportX, 0.0f, 1.0f);
        const float y = std::clamp(viewportY, 0.0f, 1.0f);
        const float w = std::clamp(viewportWidth, 0.0f, 1.0f - x);
        const float h = std::clamp(viewportHeight, 0.0f, 1.0f - y);
        if (!(w > 1.0e-4f) || !(h > 1.0e-4f)) {
            return body;
        }
        return {body.x + x * body.w, body.y + (1.0f - y - h) * body.h, w * body.w,
                h * body.h};
    }
};

// Orbit camera state of a scene editor viewport.
struct SceneViewState {
    float yaw = 0.78539816f;    // radians around the world Z axis
    float pitch = 0.52359878f;  // radians above the ground plane
    float distance = 14.0f;
    Vec3 target{};
    bool perspective = true;
    bool animating = false;
    float animFromYaw = 0.0f;
    float animFromPitch = 0.0f;
    float animToYaw = 0.0f;
    float animToPitch = 0.0f;
    float animFinalYaw = 0.0f;
    float animElapsed = 0.0f;
    float animDuration = 0.22f;
    double animLastTime = 0.0;
    // Transient look-through preview of the selected scene Camera. Not saved
    // with editorCamera and never changes the orbit fields above.
    SceneCameraPreviewState cameraPreview;
    // Editor-only switch for drawing HUD panels in this viewport. Toggled by
    // the scene viewport context menu ("开启/关闭调试HUD"); runtime players
    // always draw HUD UI.
    bool debugHud = true;
};

// Camera-space depth buffer of the shaded scene geometry, as rasterised by
// DrawSceneMeshObjects for the current viewport frame. Depth is the distance
// along the camera forward axis (the same value as solidDepth in the mesh
// renderer), one cell per `cell` logical pixels starting at `body`'s top-left.
// The ground grid tests against it so lines in front of an object stay
// visible over that object while lines behind it are hidden.
struct SceneViewportDepthView {
    const float* depth = nullptr;
    int width = 0;
    int height = 0;
    float cell = 0.0f;
    Rect body{};

    bool Valid() const { return depth != nullptr && width > 0 && height > 0 && cell > 0.0f; }
};

// Closest/farthest orbit distance reachable by wheel, trackpad and +/- zoom.
// The lower bound is deliberately small so small details can be inspected
// closely; the viewport grid stops subdividing at its fixed 0.5-unit cell and
// stays clean at this range as well.
constexpr float kSceneViewMinDistance = 0.01f;
constexpr float kSceneViewMaxDistance = 2000.0f;

// View of the docked UV editor's infinite texture plane. `zoom` scales the
// default 1.4-UV-unit span around `center`, the UV coordinate shown at the
// centre of the canvas. At zoom 1, center (0.5, 0.5) reproduces the original
// unit-tile framing with a 0.2-UV margin on every side.
struct UvEditorView {
    float zoom = 1.0f;
    Vec2 center{0.5f, 0.5f};
};

constexpr float kUvEditorBaseSpan = 1.4f;
constexpr float kUvEditorMinZoom = 0.1f;
constexpr float kUvEditorMaxZoom = 32.0f;

inline float UvEditorPixelsPerUnit(const Rect& canvas, const UvEditorView& view) {
    return std::max(1.0f, canvas.w) * view.zoom / kUvEditorBaseSpan;
}

inline Vec2 UvEditorToCanvas(const Rect& canvas, const UvEditorView& view, const Vec2& uv) {
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    const Vec2 centre = canvas.center();
    return {centre.x + (uv.x - view.center.x) * pixelsPerUnit,
            centre.y - (uv.y - view.center.y) * pixelsPerUnit};
}

inline Vec2 UvCanvasToEditor(const Rect& canvas, const UvEditorView& view, float x, float y) {
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    const Vec2 centre = canvas.center();
    return {view.center.x + (x - centre.x) / pixelsPerUnit,
            view.center.y + (centre.y - y) / pixelsPerUnit};
}

// Blender-style modal transform of the selected objects in the 3D viewport.
enum class SceneTransformMode {
    None,
    Grab,    // G
    Rotate,  // R
    Scale,   // S
    Extrude, // E in Edit Mode: move freshly extruded geometry
};

enum class SceneTransformAxis {
    None = 0,
    X = 1,
    Y = 2,
    Z = 3,
};

// Blender-style mesh element selection in Edit Mode (keys 1 / 2 / 3).
enum class SceneMeshSelectMode {
    Vertex = 0,
    Edge = 1,
    Face = 2,
};

// One clicked Knife point. Snapped points reference a visible vertex or an
// original mesh edge (canonical parameter from the lower vertex id); free
// points only carry their viewport position. `screen` is where the point was
// placed (or the projected snapped position) and drives the cut preview.
struct SceneKnifePoint {
    Vec3 local{};
    Vec2 screen{};
    bool onVertex = false;
    uint32_t vertex = 0;
    bool onEdge = false;
    uint64_t edgeKey = 0;
    float edgeT = 0.0f;
};

constexpr int kSceneMeshSubdivideMinCuts = 1;

enum class SceneTransformTarget {
    Objects,
    MeshVertices,
    // Modal G / R / S acting on the selected UV vertices / edges / faces in
    // the docked UV editor (2D UV space instead of world space).
    UvElements,
    // S on area lights resizes the emitting surface (Width / Height or
    // Radius) instead of scaling the object's Transform.
    AreaLightEmitter,
    // R in Pose Mode rotates the selected bone around its rest head.
    PoseBone,
    // G in Object Mode moves one selected bone joint (rest head or tail).
    BoneJoint,
    // G / R / S on UI widgets in the plane of their owning UI panel.
    UiObjects,
    // G / R / S on the active object's Collider shape while "编辑碰撞体" is on.
    Collider,
};

// The dockable panel area below the editor menu bar.
//
// Layout is a binary split tree. Every leaf owns exactly one panel, so the
// same editor window can host any number of file explorers (and the code /
// scene placeholders). Panels can be dragged onto a panel edge to split it or
// onto its center to swap places, and every split boundary is a draggable
// splitter.
class EditorWorkspace {
public:
    struct Panel;
    explicit EditorWorkspace(FontAtlas& fonts,
                             std::filesystem::path projectRoot = {});
    ~EditorWorkspace();

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    // Selects which window is being updated/drawn: 0 is the main editor
    // window; each floating window hosts its own container with an independent
    // split layout tree (several panels laid out like the main window).
    void SetTargetContainer(int containerId);
    int TargetContainer() const { return targetContainer_; }
    bool ContainerExists(int containerId) const;
    bool IsPanelFloating(int panelId) const;
    bool HasPanel(int panelId) const;
    int ContainerOfPanel(int panelId) const;
    std::vector<int> ContainerPanels(int containerId) const;
    std::string ContainerTitle(int containerId) const;
    // Hover position of the target currently being updated/drawn. Floating
    // panel windows save and restore the main window's position around their
    // own update/draw pass.
    float MouseX() const { return mouseX_; }
    float MouseY() const { return mouseY_; }
    void RestoreMousePosition(float x, float y) {
        mouseX_ = x;
        mouseY_ = y;
    }
    // Moves a panel out of its current container into a brand-new floating
    // container (single panel). Returns the new container id, or -1 on failure.
    int CreateFloatingContainer(int panelId);
    // Moves a panel into another container (0 = main window, >0 = floating
    // window) and docks it into that container's split tree at the given
    // workspace point (x, y), splitting the target panel there. An emptied
    // floating source container is removed. Both keep the panel's state.
    bool MovePanelToContainer(int panelId, int targetContainerId, float x, float y);
    // Moves every panel of a floating container into another container.
    bool DockContainer(int containerId, int targetContainerId, float x, float y);
    // Closes a panel the same way the title-row close button does, including
    // the unsaved-scene prompt. Returns true when the panel is gone.
    bool RequestClosePanelById(int panelId);
    std::string PanelTitle(int panelId) const;
    // Raised when a panel title-row drag leaves its window (or is released
    // over another window): the panel has already been moved into the new
    // container `containerId`; the host opens a window for it at the pointer
    // with this grab offset and panel size (framebuffer pixels). `dragging`
    // is true while the mouse button is still held (the new window keeps
    // following the pointer until release).
    std::function<void(int panelId, int containerId, float offsetX, float offsetY,
                       float width, float height, bool dragging)>
        onFloatPanelRequested;
    // Returns the container id of the window under the screen cursor,
    // excluding `excludeContainerId`, or -1 when the cursor is over the desktop
    // or the excluded window. Lets a drag cross into another window even when
    // the source window still contains the pointer geometrically.
    std::function<int(int excludeContainerId)> onCursorOverOtherWindow;
    void SetProjectRoot(const std::filesystem::path& root);
    void SetShortcuts(ShortcutManager* shortcuts);
    ShortcutManager& ShortcutStore() {
        return shortcuts_ ? *shortcuts_ : fallbackShortcuts_;
    }
    const std::filesystem::path& Root() const { return projectRoot_; }
    // Project settings: display name persisted in project.intro ("name"),
    // used by the start page and packaged EXE/folder names.
    std::string ProjectName() const;
    bool SetProjectName(const std::string& name, std::string* error = nullptr);
    // Project settings: default scene, persisted in project.intro. When unset
    // the first .iscene file added to the project (oldest file) is used.
    std::vector<std::filesystem::path> ProjectSceneFiles() const;
    // Scenes listed under 项目设置 > 包含场景. The default scene is always
    // present; only these scenes are shipped and accepted by SwitchTo.
    std::vector<std::filesystem::path> ProjectIncludedScenes() const;
    std::filesystem::path DefaultScenePath() const;
    bool ProjectSceneIsIncluded(const std::filesystem::path& path) const;
    bool AddProjectIncludedScene(const std::filesystem::path& path,
                                 std::string* error = nullptr);
    bool RemoveProjectIncludedScene(const std::filesystem::path& path,
                                    std::string* error = nullptr);
    bool SetDefaultScenePath(const std::filesystem::path& path);
    // Project settings: FixedUpdate interval in seconds (project.intro
    // "fixedTimestep"; default 0.02, allowed range 0.001..10).
    float ProjectFixedInterval() const;
    bool SetProjectFixedInterval(float seconds);
    // Project settings: offline render mode (运行 -> 渲染). "renderFps" is the
    // simulation/render frame rate (default 30, range 1..240) and
    // "renderEndFrame" the number of frames written to the MP4 (default 300,
    // range 1..100000).
    int ProjectRenderFps() const;
    bool SetProjectRenderFps(int fps);
    int ProjectRenderEndFrame() const;
    bool SetProjectRenderEndFrame(int endFrame);
    // Preferences shared by editor windows (defaults to no persistence).
    void SetPreferencesPath(const std::filesystem::path& path);
    bool SkipPermanentDeleteWarning() const { return skipPermanentDeleteWarning_; }
    // Test/preview hook: replace the Windows Recycle Bin move with a custom handler.
    void SetRecycleBinHandlerForPreview(
        std::function<bool(const std::filesystem::path&)> handler) {
        recycleBinHandler_ = std::move(handler);
    }
    void PreloadFonts();

    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Opens another panel. With no existing panels it covers the whole
    // workspace; otherwise it splits the active panel along its longer side.
    int OpenPanel(PanelType type);
    // Opens a dockable panel owned by a plugin panel type registered through
    // IntroHostApi::register_panel_type. The plugin draws its content through
    // the Vulkan draw callback; this host draws only the title bar and close button.
    int OpenPluginPanel(const std::string& typeId, const std::string& title,
                        bool activate = true);
    bool ClosePluginPanel(int panelId);
    void ClosePluginPanelsByType(const std::string& typeId);
    bool SetPluginPanelTitle(int panelId, const std::string& title);
    bool ActivatePluginPanel(int panelId);
    // Visible plugin panel content rectangles (framebuffer pixels) for drawing.
    std::vector<PluginPanelSurface> PluginPanelSurfaces() const;
    // Opens a scene editor (or reuses an existing one) and binds it to the
    // given .iscene file.
    int OpenSceneEditor(const std::filesystem::path& scenePath);
    // Binds a dropped .iscene file to the scene editor under the point.
    bool DropSceneFileAt(float x, float y, const std::filesystem::path& path);
    // Opens a file activated in the file explorer (double-click / Enter):
    // .exe runs directly, .iscene opens a new scene editor bound to the file,
    // .imaterial binds the material editor, other files open as a code editor
    // tab (creating a code editor panel when none exists).
    bool OpenPathFromExplorer(const std::filesystem::path& path);
    // Test/preview hook: replaces the real process launch for .exe files.
    std::function<bool(const std::filesystem::path&)> launchExecutableHandler;
    // Request for the host window to open the independent scene picker window.
    std::function<void(int panelId, const std::filesystem::path& initial)> onBrowseSceneFile;
    // Request for the host window to open the scene picker in Append / Link
    // mode. The host calls AppendSceneFromFile / LinkSceneFromFile on accept.
    std::function<void(int panelId, bool link, const std::filesystem::path& initial)>
        onPickSceneReference;
    // Request for the host window to open the independent scene settings window.
    std::function<void(int panelId)> onOpenSceneSettings;
    bool BindSceneFile(int panelId, const std::filesystem::path& path);
    // Blender-style 追加: copies another .iscene's collections, objects and
    // actions into this scene as independent, editable data. Returns the first
    // new top-level id, or -1 on failure.
    int AppendSceneFromFile(int panelId, const std::filesystem::path& sourcePath,
                            int targetCollectionId = -1, std::string* error = nullptr);
    // Blender-style 关联: links another .iscene under a read-only root
    // collection and records it for refresh from the source file. Returns the
    // linked root collection id, or -1 on failure.
    int LinkSceneFromFile(int panelId, const std::filesystem::path& sourcePath,
                          std::string* error = nullptr);
    // Re-resolves all linked scenes of a panel against its scene directory.
    bool RefreshLinkedScenesForPanel(int panelId, std::string* error = nullptr);
    bool SceneObjectIsLinkedForPreview(int panelId, int objectId) const;
    // Binds an existing .imaterial document to the material panel with the
    // given id. Returns false (leaving the previous graph/title untouched)
    // when the path is not a readable material document.
    bool BindMaterialFile(int panelId, const std::filesystem::path& path);
    // Opens a dropped .imaterial file anywhere on the material panel.
    bool DropMaterialFileAt(float x, float y, const std::filesystem::path& path);
    // Copies files/folders dropped from Windows Explorer or the desktop into
    // the file explorer panel under the point (onto its hovered folder, the
    // selected folder, or the project root). Returns true when the drop landed
    // on a file explorer and at least one item was copied.
    bool DropExternalFilesAt(float x, float y,
                             const std::vector<std::filesystem::path>& paths);
    // Request for the host window to open the independent material picker.
    std::function<void(int panelId, const std::filesystem::path& initial)> onBrowseMaterialFile;
    // Request for the host window to open the independent material picker
    // for one Mesh Renderer of the active object in a scene panel.
    std::function<void(int panelId, int objectId, int rendererIndex,
                       const std::filesystem::path& initial)>
        onBrowseSceneMaterialFile;
    // Request for the host window to open the independent project image picker
    // for the Image Texture node `nodeId` of the material panel `panelId`.
    std::function<void(int panelId, int nodeId, const std::string& currentStoredPath)>
        onBrowseImageFile;
    // Request for the host window to open an image / font picker for one
    // property of an object's UI component (field is the SceneUiField index).
    std::function<void(int panelId, int objectId, bool font,
                       const std::filesystem::path& initial)>
        onBrowseSceneUiFile;
    // Applies an image chosen/dropped through the host picker to an Image
    // Texture node, recording one undoable material history entry.
    bool SetMaterialImagePath(int panelId, int nodeId, const std::filesystem::path& path,
                              std::string* error = nullptr);
    // Applies a material file picked/dropped for one Mesh Renderer field,
    // recording one undoable scene history entry ("修改材质文件").
    bool SetSceneMeshRendererMaterialFile(int panelId, int objectId, int rendererIndex,
                                          const std::filesystem::path& path,
                                          std::string* error = nullptr);
    // Applies an image / font chosen through the host picker to one property
    // of an object's UI component (field 4 = image, 7 = font).
    bool SetSceneUiFile(int panelId, int objectId, int field,
                        const std::filesystem::path& path, std::string* error = nullptr);
    int PanelCount() const { return static_cast<int>(panels_.size()); }
    int ExplorerCount() const;
    // Code editor panels (multi-tab, Vulkan-drawn).
    CodeEditor* CodePanel(int panelId);
    const CodeEditor* CodePanel(int panelId) const;
    bool OpenCodeFile(int panelId, const std::filesystem::path& path);
    // Opens a source file in the active code panel, or the first code panel,
    // creating a new code panel when none exists. Returns the panel id.
    int OpenCodeFileInPanel(const std::filesystem::path& path);
    bool CodeDirty(int panelId) const;
    bool SaveCode(int panelId);
    bool SaveActiveCode();
    int SplitterCount() const { return static_cast<int>(splitters_.size()); }
    Rect WorkArea() const;
    void ResetPanelsForPreview();
    bool ExpandExplorerPathForPreview(int panelId, const std::filesystem::path& directory);
    // Dock layout persistence (panel tree, split ratios, active panel).
    std::string SerializeLayout() const;
    bool RestoreLayout(const std::string& layoutJson);

    // Introspection helpers used by previews and the self-test.
    int PanelIdAt(int index) const;
    PanelType PanelTypeAt(int index) const;
    std::string PanelTitleAt(int index) const;
    // Material blueprint panel owned by the workspace. Returns nullptr when
    // panelId does not refer to a material editor.
    MaterialEditor* MaterialPanel(int panelId);
    const MaterialEditor* MaterialPanel(int panelId) const;
    const std::filesystem::path& ScenePath(int panelId) const;
    float SceneViewYaw(int panelId) const;
    float SceneViewPitch(int panelId) const;
    float SceneViewDistance(int panelId) const;
    bool SceneViewPerspective(int panelId) const;
    float SceneViewRatio(int panelId) const;
    Vec3 SceneViewTarget(int panelId) const;
    Rect SceneViewBodyRect(int panelId) const {
        const Panel* panel = FindPanel(panelId);
        return panel && panel->type == PanelType::SceneEditor ? SceneBodyRect(*panel)
                                                               : Rect{};
    }
    bool SceneViewAnimating(int panelId) const;
    // Scene editor "调试HUD": when false, HUD panels (and their children) are
    // not drawn in the editor viewport. World-space panels are unaffected.
    bool SceneDebugHudEnabled(int panelId) const;
    bool SetSceneDebugHudEnabled(int panelId, bool enabled);
    // True while the panel's 3D view renders live through the selected
    // object's Camera component instead of the editor observation camera.
    bool SceneCameraPreviewActive(int panelId) const;
    int SceneCameraPreviewObject(int panelId) const;
    // Preview / self-test hook: place the observation camera directly.
    void SetSceneViewForPreview(int panelId, float yaw, float pitch, float distance,
                                const Vec3& target, bool perspective = true);
    // Blender-style fly navigation (Shift+` by default). While active the
    // window captures the pointer and feeds relative motion through UiInput;
    // the camera is only a view state and never dirties the scene.
    bool SceneFlyActive() const { return sceneFly_.active; }
    bool SceneFlyActiveForPanel(int panelId) const {
        return sceneFly_.active && sceneFly_.panelId == panelId;
    }
    float SceneFlySpeed() const { return sceneFly_.speed; }
    // Restores the view from before fly navigation started and ends it.
    void CancelSceneFlyNavigation();
    // Continuous grab in the 3D viewport: while a mouse button pressed inside
    // the viewport is held (or a viewport modal transform is active), leaving
    // the view wraps to the opposite edge. The host window consumes this
    // framebuffer-space target and warps the OS cursor there.
    bool ConsumeSceneCursorWarp(float* x, float* y);
    void CancelScenePointerWrap();
    // 3D viewport object picking / marquee selection introspection.
    bool SceneMarqueeActive() const;
    Rect SceneMarqueeRect() const;
    int HoverSceneObjectId() const { return hoverSceneObjectId_; }
    Rect SceneObjectViewportRect(int panelId, int objectId) const;
    Rect SceneObjectVisibilityRect(int panelId);
    bool SceneObjectVisible(int panelId, int objectId) const;
    int SceneUiFieldCount(int panelId);
    Rect SceneUiFieldRect(int panelId, int field);
    Rect PanelRect(int panelId) const;
    Rect PanelHeaderRect(int panelId) const;
    // Drag/title row of a panel. File explorers no longer draw a separate
    // header: their title row is the pinned project-root row.
    Rect PanelTitleRect(int panelId) const;
    Rect PanelCloseRect(int panelId) const;
    int ActivePanelId() const { return activePanelId_; }
    // Scene editor: outliner / properties / document persistence helpers.
    bool SceneDirty(int panelId) const;
    bool SaveScene(int panelId);
    bool SaveActiveScene();
    // Saves every dirty code tab and every loaded scene editor before
    // File -> Package reads the project from disk. Returns false if any file
    // could not be written (packaging then uses whatever is on disk).
    bool SaveAllForPackage();
    // Blender-style Object -> Shade Smooth / Shade Flat for every selected mesh
    // object of a scene panel. Records one history entry ("平滑着色" /
    // "平直着色") when at least one mesh actually changed. Returns false in
    // Edit / UV material mode, without a selected mesh or when already in the
    // requested shading state. Both actions clear the auto-smooth angle.
    bool SetSelectedSceneObjectsSmoothShading(int panelId, bool smooth);
    // Blender's Shade Auto Smooth: smooth shading, but vertex normals only
    // bridge edges whose dihedral angle is within the 30 degree threshold.
    // Records one "自动平滑着色" history entry when at least one mesh changed.
    bool SetSelectedSceneObjectsAutoSmoothShading(int panelId);
    // Blender-style Object -> Join: merges the selected mesh objects into the
    // active mesh object (or the first selected mesh) while preserving their
    // world-space geometry, UVs, wire edges and renderer material bindings.
    bool SceneSelectionCanJoin(int panelId) const;
    bool JoinSelectedSceneObjects(int panelId);
    // Scene editing history. Every committed edit is one entry; the entry at
    // SceneHistoryIndex is the document currently on screen. Undo / redo move
    // through the entries, and JumpSceneHistory restores any entry directly
    // (the Edit -> 重做历史 menu uses this for its timeline).
    int HistoryPanelId() const;
    bool CanUndoSceneHistory(int panelId) const;
    bool CanRedoSceneHistory(int panelId) const;
    int SceneHistoryCount(int panelId) const;
    int SceneHistoryIndex(int panelId) const;
    std::string SceneHistoryLabelAt(int panelId, int index) const;
    bool UndoSceneHistory(int panelId);
    bool RedoSceneHistory(int panelId);
    bool JumpSceneHistory(int panelId, int index);
    // Exit / close confirmation. RequestEditorExit() returns true immediately
    // when no scene editor holds unsaved changes; otherwise it opens a
    // save / discard / cancel prompt and returns false until it is resolved.
    bool RequestEditorExit();
    bool ExitApproved() const { return exitApproved_; }
    // Writes each bound scene editor's current observation camera (position,
    // direction, orbit distance / angles and projection) into its .iscene
    // file. Only the editorCamera record is changed, so unsaved scene edits
    // are never persisted by this call. Called when a scene editor panel or
    // the project closes, and again when the editor window is destroyed.
    void PersistSceneEditorCamerasOnExit();
    float SceneOutlineRatio(int panelId) const;
    Rect SceneOutlinerRect(int panelId) const;
    Rect ScenePropertiesRect(int panelId) const;
    Rect SceneOutlinerSplitterRect(int panelId) const;
    int OutlinerRowCount(int panelId) const;
    int OutlinerRowId(int panelId, int row) const;
    std::string OutlinerRowName(int panelId, int row) const;
    bool OutlinerRowIsCollection(int panelId, int row) const;
    bool OutlinerRowIsRoot(int panelId, int row) const;
    bool OutlinerRowExpanded(int panelId, int row) const;
    bool ExpandOutlinerRowForPreview(int panelId, int row) {
        Panel* panel = FindPanel(panelId);
        if (!panel || panel->type != PanelType::SceneEditor || row < 0 ||
            row >= OutlinerRowCount(panelId)) {
            return false;
        }
        if (!OutlinerRowExpanded(panelId, row)) {
            ToggleOutlinerRow(*panel, row);
        }
        return OutlinerRowExpanded(panelId, row);
    }
    bool OutlinerRowSelected(int panelId, int row) const;
    bool OutlinerRowActive(int panelId, int row) const;
    int OutlinerSelectedCount(int panelId) const;
    Rect OutlinerRowRect(int panelId, int row) const;
    Rect OutlinerChevronRect(int panelId, int row) const;
    int ActiveObjectId(int panelId) const;
    int OutlinerActiveCollectionId(int panelId) const;
    int SceneObjectCount(int panelId) const;
    // Preview / self-test hook: create UI through the same "UI" category path
    // as the outliner add menu (a panel, or a widget under the active/first
    // panel). Returns the new object id or -1.
    int AddUiObjectForPreview(int panelId, SceneUiWidgetType type);
    int SceneObjectScriptCount(int panelId, int objectId) const;
    bool SceneObjectColliderForPreview(int panelId, int objectId, SceneCollider* out) const;
    bool SceneObjectRigidbodyForPreview(int panelId, int objectId,
                                        SceneRigidbody* out) const;
    bool SetSceneColliderFieldForPreview(int panelId, int objectId, ScenePropertyField field,
                                         float value, std::string* error = nullptr,
                                         int colliderIndex = 0);
    bool AttachScriptFileForPreview(int panelId, int objectId,
                                    const std::filesystem::path& source);
    bool SceneObjectScriptFieldForPreview(int panelId, int objectId, int scriptIndex,
                                          const std::string& fieldName,
                                          SceneScriptField* out) const;
    int SceneCollectionCount(int panelId) const;
    bool SceneHasObject(int panelId, int objectId) const;
    bool SceneHasCollection(int panelId, int collectionId) const;
    std::string SceneObjectName(int panelId, int objectId) const;
    int SceneObjectParent(int panelId, int objectId) const;
    int SceneObjectCollection(int panelId, int objectId) const;
    int SceneCollectionParent(int panelId, int collectionId) const;
    Vec3 SceneObjectPosition(int panelId, int objectId) const;
    Vec3 SceneObjectRotation(int panelId, int objectId) const;
    Vec3 SceneObjectScale(int panelId, int objectId) const;
    Mat4 SceneObjectParentInverse(int panelId, int objectId) const;
    Mat4 SceneObjectWorldMatrix(int panelId, int objectId) const;
    // Light component introspection. HasLight is false for Empty objects and
    // for missing ids; Light falls back to a default Point light in that case.
    bool SceneObjectHasLight(int panelId, int objectId) const;
    SceneLight SceneObjectLight(int panelId, int objectId) const;
    // Camera component introspection. HasCamera is false for objects without
    // a Camera; Camera falls back to Unity's default camera in that case.
    bool SceneObjectHasCamera(int panelId, int objectId) const;
    SceneCamera SceneObjectCamera(int panelId, int objectId) const;
    // Scene settings: default camera introspection / editing.
    std::vector<int> SceneCameraObjectIds(int panelId) const;
    int SceneDefaultCameraId(int panelId) const;
    std::string SceneDefaultCameraName(int panelId) const;
    bool SetSceneDefaultCamera(int panelId, int objectId);
    // Mesh / MeshRenderer introspection. Missing components yield false /
    // default data, just like the Light helpers above.
    bool SceneObjectHasMesh(int panelId, int objectId) const;
    SceneMesh SceneObjectMesh(int panelId, int objectId) const;
    bool SceneObjectHasMeshRenderer(int panelId, int objectId) const;
    SceneMeshRenderer SceneObjectMeshRenderer(int panelId, int objectId) const;
    int SceneObjectMeshRendererCount(int panelId, int objectId) const;
    SceneMeshRenderer SceneObjectMeshRendererAt(int panelId, int objectId,
                                                int rendererIndex) const;
    // Component introspection and editing widgets.
    bool SceneObjectHasComponent(int panelId, int objectId, SceneComponentType type) const;
    int SceneObjectComponentCount(int panelId, int objectId) const;
    Rect ScenePropertyFieldRect(int panelId, ScenePropertyField field, int rendererIndex = 0);
    // Skeleton tree editing hooks: row rectangles (boneIndex -1 is 根) and the
    // persisted parent of one bone. Parents are edited by dragging rows.
    Rect SceneBoneRowRect(int panelId, int boneIndex) const;
    // Skeleton-tree disclosure hit rect (empty when the row has no chevron)
    // and the text origin used by DrawScenePropertiesPanel for that row.
    Rect SceneBoneChevronRect(int panelId, int boneIndex) const;
    float SceneBoneLabelX(int panelId, int boneIndex) const;
    bool SceneBoneCollapsed(int panelId, int boneIndex) const;
    bool SceneObjectBoneParent(int panelId, int objectId, int boneIndex, int* parent) const;
    bool SceneObjectBoneChildOf(int panelId, int objectId, int boneIndex,
                                SceneBoneChildOf* constraint) const;
    Rect SceneMeshRendererMaterialButtonRect(int panelId, int rendererIndex = 0);
    Rect SceneTransformHeaderRect(int panelId);
    Rect SceneLightHeaderRect(int panelId);
    Rect SceneMeshHeaderRect(int panelId);
    Rect SceneMeshRendererHeaderRect(int panelId, int rendererIndex = 0);
    Rect SceneAddComponentRect(int panelId);
    Rect SceneLightRemoveRect(int panelId);
    Rect SceneCameraHeaderRect(int panelId);
    Rect SceneCameraRemoveRect(int panelId);
    Rect SceneMeshRemoveRect(int panelId);
    Rect SceneMeshRendererRemoveRect(int panelId, int rendererIndex = 0);
    // Loads the current material runtime of a renderer (for inspector status
    // and preview tests). Returns nullptr when the panel/object is missing.
    std::shared_ptr<const SceneMaterialRuntime> SceneRendererMaterialRuntime(
        int panelId, int objectId, int rendererIndex = 0) const;
    // Properties popup (enum dropdown or the add-component picker).
    bool PropertyPopupOpen() const { return propertyPopup_.kind != PropertyPopupKind::None; }
    bool PropertyDropdownOpen() const { return propertyPopup_.kind == PropertyPopupKind::Dropdown; }
    bool ComponentPickerOpen() const {
        return propertyPopup_.kind == PropertyPopupKind::ComponentPicker;
    }
    Rect PropertyPopupSearchRect() const { return propertyPopup_.searchRect; }
    std::string ComponentPickerSearchText() const {
        return propertyPopup_.kind == PropertyPopupKind::ComponentPicker
                   ? propertyPopup_.search.text
                   : std::string();
    }
    size_t ComponentPickerSearchCaret() const {
        return propertyPopup_.kind == PropertyPopupKind::ComponentPicker
                   ? propertyPopup_.search.caret
                   : 0;
    }
    size_t ComponentPickerSearchAnchor() const {
        return propertyPopup_.kind == PropertyPopupKind::ComponentPicker
                   ? propertyPopup_.search.anchor
                   : 0;
    }
    bool ComponentPickerSearchFocused() const {
        return propertyPopup_.kind == PropertyPopupKind::ComponentPicker &&
               propertyPopup_.searchFocused;
    }
    ScenePropertyField PropertyDropdownField() const {
        return propertyPopup_.kind == PropertyPopupKind::Dropdown ? propertyPopup_.field
                                                                  : ScenePropertyField::None;
    }
    int PropertyDropdownUiField() const {
        return propertyPopup_.kind == PropertyPopupKind::Dropdown ? propertyPopup_.uiField : -1;
    }
    int PropertyPopupItemCount() const { return propertyPopup_.itemCount; }
    Rect PropertyPopupItemRect(int index) const;
    std::string PropertyPopupItemLabelAt(int index) const;
    std::string PropertyPopupItemHintAt(int index) const;
    bool PropertyPopupItemEnabled(int index) const;
    int PropertyPopupSelectedIndex() const { return propertyPopup_.selectedIndex; }
    Rect PropertyPopupRect() const { return propertyPopup_.rect; }
    // Modal G / R / S transform state.
    bool SceneTransformModalActive() const { return transformModal_.active; }
    SceneTransformMode SceneTransformModalMode() const {
        return transformModal_.active ? transformModal_.mode : SceneTransformMode::None;
    }
    SceneTransformAxis SceneTransformModalAxis() const {
        return transformModal_.active ? transformModal_.axis : SceneTransformAxis::None;
    }
    Vec3 SceneTransformModalDelta() const { return transformModal_.lastDelta; }
    float SceneTransformModalAngle() const { return transformModal_.lastAngle; }
    float SceneTransformModalFactor() const { return transformModal_.lastFactor; }
    bool SceneTransformModalNumericInput() const {
        return transformModal_.active && !transformModal_.numericText.empty();
    }
    std::string SceneTransformModalNumericText() const {
        return transformModal_.numericText;
    }
    size_t SceneTransformModalNumericCursor() const {
        return transformModal_.numericCursor;
    }
    // The inline numeric field shown while G / R / S (and similar operators)
    // are active, for example "[12|3]". The bar marks the insertion point.
    std::string SceneTransformModalNumericField() const {
        if (!transformModal_.active || transformModal_.numericText.empty()) {
            return {};
        }
        const size_t cursor =
            std::min(transformModal_.numericCursor, transformModal_.numericText.size());
        return "[" + transformModal_.numericText.substr(0, cursor) + "|" +
               transformModal_.numericText.substr(cursor) + "]";
    }
    bool HasScenePropertyEdit() const {
        return propertyEdit_.field != ScenePropertyField::None ||
               propertyEdit_.scriptInstance >= 0 || propertyEdit_.scriptInstance == -2;
    }
    bool ScenePropertyEditActive() const { return HasScenePropertyEdit(); }
    std::string ScenePropertyEditText() const { return propertyEdit_.text; }
    std::string ScenePropertyError() const { return propertyEdit_.error; }
    // 运行 menu commands: compile the active scene's C++ scripts / launch the
    // standalone player window.
    void CompileProjectScriptsFromMenu();
    void RunProjectScriptsFromMenu();
    // 运行 → 渲染: same compile + launch flow as 运行, but the player runs in
    // offline render mode (FixedUpdate/Update at 渲染 FPS) and writes an MP4.
    void RenderProjectScriptsFromMenu();
    // 运行 → 运行服务器: launches the packaged dedicated server (visible
    // window). The menu entry is only offered when HasPackagedServerPackage().
    bool HasPackagedServerPackage() const;
    void RunServerFromMenu();
    // Preview / self-test access to a terminal panel's active session.
    Terminal* TerminalPanel(int panelId);
    const Terminal* TerminalPanel(int panelId) const;
    // Terminal tabs (VS Code-style list on the right edge of the panel): each
    // tab is an independent hidden cmd session inside the same panel.
    int TerminalTabCount(int panelId) const;
    Terminal* TerminalTab(int panelId, int index);
    const Terminal* TerminalTab(int panelId, int index) const;
    int ActiveTerminalTab(int panelId) const;
    int AddTerminalTab(int panelId);
    bool SelectTerminalTab(int panelId, int index);
    // Closes a tab; closing the last tab closes the whole terminal panel.
    bool CloseTerminalTab(int panelId, int index);
    // Preview / self-test geometry of the right-hand tab strip.
    Rect TerminalTabsRect(int panelId) const;
    Rect TerminalTabsDividerRect(int panelId) const;
    Rect TerminalTabRect(int panelId, int index) const;
    Rect TerminalTabCloseRect(int panelId, int index) const;
    Rect TerminalAddButtonRect(int panelId) const;
    Rect TerminalTabScrollbarRect(int panelId) const;
    int TerminalTabFirstVisible(int panelId) const;
    float TerminalTabsRatio(int panelId) const;
    // Tab label: the session cwd relative to the project root, or the project
    // name when the session is still in the project root.
    std::string TerminalTabTitle(int panelId, int index) const;
    // True while a background script compile is queued or running.
    bool ScriptCompileRunning() const { return scriptCompileRunning_; }
    // Preview / self-test hook: blocks until all queued script compiles have
    // finished and their results have been applied on the calling thread.
    void WaitForScriptCompileForPreview(int timeoutMs = 180000);
    // Preview / self-test hook: toggles the Collider edit mode without a click.
    bool SetSceneColliderEditModeForPreview(int panelId, bool enabled);
    // Called by the editor window on focus transitions. Pending script rebuilds
    // wait until the window and a scene editor are focused again.
    void NotifyEditorWindowFocus(bool focused);
    // Preview / self-test hook: make a panel active and run focus-triggered
    // script sync immediately (the host window focus is assumed).
    void FocusPanelForPreview(int panelId);
    const intro::ScriptBuildResult& LastScriptBuildResult() const { return lastScriptBuild_; }
    const std::vector<std::string>& ScriptDebugLogLines() const { return scriptDebugLog_; }
    // Blender-style Edit Mode (Tab). All helpers are transient view state and
    // never mark the scene dirty by themselves.
    bool SceneEditModeActive(int panelId) const;
    int SceneEditObjectId(int panelId) const;
    SceneMeshSelectMode SceneMeshEditSelectionMode(int panelId) const;
    int SceneMeshEditSelectedCount(int panelId) const;
    int SceneMeshEditSelectedVertexCount(int panelId) const;
    bool SceneMeshEditVertexSelected(int panelId, int vertexIndex) const;
    int SceneEditHoveredElement(int panelId) const;
    // True when the vertex is in front of the rendered surfaces and not
    // covered by a nearer vertex marker (the same depth test the overlay uses).
    bool SceneMeshEditVertexVisible(int panelId, int vertexIndex) const;
    Rect SceneModeButtonRect(int panelId) const;
    // Mode capsule segments (物体模式 / 编辑模式 / 材质设置). A segment is
    // empty when that mode cannot be entered for the active object.
    Rect SceneViewportModeRect(int panelId, SceneViewportMode mode) const;
    Rect SceneEditSelectModeRect(int panelId, SceneMeshSelectMode mode) const;
    // Edit Mode tool column on the left edge of the viewport: the 挤出 (E)
    // button. Empty outside Edit Mode.
    Rect SceneEditExtrudeButtonRect(int panelId) const;
    // The 细分 (D) button sits directly below Extrude in the same column.
    Rect SceneEditSubdivideButtonRect(int panelId) const;
    bool SceneSubdivideActive() const { return sceneSubdivide_.active; }
    int SceneSubdivideCuts() const {
        return sceneSubdivide_.active ? sceneSubdivide_.cuts : sceneSubdivideCuts_;
    }
    std::string SceneSubdivideTypedCuts() const {
        return sceneSubdivide_.active ? sceneSubdivide_.typedCuts : std::string();
    }
    // The inline numeric field shown while 细分 is active, for example
    // "[12|3]". Empty until the user starts typing a cut count.
    std::string SceneSubdivideNumericField() const {
        if (!sceneSubdivide_.active || sceneSubdivide_.typedCuts.empty()) {
            return {};
        }
        const size_t cursor =
            std::min(sceneSubdivide_.typedCursor, sceneSubdivide_.typedCuts.size());
        return "[" + sceneSubdivide_.typedCuts.substr(0, cursor) + "|" +
               sceneSubdivide_.typedCuts.substr(cursor) + "]";
    }
    size_t SceneSubdivideNumericCursor() const {
        return sceneSubdivide_.active ? sceneSubdivide_.typedCursor : 0;
    }
    // The compact cut-count bar at the bottom of the 3D viewport (the same
    // place and style as the G / R / S numeric HUD).
    Rect SceneSubdivideBarRect() const;
    // Blender-style Knife topology tool (K) and Connect Vertex Path (J).
    bool SceneKnifeActive() const { return sceneKnife_.active; }
    int SceneKnifePointCount() const {
        return sceneKnife_.active ? static_cast<int>(sceneKnife_.points.size()) : 0;
    }
    bool SceneKnifeXray() const { return sceneKnife_.active && sceneKnife_.xray; }
    Rect SceneEditKnifeButtonRect(int panelId) const;
    Rect SceneEditConnectButtonRect(int panelId) const;
    // Blender-style Knife Project: the active edit mesh is cut by every other
    // selected mesh object, projected along the current view.  Cutters must be
    // selected together with the edit object in Object / Edit Mode.
    Rect SceneEditProjectionCutButtonRect(int panelId) const;
    Rect SceneEditSeparateButtonRect(int panelId) const;
    bool SceneMeshProjectionCutAvailable(int panelId) const;
    bool ApplySceneProjectionCut(int panelId);
    // Delete menu shown for Edge / Face selections (删除 / 融并边 / 融并面).
    bool SceneMeshDeleteMenuOpen() const { return sceneDeleteMenu_.open; }
    int SceneMeshDeleteMenuItemCount() const { return sceneDeleteMenu_.open ? 2 : 0; }
    Rect SceneMeshDeleteMenuItemRect(int panelId, int index) const;
    std::string SceneMeshDeleteMenuItemLabel(int panelId, int index) const;
    // Separate menu opened by P in Edit Mode (选中项 / 按材质 / 按松散块).
    bool SceneMeshSeparateMenuOpen() const { return sceneSeparateMenu_.open; }
    int SceneMeshSeparateMenuItemCount() const {
        return sceneSeparateMenu_.open ? 3 : 0;
    }
    Rect SceneMeshSeparateMenuItemRect(int panelId, int index) const;
    std::string SceneMeshSeparateMenuItemLabel(int panelId, int index) const;
    // 平面 object category: the bottom-left numeric HUD opened before creating
    // a 圆形 or 圆环.  It accepts 3..512 vertices; 4 creates a square.
    bool ScenePrimitivePanelActive() const { return scenePrimitivePanel_.active; }
    int ScenePrimitivePanelKind() const {
        return scenePrimitivePanel_.active ? scenePrimitivePanel_.choice : -1;
    }
    std::string ScenePrimitivePanelVertexText() const;
    int ScenePrimitivePanelVertexCount() const;
    Rect ScenePrimitivePanelRect() const;
    // The mesh that will be created if the HUD is confirmed.  It is rebuilt
    // immediately whenever the requested vertex count changes.
    const SceneMesh* ScenePrimitivePanelPreviewMesh() const;
    bool ConfirmScenePrimitivePanel();
    void CancelScenePrimitivePanel();
    // Blender-style action editor docked below the scene editor.  Keyframes
    // are per-object transform channels (position / rotation / scale X/Y/Z).
    Rect SceneActionRect(int panelId) const;
    Rect SceneActionSplitterRect(int panelId) const;
    bool SceneActionCollapsed(int panelId) const;
    double SceneActionPlayhead(int panelId) const;
    int SceneActionKeyframeCount(int panelId) const;
    bool SceneActionPlaying(int panelId) const;
    // Blender-style Pose Mode: selected bones are edited in place while the
    // skinned mesh follows their parent-propagated rotations.
    bool ScenePoseModeActive(int panelId) const;
    int SceneSelectedBone(int panelId) const;
    bool SceneObjectBoneRotation(int panelId, int objectId, int boneIndex,
                                 Vec3* out) const;
    std::vector<Vec3> SceneObjectDeformedVertices(int panelId, int objectId) const;
    // Object Mode bone-joint selection and G editing hooks / introspection.
    SceneBoneJointSelection SceneSelectedBoneJoint(int panelId) const;
    int SceneSelectedBoneJointCount(int panelId) const;
    std::vector<SceneBoneJointSelection> SceneSelectedBoneJoints(int panelId) const;
    bool SceneObjectBoneEndpoints(int panelId, int objectId, int boneIndex,
                                  Vec3* head, Vec3* tail) const;
    bool SceneBoneJointScreenPosition(int panelId, int objectId, int boneIndex, bool tail,
                                      Vec2* out) const;
    // Named action clips of a scene panel's action editor.
    std::string SceneActionName(int panelId) const;
    std::vector<std::string> SceneActionNames(int panelId) const;
    bool SceneActionExists(int panelId, const std::string& actionName) const;
    bool SelectSceneAction(int panelId, const std::string& actionName);
    bool CreateSceneAction(int panelId, const std::string& actionName = std::string());
    bool RenameSceneAction(int panelId, const std::string& oldName,
                           const std::string& newName);
    bool DeleteSceneAction(int panelId, const std::string& actionName);
    // Per-action playback frame rate (1..240 fps). The default is 24.
    int SceneActionFps(int panelId) const;
    int SceneActionFpsForAction(int panelId, const std::string& actionName) const;
    bool SetSceneActionFps(int panelId, int fps);
    bool SetSceneActionFpsForAction(int panelId, const std::string& actionName, int fps);
    // Last frame of the action's 0..endFrame playback range (1..120, default
    // 120). Setting it below the current playhead also clamps the playhead.
    int SceneActionEndFrame(int panelId) const;
    int SceneActionEndFrameForAction(int panelId, const std::string& actionName) const;
    bool SetSceneActionEndFrame(int panelId, int frame);
    bool SetSceneActionEndFrameForAction(int panelId, const std::string& actionName,
                                         int frame);
    // Playback API: looks the clip up by name and recursively applies it to
    // the active object (or rootObjectId) and every child object; children
    // without channels in that clip are simply skipped.
    bool PlaySceneAction(int panelId, const std::string& actionName,
                         int rootObjectId = -1);
    bool PlaySceneActionOnObject(int panelId, const std::string& actionName,
                                 int objectId);
    // Script API overloads. The collection form plays every object in the
    // collection and its nested collections; both forms expand each supplied
    // object through its complete child-object subtree.
    bool PlaySceneActionOnCollection(int panelId, const std::string& actionName,
                                     int collectionId);
    bool PlaySceneActionOnObjects(int panelId, const std::string& actionName,
                                  const std::vector<int>& objectIds);
    // Concrete object ids driven by the current playback (empty when UI
    // playback follows the selection).
    std::vector<int> SceneActionPlaybackTargets(int panelId) const;
    void StopSceneAction(int panelId);
    // Action-editor UI geometry / state, for automated UI tests and previews.
    Rect SceneActionControlRect(int panelId, const std::string& control) const;
    Rect SceneActionTimelineRect(int panelId) const;
    double SceneActionRulerStep(int panelId) const;
    Rect SceneActionKeyframeRect(int panelId, int objectId, int channel, int frame) const;
    bool SceneActionCurveEditorOpen(int panelId) const;
    Rect SceneActionCurvePresetRect(int panelId, int index) const;
    Rect SceneActionCurveEasingRect(int panelId, int index) const;
    Rect SceneActionCurveEquationRect(int panelId) const;
    Rect SceneActionCurveApplyRect(int panelId) const;
    int SceneActionSelectedKeyframeCount(int panelId) const;
    SceneActionInterpolation SceneActionKeyframeInterpolation(
        int panelId, int objectId, int channel, int frame) const;
    int SceneActionKeyframeEasing(int panelId, int objectId, int channel, int frame) const;
    std::string SceneActionKeyframeEquation(int panelId, int objectId, int channel,
                                            int frame) const;
    bool SetSceneObjectTransformForPreview(int panelId, int objectId, const Vec3& position,
                                           const Vec3& rotation, const Vec3& scale);
    // Material Mode (材质设置): only polygon faces are selectable and the
    // floating palette lists one button per Mesh Renderer with its 编号.
    // The first nine renderers carry a 1..9 shortcut badge, later ones none.
    bool SceneMaterialModeActive(int panelId) const;
    int SceneMaterialModeObjectId(int panelId) const;
    int SceneMaterialButtonCount(int panelId) const;
    Rect SceneMaterialButtonRect(int panelId, int rendererIndex) const;
    std::string SceneMaterialButtonLabel(int panelId, int rendererIndex) const;
    // Renderer index currently highlighted by the palette: the common owner
    // of all selected faces, or 0 when nothing is selected. -1 for a mixed
    // selection.
    int SceneMaterialHighlightedRenderer(int panelId) const;
    // Material Mode's Blender-style UV workspace: a docked UV editor on the
    // right of the viewport body, and the 3D area that remains on the left.
    Rect SceneMeshViewportRect(int panelId) const;
    Rect SceneMaterialUvPanelRect(int panelId) const;
    Rect SceneMaterialUvSplitterRect(int panelId) const;
    Rect SceneMaterialUvCanvasRect(int panelId) const;
    Rect SceneMaterialUvResetRect(int panelId) const;
    Rect SceneMaterialUvFitRect(int panelId) const;
    Rect SceneMaterialUvRotateRect(int panelId) const;
    // UV editor toolbar: selection mode tabs (0 顶点 / 1 边 / 2 面) and the
    // modal transform buttons (0 移动 / 1 旋转 / 2 缩放).
    Rect SceneMaterialUvModeRect(int panelId, int modeIndex) const;
    Rect SceneMaterialUvToolRect(int panelId, int toolIndex) const;
    // UV editor element selection. It is independent from the 3D viewport's
    // face selection used for material assignment; face picks in the UV
    // editor also select those faces for material assignment.
    SceneMeshSelectMode SceneUvSelectionMode(int panelId) const;
    int SceneUvSelectedCount(int panelId) const;
    bool SceneUvElementSelected(int panelId, SceneMeshSelectMode mode, int index) const;
    int SceneUvHoveredElement(int panelId) const;
    bool SceneUvTransformActive(int panelId) const;
    float SceneUvZoom(int panelId) const;
    Vec2 SceneUvViewCenter(int panelId) const;
    int SceneMaterialActiveRenderer(int panelId) const;
    SceneTexturePtr SceneMaterialActiveTexture(int panelId) const;
    bool SceneMaterialUvCornerScreenPosition(int panelId, int faceIndex, int cornerIndex,
                                             Vec2& out) const;
    // UV edits on the selected faces (or the whole mesh when nothing is
    // selected for reset). Each records one history entry.
    bool ResetSelectedSceneUVs(int panelId);
    bool FitSelectedSceneUVs(int panelId);
    bool RotateSelectedSceneUVs90(int panelId);
    // Assigns the selected faces to the renderer (or to rendererIndex - 1
    // when the argument is omitted) and commits one history entry.
    bool AssignSelectedFacesToMaterialRenderer(int panelId, int rendererIndex);
    bool SceneMeshVertexScreenPosition(int panelId, int objectId, int vertexIndex,
                                       Vec2& out) const;
    bool SceneMeshElementScreenPosition(int panelId, SceneMeshSelectMode mode, int index,
                                        Vec2& out) const;
    int OutlinerClipboardCount() const { return static_cast<int>(outlinerClipboard_.roots.size()); }
    bool OutlinerClipboardCut() const { return outlinerClipboard_.cut; }
    std::vector<Rect> SplitterRects() const;
    bool SplitterHorizontalAt(int index) const;
    bool IsDraggingPanel() const { return draggingPanelId_ >= 0; }
    int DraggingPanelId() const { return draggingPanelId_; }
    // Ends a title-row drag without performing a drop (used when a floating
    // window notices the mouse button was released without an event).
    void CancelPanelDrag();
    DropZone CurrentDropZone() const { return dropZone_; }
    bool IsDraggingSplitter() const { return activeSplitter_.node != nullptr; }
    bool IsDraggingFiles() const { return draggingFilesPanelId_ >= 0; }
    const std::vector<std::filesystem::path>& DraggingFiles() const { return draggingFiles_; }
    bool IsDraggingOutliner() const {
        return outlinerDragPanelId_ >= 0 && !outlinerDragIds_.empty();
    }
    bool SceneBoneDragActive() const { return boneDragPanelId_ >= 0; }
    int SceneBoneDropTarget() const { return boneDropTargetIndex_; }
    bool SceneBoneDropValid() const { return boneDropValid_; }
    int OutlinerDragPanelId() const { return outlinerDragPanelId_; }
    const std::vector<int>& OutlinerDragObjectIds() const { return outlinerDragIds_; }
    int ExplorerRowCount(int panelId) const;
    std::string ExplorerRowName(int panelId, int row) const;
    bool ExplorerRowIsDirectory(int panelId, int row) const;
    bool ExplorerRowExpanded(int panelId, int row) const;
    bool ExplorerRowSelected(int panelId, int row) const;
    int ExplorerSelectedCount(int panelId) const;
    int ExplorerClipboardCount() const { return static_cast<int>(clipboardPaths_.size()); }
    bool ExplorerClipboardCut() const { return clipboardCut_; }
    Rect ExplorerRowRect(int panelId, int row) const;
    Rect ExplorerChevronRect(int panelId, int row) const;
    bool ActionMenuOpen() const { return actionMenu_.open; }
    bool ActionMenuVisible() const { return actionMenu_.open || actionMenu_.anim > 0.0f; }
    float ActionMenuAnimation() const { return actionMenu_.anim; }
    Rect ActionMenuRect() const { return actionMenu_.open ? actionMenu_.rect : Rect{}; }
    Rect ActionMenuItemRect(int index) const;
    bool ActionMenuItemEnabled(int index) const;
    std::string ActionMenuLabelAt(int index) const;
    std::string ActionMenuShortcutAt(int index) const;
    bool ActionSubmenuOpen() const { return actionMenu_.open && actionMenu_.submenuOpen; }
    Rect ActionSubmenuRect() const { return ActionSubmenuOpen() ? actionMenu_.submenuRect : Rect{}; }
    Rect ActionSubmenuItemRect(int index) const;
    std::string ActionSubmenuLabelAt(int index) const;
    bool ActionChildMenuOpen() const { return actionMenu_.open && actionMenu_.childOpen; }
    Rect ActionChildMenuRect() const { return ActionChildMenuOpen() ? actionMenu_.childRect : Rect{}; }
    Rect ActionChildItemRect(int index) const;
    std::string ActionChildLabelAt(int index) const;
    void DismissActionMenu();
    bool InlineEditActive() const { return inlineEdit_.kind != InlineEditKind::None; }
    std::string InlineEditText() const { return inlineEdit_.text; }
    std::string InlineEditError() const { return inlineEdit_.error; }
    size_t InlineEditCaret() const { return inlineEdit_.caret; }
    size_t InlineEditSelectionStart() const { return inlineEdit_.SelectionStart(); }
    size_t InlineEditSelectionEnd() const { return inlineEdit_.SelectionEnd(); }
    Rect InlineEditRect() const;
    bool ModalOpen() const { return modal_.kind != ModalKind::None; }
    Rect ModalConfirmRect() const { return modal_.confirmRect; }
    Rect ModalCancelRect() const { return modal_.cancelRect; }
    Rect ModalDiscardRect() const { return modal_.discardRect; }
    Rect ModalCheckboxRect() const { return modal_.checkboxRect; }
    bool ModalSkipWarningChecked() const { return modal_.skipChecked; }
    std::string ModalDescription() const { return modal_.description; }

    // ---- Plugin host support ----
    // Active scene editor panel id (active panel when it is a scene editor,
    // otherwise the first loaded scene editor), or -1.
    int ActiveScenePanelId() const;
    bool GetActiveSceneJson(std::string* out) const;
    bool SetActiveSceneJson(const std::string& json, const std::string& undoLabel,
                            std::string* error);
    bool AddSceneObjectWithHistory(const std::string& kind, int parentObjectId,
                                   const std::string& name, int* outId, std::string* error);
    // Creates an object from a plugin-registered object type in the given
    // collection (used by the outliner add-object menu). Returns the new id
    // or -1; commits one undoable history entry and selects the object.
    int AddPluginObjectInCollection(Panel& panel, int targetCollectionId,
                                    const std::string& typeId);
    bool DeleteSceneObjectWithHistory(int objectId, std::string* error);
    bool RenameSceneObjectWithHistory(int objectId, const std::string& newName,
                                      std::string* error);
    bool AddSceneComponentWithHistory(int objectId, const std::string& componentName,
                                      std::string* error);
    // Plugin components are stored as script-like instances with a
    // "@plugin/<component id>" path. Adding / removing records one undoable edit.
    bool AddPluginComponentWithHistory(int objectId, const std::string& componentId,
                                       std::string* error);
    bool RemovePluginComponentWithHistory(int objectId, const std::string& componentId,
                                          std::string* error);
    // Per-frame update of every plugin component instance in all open scene
    // editors: runs the registered update callback and applies returned fields.
    void UpdatePluginComponents(float dt);
    bool RemoveSceneComponentWithHistory(int objectId, const std::string& componentName,
                                         std::string* error);
    std::vector<int> ActiveSceneSelectedObjectIds() const;
    bool SelectSceneObject(int objectId);
    std::string PanelListJson() const;

private:
    enum class PressKind {
        None,
        Header,
        ExplorerTitle,
        Close,
        Row,
        Chevron,
        OutlinerRow,
        OutlinerChevron,
        BoneRow,
    };

    enum class InlineEditKind {
        None,
        NewFile,
        NewFolder,
        Rename,
        EditRoot,
        SceneRename,
    };

    enum class ModalKind {
        None,
        PermanentDeleteConfirm,
        UnsavedSceneChanges,
        UnsavedCodeChanges,
    };

    enum class ModalButton {
        None,
        Confirm,
        Cancel,
        Discard,
        Outside,
        Checkbox,
    };

    enum class PropertyPopupKind {
        None,
        Dropdown,
        ComponentPicker,
        BoneTargetObjectPicker,
        BoneTargetBonePicker,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        int panelId = -1;
        std::wstring rowKey;
        int outlinerId = -1;
        int boneIndex = -1;
        bool shift = false;
        bool ctrl = false;
    };

    struct FileEntry {
        std::filesystem::path path;
        std::string name;
        bool isDirectory = false;
    };

    struct VisibleRow {
        std::wstring key;
        std::string name;
        bool isDirectory = false;
        bool expanded = false;
        int depth = 0;
        bool root = false;
        bool pendingCreate = false;
    };

    struct ExplorerState {
        std::filesystem::path root;
        std::wstring rootKey;
        std::string rootName;
        bool hasRoot = false;
        bool rootValid = false;
        std::map<std::wstring, std::vector<FileEntry>> cache;
        std::set<std::wstring> expanded;
        std::vector<VisibleRow> rows;
        std::wstring selectedKey;
        std::set<std::wstring> selectedKeys;
        std::wstring selectionAnchorKey;
        std::set<std::wstring> rangeBaseKeys;
        bool rangeBaseValid = false;
        bool shiftAnchorPending = false;
        std::wstring lastClickKey;
        double lastClickTime = -10000.0;
        std::string typeAheadPrefix;
        double typeAheadTime = -10000.0;
        float scroll = 0.0f;
        bool rowsDirty = true;
    };

    struct OutlinerRow {
        bool collection = false;
        int id = 0;
        std::string name;
        bool root = false;
        bool expandable = false;
        bool expanded = false;
        int depth = 0;
    };

    struct SceneMeshRendererLayout {
        Rect card{};
        Rect header{};
        Rect removeButton{};
        Rect statusText{};
        Rect fields[static_cast<int>(ScenePropertyField::Count)]{};
        Rect materialFileButton{};
    };

    struct SceneScriptFieldLayout {
        int instance = 0;
        int field = 0;
        int component = -1; // -1 for scalars/strings, 0..N-1 for vector components
        int type = 0;
        Rect rect{};
    };

    struct SceneScriptLayout {
        Rect card{};
        Rect header{};
        Rect removeButton{};
        std::vector<SceneScriptFieldLayout> fields;
    };

    struct SceneUiFieldLayout {
        int field = 0;
        int type = 0; // ScriptFieldType-compatible value for the text editor
        Rect rect{};
        Rect pickerButton{};
    };

    struct SceneUiLayout {
        Rect card{};
        Rect header{};
        Rect removeButton{};
        std::vector<SceneUiFieldLayout> fields;
    };

    struct ScenePropertyLayout {
        Rect nameField{};
        Rect visibilityButton{};
        Rect componentsHeader{};
        Rect transformCard{};
        Rect transformHeader{};
        Rect meshCard{};
        Rect meshHeader{};
        Rect meshInfo{};
        Rect meshRemoveButton{};
        // One card per Mesh Renderer, in renderer order.
        std::vector<SceneMeshRendererLayout> meshRenderers;
        Rect lightCard{};
        Rect lightHeader{};
        Rect lightRemoveButton{};
        Rect cameraCard{};
        Rect cameraHeader{};
        Rect cameraRemoveButton{};
        Rect colliderCard{};
        // One header / remove-button row per Collider component. Fields for
        // the selected card are stored in `fields`; colliderHeader,
        // colliderRemoveButton and colliderEditShapeButton alias that card.
        std::vector<Rect> colliderHeaders;
        std::vector<Rect> colliderRemoveButtons;
        Rect colliderHeader{};
        Rect colliderRemoveButton{};
        Rect colliderEditShapeButton{};
        Rect rigidbodyCard{};
        Rect rigidbodyHeader{};
        Rect rigidbodyRemoveButton{};
        // One card per attached C++ script component, in attach order.
        std::vector<SceneScriptLayout> scripts;
        // One card for the object's UI component (at most one per object).
        SceneUiLayout ui;
        // Skeleton card (bones list + selected bone head/tail fields).
        Rect boneCard{};
        Rect boneHeader{};
        Rect boneRemoveButton{};
        Rect boneAddButton{};
        std::vector<Rect> boneRows;
        // Bone index shown by each tree row (-1 is the synthetic 根 row).
        std::vector<int> boneRowBones;
        std::vector<int> boneRowDepth;
        Rect boneConstraintToggle{};
        Rect boneTargetObjectButton{};
        Rect boneTargetBoneButton{};
        Rect boneSetInverseButton{};
        Rect boneClearInverseButton{};
        Rect addComponentButton{};
        Rect fields[static_cast<int>(ScenePropertyField::Count)]{};
        float contentHeight = 0.0f;
    };

    struct SceneHistoryState {
        SceneDocument doc;
        std::set<int> selected;
        int activeObject = -1;
        int activeCollection = -1;
        int selectionAnchor = -1;
        std::set<int> expanded;
        float scroll = 0.0f;
        float propertiesScroll = 0.0f;
    };

    struct SceneHistoryEntry {
        SceneHistoryState state;
        std::string label;
        std::string snapshot;
    };

    struct SceneHistory {
        std::vector<SceneHistoryEntry> entries;
        int index = -1;
        // Last document written to disk (or loaded from disk). Comparing the
        // live document against it keeps the * marker correct when undo /
        // redo moves back onto the saved state.
        std::string savedSnapshot;
    };

    struct SceneUiState {
        SceneDocument doc;
        bool loaded = false;
        bool dirty = false;
        std::set<int> expanded;
        std::vector<OutlinerRow> rows;
        bool rowsDirty = true;
        std::set<int> selected;
        int selectionAnchor = -1;
        int activeObject = -1;
        int activeCollection = -1;
        int lastClickId = -1;
        double lastClickTime = -10000.0;
        std::string typeAheadPrefix;
        double typeAheadTime = -10000.0;
        float scroll = 0.0f;
        float propertiesScroll = 0.0f;
        bool componentsExpanded = true;
        bool transformExpanded = true;
        bool meshExpanded = true;
        // One expanded flag per Mesh Renderer card; resized by Layout.
        std::vector<bool> meshRendererExpanded;
        bool lightExpanded = true;
        bool cameraExpanded = true;
        bool colliderExpanded = true;
        int activeCollider = 0;
        bool rigidbodyExpanded = true;
        // "编辑碰撞体" toggle (per scene editor): while on, viewport G / R / S
        // edit the active object's Collider shape and its gizmo is shown.
        bool colliderEditMode = false;
        bool bonesExpanded = true;
        int selectedBone = -1;
        // Bones whose children are folded in the skeleton tree. Missing entries
        // mean expanded, matching the scene outliner's collection state.
        std::set<int> collapsedBones;
        // Object Mode joint selection (head or tail) for in-place G editing.
        SceneBoneJointSelection selectedBoneJoint;
        // All selected bone joints, in selection order. `selectedBoneJoint`
        // mirrors the most recently selected entry for older callers.
        std::vector<SceneBoneJointSelection> selectedBoneJoints;
        // Blender-style Edit Mode state. Transient, per scene-editor panel.
        bool editMode = false;
        // 材质设置 mode. Shares editObjectId / editSelected / editHover with
        // Edit Mode, but is always in Face select and never edits geometry.
        // editMode and materialMode are mutually exclusive.
        bool materialMode = false;
        // Pose Mode is mutually exclusive with Edit Mode and Material Mode.
        // It spans every skeleton in the scene: clicking bones or selecting
        // another skeletal object changes the pose target (editObjectId /
        // selectedBone) without leaving the mode.
        bool poseMode = false;
        int editObjectId = -1;
        SceneMeshSelectMode editSelectMode = SceneMeshSelectMode::Vertex;
        std::set<int> editSelected;
        // Vertex selection order (most recently selected last), used by
        // Connect Vertex Path when more than two vertices are selected. It is
        // kept in sync by click picking; box / all / converted selections
        // clear it because they have no Blender-style selection history.
        std::vector<int> editSelectOrder;
        int editHover = -1;
        // Blender-style UV editor selection. Vertex ids index the welded UV
        // vertex lattice, edge ids index UV edges and face ids are polygon
        // indices. Kept separate from the material face selection above so
        // vertex and edge picking never changes which faces receive a
        // material; face picks explicitly mirror into it.
        SceneMeshSelectMode uvSelectMode = SceneMeshSelectMode::Face;
        std::set<int> uvSelected;
        int uvHover = -1;
        ScenePropertyLayout propertyLayout;
        SceneHistory history;
        // Observation camera last loaded from / written to the scene file.
        // Moving the view never dirties the document, but Save still writes
        // the file when only this saved camera is out of date.
        SceneEditorCamera savedEditorCamera;
    };

    struct PropertyEditState : TextEditState {
        ScenePropertyField field = ScenePropertyField::None;
        int panelId = -1;
        int objectId = -1;
        float originalValue = 0.0f;
        std::string originalText;
        SceneLight originalLight;
        bool restoreLight = false;
        SceneCamera originalCamera;
        bool restoreCamera = false;
        SceneUiElement originalUi;
        bool restoreUi = false;
        SceneCollider originalCollider;
        bool restoreCollider = false;
        int colliderIndex = 0;
        SceneRigidbody originalRigidbody;
        bool restoreRigidbody = false;
        SceneMeshRenderer originalMeshRenderer;
        bool restoreMeshRenderer = false;
        // Which Mesh Renderer card the edited field belongs to.
        int rendererIndex = 0;
        // Which skeleton bone a bone field edit targets.
        int boneIndex = -1;
        // Script field edit coordinates: scriptInstance >= 0 means the edit
        // targets object->scripts[scriptInstance].fields[scriptField].
        int scriptInstance = -1;
        int scriptField = -1;
        int scriptComponent = -1;
        float originalScriptValue[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        std::string originalScriptText;
        std::string error;
        bool dirtyBefore = false;
        float scrollX = 0.0f;
        float scrollY = 0.0f;
        bool mouseSelecting = false;
    };

    static constexpr int kMaxPropertyPopupItems = 16;

    // A real dropdown / component picker floating above the properties panel.
    // It is modal like a menu: Esc or a press outside dismisses it.
    struct PropertyPopupState {
        PropertyPopupKind kind = PropertyPopupKind::None;
        int panelId = -1;
        int objectId = -1;
        int rendererIndex = 0;
        ScenePropertyField field = ScenePropertyField::None;
        int uiField = -1;
        Rect anchor{};
        Rect rect{};
        Rect items[kMaxPropertyPopupItems]{};
        std::string labels[kMaxPropertyPopupItems];
        std::string hints[kMaxPropertyPopupItems];
        bool enabled[kMaxPropertyPopupItems]{};
        int itemCount = 0;
        int selectedIndex = -1;
        int pressedItem = -1;
        struct PickerEntry {
            std::string label;
            std::string hint;
            bool enabled = false;
            SceneComponentType type = SceneComponentType::Transform; // built-in entry
            std::string componentId; // non-empty for a plugin-registered component
        };
        // Searchable component picker: pickerEntries holds the unfiltered
        // built-in + plugin entries, pickerFiltered indexes the current search
        // matches, and pickerSelected/pickerScroll address that filtered list.
        // labels/hints/enabled above are only the visible window (at most
        // kMaxPropertyPopupItems rows), with pickerIndex mapping each visible
        // row back to pickerEntries. The search box uses the shared
        // single-line editor for caret, selection, clipboard, Unicode and
        // mouse selection; undo/redo history stays per popup.
        TextEditState search;
        bool searchFocused = false;
        double searchBlinkStart = 0.0;
        bool searchMouseSelecting = false;
        float searchScrollX = 0.0f;
        double lastSearchClickTime = -1.0;
        float lastSearchClickX = 0.0f;
        std::vector<std::string> searchUndo;
        std::vector<std::string> searchRedo;
        Rect searchRect{};
        std::array<int, kMaxPropertyPopupItems> pickerIndex{};
        std::vector<PickerEntry> pickerEntries;
        std::vector<int> pickerFiltered;
        int pickerSelected = -1;
        int pickerScroll = 0;
        // Bone indices represented by the rows of a bone-picker popup; row 0
        // is always the 根 / 无 option and has no entry here.
        std::vector<int> boneChoices;
    };

    // Snapshot of the modal viewport transform. Every moved object keeps its
    // starting local Transform so Esc / right click can restore it exactly.
    struct SceneTransformModalState {
        bool active = false;
        int panelId = -1;
        SceneTransformTarget target = SceneTransformTarget::Objects;
        SceneTransformMode mode = SceneTransformMode::None;
        SceneTransformAxis axis = SceneTransformAxis::None;
        float startMouseX = 0.0f;
        float startMouseY = 0.0f;
        Vec3 pivot{};
        Vec3 cameraRight{};
        Vec3 cameraUp{};
        Vec3 cameraForward{};
        float unitsPerPixel = 1.0f;
        std::vector<int> objectIds;
        std::vector<SceneTransform> originals;
        // Area-light emitter scaling snapshots the Light components instead of
        // the Transforms so Esc / right click restores the exact dimensions.
        std::vector<SceneLight> lightOriginals;
        // Collider G / R / S target: snapshot of the edited Collider component.
        int colliderObjectId = -1;
        int colliderIndex = 0;
        SceneCollider colliderOriginal;
        bool restoreCollider = false;
        // Mesh-vertex editing target (Edit Mode G / R / S).
        int meshObjectId = -1;
        Mat4 meshWorld = IdentityMat4();
        Mat4 meshWorldInverse = IdentityMat4();
        std::vector<int> meshVertexIndices;
        std::vector<Vec3> meshVerticesOriginal;
        // UV-editor G / R / S target: affected (face, corner) loops and their
        // starting UVs. Esc / RMB restores them exactly.
        Vec2 uvPivot{};
        std::vector<std::pair<int, int>> uvCorners;
        std::vector<Vec2> uvOriginals;
        // Pose Mode bone rotation modal (R). Esc restores the exact Euler
        // rotation that was stored before the drag started.
        int poseBoneObjectId = -1;
        int poseBoneIndex = -1;
        Vec3 poseBoneOriginalRotation{};
        // Object Mode bone-joint grab (G): snapshot the selected rest point,
        // the owning object, and the inverse bone pose used to map the mouse
        // delta back into rest coordinates. Esc restores exactly this point.
        int boneJointObjectId = -1;
        int boneJointIndex = -1;
        bool boneJointTail = false;
        Vec3 boneJointOriginal{};
        Mat4 boneJointInversePose = IdentityMat4();
        // Multi-joint Object Mode G (including box / Shift selection).
        std::vector<SceneBoneJointSnapshot> boneJoints;
        // UI widget transform target: the common owning panel and its design
        // plane mapping. Mouse movement is converted to panel design pixels.
        int uiPanelId = -1;
        bool uiHud = false;
        bool uiPanelSelection = false;
        float uiFit = 1.0f;
        float uiPanelScaleX = 1.0f;
        float uiPanelScaleY = 1.0f;
        Vec2 uiPivotDesign{};
        Vec3 uiWorldU{};
        Vec3 uiWorldV{};
        bool dirtyBefore = false;
        bool changed = false;
        Vec3 lastDelta{};
        float lastAngle = 0.0f; // radians
        float lastFactor = 1.0f;
        // Keyboard increment typed during the modal transform, for example
        // "2", "-0.5" or "1.25". Empty means the mouse drives the preview.
        std::string numericText;
        // Insertion point in numericText (0..size). Left / Right move it and
        // the next digit is inserted there, like Blender's modal number field.
        size_t numericCursor = 0;
        // Extrude modal: the mesh / renderers / selection before the topology
        // edit, restored exactly on Esc or right click. Fresh geometry moves
        // along the averaged world-space normal unless an axis locks it.
        Vec3 extrudeNormal{};
        SceneMesh extrudeOriginalMesh;
        std::vector<SceneMeshRenderer> extrudeOriginalRenderers;
        std::set<int> extrudeOriginalSelection;
        int extrudeOriginalHover = -1;
        std::string extrudeLabel;
    };

    // Blender-style Subdivide modal: the live preview is always rebuilt from
    // the exact pre-operation mesh, so changing the cut count is reversible,
    // Esc restores every byte snapshot, and Enter commits one history entry
    // labeled 细分. The cut count is edited in the bottom numeric bar, just
    // like the G / R / S modal transforms.
    struct SceneSubdivideState {
        bool active = false;
        int panelId = -1;
        int objectId = -1;
        SceneMeshSelectMode mode = SceneMeshSelectMode::Face;
        int cuts = 1;
        // Digits typed after D build one number. Empty means the remembered
        // cut count is shown untouched and the next digit starts a new value.
        std::string typedCuts;
        size_t typedCursor = 0;
        SceneMesh originalMesh;
        std::vector<SceneMeshRenderer> originalRenderers;
        std::set<int> originalSelection;
        int originalHover = -1;
        bool dirtyBefore = false;
    };

    SceneSubdivideState sceneSubdivide_;
    int sceneSubdivideCuts_ = kSceneMeshSubdivideMinCuts;

    // Blender-style Knife topology tool session. The mesh is only replaced on
    // confirm, so Esc needs no restore; the snapshots let a failed confirm
    // roll back exactly.
    struct SceneKnifeState {
        bool active = false;
        int panelId = -1;
        int objectId = -1;
        SceneMesh originalMesh;
        std::vector<SceneMeshRenderer> originalRenderers;
        std::set<int> originalSelection;
        int originalHover = -1;
        bool dirtyBefore = false;
        std::vector<SceneKnifePoint> points;
        bool hoverValid = false;
        bool hoverOnFirst = false;
        SceneKnifePoint hover{};
        double lastClickTime = -10000.0;
        float lastClickX = 0.0f;
        float lastClickY = 0.0f;
        bool xray = false;
    };

    // Two-item popup shown when Delete / X is pressed with an Edge or Face
    // selection: 删除 (the old delete) or 融并边 / 融并面 (Blender Dissolve).
    struct SceneDeleteMenuState {
        bool open = false;
        int panelId = -1;
        SceneMeshSelectMode mode = SceneMeshSelectMode::Edge;
        Rect rect{};
        Rect items[2]{};
        int hoverItem = -1;
    };

    struct SceneSeparateMenuState {
        bool open = false;
        int panelId = -1;
        Rect rect{};
        Rect items[3]{};
        int hoverItem = -1;
    };

    SceneKnifeState sceneKnife_;
    SceneDeleteMenuState sceneDeleteMenu_;
    SceneSeparateMenuState sceneSeparateMenu_;

    // Bottom-left 顶点数 HUD shown when 圆形 / 圆环 is picked from the 平面
    // category.  The object is only inserted after Enter / LMB confirms the
    // count.  The HUD itself is a single line of text like the G / R / S HUD.
    struct ScenePrimitivePanelState {
        bool active = false;
        int panelId = -1;
        int collectionId = -1;
        int choice = 9; // 9 = 圆形, 10 = 圆环, 19 = 圆锥体（底部顶点数）
        std::string text = "32";
        bool textSelected = true;
        int textCursor = 2;
        // Live geometry preview for the current vertex count.
        SceneMesh preview{};
    };

    ScenePrimitivePanelState scenePrimitivePanel_;

    struct SceneActionKeyframeRef {
        int objectId = -1;
        int channel = -1;
        int frame = 0;
    };

    struct SceneActionCurveEditorState {
        bool open = false;
        int objectId = -1;
        int channel = -1;
        int frameA = -1;
        int frameB = -1;
        SceneActionInterpolation interpolation = SceneActionInterpolation::Linear;
        int easing = 0;
        TextEditState equation;
        float equationScrollX = 0.0f;
        bool equationMouseSelecting = false;
        std::string error;
    };

    struct SceneActionState {
        // Dock height as a fraction of the scene body (header bottom -> panel
        // bottom).  Clamped while dragging; kept while collapsed so reopening
        // restores the last expanded height.
        float ratio = 0.30f;
        bool collapsed = false;
        bool playing = false;
        double playhead = 0.0; // frames at 24 fps
        double lastPlayTime = -1.0;
        bool scrubbing = false;
        // Selected channel row: -1 = object row / all channels, 0..8 = one
        // transform channel, 9 + bone*3 + axis = one bone rotation channel.
        int selectedChannel = -1;
        // Index of the selected clip in SceneDocument::Actions() (-1 when
        // none is selected). Clip data lives on the scene document so it is
        // serialized and visible to runtime playback.
        int currentAction = -1;
        // Explicit root object for scripted playback (its children are applied
        // too). Empty means playback follows the current scene selection.
        std::vector<int> playingObjectIds;
        // Inline rename state for the current clip.
        bool renaming = false;
        TextEditState renameEdit;
        std::string renameOriginal;
        float renameScrollX = 0.0f;
        bool renameMouseSelecting = false;
        bool renameError = false;
        // Editable FPS input in the header.
        bool fpsEditing = false;
        TextEditState fpsEdit;
        float fpsScrollX = 0.0f;
        bool fpsMouseSelecting = false;
        // Editable end-frame input in the header.
        bool endFrameEditing = false;
        TextEditState endFrameEdit;
        float endFrameScrollX = 0.0f;
        bool endFrameMouseSelecting = false;
        // Action-name dropdown under the header selector.
        bool actionDropdownOpen = false;
        int actionDropdownFirst = 0;
        // Selected keyframe diamonds and the T function-curve popup.
        std::vector<SceneActionKeyframeRef> selectedKeyframes;
        SceneActionCurveEditorState curveEditor;
    };

    // Dragging one of a Text widget's two visible corner handles updates the
    // stored text box bounds; the owner panel stays fixed while the opposite
    // corner remains anchored in panel design space.
    struct SceneUiTextResizeState {
        bool active = false;
        bool changed = false;
        int panelId = -1;
        int objectId = -1;
        int corner = 0; // 0 = top-left, 1 = bottom-right
        SceneUiElement originalUi;
        SceneUiElement layoutUi;
        bool dirtyBefore = false;
    };

    // Left-button press / drag in the 3D view. A press that never crosses the
    // drag threshold is a click pick; a longer drag becomes a marquee box.
    struct SceneMarqueeState {
        bool pressed = false;
        bool dragging = false;
        int panelId = -1;
        float startX = 0.0f;
        float startY = 0.0f;
        float currentX = 0.0f;
        float currentY = 0.0f;
        bool shift = false;
        bool ctrl = false;
        bool meshEdit = false;
        // Object under the initial press in Object Mode; dragging past the
        // threshold starts an object drag instead of a marquee.
        int objectId = -1;
    };

    // Left-button press / drag in Material Mode's UV editor. A click picks a
    // UV vertex / edge / face; crossing the drag threshold turns it into a
    // pan of the infinite texture plane, anchored at `startViewCenter`.
    // G / R / S are handled by the modal transform, never by dragging handles
    // directly.
    struct SceneUvBoxState {
        bool active = false;
        bool dragging = false;
        int panelId = -1;
        float startX = 0.0f;
        float startY = 0.0f;
        float currentX = 0.0f;
        float currentY = 0.0f;
        Vec2 startViewCenter{};
        bool shift = false;
        bool ctrl = false;
    };

    // Fly Navigation: the observation camera moves through the scene while the
    // pointer steers yaw / pitch. The original view is kept so Esc / RMB can
    // cancel exactly; LMB / Enter / the shortcut again confirms the new view.
    struct SceneFlyState {
        bool active = false;
        bool chordHeld = true;
        int panelId = -1;
        double lastTime = 0.0;
        float speed = 4.0f;
        float anchorMouseX = 0.0f;
        float anchorMouseY = 0.0f;
        SceneViewState viewBefore{};
    };

    struct Panel {
        int id = 0;
        PanelType type = PanelType::FileExplorer;
        std::string title;
        std::filesystem::path scenePath;
        float sceneViewRatio = 0.76f; // width fraction of the 3D view inside the scene editor
        float sceneOutlineRatio = 0.5f; // height fraction of the outliner in the right column
        // Width fraction of the docked UV editor inside UV 材质. A negative
        // value keeps the automatic width (clamped around 300..380 DIP).
        float sceneMaterialUvRatio = -1.0f;
        // Zoom / pan of the docked UV editor's infinite tiled texture.
        UvEditorView uvView;
        double lastTitleClickTime = -10000.0;
        SceneViewState view;
        Rect rect{};
        Rect headerRect{};
        Rect closeRect{};
        ExplorerState explorer;
        SceneUiState scene;
        SceneActionState sceneAction;
        std::unique_ptr<MaterialEditor> material;
        std::unique_ptr<CodeEditor> code;
        struct TerminalSession {
            std::unique_ptr<Terminal> terminal;
            std::string title;
        };
        std::vector<TerminalSession> terminals;
        int activeTerminal = 0;
        int nextTerminalNumber = 1;
        // Fraction of the terminal body width used by the right-hand tab
        // strip; <= 0 uses the default width. Dragging the divider updates it.
        float terminalTabsRatio = 0.0f;
        int terminalTabScroll = 0;
        bool terminalTabScrollDragging = false;
        float terminalTabDragStartY = 0.0f;
        int terminalTabDragStartScroll = 0;
        std::string pluginTypeId;
        // 0 = the main editor window; >0 = the floating container hosting it.
        int containerId = 0;
    };

    enum class ContextMenuKind {
        Explorer,
        Scene,
        SceneDrop,
        SceneAdd,
        Outliner,
        OutlinerParent,
    };

    static constexpr int kMaxActionMenuItems = 16;
    static constexpr int kMaxSubmenuItems = 8;

    struct ActionMenuState {
        bool open = false;
        ContextMenuKind kind = ContextMenuKind::Explorer;
        int panelId = -1;
        Rect rect{};
        Rect items[kMaxActionMenuItems]{};
        bool enabled[kMaxActionMenuItems]{};
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        bool dismissPressed = false;
        int pressedItem = -1;
        float anim = 0.0f;
        float itemHover[kMaxActionMenuItems]{};
        bool submenuOpen = false;
        int submenuParentItem = -1;
        Rect submenuRect{};
        Rect submenuItems[kMaxSubmenuItems]{};
        bool submenuEnabled[kMaxSubmenuItems]{};
        int pressedSubmenuItem = -1;
        float submenuAnim = 0.0f;
        float submenuItemHover[kMaxSubmenuItems]{};
        // Third-level flyout (the four lights under 光源 in the chooser).
        bool childOpen = false;
        int childParentSubItem = -1;
        Rect childRect{};
        Rect childItems[kMaxSubmenuItems]{};
        bool childEnabled[kMaxSubmenuItems]{};
        int pressedChildItem = -1;
        float childAnim = 0.0f;
        float childItemHover[kMaxSubmenuItems]{};
        int contextRowId = -1;
        int contextCollectionId = -1;
        // Pending Blender-style parenting: the parent target and the child
        // objects that will receive the chosen mode.
        int parentTargetId = -1;
        std::vector<int> parentChildIds;
        // Dropped .iscene waiting for the 追加 / 关联 choice of SceneDrop.
        std::filesystem::path sceneDropPath;
    };

    struct InlineEditState : TextEditState {
        InlineEditKind kind = InlineEditKind::None;
        int panelId = -1;
        std::filesystem::path targetPath; // Rename: old path. New entry: target directory.
        int sceneTargetId = -1;            // SceneRename: object or collection id.
        std::string error;
        float scrollX = 0.0f;
        bool mouseSelecting = false;
    };

    struct ModalState {
        ModalKind kind = ModalKind::None;
        int panelId = -1;
        std::vector<std::filesystem::path> targetPaths;
        std::string title;
        std::string description;
        std::string detail;
        std::string confirmLabel;
        std::string error;
        int codeTabIndex = -1;
        bool danger = false;
        bool skipChecked = false;
        Rect dialogRect{};
        Rect titleRect{};
        Rect descRect{};
        Rect errorRect{};
        Rect checkboxRect{};
        Rect confirmRect{};
        Rect cancelRect{};
        Rect discardRect{};
    };

    struct LayoutNode {
        bool leaf = true;
        int panelId = -1;
        bool horizontal = true;
        float ratio = 0.5f;
        Rect bounds{};
        LayoutNode* parent = nullptr;
        std::unique_ptr<LayoutNode> first;
        std::unique_ptr<LayoutNode> second;
    };

    struct SplitterHit {
        LayoutNode* node = nullptr;
        bool horizontal = true;
        Rect parent{};
        Rect hit{};
        float grabOffset = 0.0f;
        int containerId = 0;
    };

    // Independent split layout tree of one floating window.
    struct FloatingContainer {
        std::unique_ptr<LayoutNode> root;
        float width = 900.0f;
        float height = 640.0f;
        float scale = 1.0f;
    };

    static std::filesystem::path NormalizeRoot(const std::filesystem::path& root);

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;
    const ShortcutManager& Shortcuts() const;
    bool MatchesShortcut(const UiInput& input, ShortcutAction action,
                         bool allowExtraShift = false, bool allowExtraCtrl = false) const;

    Panel* FindPanel(int panelId);
    const Panel* FindPanel(int panelId) const;
    // True when panelId is rendered/interactive in the current target window.
    bool PanelBelongsToTarget(int panelId) const;
    Panel* PanelAt(float x, float y);
    const Panel* PanelAt(float x, float y) const;
    int PanelIndex(int panelId) const;

    LayoutNode* FindLeafNode(int panelId);
    std::unique_ptr<LayoutNode>& RootForContainer(int containerId);
    void ComputeRectsForContainer(int containerId);
    void ComputeLayout();
    void ComputeRects(LayoutNode* node, const Rect& bounds);
    void CollectSplitters(LayoutNode* node, int containerId);
    float MinNodeWidth(const LayoutNode* node) const;
    float MinNodeHeight(const LayoutNode* node) const;
    float ClampSplitRatio(const LayoutNode* node, float ratio, const Rect& bounds) const;
    std::unique_ptr<LayoutNode> DetachLeaf(int panelId);
    void SurroundLeaf(LayoutNode* leaf, std::unique_ptr<LayoutNode> sibling, bool siblingBefore,
                      bool horizontal);

    void RenumberTitles();
    void BindScene(Panel& panel, const std::filesystem::path& scenePath);
    void BrowseSceneFile(Panel& panel);
    void BrowseMaterialFile(Panel& panel);
    void BrowseSceneMaterialFile(Panel& panel, int rendererIndex);
    void PruneMissingScenes();
    void ClosePanelInternal(int panelId);
    bool RequestClosePanel(int panelId);
    void CancelDragState();
    void AdvanceAnimations(double time);

    void InitExplorer(Panel& panel);
    std::vector<FileEntry> ReadExplorerDirectory(
        const std::filesystem::path& directory) const;
    void EnsureDirectoryLoaded(ExplorerState& state, const std::filesystem::path& directory);
    void PollExplorerChanges(double time);
    bool SyncExplorerWithDisk(Panel& panel);
    void RebuildExplorerRows(Panel& panel);
    void AppendExplorerRows(Panel& panel, const std::filesystem::path& directory, int depth);
    void ClampExplorerScroll(Panel& panel);
    Rect ExplorerListRect(const Panel& panel) const;
    Rect ExplorerTitleRect(const Panel& panel) const;
    void ScrollExplorer(Panel& panel, float delta);
    void ToggleExplorerRow(Panel& panel, int row);
    int FindExplorerRow(const Panel& panel, const std::wstring& key) const;
    int ExplorerRowAt(const Panel& panel, float x, float y) const;
    void HandleExplorerPress(Panel& panel, const UiInput& input);
    void CompletePress(const UiInput& input);
    const VisibleRow* SelectedExplorerRow(const Panel& panel) const;
    bool IsExplorerRowSelected(const Panel& panel, const std::wstring& key) const;
    std::vector<const VisibleRow*> SelectedExplorerRows(const Panel& panel) const;
    std::vector<std::filesystem::path> SelectedExplorerPaths(const Panel& panel) const;
    void SelectSingleExplorerRow(Panel& panel, int row);
    void ClearExplorerSelection(Panel& panel);
    void SelectExplorerRange(Panel& panel, int anchorRow, int row);
    void ToggleExplorerRowSelection(Panel& panel, int row);
    void SelectAllExplorerRows(Panel& panel);
    void PruneExplorerSelection(Panel& panel);
    void HandleExplorerTypeAhead(Panel& panel, const UiInput& input);
    void HandleExplorerArrowKey(Panel& panel, bool down, bool shift);
    void SetExplorerSelectionPaths(Panel& panel,
                                   const std::vector<std::filesystem::path>& paths);
    void RenameExplorerSelectionPaths(const std::filesystem::path& oldPath,
                                      const std::filesystem::path& newPath);
    void EraseExplorerSelectionPaths(const std::filesystem::path& path);
    bool ExplorerClipboardHas(const std::wstring& key) const;
    bool CanPastePathInto(const std::filesystem::path& source,
                          const std::filesystem::path& targetDirectory, bool cut) const;
    void CopyOrCutExplorerSelection(Panel& panel, bool cut);
    std::filesystem::path ExplorerTargetDirectory(const Panel& panel) const;
    std::filesystem::path ExplorerRowPath(const Panel& panel, const VisibleRow& row) const;
    void RefreshExplorer(Panel& panel);
    void RefreshOtherExplorers(int exceptPanelId);
    void EnsureExplorerRowVisible(Panel& panel, const std::wstring& key);

    void OpenContextMenu(Panel& panel, float x, float y);
    bool TryOpenContextMenu(float x, float y);
    void OpenSceneContextMenu(Panel& panel, float x, float y);
    bool TryOpenSceneContextMenu(float x, float y);
    void OpenSceneDropMenu(Panel& panel, float x, float y,
                           const std::filesystem::path& scenePath);
    int ContextMenuItemCount() const;
    void SceneContextShadeState(bool& canSmooth, bool& canFlatten,
                                bool& canAutoSmooth) const;
    int SceneContextShadeCount() const;
    const char* ContextMenuLabel(int index) const;
    const char* ContextMenuShortcut(int index) const;
    bool ContextMenuHasSeparatorAfter(int index) const;
    void LayoutActionMenu();
    void UpdateActionMenuInput(const UiInput& input);
    Panel* ShortcutTargetPanel();
    void ExecuteExplorerAction(Panel& panel, ExplorerAction action);
    bool StartExplorerAction(Panel& panel, ExplorerAction action);
    bool StartInlineNewEntry(Panel& panel, InlineEditKind kind);
    bool StartInlineRename(Panel& panel);
    bool StartInlineRootEdit(Panel& panel);
    void SetExplorerRoot(Panel& panel, const std::filesystem::path& root);
    void ClearInlineEdit();
    void CancelInlineEdit();
    void UpdateInlineEditInput(const UiInput& input);
    void ConfirmInlineEdit(bool blur);
    int InlineEditRowIndex(const Panel& panel) const;
    Rect ExplorerInlineEditRect(const Panel& panel, int rowIndex) const;
    TextEditLimits InlineEditLimits() const;
    size_t InlineEditCaretFromMouse(float mouseX) const;
    void RefreshInlineEditScroll();
    void AppendPendingInlineRow(Panel& panel);
    void DeleteExplorerSelection(Panel& panel, bool permanent);
    void StartPermanentDeleteModal(Panel& panel,
                                   const std::vector<std::filesystem::path>& targets);
    std::vector<std::filesystem::path> PermanentlyDeletePaths(
        Panel& panel, const std::vector<std::filesystem::path>& targets);
    void CloseModal();
    void LayoutModal();
    void UpdateModalInput(const UiInput& input);
    void ConfirmModal();
    void DiscardModal();
    void LoadPreferences();
    void SavePreferences() const;
    void FinishNewEntry(Panel& panel, const std::filesystem::path& target,
                        const std::filesystem::path& directory);
    void FinishRename(Panel& panel, const std::filesystem::path& oldPath,
                      const std::filesystem::path& newPath);
    void FinishDelete(Panel& panel, const std::filesystem::path& target);
    // Keeps code editor tabs in sync with files renamed / deleted on disk.
    void SyncCodeTabsForRename(const std::filesystem::path& oldPath,
                               const std::filesystem::path& newPath);
    // Updates attached scene script references when their source file or a
    // parent folder is renamed/moved inside the project, then queues a
    // focus-triggered rebuild/remount from the new path.
    void SyncScriptPathsForRename(const std::filesystem::path& oldPath,
                                  const std::filesystem::path& newPath);
    void SyncCodeTabsForRemoval(const std::filesystem::path& path);
    // Periodically detects files deleted or renamed outside the editor.
    void PruneCodeFiles();
    void PasteExplorerClipboard(Panel& panel);
    // Shared drop targets for OS drops and drags from the engine explorer.
    bool DropMaterialFileOnSceneRendererAt(Panel& panel, float x, float y,
                                           const std::vector<std::filesystem::path>& paths);
    // C++ script drag & drop: attach a .cpp component to the object under
    // (x, y) in the scene view, then compile the project's scripts.
    bool DropScriptFileOnSceneObjectAt(Panel& panel, float x, float y,
                                       const std::vector<std::filesystem::path>& paths);
    // Object under a script drop: a mesh in the 3D view or an object row in
    // the scene outliner (collections and empty space return -1).
    int SceneScriptDropTargetObject(Panel& panel, float x, float y);
    bool AttachScriptFileToSceneObject(Panel& panel, int objectId,
                                       const std::filesystem::path& source);
    void CompileProjectScriptsForPanel(Panel& panel,
                                       const std::vector<std::string>& extraScriptPaths = {});
    void CompileProjectScriptsForDocument(const SceneDocument& doc);
    // Rebuilds the script library from every loaded scene and refreshes the
    // output / diagnostic log. Used after deleting scripts and by focus sync.
    void CompileLoadedSceneScripts(bool showOnFailure);
    // Removes every component instance whose source file (or source folder)
    // is one of `targets`, across all loaded scene editor panels.
    void RemoveScriptComponentsForDeletedPaths(
        const std::vector<std::filesystem::path>& targets);
    // Script hot-sync: after a .cpp component is saved, remember it and flush
    // the rebuild when the scene editor (and window) is focused. The field
    // lists are remounted from the successful build result, preserving values
    // for fields whose name and type survived.
    void HandleSavedScriptFiles(const std::vector<std::filesystem::path>& savedPaths);
    void RemountSceneScriptFields(const std::vector<intro::ScriptClassInfo>& classes);
    void RequestPendingScriptSync();
    void FlushPendingScriptSync();
    void PollScriptFileChanges(double time);
    struct ScriptDiskState {
        std::uint64_t writeTime = 0;
        std::uint64_t size = 0;
    };
    static ScriptDiskState ReadScriptDiskState(const std::filesystem::path& path);
    std::map<std::string, ScriptDiskState> scriptDiskState_;
    std::set<std::string> pendingScriptSyncPaths_;
    int lastFocusedScenePanelId_ = -1;
    bool editorWindowFocused_ = true;
    double lastScriptDiskPollTime_ = -1000.0;
    bool DropImageFileOnMaterialInspectorAt(Panel& panel, float x, float y,
                                            const std::vector<std::filesystem::path>& paths);
    void FinishPaste(Panel& panel, const std::filesystem::path& targetDirectory,
                     const std::vector<std::filesystem::path>& destinations);

    int FindSplitterAt(float x, float y) const;
    void UpdateSplitterDrag(const UiInput& input);
    void UpdateDropTarget();
    void PerformDrop(int draggedId, int targetId, DropZone zone);
    bool UpdateFileDropTarget();
    void PerformFileDrop(Panel& targetPanel, const std::filesystem::path& targetDirectory);
    void UpdateHoverSplitter();
    void UpdateCursor();

    void DrawPanel(DrawList& drawList, Panel& panel);
    void DrawPanelHeader(DrawList& drawList, Panel& panel);
    void DrawSceneTitleBar(DrawList& drawList, Panel& panel);
    void DrawMaterialTitleBar(DrawList& drawList, Panel& panel);
    void DrawCodeTitleBar(DrawList& drawList, Panel& panel);
    void DrawTerminalTitleBar(DrawList& drawList, Panel& panel);
    void DrawTerminalTabs(DrawList& drawList, Panel& panel);
    struct TerminalTabLayout {
        Rect body{};
        Rect content{};
        Rect strip{};
        Rect divider{};
        Rect addButton{};
        Rect scrollbarTrack{};
        Rect scrollbarThumb{};
        std::vector<Rect> tabs;
        std::vector<Rect> closes;
        int firstTab = 0;
        int visibleRows = 0;
        int totalTabs = 0;
    };
    static constexpr int kMaxTerminalTabs = 8;
    TerminalTabLayout ComputeTerminalTabLayout(const Panel& panel) const;
    void AddTerminalSessionToPanel(Panel& panel);
    void EnsureTerminalTabVisible(Panel& panel);
    std::string TerminalTabTitleFor(const Panel& panel, int index) const;
    Rect CodeBodyRect(const Panel& panel) const;
    bool HandleCodeEditorInput(const UiInput& input);
    void StartUnsavedCodeModal(Panel& panel, int tabIndex);
    void StartUnsavedCodeExitModal();
    bool SaveCodePanelTabs(Panel& panel, int onlyTab = -1);
    bool HasDirtyCodePanels() const;
    void DrawSceneViewport(DrawList& drawList, Panel& panel);
    void DrawSceneProperties(DrawList& drawList, Panel& panel);
    void DrawPanelCloseButton(DrawList& drawList, const Panel& panel);
    void DrawFileExplorer(DrawList& drawList, Panel& panel);
    void DrawExplorerRow(DrawList& drawList, const Panel& panel, int rowIndex, const Rect& listRect);
    void DrawPlaceholder(DrawList& drawList, const Panel& panel);
    void DrawSplitters(DrawList& drawList);
    void DrawDragOverlay(DrawList& drawList);
    void DrawFileDragOverlay(DrawList& drawList);
    void DrawActionOverlay(DrawList& drawList);
    void DrawModal(DrawList& drawList);

    enum class SceneDragMode {
        None,
        Orbit,
        Pan,
    };

    Rect SceneFullBodyRect(const Panel& panel) const;
    Rect SceneBodyRect(const Panel& panel) const;
    Rect ScenePropertyRect(const Panel& panel) const;
    float ClampSceneViewRatio(const Panel& panel, float ratio) const;
    Rect SceneSplitterRect(const Panel& panel) const;
    int SceneSplitterAt(float x, float y) const;
    void UpdateSceneSplitterDrag(const UiInput& input);
    bool SceneGizmoHit(const Panel& panel, float x, float y, Vec3& dir) const;
    void AnimateSceneViewTo(Panel& panel, float targetYaw, float targetPitch);
    void ResetSceneView(Panel& panel);
    void AdvanceSceneViewAnimations(double time);
    void HandleSceneViewportInput(const UiInput& input);
    void ApplySceneViewKeys(Panel& panel, const UiInput& input);
    void ToggleSceneCameraPreview(Panel& panel);
    // Resolves the selected Camera's world transform and lens into
    // view.cameraPreview; exits preview when the object is no longer the
    // active selected camera or the viewport leaves Object Mode.
    void RefreshSceneCameraPreview(Panel& panel);
    void DrawSceneCameraPreviewHud(DrawList& drawList, const Panel& panel);
    bool TryStartSceneFlyNavigation(const UiInput& input);
    void UpdateSceneFlyNavigation(const UiInput& input);
    void UpdateScenePointerWrap(const UiInput& input);
    void FinishSceneFlyNavigation(bool keepView);
    void DrawSceneFlyHud(DrawList& drawList, const Panel& panel);
    // Click picking and marquee box selection in the 3D viewport.
    bool SceneObjectScreenPosition(const Panel& panel, int objectId, Vec2& out,
                                   float& depth) const;
    float SceneObjectIconSize(const Panel& panel, const SceneObject& object) const;
    // Returns the object under the viewport point and, when requested, the
    // world-space position on its surface (used to anchor wheel zoom to the
    // cursor so a panned orbit pivot cannot leave an object unreachable).
    int PickSceneObject(const Panel& panel, float x, float y, Vec3* hitPoint = nullptr) const;
    void UpdateSceneViewportHover();
    void BeginSceneViewportSelection(Panel& panel, const UiInput& input);
    bool TryStartSceneUiTextResize(Panel& panel, const UiInput& input);
    void UpdateSceneUiTextResize(const UiInput& input);
    void CancelSceneUiTextResize();
    bool SceneUiPointToWidgetLocal(const Panel& panel, const SceneObject& widget, float x,
                                   float y, Vec2& out) const;
    void UpdateSceneViewportSelection(const UiInput& input);
    void FinishSceneViewportSelection(const UiInput& input);
    void ApplySceneViewportClick(Panel& panel, float x, float y, bool shift, bool ctrl);
    void ApplySceneViewportMarquee(Panel& panel, const Rect& box, bool shift, bool ctrl);
    void FinalizeSceneViewportSelection(Panel& panel, const std::set<int>& selection,
                                        int activeObject);
    // Blender-style G / R / S modal transform in the 3D viewport.
    bool TryStartSceneTransformModal(const UiInput& input);
    // Blender-style E: extrude the selected mesh region, then move the new
    // geometry in a modal transform with numeric input and X/Y/Z constraints.
    bool TryStartSceneExtrudeModal(const UiInput& input);
    bool StartSceneExtrudeModal(Panel& panel);
    // Blender-style D: preview Subdivide with the cut count typed into the
    // bottom numeric bar; Enter applies, Esc / right click restores the
    // original mesh and selection.
    bool TryStartSceneSubdivide(const UiInput& input);
    bool BeginSceneSubdivide(Panel& panel);
    void UpdateSceneSubdivideInput(const UiInput& input);
    void SetSceneSubdivideCuts(Panel& panel, int cuts);
    void ConfirmSceneSubdivide();
    void CancelSceneSubdivide();
    std::string SceneSubdivideHudText() const;
    Rect SceneSubdivideHudRect(const Panel& panel) const;
    void DrawSceneSubdivideHud(DrawList& drawList, const Panel& panel);
    // Blender-style Knife (K): click points on visible edges / vertices (or
    // free points), Enter / double click / clicking the first point applies,
    // Esc / right click cancels, Backspace removes the last point.
    bool TryStartSceneKnife(const UiInput& input);
    bool BeginSceneKnife(Panel& panel);
    void UpdateSceneKnifeInput(const UiInput& input);
    bool PickSceneKnifePoint(const Panel& panel, float x, float y, SceneKnifePoint& out,
                             bool snapMidpoint, bool freeMode) const;
    bool ConfirmSceneKnife(bool closeLoop);
    void CancelSceneKnife();
    std::string SceneKnifeHudText() const;
    Rect SceneKnifeHudRect(const Panel& panel) const;
    void DrawSceneKnifeOverlay(DrawList& drawList, const Panel& panel);
    void DrawSceneKnifeHud(DrawList& drawList, const Panel& panel);
    // Blender-style Connect Vertex Path (J).
    bool TryStartSceneConnectVertexPath(const UiInput& input);
    bool TryStartSceneProjectionCut(const UiInput& input);
    bool ConnectSceneMeshVertexPath(Panel& panel);
    // Delete menu for Edge / Face selections and Dissolve.
    bool OpenSceneMeshDeleteMenu(Panel& panel);
    void CloseSceneMeshDeleteMenu();
    void UpdateSceneDeleteMenuInput(const UiInput& input);
    void DrawSceneMeshDeleteMenu(DrawList& drawList, const Panel& panel);
    Rect SceneDeleteMenuItemRect(const Panel& panel, int index) const;
    bool ApplySceneMeshDeleteMenuItem(Panel& panel, int index);
    bool DissolveSceneMeshEditSelection(Panel& panel);
    // Edit Mode P menu: separate selected geometry / materials / loose parts.
    bool OpenSceneMeshSeparateMenu(Panel& panel);
    void CloseSceneMeshSeparateMenu();
    void UpdateSceneMeshSeparateMenuInput(const UiInput& input);
    void DrawSceneMeshSeparateMenu(DrawList& drawList, const Panel& panel);
    Rect SceneSeparateMenuItemRect(const Panel& panel, int index) const;
    bool ApplySceneMeshSeparateMenuItem(Panel& panel, int index);
    bool SeparateSceneMeshEditSelection(Panel& panel, int mode);
    void UpdateSceneTransformModal(const UiInput& input);
    void ApplySceneTransformModalAt(float mouseX, float mouseY);
    void ApplySceneTransformModalNumeric();
    void ApplySceneTransformModalDelta(const Vec3& delta, float angle, float factor,
                                       bool identityDelta);
    void ConfirmSceneTransformModal();
    void CancelSceneTransformModal();
    void DrawSceneTransformHud(DrawList& drawList, const Panel& panel);
    // Blender-style Edit Mode on the active mesh object.
    bool ToggleSceneMeshEditMode(Panel& panel);
    bool EnterSceneMeshEditMode(Panel& panel);
    void ExitSceneMeshEditMode(Panel& panel);
    // Mode capsule: switches between Object / Edit / Material, exiting the
    // previous mode cleanly. Returns true when the requested mode is active.
    bool SetSceneViewportMode(Panel& panel, SceneViewportMode mode);
    bool EnterSceneMaterialMode(Panel& panel);
    void ExitSceneMaterialMode(Panel& panel);
    bool EnterScenePoseMode(Panel& panel);
    void ExitScenePoseMode(Panel& panel);
    SceneBoneJointSelection PickSceneBoneAt(const Panel& panel, float x, float y) const;
    SceneBoneJointSelection PickSceneBoneJointAt(const Panel& panel, float x, float y) const;
    bool SceneMeshInteractionActive(const Panel& panel) const;
    void NormalizeSceneMeshEditState(Panel& panel);
    void SetSceneMeshEditSelectionMode(Panel& panel, SceneMeshSelectMode mode);
    void ConvertSceneMeshEditSelection(Panel& panel, SceneMeshSelectMode from,
                                       SceneMeshSelectMode to);
    std::vector<int> SceneMeshEditAffectedVertices(const Panel& panel) const;
    bool SceneMeshEditElementSelected(const Panel& panel, SceneMeshSelectMode mode,
                                      int index) const;
    bool HandleSceneMeshEditInput(const UiInput& input);
    bool DeleteSceneMeshEditSelection(Panel& panel);
    bool TryBeginSceneMeshEditDrag(Panel& panel, const UiInput& input);
    void ApplySceneMeshEditClick(Panel& panel, float x, float y, bool shift, bool ctrl);
    void ApplySceneMeshEditBox(Panel& panel, const Rect& box, bool shift, bool ctrl);
    int PickSceneMeshEditElement(const Panel& panel, float x, float y,
                                 SceneMeshSelectMode mode) const;
    bool ProjectSceneMeshVertex(const Panel& panel, const SceneMesh& mesh,
                                const Mat4& world, int vertexIndex, Vec2& out,
                                float* depth = nullptr) const;
    void DrawSceneMeshEditOverlay(DrawList& drawList, const Panel& panel);
    void DrawSceneMeshModeBar(DrawList& drawList, const Panel& panel);
    void DrawSceneEditToolbar(DrawList& drawList, const Panel& panel);
    std::vector<Rect> SceneMaterialButtonRects(const Panel& panel) const;
    void DrawSceneMaterialPalette(DrawList& drawList, const Panel& panel);
    void DrawSceneMaterialUvEditor(DrawList& drawList, const Panel& panel) const;
    void DrawSceneMeshHud(DrawList& drawList, const Panel& panel);
    void DrawSceneMeshObjects(DrawList& drawList, const Panel& panel,
                              SceneViewportDepthView* depthView = nullptr) const;
    // Selected-object silhouettes. Emitted after the depth-tested ground grid
    // so the editor outline stays on top of both the surfaces and the grid.
    void DrawSceneMeshOutlines(DrawList& drawList, const Panel& panel) const;
    // Geometry viewport used for projection and picking. In Material Mode it
    // excludes the docked UV editor on the right.
    Rect SceneMeshViewportBody(const Panel& panel) const;
    Rect SceneMaterialUvPanelRect(const Panel& panel) const;
    float ClampSceneMaterialUvRatio(const Panel& panel, float ratio) const;
    Rect SceneMaterialUvSplitterRect(const Panel& panel) const;
    int SceneMaterialUvSplitterAt(float x, float y) const;
    void UpdateSceneMaterialUvSplitterDrag(const UiInput& input);
    Rect SceneMaterialUvCanvasRect(const Panel& panel) const;
    Rect SceneMaterialUvButtonRect(const Panel& panel, int index) const;
    int SceneMaterialActiveRenderer(const Panel& panel) const;
    bool HandleSceneMaterialUvInput(const UiInput& input);
    void SetSceneUvSelectionMode(Panel& panel, SceneMeshSelectMode mode);
    void ConvertSceneUvSelection(Panel& panel, SceneMeshSelectMode fromMode,
                                 SceneMeshSelectMode toMode);
    void ApplySceneUvSelectionClick(Panel& panel, float x, float y, bool shift, bool ctrl);
    void SyncSceneUvFromMaterialSelection(Panel& panel);
    bool StartSceneUvTransformModal(Panel& panel, SceneTransformMode mode);
    void CancelSceneUvBox(Panel& panel, bool restore);
    bool ApplySceneMaterialUvOperation(Panel& panel, const char* label, int operation);
    // Depth map, visibility and wire geometry of the edited mesh, shared by
    // hover picking and the overlay draw. Rebuilt only when the camera, the
    // viewport or the rendered geometry changes.
    struct SceneMeshEditOverlayCache;
    const SceneMeshEditOverlayCache& EnsureSceneMeshEditOverlayCache(
        const Panel& panel) const;

    // Scene document / title / layout
    std::string ScenePanelTitle(const Panel& panel) const;
    void RefreshSceneTitle(Panel& panel);
    void ResetSceneState(Panel& panel);
    void LoadSceneDocument(Panel& panel);
    bool SaveScenePanel(Panel& panel);
    bool PersistSceneEditorCamera(Panel& panel);
    void MarkSceneDirty(Panel& panel);
    SceneHistoryState CaptureSceneHistoryState(const Panel& panel) const;
    void ResetSceneHistory(Panel& panel, const std::string& baselineLabel);
    void CommitSceneHistory(Panel& panel, const std::string& label);
    void RestoreSceneHistoryEntry(Panel& panel, int index);
    void SyncSceneDirtyFromSaved(Panel& panel);
    Rect SceneSideRect(const Panel& panel) const;
    Rect SceneOutlinerRect(const Panel& panel) const;
    Rect ScenePropertiesRect(const Panel& panel) const;
    float ClampSceneOutlineRatio(const Panel& panel, float ratio) const;
    Rect SceneHorizontalSplitterRect(const Panel& panel) const;
    int SceneHorizontalSplitterAt(float x, float y) const;
    void UpdateSceneHorizontalSplitterDrag(const UiInput& input);

    // Scene outliner
    Rect OutlinerHeaderRect(const Panel& panel) const;
    Rect OutlinerListRect(const Panel& panel) const;
    void RebuildOutlinerRows(Panel& panel);
    void AppendOutlinerCollection(Panel& panel, int collectionId, int depth);
    void AppendOutlinerObject(Panel& panel, int objectId, int depth);
    void ClampOutlinerScroll(Panel& panel);
    void ScrollOutliner(Panel& panel, float delta);
    int FindOutlinerRow(const Panel& panel, int id) const;
    int OutlinerRowAt(const Panel& panel, float x, float y) const;
    bool OutlinerRowHasChildren(const Panel& panel, const OutlinerRow& row) const;
    void ToggleOutlinerRow(Panel& panel, int row);
    void NormalizeOutlinerSelection(Panel& panel);
    void SelectSingleOutlinerRow(Panel& panel, int row);
    void SelectOutlinerRange(Panel& panel, int anchorRow, int row);
    void ToggleOutlinerRowSelection(Panel& panel, int row);
    void ClearOutlinerSelection(Panel& panel);
    void SelectAllOutlinerRows(Panel& panel);
    void HandleOutlinerPress(Panel& panel, const UiInput& input);
    void EnsureOutlinerRowVisible(Panel& panel, int id);
    void ExpandOutlinerAncestors(Panel& panel, int id);
    std::vector<int> TopLevelOutlinerIds(const Panel& panel) const;
    int OutlinerAddTargetCollection(const Panel& panel) const;
    int OutlinerRenameTarget(const Panel& panel) const;
    // Selects every object in a collection and its nested collections. The
    // collection nodes themselves are not added to the selection.
    void SelectAllObjectsInCollection(Panel& panel, int collectionId);
    int OutlinerInlineRowIndex(const Panel& panel) const;
    Rect OutlinerInlineEditRect(const Panel& panel, int rowIndex) const;
    bool StartOutlinerRename(Panel& panel, int targetId);
    void HandleOutlinerTypeAhead(Panel& panel, const UiInput& input);
    void HandleOutlinerArrowKey(Panel& panel, bool down, bool shift);

    // Scene outliner actions, clipboard and drag / drop
    // Adds the object chosen in the shared object chooser: 0 = Empty,
    // 1..4 = Directional / Point / Spot / Area light, 5 = Cube, 6 = Sphere,
    // 7 = Camera, 8 = Plane, 9 = Circle, 10 = Ring, 18 = Cylinder, 19 = Cone.
    // Circle / Ring / Cone with vertexCount <= 0 open the 顶点数 panel instead
    // of creating immediately.
    int AddOutlinerObject(Panel& panel, int collectionId, int choice,
                          int vertexCount = 0);
    bool OpenScenePrimitivePanel(Panel& panel, int collectionId, int choice);
    void RefreshScenePrimitivePanelPreview();
    void UpdateScenePrimitivePanelInput(const UiInput& input);
    void StepScenePrimitivePanelVertexCount(int delta);
    std::string ScenePrimitivePanelHudText() const;
    Rect ScenePrimitivePanelHudRect(const Panel& panel) const;
    void DrawScenePrimitivePanel(DrawList& drawList, const Panel& panel);
    // Action editor geometry, interaction, playback and drawing.
    float SceneActionDockHeight(const Panel& panel) const;
    Rect SceneActionDockRect(const Panel& panel) const;
    Rect SceneActionSplitterRect(const Panel& panel) const;
    int SceneActionSplitterAt(float x, float y) const;
    void UpdateSceneActionSplitterDrag(const UiInput& input);
    void UpdateSceneActionPlayback(double time);
    void ApplySceneActionAnimation(Panel& panel);
    bool HandleSceneActionKeys(const UiInput& input);
    void HandleSceneActionPress(Panel& panel, const UiInput& input);
    bool HandleSceneActionOverlayInput(const UiInput& input);
    bool HandleSceneActionCurveOverlayInput(Panel& panel, const UiInput& input);
    void InsertSceneActionKeyframes(Panel& panel);
    void DeleteSelectedSceneActionKeyframes(Panel& panel);
    std::vector<int> SelectedSceneActionObjectIds(const Panel& panel) const;
    void AppendSceneActionObjectTargets(const SceneDocument& doc, int objectId,
                                        std::vector<int>& targets,
                                        std::set<int>& seen) const;
    std::vector<int> SelectedSceneActionPlaybackTargets(const Panel& panel) const;
    std::vector<int> SceneActionCollectionTargets(const SceneDocument& doc,
                                                   int collectionId) const;
    bool StartSceneActionPlayback(Panel& panel, const std::string& actionName,
                                  std::vector<int> targets);
    bool CommitSceneActionRename(Panel& panel);
    void CommitSceneActionFps(Panel& panel);
    void CommitSceneActionEndFrame(Panel& panel);
    void OpenSceneActionCurveEditor(Panel& panel);
    bool ApplySceneActionCurveEditor(Panel& panel, bool close);
    void DrawSceneActionEditor(DrawList& drawList, Panel& panel);
    void DrawSceneBones(DrawList& drawList, const Panel& panel);
    SceneActionClip* CurrentSceneActionClip(Panel& panel);
    const SceneActionClip* CurrentSceneActionClip(const Panel& panel) const;
    SceneActionClip& EnsureSceneActionClip(Panel& panel);
    static int SceneActionChannelCountForObject(const SceneObject& object);
    int AddOutlinerNewCollection(Panel& panel, int parentCollectionId);
    void ExecuteOutlinerAction(Panel& panel, OutlinerAction action);
    bool OutlinerCanEditSelection(const Panel& panel) const;
    void CopyOrCutOutlinerSelection(Panel& panel, bool cut);
    void PasteOutlinerClipboard(Panel& panel);
    void DeleteOutlinerSelection(Panel& panel);
    void StartOutlinerDrag(Panel& panel);
    void StartSceneViewObjectDrag(Panel& panel, int objectId);
    void UpdateOutlinerDropTarget();
    bool CanDropOutlinerSelectionOn(const Panel& panel, int targetId) const;
    void PerformOutlinerDrop(Panel& panel, int targetId);
    void AssignObjectToScriptField(Panel& panel, int instanceIndex, int fieldIndex,
                                   int objectId);
    void DrawOutlinerDragOverlay(DrawList& drawList);

    // Scene context menus
    void OpenOutlinerContextMenu(Panel& panel, float x, float y, int rowId,
                                 int targetCollectionId);
    bool TryOpenOutlinerContextMenu(float x, float y);
    void OpenOutlinerObjectMenu(Panel& panel, float x, float y);
    void ExecuteSceneAdd(Panel& panel, int targetCollectionId, int choice);
    const char* SceneAddChoiceLabel(int index) const;
    bool CollectOutlinerParentAssignment(const Panel& panel, int& parentId,
                                         std::vector<int>& childIds) const;
    void OpenOutlinerParentMenu(Panel& panel, float x, float y, int parentId,
                                std::vector<int> childIds);
    bool TryOpenOutlinerParentMenu(Panel& panel, float x, float y);
    bool ApplyOutlinerParentMode(Panel& panel, int parentId,
                                 const std::vector<int>& childIds, SceneParentMode mode);
    bool ContextMenuItemHasSubmenu(int index) const;
    int ContextMenuSubmenuCount() const;
    const char* ContextMenuSubmenuLabel(int index) const;
    bool ContextMenuSubmenuItemHasChild(int index) const;
    int ContextMenuChildCount() const;
    const char* ContextMenuChildLabel(int index) const;
    // Resolves a plugin object type from the chooser's category/type indices.
    std::string PluginObjectTypeIdForMenu(int categoryIndex, int typeIndex) const;

    // Scene properties panel
    void LayoutSceneProperties(Panel& panel);
    Rect BoneRowChevronRect(const Panel& panel, size_t rowIndex) const;
    float BoneRowLabelX(const Panel& panel, size_t rowIndex) const;
    void ClampScenePropertiesScroll(Panel& panel);
    void ScrollSceneProperties(Panel& panel, float delta);
    void HandleScenePropertiesPress(Panel& panel, const UiInput& input);
    void StartScenePropertyEdit(Panel& panel, ScenePropertyField field,
                                int rendererIndex = 0);
    void UpdateScenePropertyEditInput(const UiInput& input);
    void ConfirmScenePropertyEdit(bool blur);
    void CancelScenePropertyEdit();
    void RefreshScenePropertyEditScroll();
    size_t ScenePropertyEditCaretFromMouse(float mouseX, float mouseY) const;
    bool ApplyScenePropertyText(Panel& panel, const std::string& text, bool reportError);
    Rect ScenePropertyFieldRect(const Panel& panel, ScenePropertyField field,
                                int rendererIndex = 0) const;
    Rect ScenePropertyEditFieldRect(const Panel& panel) const;
    void StartSceneScriptFieldEdit(Panel& panel, int instanceIndex, int fieldIndex,
                                   int component, SceneScriptFieldLayout layoutField);
    void StartSceneUiFieldEdit(Panel& panel, int fieldIndex);
    // Parsed metadata for a project script (cached per path).
    const intro::ScriptClassInfo* FindScriptClassInfo(const std::string& scriptPath,
                                                      const std::string& className);
    int ScriptFieldType(const SceneScriptInstance& script, int fieldIndex);
    void InvalidateScriptInfoCache() {
        scriptInfoCache_.clear();
        scriptInfoParsed_.clear();
    }
    std::map<std::string, intro::ScriptParseResult> scriptInfoCache_;
    std::map<std::string, bool> scriptInfoParsed_;
    // Enum dropdowns and the add-component picker.
    void OpenPropertyDropdown(Panel& panel, ScenePropertyField field, int rendererIndex = 0);
    void OpenUiDropdown(Panel& panel, int uiField);
    void OpenComponentPicker(Panel& panel);
    void RefreshComponentPickerFilter();
    void UpdateBoneDropTarget();
    bool PerformBoneDrop(Panel& panel, int boneIndex, int parentBone);
    void CancelBoneDrag();
    bool ToggleBoneChildOfConstraint(Panel& panel);
    bool ApplyBoneChildOfInverse(Panel& panel, bool clear);
    void ClosePropertyPopup();
    size_t ComponentPickerSearchCaretFromMouse(float mouseX) const;
    void RefreshComponentPickerSearchScroll(float innerWidth);
    void HandleComponentPickerSearchInput(const UiInput& input);
    void LayoutPropertyPopup();
    void UpdatePropertyPopupInput(const UiInput& input);
    bool SetScenePropertyEnum(Panel& panel, ScenePropertyField field, int optionIndex,
                              int rendererIndex = 0,
                              const std::vector<int>* boneChoices = nullptr);
    bool SetSceneUiEnum(Panel& panel, int uiField, int optionIndex);
    bool AddComponentToActiveObject(Panel& panel, SceneComponentType type);
    bool AddPluginComponentToActiveObject(Panel& panel, const std::string& componentId);
    bool RemoveSceneComponentFromActiveObject(Panel& panel, SceneComponentType type);
    bool ToggleActiveObjectVisibility(Panel& panel);
    bool RemoveLightFromActiveObject(Panel& panel);
    bool ToggleSceneMeshRendererFlag(Panel& panel, ScenePropertyField field,
                                     int rendererIndex = 0);
    bool RemoveMeshRendererFromActiveObject(Panel& panel, int rendererIndex);
    bool RemoveCameraFromActiveObject(Panel& panel);

    void DrawSceneOutliner(DrawList& drawList, Panel& panel);
    void DrawOutlinerRow(DrawList& drawList, const Panel& panel, int rowIndex,
                         const Rect& listRect);
    void DrawScenePropertiesPanel(DrawList& drawList, Panel& panel);
    void DrawPropertyPopup(DrawList& drawList, const Panel& panel);
    void DrawBoneDragOverlay(DrawList& drawList, const Panel& panel);
    void DrawActionSubmenu(DrawList& drawList, float alpha, float slide);
    void DrawActionChildSubmenu(DrawList& drawList, float alpha, float slide);

    FontAtlas& fonts_;
    ShortcutManager* shortcuts_ = nullptr;
    ShortcutManager fallbackShortcuts_;
    Theme theme_ = MakeTheme(true);
    std::filesystem::path projectRoot_;
    std::string projectDisplayName_;

    float width_ = 1280.0f;
    float height_ = 800.0f;
    float scale_ = 1.0f;
    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;

    std::vector<std::unique_ptr<Panel>> panels_;
    std::unique_ptr<LayoutNode> root_;
    std::vector<SplitterHit> splitters_;
    int nextPanelId_ = 1;
    int activePanelId_ = -1;
    int targetContainer_ = 0;
    int nextContainerId_ = 1;
    std::map<int, FloatingContainer> floatingContainers_;
    std::map<int, int> activePanelByContainer_;
    // Main-window viewport remembered while another container is the target.
    float mainWidth_ = 1280.0f;
    float mainHeight_ = 800.0f;
    float mainScale_ = 1.0f;

    PressState press_;
    int draggingPanelId_ = -1;
    float headerDragStartX_ = 0.0f;
    float headerDragStartY_ = 0.0f;
    float headerDragGrabX_ = 0.0f;
    float headerDragGrabY_ = 0.0f;
    int dropTargetId_ = -1;
    DropZone dropZone_ = DropZone::None;
    int draggingFilesPanelId_ = -1;
    std::vector<std::filesystem::path> draggingFiles_;
    enum class FileDropKind {
        None,
        ScenePanel,
        MaterialPanel,
        CodePanel,
        ExplorerDirectory,
        SceneRendererMaterial,
        MaterialImage,
        SceneScript,
    };
    int fileDropPanelId_ = -1;
    std::wstring fileDropKey_;
    std::filesystem::path fileDropDir_;
    FileDropKind fileDropKind_ = FileDropKind::None;
    int fileDropRendererIndex_ = -1;
    int fileDropObjectId_ = -1;
    // Last script build result shown in the output / diagnostics drawer.
    intro::ScriptBuildResult lastScriptBuild_;
    std::vector<std::string> scriptDebugLog_;
    // Staged script component adds. A script is only attached after its build
    // succeeds, so compile errors never leave a broken component behind.
    struct PendingScriptAttachment {
        int panelId = -1;
        int objectId = -1;
        std::string relativePath;
    };
    struct ScriptCompileJob {
        std::vector<std::string> scriptPaths;
        std::vector<PendingScriptAttachment> attachments;
        bool validateDefaultScene = false;
        bool runOnSuccess = false;
        bool renderOnSuccess = false;
    };
    struct ScriptCompileWorker {
        std::atomic<bool> finished{false};
        std::mutex mutex;
        intro::ScriptBuildResult result;
    };
    void AppendSceneScriptPaths(const SceneDocument& doc,
                                std::vector<std::string>& out) const;
    void EnqueueScriptCompile(ScriptCompileJob job);
    void StartNextScriptCompile();
    void PollScriptCompile();
    void ApplyScriptCompileResult(const ScriptCompileJob& job,
                                  intro::ScriptBuildResult&& result);
    void ApplyPendingScriptAttachments(
        const intro::ScriptBuildResult& build,
        const std::vector<PendingScriptAttachment>& attachments);
    bool QueueDefaultSceneCompile(bool runOnSuccess, bool renderOnSuccess = false);
    void LaunchPlayerProcess(bool renderMode = false);
    std::deque<ScriptCompileJob> scriptCompileQueue_;
    std::shared_ptr<ScriptCompileWorker> scriptCompileWorker_;
    ScriptCompileJob runningScriptCompileJob_;
    std::thread scriptCompileThread_;
    bool scriptCompileRunning_ = false;
    // Output drawer (运行 → 编译 / 运行 diagnostics).
    struct ScriptOutputLayout {
        Rect drawer{};
        Rect header{};
        Rect tabCompile{};
        Rect tabDebug{};
        Rect close{};
        Rect content{};
    };
    ScriptOutputLayout ComputeScriptOutputLayout() const;
    void DrawScriptOutput(DrawList& drawList);
    void UpdateScriptOutputInput(const UiInput& input);
    void ShowScriptOutput(int tab);
    void PollRunProcessLog();
    void AppendRunLogLine(const std::string& line);
    bool scriptOutputVisible_ = false;
    int scriptOutputTab_ = 0;
    float scriptOutputScroll_ = 0.0f;
    // Standalone players launched by 运行 -> 运行. Multiple instances may run
    // at once; the editor keeps the handles only to detect exits and tail
    // .intro_build/run.log into the debug panel.
    std::vector<void*> runProcesses_;
    std::filesystem::path runLogPath_;
    std::uint64_t runLogOffset_ = 0;
    std::string runLogPending_;
    int fileDropNodeId_ = -1;
    float rowDragStartX_ = 0.0f;
    float rowDragStartY_ = 0.0f;
    SceneUvBoxState sceneUvBox_;
    int sceneDragPanelId_ = -1;
    SceneDragMode sceneDragMode_ = SceneDragMode::None;
    float sceneDragLastX_ = 0.0f;
    float sceneDragLastY_ = 0.0f;
    int sceneWrapPanelId_ = -1;
    int sceneWrapButtons_ = 0;
    bool sceneWrapPendingWarp_ = false;
    float sceneWrapPendingX_ = 0.0f;
    float sceneWrapPendingY_ = 0.0f;
    SceneFlyState sceneFly_;
    double lastScrollEventTime_ = -1000.0;
    bool scrollGestureTrackpad_ = false;
    struct SceneSplitterState {
        int panelId = -1;
        float grabOffset = 0.0f;
    };
    SceneSplitterState activeSceneSplitter_;
    int hoverSceneSplitterPanelId_ = -1;
    SceneSplitterState activeSceneUvSplitter_;
    int hoverSceneUvSplitterPanelId_ = -1;
    float fps_ = 0.0f;
    double lastFpsTime_ = -1.0;

    SplitterHit activeSplitter_;
    int hoverSplitterIndex_ = -1;
    int terminalTabsResizePanel_ = -1;
    CursorType cursor_ = CursorType::Arrow;

    ActionMenuState actionMenu_;
    InlineEditState inlineEdit_;
    ModalState modal_;
    ModalButton modalPressed_ = ModalButton::None;
    std::filesystem::path preferencesPath_;
    bool skipPermanentDeleteWarning_ = false;
    bool exitApproved_ = false;
    std::function<bool(const std::filesystem::path&)> recycleBinHandler_;
    double time_ = 0.0;
    double lastCodeFileSyncTime_ = -1.0;
    double lastExplorerSyncTime_ = -1.0;
    double lastAnimTime_ = 0.0;
    bool hasAnimTime_ = false;
    std::vector<std::filesystem::path> clipboardPaths_;
    bool clipboardCut_ = false;
    // Windows clipboard sequence number observed when the engine last owned
    // the internal explorer clipboard; a later change means the user copied
    // files/folders in Windows Explorer and Ctrl+V should paste those.
    uint32_t clipboardSequenceAtCopy_ = 0;

    SceneClipboard outlinerClipboard_;
    PropertyEditState propertyEdit_;
    UiWidgetSystem sceneUiWidgets_;
    PropertyPopupState propertyPopup_;
    SceneTransformModalState transformModal_;
    SceneUiTextResizeState sceneUiTextResize_;
    mutable std::shared_ptr<SceneMeshEditOverlayCache> meshEditCache_;
    SceneMarqueeState sceneMarquee_;
    int hoverSceneObjectId_ = -1;
    int outlinerDragPanelId_ = -1;
    std::vector<int> outlinerDragIds_;
    int outlinerDropTargetId_ = -1;
    bool outlinerDropValid_ = false;
    // Row that was not selected when its drag began. It becomes selected when
    // the drag ends on the outliner, but not when dropped on a script field.
    int outlinerDragUnselectedRowId_ = -1;
    // GameObject script-field hover target while dragging an object.
    int outlinerDropScriptPanelId_ = -1;
    int outlinerDropScriptInstance_ = -1;
    int outlinerDropScriptField_ = -1;
    bool outlinerDropScriptValid_ = false;
    float outlinerDragStartX_ = 0.0f;
    float outlinerDragStartY_ = 0.0f;
    // Skeleton tree drag: a bone row is dragged onto another bone row (or the
    // synthetic 根 row to clear its parent). Target -2 means no drop row.
    int boneDragPanelId_ = -1;
    int boneDragObjectId_ = -1;
    int boneDragIndex_ = -1;
    int boneDropTargetIndex_ = -2;
    bool boneDropValid_ = false;
    struct SceneSideSplitterState {
        int panelId = -1;
        float grabOffset = 0.0f;
    };
    SceneSideSplitterState activeSceneSideSplitter_;
    int hoverSceneSideSplitterPanelId_ = -1;
    SceneSideSplitterState activeSceneActionSplitter_;
    int hoverSceneActionSplitterPanelId_ = -1;
};

} // namespace intro
