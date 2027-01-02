#pragma once

// Intro Engine script runtime API. User components include this header
// indirectly: the editor compiles a generated glue file that includes IE.h
// first and then every attached user .cpp file.
//
// Example:
//   class MyComponent : public IE::Component {
//   public:
//       IE_FIELD float speed = 5.0f;
//       void Update() {
//           if (IE::Input::GetKey(IE::KeyCode::Space))
//               GetComponent<IE::Transform>()->position +=
//                   IE::Vector3::up * speed * IE::Time::deltaTime;
//       }
//   };

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

// Marks the data member that follows as an inspector-editable component
// parameter, for example:
//   IE_FIELD float speed = 5.0f;
// The C++ compiler sees this macro expand to nothing. Intro Engine's script
// metadata pass reads the marker and adds the declaration to the component's
// field table; the generated glue still accesses the member directly, so it
// must live in a public section and use one of float / double / int / bool /
// IE::Vector2 / IE::Vector3 / IE::Vector4 / IE::GameObject / std::string. A class that uses
// IE_FIELD exposes only its marked fields; unmarked fields stay ordinary C++
// members. Scripts with no IE_FIELD at all keep the legacy rule and expose
// every supported public data member.
#define IE_FIELD

// Marks an RPC member function on a NetworkBehaviour subclass. The C++
// compiler sees these markers expand to nothing; the script metadata pass
// records each RPC and its parameter types for the generated glue.
//   IE_SERVER_RPC void Fire(int damage);  // client -> server
//   IE_CLIENT_RPC void PlayFx(float delay); // server -> all clients
//   IE_TARGET_RPC void GrantItem(int id);   // server -> one client
#define IE_SERVER_RPC
#define IE_CLIENT_RPC
#define IE_TARGET_RPC

namespace IE {

struct Vector2 {
    float x = 0.0f;
    float y = 0.0f;

    Vector2() = default;
    Vector2(float px, float py) : x(px), y(py) {}

    Vector2 operator+(const Vector2& o) const { return {x + o.x, y + o.y}; }
    Vector2 operator-(const Vector2& o) const { return {x - o.x, y - o.y}; }
    Vector2 operator-() const { return {-x, -y}; }
    Vector2 operator*(float s) const { return {x * s, y * s}; }
    Vector2 operator/(float s) const { return {x / s, y / s}; }
    Vector2& operator+=(const Vector2& o) { x += o.x; y += o.y; return *this; }
    Vector2& operator-=(const Vector2& o) { x -= o.x; y -= o.y; return *this; }
    Vector2& operator*=(float s) { x *= s; y *= s; return *this; }

    static const Vector2 zero;
    static const Vector2 one;
};

struct Vector3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vector3() = default;
    Vector3(float px, float py, float pz) : x(px), y(py), z(pz) {}

