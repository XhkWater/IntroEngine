#pragma once

#include <array>
#include <filesystem>
#include <string>

namespace intro {

enum class ShortcutCategory : int {
    Editor = 0,
    Explorer,
    Scene,
    Outliner,
    Count,
};

constexpr int kShortcutCategoryCount = static_cast<int>(ShortcutCategory::Count);

enum class ShortcutAction : int {
    Add = 0,
    Open,
    Save,
    SaveAs,
    Search,
    Undo,
    Redo,
    Settings,
    Compile,
    Run,
    // File explorer panel
    ExplorerNewFile,
    ExplorerNewFolder,
    ExplorerCopy,
    ExplorerCut,
    ExplorerPaste,
    ExplorerSelectAll,
    ExplorerRename,
    ExplorerDelete,
    // Scene editor viewport
    SceneViewFront,
    SceneViewBack,
    SceneViewRight,
    SceneViewLeft,
    SceneViewTop,
    SceneViewBottom,
    SceneOrbitLeft,
    SceneOrbitRight,
    SceneOrbitUp,
    SceneOrbitDown,
    SceneZoomIn,
    SceneZoomOut,
    ScenePerspective,
    SceneResetView,
    // Scene outliner
    OutlinerAddObject,
    OutlinerNewCollection,
    OutlinerSetChildObject,
    OutlinerCopy,
    OutlinerCut,
    OutlinerPaste,
    OutlinerSelectAll,
    OutlinerRename,
    OutlinerDelete,
    Count,
};

constexpr int kShortcutActionCount = static_cast<int>(ShortcutAction::Count);

struct KeyBinding {
    int key = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;

    bool Valid() const { return key != 0; }
    bool operator==(const KeyBinding& other) const {
        return key == other.key && ctrl == other.ctrl && shift == other.shift &&
               alt == other.alt;
    }
    bool operator!=(const KeyBinding& other) const { return !(*this == other); }
};

ShortcutCategory ShortcutActionCategory(ShortcutAction action);
const char* ShortcutCategoryLabel(ShortcutCategory category);
const char* ShortcutActionId(ShortcutAction action);
const char* ShortcutActionLabel(ShortcutAction action);
int ShortcutIndex(ShortcutAction action);

bool IsModifierKey(int key);
std::string FormatKeyBinding(const KeyBinding& binding);
bool ParseKeyBinding(const std::string& text, KeyBinding& out);

class ShortcutManager {
public:
    ShortcutManager();

    void ResetDefaults();
    KeyBinding Binding(ShortcutAction action) const;
    void SetBinding(ShortcutAction action, const KeyBinding& binding);
    std::string Display(ShortcutAction action) const;

    bool Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;

    static KeyBinding DefaultBinding(ShortcutAction action);

private:
    std::array<KeyBinding, kShortcutActionCount> bindings_{};
};

} // namespace intro
