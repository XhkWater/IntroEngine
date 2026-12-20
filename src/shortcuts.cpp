#include "shortcuts.h"

#include "common.h"

#include <GLFW/glfw3.h>

#include <cctype>
#include <fstream>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace intro {
namespace {

using json = nlohmann::json;

struct KeyNameEntry {
    int key;
    const char* name;
};

const KeyNameEntry kKeyNames[] = {
    {GLFW_KEY_SPACE, "Space"},
    {GLFW_KEY_APOSTROPHE, "'"},
    {GLFW_KEY_COMMA, ","},
    {GLFW_KEY_MINUS, "-"},
    {GLFW_KEY_PERIOD, "."},
    {GLFW_KEY_SLASH, "/"},
    {GLFW_KEY_0, "0"},
    {GLFW_KEY_1, "1"},
    {GLFW_KEY_2, "2"},
    {GLFW_KEY_3, "3"},
    {GLFW_KEY_4, "4"},
    {GLFW_KEY_5, "5"},
    {GLFW_KEY_6, "6"},
    {GLFW_KEY_7, "7"},
    {GLFW_KEY_8, "8"},
    {GLFW_KEY_9, "9"},
    {GLFW_KEY_SEMICOLON, ";"},
    {GLFW_KEY_EQUAL, "="},
    {GLFW_KEY_A, "A"},
    {GLFW_KEY_B, "B"},
    {GLFW_KEY_C, "C"},
    {GLFW_KEY_D, "D"},
    {GLFW_KEY_E, "E"},
    {GLFW_KEY_F, "F"},
    {GLFW_KEY_G, "G"},
    {GLFW_KEY_H, "H"},
    {GLFW_KEY_I, "I"},
    {GLFW_KEY_J, "J"},
    {GLFW_KEY_K, "K"},
    {GLFW_KEY_L, "L"},
    {GLFW_KEY_M, "M"},
    {GLFW_KEY_N, "N"},
    {GLFW_KEY_O, "O"},
    {GLFW_KEY_P, "P"},
    {GLFW_KEY_Q, "Q"},
    {GLFW_KEY_R, "R"},
    {GLFW_KEY_S, "S"},
    {GLFW_KEY_T, "T"},
    {GLFW_KEY_U, "U"},
    {GLFW_KEY_V, "V"},
    {GLFW_KEY_W, "W"},
    {GLFW_KEY_X, "X"},
    {GLFW_KEY_Y, "Y"},
    {GLFW_KEY_Z, "Z"},
    {GLFW_KEY_LEFT_BRACKET, "["},
    {GLFW_KEY_BACKSLASH, "\\"},
    {GLFW_KEY_RIGHT_BRACKET, "]"},
    {GLFW_KEY_GRAVE_ACCENT, "`"},
    {GLFW_KEY_ESCAPE, "Esc"},
    {GLFW_KEY_ENTER, "Enter"},
    {GLFW_KEY_TAB, "Tab"},
    {GLFW_KEY_BACKSPACE, "Backspace"},
    {GLFW_KEY_INSERT, "Insert"},
    {GLFW_KEY_DELETE, "Delete"},
    {GLFW_KEY_RIGHT, "Right"},
    {GLFW_KEY_LEFT, "Left"},
    {GLFW_KEY_DOWN, "Down"},
    {GLFW_KEY_UP, "Up"},
    {GLFW_KEY_PAGE_UP, "PgUp"},
    {GLFW_KEY_PAGE_DOWN, "PgDn"},
    {GLFW_KEY_HOME, "Home"},
    {GLFW_KEY_END, "End"},
    {GLFW_KEY_CAPS_LOCK, "CapsLock"},
    {GLFW_KEY_SCROLL_LOCK, "ScrollLock"},
    {GLFW_KEY_NUM_LOCK, "NumLock"},
    {GLFW_KEY_PRINT_SCREEN, "PrintScreen"},
    {GLFW_KEY_PAUSE, "Pause"},
    {GLFW_KEY_F1, "F1"},
    {GLFW_KEY_F2, "F2"},
    {GLFW_KEY_F3, "F3"},
    {GLFW_KEY_F4, "F4"},
    {GLFW_KEY_F5, "F5"},
    {GLFW_KEY_F6, "F6"},
    {GLFW_KEY_F7, "F7"},
    {GLFW_KEY_F8, "F8"},
    {GLFW_KEY_F9, "F9"},
    {GLFW_KEY_F10, "F10"},
    {GLFW_KEY_F11, "F11"},
    {GLFW_KEY_F12, "F12"},
    {GLFW_KEY_F13, "F13"},
    {GLFW_KEY_F14, "F14"},
    {GLFW_KEY_F15, "F15"},
    {GLFW_KEY_F16, "F16"},
    {GLFW_KEY_F17, "F17"},
    {GLFW_KEY_F18, "F18"},
    {GLFW_KEY_F19, "F19"},
    {GLFW_KEY_F20, "F20"},
    {GLFW_KEY_F21, "F21"},
    {GLFW_KEY_F22, "F22"},
    {GLFW_KEY_F23, "F23"},
    {GLFW_KEY_F24, "F24"},
    {GLFW_KEY_F25, "F25"},
    {GLFW_KEY_KP_0, "Num0"},
    {GLFW_KEY_KP_1, "Num1"},
    {GLFW_KEY_KP_2, "Num2"},
    {GLFW_KEY_KP_3, "Num3"},
    {GLFW_KEY_KP_4, "Num4"},
    {GLFW_KEY_KP_5, "Num5"},
    {GLFW_KEY_KP_6, "Num6"},
    {GLFW_KEY_KP_7, "Num7"},
    {GLFW_KEY_KP_8, "Num8"},
    {GLFW_KEY_KP_9, "Num9"},
    {GLFW_KEY_KP_DECIMAL, "Num."},
    {GLFW_KEY_KP_DIVIDE, "Num/"},
    {GLFW_KEY_KP_MULTIPLY, "Num*"},
    {GLFW_KEY_KP_SUBTRACT, "Num-"},
    {GLFW_KEY_KP_ADD, "Num+"},
    {GLFW_KEY_KP_ENTER, "NumEnter"},
    {GLFW_KEY_KP_EQUAL, "Num="},
};

const char* KeyName(int key) {
    for (const KeyNameEntry& entry : kKeyNames) {
        if (entry.key == key) {
            return entry.name;
        }
    }
    return nullptr;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

int KeyFromName(std::string_view name) {
    for (const KeyNameEntry& entry : kKeyNames) {
        if (EqualsIgnoreCase(name, entry.name)) {
            return entry.key;
        }
    }
    return 0;
}

} // namespace

ShortcutCategory ShortcutActionCategory(ShortcutAction action) {
    switch (action) {
    case ShortcutAction::ExplorerNewFile:
    case ShortcutAction::ExplorerNewFolder:
    case ShortcutAction::ExplorerCopy:
    case ShortcutAction::ExplorerCut:
    case ShortcutAction::ExplorerPaste:
    case ShortcutAction::ExplorerSelectAll:
    case ShortcutAction::ExplorerRename:
    case ShortcutAction::ExplorerDelete:
        return ShortcutCategory::Explorer;
    case ShortcutAction::SceneViewFront:
    case ShortcutAction::SceneViewBack:
    case ShortcutAction::SceneViewRight:
    case ShortcutAction::SceneViewLeft:
    case ShortcutAction::SceneViewTop:
    case ShortcutAction::SceneViewBottom:
    case ShortcutAction::SceneOrbitLeft:
    case ShortcutAction::SceneOrbitRight:
    case ShortcutAction::SceneOrbitUp:
    case ShortcutAction::SceneOrbitDown:
    case ShortcutAction::SceneZoomIn:
    case ShortcutAction::SceneZoomOut:
    case ShortcutAction::ScenePerspective:
    case ShortcutAction::SceneResetView:
        return ShortcutCategory::Scene;
    case ShortcutAction::OutlinerAddObject:
    case ShortcutAction::OutlinerNewCollection:
    case ShortcutAction::OutlinerSetChildObject:
    case ShortcutAction::OutlinerCopy:
    case ShortcutAction::OutlinerCut:
    case ShortcutAction::OutlinerPaste:
    case ShortcutAction::OutlinerSelectAll:
    case ShortcutAction::OutlinerRename:
    case ShortcutAction::OutlinerDelete:
        return ShortcutCategory::Outliner;
    default:
        return ShortcutCategory::Editor;
    }
}

const char* ShortcutCategoryLabel(ShortcutCategory category) {
    switch (category) {
    case ShortcutCategory::Editor:
        return "编辑器";
    case ShortcutCategory::Explorer:
        return "文件资源管理器";
    case ShortcutCategory::Scene:
        return "场景编辑器";
    case ShortcutCategory::Outliner:
        return "场景大纲";
    case ShortcutCategory::Count:
        break;
    }
    return "";
}

const char* ShortcutActionId(ShortcutAction action) {
    switch (action) {
    case ShortcutAction::Add:
        return "add";
    case ShortcutAction::Open:
        return "open";
    case ShortcutAction::Save:
        return "save";
    case ShortcutAction::SaveAs:
        return "save_as";
    case ShortcutAction::Search:
        return "search";
    case ShortcutAction::Undo:
        return "undo";
    case ShortcutAction::Redo:
        return "redo";
    case ShortcutAction::Settings:
        return "settings";
    case ShortcutAction::Compile:
        return "compile";
    case ShortcutAction::Run:
        return "run";
    case ShortcutAction::ExplorerNewFile:
        return "explorer.new_file";
    case ShortcutAction::ExplorerNewFolder:
        return "explorer.new_folder";
    case ShortcutAction::ExplorerCopy:
        return "explorer.copy";
    case ShortcutAction::ExplorerCut:
        return "explorer.cut";
    case ShortcutAction::ExplorerPaste:
        return "explorer.paste";
    case ShortcutAction::ExplorerSelectAll:
        return "explorer.select_all";
    case ShortcutAction::ExplorerRename:
        return "explorer.rename";
    case ShortcutAction::ExplorerDelete:
        return "explorer.delete";
    case ShortcutAction::SceneViewFront:
        return "scene.view_front";
    case ShortcutAction::SceneViewBack:
        return "scene.view_back";
    case ShortcutAction::SceneViewRight:
        return "scene.view_right";
    case ShortcutAction::SceneViewLeft:
        return "scene.view_left";
    case ShortcutAction::SceneViewTop:
        return "scene.view_top";
    case ShortcutAction::SceneViewBottom:
        return "scene.view_bottom";
    case ShortcutAction::SceneOrbitLeft:
        return "scene.orbit_left";
    case ShortcutAction::SceneOrbitRight:
        return "scene.orbit_right";
    case ShortcutAction::SceneOrbitUp:
        return "scene.orbit_up";
    case ShortcutAction::SceneOrbitDown:
        return "scene.orbit_down";
    case ShortcutAction::SceneZoomIn:
        return "scene.zoom_in";
    case ShortcutAction::SceneZoomOut:
        return "scene.zoom_out";
    case ShortcutAction::ScenePerspective:
        return "scene.perspective";
    case ShortcutAction::SceneResetView:
        return "scene.reset_view";
    case ShortcutAction::OutlinerAddObject:
        return "outliner.add_object";
    case ShortcutAction::OutlinerNewCollection:
        return "outliner.new_collection";
    case ShortcutAction::OutlinerSetChildObject:
        return "outliner.set_child_object";
    case ShortcutAction::OutlinerCopy:
        return "outliner.copy";
    case ShortcutAction::OutlinerCut:
        return "outliner.cut";
    case ShortcutAction::OutlinerPaste:
        return "outliner.paste";
    case ShortcutAction::OutlinerSelectAll:
        return "outliner.select_all";
    case ShortcutAction::OutlinerRename:
        return "outliner.rename";
    case ShortcutAction::OutlinerDelete:
        return "outliner.delete";
    default:
        return "";
    }
}

const char* ShortcutActionLabel(ShortcutAction action) {
    switch (action) {
    case ShortcutAction::Add:
        return "添加";
    case ShortcutAction::Open:
        return "打开";
    case ShortcutAction::Save:
        return "保存";
    case ShortcutAction::SaveAs:
        return "另存为";
    case ShortcutAction::Search:
        return "搜索";
    case ShortcutAction::Undo:
        return "撤销";
    case ShortcutAction::Redo:
        return "重做";
    case ShortcutAction::Settings:
        return "设置";
    case ShortcutAction::Compile:
        return "编译";
    case ShortcutAction::Run:
        return "运行";
    case ShortcutAction::ExplorerNewFile:
        return "新建文件";
    case ShortcutAction::ExplorerNewFolder:
        return "新建文件夹";
    case ShortcutAction::ExplorerCopy:
        return "复制";
    case ShortcutAction::ExplorerCut:
        return "剪切";
    case ShortcutAction::ExplorerPaste:
        return "粘贴";
    case ShortcutAction::ExplorerSelectAll:
        return "全选";
    case ShortcutAction::ExplorerRename:
        return "重命名";
    case ShortcutAction::ExplorerDelete:
        return "删除";
    case ShortcutAction::SceneViewFront:
        return "前视图";
    case ShortcutAction::SceneViewBack:
        return "后视图";
    case ShortcutAction::SceneViewRight:
        return "右视图";
    case ShortcutAction::SceneViewLeft:
        return "左视图";
    case ShortcutAction::SceneViewTop:
        return "顶视图";
    case ShortcutAction::SceneViewBottom:
        return "底视图";
    case ShortcutAction::SceneOrbitLeft:
        return "向左旋转";
    case ShortcutAction::SceneOrbitRight:
        return "向右旋转";
    case ShortcutAction::SceneOrbitUp:
        return "向上旋转";
    case ShortcutAction::SceneOrbitDown:
        return "向下旋转";
    case ShortcutAction::SceneZoomIn:
        return "放大视图";
    case ShortcutAction::SceneZoomOut:
        return "缩小视图";
    case ShortcutAction::ScenePerspective:
        return "切换透视 / 正交";
    case ShortcutAction::SceneResetView:
        return "复位视角";
    case ShortcutAction::OutlinerAddObject:
        return "添加物体";
    case ShortcutAction::OutlinerNewCollection:
        return "新建集合";
    case ShortcutAction::OutlinerSetChildObject:
        return "设置子物体";
    case ShortcutAction::OutlinerCopy:
        return "复制";
    case ShortcutAction::OutlinerCut:
        return "剪切";
    case ShortcutAction::OutlinerPaste:
        return "粘贴";
    case ShortcutAction::OutlinerSelectAll:
        return "全选";
    case ShortcutAction::OutlinerRename:
        return "重命名";
    case ShortcutAction::OutlinerDelete:
        return "删除";
    default:
        return "";
    }
}

int ShortcutIndex(ShortcutAction action) {
    const int index = static_cast<int>(action);
    return index >= 0 && index < kShortcutActionCount ? index : -1;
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

std::string FormatKeyBinding(const KeyBinding& binding) {
    if (!binding.Valid()) {
        return {};
    }
    const char* name = KeyName(binding.key);
    if (!name) {
        return {};
    }
    std::string text;
    if (binding.ctrl) {
        text += "Ctrl+";
    }
    if (binding.shift) {
        text += "Shift+";
    }
    if (binding.alt) {
        text += "Alt+";
    }
    text += name;
    return text;
}

bool ParseKeyBinding(const std::string& text, KeyBinding& out) {
    out = KeyBinding{};
    std::vector<std::string_view> tokens;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t plus = text.find('+', start);
        if (plus == std::string::npos) {
            tokens.emplace_back(text.data() + start, text.size() - start);
            break;
        }
        tokens.emplace_back(text.data() + start, plus - start);
        start = plus + 1;
    }
    if (tokens.empty() || tokens.back().empty()) {
        return false;
    }

    KeyBinding parsed;
    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        const std::string_view token = tokens[i];
        if (EqualsIgnoreCase(token, "ctrl") || EqualsIgnoreCase(token, "control") ||
            EqualsIgnoreCase(token, "ctl")) {
            parsed.ctrl = true;
        } else if (EqualsIgnoreCase(token, "shift")) {
            parsed.shift = true;
        } else if (EqualsIgnoreCase(token, "alt") || EqualsIgnoreCase(token, "option")) {
            parsed.alt = true;
        } else {
            return false;
        }
    }
    const int key = KeyFromName(tokens.back());
    if (key == 0 || IsModifierKey(key)) {
        return false;
    }
    parsed.key = key;
    out = parsed;
    return true;
}