    Vector3 operator+(const Vector3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vector3 operator-(const Vector3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vector3 operator-() const { return {-x, -y, -z}; }
    Vector3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vector3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vector3& operator+=(const Vector3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vector3& operator-=(const Vector3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vector3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

    // World direction constants. The scene is right-handed and Z-up:
    // up / down are +Z / -Z, right / left are +X / -X, and forward / back
    // are +Y / -Y (the Blender-style front view looks along +Y).
    static const Vector3 zero;
    static const Vector3 one;
    static const Vector3 up;
    static const Vector3 down;
    static const Vector3 left;
    static const Vector3 right;
    static const Vector3 forward;
    static const Vector3 back;
};

inline const Vector3 Vector3::zero{0.0f, 0.0f, 0.0f};
inline const Vector3 Vector3::one{1.0f, 1.0f, 1.0f};
inline const Vector3 Vector3::up{0.0f, 0.0f, 1.0f};
inline const Vector3 Vector3::down{0.0f, 0.0f, -1.0f};
inline const Vector3 Vector3::left{-1.0f, 0.0f, 0.0f};
inline const Vector3 Vector3::right{1.0f, 0.0f, 0.0f};
inline const Vector3 Vector3::forward{0.0f, 1.0f, 0.0f};
inline const Vector3 Vector3::back{0.0f, -1.0f, 0.0f};

inline Vector3 operator*(float s, const Vector3& v) { return v * s; }

struct Vector4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    Vector4() = default;
    Vector4(float px, float py, float pz, float pw) : x(px), y(py), z(pz), w(pw) {}

    Vector4 operator+(const Vector4& o) const {
        return {x + o.x, y + o.y, z + o.z, w + o.w};
    }
    Vector4 operator-(const Vector4& o) const {
        return {x - o.x, y - o.y, z - o.z, w - o.w};
    }
    Vector4 operator-() const { return {-x, -y, -z, -w}; }
    Vector4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    Vector4 operator/(float s) const { return {x / s, y / s, z / s, w / s}; }
    Vector4& operator+=(const Vector4& o) {
        x += o.x; y += o.y; z += o.z; w += o.w; return *this;
    }
    Vector4& operator-=(const Vector4& o) {
        x -= o.x; y -= o.y; z -= o.z; w -= o.w; return *this;
    }
    Vector4& operator*=(float s) { x *= s; y *= s; z *= s; w *= s; return *this; }

    static const Vector4 zero;
    static const Vector4 one;
};

inline const Vector2 Vector2::zero{0.0f, 0.0f};
inline const Vector2 Vector2::one{1.0f, 1.0f};
inline Vector2 operator*(float s, const Vector2& v) { return v * s; }

inline const Vector4 Vector4::zero{0.0f, 0.0f, 0.0f, 0.0f};
inline const Vector4 Vector4::one{1.0f, 1.0f, 1.0f, 1.0f};
inline Vector4 operator*(float s, const Vector4& v) { return v * s; }

namespace Detail {

struct NetworkApi;
inline const NetworkApi* g_networkApi = nullptr;

// The type key used by GetComponent<T> / GetComponents<T> to describe a
// component type to the host. The generated glue specializes this for every
// script component class with its class name; everything else (user helper
// types, etc.) falls back to the compiler's RTTI name, which simply never
// matches a registered component.
template <typename T>
struct ComponentTypeName {
    static const char* Get() { return typeid(T).name(); }
};

// Applies an XYZ Euler rotation in degrees to a direction. This is the same
// R = Rz * Ry * Rx convention the scene's Transform uses.
inline Vector3 RotateEulerDegrees(const Vector3& rotationDegrees, const Vector3& v) {
    constexpr float kDegToRad = 0.017453292519943295f;
    const float x = rotationDegrees.x * kDegToRad;
    const float y = rotationDegrees.y * kDegToRad;
    const float z = rotationDegrees.z * kDegToRad;
    const float sx = std::sin(x);
    const float cx = std::cos(x);
    const float sy = std::sin(y);
    const float cy = std::cos(y);
    const float sz = std::sin(z);
    const float cz = std::cos(z);
    const float r00 = cz * cy;
    const float r01 = cz * sy * sx - sz * cx;
    const float r02 = cz * sy * cx + sz * sx;
    const float r10 = sz * cy;
    const float r11 = sz * sy * sx + cz * cx;
    const float r12 = sz * sy * cx - cz * sx;
    const float r20 = -sy;
    const float r21 = cy * sx;
    const float r22 = cy * cx;
    return {r00 * v.x + r01 * v.y + r02 * v.z,
            r10 * v.x + r11 * v.y + r12 * v.z,
            r20 * v.x + r21 * v.y + r22 * v.z};
}

} // namespace Detail

// The engine-owned transform of the object this component is attached to.
// Layout must stay in sync with ScriptTransform in src/script/scripting.h.
struct Transform {
    Vector3 position;
    Vector3 rotation;
    Vector3 scale{1.0f, 1.0f, 1.0f};

    // World-space unit directions from this object's rotation (Euler angles in
    // degrees, local +X right, +Y forward, +Z up). With rotation (0,0,0)
    // these equal Vector3::right / forward / up. Scale is not applied.
    Vector3 forward() const {
        return Detail::RotateEulerDegrees(rotation, Vector3::forward);
    }
    Vector3 back() const { return -forward(); }
    Vector3 right() const {
        return Detail::RotateEulerDegrees(rotation, Vector3::right);
    }
    Vector3 left() const { return -right(); }
    Vector3 up() const { return Detail::RotateEulerDegrees(rotation, Vector3::up); }
    Vector3 down() const { return -up(); }
};

// Values intentionally match GLFW's key codes so the player can forward them
// directly. Every keyboard key GLFW reports is listed here.
enum class KeyCode : int {
    Unknown = -1,
    Space = 32,
    Apostrophe = 39,
    Comma = 44,
    Minus = 45,
    Period = 46,
    Slash = 47,
    D0 = 48, D1 = 49, D2 = 50, D3 = 51, D4 = 52,
    D5 = 53, D6 = 54, D7 = 55, D8 = 56, D9 = 57,
    Semicolon = 59,
    Equal = 61,
    A = 65, B = 66, C = 67, D = 68, E = 69, F = 70, G = 71, H = 72, I = 73,
    J = 74, K = 75, L = 76, M = 77, N = 78, O = 79, P = 80, Q = 81, R = 82,
    S = 83, T = 84, U = 85, V = 86, W = 87, X = 88, Y = 89, Z = 90,
    LeftBracket = 91,
    Backslash = 92,
    RightBracket = 93,
    GraveAccent = 96,
    World1 = 161,
    World2 = 162,
    Escape = 256,
    Enter = 257,
    Tab = 258,
    Backspace = 259,
    Insert = 260,
    Delete = 261,
    Right = 262,
    Left = 263,
    Down = 264,
    Up = 265,
    PageUp = 266,
    PageDown = 267,
    Home = 268,
    End = 269,
    CapsLock = 280,
    ScrollLock = 281,
    NumLock = 282,
    PrintScreen = 283,
    Pause = 284,
    F1 = 290, F2 = 291, F3 = 292, F4 = 293, F5 = 294, F6 = 295, F7 = 296,
    F8 = 297, F9 = 298, F10 = 299, F11 = 300, F12 = 301, F13 = 302, F14 = 303,
    F15 = 304, F16 = 305, F17 = 306, F18 = 307, F19 = 308, F20 = 309, F21 = 310,
    F22 = 311, F23 = 312, F24 = 313, F25 = 314,
    Keypad0 = 320, Keypad1 = 321, Keypad2 = 322, Keypad3 = 323, Keypad4 = 324,
    Keypad5 = 325, Keypad6 = 326, Keypad7 = 327, Keypad8 = 328, Keypad9 = 329,
    KeypadDecimal = 330,
    KeypadDivide = 331,
    KeypadMultiply = 332,
    KeypadSubtract = 333,
    KeypadAdd = 334,
    KeypadEnter = 335,
    KeypadEqual = 336,
    LeftShift = 340,
    LeftControl = 341,
    LeftAlt = 342,
    LeftSuper = 343,
    RightShift = 344,
    RightControl = 345,
    RightAlt = 346,
    RightSuper = 347,
    Menu = 348,
    Last = 348,
};

// Legacy GLFW-style aliases so both IE::KeyCode::Space and names such as
// IE::KeyCode::KP_0 / IE::KeyCode::LEFT_SHIFT keep working.
constexpr KeyCode KEY_UNKNOWN = KeyCode::Unknown;
constexpr KeyCode KEY_SPACE = KeyCode::Space;
constexpr KeyCode KEY_APOSTROPHE = KeyCode::Apostrophe;
constexpr KeyCode KEY_COMMA = KeyCode::Comma;
constexpr KeyCode KEY_MINUS = KeyCode::Minus;
constexpr KeyCode KEY_PERIOD = KeyCode::Period;
constexpr KeyCode KEY_SLASH = KeyCode::Slash;
constexpr KeyCode KEY_0 = KeyCode::D0, KEY_1 = KeyCode::D1, KEY_2 = KeyCode::D2,
                  KEY_3 = KeyCode::D3, KEY_4 = KeyCode::D4, KEY_5 = KeyCode::D5,
                  KEY_6 = KeyCode::D6, KEY_7 = KeyCode::D7, KEY_8 = KeyCode::D8,
                  KEY_9 = KeyCode::D9;
constexpr KeyCode KEY_SEMICOLON = KeyCode::Semicolon;
constexpr KeyCode KEY_EQUAL = KeyCode::Equal;
constexpr KeyCode KEY_A = KeyCode::A, KEY_B = KeyCode::B, KEY_C = KeyCode::C,
                  KEY_D = KeyCode::D, KEY_E = KeyCode::E, KEY_F = KeyCode::F,
                  KEY_G = KeyCode::G, KEY_H = KeyCode::H, KEY_I = KeyCode::I,
                  KEY_J = KeyCode::J, KEY_K = KeyCode::K, KEY_L = KeyCode::L,
                  KEY_M = KeyCode::M, KEY_N = KeyCode::N, KEY_O = KeyCode::O,
                  KEY_P = KeyCode::P, KEY_Q = KeyCode::Q, KEY_R = KeyCode::R,
                  KEY_S = KeyCode::S, KEY_T = KeyCode::T, KEY_U = KeyCode::U,
                  KEY_V = KeyCode::V, KEY_W = KeyCode::W, KEY_X = KeyCode::X,
                  KEY_Y = KeyCode::Y, KEY_Z = KeyCode::Z;
constexpr KeyCode KEY_LEFT_BRACKET = KeyCode::LeftBracket;
constexpr KeyCode KEY_BACKSLASH = KeyCode::Backslash;
constexpr KeyCode KEY_RIGHT_BRACKET = KeyCode::RightBracket;
constexpr KeyCode KEY_GRAVE_ACCENT = KeyCode::GraveAccent;
constexpr KeyCode KEY_WORLD_1 = KeyCode::World1;
constexpr KeyCode KEY_WORLD_2 = KeyCode::World2;
constexpr KeyCode KEY_ESCAPE = KeyCode::Escape;
constexpr KeyCode KEY_ENTER = KeyCode::Enter;
constexpr KeyCode KEY_TAB = KeyCode::Tab;
constexpr KeyCode KEY_BACKSPACE = KeyCode::Backspace;
constexpr KeyCode KEY_INSERT = KeyCode::Insert;
constexpr KeyCode KEY_DELETE = KeyCode::Delete;
constexpr KeyCode KEY_RIGHT = KeyCode::Right;
constexpr KeyCode KEY_LEFT = KeyCode::Left;
constexpr KeyCode KEY_DOWN = KeyCode::Down;
constexpr KeyCode KEY_UP = KeyCode::Up;
constexpr KeyCode KEY_PAGE_UP = KeyCode::PageUp;
constexpr KeyCode KEY_PAGE_DOWN = KeyCode::PageDown;
constexpr KeyCode KEY_HOME = KeyCode::Home;
constexpr KeyCode KEY_END = KeyCode::End;
constexpr KeyCode KEY_CAPS_LOCK = KeyCode::CapsLock;
constexpr KeyCode KEY_SCROLL_LOCK = KeyCode::ScrollLock;
constexpr KeyCode KEY_NUM_LOCK = KeyCode::NumLock;
constexpr KeyCode KEY_PRINT_SCREEN = KeyCode::PrintScreen;
constexpr KeyCode KEY_PAUSE = KeyCode::Pause;
constexpr KeyCode KEY_F1 = KeyCode::F1, KEY_F2 = KeyCode::F2, KEY_F3 = KeyCode::F3,
                  KEY_F4 = KeyCode::F4, KEY_F5 = KeyCode::F5, KEY_F6 = KeyCode::F6,
                  KEY_F7 = KeyCode::F7, KEY_F8 = KeyCode::F8, KEY_F9 = KeyCode::F9,
                  KEY_F10 = KeyCode::F10, KEY_F11 = KeyCode::F11,
                  KEY_F12 = KeyCode::F12, KEY_F13 = KeyCode::F13,
                  KEY_F14 = KeyCode::F14, KEY_F15 = KeyCode::F15,
                  KEY_F16 = KeyCode::F16, KEY_F17 = KeyCode::F17,
                  KEY_F18 = KeyCode::F18, KEY_F19 = KeyCode::F19,
                  KEY_F20 = KeyCode::F20, KEY_F21 = KeyCode::F21,
                  KEY_F22 = KeyCode::F22, KEY_F23 = KeyCode::F23,
                  KEY_F24 = KeyCode::F24, KEY_F25 = KeyCode::F25;
constexpr KeyCode KEY_KP_0 = KeyCode::Keypad0, KEY_KP_1 = KeyCode::Keypad1,
                  KEY_KP_2 = KeyCode::Keypad2, KEY_KP_3 = KeyCode::Keypad3,
                  KEY_KP_4 = KeyCode::Keypad4, KEY_KP_5 = KeyCode::Keypad5,
                  KEY_KP_6 = KeyCode::Keypad6, KEY_KP_7 = KeyCode::Keypad7,
                  KEY_KP_8 = KeyCode::Keypad8, KEY_KP_9 = KeyCode::Keypad9;
constexpr KeyCode KEY_KP_DECIMAL = KeyCode::KeypadDecimal;
constexpr KeyCode KEY_KP_DIVIDE = KeyCode::KeypadDivide;
constexpr KeyCode KEY_KP_MULTIPLY = KeyCode::KeypadMultiply;
constexpr KeyCode KEY_KP_SUBTRACT = KeyCode::KeypadSubtract;
constexpr KeyCode KEY_KP_ADD = KeyCode::KeypadAdd;
constexpr KeyCode KEY_KP_ENTER = KeyCode::KeypadEnter;
constexpr KeyCode KEY_KP_EQUAL = KeyCode::KeypadEqual;
constexpr KeyCode KEY_LEFT_SHIFT = KeyCode::LeftShift;
constexpr KeyCode KEY_LEFT_CONTROL = KeyCode::LeftControl;
constexpr KeyCode KEY_LEFT_ALT = KeyCode::LeftAlt;
constexpr KeyCode KEY_LEFT_SUPER = KeyCode::LeftSuper;
constexpr KeyCode KEY_RIGHT_SHIFT = KeyCode::RightShift;
constexpr KeyCode KEY_RIGHT_CONTROL = KeyCode::RightControl;
constexpr KeyCode KEY_RIGHT_ALT = KeyCode::RightAlt;
constexpr KeyCode KEY_RIGHT_SUPER = KeyCode::RightSuper;
constexpr KeyCode KEY_MENU = KeyCode::Menu;

// Mouse buttons use GLFW's button codes (0 = left, 1 = right, 2 = middle).
enum class MouseButton : int {
    Left = 0,
    Right = 1,
    Middle = 2,
    Button4 = 3,
    Button5 = 4,
    Button6 = 5,
    Button7 = 6,
    Button8 = 7,
    Last = Button8,
};

class Component;
struct Collider;

namespace Detail {
using GetKeyFn = bool (*)(int key);
inline GetKeyFn g_getKey = nullptr;
inline float g_deltaTime = 0.0f;
// Smoothed frames-per-second value published by the runtime host.
inline float g_fps = 0.0f;
// Set by the host through ScriptApi::InitComponentLookup. The source
// component identifies the object whose components are being queried;
// typeName == nullptr asks for every script component on that object.
using FindComponentFn = Component* (*)(Component* source, const char* typeName);
using FindComponentsFn = int (*)(Component* source, const char* typeName,
                                 Component** out, int capacity);
inline FindComponentFn g_findComponent = nullptr;
inline FindComponentsFn g_findComponents = nullptr;
using DebugLogFn = void (*)(int level, const char* utf8Message);
inline DebugLogFn g_debugLog = nullptr;
// FixedUpdate interval (seconds) and accumulated fixed time, published by
// the runtime host. Scripts change the interval through Time::SetFixedInterval.
using SetFixedIntervalFn = bool (*)(float seconds);
inline float g_fixedInterval = 0.02f;
inline float g_fixedTime = 0.0f;
inline SetFixedIntervalFn g_setFixedInterval = nullptr;
using GetMousePositionFn = bool (*)(float* x, float* y);
using SetMousePositionFn = bool (*)(float x, float y);
inline GetMousePositionFn g_getMousePosition = nullptr;
inline SetMousePositionFn g_setMousePosition = nullptr;
// Mouse button callbacks computed by the host once per tick:
// g_getMouseButton is the held state; g_getMouseButtonDown is true only on the
// first tick after the button went down; g_getMouseButtonUp is true only on the
// first tick after the button was released.
using MouseButtonFn = bool (*)(int button);
inline MouseButtonFn g_getMouseButton = nullptr;
inline MouseButtonFn g_getMouseButtonDown = nullptr;
inline MouseButtonFn g_getMouseButtonUp = nullptr;

// Runtime host services for IE::Audio. Paths are resolved relative to the
// project root; there is one active playback at a time. The headless player
// keeps the same state machine without opening an audio device.
struct AudioApi {
    bool (*Play)(const char* path, bool loop, float volume);
    void (*Stop)();
    bool (*Pause)();
    bool (*Resume)();
    bool (*IsPlaying)();
    bool (*IsPaused)();
    bool (*SetVolume)(float volume);
    float (*GetVolume)();
    float (*GetDuration)();
    float (*GetPosition)();
    bool (*SetPosition)(float seconds);
};
inline const AudioApi* g_audioApi = nullptr;

// Runtime host services for IE::Window. Width, height and position use the
// same screen coordinates as GLFW; title bar visibility maps to GLFW_DECORATED.
struct WindowApi {
    bool (*GetSize)(int* width, int* height);
    bool (*GetPosition)(int* x, int* y);
    const char* (*GetTitle)();
    bool (*SetSize)(int width, int height);
    bool (*SetPosition)(int x, int y);
    bool (*SetTitle)(const char* title);
    bool (*IsFullscreen)();
    bool (*SetFullscreen)(bool fullscreen);
    bool (*IsDecorated)();
    bool (*SetDecorated)(bool decorated);
    // Requests a clean end to the running game after the current script tick.
    // Appended for API version 11 so existing ABI positions stay unchanged.
    bool (*RequestClose)();
};
inline const WindowApi* g_windowApi = nullptr;

// Runtime scene switching. Only scenes listed under 项目设置 > 包含场景 are
// accepted. SwitchTo queues the change and returns true when the request was
// accepted; the host swaps scenes after the current script callback returns.
struct SceneApi {
    bool (*IsIncluded)(const char* sceneName);
    bool (*SwitchTo)(const char* sceneName);
    const char* (*CurrentScene)();
};
inline const SceneApi* g_sceneApi = nullptr;

// Host services backing GameObject and the IE::Scene helpers. The host owns
// the scene document; every id is a SceneDocument object / collection id.
struct PhysicsApi {
    // kind: 0 world force, 1 relative force, 2 world torque, 3 relative torque,
    // 4 force at position, 5 explosion. mode: 0 Force, 1 Impulse,
    // 2 Acceleration, 3 VelocityChange.
    bool (*Apply)(int objectId, int kind, float x, float y, float z, float px, float py,
                  float pz, float radius, float upward, int mode);
    // MovePosition (rotation == false) / MoveRotation (rotation == true).
    bool (*Move)(int objectId, bool rotation, float x, float y, float z);
};

struct GameObjectApi {
    int (*FindObject)(const char* name, int collectionId);
    int (*CreateObject)(const char* name, int parentId, int collectionId);
    int (*DuplicateObject)(int sourceId, int parentId, int collectionId);
    bool (*IsObject)(int objectId);
    const char* (*GetObjectName)(int objectId);
    bool (*SetObjectName)(int objectId, const char* name);
    int (*GetObjectParent)(int objectId);
    bool (*SetObjectParent)(int objectId, int parentId, bool keepWorldTransform);
    int (*GetObjectCollection)(int objectId);
    bool (*SetObjectCollection)(int objectId, int collectionId);
    bool (*DeleteObject)(int objectId);
    int (*GetRootCollection)();
    int (*FindCollection)(const char* name, int parentCollectionId);
    int (*CreateCollection)(const char* name, int parentCollectionId);
    const char* (*GetCollectionName)(int collectionId);
    Transform* (*GetTransform)(int objectId);
    bool (*HasBuiltinComponent)(int objectId, int type);
    bool (*AddBuiltinComponent)(int objectId, int type);
    bool (*RemoveBuiltinComponent)(int objectId, int type);
    Component* (*FindScriptComponent)(int objectId, const char* className);
    int (*FindScriptComponents)(int objectId, const char* className, Component** out,
                                int capacity);
    Component* (*AddScriptComponent)(int objectId, const char* className);
    bool (*RemoveScriptComponent)(Component* component);
    int (*GetFieldType)(int objectId, const char* component, const char* field);
    bool (*GetFieldValue)(int objectId, const char* component, const char* field,
                          double* out);
    bool (*SetFieldValue)(int objectId, const char* component, const char* field,
                          const double* in);
    const char* (*GetFieldString)(int objectId, const char* component, const char* field);
    bool (*SetFieldString)(int objectId, const char* component, const char* field,
                           const char* value);
    // Appended ABI (existing members keep their positions): object visibility
    // and runtime UI component lookup / transient interaction state.
    bool (*GetObjectVisible)(int objectId);
    bool (*SetObjectVisible)(int objectId, bool visible);
    void* (*GetUiComponent)(int objectId, int type);
    bool (*UiWasClicked)(int objectId);
    bool (*UiIsDragging)(int objectId);
    // Mesh Renderer face ownership at runtime. Renderer indices follow the
    // object's Mesh Renderer order; polygon indices follow the Mesh polygons.
    // SetFaceRenderers validates the whole batch before changing anything.
    int (*GetMeshRendererCount)(int objectId);
    int (*GetFaceRenderer)(int objectId, int polygonIndex);
    bool (*SetFaceRenderer)(int objectId, int polygonIndex, int rendererIndex);
    bool (*SetFaceRenderers)(int objectId, const int* polygonIndices, int count,
                             int rendererIndex);
    // Appended ABI: named action clip playback. PlayAction starts the clip on
    // objectId (and every descendant when recursive is true); StopAction
    // stops playbacks started on objectId; HasAction reports whether a clip
    // with that name exists.
    bool (*PlayAction)(int objectId, const char* actionName, bool loop, bool recursive);
    bool (*StopAction)(int objectId);
    bool (*IsActionPlaying)(int objectId);
    bool (*HasAction)(const char* actionName);
    void (*StopAllActions)();
    // Collection playback: starts the clip on every object of collectionId
    // (including nested collections and each object's descendants). Both
    // return false for an invalid collection or unknown clip.
    bool (*PlayActionCollection)(int collectionId, const char* actionName, bool loop);
    bool (*StopActionCollection)(int collectionId);
    // Built-in physics component handles (12 = Collider, 13 = Rigidbody) and
    // the rigid body force / teleport API. Appended; existing members keep
    // their positions.
    void* (*GetPhysicsComponent)(int objectId, int type);
    const PhysicsApi* physicsApi;
    // Appended ABI: the scene camera used to render the running player. The
    // object must exist and own a Camera component.
    bool (*SetViewportCamera)(int objectId);
    int (*GetViewportCamera)();
};
inline const GameObjectApi* g_gameObjectApi = nullptr;
} // namespace Detail

struct Time {
    static float GetDeltaTime() { return Detail::g_deltaTime; }
    static float DeltaTime() { return Detail::g_deltaTime; }
    static float GetFPS() { return Detail::g_fps; }
    static float FPS() { return Detail::g_fps; }
    // Static data members so `IE::Time::deltaTime` and `IE::Time::fps` work as values.
    inline static float deltaTime = 0.0f;
    inline static float fps = 0.0f;
    // FixedUpdate interval (seconds, default 0.02 - editable in project
    // settings) and the accumulated fixed-step time since the run started.
    inline static float fixedDeltaTime = 0.02f;
    inline static float fixedTime = 0.0f;
    static float GetFixedInterval() { return Detail::g_fixedInterval; }
    static float GetFixedDeltaTime() { return Detail::g_fixedInterval; }
    static float FixedDeltaTime() { return Detail::g_fixedInterval; }
    static float GetFixedTime() { return Detail::g_fixedTime; }
    // Changes the FixedUpdate interval immediately; the value is clamped by
    // the host to [0.001, 10] seconds. Returns false for non-positive values
    // or when no runtime host is installed.
    static bool SetFixedInterval(float seconds) {
        if (Detail::g_setFixedInterval == nullptr || !std::isfinite(seconds) ||
            !(seconds > 0.0f)) {
            return false;
        }
        return Detail::g_setFixedInterval(seconds);
    }
    static bool SetFixedDeltaTime(float seconds) { return SetFixedInterval(seconds); }
    static bool SetFixedTimestep(float seconds) { return SetFixedInterval(seconds); }
};

struct Input {
    static bool GetKey(KeyCode key) {
        return Detail::g_getKey != nullptr &&
               Detail::g_getKey(static_cast<int>(key));
    }
    static bool GetKeyDown(KeyCode key) {
        static bool previous[512] = {};
        const int code = static_cast<int>(key);
        if (code < 0 || code >= 512) {
            return false;
        }
        const bool down = GetKey(key);
        const bool pressed = down && !previous[code];
        previous[code] = down;
        return pressed;
    }
    // Mouse cursor position in run-window content coordinates: top-left is
    // (0, 0), x grows right and y grows down. TryGetMousePosition leaves
    // `position` untouched when no runtime host callback is installed.
    static bool TryGetMousePosition(Vector2& position) {
        if (Detail::g_getMousePosition == nullptr) {
            return false;
        }
        float x = 0.0f;
        float y = 0.0f;
        if (!Detail::g_getMousePosition(&x, &y) || !std::isfinite(x) ||
            !std::isfinite(y)) {
            return false;
        }
        position = Vector2{x, y};
        return true;
    }
    static Vector2 GetMousePosition() {
        Vector2 position{};
        (void)TryGetMousePosition(position);
        return position;
    }
    // Returns true when the request was accepted by the runtime host. The
    // headless player keeps a virtual cursor; a visible player moves the OS
    // cursor inside its window (which may be outside the client area).
    static bool SetMousePosition(float x, float y) {
        if (Detail::g_setMousePosition == nullptr || !std::isfinite(x) ||
            !std::isfinite(y)) {
            return false;
        }
        return Detail::g_setMousePosition(x, y);
    }
    static bool SetMousePosition(const Vector2& position) {
        return SetMousePosition(position.x, position.y);
    }
    // True while the mouse button is held.
    static bool GetMouseButton(MouseButton button) {
        return Detail::g_getMouseButton != nullptr &&
               Detail::g_getMouseButton(static_cast<int>(button));
    }
    // True only on the first tick after the button was pressed.
    static bool GetMouseButtonDown(MouseButton button) {
        return Detail::g_getMouseButtonDown != nullptr &&
               Detail::g_getMouseButtonDown(static_cast<int>(button));
    }
    // True only on the first tick after the button was released.
    static bool GetMouseButtonUp(MouseButton button) {
        return Detail::g_getMouseButtonUp != nullptr &&
               Detail::g_getMouseButtonUp(static_cast<int>(button));
    }
};

// Audio playback from a running script. Relative paths are resolved against
// the project root. Only one sound is active at a time: starting another sound
// stops the previous one. `Play` accepts WAV / MP3 / WMA / MIDI files and
// returns false for invalid paths or unsupported files.
struct Audio {
    // Starts a sound. `loop` repeats until Stop; `volume` is clamped to [0, 1].
    static bool Play(const std::string& path, bool loop = false, float volume = 1.0f) {
        if (Detail::g_audioApi == nullptr || Detail::g_audioApi->Play == nullptr) {
            return false;
        }
        return Detail::g_audioApi->Play(path.c_str(), loop, volume);
    }
    // Convenience overload for a one-shot sound at a given volume.
    static bool Play(const std::string& path, float volume) {
        return Play(path, false, volume);
    }
    static bool PlayOneShot(const std::string& path, float volume = 1.0f) {
        return Play(path, false, volume);
    }
    static bool PlaySound(const std::string& path, bool loop = false,
                          float volume = 1.0f) {
        return Play(path, loop, volume);
    }
    // Stops and unloads the active sound.
    static void Stop() {
        if (Detail::g_audioApi != nullptr && Detail::g_audioApi->Stop != nullptr) {
            Detail::g_audioApi->Stop();
        }
    }
    static void StopAll() { Stop(); }
    static bool Pause() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->Pause != nullptr &&
               Detail::g_audioApi->Pause();
    }
    static bool Resume() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->Resume != nullptr &&
               Detail::g_audioApi->Resume();
    }
    // True while a sound is advancing (paused sounds are not playing).
    static bool IsPlaying() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->IsPlaying != nullptr &&
               Detail::g_audioApi->IsPlaying();
    }
    static bool IsPaused() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->IsPaused != nullptr &&
               Detail::g_audioApi->IsPaused();
    }
    // Returns true when accepted; finite values are clamped to [0, 1].
    static bool SetVolume(float volume) {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->SetVolume != nullptr &&
               Detail::g_audioApi->SetVolume(volume);
    }
    static float GetVolume() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->GetVolume != nullptr
                   ? Detail::g_audioApi->GetVolume()
                   : 0.0f;
    }
    static bool SetMasterVolume(float volume) { return SetVolume(volume); }
    static float GetMasterVolume() { return GetVolume(); }
    // Length of the active sound in seconds (0 when unknown / stopped).
    static float GetDuration() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->GetDuration != nullptr
                   ? Detail::g_audioApi->GetDuration()
                   : 0.0f;
    }
    // Current playback position in seconds.
    static float GetPosition() {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->GetPosition != nullptr
                   ? Detail::g_audioApi->GetPosition()
                   : 0.0f;
    }
    // Seeks within the active sound (clamped to its duration).
    static bool SetPosition(float seconds) {
        return Detail::g_audioApi != nullptr && Detail::g_audioApi->SetPosition != nullptr &&
               Detail::g_audioApi->SetPosition(seconds);
    }
    static bool Seek(float seconds) { return SetPosition(seconds); }
};

