#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/common.h"
#include "scene/scene_action.h"
#include "scene/scene_texture.h"

namespace intro {

// An Empty object only owns a Transform component. Rotation is stored as
// Euler angles in degrees (the unit shown by the properties panel).
struct SceneTransform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 rotation{0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

// Observation camera of the scene editor, stored alongside the scene objects
// so reopening a scene restores the exact viewport position and facing. It is
// editor metadata rather than a scene component and does not affect dirtiness.
struct SceneEditorCamera {
    Vec3 position{};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    float distance = 14.0f;
    // Orbit yaw / pitch keep the roll (up vector) well defined even when
    // looking straight up or down. They are optional in hand-written files.
    float yaw = 0.0f;
    float pitch = 0.0f;
    bool hasOrbitAngles = false;
    bool perspective = true;
    bool valid = false;
};

// Components an object can own. Every object owns exactly one Transform and
// may optionally own one Mesh, any number of MeshRenderer components, one
// Light and one Camera. The list is kept in canonical order: Transform, Mesh,
// MeshRenderer..., Light, Camera (one MeshRenderer entry per renderer, in
// renderer order).
enum class SceneComponentType : int {
    Transform = 0,
    Mesh = 1,
    MeshRenderer = 2,
    Light = 3,
    Camera = 4,
    UIImage = 5,
    UIText = 6,
    UIButton = 7,
    UICheckbox = 8,
    UISlider = 9,
    UIInputField = 10,
    UIPanel = 11,
    Collider = 12,
    Rigidbody = 13,
};

const char* SceneComponentTypeName(SceneComponentType type);
// Localized inspector title. The serialized *Name above stays in English.
const char* SceneComponentDisplayName(SceneComponentType type);
bool SceneComponentIsUi(SceneComponentType type);
bool SceneComponentIsPhysics(SceneComponentType type);

struct SceneMesh;

// Unity-style Collider component. The collision shape lives in the owning
// object's local space: a Box with position / rotation (Euler degrees) / full
// size, a Capsule with position / radius / height (total, caps included) /
// direction, or Auto which derives a box from the owning Mesh's bounds.
enum class SceneColliderShape : int {
    Auto = 0,
    Box = 1,
    Capsule = 2,
};

enum class SceneCapsuleDirection : int {
    X = 0,
    Y = 1,
    Z = 2,
};

const char* SceneColliderShapeName(SceneColliderShape shape);
const char* SceneColliderShapeDisplayName(SceneColliderShape shape);
const char* SceneCapsuleDirectionName(SceneCapsuleDirection direction);

struct SceneCollider {
    bool isTrigger = false;
    float friction = 0.5f;
    float bounciness = 0.0f;
    SceneColliderShape shape = SceneColliderShape::Auto;
    Vec3 boxPosition{0.0f, 0.0f, 0.0f};
    Vec3 boxRotation{0.0f, 0.0f, 0.0f};
    Vec3 boxScale{1.0f, 1.0f, 1.0f};
    Vec3 capsulePosition{0.0f, 0.0f, 0.0f};
    float capsuleRadius = 0.5f;
    float capsuleHeight = 2.0f;
    SceneCapsuleDirection capsuleDirection = SceneCapsuleDirection::Y;
};

// Unity-style Rigidbody component: makes the object (and its colliders,
// including those on every child) a moving collision body. While present, a
// script cannot drive the object's Transform position / rotation directly;
// use the Rigidbody script API instead.
struct SceneRigidbody {
    float mass = 1.0f;
    float drag = 0.0f;
    float angularDrag = 0.05f;
    bool useGravity = true;
    // Unity-style automatic interpolation: when on, the player renders this
    // body (and its children, including a child Camera) between its previous
    // and current fixed-step poses instead of snapping once per physics step.
    // Physics and scripts keep reading the real simulation pose.
    bool interpolate = false;
};

SceneCollider MakeDefaultSceneCollider();
SceneRigidbody MakeDefaultSceneRigidbody();
// Local-space axis-aligned bounds of a Mesh. Returns false when the mesh has
// no vertices. Used by Auto colliders and by the editor's shape gizmo.
bool SceneMeshLocalBounds(const SceneMesh& mesh, Vec3& min, Vec3& max);

// Row-major 4x4 matrix. Translation lives in m[0..2][3], matching Blender's
// column-vector convention: world = parentWorld * parentInverse * local.
struct Mat4 {
    float m[4][4]{};
};

inline Mat4 IdentityMat4() {
    Mat4 result;
    for (int i = 0; i < 4; ++i) {
        result.m[i][i] = 1.0f;
    }
    return result;
}

Mat4 MultiplyMat4(const Mat4& a, const Mat4& b);
// Returns false for singular matrices and leaves `out` untouched.
bool InvertMat4(const Mat4& input, Mat4& out);
Mat4 SceneLocalMatrix(const SceneTransform& transform);
SceneTransform DecomposeSceneMatrix(const Mat4& matrix);
bool Mat4IsIdentity(const Mat4& matrix, float epsilon = 1.0e-5f);

// Blender's "Set Parent To" choices. Object keeps the child's local
// transform and computes the parent-inverse correction, KeepTransform
// additionally bakes the child's world transform into its local transform,
// WithoutInverse clears the correction (and the local location), and
// KeepTransformWithoutInverse compensates for the parent's transform while
// keeping the parent-inverse matrix as close to identity as possible.
enum class SceneParentMode : int {
    Object = 0,
    KeepTransform = 1,
    WithoutInverse = 2,
    KeepTransformWithoutInverse = 3,
};

// Unity's Light component. An Empty object owns only a Transform; a light
// object owns Transform + Light. The four light types share one component
// layout and Unity's serialized property names, units and inspector defaults.
enum class SceneLightType : int {
    Directional = 0,
    Point = 1,
    Spot = 2,
    Area = 3,
};

enum class SceneLightMode : int {
    Realtime = 0,
    Mixed = 1,
    Baked = 2,
};

enum class SceneAreaLightShape : int {
    Rectangle = 0,
    Disc = 1,
};

enum class SceneShadowType : int {
    NoShadows = 0,
    HardShadows = 1,
    SoftShadows = 2,
};

// Unity-style mesh component data. The cube shape owns a shared box topology
// in local space; the vertices are real editable geometry, used both by the
// shaded mesh renderer and by the Blender-style Edit Mode.
//
// Like Blender's mesh data, the stored faces are polygons (n-gons): every
// entry in `polygons` is an ordered loop of vertex indices with at least three
// corners, wound counter-clockwise when seen from the outside. A cube stores
// six quads, not twelve triangles; triangles are produced only on demand for
// rasterisation (SceneMeshTriangles) so a face is selected, highlighted and
// transformed as one polygon.
struct SceneMeshEdge {
    uint32_t a = 0;
    uint32_t b = 0;
};

struct SceneMesh {
    std::vector<Vec3> vertices;
    std::vector<std::vector<uint32_t>> polygons;
    // Per-corner UV coordinates, parallel to `polygons` and `polygonUVs[p]`
    // has one (u, v) per polygon corner. This is Blender's UV loop layer: a
    // vertex shared by three cube faces carries three different UVs, so every
    // face can display the whole texture without seams. Empty layers are
    // repaired with SceneMeshEnsureUVs() when an older file is loaded.
    std::vector<std::vector<Vec2>> polygonUVs;
    // Optional wire-only edges (a < b). Extruding single vertices creates
    // Blender-style edges that do not belong to a face yet; they are drawn,
    // picked and selected in Edit Mode just like polygon border edges.
    // SceneMeshEdges() returns these together with all polygon borders.
    std::vector<SceneMeshEdge> wireEdges;
    // Blender-style object shading mode (Object -> Shade Smooth / Shade Flat).
    // When true the viewport interpolates averaged per-vertex normals across
    // every face; when false each polygon keeps its own flat (Newell) normal.
    // This is mesh data, so it is copied, undone / redone and saved with the
    // scene. Older files without the field load as flat shaded.
    bool smoothShading = false;
    // Blender-style "Shade Auto Smooth": when > 0 (degrees), smooth shading is
    // only interpolated across edges whose adjacent face normals differ by at
    // most this angle. Sharper edges keep their separate face normals. Zero
    // means disabled; smoothShading then behaves as the plain all-smooth mode.
    float autoSmoothAngle = 0.0f;
};

// Blender's Shade Auto Smooth operator uses a 30 degree angle.
constexpr float kSceneMeshAutoSmoothAngle = 30.0f;

// Which built-in primitive a shape was created from. The geometry itself is
// always stored in `SceneObject::mesh`; this only keeps the .iscene "type"
// and the editor's shape identity (Cube / Sphere) intact across saves.
enum class SceneShapeKind : int {
    Cube = 0,
    Sphere = 1,
    Plane = 2,
    Circle = 3,
    Ring = 4,
    Cylinder = 5,
    Cone = 6,
};

// Where a Mesh Renderer obtains its material maps. Realtime evaluates the
// node graph on the GPU when the material is first used and whenever the file
// changes; Baked loads the PNGs produced by the material editor's bake tab.
enum class SceneMaterialMode : int {
    Realtime = 0,
    Baked = 1,
};

// Mesh Renderer settings. The renderer owns only its user-visible 编号 (unique
// among the renderers of one object), its material binding (file + evaluation
// mode) and the list of polygon indices it draws. A renderer bound to a
// material file takes all of its surface appearance from that material graph;
// a freshly created renderer starts with no material file and draws with the
// built-in white Blender-solid-mode material instead.
struct SceneMeshRenderer {
    std::string id = "默认";
    std::string materialFile;
    SceneMaterialMode materialMode = SceneMaterialMode::Realtime;
    // Face ownership data, assigned in UV 材质 mode. The first renderer also
    // draws every face not listed in any renderer.
    std::vector<uint32_t> faces;
};

// A unit cube centred on its local origin (side length 1, Z up), wound
// counter-clockwise when viewed from outside.
SceneMesh MakeCubeSceneMesh();
// Resolution of the built-in UV sphere: 32 longitude segments and 16 latitude
// bands. Every stored polygon is a real triangle (960 in total, 482 shared
// vertices), so the sphere is a closed triangle mesh rather than a quad mesh.
constexpr int kSceneSphereSegments = 32;
constexpr int kSceneSphereStacks = 16;
// A unit-diameter UV sphere (radius 0.5) centred on its local origin, Z up.
// The vertices are shared across neighbouring triangles; UVs are stored per
// polygon corner and use Unity/Blender-style longitude/latitude projection.
// All triangles are wound counter-clockwise when viewed from outside.
SceneMesh MakeSphereSceneMesh(int segments = kSceneSphereSegments,
                              int stacks = kSceneSphereStacks);
// Flat Z-up plane primitives. Plane is a centred 1x1 quad, Circle is a single
// n-gon disc and Ring is a closed wire loop: n vertices joined by n wire-only
// edges, with no polygon faces. Both circles have a radius of 0.5 and accept
// 3..512 vertices; with 4 vertices the Circle is an exact square and the Ring
// is an axis-aligned square outline.
constexpr int kSceneCircleDefaultVertices = 32;
constexpr int kSceneCircleMinVertices = 3;
constexpr int kSceneCircleMaxVertices = 512;
SceneMesh MakePlaneSceneMesh();
SceneMesh MakeCircleSceneMesh(int vertices = kSceneCircleDefaultVertices);
SceneMesh MakeRingSceneMesh(int vertices = kSceneCircleDefaultVertices);
// Solid primitives of the same 1x1x1 scale: Cylinder and Cone are centred on
// the origin, Z up. Cylinder has a radius-0.5 top and bottom n-gon joined by
// n side quads; Cone has a radius-0.5 base n-gon and an apex at +0.5. Both
// accept 3..512 vertices (default 32).
SceneMesh MakeCylinderSceneMesh(int vertices = kSceneCircleDefaultVertices);
SceneMesh MakeConeSceneMesh(int vertices = kSceneCircleDefaultVertices);
// Serialized .iscene "type" string ("Cube", "Sphere", "Plane", "Circle", "Ring", "Cylinder", "Cone").
const char* SceneShapeTypeName(SceneShapeKind kind);
SceneMeshRenderer MakeDefaultSceneMeshRenderer();
// UV helpers. Default UVs use an upright per-face box projection normalised to
// 0..1, so a newly created cube shows one whole texture per face.
std::vector<Vec2> SceneMeshDefaultFaceUVs(const std::vector<Vec3>& vertices,
                                          const std::vector<uint32_t>& polygon);
std::vector<std::vector<Vec2>> SceneMeshDefaultUVs(const SceneMesh& mesh);
bool SceneMeshHasValidUVs(const SceneMesh& mesh);
void SceneMeshResetUVs(SceneMesh& mesh);
void SceneMeshEnsureUVs(SceneMesh& mesh);
std::vector<SceneMeshEdge> SceneMeshEdges(const SceneMesh& mesh);
// World-space shading normals, one per polygon corner (parallel to
// `polygons` and `polygonUVs`). Empty when the mesh is flat shaded. With
// autoSmoothAngle > 0 the corners around a vertex are split into smooth fans
// across edges whose face angle exceeds the threshold, like Blender's Smooth
// by Angle / Auto Smooth modifier. Degenerate corners are left as zero vectors
// and callers fall back to the polygon's flat outward normal.
std::vector<std::vector<Vec3>> SceneMeshShadingNormals(const SceneMesh& mesh,
                                                       const Mat4& world);
// Number of stored polygons that are valid loops (>= 3 distinct corners, all
// indices inside `vertices`).
size_t SceneMeshValidPolygonCount(const SceneMesh& mesh);
// Ear-clips one polygon into triangles. The returned list holds indices into
// `vertices` (three per triangle); a degenerate or invalid polygon yields none.
std::vector<uint32_t> SceneMeshTriangulatePolygon(const std::vector<Vec3>& vertices,
                                                  const std::vector<uint32_t>& polygon);
// Triangulated view of the whole mesh for rendering and picking. This is a
// derived cache only; the document never stores it.
std::vector<uint32_t> SceneMeshTriangles(const SceneMesh& mesh);
size_t SceneMeshValidTriangleCount(const SceneMesh& mesh);
size_t SceneMeshBoundaryEdgeCount(const SceneMesh& mesh);

struct SceneLight {
    SceneLightType type = SceneLightType::Point;
    Vec3 color{1.0f, 0.95686275f, 0.83921570f}; // sRGB, like Unity Color
    SceneLightMode mode = SceneLightMode::Realtime;
    float intensity = 1.0f;
    float indirectMultiplier = 1.0f;
    float range = 10.0f;          // Point / Spot
    float spotAngle = 30.0f;      // Spot (outer cone angle in degrees)
    float innerSpotAngle = 21.80208f; // Spot, URP inner cone angle
    SceneAreaLightShape areaShape = SceneAreaLightShape::Rectangle; // Area
    float areaWidth = 1.0f;       // Area, Rectangle
    float areaHeight = 1.0f;      // Area, Rectangle
    float areaRadius = 1.0f;      // Area, Disc
    SceneShadowType shadowType = SceneShadowType::SoftShadows;
    float shadowStrength = 1.0f;  // 0..1
    float shadowBias = 0.05f;     // 0..2
    float shadowNormalBias = 0.4f; // 0..3
    float shadowNearPlane = 0.2f; // 0.1..10
};

// Light defaults for a newly created object of the given type. Directional
// lights start at half intensity; Point, Spot and Area at 1. Area lights use
// the Baked mode (their Mode dropdown is fixed, as in Unity's Light Inspector).
SceneLight MakeDefaultSceneLight(SceneLightType type);
const char* SceneLightTypeName(SceneLightType type);
const char* SceneLightModeName(SceneLightMode mode);
const char* SceneAreaLightShapeName(SceneAreaLightShape shape);
const char* SceneShadowTypeName(SceneShadowType type);
// Localized names shown by the editor UI. The *Name functions above stay in
// English because they are the values written to .iscene files.
const char* SceneLightTypeDisplayName(SceneLightType type);
const char* SceneLightModeDisplayName(SceneLightMode mode);
const char* SceneAreaLightShapeDisplayName(SceneAreaLightShape shape);
const char* SceneShadowTypeDisplayName(SceneShadowType type);

// Unity's Camera component (Built-in Render Pipeline). Only the fields that
// affect this engine's viewport preview are kept: blue-gray background,
// perspective 60° FOV, 0.3..1000 clipping planes and a full normalized
// viewport rect.
enum class SceneCameraProjection : int {
    Perspective = 0,
    Orthographic = 1,
};

// Normalized viewport rectangle (Unity's Camera.rect).
struct SceneCameraRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 1.0f;
    float height = 1.0f;
};

struct SceneCamera {
    // sRGB, like Unity's Camera.backgroundColor (RGB; alpha is not used here).
    Vec3 backgroundColor{0.19215687f, 0.30196078f, 0.47450980f};
    SceneCameraProjection projection = SceneCameraProjection::Perspective;
    float fieldOfView = 60.0f;       // Perspective, vertical degrees
    float orthographicSize = 5.0f;   // Orthographic, half the view height
    float nearClipPlane = 0.3f;
    float farClipPlane = 1000.0f;
    SceneCameraRect rect;
};

SceneCamera MakeDefaultSceneCamera();
// Serialized English values written to .iscene files.
const char* SceneCameraProjectionName(SceneCameraProjection projection);
// Localized names shown by the editor UI.
const char* SceneCameraProjectionDisplayName(SceneCameraProjection projection);

// UI is a two-level hierarchy: one panel (`UIPanel`) owns widget children.
// The panel is placed by its Transform (a world-space panel uses its local XZ
// plane; `hud` panels are anchored to the viewport). Widgets ignore their own
// Z but are positioned by Transform.position.xy relative to the panel centre
// in design pixels (+X right, +Y up on the panel); Transform.rotation.z rotates
// them inside the panel plane.
enum class SceneUiWidgetType : int {
    Image = 0,
    Text = 1,
    Button = 2,
    Checkbox = 3,
    Slider = 4,
    InputField = 5,
    Panel = 6,
};

// Corner / edge / centre used by a HUD panel. The panel snaps that anchor to
// the matching viewport point, and Transform.position.xy offsets the panel
// from the anchored point in design pixels (+X right, +Y up).
enum class SceneUiHudAnchor : int {
    TopLeft = 0,
    TopCenter = 1,
    TopRight = 2,
    BottomLeft = 3,
    BottomCenter = 4,
    BottomRight = 5,
    Center = 6,
};

struct SceneUiElement {
    SceneUiWidgetType type = SceneUiWidgetType::Image;
    bool visible = true;
    // Panel only. HUD panels are uniformly fitted to hudDesignSize and
    // anchored to the viewport; world panels keep full 3D placement.
    bool hud = false;
    int hudAnchor = static_cast<int>(SceneUiHudAnchor::TopLeft);
    // HUD panels are painted from larger to smaller layer numbers; a smaller
    // number is closer to the camera and receives clicks first.
    int layer = 0;
    Vec2 hudDesignSize{1920.0f, 1080.0f};
    // Panel only, in design pixels. World panels map 100 design pixels to one
    // world unit (before the panel Transform scale).
    Vec2 panelSize{960.0f, 540.0f};
    // Text / InputField: draggable box corners relative to the widget origin
    // in design pixels (+Y up). Text wraps inside this box and overflowing
    // lines are truncated with an ellipsis; InputField uses the same bounds.
    Vec2 textRectTopLeft{-240.0f, 60.0f};
    Vec2 textRectBottomRight{240.0f, -60.0f};
    std::string imageFile;
    std::string text;
    std::string placeholder;
    std::string fontFile;
    std::string inputText;
    float fontSize = 32.0f;
    Color backgroundColor{0, 0, 0, 0};
    Color textColor{245, 247, 250, 255};
    Color hoverColor{59, 130, 246, 255};
    Color pressedColor{37, 99, 235, 255};
    Color accentColor{96, 165, 250, 255};
    float cornerRadius = 14.0f;
    float padding = 16.0f;
    float opacity = 1.0f;
    bool checked = false;
    float value = 0.0f;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float step = 0.0f;
    bool multiline = false;
    bool password = false;
    int maxLength = 128;
    bool showValue = true;
};

SceneUiElement MakeDefaultSceneUiElement(SceneUiWidgetType type);
SceneComponentType SceneUiComponentType(SceneUiWidgetType type);
SceneUiWidgetType SceneUiWidgetTypeFromComponent(SceneComponentType type);
bool SceneUiWidgetTypeFromName(const std::string& name, SceneUiWidgetType& out);
const char* SceneUiWidgetTypeName(SceneUiWidgetType type);
const char* SceneUiWidgetTypeDisplayName(SceneUiWidgetType type);
const char* SceneUiHudAnchorDisplayName(int anchor);
// Logical widget canvas in design pixels. Transform.scale 1 maps one logical
// pixel to 0.01 world units for world-space widgets.
Vec2 SceneUiLogicalSize(SceneUiWidgetType type);
void NormalizeSceneUiElement(SceneUiElement& element);

// One editable field of a C++ script component, as written by the user's
// source code (for example `float speed = 5.0f;`). Scalars use value[0];
// Vector2 / Vector3 / Vector4 fields use value[0..1] / value[0..2] /
// value[0..3]; std::string fields use text. type is ScriptFieldType (-1 when
// an old scene did not record it and the script source has not been parsed).
struct SceneScriptField {
    std::string name;
    int type = -1;
    float value[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    std::string text;
};

// A user C++ component attached to an object. The script lives under
// Assets/Scripts (path is project-relative) and is compiled into
// .intro_build/IntroScripts.dll.
struct SceneScriptInstance {
    std::string path;
    std::string className;
    std::vector<SceneScriptField> fields;
};

// One bone of an object's skeleton, in object-local space. `parent` indexes
// another bone of the same object (-1 for a root bone). `rotation` is the
// animated local Euler rotation in degrees; the rest pose lies along
// head -> tail.
// Blender-style Child Of constraint on a bone. The constrained bone follows
// `targetObjectId` (and optionally its `targetBone`) in the owner's local
// space; `inverse` is the cached target inverse (Set Inverse), and `influence`
// blends from the normal hierarchy pose (0) to the driven pose (1).
struct SceneBoneChildOf {
    bool enabled = false;
    int targetObjectId = -1;
    int targetBone = -1; // -1 targets the object transform as a whole
    float influence = 1.0f;
    Mat4 inverse = IdentityMat4();
};

struct SceneBone {
    std::string name;
    int parent = -1;
    Vec3 head{0.0f, 0.0f, 0.0f};
    Vec3 tail{0.0f, 0.0f, 1.0f};
    Vec3 rotation{0.0f, 0.0f, 0.0f};
    SceneBoneChildOf childOf;
};

// Evaluates the skeleton's local-to-object pose matrices. Each bone rotates
// around its rest head by `rotation`, and a child's matrix is multiplied by
// its parent's matrix, so moving a parent bone carries the whole chain. Cycles
// and out-of-range parents are treated as roots. Identity rotations always
// produce identity matrices.
std::vector<Mat4> SceneBonePoseMatrices(const std::vector<SceneBone>& bones);
// Returns true when `newParent` is a valid, different parent for `boneIndex`
// and does not introduce a bone-parent cycle.
bool SceneBoneCanSetParent(const std::vector<SceneBone>& bones, int boneIndex,
                           int newParent);
// Reparents one bone while keeping its rest-space head/tail coordinates.
// Returns false (and changes nothing) for invalid indices, the current parent,
// or a parent that is the bone itself / one of its descendants.
bool SceneBoneSetParent(std::vector<SceneBone>& bones, int boneIndex, int newParent);
// Document-aware pose evaluation: same hierarchy propagation as above, plus
// enabled Child Of constraints. Constraint targets use the target's object
// hierarchy pose (and optionally its bone pose), converted into the owning
// object's local space. Children of a constrained bone inherit its result.
class SceneDocument;
std::vector<Mat4> SceneBonePoseMatrices(const SceneDocument& document, int objectId);
// Computes the inverse matrix that keeps the bone at its current evaluated
// position for its current Child Of target. Returns false without touching
// `outInverse` when the bone or target is missing or not invertible.
bool SceneBoneComputeChildOfInverse(const SceneDocument& document, int objectId,
                                   int boneIndex, Mat4* outInverse);

struct SceneObject {
    int id = 0;
    std::string name;
    int collectionId = 0;
    int parentObjectId = -1;
    SceneTransform transform;
    Mat4 parentInverse = IdentityMat4();
    // Object-level visibility toggled by the property eye button or
    // GameObject.SetVisible. Hidden objects stay in the hierarchy and keep
    // all data, but viewport / player rendering and picking skip them.
    bool visible = true;
    // Ordered component list. Always contains exactly one Transform; Light is
    // present only when `light` holds the component's data.
    std::vector<SceneComponentType> components{SceneComponentType::Transform};
    // Present on shape objects (the built-in 正方体 starts with both).
    std::optional<SceneMesh> mesh;
    // Zero or more renderers, in property-card / shortcut-number order. The
    // first renderer is the default one for every polygon of the mesh.
    std::vector<SceneMeshRenderer> meshRenderers;
    // Present on light objects only; objects without a Light leave this
    // disengaged.
    std::optional<SceneLight> light;
    // Present on camera objects (and on other objects the user adds a Camera
    // component to); objects without a Camera leave this disengaged.
    std::optional<SceneCamera> camera;
    // Present on objects owning one of the seven UI components.
    std::optional<SceneUiElement> ui;
    // Present on objects owning a Collider / Rigidbody component.
    std::optional<SceneCollider> collider;
    // Additional Collider components in creation order. The first collider
    // stays in `collider` so existing single-collider data and script APIs are
    // unchanged; physics treats every entry as a shape on the same body.
    std::vector<SceneCollider> extraColliders;
    std::optional<SceneRigidbody> rigidbody;
    // Set on built-in shapes so serialization and the outliner know whether a
    // mesh object was created as a Cube or a Sphere.
    std::optional<SceneShapeKind> shapeKind;
    // Serialized "type" of an object created from a plugin-registered object
    // type (a plain string kept verbatim across saves).
    std::string customTypeId;
    // Attached C++ script components (independent from the built-in component
    // enum list above).
    std::vector<SceneScriptInstance> scripts;
    // Optional skeleton: bones in object-local space (parent = bone index).
    std::vector<SceneBone> bones;
    // Non-empty for objects materialized from an external scene link. The
    // value is the scene-file reference stored in the owning document's
    // linkedScenes list (relative to the destination scene directory or an
    // absolute path). Linked data is read-only and refreshed from its source.
    std::string linkedSceneFile;