ShortcutManager::ShortcutManager() { ResetDefaults(); }

KeyBinding ShortcutManager::DefaultBinding(ShortcutAction action) {
    KeyBinding binding;
    switch (action) {
    case ShortcutAction::Add:
        binding.key = GLFW_KEY_T;
        binding.ctrl = true;
        break;
    case ShortcutAction::Open:
        binding.key = GLFW_KEY_O;
        binding.ctrl = true;
        break;
    case ShortcutAction::Save:
        binding.key = GLFW_KEY_S;
        binding.ctrl = true;
        break;
    case ShortcutAction::SaveAs:
        binding.key = GLFW_KEY_S;
        binding.ctrl = true;
        binding.shift = true;
        break;
    case ShortcutAction::Search:
        binding.key = GLFW_KEY_P;
        binding.ctrl = true;
        binding.shift = true;
        break;
    case ShortcutAction::Undo:
        binding.key = GLFW_KEY_Z;
        binding.ctrl = true;
        break;
    case ShortcutAction::Redo:
        binding.key = GLFW_KEY_Y;
        binding.ctrl = true;
        break;
    case ShortcutAction::Settings:
        binding.key = GLFW_KEY_COMMA;
        binding.ctrl = true;
        break;
    case ShortcutAction::Compile:
        binding.key = GLFW_KEY_B;
        binding.ctrl = true;
        binding.shift = true;
        break;
    case ShortcutAction::Run:
        binding.key = GLFW_KEY_F5;
        binding.ctrl = true;
        break;
    case ShortcutAction::ExplorerNewFile:
        binding.key = GLFW_KEY_N;
        binding.ctrl = true;
        binding.alt = true;
        break;
    case ShortcutAction::ExplorerNewFolder:
        binding.key = GLFW_KEY_M;
        binding.ctrl = true;
        binding.alt = true;
        break;
    case ShortcutAction::ExplorerCopy:
        binding.key = GLFW_KEY_C;
        binding.ctrl = true;
        break;
    case ShortcutAction::ExplorerCut:
        binding.key = GLFW_KEY_X;
        binding.ctrl = true;
        break;
    case ShortcutAction::ExplorerPaste:
        binding.key = GLFW_KEY_V;
        binding.ctrl = true;
        break;
    case ShortcutAction::ExplorerSelectAll:
        binding.key = GLFW_KEY_A;
        binding.ctrl = true;
        break;
    case ShortcutAction::ExplorerRename:
        binding.key = GLFW_KEY_F2;
        break;
    case ShortcutAction::ExplorerDelete:
        binding.key = GLFW_KEY_DELETE;
        break;
    case ShortcutAction::SceneViewFront:
        binding.key = GLFW_KEY_KP_1;
        break;
    case ShortcutAction::SceneViewBack:
        binding.key = GLFW_KEY_KP_1;
        binding.ctrl = true;
        break;
    case ShortcutAction::SceneViewRight:
        binding.key = GLFW_KEY_KP_3;
        break;
    case ShortcutAction::SceneViewLeft:
        binding.key = GLFW_KEY_KP_3;
        binding.ctrl = true;
        break;
    case ShortcutAction::SceneViewTop:
        binding.key = GLFW_KEY_KP_7;
        break;
    case ShortcutAction::SceneViewBottom:
        binding.key = GLFW_KEY_KP_7;
        binding.ctrl = true;
        break;
    case ShortcutAction::SceneOrbitLeft:
        binding.key = GLFW_KEY_KP_4;
        break;
    case ShortcutAction::SceneOrbitRight:
        binding.key = GLFW_KEY_KP_6;
        break;
    case ShortcutAction::SceneOrbitUp:
        binding.key = GLFW_KEY_KP_8;
        break;
    case ShortcutAction::SceneOrbitDown:
        binding.key = GLFW_KEY_KP_2;
        break;
    case ShortcutAction::SceneZoomIn:
        binding.key = GLFW_KEY_KP_ADD;
        break;
    case ShortcutAction::SceneZoomOut:
        binding.key = GLFW_KEY_KP_SUBTRACT;
        break;
    case ShortcutAction::ScenePerspective:
        binding.key = GLFW_KEY_KP_5;
        break;
    case ShortcutAction::SceneResetView:
        binding.key = GLFW_KEY_KP_DECIMAL;
        break;
    case ShortcutAction::OutlinerAddObject:
        binding.key = GLFW_KEY_N;
        binding.ctrl = true;
        binding.alt = true;
        break;
    case ShortcutAction::OutlinerNewCollection:
        binding.key = GLFW_KEY_M;
        binding.ctrl = true;
        binding.alt = true;
        break;
    case ShortcutAction::OutlinerSetChildObject:
        binding.key = GLFW_KEY_P;
        binding.ctrl = true;
        break;
    case ShortcutAction::OutlinerCopy:
        binding.key = GLFW_KEY_C;
        binding.ctrl = true;
        break;
    case ShortcutAction::OutlinerCut:
        binding.key = GLFW_KEY_X;
        binding.ctrl = true;
        break;
    case ShortcutAction::OutlinerPaste:
        binding.key = GLFW_KEY_V;
        binding.ctrl = true;
        break;
    case ShortcutAction::OutlinerSelectAll:
        binding.key = GLFW_KEY_A;
        binding.ctrl = true;
        break;
    case ShortcutAction::OutlinerRename:
        binding.key = GLFW_KEY_F2;
        break;
    case ShortcutAction::OutlinerDelete:
        binding.key = GLFW_KEY_DELETE;
        break;
    default:
        break;
    }
    return binding;
}