// Lifecycle control for the running game process. Unlike closing the editor
// window, Quit ends the play session: the current script tick finishes, the
// runtime tears down normally (Destroy callbacks and audio cleanup still run),
// and the player exits with its normal success code.
struct Application {
    static bool Quit() {
        return Detail::g_windowApi != nullptr &&
               Detail::g_windowApi->RequestClose != nullptr &&
               Detail::g_windowApi->RequestClose();
    }
    static bool RequestQuit() { return Quit(); }
    static bool Exit() { return Quit(); }
};

// Query and modify the running game window. Width / height / position are
// screen coordinates (not framebuffer pixels). Title bar visibility is the
// decorated state; the title text is controlled separately by GetTitle /
// SetTitle. Fullscreen switches to the primary monitor and restores the last
// windowed position and size when switched back.
struct Window {
    static bool TryGetSize(int& width, int& height) {
        if (Detail::g_windowApi == nullptr || Detail::g_windowApi->GetSize == nullptr) {
            return false;
        }
        int w = 0;
        int h = 0;
        if (!Detail::g_windowApi->GetSize(&w, &h) || w <= 0 || h <= 0) {
            return false;
        }
        width = w;
        height = h;
        return true;
    }
    static int GetWidth() {
        int width = 0;
        int height = 0;
        return TryGetSize(width, height) ? width : 0;
    }
    static int GetHeight() {
        int width = 0;
        int height = 0;
        return TryGetSize(width, height) ? height : 0;
    }
    static Vector2 GetSize() {
        int width = 0;
        int height = 0;
        return TryGetSize(width, height)
                   ? Vector2{static_cast<float>(width), static_cast<float>(height)}
                   : Vector2{};
    }
    static bool TryGetPosition(int& x, int& y) {
        if (Detail::g_windowApi == nullptr || Detail::g_windowApi->GetPosition == nullptr) {
            return false;
        }
        int px = 0;
        int py = 0;
        if (!Detail::g_windowApi->GetPosition(&px, &py)) {
            return false;
        }
        x = px;
        y = py;
        return true;
    }
    static Vector2 GetPosition() {
        int x = 0;
        int y = 0;
        return TryGetPosition(x, y)
                   ? Vector2{static_cast<float>(x), static_cast<float>(y)}
                   : Vector2{};
    }
    // Resize the window (width and height must be positive).
    static bool SetSize(int width, int height) {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->SetSize != nullptr &&
               width > 0 && height > 0 && Detail::g_windowApi->SetSize(width, height);
    }
    static bool SetSize(const Vector2& size) {
        if (!std::isfinite(size.x) || !std::isfinite(size.y)) {
            return false;
        }
        return SetSize(static_cast<int>(std::lround(size.x)),
                       static_cast<int>(std::lround(size.y)));
    }
    // Moves the window's top-left corner in desktop coordinates.
    static bool SetPosition(int x, int y) {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->SetPosition != nullptr &&
               Detail::g_windowApi->SetPosition(x, y);
    }
    static bool SetPosition(const Vector2& position) {
        if (!std::isfinite(position.x) || !std::isfinite(position.y)) {
            return false;
        }
        return SetPosition(static_cast<int>(std::lround(position.x)),
                           static_cast<int>(std::lround(position.y)));
    }
    static std::string GetTitle() {
        if (Detail::g_windowApi == nullptr || Detail::g_windowApi->GetTitle == nullptr) {
            return {};
        }
        const char* title = Detail::g_windowApi->GetTitle();
        return title != nullptr ? std::string(title) : std::string();
    }
    static bool SetTitle(const std::string& title) {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->SetTitle != nullptr &&
               Detail::g_windowApi->SetTitle(title.c_str());
    }
    static bool IsFullscreen() {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->IsFullscreen != nullptr &&
               Detail::g_windowApi->IsFullscreen();
    }
    static bool SetFullscreen(bool fullscreen) {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->SetFullscreen != nullptr &&
               Detail::g_windowApi->SetFullscreen(fullscreen);
    }
    static bool ToggleFullscreen() { return SetFullscreen(!IsFullscreen()); }
    static bool IsWindowed() { return !IsFullscreen(); }
    // True while the native title bar and window frame are shown.
    static bool IsDecorated() {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->IsDecorated != nullptr &&
               Detail::g_windowApi->IsDecorated();
    }
    static bool SetDecorated(bool decorated) {
        return Detail::g_windowApi != nullptr && Detail::g_windowApi->SetDecorated != nullptr &&
               Detail::g_windowApi->SetDecorated(decorated);
    }
    static bool IsTitleBarVisible() { return IsDecorated(); }
    static bool SetTitleBarVisible(bool visible) { return SetDecorated(visible); }
    static bool SetTitlebarVisible(bool visible) { return SetDecorated(visible); }
    static bool ShowTitleBar(bool visible = true) { return SetDecorated(visible); }
    static bool HideTitleBar() { return SetDecorated(false); }
    // Ends the running game cleanly (the same request as IE::Application::Quit).
    static bool Close() { return Application::Quit(); }
    static bool RequestClose() { return Application::Quit(); }
};

// Debug output from a running script. Levels are informational only:
// Error logs an error but does not abort the frame or change the exit code.
struct Debug {
    static void Info(const std::string& message) {
        if (Detail::g_debugLog != nullptr) {
            Detail::g_debugLog(0, message.c_str());
        }
    }
    static void Warn(const std::string& message) {
        if (Detail::g_debugLog != nullptr) {
            Detail::g_debugLog(1, message.c_str());
        }
    }
    static void Error(const std::string& message) {
        if (Detail::g_debugLog != nullptr) {
            Detail::g_debugLog(2, message.c_str());
        }
    }
};

class GameObject;
class PluginComponent;
class Component {
public:
    virtual ~Component() = default;

    // Lifecycle hooks. User components define any subset (normally without
    // `override` in the concise example syntax); these empty defaults make
    // the generated glue's base-class calls valid and dispatch to the user's
    // methods when present.
    virtual void Start() {}
    virtual void Update() {}
    // Called at the project's fixed interval (default 0.02 s), independently
    // of the render frame rate. Physics is stepped right after FixedUpdate.
    virtual void FixedUpdate() {}
    virtual void Destroy() {}

    // Physics callbacks. `other` is the Collider component on the other object
    // (check other->GetObject() / other->IsTrigger()). Collision callbacks fire
    // for non-trigger colliders; trigger callbacks fire when either collider
    // is a trigger. Enter fires once, Stay every fixed step while touching,
    // Exit once when contact ends.
    virtual void OnCollisionEnter(Collider* other) { (void)other; }
    virtual void OnCollisionStay(Collider* other) { (void)other; }
    virtual void OnCollisionExit(Collider* other) { (void)other; }
    virtual void OnTriggerEnter(Collider* other) { (void)other; }
    virtual void OnTriggerStay(Collider* other) { (void)other; }
    virtual void OnTriggerExit(Collider* other) { (void)other; }

    template <typename T>
    T* GetComponent();

    template <typename T>
    std::vector<T*> GetComponents();

    // Look up a component on the same object by its registered name. This is
    // how scripts fetch plugin components, e.g.
    // GetComponent<IE::PluginComponent>("com.example.my_spinner").
    template <typename T>
    T* GetComponent(const std::string& componentId);

    // The scene object this component is attached to. Invalid outside a
    // running player / before the component has been attached.
    GameObject GetGameObject() const;

    Transform* transform_ = nullptr;
};

template <>
inline Transform* Component::GetComponent<Transform>() {
    return transform_;
}

template <>
inline std::vector<Transform*> Component::GetComponents<Transform>() {
    std::vector<Transform*> result;
    if (transform_ != nullptr) {
        result.push_back(transform_);
    }
    return result;
}

template <>
inline Component* Component::GetComponent<Component>() {
    return this;
}

template <>
inline std::vector<Component*> Component::GetComponents<Component>() {
    std::vector<Component*> result;
    if (Detail::g_findComponents == nullptr) {
        return result;
    }
    const int count = Detail::g_findComponents(this, nullptr, nullptr, 0);
    if (count <= 0) {
        return result;
    }
    result.resize(static_cast<size_t>(count));
    const int filled = Detail::g_findComponents(this, nullptr, result.data(), count);
    if (filled < count) {
        result.resize(static_cast<size_t>(filled > 0 ? filled : 0));
    }
    return result;
}

template <typename T>
inline T* Component::GetComponent() {
    if (Detail::g_findComponent == nullptr) {
        return nullptr;
    }
    return static_cast<T*>(
        Detail::g_findComponent(this, Detail::ComponentTypeName<T>::Get()));
}

// Returns every component of type T attached to the same object as this
// component (including this one when it is a T). An object may have several
// instances of the same script class; GetComponent<T> then returns one
// unspecified instance while GetComponents<T> returns all of them.
template <typename T>
inline T* Component::GetComponent(const std::string& componentId) {
    if (Detail::g_findComponent == nullptr) {
        return nullptr;
    }
    return static_cast<T*>(Detail::g_findComponent(this, componentId.c_str()));
}

template <typename T>
inline std::vector<T*> Component::GetComponents() {
    std::vector<T*> result;
    if (Detail::g_findComponents == nullptr) {
        return result;
    }
    const char* typeName = Detail::ComponentTypeName<T>::Get();
    const int count = Detail::g_findComponents(this, typeName, nullptr, 0);
    if (count <= 0) {
        return result;
    }
    std::vector<Component*> found(static_cast<size_t>(count));
    const int filled =
        Detail::g_findComponents(this, typeName, found.data(), count);
    const int n = filled < count ? (filled > 0 ? filled : 0) : count;
    result.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        result.push_back(static_cast<T*>(found[static_cast<size_t>(i)]));
    }
    return result;
}

// ---------------------------------------------------------------------------
// Multiplayer / networking
// ---------------------------------------------------------------------------

namespace Detail {

// Serializes RPC arguments and NetworkVariable values into a compact binary
// blob shared by the host and the generated glue. All arithmetic types,
// bool, IE::Vector2/3/4, std::string and string literals are supported.
class ByteWriter {
public:
    template <typename T>
    void Write(const T& value) {
        using D = std::decay_t<T>;
        if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, const char*> ||
                      std::is_same_v<D, char*>) {
            const char* text = value;
            const std::uint32_t length =
                static_cast<std::uint32_t>(text != nullptr ? std::strlen(text) : 0);
            WriteRaw(&length, sizeof(length));
            if (length > 0) {
                data_.append(text, length);
            }
        } else if constexpr (std::is_same_v<D, Vector2>) {
            Write(value.x);
            Write(value.y);
        } else if constexpr (std::is_same_v<D, Vector3>) {
            Write(value.x);
            Write(value.y);
            Write(value.z);
        } else if constexpr (std::is_same_v<D, Vector4>) {
            Write(value.x);
            Write(value.y);
            Write(value.z);
            Write(value.w);
        } else if constexpr (std::is_same_v<D, bool>) {
            const std::uint8_t byte = value ? 1 : 0;
            WriteRaw(&byte, 1);
        } else if constexpr (std::is_arithmetic_v<D>) {
            WriteRaw(&value, sizeof(value));
        }
    }

    const char* Data() const { return data_.data(); }
    std::size_t Size() const { return data_.size(); }
    std::string Take() { return std::move(data_); }
    void Clear() { data_.clear(); }

private:
    void WriteRaw(const void* bytes, std::size_t size) {
        if (size > 0) {
            data_.append(static_cast<const char*>(bytes), size);
        }
    }
    std::string data_;
};

class ByteReader {
public:
    ByteReader() = default;
    ByteReader(const char* data, std::size_t size) : data_(data), size_(size) {}

    template <typename T>
    T Read() {
        using D = std::decay_t<T>;
        if constexpr (std::is_same_v<D, std::string>) {
            std::uint32_t length = 0;
            if (!ReadRaw(&length, sizeof(length)) || length > 16u * 1024u * 1024u ||
                offset_ + length > size_) {
                ok_ = false;
                return {};
            }
            std::string result(data_ + offset_, length);
            offset_ += length;
            return result;
        } else if constexpr (std::is_same_v<D, Vector2>) {
            Vector2 result;
            result.x = Read<float>();
            result.y = Read<float>();
            return result;
        } else if constexpr (std::is_same_v<D, Vector3>) {
            Vector3 result;
            result.x = Read<float>();
            result.y = Read<float>();
            result.z = Read<float>();
            return result;
        } else if constexpr (std::is_same_v<D, Vector4>) {
            Vector4 result;
            result.x = Read<float>();
            result.y = Read<float>();
            result.z = Read<float>();
            result.w = Read<float>();
            return result;
        } else if constexpr (std::is_same_v<D, bool>) {
            std::uint8_t byte = 0;
            if (!ReadRaw(&byte, 1)) {
                ok_ = false;
                return false;
            }
            return byte != 0;
        } else if constexpr (std::is_arithmetic_v<D>) {
            D result{};
            if (!ReadRaw(&result, sizeof(result))) {
                ok_ = false;
                return D{};
            }
            return result;
        } else {
            return {};
        }
    }