    int ColliderCount() const {
        return (collider.has_value() ? 1 : 0) + static_cast<int>(extraColliders.size());
    }
    SceneCollider* ColliderAt(int index) {
        if (!collider.has_value() || index < 0) {
            return nullptr;
        }
        if (index == 0) {
            return &*collider;
        }
        return static_cast<size_t>(index - 1) < extraColliders.size()
                   ? &extraColliders[static_cast<size_t>(index - 1)]
                   : nullptr;
    }
    const SceneCollider* ColliderAt(int index) const {
        if (!collider.has_value() || index < 0) {
            return nullptr;
        }
        if (index == 0) {
            return &*collider;
        }
        return static_cast<size_t>(index - 1) < extraColliders.size()
                   ? &extraColliders[static_cast<size_t>(index - 1)]
                   : nullptr;
    }
    bool IsMeshLike() const { return mesh.has_value() || !meshRenderers.empty(); }
};

// Blender-style automatic envelope skinning: every rest-mesh vertex is bound
// rigidly to the nearest bone segment (ties keep the earlier bone). The
// returned positions are in object-local space and include parent -> child
// pose propagation. Empty when the object has no mesh or no bones; an
// all-zero pose returns the rest vertices unchanged.
std::vector<Vec3> SceneDeformedMeshVertices(const SceneObject& object);
std::vector<Vec3> SceneDeformedMeshVertices(const SceneDocument& document,
                                            const SceneObject& object);

// A unique default 编号 for a new renderer on `object`: "默认" for the first
// renderer, "材质 2", "材质 3", ... for later ones (skipping taken ids).
std::string SceneObjectUniqueMeshRendererId(const SceneObject& object,
                                            const std::string& preferred);
// Index of the renderer that draws the given polygon, or -1 when the object
// has no renderer at all. Faces not listed in any renderer belong to the first
// renderer, which is the "all faces use the first renderer" default.
int SceneMeshRendererIndexForFace(const SceneObject& object, size_t polygonIndex);
// True when at least one renderer is enabled (used for object picking and the
// fallback cube marker in the viewport).
bool SceneObjectHasEnabledMeshRenderer(const SceneObject& object);
// Re-indexes every renderer's face list after mesh topology edits. Entries of
// oldToNewPolygon are the new polygon index, or a negative value when that
// polygon was removed.
void RemapMeshRendererFaces(SceneObject& object, const std::vector<int>& oldToNewPolygon);

struct SceneCollection {
    int id = 0;
    std::string name;
    int parentCollectionId = -1;
    // Non-empty for a collection owned by an external scene link.
    std::string linkedSceneFile;
};

// Snapshot used by the outliner's copy / cut / paste commands. It stores the
// subtree by value so a copied item can be pasted more than once and into
// another scene panel.
struct SceneClipboard {
    struct ObjectEntry {
        int sourceId = 0;
        SceneObject data;
    };
    struct CollectionEntry {
        int sourceId = 0;
        SceneCollection data;
    };
    struct RootEntry {
        bool collection = false;
        int sourceId = 0;
    };
    std::vector<ObjectEntry> objects;
    std::vector<CollectionEntry> collections;
    std::vector<RootEntry> roots;
    bool cut = false;

