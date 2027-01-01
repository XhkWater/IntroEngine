#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace intro {

enum class ShortcutCategory : int {
    Editor = 0,
    View,
    Explorer,
    Scene,
    Outliner,
    MeshEdit,
    Material,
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
    // 运行 -> 运行服务器
    RunServer,
    // Code editor commands (find / replace / goto / comment / completion / tabs)
    CodeFind,
    CodeReplace,
    CodeGotoLine,
    CodeToggleComment,
    CodeCompletion,
    CodeFindNext,
    CodeCloseTab,
    CodeNextTab,
    CodePrevTab,
    // 视图 -> panel shortcuts (file explorer / code / scene / material / terminal)
    ViewExplorer,
    ViewCode,
    ViewScene,
    ViewMaterial,
    ViewTerminal,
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
    // Look through the selected object's Camera component; press again (or
    // Esc) to return to the unchanged editor view.
    SceneCameraPreview,
    // Blender-style fly navigation: WASD / QE + pointer look in the 3D view.
    SceneFlyNavigation,
    // Scene viewport modal transforms (Object Mode and Edit Mode)
    SceneGrab,
    SceneRotate,
    SceneScale,
    SceneAxisX,
    SceneAxisY,
    SceneAxisZ,
    SceneResetViewHome,
    SceneJoin,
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
    // Edit Mode (mesh geometry)
    MeshEditToggle,
    MeshEditSelectVertex,
    MeshEditSelectEdge,
    MeshEditSelectFace,
    MeshEditSelectAll,
    MeshEditDeselectAll,
    MeshEditInvertSelection,
    MeshEditExtrude,
    MeshEditSubdivide,
    // Blender-style Knife topology tool (K) and Connect Vertex Path (J).
    MeshEditKnife,
    MeshEditConnectVertexPath,
    MeshEditKnifeProject,
    MeshEditSeparate,
    MeshEditDelete,
    MeshEditDeleteAlt,
    // Material Mode (the first nine Mesh Renderers carry a shortcut)
    MaterialAssign1,
    MaterialAssign2,
    MaterialAssign3,
    MaterialAssign4,
    MaterialAssign5,
    MaterialAssign6,
    MaterialAssign7,
    MaterialAssign8,
    MaterialAssign9,
    Count,
};

constexpr int kShortcutActionCount = static_cast<int>(ShortcutAction::Count);

// The action assigned to Mesh Renderer `index` in Material Mode. Only the
// first nine renderers (index 0..8) carry a shortcut.
inline ShortcutAction MaterialAssignAction(int index) {
    return static_cast<ShortcutAction>(static_cast<int>(ShortcutAction::MaterialAssign1) +
                                       index);
}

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

// One shortcut registered by a plugin. Unlike the built-in ShortcutAction
// enum these are dynamic: they appear in 个性设置 → 快捷键 with their own
// category and persist in shortcuts.json under "pluginShortcuts".
struct PluginShortcutDef {
    std::string id;
    std::string label;
    std::string category;
    KeyBinding binding;
    KeyBinding baseline;
    KeyBinding defaultBinding;
};

ShortcutCategory ShortcutActionCategory(ShortcutAction action);
const char* ShortcutCategoryLabel(ShortcutCategory category);
const char* ShortcutActionId(ShortcutAction action);
const char* ShortcutActionLabel(ShortcutAction action);
int ShortcutIndex(ShortcutAction action);
// True when two actions can receive input in the same context. Handlers that
// never run together (for example the file explorer and Edit Mode) may share
// a key without one shadowing the other.
bool ShortcutCategoriesConflict(ShortcutCategory a, ShortcutCategory b);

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
    // Persists this instance's changed bindings. Saving acquires a cross-
    // process lock, merges with the latest shortcuts.json on disk and only
    // overrides actions that differ from the baseline loaded in this instance,
    // so two running editors editing different shortcuts keep both changes.
    bool Save(const std::filesystem::path& path);

    static KeyBinding DefaultBinding(ShortcutAction action);

    // Dynamic plugin shortcuts. RegisterPluginShortcut keeps an existing
    // binding when the same id is registered again (for example after a hot
    // reload) and otherwise starts from the stored user binding or `defaultBinding`.
    void RegisterPluginShortcut(const std::string& id, const std::string& label,
                                const std::string& category,
                                const std::string& defaultBinding);
    void UnregisterPluginShortcut(const std::string& id);
    int PluginShortcutCount() const { return static_cast<int>(pluginShortcuts_.size()); }
    const PluginShortcutDef& PluginShortcutAt(int index) const {
        return pluginShortcuts_[static_cast<size_t>(index)];
    }
    int FindPluginShortcut(const std::string& id) const;
    bool SetPluginShortcutBinding(int index, const KeyBinding& binding);
    bool SetPluginShortcutBinding(const std::string& id, const KeyBinding& binding);
    std::string DisplayPluginShortcut(int index) const;
    std::string DisplayPluginShortcut(const std::string& id) const;

private:
    std::array<KeyBinding, kShortcutActionCount> bindings_{};
    std::array<KeyBinding, kShortcutActionCount> baselineBindings_{};
    std::vector<PluginShortcutDef> pluginShortcuts_;
    // User bindings read from shortcuts.json keyed by plugin shortcut id, so a
    // shortcut registered after Load still picks up its saved binding.
    std::map<std::string, std::string> storedPluginBindings_;
};

} // namespace intro