    bool Ok() const { return ok_; }
    bool HasMore() const { return offset_ < size_; }

private:
    bool ReadRaw(void* out, std::size_t size) {
        if (!ok_ || offset_ + size > size_) {
            ok_ = false;
            return false;
        }
        if (size > 0) {
            std::memcpy(out, data_ + offset_, size);
        }
        offset_ += size;
        return true;
    }

    const char* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t offset_ = 0;
    bool ok_ = true;
};

struct RpcWriter {
    ByteWriter writer;

    void Add() {}
    template <typename T, typename... Rest>
    void Add(const T& value, const Rest&... rest) {
        writer.Write(value);
        Add(rest...);
    }
};

using RpcReader = ByteReader;

inline bool RpcNameEquals(const char* a, const char* b) {
    return a != nullptr && b != nullptr && std::strcmp(a, b) == 0;
}

} // namespace Detail

// A replicated component parameter. Assigning to Value on the server and
// calling SetValue are both observed by the host at the next network tick;
// remote changes overwrite Value and invoke registered listeners.
template <typename T>
class NetworkVariable {
public:
    T Value{};

    NetworkVariable() = default;
    NetworkVariable(const T& initial) : Value(initial) {}
    NetworkVariable(T&& initial) : Value(std::move(initial)) {}

    T& ValueRef() { return Value; }
    const T& ValueRef() const { return Value; }

    void SetValue(const T& value) {
        Value = value;
        InvokeCallbacks();
    }
    void SetValue(T&& value) {
        Value = std::move(value);
        InvokeCallbacks();
    }

    void AddListener(const std::function<void(const T&)>& callback) {
        if (callback) {
            callbacks_.push_back(callback);
        }
    }
    void OnValueChanged(const std::function<void(const T&)>& callback) {
        AddListener(callback);
    }
    void ClearListeners() { callbacks_.clear(); }

    void InvokeCallbacks() {
        for (const auto& callback : callbacks_) {
            if (callback) {
                callback(Value);
            }
        }
    }

private:
    std::vector<std::function<void(const T&)>> callbacks_;
};

enum class NetworkRole : int {
    None = 0,
    Server = 1,
    Client = 2,
    Host = 3,
};

namespace Detail {

// Host services backing IE::NetworkManager. Append-only within the script ABI.
struct NetworkApi {
    int (*GetComponentObjectId)(Component* component);
    bool (*StartServer)(int port, int maxConnections);
    bool (*StartHost)(int port, int maxConnections);
    bool (*StartClient)(const char* address, int port);
    void (*Shutdown)();
    int (*GetRole)();
    bool (*IsServer)();
    bool (*IsClient)();
    bool (*IsHost)();
    bool (*IsRunning)();
    bool (*IsConnected)();
    int (*GetLocalClientId)();
    int (*GetPort)();
    const char* (*GetServerAddress)();
    int (*GetTickRate)();
    bool (*SetTickRate)(int tickRate);
    int (*GetConnectionCount)();
    int (*GetConnectionIds)(int* out, int capacity);
    bool (*IsClientConnected)(int clientId);
    void (*DisconnectClient)(int clientId);
    bool (*Spawn)(int objectId, int ownerClientId);
    bool (*Despawn)(int objectId, bool destroyObject);
    bool (*SetOwner)(int objectId, int ownerClientId);
    bool (*RemoveOwnership)(int objectId);
    int (*GetOwner)(int objectId);
    int (*GetNetworkId)(int objectId);
    int (*GetObjectIdFromNetworkId)(int networkId);
    int (*GetLocalPlayerObjectId)();
    bool (*RequestOwnership)(int objectId);
    bool (*SendRpc)(Component* component, const char* method, int mode,
                    int targetClientId, const char* data, int size);
    const char* (*GetLastError)();
};

} // namespace Detail

// A typed value passed to GameObject::SetField / returned by GetField.
// Type codes match the script field ABI: 0 = float, 1 = int, 2 = bool,
// 3 = Vector3, 4 = string, 5 = Vector2, 6 = Vector4, 7 = GameObject (id in
// value[0]).
struct FieldValue {
    int type = 0;
    double value[4] = {0.0, 0.0, 0.0, 0.0};
    std::string text;

    FieldValue() = default;
    FieldValue(float v) : type(0) { value[0] = static_cast<double>(v); }
    FieldValue(double v) : type(0) { value[0] = v; }
    FieldValue(int v) : type(1) { value[0] = static_cast<double>(v); }
    FieldValue(bool v) : type(2) { value[0] = v ? 1.0 : 0.0; }
    FieldValue(const Vector2& v) : type(5) {
        value[0] = v.x;
        value[1] = v.y;
    }
    FieldValue(const Vector3& v) : type(3) {
        value[0] = v.x;
        value[1] = v.y;
        value[2] = v.z;
    }
    FieldValue(const Vector4& v) : type(6) {
        value[0] = v.x;
        value[1] = v.y;
        value[2] = v.z;
        value[3] = v.w;
    }
    FieldValue(const char* v) : type(4), text(v != nullptr ? v : "") {}
    FieldValue(const std::string& v) : type(4), text(v) {}
};

// One component parameter override, e.g. {"Light", "intensity", 2.0f}.
struct ComponentProp {
    std::string component;
    std::string field;
    FieldValue value;

    ComponentProp() = default;
    ComponentProp(const std::string& componentName, const std::string& fieldName,
                  const FieldValue& fieldValue)
        : component(componentName), field(fieldName), value(fieldValue) {}
};

// Built-in component types. Codes match SceneComponentType.
enum class BuiltinComponent : int {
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

// A handle to a scene object. The handle only stores the object id, so it
// stays safe to keep when the scene document reallocates its storage; check
// IsValid() before use after deleting objects. Built-in components are edited
// either through the Transform pointer or through named fields
// (SetField("Light", "intensity", 2.0f)); script components expose their
// IE_FIELD parameters through the same field helpers or the typed
// GetComponent<T>() pointer.
class GameObject {
public:
    GameObject() = default;
    explicit GameObject(int objectId) : objectId_(objectId) {}