    bool Empty() const { return roots.empty(); }
};

// Scene data model for .iscene files.
//
// The scene is a containment tree: the root collection contains nested
// collections and objects; objects may in turn contain child objects. Every
// object belongs to exactly one collection and a child object always lives in
// the same collection as its parent object. Collection ids and object ids are
// unique within one document so the outliner can use a single id for selection.
class SceneDocument {
public:
    SceneDocument();

    void Reset();

    // Scene settings: the default camera. When no explicit camera is stored,
    // the first camera object created in the scene is used; if the scene has
    // no camera at all the default is -1.
    int FirstCameraObjectId() const;
    int DefaultCameraId() const;
    int ExplicitDefaultCameraId() const { return defaultCameraId_; }
    bool SetDefaultCameraId(int id, bool* changed = nullptr);

    int RootCollection() const { return rootId_; }
    const std::vector<SceneCollection>& Collections() const { return collections_; }
    const std::vector<SceneObject>& Objects() const { return objects_; }
    bool SceneObjectIsLinked(int objectId) const;
    bool SceneCollectionIsLinked(int collectionId) const;
    bool IsLinkedSceneFile(const std::string& sceneFile) const;
    std::vector<std::string> LinkedSceneFiles() const { return linkedScenes_; }

    SceneCollection* FindCollection(int id);
    const SceneCollection* FindCollection(int id) const;
    SceneObject* FindObject(int id);
    const SceneObject* FindObject(int id) const;
    bool IsCollection(int id) const { return FindCollection(id) != nullptr; }
    bool IsObject(int id) const { return FindObject(id) != nullptr; }

