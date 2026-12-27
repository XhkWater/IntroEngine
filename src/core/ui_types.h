#pragma once

#include <cstdint>
#include <vector>

namespace intro {

enum class CursorType {
    Arrow,
    Hand,
    IBeam,
    ResizeHorizontal,
    ResizeVertical,
};

// Height of the editor's custom menu bar in DIPs. The panel workspace starts
// directly below it so a single panel covers the whole editor window.
constexpr float kEditorMenuBarHeight = 34.0f;

struct UiInput {
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    bool mousePressedRight = false;
    bool mouseReleasedRight = false;
    bool mouseDownRight = false;
    bool mouseDownMiddle = false;
    bool mousePressedMiddle = false;
    bool mouseReleasedMiddle = false;
    float scrollX = 0.0f;
    float scrollY = 0.0f;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    std::vector<int> keys;
    std::vector<uint32_t> chars;
    double time = 0.0;
    // Keys currently held down (polled state, GLFW key codes). `keys` carries
    // press / repeat edges for shortcuts and text; continuous controls such as
    // Blender-style fly navigation read this list instead.
    std::vector<int> keysHeld;
    // Relative pointer motion since the previous frame in the same pixel space
    // as mouseX / mouseY. Populated by the window while it captures the pointer
    // for fly navigation; absolute mouseX / mouseY then follow the virtual
    // (unbounded) cursor instead of the user's physical pointer.
    float pointerDeltaX = 0.0f;
    float pointerDeltaY = 0.0f;
};

} // namespace intro
