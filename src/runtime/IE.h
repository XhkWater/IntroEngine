#pragma once

// Intro Engine script runtime API. User components include this header
// indirectly: the editor compiles a generated glue file that includes IE.h
// first and then every attached user .cpp file.
//
// Example:
//   class MyComponent : public IE::Component {
//   public:
//       float speed = 5.0f;
//       void Update() {
//           if (IE::Input::GetKey(IE::KeyCode::Space))
//               GetComponent<IE::Transform>()->position +=
//                   IE::Vector3::up * speed * IE::Time::deltaTime;
//       }
//   };

#include <cstddef>

namespace IE {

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

// The engine-owned transform of the object this component is attached to.
// Layout must stay in sync with ScriptTransform in src/scripting.h.
struct Transform {
    Vector3 position;
    Vector3 rotation;
    Vector3 scale{1.0f, 1.0f, 1.0f};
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

namespace Detail {
using GetKeyFn = bool (*)(int key);
inline GetKeyFn g_getKey = nullptr;
inline float g_deltaTime = 0.0f;
} // namespace Detail

struct Time {
    static float GetDeltaTime() { return Detail::g_deltaTime; }
    static float DeltaTime() { return Detail::g_deltaTime; }
    // Static data member so `IE::Time::deltaTime` works as a value.
    inline static float deltaTime = 0.0f;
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
};

class Component {
public:
    virtual ~Component() = default;

    // Lifecycle hooks. User components define any subset (normally without
    // `override` in the concise example syntax); these empty defaults make
    // the generated glue's base-class calls valid and dispatch to the user's
    // methods when present.
    virtual void Start() {}
    virtual void Update() {}
    virtual void Destroy() {}

    template <typename T>
    T* GetComponent();

    Transform* transform_ = nullptr;
};

template <>
inline Transform* Component::GetComponent<Transform>() {
    return transform_;
}

template <typename T>
inline T* Component::GetComponent() {
    return nullptr;
}

// ABI shared between the editor / player host and the generated script glue.
// Field type codes: 0 = float, 1 = int, 2 = bool, 3 = Vector3 (double[3]).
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
};

} // namespace IE

extern "C" __declspec(dllexport) const IE::ScriptApi* IE_GetScriptApi();