    // Named action clips edited by the action editor. They are serialized in
    // the scene file and sampled by the runtime script action API.
    std::vector<SceneActionClip>& Actions() { return actions_; }
    const std::vector<SceneActionClip>& Actions() const { return actions_; }
    SceneActionClip* FindAction(const std::string& name) {
        for (SceneActionClip& clip : actions_) {
            if (clip.name == name) {
                return &clip;
            }
        }
        return nullptr;
    }
    const SceneActionClip* FindAction(const std::string& name) const {
        for (const SceneActionClip& clip : actions_) {
            if (clip.name == name) {
                return &clip;
            }
        }
        return nullptr;
    }

    std::string UniqueObjectName(const std::string& base) const;
    std::string UniqueCollectionName(const std::string& base) const;

    // Creates an Empty object with default Transform in the given collection.
    int AddEmptyObject(int collectionId);
    // Creates a 正方体 shape: Transform + Mesh (unit cube) + MeshRenderer.
    int AddCubeObject(int collectionId);
    // Creates a 球体 shape: Transform + Mesh (triangle sphere) + MeshRenderer.
    int AddSphereObject(int collectionId);
    // Creates a flat plane / circle / ring mesh shape. Circle and ring use the
    // requested vertex count (clamped to 3..512); 4 produces a square.
    int AddPlaneObject(int collectionId);
    int AddCircleObject(int collectionId, int vertices = kSceneCircleDefaultVertices);
    int AddRingObject(int collectionId, int vertices = kSceneCircleDefaultVertices);
    // Creates a 圆柱体 / 圆锥体 solid shape. Cone uses the requested base
    // vertex count (clamped to 3..512).
    int AddCylinderObject(int collectionId, int vertices = kSceneCircleDefaultVertices);
    int AddConeObject(int collectionId, int vertices = kSceneCircleDefaultVertices);
    // Creates a mesh object from an existing mesh and renderer list (used by
    // Edit Mode Separate). The name is made unique within the document.
    int AddMeshObject(int collectionId, const std::string& name, const SceneMesh& mesh,
                      std::vector<SceneMeshRenderer> renderers);
    // Creates an object owning Transform + Light with Unity's defaults for
    // the requested light type in the given collection.
    int AddLightObject(int collectionId, SceneLightType type);
    // Creates a 相机 object owning Transform + Camera with Unity's defaults.
    int AddCameraObject(int collectionId);
    // Creates a collection nested inside the given collection.
    int AddCollection(int parentCollectionId);
    bool RenameObject(int id, const std::string& newName, std::string& error);
    bool RenameCollection(int id, const std::string& newName, std::string& error);