    int Id() const { return objectId_; }
    bool IsValid() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->IsObject != nullptr && objectId_ >= 0 &&
               api->IsObject(objectId_);
    }
    explicit operator bool() const { return IsValid(); }
    // Makes this object (which must own a Camera component) the camera used to
    // render the running player.
    bool SetAsViewportCamera() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->SetViewportCamera != nullptr && objectId_ >= 0 &&
               api->SetViewportCamera(objectId_);
    }

    std::string GetName() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetObjectName == nullptr || objectId_ < 0) {
            return {};
        }
        const char* name = api->GetObjectName(objectId_);
        return name != nullptr ? std::string(name) : std::string();
    }
    bool SetName(const std::string& name) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->SetObjectName != nullptr && objectId_ >= 0 &&
               api->SetObjectName(objectId_, name.c_str());
    }

    int GetParentId() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetObjectParent == nullptr || objectId_ < 0) {
            return -1;
        }
        return api->GetObjectParent(objectId_);
    }
    GameObject GetParent() const { return GameObject(GetParentId()); }
    bool SetParentId(int parentId, bool keepWorldTransform = true) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->SetObjectParent != nullptr && objectId_ >= 0 &&
               api->SetObjectParent(objectId_, parentId, keepWorldTransform);
    }
    bool SetParent(const GameObject& parent, bool keepWorldTransform = true) const {
        return SetParentId(parent.Id(), keepWorldTransform);
    }
    bool ClearParent(bool keepWorldTransform = true) const {
        return SetParentId(-1, keepWorldTransform);
    }

    int GetCollectionId() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetObjectCollection == nullptr || objectId_ < 0) {
            return -1;
        }
        return api->GetObjectCollection(objectId_);
    }
    bool SetCollection(int collectionId) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->SetObjectCollection != nullptr && objectId_ >= 0 &&
               api->SetObjectCollection(objectId_, collectionId);
    }
    bool Delete() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->DeleteObject != nullptr && objectId_ >= 0 &&
               api->DeleteObject(objectId_);
    }

    // Editable engine transform; nullptr when the object is invalid.
    Transform* GetTransform() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetTransform == nullptr || objectId_ < 0) {
            return nullptr;
        }
        return api->GetTransform(objectId_);
    }

    // Object-level visibility. Hidden objects keep running their scripts and
    // data but are skipped by viewport / player rendering and picking.
    bool IsVisible() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetObjectVisible == nullptr || objectId_ < 0) {
            return false;
        }
        return api->GetObjectVisible(objectId_);
    }
    bool SetVisible(bool visible) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->SetObjectVisible != nullptr && objectId_ >= 0 &&
               api->SetObjectVisible(objectId_, visible);
    }
    bool Show() const { return SetVisible(true); }
    bool Hide() const { return SetVisible(false); }

    // Action clip playback. PlayAction looks up the named clip in the current
    // scene and starts sampling it on this object and every descendant. A
    // previous playback started on this object is replaced. With loop ==
    // false the playback stops after reaching the clip's end frame. When
    // recursive is false only this object is driven; the default true also
    // drives every child object at any depth. Returns false when the object
    // is invalid or the clip does not exist.
    bool PlayAction(const std::string& actionName, bool loop = true,
                    bool recursive = true) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->PlayAction == nullptr || objectId_ < 0 ||
            actionName.empty()) {
            return false;
        }
        return api->PlayAction(objectId_, actionName.c_str(), loop, recursive);
    }
    // Stops the playback started on this object. Returns true when one was
    // active. Descendants driven by a playback started on an ancestor keep
    // running.
    bool StopAction() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->StopAction == nullptr || objectId_ < 0) {
            return false;
        }
        return api->StopAction(objectId_);
    }
    // True while a playback started on this object is running.
    bool IsActionPlaying() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->IsActionPlaying == nullptr || objectId_ < 0) {
            return false;
        }
        return api->IsActionPlaying(objectId_);
    }

    // Mesh Renderer face ownership. A renderer index is the position in the
    // object's Mesh Renderer list; a face index is a polygon in its Mesh.
    // The first renderer owns every face that is not explicitly assigned to a
    // later renderer. Assigning a face to a renderer moves it there.
    int GetMeshRendererCount() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetMeshRendererCount == nullptr || objectId_ < 0) {
            return 0;
        }
        return api->GetMeshRendererCount(objectId_);
    }
    // Effective renderer for one polygon, or -1 for an invalid object/face or
    // an object without Mesh Renderers.
    int GetFaceRenderer(int polygonIndex) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetFaceRenderer == nullptr || objectId_ < 0 ||
            polygonIndex < 0) {
            return -1;
        }
        return api->GetFaceRenderer(objectId_, polygonIndex);
    }
    bool SetFaceRenderer(int polygonIndex, int rendererIndex) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->SetFaceRenderer == nullptr || objectId_ < 0 ||
            polygonIndex < 0 || rendererIndex < 0) {
            return false;
        }
        return api->SetFaceRenderer(objectId_, polygonIndex, rendererIndex);
    }
    // Assigns several polygons in one call. Returns false without changing
    // ownership when any polygon or the renderer index is invalid.
    bool SetFaceRenderers(const std::vector<int>& polygonIndices,
                          int rendererIndex) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->SetFaceRenderers == nullptr || objectId_ < 0 ||
            rendererIndex < 0) {
            return false;
        }
        if (polygonIndices.empty()) {
            return true;
        }
        std::vector<int> indices = polygonIndices;
        return api->SetFaceRenderers(objectId_, indices.data(),
                                     static_cast<int>(indices.size()), rendererIndex);
    }

    bool HasComponent(BuiltinComponent type) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->HasBuiltinComponent != nullptr && objectId_ >= 0 &&
               api->HasBuiltinComponent(objectId_, static_cast<int>(type));
    }
    bool AddComponent(BuiltinComponent type) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->AddBuiltinComponent != nullptr && objectId_ >= 0 &&
               api->AddBuiltinComponent(objectId_, static_cast<int>(type));
    }
    bool RemoveComponent(BuiltinComponent type) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->RemoveBuiltinComponent != nullptr && objectId_ >= 0 &&
               api->RemoveBuiltinComponent(objectId_, static_cast<int>(type));
    }

    template <typename T>
    T* GetComponent() const;
    template <typename T>
    std::vector<T*> GetComponents() const;
    // Component lookup by registered name (script class name or plugin
    // component id). Useful for plugin components:
    //   IE::PluginComponent* spinner = obj.GetComponent<IE::PluginComponent>("com.example.spinner");
    template <typename T>
    T* GetComponent(const std::string& componentId) const;
    PluginComponent* GetPluginComponent(const std::string& componentId) const;

    // Script component lookup by class name (the name after `class`).
    Component* GetComponentByName(const std::string& className) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->FindScriptComponent == nullptr || objectId_ < 0) {
            return nullptr;
        }
        return api->FindScriptComponent(objectId_, className.c_str());
    }
    // Adds a script component whose class comes from the project's script
    // library. Returns nullptr when no such class exists.
    Component* AddComponent(const std::string& className) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->AddScriptComponent == nullptr || objectId_ < 0) {
            return nullptr;
        }
        return api->AddScriptComponent(objectId_, className.c_str());
    }
    Component* AddComponentByName(const std::string& className) const {
        return AddComponent(className);
    }
    bool RemoveComponent(Component* component) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->RemoveScriptComponent == nullptr || component == nullptr) {
            return false;
        }
        return api->RemoveScriptComponent(component);
    }

    // Named field access. `component` is a built-in component name
    // ("Transform", "Mesh", "MeshRenderer", "Light", "Camera") or a script
    // class name; `field` is the member name (e.g. "position", "intensity",
    // "speed", "materialFile").
    int GetFieldType(const std::string& component, const std::string& field) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || api->GetFieldType == nullptr || objectId_ < 0) {
            return -1;
        }
        return api->GetFieldType(objectId_, component.c_str(), field.c_str());
    }
    bool GetField(const std::string& component, const std::string& field,
                  FieldValue& out) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || objectId_ < 0) {
            return false;
        }
        const int type = api->GetFieldType != nullptr
                             ? api->GetFieldType(objectId_, component.c_str(), field.c_str())
                             : -1;
        if (type < 0) {
            return false;
        }
        out = FieldValue{};
        out.type = type;
        if (type == 4) {
            if (api->GetFieldString == nullptr) {
                return false;
            }
            const char* text = api->GetFieldString(objectId_, component.c_str(), field.c_str());
            out.text = text != nullptr ? text : "";
            return true;
        }
        if (api->GetFieldValue == nullptr) {
            return false;
        }
        return api->GetFieldValue(objectId_, component.c_str(), field.c_str(), out.value);
    }
    bool GetField(const std::string& component, const std::string& field,
                  double& out) const {
        FieldValue value;
        if (!GetField(component, field, value)) {
            return false;
        }
        out = value.value[0];
        return true;
    }
    bool SetField(const std::string& component, const std::string& field,
                  const FieldValue& value) const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        if (api == nullptr || objectId_ < 0) {
            return false;
        }
        if (value.type == 4) {
            return api->SetFieldString != nullptr &&
                   api->SetFieldString(objectId_, component.c_str(), field.c_str(),
                                       value.text.c_str());
        }
        return api->SetFieldValue != nullptr &&
               api->SetFieldValue(objectId_, component.c_str(), field.c_str(), value.value);
    }
    bool SetFloat(const std::string& component, const std::string& field, float value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetInt(const std::string& component, const std::string& field, int value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetBool(const std::string& component, const std::string& field, bool value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetVector2(const std::string& component, const std::string& field,
                    const Vector2& value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetVector3(const std::string& component, const std::string& field,
                    const Vector3& value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetVector4(const std::string& component, const std::string& field,
                    const Vector4& value) const {
        return SetField(component, field, FieldValue(value));
    }
    bool SetString(const std::string& component, const std::string& field,
                   const std::string& value) const {
        return SetField(component, field, FieldValue(value));
    }
    float GetFloat(const std::string& component, const std::string& field,
                   float fallback = 0.0f) const {
        FieldValue value;
        return GetField(component, field, value) ? static_cast<float>(value.value[0])
                                                 : fallback;
    }
    int GetInt(const std::string& component, const std::string& field,
               int fallback = 0) const {
        FieldValue value;
        return GetField(component, field, value) ? static_cast<int>(value.value[0])
                                                 : fallback;
    }
    bool GetBool(const std::string& component, const std::string& field,
                 bool fallback = false) const {
        FieldValue value;
        return GetField(component, field, value) ? value.value[0] != 0.0 : fallback;
    }
    Vector2 GetVector2(const std::string& component, const std::string& field,
                       const Vector2& fallback = Vector2::zero) const {
        FieldValue value;
        if (!GetField(component, field, value)) {
            return fallback;
        }
        return Vector2{static_cast<float>(value.value[0]),
                       static_cast<float>(value.value[1])};
    }
    Vector3 GetVector3(const std::string& component, const std::string& field,
                       const Vector3& fallback = Vector3::zero) const {
        FieldValue value;
        if (!GetField(component, field, value)) {
            return fallback;
        }
        return Vector3{static_cast<float>(value.value[0]),
                       static_cast<float>(value.value[1]),
                       static_cast<float>(value.value[2])};
    }
    Vector4 GetVector4(const std::string& component, const std::string& field,
                       const Vector4& fallback = Vector4::zero) const {
        FieldValue value;
        if (!GetField(component, field, value)) {
            return fallback;
        }
        return Vector4{static_cast<float>(value.value[0]),
                       static_cast<float>(value.value[1]),
                       static_cast<float>(value.value[2]),
                       static_cast<float>(value.value[3])};
    }
    std::string GetString(const std::string& component, const std::string& field,
                          const std::string& fallback = {}) const {
        FieldValue value;
        return GetField(component, field, value) ? value.text : fallback;
    }

private:
    int objectId_ = -1;
};

// Runtime handle to a component registered by a native plugin
// (register_component / register_component_ex). All getter/setter methods edit
// the live component parameters; values written by scripts are what the
// plugin callback receives in its fields_json on the next update, and changes
// returned by the plugin callback are visible through the getters immediately.
class PluginComponent : public Component {
public:
    explicit PluginComponent(const char* componentId = "") {
        if (componentId != nullptr) {
            std::strncpy(componentId_, componentId, sizeof(componentId_) - 1);
            componentId_[sizeof(componentId_) - 1] = '\0';
        } else {
            componentId_[0] = '\0';
        }
    }

    // Plugin component ids are at most 64 characters; the fixed char buffer
    // keeps this header class ABI-safe across script DLLs built with different
    // STL debug settings than the engine executable.
    std::string GetComponentId() const { return std::string(componentId_); }
    const char* ComponentId() const { return componentId_; }
    GameObject Object() const { return GetGameObject(); }

    bool HasField(const std::string& field) const {
        return Object().GetFieldType(componentId_, field) >= 0;
    }
    int GetFieldType(const std::string& field) const {
        return Object().GetFieldType(componentId_, field);
    }
    bool GetField(const std::string& field, FieldValue& out) const {
        return Object().GetField(componentId_, field, out);
    }
    bool SetField(const std::string& field, const FieldValue& value) const {
        return Object().SetField(componentId_, field, value);
    }
    float GetFloat(const std::string& field, float fallback = 0.0f) const {
        return Object().GetFloat(componentId_, field, fallback);
    }
    int GetInt(const std::string& field, int fallback = 0) const {
        return Object().GetInt(componentId_, field, fallback);
    }
    bool GetBool(const std::string& field, bool fallback = false) const {
        return Object().GetBool(componentId_, field, fallback);
    }
    Vector2 GetVector2(const std::string& field,
                       const Vector2& fallback = Vector2::zero) const {
        return Object().GetVector2(componentId_, field, fallback);
    }
    Vector3 GetVector3(const std::string& field,
                       const Vector3& fallback = Vector3::zero) const {
        return Object().GetVector3(componentId_, field, fallback);
    }
    Vector4 GetVector4(const std::string& field,
                       const Vector4& fallback = Vector4::zero) const {
        return Object().GetVector4(componentId_, field, fallback);
    }
    std::string GetString(const std::string& field,
                          const std::string& fallback = {}) const {
        return Object().GetString(componentId_, field, fallback);
    }
    bool SetFloat(const std::string& field, float value) const {
        return Object().SetFloat(componentId_, field, value);
    }
    bool SetInt(const std::string& field, int value) const {
        return Object().SetInt(componentId_, field, value);
    }
    bool SetBool(const std::string& field, bool value) const {
        return Object().SetBool(componentId_, field, value);
    }
    bool SetVector2(const std::string& field, const Vector2& value) const {
        return Object().SetVector2(componentId_, field, value);
    }
    bool SetVector3(const std::string& field, const Vector3& value) const {
        return Object().SetVector3(componentId_, field, value);
    }
    bool SetVector4(const std::string& field, const Vector4& value) const {
        return Object().SetVector4(componentId_, field, value);
    }
    bool SetString(const std::string& field, const std::string& value) const {
        return Object().SetString(componentId_, field, value);
    }

private:
    char componentId_[65] = {};
};

// Global entry points for authoritative client/server networking. StartServer
// / StartHost / StartClient select the role of the running player; a packaged
// dedicated server starts itself automatically. All queries are safe when
// networking is not running (they return false / empty values).
class NetworkManager {
public:
    static bool StartServer(int port = 7777, int maxConnections = 16) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->StartServer != nullptr &&
               api->StartServer(port, maxConnections);
    }
    static bool StartHost(int port = 7777, int maxConnections = 16) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->StartHost != nullptr &&
               api->StartHost(port, maxConnections);
    }
    static bool StartClient(const std::string& address = "127.0.0.1", int port = 7777) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->StartClient != nullptr &&
               api->StartClient(address.c_str(), port);
    }
    static void Shutdown() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        if (api != nullptr && api->Shutdown != nullptr) {
            api->Shutdown();
        }
    }

    static NetworkRole GetRole() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        const int role = api != nullptr && api->GetRole != nullptr ? api->GetRole() : 0;
        if (role == 1) return NetworkRole::Server;
        if (role == 2) return NetworkRole::Client;
        if (role == 3) return NetworkRole::Host;
        return NetworkRole::None;
    }
    static bool IsServer() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsServer != nullptr && api->IsServer();
    }
    static bool IsClient() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsClient != nullptr && api->IsClient();
    }
    static bool IsHost() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsHost != nullptr && api->IsHost();
    }
    static bool IsRunning() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsRunning != nullptr && api->IsRunning();
    }
    static bool IsConnected() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsConnected != nullptr && api->IsConnected();
    }
    static bool IsServerOnly() {
        return IsServer() && !IsClient();
    }

    static int GetLocalClientId() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetLocalClientId != nullptr ? api->GetLocalClientId() : -1;
    }
    static int GetPort() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetPort != nullptr ? api->GetPort() : 0;
    }
    static std::string GetServerAddress() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        const char* address =
            api != nullptr && api->GetServerAddress != nullptr ? api->GetServerAddress() : nullptr;
        return address != nullptr ? std::string(address) : std::string("127.0.0.1");
    }
    static int GetTickRate() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetTickRate != nullptr ? api->GetTickRate() : 20;
    }
    static bool SetTickRate(int tickRate) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->SetTickRate != nullptr && api->SetTickRate(tickRate);
    }
    static int GetConnectedClientCount() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetConnectionCount != nullptr
                   ? api->GetConnectionCount()
                   : 0;
    }
    static std::vector<int> GetConnectedClients() {
        std::vector<int> result;
        const Detail::NetworkApi* api = Detail::g_networkApi;
        if (api == nullptr || api->GetConnectionCount == nullptr ||
            api->GetConnectionIds == nullptr) {
            return result;
        }
        const int count = api->GetConnectionCount();
        if (count <= 0) {
            return result;
        }
        result.resize(static_cast<std::size_t>(count));
        const int filled = api->GetConnectionIds(result.data(), count);
        if (filled < count) {
            result.resize(static_cast<std::size_t>(filled > 0 ? filled : 0));
        }
        return result;
    }
    static bool IsClientConnected(int clientId) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->IsClientConnected != nullptr &&
               api->IsClientConnected(clientId);
    }
    static void DisconnectClient(int clientId) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        if (api != nullptr && api->DisconnectClient != nullptr) {
            api->DisconnectClient(clientId);
        }
    }

    static bool Spawn(const GameObject& object, int ownerClientId = 0) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->Spawn != nullptr && object.IsValid() &&
               api->Spawn(object.Id(), ownerClientId);
    }
    static bool Despawn(const GameObject& object, bool destroyObject = true) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->Despawn != nullptr && object.IsValid() &&
               api->Despawn(object.Id(), destroyObject);
    }
    static bool SetOwner(const GameObject& object, int clientId) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->SetOwner != nullptr && object.IsValid() &&
               api->SetOwner(object.Id(), clientId);
    }
    static bool SetOwnerClientId(const GameObject& object, int clientId) {
        return SetOwner(object, clientId);
    }
    static bool RemoveOwnership(const GameObject& object) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->RemoveOwnership != nullptr && object.IsValid() &&
               api->RemoveOwnership(object.Id());
    }
    static int GetOwnerClientId(const GameObject& object) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetOwner != nullptr && object.IsValid()
                   ? api->GetOwner(object.Id())
                   : -1;
    }
    static int GetOwner(const GameObject& object) { return GetOwnerClientId(object); }
    static int GetNetworkId(const GameObject& object) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->GetNetworkId != nullptr && object.IsValid()
                   ? api->GetNetworkId(object.Id())
                   : -1;
    }
    static GameObject FindNetworkObject(int networkId) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        const int objectId = api != nullptr && api->GetObjectIdFromNetworkId != nullptr
                                 ? api->GetObjectIdFromNetworkId(networkId)
                                 : -1;
        return GameObject(objectId);
    }
    static GameObject GetLocalPlayer() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        const int objectId = api != nullptr && api->GetLocalPlayerObjectId != nullptr
                                 ? api->GetLocalPlayerObjectId()
                                 : -1;
        return GameObject(objectId);
    }
    static bool RequestOwnership(const GameObject& object) {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        return api != nullptr && api->RequestOwnership != nullptr && object.IsValid() &&
               api->RequestOwnership(object.Id());
    }
    static std::string GetLastError() {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        const char* text =
            api != nullptr && api->GetLastError != nullptr ? api->GetLastError() : nullptr;
        return text != nullptr ? std::string(text) : std::string();
    }
};

inline GameObject Component::GetGameObject() const {
    const Detail::NetworkApi* api = Detail::g_networkApi;
    const int objectId = api != nullptr && api->GetComponentObjectId != nullptr
                             ? api->GetComponentObjectId(const_cast<Component*>(this))
                             : -1;
    return GameObject(objectId);
}

// Base class for replicated script components. Attach it to a scene object
// (which spawns automatically when networking starts) or to a runtime-created
// object and call IE::NetworkManager::Spawn on the server. Override the
// lifecycle hooks you need; call ServerRpc / ClientRpc / TargetRpc to invoke
// methods marked with IE_SERVER_RPC / IE_CLIENT_RPC / IE_TARGET_RPC.
class NetworkBehaviour : public Component {
public:
    // Transform replication flags. They can be changed in Start or in the
    // inspector through IE_FIELD (they are ordinary public fields).
    IE_FIELD bool syncPosition = true;
    IE_FIELD bool syncRotation = true;
    IE_FIELD bool syncScale = true;
    // Server RPCs are rejected unless the sending client owns this object.
    IE_FIELD bool requireOwnershipForServerRpc = true;

    virtual void OnStartServer() {}
    virtual void OnStartClient() {}
    virtual void OnStopServer() {}
    virtual void OnStopClient() {}
    virtual void OnNetworkSpawn() {}
    virtual void OnNetworkDespawn() {}
    virtual void OnOwnershipChanged(int previousOwner, int newOwner) {
        (void)previousOwner;
        (void)newOwner;
    }
    virtual void OnNetworkVariableChanged(const char* variableName) {
        (void)variableName;
    }
    virtual void OnServerStarted() {}
    virtual void OnServerStopped() {}
    virtual void OnClientConnected(int clientId) { (void)clientId; }
    virtual void OnClientDisconnected(int clientId) { (void)clientId; }
    virtual void OnConnectedToServer() {}
    virtual void OnDisconnectedFromServer() {}
    virtual void OnNetworkError(const char* message) { (void)message; }
    virtual void OnNetworkTick(float deltaTime) { (void)deltaTime; }

    GameObject GetObject() const { return GetGameObject(); }
    int GetNetworkId() const { return NetworkManager::GetNetworkId(GetGameObject()); }
    int NetworkId() const { return GetNetworkId(); }
    bool IsSpawned() const { return GetNetworkId() >= 0; }
    int OwnerClientId() const { return NetworkManager::GetOwnerClientId(GetGameObject()); }
    int GetOwnerClientId() const { return OwnerClientId(); }
    bool IsServer() const { return NetworkManager::IsServer(); }
    bool IsClient() const { return NetworkManager::IsClient(); }
    bool IsHost() const { return NetworkManager::IsHost(); }
    bool IsOwnedByServer() const { return IsSpawned() && OwnerClientId() == 0; }
    bool IsOwner() const {
        if (!IsSpawned()) {
            return false;
        }
        const int owner = OwnerClientId();
        if (owner < 0) {
            return false;
        }
        if (IsServer() && owner == 0) {
            return true;
        }
        return IsClient() && owner == NetworkManager::GetLocalClientId();
    }
    bool HasAuthority() const { return IsServer() || IsOwner(); }
    bool IsLocalPlayer() const {
        return IsClient() && IsSpawned() && OwnerClientId() == NetworkManager::GetLocalClientId();
    }
    bool IsMine() const { return IsOwner(); }
    bool IsNetworkOwned() const { return IsSpawned(); }

    bool SetOwner(int clientId) { return NetworkManager::SetOwner(GetGameObject(), clientId); }
    bool RemoveOwnership() { return NetworkManager::RemoveOwnership(GetGameObject()); }
    bool RequestOwnership() { return NetworkManager::RequestOwnership(GetGameObject()); }