void ShortcutManager::ResetDefaults() {
    for (int i = 0; i < kShortcutActionCount; ++i) {
        bindings_[static_cast<size_t>(i)] = DefaultBinding(static_cast<ShortcutAction>(i));
    }
}

KeyBinding ShortcutManager::Binding(ShortcutAction action) const {
    const int index = ShortcutIndex(action);
    if (index < 0) {
        return {};
    }
    return bindings_[static_cast<size_t>(index)];
}

void ShortcutManager::SetBinding(ShortcutAction action, const KeyBinding& binding) {
    const int index = ShortcutIndex(action);
    if (index < 0) {
        return;
    }
    bindings_[static_cast<size_t>(index)] = binding;
}

std::string ShortcutManager::Display(ShortcutAction action) const {
    return FormatKeyBinding(Binding(action));
}

bool ShortcutManager::Load(const std::filesystem::path& path) {
    ResetDefaults();
    if (path.empty()) {
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    try {
        json root;
        stream >> root;
        if (!root.is_object()) {
            return false;
        }
        const auto shortcutsIt = root.find("shortcuts");
        if (shortcutsIt == root.end() || !shortcutsIt->is_object()) {
            return false;
        }
        for (int i = 0; i < kShortcutActionCount; ++i) {
            const auto action = static_cast<ShortcutAction>(i);
            const auto it = shortcutsIt->find(ShortcutActionId(action));
            if (it == shortcutsIt->end() || !it->is_string()) {
                continue;
            }
            KeyBinding binding;
            if (ParseKeyBinding(it->get<std::string>(), binding)) {
                SetBinding(action, binding);
            }
        }
        // Version 1 stored the old run default (Ctrl+Shift+F5). Migrate only
        // that exact value to the new default; other custom bindings and
        // version 2+ files are preserved.
        const int version = root.value("version", 1);
        if (version < 2) {
            KeyBinding oldRunDefault;
            oldRunDefault.key = GLFW_KEY_F5;
            oldRunDefault.ctrl = true;
            oldRunDefault.shift = true;
            if (Binding(ShortcutAction::Run) == oldRunDefault) {
                SetBinding(ShortcutAction::Run, DefaultBinding(ShortcutAction::Run));
            }
        }
        // Version 2 stored 添加物体 as Ctrl+Alt+N. Version 3 used
        // Ctrl+Shift+N. Both now map back to the current default Ctrl+Alt+N;
        // migrate only those exact default values.
        if (version < 3) {
            KeyBinding oldAddDefault;
            oldAddDefault.key = GLFW_KEY_N;
            oldAddDefault.ctrl = true;
            oldAddDefault.alt = true;
            if (Binding(ShortcutAction::OutlinerAddObject) == oldAddDefault) {
                SetBinding(ShortcutAction::OutlinerAddObject,
                           DefaultBinding(ShortcutAction::OutlinerAddObject));
            }
        }
        if (version < 4) {
            KeyBinding oldAddDefault;
            oldAddDefault.key = GLFW_KEY_N;
            oldAddDefault.ctrl = true;
            oldAddDefault.shift = true;
            if (Binding(ShortcutAction::OutlinerAddObject) == oldAddDefault) {
                SetBinding(ShortcutAction::OutlinerAddObject,
                           DefaultBinding(ShortcutAction::OutlinerAddObject));
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool ShortcutManager::Save(const std::filesystem::path& path) const {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    json root;
    root["version"] = 4;
    json shortcuts = json::object();
    for (int i = 0; i < kShortcutActionCount; ++i) {
        const auto action = static_cast<ShortcutAction>(i);
        shortcuts[ShortcutActionId(action)] = Display(action);
    }
    root["shortcuts"] = std::move(shortcuts);

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << root.dump(2) << '\n';
    return stream.good();
}

} // namespace intro