    // Deletes an object together with its child objects.
    bool DeleteObject(int id);
    // Deletes a collection, its nested collections and all objects inside them.
    bool DeleteCollection(int id);

    bool CanMoveCollection(int collectionId, int newParentCollectionId) const;
    bool MoveCollection(int collectionId, int newParentCollectionId);
    bool CanMoveObjectToObject(int objectId, int newParentObjectId) const;
    // Moves an object (with its children) into a collection and unparents it.
    bool MoveObjectToCollection(int objectId, int collectionId);
    // Parents an object to another object and moves its subtree into the
    // parent's collection using the default Blender "Object" mode.
    bool MoveObjectToObject(int objectId, int newParentObjectId);
    // Blender-style parenting: reparents objectId under parentObjectId with
    // one of the four Set Parent To modes. Returns false for invalid ids or
    // when the parent is inside the child's subtree.
    bool SetObjectParent(int objectId, int parentObjectId, SceneParentMode mode);
    bool ClearObjectParent(int objectId);
    bool IsAncestorObject(int ancestorId, int objectId) const;
    bool IsAncestorCollection(int ancestorId, int collectionId) const;

    // Local TRS matrix and evaluated world matrix (parentWorld * parentInverse
    // * local). Missing objects yield the identity matrix.
    Mat4 LocalMatrix(int objectId) const;
    Mat4 WorldMatrix(int objectId) const;