    // RPC targets: 0 = server, 1 = all clients, 2 = one client.
    template <typename... Args>
    bool ServerRpc(const char* method, const Args&... args) const {
        return SendRpcInternal(0, 0, method, args...);
    }
    template <typename... Args>
    bool ServerRpc(const std::string& method, const Args&... args) const {
        return SendRpcInternal(0, 0, method.c_str(), args...);
    }
    template <typename... Args>
    bool ClientRpc(const char* method, const Args&... args) const {
        return SendRpcInternal(1, -1, method, args...);
    }
    template <typename... Args>
    bool ClientRpc(const std::string& method, const Args&... args) const {
        return SendRpcInternal(1, -1, method.c_str(), args...);
    }
    template <typename... Args>
    bool TargetRpc(int targetClientId, const char* method, const Args&... args) const {
        return SendRpcInternal(2, targetClientId, method, args...);
    }
    template <typename... Args>
    bool TargetRpc(int targetClientId, const std::string& method, const Args&... args) const {
        return SendRpcInternal(2, targetClientId, method.c_str(), args...);
    }
    template <typename... Args>
    bool TargetClientRpc(int targetClientId, const char* method, const Args&... args) const {
        return TargetRpc(targetClientId, method, args...);
    }
    template <typename... Args>
    bool OwnerRpc(const char* method, const Args&... args) const {
        return TargetRpc(OwnerClientId(), method, args...);
    }
    template <typename... Args>
    bool TargetOwnerRpc(const char* method, const Args&... args) const {
        return OwnerRpc(method, args...);
    }

private:
    template <typename... Args>
    bool SendRpcInternal(int mode, int targetClientId, const char* method,
                         const Args&... args) const {
        const Detail::NetworkApi* api = Detail::g_networkApi;
        if (api == nullptr || api->SendRpc == nullptr || method == nullptr) {
            return false;
        }
        Detail::RpcWriter writer;
        writer.Add(args...);
        return api->SendRpc(const_cast<NetworkBehaviour*>(this), method, mode, targetClientId,
                            writer.writer.Data(), static_cast<int>(writer.writer.Size()));
    }
};

// ---------------------------------------------------------------------------
// Physics components
// ---------------------------------------------------------------------------

// Collider shape codes match SceneColliderShape: 0 auto (mesh bounds),
// 1 box, 2 capsule. Capsule direction codes: 0 X, 1 Y, 2 Z.
enum class ColliderShape : int {
    Auto = 0,
    Box = 1,
    Capsule = 2,
};

enum class CapsuleDirection : int {
    X = 0,
    Y = 1,
    Z = 2,
};

// UnityEngine.ForceMode-compatible force modes.
enum class ForceMode : int {
    Force = 0,
    Impulse = 1,
    Acceleration = 2,
    VelocityChange = 3,
};

// Handle to an object's Collider component. A Collider without a Rigidbody
// (on itself or an ancestor) is a static obstacle; a trigger collider only
// reports OnTriggerEnter / Stay / Exit.
struct Collider {
    int objectId_ = -1;
    Collider() = default;
    explicit Collider(int objectId) : objectId_(objectId) {}

    GameObject Object() const { return GameObject(objectId_); }
    int GetObjectId() const { return objectId_; }
    bool IsValid() const {
        return Object().IsValid() && Object().HasComponent(BuiltinComponent::Collider);
    }

    bool IsTrigger() const { return Object().GetBool("Collider", "isTrigger"); }
    bool GetIsTrigger() const { return IsTrigger(); }
    bool SetTrigger(bool value) { return Object().SetBool("Collider", "isTrigger", value); }
    bool SetIsTrigger(bool value) { return SetTrigger(value); }
    float GetFriction() const { return Object().GetFloat("Collider", "friction", 0.5f); }
    bool SetFriction(float value) { return Object().SetFloat("Collider", "friction", value); }
    float GetBounciness() const { return Object().GetFloat("Collider", "bounciness", 0.0f); }
    bool SetBounciness(float value) {
        return Object().SetFloat("Collider", "bounciness", value);
    }
    float GetRestitution() const { return GetBounciness(); }
    bool SetRestitution(float value) { return SetBounciness(value); }
    float GetElasticity() const { return GetBounciness(); }
    bool SetElasticity(float value) { return SetBounciness(value); }
    ColliderShape GetShape() const {
        return static_cast<ColliderShape>(Object().GetInt("Collider", "shape"));
    }
    bool SetShape(ColliderShape shape) {
        return Object().SetInt("Collider", "shape", static_cast<int>(shape));
    }
    bool SetShape(int shape) { return Object().SetInt("Collider", "shape", shape); }
    Vector3 GetBoxPosition() const {
        return Object().GetVector3("Collider", "boxPosition");
    }
    bool SetBoxPosition(const Vector3& value) {
        return Object().SetVector3("Collider", "boxPosition", value);
    }
    Vector3 GetBoxRotation() const {
        return Object().GetVector3("Collider", "boxRotation");
    }
    bool SetBoxRotation(const Vector3& value) {
        return Object().SetVector3("Collider", "boxRotation", value);
    }
    Vector3 GetBoxScale() const {
        return Object().GetVector3("Collider", "boxScale", Vector3::one);
    }
    bool SetBoxScale(const Vector3& value) {
        return Object().SetVector3("Collider", "boxScale", value);
    }
    Vector3 GetCapsulePosition() const {
        return Object().GetVector3("Collider", "capsulePosition");
    }
    bool SetCapsulePosition(const Vector3& value) {
        return Object().SetVector3("Collider", "capsulePosition", value);
    }
    float GetCapsuleRadius() const {
        return Object().GetFloat("Collider", "capsuleRadius", 0.5f);
    }
    bool SetCapsuleRadius(float value) {
        return Object().SetFloat("Collider", "capsuleRadius", value);
    }
    float GetCapsuleHeight() const {
        return Object().GetFloat("Collider", "capsuleHeight", 2.0f);
    }
    bool SetCapsuleHeight(float value) {
        return Object().SetFloat("Collider", "capsuleHeight", value);
    }
    CapsuleDirection GetCapsuleDirection() const {
        return static_cast<CapsuleDirection>(
            Object().GetInt("Collider", "capsuleDirection", 1));
    }
    bool SetCapsuleDirection(CapsuleDirection direction) {
        return Object().SetInt("Collider", "capsuleDirection", static_cast<int>(direction));
    }
};

// Handle to an object's Rigidbody component. While a Rigidbody exists on an
// object, its Transform position / rotation is owned by physics: writing
// IE::Transform::position / rotation (or SetField("Transform", ...)) is
// ignored / rejected. Read them through GetPosition / GetRotation and change
// them with SetPosition / SetRotation / MovePosition / MoveRotation, or apply
// forces. Velocity / angularVelocity / mass / drag / useGravity are readable
// and writable live (also through SetField("Rigidbody", ...)).
struct Rigidbody {
    int objectId_ = -1;
    Rigidbody() = default;
    explicit Rigidbody(int objectId) : objectId_(objectId) {}

    GameObject Object() const { return GameObject(objectId_); }
    int GetObjectId() const { return objectId_; }
    bool IsValid() const {
        return Object().IsValid() && Object().HasComponent(BuiltinComponent::Rigidbody);
    }

    Vector3 GetPosition() const { return Object().GetVector3("Rigidbody", "position"); }
    bool SetPosition(const Vector3& value) {
        return Object().SetVector3("Rigidbody", "position", value);
    }
    bool MovePosition(const Vector3& value) {
        const Detail::PhysicsApi* physics =
            Detail::g_gameObjectApi != nullptr ? Detail::g_gameObjectApi->physicsApi : nullptr;
        if (physics == nullptr || physics->Move == nullptr || objectId_ < 0) {
            return false;
        }
        return physics->Move(objectId_, false, value.x, value.y, value.z);
    }
    // Euler angles in degrees, the same convention as IE::Transform::rotation.
    Vector3 GetRotation() const { return Object().GetVector3("Rigidbody", "rotation"); }
    bool SetRotation(const Vector3& eulerDegrees) {
        return Object().SetVector3("Rigidbody", "rotation", eulerDegrees);
    }
    bool MoveRotation(const Vector3& eulerDegrees) { return SetRotation(eulerDegrees); }
    Vector3 GetVelocity() const { return Object().GetVector3("Rigidbody", "velocity"); }
    bool SetVelocity(const Vector3& value) {
        return Object().SetVector3("Rigidbody", "velocity", value);
    }
    Vector3 GetAngularVelocity() const {
        return Object().GetVector3("Rigidbody", "angularVelocity");
    }
    bool SetAngularVelocity(const Vector3& value) {
        return Object().SetVector3("Rigidbody", "angularVelocity", value);
    }
    float GetMass() const { return Object().GetFloat("Rigidbody", "mass", 1.0f); }
    bool SetMass(float value) { return Object().SetFloat("Rigidbody", "mass", value); }
    float GetDrag() const { return Object().GetFloat("Rigidbody", "drag", 0.0f); }
    bool SetDrag(float value) { return Object().SetFloat("Rigidbody", "drag", value); }
    float GetAngularDrag() const {
        return Object().GetFloat("Rigidbody", "angularDrag", 0.05f);
    }
    bool SetAngularDrag(float value) {
        return Object().SetFloat("Rigidbody", "angularDrag", value);
    }
    bool GetUseGravity() const { return Object().GetBool("Rigidbody", "useGravity", true); }
    bool SetUseGravity(bool value) {
        return Object().SetBool("Rigidbody", "useGravity", value);
    }
    bool IsUsingGravity() const { return GetUseGravity(); }
    // 自动补帧: render this body (and its children, including a Camera) smoothly
    // between fixed physics steps. Off by default; physics and scripts keep
    // reading the real simulation pose.
    bool GetInterpolate() const { return Object().GetBool("Rigidbody", "interpolate", false); }
    bool SetInterpolate(bool value) {
        return Object().SetBool("Rigidbody", "interpolate", value);
    }

    bool AddForce(const Vector3& force, ForceMode mode = ForceMode::Force) {
        return PhysicsApply(0, force.x, force.y, force.z, 0, 0, 0, 0, 0, mode);
    }
    bool AddRelativeForce(const Vector3& force, ForceMode mode = ForceMode::Force) {
        return PhysicsApply(1, force.x, force.y, force.z, 0, 0, 0, 0, 0, mode);
    }
    bool AddTorque(const Vector3& torque, ForceMode mode = ForceMode::Force) {
        return PhysicsApply(2, torque.x, torque.y, torque.z, 0, 0, 0, 0, 0, mode);
    }
    bool AddRelativeTorque(const Vector3& torque, ForceMode mode = ForceMode::Force) {
        return PhysicsApply(3, torque.x, torque.y, torque.z, 0, 0, 0, 0, 0, mode);
    }
    bool AddForceAtPosition(const Vector3& force, const Vector3& worldPosition,
                            ForceMode mode = ForceMode::Force) {
        return PhysicsApply(4, force.x, force.y, force.z, worldPosition.x, worldPosition.y,
                            worldPosition.z, 0, 0, mode);
    }
    // Radial impulse / force with linear falloff; `upwardsModifier` adds an
    // upward push proportional to the same falloff (Unity-style).
    bool AddExplosionForce(float explosionForce, const Vector3& explosionPosition,
                           float explosionRadius, float upwardsModifier = 0.0f,
                           ForceMode mode = ForceMode::Force) {
        if (!(explosionRadius > 0.0f)) {
            return false;
        }
        return PhysicsApply(5, explosionForce, 0, 0, explosionPosition.x, explosionPosition.y,
                            explosionPosition.z, explosionRadius, upwardsModifier, mode);
    }

private:
    bool PhysicsApply(int kind, float x, float y, float z, float px, float py, float pz,
                      float radius, float upward, ForceMode mode) const {
        const Detail::PhysicsApi* physics =
            Detail::g_gameObjectApi != nullptr ? Detail::g_gameObjectApi->physicsApi : nullptr;
        if (physics == nullptr || physics->Apply == nullptr || objectId_ < 0) {
            return false;
        }
        return physics->Apply(objectId_, kind, x, y, z, px, py, pz, radius, upward,
                              static_cast<int>(mode));
    }
};

// ---------------------------------------------------------------------------
// Runtime UI components
// ---------------------------------------------------------------------------
// All getters / setters below forward to the same named fields available
// through GameObject::GetField / SetField, so every inspector parameter can be
// changed from a script. Colors are RGBA bytes in 0..255 (Vector4).
struct UIElement {
    int objectId_ = -1;
    const char* componentName_ = "UIElement";

    UIElement() = default;
    UIElement(int objectId, const char* componentName)
        : objectId_(objectId), componentName_(componentName) {}

    GameObject Object() const { return GameObject(objectId_); }
    bool IsValid() const { return Object().IsValid(); }

    bool IsVisible() const { return Object().GetBool(componentName_, "visible"); }
    bool SetVisible(bool value) const {
        return Object().SetBool(componentName_, "visible", value);
    }
    bool GetVisible() const { return IsVisible(); }
    std::string GetText() const { return Object().GetString(componentName_, "text"); }
    bool SetText(const std::string& value) const {
        return Object().SetString(componentName_, "text", value);
    }
    std::string GetFontFile() const { return Object().GetString(componentName_, "fontFile"); }
    bool SetFontFile(const std::string& value) const {
        return Object().SetString(componentName_, "fontFile", value);
    }
    float GetFontSize() const { return Object().GetFloat(componentName_, "fontSize", 32.0f); }
    bool SetFontSize(float value) const {
        return Object().SetFloat(componentName_, "fontSize", value);
    }
    Vector4 GetBackgroundColor() const {
        return Object().GetVector4(componentName_, "backgroundColor", Vector4::zero);
    }
    bool SetBackgroundColor(const Vector4& value) const {
        return Object().SetVector4(componentName_, "backgroundColor", value);
    }
    Vector4 GetTextColor() const {
        return Object().GetVector4(componentName_, "textColor", Vector4{255, 255, 255, 255});
    }
    bool SetTextColor(const Vector4& value) const {
        return Object().SetVector4(componentName_, "textColor", value);
    }
    Vector4 GetAccentColor() const {
        return Object().GetVector4(componentName_, "accentColor", Vector4{96, 165, 250, 255});
    }
    bool SetAccentColor(const Vector4& value) const {
        return Object().SetVector4(componentName_, "accentColor", value);
    }
    float GetCornerRadius() const {
        return Object().GetFloat(componentName_, "cornerRadius", 0.0f);
    }
    bool SetCornerRadius(float value) const {
        return Object().SetFloat(componentName_, "cornerRadius", value);
    }
    float GetPadding() const { return Object().GetFloat(componentName_, "padding", 0.0f); }
    bool SetPadding(float value) const {
        return Object().SetFloat(componentName_, "padding", value);
    }
    float GetOpacity() const { return Object().GetFloat(componentName_, "opacity", 1.0f); }
    bool SetOpacity(float value) const {
        return Object().SetFloat(componentName_, "opacity", value);
    }
    // Button: click pulse for the current frame. Checkbox: true when this
    // click toggled it. Slider: true when the track / thumb was clicked.
    bool WasClicked() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->UiWasClicked != nullptr && objectId_ >= 0 &&
               api->UiWasClicked(objectId_);
    }
    // Slider: true while this widget owns the mouse drag.
    bool IsDragging() const {
        const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
        return api != nullptr && api->UiIsDragging != nullptr && objectId_ >= 0 &&
               api->UiIsDragging(objectId_);
    }
    // Text / InputField draggable text-box bounds, in design pixels relative
    // to the widget centre (+Y up).
    Vector2 GetTextRectTopLeft() const {
        return Object().GetVector2(componentName_, "textRectTopLeft",
                                   Vector2{-240.0f, 60.0f});
    }
    bool SetTextRectTopLeft(const Vector2& value) const {
        return Object().SetVector2(componentName_, "textRectTopLeft", value);
    }
    Vector2 GetTextRectBottomRight() const {
        return Object().GetVector2(componentName_, "textRectBottomRight",
                                   Vector2{240.0f, -60.0f});
    }
    bool SetTextRectBottomRight(const Vector2& value) const {
        return Object().SetVector2(componentName_, "textRectBottomRight", value);
    }
};

