#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "core/common.h"
#include "core/ui_types.h"

namespace intro {

// Shared state for the single-line text inputs used across the UI (start page
// search / new project fields and the explorer's inline edits).
struct TextEditState {
    std::string text;
    size_t caret = 0;  // Active end of the selection.
    size_t anchor = 0; // Fixed end of the selection; caret == anchor means none.
    double blinkStart = 0.0;

    bool HasSelection() const { return caret != anchor; }
    size_t SelectionStart() const { return std::min(caret, anchor); }
    size_t SelectionEnd() const { return std::max(caret, anchor); }

    std::string SelectedText() const {
        if (!HasSelection()) {
            return {};
        }
        const size_t start = std::min(SelectionStart(), text.size());
        const size_t end = std::min(SelectionEnd(), text.size());
        return text.substr(start, end - start);
    }

    void ClearSelection() { anchor = caret; }

    void SetCaret(size_t position) {
        caret = AlignCodepointStart(std::min(position, text.size()));
        anchor = caret;
    }

    void SetSelection(size_t anchorPosition, size_t caretPosition) {
        anchor = AlignCodepointStart(std::min(anchorPosition, text.size()));
        caret = AlignCodepointStart(std::min(caretPosition, text.size()));
    }

    void SelectAll() {
        anchor = 0;
        caret = text.size();
    }

    void Normalize() {
        caret = AlignCodepointStart(std::min(caret, text.size()));
        anchor = AlignCodepointStart(std::min(anchor, text.size()));
    }

private:
    size_t AlignCodepointStart(size_t position) const {
        if (position >= text.size()) {
            return text.size();
        }
        while (position > 0 && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80) {
            --position;
        }
        return position;
    }
};

struct TextEditLimits {
    size_t maxBytes = 0;      // 0 means unlimited.
    size_t maxCodepoints = 0; // 0 means unlimited.
    bool tabToSpace = true;
    bool allowNewline = false;
};

std::string TextEditSanitize(const std::string& raw, bool tabToSpace,
                            bool allowNewline = false);
void TextEditClamp(TextEditState& state, const TextEditLimits& limits);

bool TextEditInsertText(TextEditState& state, const std::string& raw,
                        const TextEditLimits& limits);
bool TextEditInsertCodepoint(TextEditState& state, uint32_t codepoint,
                             const TextEditLimits& limits);
bool TextEditBackspace(TextEditState& state);
bool TextEditDelete(TextEditState& state);
bool TextEditMoveLeft(TextEditState& state, bool extendSelection);
bool TextEditMoveRight(TextEditState& state, bool extendSelection);
bool TextEditMoveHome(TextEditState& state, bool extendSelection);
bool TextEditMoveEnd(TextEditState& state, bool extendSelection);
// Selects the word (or whitespace run) under `position`; used by double-click.
void TextEditSelectWord(TextEditState& state, size_t position);
bool TextEditCopySelection(const TextEditState& state);
bool TextEditCutSelection(TextEditState& state);
bool TextEditPaste(TextEditState& state, const TextEditLimits& limits);

// Processes editing keys (arrows, Home/End, Backspace/Delete, Ctrl+A/C/X/V).
// Returns true when the text content changed.
bool TextEditHandleKeys(TextEditState& state, const UiInput& input,
                        const TextEditLimits& limits);
// Inserts printable characters from the frame. Returns true when text changed.
bool TextEditHandleChars(TextEditState& state, const UiInput& input,
                         const TextEditLimits& limits);

} // namespace intro