    // Presentation-only local transform overrides (never serialized). The
    // player uses them for Rigidbody auto interpolation: rendering samples a
    // smoothed pose while physics and scripts keep using the real transform.
    // Players clear the overrides after the frame has been rendered and before
    // physics or scripts run again.
    void SetPresentationOverride(int objectId, const SceneTransform& transform);
    void ClearPresentationOverrides() { presentationOverrides_.clear(); }
    bool HasPresentationOverrides() const { return !presentationOverrides_.empty(); }

    std::vector<int> ChildCollectionIds(int parentCollectionId) const;
    std::vector<int> RootObjectIdsInCollection(int collectionId) const;
    std::vector<int> ChildObjectIds(int parentObjectId) const;
    // Object ids of the whole subtree, including objectId itself.
    std::vector<int> ObjectSubtreeIds(int objectId) const;

    std::vector<int> TopLevelIds(const std::vector<int>& ids) const;

    // Component management. AddComponent / RemoveComponent validate the
    // invariants: Transform can neither be added twice nor removed, Mesh,
    // Light and Camera can each be owned at most once, while MeshRenderer may
    // be added any number of times. Adding Mesh to an object without geometry
    // assigns the default unit cube. RemoveComponent(MeshRenderer) removes the last
    // renderer; RemoveMeshRenderer removes a specific one. `error` receives a
    // user-facing reason.
    bool HasComponent(int objectId, SceneComponentType type) const;
    int ComponentCount(int objectId) const;
    // Object visibility includes hidden ancestors: a hidden parent hides its
    // whole subtree in viewport and player rendering.
    bool IsObjectEffectivelyVisible(int objectId) const;
    bool AddComponent(int objectId, SceneComponentType type, std::string& error);
    bool RemoveComponent(int objectId, SceneComponentType type, std::string& error);
    // Collider is repeatable. Removes one specific Collider component by its
    // zero-based order (0 is the primary `collider`), preserving the others.
    bool RemoveCollider(int objectId, int colliderIndex, std::string& error);
    // UI hierarchy helpers. A widget component can only live below a UIPanel;
    // AddComponent automatically creates and parents a panel when needed.
    // NearestUiPanelAncestor walks the parent chain (the object itself is not
    // considered). EnsureUiPanelForObject returns the nearest panel, creating
    // one in the object's collection and reparenting the object if required.
    int NearestUiPanelAncestor(int objectId) const;
    int EnsureUiPanelForObject(int objectId);
    // Creates a UI 面板 object in the collection (no parent).
    int AddUiPanelObject(int collectionId);
    // Creates a widget named after its UI type below panelId. When panelId is
    // not a valid panel, the first panel in the collection (or a new one) is
    // used instead. Passing SceneUiWidgetType::Panel creates a panel object.
    int AddUiObject(int collectionId, SceneUiWidgetType type, int panelId = -1);
    // True when reparenting objectId below newParentObjectId (or clearing its
    // parent when newParentObjectId is -1) keeps every UI widget of the moved
    // subtree below a UIPanel. Used to reject edits that would orphan widgets.
    bool SubtreeUiValidUnderParent(int objectId, int newParentObjectId) const;
    // Converts scenes saved before panels existed: legacy widgets receive a
    // panel parent (HUD widgets grouped by design size, world widgets under
    // one large transparent world panel) while keeping their on-screen layout.
    void MigrateLegacyUi();
    // Mesh Renderer list editing. Renderer ids are trimmed strings of 1..32
    // characters and must be unique within the owning object.
    bool RenameMeshRenderer(int objectId, int rendererIndex, const std::string& newId,
                            std::string& error);
    // Removes one renderer. The faces it drew fall back to the first remaining
    // renderer so no geometry silently disappears while a renderer exists.
    bool RemoveMeshRenderer(int objectId, int rendererIndex, std::string& error);
    // Assigns the given polygon indices to one renderer: they are removed from
    // every other renderer of the object and stored, sorted, in the target.
    // `changed` (optional) reports whether any face list actually changed.
    bool AssignFacesToMeshRenderer(int objectId, int rendererIndex,
                                   const std::vector<int>& polygonIndices,
                                   bool* changed = nullptr);