struct UIImage : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UIImage);
    explicit UIImage(int objectId = -1) : UIElement(objectId, "UIImage") {}
    std::string GetImageFile() const { return Object().GetString(componentName_, "imageFile"); }
    bool SetImageFile(const std::string& value) const {
        return Object().SetString(componentName_, "imageFile", value);
    }
};

struct UIText : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UIText);
    explicit UIText(int objectId = -1) : UIElement(objectId, "UIText") {}
};

struct UIButton : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UIButton);
    explicit UIButton(int objectId = -1) : UIElement(objectId, "UIButton") {}
    Vector4 GetHoverColor() const {
        return Object().GetVector4(componentName_, "hoverColor", Vector4{59, 130, 246, 255});
    }
    bool SetHoverColor(const Vector4& value) const {
        return Object().SetVector4(componentName_, "hoverColor", value);
    }
    Vector4 GetPressedColor() const {
        return Object().GetVector4(componentName_, "pressedColor", Vector4{37, 99, 235, 255});
    }
    bool SetPressedColor(const Vector4& value) const {
        return Object().SetVector4(componentName_, "pressedColor", value);
    }
};

struct UICheckbox : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UICheckbox);
    explicit UICheckbox(int objectId = -1) : UIElement(objectId, "UICheckbox") {}
    bool IsChecked() const { return Object().GetBool(componentName_, "checked"); }
    bool SetChecked(bool value) const {
        return Object().SetBool(componentName_, "checked", value);
    }
    bool Toggle() const { return SetChecked(!IsChecked()); }
};

struct UISlider : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UISlider);
    explicit UISlider(int objectId = -1) : UIElement(objectId, "UISlider") {}
    float GetValue() const { return Object().GetFloat(componentName_, "value", 0.0f); }
    bool SetValue(float value) const {
        return Object().SetFloat(componentName_, "value", value);
    }
    float GetMinValue() const { return Object().GetFloat(componentName_, "minValue", 0.0f); }
    float GetMaxValue() const { return Object().GetFloat(componentName_, "maxValue", 1.0f); }
    bool SetRange(float minimum, float maximum) const {
        return Object().SetFloat(componentName_, "minValue", minimum) &&
               Object().SetFloat(componentName_, "maxValue", maximum);
    }
    float GetStep() const { return Object().GetFloat(componentName_, "step", 0.0f); }
    bool SetStep(float value) const {
        return Object().SetFloat(componentName_, "step", value);
    }
    bool IsShowValue() const { return Object().GetBool(componentName_, "showValue"); }
    bool GetShowValue() const { return IsShowValue(); }
    bool SetShowValue(bool value) const {
        return Object().SetBool(componentName_, "showValue", value);
    }
};

struct UIInputField : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UIInputField);
    explicit UIInputField(int objectId = -1) : UIElement(objectId, "UIInputField") {}
    std::string GetInputText() const { return GetText(); }
    bool SetInputText(const std::string& value) const { return SetText(value); }
    std::string GetPlaceholder() const {
        return Object().GetString(componentName_, "placeholder");
    }
    bool SetPlaceholder(const std::string& value) const {
        return Object().SetString(componentName_, "placeholder", value);
    }
    bool IsMultiline() const { return Object().GetBool(componentName_, "multiline"); }
    bool SetMultiline(bool value) const {
        return Object().SetBool(componentName_, "multiline", value);
    }
    bool IsPassword() const { return Object().GetBool(componentName_, "password"); }
    bool SetPassword(bool value) const {
        return Object().SetBool(componentName_, "password", value);
    }
    int GetMaxLength() const { return Object().GetInt(componentName_, "maxLength", 128); }
    bool SetMaxLength(int value) const {
        return Object().SetInt(componentName_, "maxLength", value);
    }
};

// The panel owns the HUD/world placement and the RGBA background. Every UI
// widget is a child object of a panel; its Transform X/Y is the 2D offset from
// the panel centre in design pixels. `hud` and `hudDesignSize` belong to the
// panel only.
struct UIPanel : UIElement {
    static constexpr int kUiType = static_cast<int>(BuiltinComponent::UIPanel);
    explicit UIPanel(int objectId = -1) : UIElement(objectId, "UIPanel") {}
    bool IsHud() const { return Object().GetBool(componentName_, "hud"); }
    bool SetHud(bool value) const {
        return Object().SetBool(componentName_, "hud", value);
    }
    Vector2 GetHudDesignSize() const {
        return Object().GetVector2(componentName_, "hudDesignSize", Vector2{1920.0f, 1080.0f});
    }
    bool SetHudDesignSize(float width, float height) const {
        return Object().SetVector2(componentName_, "hudDesignSize", Vector2{width, height});
    }
    bool SetHudDesignSize(const Vector2& size) const {
        return Object().SetVector2(componentName_, "hudDesignSize", size);
    }
    Vector2 GetPanelSize() const {
        return Object().GetVector2(componentName_, "panelSize", Vector2{960.0f, 540.0f});
    }
    bool SetPanelSize(float width, float height) const {
        return Object().SetVector2(componentName_, "panelSize", Vector2{width, height});
    }
    bool SetPanelSize(const Vector2& size) const {
        return Object().SetVector2(componentName_, "panelSize", size);
    }
};

namespace Detail {
template <typename T>
inline T* GetUiComponent(const GameObject& object) {
    const GameObjectApi* api = g_gameObjectApi;
    if (api == nullptr || api->GetUiComponent == nullptr || !object.IsValid()) {
        return nullptr;
    }
    return static_cast<T*>(api->GetUiComponent(object.Id(), T::kUiType));
}
} // namespace Detail

namespace Detail {
template <>
struct ComponentTypeName<UIImage> {
    static const char* Get() { return "UIImage"; }
};
template <>
struct ComponentTypeName<UIText> {
    static const char* Get() { return "UIText"; }
};
template <>
struct ComponentTypeName<UIButton> {
    static const char* Get() { return "UIButton"; }
};
template <>
struct ComponentTypeName<UICheckbox> {
    static const char* Get() { return "UICheckbox"; }
};
template <>
struct ComponentTypeName<UISlider> {
    static const char* Get() { return "UISlider"; }
};
template <>
struct ComponentTypeName<UIInputField> {
    static const char* Get() { return "UIInputField"; }
};
template <>
struct ComponentTypeName<UIPanel> {
    static const char* Get() { return "UIPanel"; }
};
// UI controls are standalone IE::UIElement handles rather than IE::Component
// subclasses. The host therefore hands them back as opaque pointers, and the
// UI specializations reinterpret the lookup result instead of static_cast-ing
// through IE::Component.
template <typename T>
inline T* GetUiComponentFromComponent(Component* source) {
    if (Detail::g_findComponent == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<T*>(
        Detail::g_findComponent(source, Detail::ComponentTypeName<T>::Get()));
}
template <typename T>
inline std::vector<T*> GetUiComponentsFromComponent(Component* source) {
    std::vector<T*> result;
    if (T* component = GetUiComponentFromComponent<T>(source)) {
        result.push_back(component);
    }
    return result;
}
template <>
struct ComponentTypeName<Collider> {
    static const char* Get() { return "Collider"; }
};
template <>
struct ComponentTypeName<Rigidbody> {
    static const char* Get() { return "Rigidbody"; }
};
inline Collider* GetColliderComponent(const GameObject& object) {
    const GameObjectApi* api = g_gameObjectApi;
    if (api == nullptr || api->GetPhysicsComponent == nullptr || !object.IsValid()) {
        return nullptr;
    }
    return static_cast<Collider*>(api->GetPhysicsComponent(
        object.Id(), static_cast<int>(BuiltinComponent::Collider)));
}
inline Rigidbody* GetRigidbodyComponent(const GameObject& object) {
    const GameObjectApi* api = g_gameObjectApi;
    if (api == nullptr || api->GetPhysicsComponent == nullptr || !object.IsValid()) {
        return nullptr;
    }
    return static_cast<Rigidbody*>(api->GetPhysicsComponent(
        object.Id(), static_cast<int>(BuiltinComponent::Rigidbody)));
}
} // namespace Detail

template <>
inline Collider* GameObject::GetComponent<Collider>() const {
    return Detail::GetColliderComponent(*this);
}
template <>
inline Rigidbody* GameObject::GetComponent<Rigidbody>() const {
    return Detail::GetRigidbodyComponent(*this);
}
template <>
inline std::vector<Collider*> GameObject::GetComponents<Collider>() const {
    std::vector<Collider*> result;
    if (Collider* component = Detail::GetColliderComponent(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<Rigidbody*> GameObject::GetComponents<Rigidbody>() const {
    std::vector<Rigidbody*> result;
    if (Rigidbody* component = Detail::GetRigidbodyComponent(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<Collider*> Component::GetComponents<Collider>() {
    std::vector<Collider*> result;
    if (Detail::g_findComponent == nullptr) {
        return result;
    }
    if (Collider* component = reinterpret_cast<Collider*>(
            Detail::g_findComponent(this, Detail::ComponentTypeName<Collider>::Get()))) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<Rigidbody*> Component::GetComponents<Rigidbody>() {
    std::vector<Rigidbody*> result;
    if (Detail::g_findComponent == nullptr) {
        return result;
    }
    if (Rigidbody* component = reinterpret_cast<Rigidbody*>(
            Detail::g_findComponent(this, Detail::ComponentTypeName<Rigidbody>::Get()))) {
        result.push_back(component);
    }
    return result;
}
// Collider / Rigidbody handles are not IE::Component subclasses; the host
// returns them through the same lookup as opaque pointers, so these explicit
// specializations reinterpret the result instead of using static_cast<T*>.
template <>
inline Collider* Component::GetComponent<Collider>() {
    if (Detail::g_findComponent == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<Collider*>(
        Detail::g_findComponent(this, Detail::ComponentTypeName<Collider>::Get()));
}
template <>
inline Rigidbody* Component::GetComponent<Rigidbody>() {
    if (Detail::g_findComponent == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<Rigidbody*>(
        Detail::g_findComponent(this, Detail::ComponentTypeName<Rigidbody>::Get()));
}

template <>
inline UIImage* GameObject::GetComponent<UIImage>() const {
    return Detail::GetUiComponent<UIImage>(*this);
}
template <>
inline UIText* GameObject::GetComponent<UIText>() const {
    return Detail::GetUiComponent<UIText>(*this);
}
template <>
inline UIButton* GameObject::GetComponent<UIButton>() const {
    return Detail::GetUiComponent<UIButton>(*this);
}
template <>
inline UICheckbox* GameObject::GetComponent<UICheckbox>() const {
    return Detail::GetUiComponent<UICheckbox>(*this);
}
template <>
inline UISlider* GameObject::GetComponent<UISlider>() const {
    return Detail::GetUiComponent<UISlider>(*this);
}
template <>
inline UIInputField* GameObject::GetComponent<UIInputField>() const {
    return Detail::GetUiComponent<UIInputField>(*this);
}
template <>
inline UIPanel* GameObject::GetComponent<UIPanel>() const {
    return Detail::GetUiComponent<UIPanel>(*this);
}
template <>
inline std::vector<UIImage*> GameObject::GetComponents<UIImage>() const {
    std::vector<UIImage*> result;
    if (UIImage* component = Detail::GetUiComponent<UIImage>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UIText*> GameObject::GetComponents<UIText>() const {
    std::vector<UIText*> result;
    if (UIText* component = Detail::GetUiComponent<UIText>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UIButton*> GameObject::GetComponents<UIButton>() const {
    std::vector<UIButton*> result;
    if (UIButton* component = Detail::GetUiComponent<UIButton>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UICheckbox*> GameObject::GetComponents<UICheckbox>() const {
    std::vector<UICheckbox*> result;
    if (UICheckbox* component = Detail::GetUiComponent<UICheckbox>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UISlider*> GameObject::GetComponents<UISlider>() const {
    std::vector<UISlider*> result;
    if (UISlider* component = Detail::GetUiComponent<UISlider>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UIInputField*> GameObject::GetComponents<UIInputField>() const {
    std::vector<UIInputField*> result;
    if (UIInputField* component = Detail::GetUiComponent<UIInputField>(*this)) {
        result.push_back(component);
    }
    return result;
}
template <>
inline std::vector<UIPanel*> GameObject::GetComponents<UIPanel>() const {
    std::vector<UIPanel*> result;
    if (UIPanel* component = Detail::GetUiComponent<UIPanel>(*this)) {
        result.push_back(component);
    }
    return result;
}

template <>
inline UIImage* Component::GetComponent<UIImage>() {
    return Detail::GetUiComponentFromComponent<UIImage>(this);
}
template <>
inline UIText* Component::GetComponent<UIText>() {
    return Detail::GetUiComponentFromComponent<UIText>(this);
}
template <>
inline UIButton* Component::GetComponent<UIButton>() {
    return Detail::GetUiComponentFromComponent<UIButton>(this);
}
template <>
inline UICheckbox* Component::GetComponent<UICheckbox>() {
    return Detail::GetUiComponentFromComponent<UICheckbox>(this);
}
template <>
inline UISlider* Component::GetComponent<UISlider>() {
    return Detail::GetUiComponentFromComponent<UISlider>(this);
}
template <>
inline UIInputField* Component::GetComponent<UIInputField>() {
    return Detail::GetUiComponentFromComponent<UIInputField>(this);
}
template <>
inline UIPanel* Component::GetComponent<UIPanel>() {
    return Detail::GetUiComponentFromComponent<UIPanel>(this);
}
template <>
inline std::vector<UIImage*> Component::GetComponents<UIImage>() {
    return Detail::GetUiComponentsFromComponent<UIImage>(this);
}
template <>
inline std::vector<UIText*> Component::GetComponents<UIText>() {
    return Detail::GetUiComponentsFromComponent<UIText>(this);
}
template <>
inline std::vector<UIButton*> Component::GetComponents<UIButton>() {
    return Detail::GetUiComponentsFromComponent<UIButton>(this);
}
template <>
inline std::vector<UICheckbox*> Component::GetComponents<UICheckbox>() {
    return Detail::GetUiComponentsFromComponent<UICheckbox>(this);
}
template <>
inline std::vector<UISlider*> Component::GetComponents<UISlider>() {
    return Detail::GetUiComponentsFromComponent<UISlider>(this);
}
template <>
inline std::vector<UIInputField*> Component::GetComponents<UIInputField>() {
    return Detail::GetUiComponentsFromComponent<UIInputField>(this);
}
template <>
inline std::vector<UIPanel*> Component::GetComponents<UIPanel>() {
    return Detail::GetUiComponentsFromComponent<UIPanel>(this);
}

template <typename T>
inline T* GameObject::GetComponent() const {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindScriptComponent == nullptr || objectId_ < 0) {
        return nullptr;
    }
    return static_cast<T*>(
        api->FindScriptComponent(objectId_, Detail::ComponentTypeName<T>::Get()));
}

template <typename T>
inline T* GameObject::GetComponent(const std::string& componentId) const {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindScriptComponent == nullptr || objectId_ < 0) {
        return nullptr;
    }
    return static_cast<T*>(api->FindScriptComponent(objectId_, componentId.c_str()));
}

inline PluginComponent* GameObject::GetPluginComponent(const std::string& componentId) const {
    return GetComponent<PluginComponent>(componentId);
}

template <typename T>
inline std::vector<T*> GameObject::GetComponents() const {
    std::vector<T*> result;
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindScriptComponents == nullptr || objectId_ < 0) {
        return result;
    }
    const char* typeName = Detail::ComponentTypeName<T>::Get();
    const int count =
        api->FindScriptComponents(objectId_, typeName, nullptr, 0);
    if (count <= 0) {
        return result;
    }
    std::vector<Component*> found(static_cast<size_t>(count));
    const int filled =
        api->FindScriptComponents(objectId_, typeName, found.data(), count);
    const int n = filled < count ? (filled > 0 ? filled : 0) : count;
    result.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        result.push_back(static_cast<T*>(found[static_cast<size_t>(i)]));
    }
    return result;
}

template <>
inline Transform* GameObject::GetComponent<Transform>() const {
    return GetTransform();
}

template <>
inline std::vector<Transform*> GameObject::GetComponents<Transform>() const {
    std::vector<Transform*> result;
    if (Transform* transform = GetTransform()) {
        result.push_back(transform);
    }
    return result;
}

template <>
inline Component* GameObject::GetComponent<Component>() const {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindScriptComponent == nullptr || objectId_ < 0) {
        return nullptr;
    }
    return api->FindScriptComponent(objectId_, nullptr);
}

template <>
inline std::vector<Component*> GameObject::GetComponents<Component>() const {
    std::vector<Component*> result;
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindScriptComponents == nullptr || objectId_ < 0) {
        return result;
    }
    const int count = api->FindScriptComponents(objectId_, nullptr, nullptr, 0);
    if (count <= 0) {
        return result;
    }
    result.resize(static_cast<size_t>(count));
    const int filled =
        api->FindScriptComponents(objectId_, nullptr, result.data(), count);
    if (filled < count) {
        result.resize(static_cast<size_t>(filled > 0 ? filled : 0));
    }
    return result;
}

// Scene-level object helpers. All functions return an invalid GameObject when
// the target does not exist.
namespace Scene {

// True when sceneName (project-relative path such as
// "Assets/Scenes/Level2.iscene", or a unique file name) is in 包含场景.
inline bool IsIncluded(const std::string& sceneName) {
    const Detail::SceneApi* api = Detail::g_sceneApi;
    return api != nullptr && api->IsIncluded != nullptr &&
           api->IsIncluded(sceneName.c_str());
}

// Requests a switch to a scene from 包含场景. The current scene name can be
// passed either as its project-relative path or as its unique file name. The
// switch is applied after the current script callback returns, so the calling
// component may finish safely. Calling it for the current scene succeeds as a
// no-op. Returns false for a scene that is not included or when another switch
// is already pending.
inline bool SwitchTo(const std::string& sceneName) {
    const Detail::SceneApi* api = Detail::g_sceneApi;
    return api != nullptr && api->SwitchTo != nullptr && api->SwitchTo(sceneName.c_str());
}

// Project-relative path ('/' separators) of the currently running scene, or an
// empty string outside a running player.
inline std::string CurrentScene() {
    const Detail::SceneApi* api = Detail::g_sceneApi;
    if (api == nullptr || api->CurrentScene == nullptr) {
        return {};
    }
    const char* name = api->CurrentScene();
    return name != nullptr ? std::string(name) : std::string();
}

inline int RootCollectionId() {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    return api != nullptr && api->GetRootCollection != nullptr ? api->GetRootCollection()
                                                               : -1;
}

// Sets the camera used to render the running player. The object must exist and
// have a Camera component; returns false otherwise. The change takes effect on
// the next rendered frame and is kept until another call or scene switch.
inline bool SetViewportCamera(const GameObject& camera) {
    return camera.SetAsViewportCamera();
}

inline bool SetViewportCamera(int objectId) {
    return GameObject(objectId).SetAsViewportCamera();
}

// Returns the currently active viewport camera, or an invalid GameObject when
// the scene has no camera or outside a running player.
inline GameObject GetViewportCamera() {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->GetViewportCamera == nullptr) {
        return GameObject();
    }
    return GameObject(api->GetViewportCamera());
}

// Finds an object by name. collectionId < 0 searches the whole scene;
// otherwise the collection and its nested collections are searched.
inline GameObject FindObject(const std::string& name, int collectionId = -1) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindObject == nullptr) {
        return GameObject();
    }
    return GameObject(api->FindObject(name.c_str(), collectionId));
}

inline int FindCollectionId(const std::string& name, int parentCollectionId = -1) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindCollection == nullptr) {
        return -1;
    }
    return api->FindCollection(name.c_str(), parentCollectionId);
}

inline int CreateCollection(const std::string& name, int parentCollectionId = -1) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->CreateCollection == nullptr) {
        return -1;
    }
    return api->CreateCollection(name.c_str(), parentCollectionId);
}

// Creates a new object. `name` may be empty to use the default name; the
// final name is made unique. When parent is valid the object becomes its
// child in the parent's collection, otherwise it is placed in collectionId
// (root collection when collectionId < 0). `components` lists built-in names
// ("Transform", "Mesh", "MeshRenderer", "Light", "Camera") or script class
// names; Transform already exists and is not added twice. `properties` are
// applied after all components exist.
inline GameObject CreateObject(
    const std::string& name, const GameObject& parent = GameObject(),
    int collectionId = -1,
    std::initializer_list<const char*> components = {},
    std::initializer_list<ComponentProp> properties = {}) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->CreateObject == nullptr) {
        return GameObject();
    }
    const int objectId =
        api->CreateObject(name.c_str(), parent.Id(), collectionId);
    if (objectId < 0) {
        return GameObject();
    }
    GameObject object(objectId);
    for (const char* component : components) {
        if (component == nullptr) {
            continue;
        }
        const std::string typeName(component);
        if (typeName == "Transform") {
            continue;
        } else if (typeName == "Mesh") {
            object.AddComponent(BuiltinComponent::Mesh);
        } else if (typeName == "MeshRenderer") {
            object.AddComponent(BuiltinComponent::MeshRenderer);
        } else if (typeName == "Light") {
            object.AddComponent(BuiltinComponent::Light);
        } else if (typeName == "Camera") {
            object.AddComponent(BuiltinComponent::Camera);
        } else if (typeName == "UIImage") {
            object.AddComponent(BuiltinComponent::UIImage);
        } else if (typeName == "UIText") {
            object.AddComponent(BuiltinComponent::UIText);
        } else if (typeName == "UIButton") {
            object.AddComponent(BuiltinComponent::UIButton);
        } else if (typeName == "UICheckbox") {
            object.AddComponent(BuiltinComponent::UICheckbox);
        } else if (typeName == "UISlider") {
            object.AddComponent(BuiltinComponent::UISlider);
        } else if (typeName == "UIInputField") {
            object.AddComponent(BuiltinComponent::UIInputField);
        } else if (typeName == "UIPanel") {
            object.AddComponent(BuiltinComponent::UIPanel);
        } else if (typeName == "Collider") {
            object.AddComponent(BuiltinComponent::Collider);
        } else if (typeName == "Rigidbody") {
            object.AddComponent(BuiltinComponent::Rigidbody);
        } else {
            object.AddComponent(typeName);
        }
    }
    for (const ComponentProp& property : properties) {
        object.SetField(property.component, property.field, property.value);
    }
    return object;
}

// Duplicates an object and its children. With a valid parent the copy becomes
// a child of it; otherwise a valid collectionId selects the destination
// collection; when both are omitted the copy is placed beside the source with
// the same parent and collection. Returns the new root object.
inline GameObject DuplicateObject(const GameObject& source,
                                  const GameObject& parent = GameObject(),
                                  int collectionId = -1) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->DuplicateObject == nullptr || !source.IsValid()) {
        return GameObject();
    }
    return GameObject(api->DuplicateObject(source.Id(), parent.Id(), collectionId));
}

inline GameObject DuplicateObject(const GameObject& source, int collectionId) {
    return DuplicateObject(source, GameObject(), collectionId);
}

} // namespace Scene

// Named action clip playback. Clips are authored in the action editor and
// saved with the scene; Play() takes the clip name shown in the action editor.
namespace Action {

// True when the current scene has an action clip with this name.
inline bool Exists(const std::string& actionName) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    return api != nullptr && api->HasAction != nullptr &&
           api->HasAction(actionName.c_str());
}

// Plays `actionName` on `object`. With recursive == true (the default) every
// child object at any depth is driven as well; with recursive == false only
// `object` itself is driven. Children without tracks in the clip are skipped.
// Returns false for an invalid object or an unknown clip.
inline bool Play(const GameObject& object, const std::string& actionName,
                 bool loop = true, bool recursive = true) {
    return object.PlayAction(actionName, loop, recursive);
}

// Stops the playback started on `object` (not playbacks started on its
// ancestors). Returns true when a playback was active.
inline bool Stop(const GameObject& object) { return object.StopAction(); }

// Plays `actionName` on every object in `collectionId`, including objects of
// nested collections and every object's descendants. Returns false when the
// collection is invalid, empty, or the clip does not exist.
inline bool PlayCollection(int collectionId, const std::string& actionName,
                           bool loop = true) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->PlayActionCollection == nullptr ||
        collectionId < 0 || actionName.empty()) {
        return false;
    }
    return api->PlayActionCollection(collectionId, actionName.c_str(), loop);
}

// Convenience overload resolving the first collection named `collectionName`
// (case-insensitive, like IE::Scene::FindCollectionId).
inline bool PlayCollection(const std::string& collectionName,
                           const std::string& actionName, bool loop = true) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindCollection == nullptr) {
        return false;
    }
    const int collectionId = api->FindCollection(collectionName.c_str(), -1);
    if (collectionId < 0) {
        return false;
    }
    return PlayCollection(collectionId, actionName, loop);
}

