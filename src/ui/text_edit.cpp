#include "ui/text_edit.h"

#include "core/platform.h"

#include <GLFW/glfw3.h>

namespace intro {
namespace {

bool DeleteSelection(TextEditState& state) {
    if (!state.HasSelection()) {
        return false;
    }
    const size_t start = state.SelectionStart();
    const size_t end = state.SelectionEnd();
    state.text.erase(start, end - start);
    state.caret = start;
    state.anchor = start;
    return true;
}

bool IsModifierKey(int key) {
    switch (key) {
    case GLFW_KEY_LEFT_SHIFT:
    case GLFW_KEY_RIGHT_SHIFT:
    case GLFW_KEY_LEFT_CONTROL:
    case GLFW_KEY_RIGHT_CONTROL:
    case GLFW_KEY_LEFT_ALT:
    case GLFW_KEY_RIGHT_ALT:
    case GLFW_KEY_LEFT_SUPER:
    case GLFW_KEY_RIGHT_SUPER:
        return true;
    default:
        return false;
    }
}

} // namespace

std::string TextEditSanitize(const std::string& raw, bool tabToSpace) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte == 0 || byte == '\r' || byte == '\n') {
            continue;
        }
        if (byte == '\t') {
            if (tabToSpace) {
                out.push_back(' ');
            }
            continue;
        }
        if (byte < 32 || byte == 127) {
            continue;
        }
        out.push_back(c);
    }
    return out;
}

void TextEditClamp(TextEditState& state, const TextEditLimits& limits) {
    size_t keepBytes = state.text.size();
    if (limits.maxBytes > 0 || limits.maxCodepoints > 0) {
        size_t index = 0;
        size_t allowedBytes = 0;
        size_t count = 0;
        while (index < state.text.size()) {
            (void)Utf8Decode(state.text, index);
            if (limits.maxCodepoints > 0 && count >= limits.maxCodepoints) {
                break;
            }
            if (limits.maxBytes > 0 && index > limits.maxBytes) {
                break;
            }
            allowedBytes = index;
            ++count;
        }
        keepBytes = allowedBytes;
    }
    if (state.text.size() > keepBytes) {
        state.text.resize(keepBytes);
    }
    if (state.caret > state.text.size()) {
        state.caret = state.text.size();
    }
    if (state.anchor > state.text.size()) {
        state.anchor = state.text.size();
    }
    state.Normalize();
}

bool TextEditInsertText(TextEditState& state, const std::string& raw,
                        const TextEditLimits& limits) {
    const std::string clean = TextEditSanitize(raw, limits.tabToSpace);
    if (clean.empty()) {
        return false;
    }
    DeleteSelection(state);
    state.text.insert(state.caret, clean);
    state.caret += clean.size();
    state.anchor = state.caret;
    TextEditClamp(state, limits);
    return true;
}

bool TextEditInsertCodepoint(TextEditState& state, uint32_t codepoint,
                             const TextEditLimits& limits) {
    if (codepoint < 0x20 || codepoint == 0x7F) {
        return false;
    }
    DeleteSelection(state);
    const std::string encoded = Utf8Encode(codepoint);
    state.text.insert(state.caret, encoded);
    state.caret += encoded.size();
    state.anchor = state.caret;
    TextEditClamp(state, limits);
    return true;
}

bool TextEditBackspace(TextEditState& state) {
    if (state.HasSelection()) {
        return DeleteSelection(state);
    }
    if (state.caret == 0) {
        return false;
    }
    const size_t previous = Utf8PrevIndex(state.text, state.caret);
    state.text.erase(previous, state.caret - previous);
    state.caret = previous;
    state.anchor = previous;
    return true;
}

bool TextEditDelete(TextEditState& state) {
    if (state.HasSelection()) {
        return DeleteSelection(state);
    }
    if (state.caret >= state.text.size()) {
        return false;
    }
    const size_t next = Utf8NextIndex(state.text, state.caret);
    state.text.erase(state.caret, next - state.caret);
    state.anchor = state.caret;
    return true;
}