    void CopySelectionToClipboard(const std::vector<int>& ids, SceneClipboard& out) const;
    // Pastes the snapshot into a collection, or parents pasted objects to
    // targetObjectId when it is valid. Returns the new top-level ids.
    std::vector<int> PasteClipboard(SceneClipboard& clip, int targetCollectionId,
                                    int targetObjectId);
    // Blender-style Append: copies every collection, object and action clip of
    // source into this document. Nothing keeps a reference to the source file,
    // so the imported data is fully editable. Returns the new top-level ids
    // (collections and objects). When targetObjectId is valid, top-level
    // source objects are parented under it; otherwise they are placed in
    // targetCollectionId. The whole operation is validated before mutating.
    std::vector<int> AppendScene(const SceneDocument& source, int targetCollectionId,
                                 int targetObjectId, std::string* error = nullptr);
    // Blender-style Link: materializes source under a linked root collection
    // and records sceneFile in linkedScenes. Repeated calls for the same
    // sceneFile refresh that single link. Linked collections / objects are
    // read-only. sceneFile is relative to sceneDirectory (or absolute).
    bool LinkScene(const SceneDocument& source, const std::filesystem::path& sceneDirectory,
                   const std::string& sceneFile, std::string* error = nullptr);
    // Re-reads every recorded linked scene file (relative to sceneDirectory)
    // and replaces its materialized linked root with the current source data.
    // Existing linked root ids and selection-friendly names are preserved
    // where possible. No source mutation ever flows back into linked data.
    bool RefreshLinkedScenes(const std::filesystem::path& sceneDirectory,
                             std::string* error = nullptr);