// Stops every playback started on an object belonging to `collectionId`
// (including nested collections). Returns true when at least one was active.
inline bool StopCollection(int collectionId) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->StopActionCollection == nullptr ||
        collectionId < 0) {
        return false;
    }
    return api->StopActionCollection(collectionId);
}

inline bool StopCollection(const std::string& collectionName) {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api == nullptr || api->FindCollection == nullptr) {
        return false;
    }
    const int collectionId = api->FindCollection(collectionName.c_str(), -1);
    if (collectionId < 0) {
        return false;
    }
    return StopCollection(collectionId);
}

// True while a playback started on `object` is running.
inline bool IsPlaying(const GameObject& object) { return object.IsActionPlaying(); }

// Stops every playback running in this scene.
inline void StopAll() {
    const Detail::GameObjectApi* api = Detail::g_gameObjectApi;
    if (api != nullptr && api->StopAllActions != nullptr) {
        api->StopAllActions();
    }
}

} // namespace Action

// ABI shared between the editor / player host and the generated script glue.
// Field type codes: 0 = float, 1 = int, 2 = bool, 3 = Vector3 (double[3]),
// 4 = std::string, 5 = Vector2 (double[2]), 6 = Vector4 (double[4]),
// 7 = GameObject (object id in double[0]).
// Numeric fields use GetFieldValue / SetFieldValue with one double per
// component (out[0] for scalars); strings use GetFieldString / SetFieldString.
constexpr int kScriptApiVersion = 13;
struct ScriptApi {
    void (*InitRuntime)(bool (*getKey)(int));
    void (*SetDeltaTime)(float);
    int (*GetClassCount)();
    const char* (*GetClassName)(int index);
    int (*GetFieldCount)(int classIndex);
    const char* (*GetFieldName)(int classIndex, int fieldIndex);
    int (*GetFieldType)(int classIndex, int fieldIndex);
    void (*GetFieldValue)(int classIndex, Component* component, int fieldIndex,
                          double* out);
    void (*SetFieldValue)(int classIndex, Component* component, int fieldIndex,
                          const double* in);
    Component* (*Create)(int classIndex);
    void (*Destroy)(int classIndex, Component* component);
    void (*AttachTransform)(Component* component, Transform* transform);
    void (*CallStart)(Component* component);
    void (*CallUpdate)(Component* component);
    void (*CallDestroy)(Component* component);
    // Installs the host lookups backing GetComponent<T> / GetComponents<T>.
    void (*InitComponentLookup)(Detail::FindComponentFn findComponent,
                                Detail::FindComponentsFn findComponents);
    // String parameters (field type 4). GetFieldString returns the current
    // value (valid until that field is changed or the component is destroyed);
    // SetFieldString copies the UTF-8 value, with nullptr treated as empty.
    const char* (*GetFieldString)(int classIndex, Component* component, int fieldIndex);
    void (*SetFieldString)(int classIndex, Component* component, int fieldIndex,
                           const char* value);
    // Script logging and cursor access. Append-only ABI: keep existing fields
    // in their original order and bump kScriptApiVersion for new entries.
    void (*InitDebug)(Detail::DebugLogFn log);
    void (*InitMouse)(Detail::GetMousePositionFn getPosition,
                      Detail::SetMousePositionFn setPosition);
    void (*InitMouseButtons)(Detail::MouseButtonFn getButton,
                             Detail::MouseButtonFn getButtonDown,
                             Detail::MouseButtonFn getButtonUp);
    void (*InitGameObject)(const Detail::GameObjectApi* objectApi);
    const char* (*GetClassSourcePath)(int classIndex);
    void (*SetFPS)(float fps);
    // FixedUpdate dispatch and its clock. Appended for API version 9.
    void (*CallFixedUpdate)(Component* component);
    void (*SetFixedInterval)(float seconds);
    void (*SetFixedTime)(float time);
    // Physics callbacks: event 0..2 = OnCollisionEnter / Stay / Exit,
    // 3..5 = OnTriggerEnter / Stay / Exit. `other` is the other Collider.
    void (*CallPhysicsEvent)(Component* component, int event, Collider* other);
    void (*InitFixedInterval)(Detail::SetFixedIntervalFn setter);
    // Audio playback and window control. Appended for API version 10.
    void (*InitAudio)(const Detail::AudioApi* audioApi);
    void (*InitWindow)(const Detail::WindowApi* windowApi);
    // Scene list and switching. Appended for API version 12.
    void (*InitScene)(const Detail::SceneApi* sceneApi);
    // Multiplayer script runtime. Appended for API version 13.
    void (*InitNetwork)(const Detail::NetworkApi* networkApi);
    int (*GetComponentObjectId)(Component* component);
    // Bit 0: class derives from IE::NetworkBehaviour.
    int (*GetClassFlags)(int classIndex);
    int (*GetNetworkVariableCount)(int classIndex);
    const char* (*GetNetworkVariableName)(int classIndex, int variableIndex);
    int (*GetNetworkVariableType)(int classIndex, int variableIndex);
    const char* (*GetNetworkVariableBlob)(int classIndex, Component* component,
                                          int variableIndex, int* outSize);
    void (*SetNetworkVariableBlob)(int classIndex, Component* component,
                                   int variableIndex, const char* data, int size);
    int (*GetRpcCount)(int classIndex);
    const char* (*GetRpcName)(int classIndex, int rpcIndex);
    int (*GetRpcKind)(int classIndex, int rpcIndex);
    void (*CallRpc)(int classIndex, Component* component, const char* method,
                    const char* data, int size);
    void (*CallNetworkEvent)(int classIndex, Component* component, int event,
                             int a, int b, const char* text);
    // Bit 0 syncPosition, bit 1 syncRotation, bit 2 syncScale,
    // bit 3 requireOwnershipForServerRpc. Returns 0 for non-network classes.
    int (*GetNetworkBehaviourFlags)(int classIndex, Component* component);
};

} // namespace IE

extern "C" __declspec(dllexport) const IE::ScriptApi* IE_GetScriptApi();
extern "C" __declspec(dllexport) int IE_GetScriptApiVersion();