bool TextEditMoveLeft(TextEditState& state, bool extendSelection) {
    if (!extendSelection && state.HasSelection()) {
        // A plain Left collapses a selection to its left edge.
        const size_t start = state.SelectionStart();
        const bool moved = state.caret != start;
        state.caret = start;
        state.anchor = start;
        return moved;
    }
    const size_t previous = Utf8PrevIndex(state.text, state.caret);
    const bool moved = previous != state.caret;
    state.caret = previous;
    if (!extendSelection) {
        state.anchor = previous;
    }
    return moved;
}

bool TextEditMoveRight(TextEditState& state, bool extendSelection) {
    if (!extendSelection && state.HasSelection()) {
        // A plain Right collapses a selection to its right edge.
        const size_t end = state.SelectionEnd();
        const bool moved = state.caret != end;
        state.caret = end;
        state.anchor = end;
        return moved;
    }
    const size_t next = Utf8NextIndex(state.text, state.caret);
    const bool moved = next != state.caret;
    state.caret = next;
    if (!extendSelection) {
        state.anchor = next;
    }
    return moved;
}

bool TextEditMoveHome(TextEditState& state, bool extendSelection) {
    const bool moved = state.caret != 0;
    state.caret = 0;
    if (!extendSelection) {
        state.anchor = 0;
    }
    return moved;
}

bool TextEditMoveEnd(TextEditState& state, bool extendSelection) {
    const bool moved = state.caret != state.text.size();
    state.caret = state.text.size();
    if (!extendSelection) {
        state.anchor = state.caret;
    }
    return moved;
}

bool TextEditCopySelection(const TextEditState& state) {
    if (!state.HasSelection()) {
        return false;
    }
    return platform::SetClipboardUtf8(state.SelectedText());
}

bool TextEditCutSelection(TextEditState& state) {
    if (!state.HasSelection()) {
        return false;
    }
    const std::string selected = state.SelectedText();
    if (!selected.empty()) {
        (void)platform::SetClipboardUtf8(selected);
    }
    return DeleteSelection(state);
}

bool TextEditPaste(TextEditState& state, const TextEditLimits& limits) {
    const std::string clipboard = platform::GetClipboardUtf8();
    if (clipboard.empty()) {
        return false;
    }
    return TextEditInsertText(state, clipboard, limits);
}

bool TextEditHandleKeys(TextEditState& state, const UiInput& input,
                        const TextEditLimits& limits) {
    bool changed = false;
    for (int key : input.keys) {
        if (IsModifierKey(key)) {
            continue;
        }
        if (input.alt) {
            continue;
        }
        const bool ctrl = input.ctrl;
        const bool shift = input.shift;
        switch (key) {
        case GLFW_KEY_A:
            if (ctrl) {
                state.SelectAll();
            }
            break;
        case GLFW_KEY_C:
            if (ctrl) {
                (void)TextEditCopySelection(state);
            }
            break;
        case GLFW_KEY_X:
            if (ctrl) {
                const bool hadSelection = state.HasSelection();
                changed = TextEditCutSelection(state) || changed;
                // Cutting an empty selection is a no-op; cutting text changes it.
                (void)hadSelection;
            }
            break;
        case GLFW_KEY_V:
            if (ctrl) {
                changed = TextEditPaste(state, limits) || changed;
            }
            break;
        case GLFW_KEY_LEFT:
            (void)TextEditMoveLeft(state, shift);
            break;
        case GLFW_KEY_RIGHT:
            (void)TextEditMoveRight(state, shift);
            break;
        case GLFW_KEY_HOME:
            (void)TextEditMoveHome(state, shift);
            break;
        case GLFW_KEY_END:
            (void)TextEditMoveEnd(state, shift);
            break;
        case GLFW_KEY_BACKSPACE:
            if (!ctrl) {
                changed = TextEditBackspace(state) || changed;
            }
            break;
        case GLFW_KEY_DELETE:
            if (!ctrl) {
                changed = TextEditDelete(state) || changed;
            }
            break;
        default:
            break;
        }
    }
    return changed;
}

bool TextEditHandleChars(TextEditState& state, const UiInput& input,
                         const TextEditLimits& limits) {
    if (input.ctrl || input.alt) {
        return false;
    }
    bool changed = false;
    for (uint32_t codepoint : input.chars) {
        if (codepoint < 0x20 || codepoint == 0x7F) {
            continue;
        }
        changed = TextEditInsertCodepoint(state, codepoint, limits) || changed;
    }
    return changed;
}

} // namespace intro