    // When editorCamera is non-null and valid, ToJson / SaveToFile embed an
    // "editorCamera" object with the observation camera's position and facing.
    std::string ToJson(const SceneEditorCamera* editorCamera = nullptr) const;
    // Invalid or empty documents are replaced by a fresh scene containing only
    // the root collection. Returns false when the input could not be parsed.
    // LoadFromJson / LoadFromFile fill editorCamera when the file carries a
    // valid camera and clear it otherwise; the document itself is unaffected.
    bool LoadFromJson(const std::string& text, SceneEditorCamera* editorCamera = nullptr);
    bool LoadFromFile(const std::filesystem::path& path,
                      SceneEditorCamera* editorCamera = nullptr);
    bool SaveToFile(const std::filesystem::path& path,
                    const SceneEditorCamera* editorCamera = nullptr) const;
    // Updates only the "editorCamera" record of an existing scene file and
    // leaves all on-disk objects / collections untouched. Used when a scene
    // editor or the project closes: the observation camera is view state worth
    // restoring even when unsaved document edits are being discarded. Returns
    // false (without touching the file) when the file cannot be parsed.
    static bool SaveEditorCameraOnly(const std::filesystem::path& path,
                                     const SceneEditorCamera& editorCamera);

private:
    bool ReplaceLinkedScene(const std::string& sceneFile, const SceneDocument& source,
                            std::string* error);
    int AllocateId() { return nextId_++; }
    std::vector<SceneObject>::iterator FindObjectIt(int id);
    std::vector<SceneCollection>::iterator FindCollectionIt(int id);

    std::vector<SceneCollection> collections_;
    std::vector<SceneObject> objects_;
    // (objectId, local transform) pairs set through SetPresentationOverride.
    std::vector<std::pair<int, SceneTransform>> presentationOverrides_;
    std::vector<SceneActionClip> actions_;
    std::vector<std::string> linkedScenes_;
    int rootId_ = 1;
    int nextId_ = 2;
    int defaultCameraId_ = -1;
};

} // namespace intro
