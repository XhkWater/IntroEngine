#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/common.h"
#include "scene/scene.h"
#include "ui/text_edit.h"

namespace intro {

class DrawList;
class FontAtlas;

// Camera basis used by UI widgets. `forward` points from the eye into the
// scene; `right` and `up` describe screen right / screen up.
struct UiWidgetCamera {
    Vec3 eye{0.0f, -10.0f, 0.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 0.0f, 1.0f};
    Vec3 forward{0.0f, 1.0f, 0.0f};
    bool perspective = true;
    float tanHalfFov = 0.57735026f;
    float orthoSize = 5.0f;
    float nearPlane = 0.05f;
    float farPlane = 1000.0f;
};

struct UiWidgetInput {
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    std::vector<uint32_t> chars;
    // GLFW key codes for key-down / repeat edges (Backspace, Enter, Escape,
    // Left / Right / Home / End are handled; printable text uses `chars`).
    std::vector<int> keys;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
};

// Software-rendered runtime widgets. Every UI widget must live below a UIPanel;
// the panel provides the 3D / HUD placement and background, while its child
// widgets are laid out in 2D design-pixel X/Y relative to the panel centre
// (their own Z is ignored; rotation.z turns them inside the panel plane).
// Update() owns interaction and
// mutates the scene's UI element fields (checked / value / inputText); Draw()
// is read-only.
class UiWidgetSystem {
public:
    void Reset();

    // Computes widget screen quads for the current document and applies one
    // frame of mouse / keyboard interaction. Call before script Update so the
    // scripts observe this frame's text, slider value and click pulse.
    void Update(SceneDocument& document, const Vec2& viewportSize,
                const UiWidgetCamera& camera, const UiWidgetInput& input, float deltaTime,
                FontAtlas* fonts = nullptr,
                const std::filesystem::path& projectRoot = {});

    // Rasterises and records all visible panels and widgets into `drawList`.
    // drawHud=false skips HUD panels (used by the editor's debug-HUD toggle);
    // world-space panels are always drawn.
    void Draw(const SceneDocument& document, const Vec2& viewportSize,
              const UiWidgetCamera& camera, FontAtlas& fonts, DrawList& drawList,
              const std::filesystem::path& projectRoot, bool interactive = true,
              const Vec2& viewportOrigin = Vec2{0.0f, 0.0f}, bool drawHud = true);

    bool WasClicked(int objectId) const;
    bool IsDragging(int objectId) const;
    void ClearInteraction();
    // Last on-screen quad (even when the widget was hidden this frame, the
    // helper returns false). Useful for automated input tests.
    bool WidgetScreenRect(int objectId, Rect& out) const;
    bool WidgetQuad(int objectId, Vec2 corners[4]) const;
    // Top-most UI object under a point, using the geometry from the latest
    // Draw(). Includes panels and widgets (HUD layers win by smaller number).
    int HitTest(const SceneDocument& document, float x, float y) const;
    int LastDrawnWidgetCount() const { return lastDrawnWidgetCount_; }
    int LastDrawnPanelCount() const { return lastDrawnPanelCount_; }
    float LastHudScale(int objectId) const;

private:
    struct WidgetState {
        bool focused = false;
        bool dragging = false;
        double blinkStart = 0.0;
        TextEditState edit;
        bool editActive = false;
        double lastClickTime = -10000.0;
        float lastClickX = 0.0f;
        float lastClickY = 0.0f;
        int clickCount = 0;
        bool mouseSelecting = false;
    };
    struct WidgetGeometry {
        int objectId = -1;
        bool hud = false;
        bool isPanel = false;
        int layer = 0;
        Vec2 corners[4]{};
        float depth = 0.0f;
    };
    struct CachedBitmap {
        uint64_t key = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<Color> pixels;
    };

    std::unordered_map<int, WidgetState> states_;
    std::unordered_map<int, WidgetGeometry> geometry_;
    std::unordered_map<int, CachedBitmap> bitmaps_;
    std::unordered_map<int, float> hudScales_;
    std::vector<int> clicked_;
    int hoverId_ = -1;
    int pressedId_ = -1;
    int focusedId_ = -1;
    int draggingId_ = -1;
    double time_ = 0.0;
    int lastDrawnWidgetCount_ = 0;
    int lastDrawnPanelCount_ = 0;

    void ApplySliderValue(SceneDocument& document, const WidgetGeometry& geometry,
                          float mouseX, float mouseY);
    size_t InputCaretPosition(const SceneUiElement& ui, const WidgetGeometry& geometry,
                              float mouseX, float mouseY, FontAtlas* fonts,
                              const std::filesystem::path& projectRoot,
                              const TextEditState* draft = nullptr) const;
};

} // namespace intro
