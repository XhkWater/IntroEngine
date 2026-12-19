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
};

} // namespace intro
