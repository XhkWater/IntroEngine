#include "plugin/plugin_manager.h"

#include "plugin/intro_plugin_api.h"

#include "core/common.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "editor/code/code_editor.h"
#include "editor/workspace/editor_workspace.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/theme.h"
#include "script/scripting.h"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

namespace intro {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

struct Runtime {
    std::string id;
    fs::path directory;
    HMODULE module = nullptr;
    const IntroPluginDescriptor* desc = nullptr;
    IntroHostApi api{};
    std::map<std::string, std::string> config;
    fs::path configPath;
    bool onLoadOk = false;
};

struct CommandEntry {
    std::string id;
    std::string label;
    std::string category;
    std::string pluginId;
    Runtime* owner = nullptr;
    IntroCommandCallback callback = nullptr;
    void* userdata = nullptr;
};

struct HookEntry {
    int id = 0;
    Runtime* owner = nullptr;
    std::string event;
    IntroEventCallback callback = nullptr;
    void* userdata = nullptr;
};

struct MenuEntry {
    std::string id;
    std::string label;
    int order = 0;
    std::string pluginId;
    Runtime* owner = nullptr;
};

struct MenuItemEntry {
    std::string menuId;
    std::string id;
    std::string label;
    std::string shortcutId;
    int order = 0;
    std::string pluginId;
    Runtime* owner = nullptr;
    IntroCommandCallback callback = nullptr;
    void* userdata = nullptr;
};

struct ShortcutEntry {
    std::string id;
    std::string label;
    std::string category;
    std::string defaultBinding;
    Runtime* owner = nullptr;
    IntroCommandCallback callback = nullptr;
    void* userdata = nullptr;
};

struct ThemeEntry {
    std::string id;
    std::string label;
    std::string baseMode;
    std::string colorsJson;
    std::string pluginId;
    Runtime* owner = nullptr;
};

struct PanelTypeEntry {
    std::string id;
    std::string title;
    std::string pluginId;
    Runtime* owner = nullptr;
    IntroPanelDrawCallback draw = nullptr;
    void* userdata = nullptr;
};

struct ObjectCategoryEntry {
    std::string id;
    std::string label;
    int order = 0;
    std::string pluginId;
    Runtime* owner = nullptr;
};

struct ObjectTypeEntry {
    std::string id;
    std::string label;
    std::string categoryId;
    std::string templateJson;
    std::string pluginId;
    Runtime* owner = nullptr;
};

struct HostHookEntry {
    std::string name;
    int priority = 0;
    int order = 0;
    IntroHostHookCallback callback = nullptr;
    void* userdata = nullptr;
    Runtime* owner = nullptr;
};

struct ComponentEntry {
    std::string id;
    std::string label;
    std::string pluginId;
    ScriptClassInfo info;
    IntroPluginComponentUpdateCallback update = nullptr;
    IntroPluginComponentStartCallback start = nullptr;
    IntroPluginComponentUpdateCallback fixedUpdate = nullptr;
    IntroPluginComponentDestroyCallback destroyCallback = nullptr;
    IntroPluginComponentPhysicsCallback physicsEvent = nullptr;
    void* userdata = nullptr;
    Runtime* owner = nullptr;
};

Runtime* RuntimeFromHost(IntroHost* host) { return reinterpret_cast<Runtime*>(host); }

char* DupString(const std::string& text) {
    char* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (!out) return nullptr;
    std::memcpy(out, text.data(), text.size());
    out[text.size()] = '\0';
    return out;
}

std::string LowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && static_cast<unsigned char>(s[a]) <= ' ') ++a;
    while (b > a && static_cast<unsigned char>(s[b - 1]) <= ' ') --b;
    return s.substr(a, b - a);
}

bool ValidPluginId(const std::string& id) {
    if (id.empty() || id.size() > 96) return false;
    for (char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return id != "." && id != "..";
}

std::string JsonScalarToString(const json& value) {
    if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<long long>());
    if (value.is_number_unsigned()) return std::to_string(value.get<unsigned long long>());
    if (value.is_number_float()) {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.6g", value.get<double>());
        return buffer;
    }
    return {};
}

std::vector<PluginSettingDef> ParseSettingsFromManifest(const json& manifest) {
    std::vector<PluginSettingDef> settings;
    if (!manifest.is_object() || !manifest.contains("settings") ||
        !manifest["settings"].is_array()) {
        return settings;
    }
    for (const json& item : manifest["settings"]) {
        if (!item.is_object() || settings.size() >= 32) continue;
        PluginSettingDef def;
        auto str = [&](const char* key) {
            return item.contains(key) && item[key].is_string()
                       ? Trim(item[key].get<std::string>())
                       : std::string();
        };
        def.key = str("key");
        def.type = LowerAscii(str("type"));
        def.label = str("label");
        if (def.key.empty() || def.key.size() > 64) continue;
        bool validKey = true;
        for (char c : def.key) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
            if (!ok) {
                validKey = false;
                break;
            }
        }
        if (!validKey) continue;
        if (def.type.empty()) def.type = "text";
        if (def.type != "toggle" && def.type != "select" && def.type != "text" &&
            def.type != "number") {
            continue;
        }
        if (def.label.empty()) def.label = def.key;
        if (def.type == "select" && item.contains("options") && item["options"].is_array()) {
            for (const json& opt : item["options"]) {
                if (def.options.size() >= 64) break;
                PluginSettingOption option;
                if (opt.is_string()) {
                    option.value = opt.get<std::string>();
                    option.label = option.value;
                } else if (opt.is_object()) {
                    option.value = opt.contains("value") && opt["value"].is_string()
                                       ? opt["value"].get<std::string>()
                                       : JsonScalarToString(opt.value("value", json()));
                    option.label = opt.contains("label") && opt["label"].is_string()
                                       ? opt["label"].get<std::string>()
                                       : option.value;
                }
                if (!option.value.empty()) def.options.push_back(std::move(option));
            }
        }
        if (item.contains("default")) def.defaultValue = JsonScalarToString(item["default"]);
        if (def.type == "toggle") {
            const std::string lower = LowerAscii(Trim(def.defaultValue));
            def.defaultValue = (lower == "true" || lower == "1" || lower == "yes" ||
                                lower == "on")
                                   ? "true"
                                   : "false";
        } else if (def.type == "select") {
            if (def.options.empty()) {
                // A select without options is useless; degrade to text.
                def.type = "text";
            } else {
                bool found = false;
                for (const auto& option : def.options) {
                    if (option.value == def.defaultValue) {
                        found = true;
                        break;
                    }
                }
                if (!found) def.defaultValue = def.options.front().value;
            }
        } else if (def.type == "number") {
            if (item.contains("min") && item["min"].is_number()) {
                def.hasMin = true;
                def.minValue = item["min"].get<double>();
            }
            if (item.contains("max") && item["max"].is_number()) {
                def.hasMax = true;
                def.maxValue = item["max"].get<double>();
            }
            if (item.contains("step") && item["step"].is_number()) {
                def.hasStep = true;
                def.step = item["step"].get<double>();
                if (def.step <= 0.0) def.step = 1.0;
            }
            if (def.defaultValue.empty()) def.defaultValue = "0";
            if (!item.contains("default") || !item["default"].is_number()) {
                double v = 0.0;
                try {
                    v = std::stod(def.defaultValue);
                    def.defaultValue = JsonScalarToString(json(v));
                } catch (...) {
                    def.defaultValue = "0";
                }
            }
            double v = 0.0;
            try {
                v = std::stod(def.defaultValue);
            } catch (...) {
                v = 0.0;
            }
            if (def.hasMin && v < def.minValue) v = def.minValue;
            if (def.hasMax && v > def.maxValue) v = def.maxValue;
            def.defaultValue = JsonScalarToString(json(v));
        }
        settings.push_back(std::move(def));
    }
    return settings;
}

std::string FormatPluginNumber(double value) {
    if (std::fabs(value - std::round(value)) < 1e-9) {
        return std::to_string(static_cast<long long>(std::llround(value)));
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    return buffer;
}

bool ParsePluginBool(const std::string& value) {
    const std::string lower = LowerAscii(Trim(value));
    return lower == "true" || lower == "1" || lower == "yes" || lower == "on";
}

// Resolves `text` (absolute or relative to workspace root) into a path inside
// the workspace root. Returns false when it escapes the project.
bool ResolveInsideProject(EditorWorkspace* ws, const std::string& text, fs::path* out,
                          std::string* error, bool allowRoot) {
    if (!ws || ws->Root().empty()) {
        if (error) *error = "没有打开的项目";
        return false;
    }
    if (text.empty()) {
        if (allowRoot) {
            if (out) *out = ws->Root();
            return true;
        }
        if (error) *error = "路径为空";
        return false;
    }
    std::error_code ec;
    const fs::path root = fs::absolute(ws->Root(), ec).lexically_normal();
    fs::path candidate = platform::PathFromUtf8(text);
    if (candidate.is_relative()) candidate = root / candidate;
    candidate = fs::absolute(candidate, ec).lexically_normal();
    const fs::path relative = candidate.lexically_relative(root);
    if (relative.empty() || (!allowRoot && relative == L".")) {
        if (allowRoot && relative == L".") {
            if (out) *out = candidate;
            return true;
        }
        if (error) *error = "路径不在项目目录内";
        return false;
    }
    if (*relative.begin() == L"..") {
        if (error) *error = "路径不在项目目录内";
        return false;
    }
    if (out) *out = candidate;
    return true;
}

const char* PanelTypePluginName(PanelType type) {
    switch (type) {
        case PanelType::SceneEditor: return "scene";
        case PanelType::CodeEditor: return "code";
        case PanelType::FileExplorer: return "explorer";
        case PanelType::MaterialGraph: return "material";
        case PanelType::Terminal: return "terminal";
    }
    return "unknown";
}

fs::path ResolveProjectPath(EditorWorkspace* ws, const std::string& text) {
    fs::path path = platform::PathFromUtf8(text);
    if (path.is_relative() && ws && !ws->Root().empty()) {
        path = ws->Root() / path;
    }
    std::error_code ec;
    return fs::absolute(path, ec).lexically_normal();
}

uint32_t ColorToRgba(Color c) {
    return (static_cast<uint32_t>(c.r) << 24) | (static_cast<uint32_t>(c.g) << 16) |
           (static_cast<uint32_t>(c.b) << 8) | static_cast<uint32_t>(c.a);
}

Color RgbaToColor(uint32_t rgba) {
    return Color{static_cast<uint8_t>((rgba >> 24) & 0xFF),
                 static_cast<uint8_t>((rgba >> 16) & 0xFF),
                 static_cast<uint8_t>((rgba >> 8) & 0xFF),
                 static_cast<uint8_t>(rgba & 0xFF)};
}

// PowerShell hidden runner used for GitHub downloads (no window is shown).
bool RunPowerShellHidden(const std::wstring& script, std::string* output) {
    std::wstring command = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"";
    command += script;
    command += L"\"";
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = command;
    const BOOL ok = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    CloseHandle(writePipe);
    if (!ok) {
        CloseHandle(readPipe);
        return false;
    }
    std::string raw;
    char buffer[2048];
    DWORD read = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        raw.append(buffer, read);
    }
    CloseHandle(readPipe);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (output) *output = raw;
    return code == 0;
}

std::wstring QuoteSingle(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size() + 4);
    for (wchar_t c : text) {
        if (c == L'\'') out += L"''";
        else out += c;
    }
    return L"'" + out + L"'";
}

} // namespace

// ---------------------------------------------------------------------------
// PluginManager::Impl and host API functions.
// ---------------------------------------------------------------------------

struct PluginManager::Impl {
    fs::path root;
    fs::path registryPath;
    std::vector<PluginInfo> infos;
    std::map<std::string, json> registry; // id -> {enabled, source}
    std::map<std::string, std::unique_ptr<Runtime>> runtimes;
    std::vector<CommandEntry> commands;
    std::vector<HookEntry> hooks;
    std::vector<MenuEntry> menus;
    std::vector<MenuItemEntry> menuItems;
    std::set<std::pair<std::string, std::string>> hiddenMenuItems;
    std::vector<ShortcutEntry> shortcutDefs;
    std::vector<ThemeEntry> themes;
    // Themes stay visible when their plugin is unloaded: manifest-declared
    // themes are re-read on every scan, while runtime registrations are cached
    // on disk so disabling a plugin never hides its themes.
    std::vector<ThemeEntry> manifestThemes;
    std::vector<ThemeEntry> cachedThemes;
    fs::path themeCachePath;
    std::vector<PanelTypeEntry> panelTypes;
    std::vector<ObjectCategoryEntry> objectCategories;
    std::vector<ObjectTypeEntry> objectTypes;
    std::vector<HostHookEntry> hostHooks;
    int nextHostHookOrder = 1;
    std::vector<ComponentEntry> components;
    int nextSubscriptionId = 1;
    // True while the player loads plugins bundled inside a packaged game.
    bool bundledMode = false;

    EditorWorkspace* workspace = nullptr;
    ShortcutManager* shortcuts = nullptr;
    std::function<void(const std::string&)> themeSetter;
    void* hwnd = nullptr;
    UiInput panelInput;

    // Polled editor state for hook events.
    int lastScenePanel = -2;
    std::string lastScenePath;
    int lastActiveObject = -2;
    int lastActivePanel = -2;
    std::map<int, bool> lastDirty;
    bool bound = false;

    IntroHostApi api{};

    void LoadRegistry();
    void SaveRegistry();
    void LoadThemeCache();
    void SaveThemeCache();
    void UpsertCachedTheme(const ThemeEntry& theme);
    void PruneThemeCatalog(const std::vector<PluginInfo>& installed);
    PluginInfo* FindInfo(const std::string& id);
    const PluginInfo* FindInfo(const std::string& id) const;
    bool LoadPlugin(const std::string& id, std::string* error);
    void UnloadPlugin(const std::string& id);
    void RemoveRuntimeBindings(Runtime* runtime);
    void DispatchEvent(const std::string& event, const std::string& payload);
    void SaveConfig(Runtime* runtime);
    fs::path DataDirFor(const std::string& id) const;
};

bool ParseThemeDefinition(const json& item, const std::string& pluginId, ThemeEntry* out);

void PluginManager::Impl::LoadRegistry() {
    registry.clear();
    std::ifstream input(registryPath, std::ios::binary);
    if (!input) return;
    try {
        const json doc = json::parse(input);
        if (doc.is_object() && doc.contains("plugins") && doc["plugins"].is_object()) {
            for (auto it = doc["plugins"].begin(); it != doc["plugins"].end(); ++it) {
                registry[it.key()] = it.value();
            }
        }
    } catch (...) {
    }
}

void PluginManager::Impl::SaveRegistry() {
    json doc;
    doc["version"] = 1;
    json plugins = json::object();
    for (const auto& [id, value] : registry) plugins[id] = value;
    doc["plugins"] = plugins;
    std::string error;
    std::error_code ec;
    fs::create_directories(registryPath.parent_path(), ec);
    if (!platform::WriteFileAtomically(registryPath, doc.dump(2), &error)) {
        LogWarn("Could not save plugin registry: %s", error.c_str());
    }
}

void PluginManager::Impl::LoadThemeCache() {
    cachedThemes.clear();
    std::ifstream input(themeCachePath, std::ios::binary);
    if (!input) return;
    try {
        const json doc = json::parse(input);
        const json* list = nullptr;
        if (doc.is_array()) list = &doc;
        else if (doc.is_object() && doc.contains("themes") && doc["themes"].is_array()) {
            list = &doc["themes"];
        }
        if (!list) return;
        for (const json& item : *list) {
            if (cachedThemes.size() >= 512) break;
            if (!item.is_object() || !item.contains("pluginId") ||
                !item["pluginId"].is_string()) {
                continue;
            }
            ThemeEntry theme;
            if (!ParseThemeDefinition(item, item["pluginId"].get<std::string>(), &theme)) {
                continue;
            }
            bool duplicate = false;
            for (const ThemeEntry& existing : cachedThemes) {
                if (existing.id == theme.id) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) cachedThemes.push_back(std::move(theme));
        }
    } catch (...) {
        cachedThemes.clear();
    }
}

void PluginManager::Impl::SaveThemeCache() {
    json themes = json::array();
    for (const ThemeEntry& theme : cachedThemes) {
        json item;
        item["id"] = theme.id;
        item["label"] = theme.label;
        item["baseMode"] = theme.baseMode;
        try {
            item["colors"] = json::parse(theme.colorsJson.empty() ? "{}" : theme.colorsJson);
        } catch (...) {
            item["colors"] = json::object();
        }
        item["pluginId"] = theme.pluginId;
        themes.push_back(std::move(item));
    }
    json doc;
    doc["version"] = 1;
    doc["themes"] = std::move(themes);
    std::string error;
    std::error_code ec;
    fs::create_directories(themeCachePath.parent_path(), ec);
    if (!platform::WriteFileAtomically(themeCachePath, doc.dump(2), &error)) {
        LogWarn("Could not save plugin theme cache: %s", error.c_str());
    }
}

void PluginManager::Impl::UpsertCachedTheme(const ThemeEntry& theme) {
    cachedThemes.erase(std::remove_if(cachedThemes.begin(), cachedThemes.end(),
                                      [&](const ThemeEntry& t) { return t.id == theme.id; }),
                       cachedThemes.end());
    ThemeEntry cached = theme;
    cached.owner = nullptr;
    cachedThemes.push_back(std::move(cached));
}

void PluginManager::Impl::PruneThemeCatalog(const std::vector<PluginInfo>& installed) {
    std::set<std::string> ids;
    for (const PluginInfo& info : installed) ids.insert(info.id);
    cachedThemes.erase(
        std::remove_if(cachedThemes.begin(), cachedThemes.end(),
                       [&](const ThemeEntry& t) { return ids.find(t.pluginId) == ids.end(); }),
        cachedThemes.end());
    manifestThemes.erase(
        std::remove_if(manifestThemes.begin(), manifestThemes.end(),
                       [&](const ThemeEntry& t) { return ids.find(t.pluginId) == ids.end(); }),
        manifestThemes.end());
}

PluginInfo* PluginManager::Impl::FindInfo(const std::string& id) {
    for (PluginInfo& info : infos) {
        if (info.id == id) return &info;
    }
    return nullptr;
}

const PluginInfo* PluginManager::Impl::FindInfo(const std::string& id) const {
    for (const PluginInfo& info : infos) {
        if (info.id == id) return &info;
    }
    return nullptr;
}

fs::path PluginManager::Impl::DataDirFor(const std::string& id) const {
    return root / platform::Utf8ToWide(id);
}

void PluginManager::Impl::RemoveRuntimeBindings(Runtime* runtime) {
    commands.erase(std::remove_if(commands.begin(), commands.end(),
                                  [&](const CommandEntry& c) { return c.owner == runtime; }),
                   commands.end());
    hooks.erase(std::remove_if(hooks.begin(), hooks.end(),
                               [&](const HookEntry& h) { return h.owner == runtime; }),
                hooks.end());
    menus.erase(std::remove_if(menus.begin(), menus.end(),
                               [&](const MenuEntry& m) { return m.owner == runtime; }),
                menus.end());
    menuItems.erase(std::remove_if(menuItems.begin(), menuItems.end(),
                                   [&](const MenuItemEntry& m) { return m.owner == runtime; }),
                    menuItems.end());
    // Menu items owned by this plugin disappear; drop their hidden flags too.
    for (auto it = hiddenMenuItems.begin(); it != hiddenMenuItems.end();) {
        bool fromPluginItem = false;
        for (const MenuItemEntry& item : menuItems) {
            if (item.menuId == it->first && item.id == it->second && item.owner == runtime) {
                fromPluginItem = true;
                break;
            }
        }
        if (fromPluginItem) it = hiddenMenuItems.erase(it);
        else ++it;
    }
    if (shortcuts) {
        for (const ShortcutEntry& shortcut : shortcutDefs) {
            if (shortcut.owner == runtime) shortcuts->UnregisterPluginShortcut(shortcut.id);
        }
    }
    shortcutDefs.erase(
        std::remove_if(shortcutDefs.begin(), shortcutDefs.end(),
                       [&](const ShortcutEntry& s) { return s.owner == runtime; }),
        shortcutDefs.end());
    themes.erase(std::remove_if(themes.begin(), themes.end(),
                                [&](const ThemeEntry& t) { return t.owner == runtime; }),
                 themes.end());
    for (const PanelTypeEntry& panel : panelTypes) {
        if (panel.owner == runtime && workspace) {
            workspace->ClosePluginPanelsByType(panel.id);
        }
    }
    panelTypes.erase(
        std::remove_if(panelTypes.begin(), panelTypes.end(),
                       [&](const PanelTypeEntry& p) { return p.owner == runtime; }),
        panelTypes.end());
    objectCategories.erase(
        std::remove_if(objectCategories.begin(), objectCategories.end(),
                       [&](const ObjectCategoryEntry& c) { return c.owner == runtime; }),
        objectCategories.end());
    objectTypes.erase(
        std::remove_if(objectTypes.begin(), objectTypes.end(),
                       [&](const ObjectTypeEntry& t) { return t.owner == runtime; }),
        objectTypes.end());
    hostHooks.erase(
        std::remove_if(hostHooks.begin(), hostHooks.end(),
                       [&](const HostHookEntry& h) { return h.owner == runtime; }),
        hostHooks.end());
    components.erase(
        std::remove_if(components.begin(), components.end(),
                       [&](const ComponentEntry& c) { return c.owner == runtime; }),
        components.end());
}

void PluginManager::Impl::DispatchEvent(const std::string& event, const std::string& payload) {
    std::vector<std::pair<int, std::pair<IntroEventCallback, void*>>> targets;
    for (const HookEntry& hook : hooks) {
        if (hook.event == event) {
            targets.push_back({hook.id, {hook.callback, hook.userdata}});
        }
    }
    for (auto& [id, cb] : targets) {
        bool stillExists = false;
        for (const HookEntry& hook : hooks) {
            if (hook.id == id) {
                stillExists = true;
                break;
            }
        }
        if (stillExists && cb.first) {
            cb.first(cb.second, event.c_str(), payload.c_str());
        }
    }
}

void PluginManager::Impl::SaveConfig(Runtime* runtime) {
    if (!runtime) return;
    json doc = json::object();
    for (const auto& [key, value] : runtime->config) doc[key] = value;
    std::error_code ec;
    fs::create_directories(runtime->configPath.parent_path(), ec);
    std::ofstream out(runtime->configPath, std::ios::binary | std::ios::trunc);
    if (out) {
        const std::string text = doc.dump(2);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
}

bool PluginManager::Impl::LoadPlugin(const std::string& id, std::string* error) {
    PluginInfo* info = FindInfo(id);
    if (!info) {
        if (error) *error = "插件不存在";
        return false;
    }
    if (runtimes.count(id)) {
        info->loaded = true;
        return true;
    }
    if (info->thirdParty && !info->trusted) {
        info->error = "第三方插件尚未信任，请在插件页确认信任后再启用";
        if (error) *error = info->error;
        return false;
    }
    info->error.clear();
    const fs::path dllPath = info->directory / platform::Utf8ToWide(info->entry);
    std::error_code ec;
    if (info->entry.empty() || !fs::is_regular_file(dllPath, ec)) {
        info->error = std::string(Tr("找不到插件 DLL：")) + platform::PathToUtf8(dllPath);
        if (error) *error = info->error;
        return false;
    }
    HMODULE module = LoadLibraryW(dllPath.c_str());
    if (!module) {
        info->error = std::string(Tr("无法加载插件 DLL（错误码 ")) + std::to_string(GetLastError()) + Tr("）");
        if (error) *error = info->error;
        return false;
    }
    using EntryFn = const IntroPluginDescriptor* (*)();
    EntryFn entry = reinterpret_cast<EntryFn>(
        reinterpret_cast<void*>(GetProcAddress(module, "intro_plugin_entry")));
    if (!entry) {
        FreeLibrary(module);
        info->error = "插件 DLL 缺少导出函数 intro_plugin_entry";
        if (error) *error = info->error;
        return false;
    }
    const IntroPluginDescriptor* desc = entry();
    if (!desc || desc->api_version != INTRO_PLUGIN_API_VERSION || desc->struct_size <
                                                                       sizeof(IntroPluginDescriptor)) {
        FreeLibrary(module);
        info->error = std::string(Tr("插件 API 版本不兼容（需要 API ")) + std::to_string(INTRO_PLUGIN_API_VERSION) +
                      Tr("）");
        if (error) *error = info->error;
        return false;
    }

    auto runtime = std::make_unique<Runtime>();
    runtime->id = id;
    runtime->directory = info->directory;
    runtime->module = module;
    runtime->desc = desc;
    runtime->configPath = info->directory / L"data.json";
    {
        std::ifstream input(runtime->configPath, std::ios::binary);
        if (input) {
            try {
                const json doc = json::parse(input);
                if (doc.is_object()) {
                    for (auto it = doc.begin(); it != doc.end(); ++it) {
                        if (it.value().is_string()) {
                            runtime->config[it.key()] = it.value().get<std::string>();
                        }
                    }
                }
            } catch (...) {
            }
        }
    }
    Runtime* raw = runtime.get();
    runtimes[id] = std::move(runtime);

    // Each plugin gets its own copy of the host table with IntroHost* bound to
    // its runtime. Plugins commonly store this pointer for their whole lifetime,
    // so sharing one table would make g_api->host drift to whichever plugin
    // loaded most recently and break ownership of unregister/remove calls.
    raw->api = api;
    raw->api.host = reinterpret_cast<IntroHost*>(raw);
    int loadedOk = 1;
    if (desc->on_load) {
        loadedOk = desc->on_load(&raw->api);
    }
    if (!loadedOk) {
        RemoveRuntimeBindings(raw);
        if (raw->desc && raw->desc->on_unload) {
            raw->desc->on_unload();
        }
        FreeLibrary(raw->module);
        runtimes.erase(id);
        info->loaded = false;
        info->error = "插件 on_load 返回失败";
        if (error) *error = info->error;
        return false;
    }
    raw->onLoadOk = true;
    info->loaded = true;
    info->error.clear();
    LogInfo("Plugin loaded: %s %s", info->name.c_str(), info->version.c_str());
    return true;
}

void PluginManager::Impl::UnloadPlugin(const std::string& id) {
    auto it = runtimes.find(id);
    if (it == runtimes.end()) return;
    Runtime* runtime = it->second.get();
    if (runtime->desc && runtime->desc->on_unload) {
        runtime->desc->on_unload();
    }
    RemoveRuntimeBindings(runtime);
    FreeLibrary(runtime->module);
    runtimes.erase(it);
    if (PluginInfo* info = FindInfo(id)) {
        info->loaded = false;
    }
    LogInfo("Plugin unloaded: %s", id.c_str());
}

// ---- Host API function implementations ----

namespace {

void HostLog(IntroHost* host, int level, const char* message) {
    Runtime* r = RuntimeFromHost(host);
    const char* id = r ? r->id.c_str() : "?";
    const char* text = message ? message : "";
    if (level == INTRO_LOG_ERROR) LogError("[plugin %s] %s", id, text);
    else if (level == INTRO_LOG_WARN) LogWarn("[plugin %s] %s", id, text);
    else LogInfo("[plugin %s] %s", id, text);
}

const char* HostEngineVersion(IntroHost*) {
    static std::string version = PluginManager::EngineVersion();
    return version.c_str();
}

const char* HostAppDataDir(IntroHost*) {
    static std::string dir = platform::PathToUtf8(platform::AppDataDir());
    return dir.c_str();
}

const char* HostPluginDir(IntroHost* host) {
    Runtime* r = RuntimeFromHost(host);
    static thread_local std::string dir;
    dir = r ? platform::PathToUtf8(r->directory) : std::string();
    return dir.c_str();
}

const char* HostProjectRoot(IntroHost*) {
    static thread_local std::string root;
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    root = ws ? platform::PathToUtf8(ws->Root()) : std::string();
    return root.c_str();
}

bool IsBuiltinMenuId(const std::string& id) {
    return id == "file" || id == "edit" || id == "run" || id == "project" || id == "view";
}

bool IsBuiltinMenuItem(const std::string& menuId, const std::string& itemId) {
    if (menuId == "file") return itemId == "add" || itemId == "save" || itemId == "package";
    if (menuId == "edit")
        return itemId == "undo" || itemId == "redo" || itemId == "history" ||
               itemId == "search" || itemId == "settings" || itemId == "project-settings";
    if (menuId == "run") return itemId == "compile" || itemId == "run";
    if (menuId == "project") return itemId == "project-settings";
    if (menuId == "view")
        return itemId == "explorer" || itemId == "code" || itemId == "scene" ||
               itemId == "material";
    return false;
}

bool IsReservedPanelType(const std::string& id) {
    return id == "scene" || id == "code" || id == "explorer" || id == "material";
}

bool ParseHexColor(const std::string& text, Color* out) {
    if (!out) return false;
    std::string hex = Trim(text);
    if (!hex.empty() && hex.front() == '#') hex.erase(hex.begin());
    if (hex.size() != 6 && hex.size() != 8) return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    unsigned values[4] = {0, 0, 0, 255};
    const size_t count = hex.size() / 2;
    for (size_t i = 0; i < count; ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        values[i] = static_cast<unsigned>(hi * 16 + lo);
    }
    out->r = static_cast<uint8_t>(values[0]);
    out->g = static_cast<uint8_t>(values[1]);
    out->b = static_cast<uint8_t>(values[2]);
    out->a = static_cast<uint8_t>(values[3]);
    return true;
}

bool ApplyThemeColors(Theme* theme, const std::string& colorsJson) {
    if (!theme) return false;
    json doc;
    try {
        doc = json::parse(colorsJson.empty() ? "{}" : colorsJson);
    } catch (...) {
        return false;
    }
    if (!doc.is_object()) return false;
    auto apply = [&](const char* key, Color* field) {
        const auto it = doc.find(key);
        if (it == doc.end() || !it->is_string()) return;
        Color color{};
        if (ParseHexColor(it->get<std::string>(), &color)) *field = color;
    };
    apply("window_bg", &theme->windowBg);
    apply("content_bg", &theme->contentBg);
    apply("nav_bg", &theme->navBg);
    apply("divider", &theme->divider);
    apply("text", &theme->text);
    apply("text_dim", &theme->textDim);
    apply("text_faint", &theme->textFaint);
    apply("accent", &theme->accent);
    apply("accent_hover", &theme->accentHover);
    apply("accent_pressed", &theme->accentPressed);
    apply("accent_text", &theme->accentText);
    apply("nav_hover", &theme->navHover);
    apply("nav_selected_bg", &theme->navSelectedBg);
    apply("nav_selected_text", &theme->navSelectedText);
    apply("nav_selected_icon", &theme->navSelectedIcon);
    apply("field_bg", &theme->fieldBg);
    apply("field_border", &theme->fieldBorder);
    apply("field_border_focus", &theme->fieldBorderFocus);
    apply("header_bg", &theme->headerBg);
    apply("header_text", &theme->headerText);
    apply("row_hover", &theme->rowHover);
    apply("row_separator", &theme->rowSeparator);
    apply("star_idle", &theme->starIdle);
    apply("star_active", &theme->starActive);
    apply("menu_bg", &theme->menuBg);
    apply("menu_border", &theme->menuBorder);
    apply("menu_hover", &theme->menuHover);
    apply("overlay", &theme->overlay);
    apply("dialog_bg", &theme->dialogBg);
    apply("dialog_border", &theme->dialogBorder);
    apply("danger", &theme->danger);
    apply("shadow", &theme->shadow);
    apply("scroll_thumb", &theme->scrollThumb);
    apply("editor_bg", &theme->editorBg);
    apply("code_bg", &theme->codeBg);
    apply("code_gutter_bg", &theme->codeGutterBg);
    apply("code_line_highlight", &theme->codeLineHighlight);
    apply("code_selection", &theme->codeSelection);
    apply("code_tab_bar_bg", &theme->codeTabBarBg);
    apply("code_tab_active_bg", &theme->codeTabActiveBg);
    apply("code_tab_hover_bg", &theme->codeTabHoverBg);
    apply("code_status_bg", &theme->codeStatusBg);
    apply("code_status_text", &theme->codeStatusText);
    apply("syntax_text", &theme->syntaxText);
    apply("syntax_keyword", &theme->syntaxKeyword);
    apply("syntax_string", &theme->syntaxString);
    apply("syntax_number", &theme->syntaxNumber);
    apply("syntax_comment", &theme->syntaxComment);
    apply("syntax_function", &theme->syntaxFunction);
    apply("syntax_type", &theme->syntaxType);
    apply("syntax_punctuation", &theme->syntaxPunctuation);
    apply("syntax_heading", &theme->syntaxHeading);
    apply("syntax_link", &theme->syntaxLink);
    apply("syntax_tag", &theme->syntaxTag);
    apply("syntax_attribute", &theme->syntaxAttribute);
    apply("syntax_property", &theme->syntaxProperty);
    return true;
}

} // namespace

bool IsReservedThemeId(const std::string& id) {
    return id == "system" || id == "light" || id == "dark";
}

// Parses one theme definition from either plugin.json's "themes" array or the
// host-owned theme cache. Runtime registrations and declarative themes share
// the same shape so an unloaded plugin's theme can still be previewed/selected.
bool ParseThemeDefinition(const json& item, const std::string& pluginId, ThemeEntry* out) {
    if (!out || !item.is_object() || !ValidPluginId(pluginId)) return false;
    if (!item.contains("id") || !item["id"].is_string()) return false;
    const std::string id = Trim(item["id"].get<std::string>());
    if (!ValidPluginId(id) || IsReservedThemeId(id)) return false;
    std::string label = id;
    if (item.contains("label") && item["label"].is_string()) {
        const std::string value = Trim(item["label"].get<std::string>());
        if (!value.empty()) label = value;
    }
    std::string baseMode = "dark";
    const auto readBase = [&](const char* key) {
        if (item.contains(key) && item[key].is_string()) {
            baseMode = LowerAscii(Trim(item[key].get<std::string>()));
        }
    };
    readBase("baseMode");
    if (baseMode == "dark") readBase("base_mode");
    baseMode = baseMode == "light" ? "light" : "dark";
    std::string colorsJson = "{}";
    const auto readColors = [&](const char* key) -> bool {
        if (!item.contains(key)) return false;
        const json& value = item[key];
        if (value.is_string()) {
            colorsJson = value.get<std::string>();
            if (Trim(colorsJson).empty()) colorsJson = "{}";
            return true;
        }
        if (value.is_object()) {
            colorsJson = value.dump();
            return true;
        }
        return false;
    };
    if (!readColors("colors") && !readColors("colorsJson")) {
        if (item.contains("colors") || item.contains("colorsJson")) return false;
    }
    Theme probe = MakeTheme(baseMode != "light");
    if (!ApplyThemeColors(&probe, colorsJson)) return false;
    out->id = id;
    out->label = label;
    out->baseMode = baseMode;
    out->colorsJson = colorsJson;
    out->pluginId = pluginId;
    out->owner = nullptr;
    return true;
}

std::vector<ThemeEntry> ParseThemesFromManifest(const json& manifest,
                                                const std::string& pluginId) {
    std::vector<ThemeEntry> themes;
    if (!manifest.is_object() || !manifest.contains("themes") ||
        !manifest["themes"].is_array()) {
        return themes;
    }
    for (const json& item : manifest["themes"]) {
        if (themes.size() >= 64) break;
        ThemeEntry theme;
        if (!ParseThemeDefinition(item, pluginId, &theme)) continue;
        bool duplicate = false;
        for (const ThemeEntry& existing : themes) {
            if (existing.id == theme.id) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) themes.push_back(std::move(theme));
    }
    return themes;
}

namespace {

int HostRegisterMenu(IntroHost* host, const char* menuId, const char* label, int order) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !menuId || !label || !*label) return 0;
    const std::string id = menuId;
    if (!ValidPluginId(id) || IsBuiltinMenuId(id)) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const MenuEntry& menu : impl.menus) {
        if (menu.id == id && menu.owner != r) return 0;
    }
    impl.menus.erase(std::remove_if(impl.menus.begin(), impl.menus.end(),
                                    [&](const MenuEntry& m) { return m.id == id; }),
                     impl.menus.end());
    MenuEntry entry;
    entry.id = id;
    entry.label = label;
    entry.order = order;
    entry.pluginId = r->id;
    entry.owner = r;
    impl.menus.push_back(std::move(entry));
    return 1;
}

int HostUnregisterMenu(IntroHost* host, const char* menuId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !menuId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const std::string id = menuId;
    const size_t before = impl.menus.size();
    impl.menus.erase(std::remove_if(impl.menus.begin(), impl.menus.end(),
                                    [&](const MenuEntry& m) {
                                        return m.owner == r && m.id == id;
                                    }),
                     impl.menus.end());
    if (impl.menus.size() == before) return 0;
    impl.menuItems.erase(std::remove_if(impl.menuItems.begin(), impl.menuItems.end(),
                                        [&](const MenuItemEntry& item) {
                                            return item.owner == r && item.menuId == id;
                                        }),
                         impl.menuItems.end());
    return 1;
}

int HostMenuAddItem(IntroHost* host, const char* menuId, const char* itemId, const char* label,
                    int order, const char* shortcutId, IntroCommandCallback callback,
                    void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !menuId || !itemId || !*itemId || !label || !*label || !callback) return 0;
    const std::string menu = menuId;
    const std::string item = itemId;
    if (!ValidPluginId(menu) || !ValidPluginId(item)) return 0;
    if (IsBuiltinMenuItem(menu, item)) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    bool menuExists = IsBuiltinMenuId(menu);
    for (const MenuEntry& entry : impl.menus) {
        if (entry.id == menu) menuExists = true;
    }
    if (!menuExists) return 0;
    for (const MenuItemEntry& entry : impl.menuItems) {
        if (entry.menuId == menu && entry.id == item && entry.owner != r) return 0;
    }
    impl.menuItems.erase(std::remove_if(impl.menuItems.begin(), impl.menuItems.end(),
                                        [&](const MenuItemEntry& e) {
                                            return e.menuId == menu && e.id == item &&
                                                   e.owner == r;
                                        }),
                         impl.menuItems.end());
    MenuItemEntry entry;
    entry.menuId = menu;
    entry.id = item;
    entry.label = label;
    entry.shortcutId = shortcutId ? shortcutId : "";
    entry.order = order;
    entry.pluginId = r->id;
    entry.owner = r;
    entry.callback = callback;
    entry.userdata = userdata;
    impl.menuItems.push_back(std::move(entry));
    return 1;
}

int HostMenuRemoveItem(IntroHost* host, const char* menuId, const char* itemId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !menuId || !itemId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.menuItems.size();
    impl.menuItems.erase(std::remove_if(impl.menuItems.begin(), impl.menuItems.end(),
                                        [&](const MenuItemEntry& e) {
                                            return e.owner == r && e.menuId == menuId &&
                                                   e.id == itemId;
                                        }),
                         impl.menuItems.end());
    return impl.menuItems.size() != before ? 1 : 0;
}

int HostMenuSetItemVisible(IntroHost* host, const char* menuId, const char* itemId,
                           int visible) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !menuId || !itemId) return 0;
    const std::string menu = menuId;
    const std::string item = itemId;
    auto& impl = *PluginManager::Instance().ImplAccess();
    bool exists = IsBuiltinMenuItem(menu, item);
    for (const MenuItemEntry& e : impl.menuItems) {
        if (e.menuId == menu && e.id == item) exists = true;
    }
    if (!exists) return 0;
    const std::pair<std::string, std::string> key{menu, item};
    if (visible) {
        impl.hiddenMenuItems.erase(key);
    } else {
        impl.hiddenMenuItems.insert(key);
    }
    return 1;
}

int HostRegisterShortcut(IntroHost* host, const char* id, const char* label,
                         const char* category, const char* defaultBinding,
                         IntroCommandCallback callback, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !id || !*id || !label || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const ShortcutEntry& entry : impl.shortcutDefs) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    KeyBinding parsed;
    const std::string bindingText = defaultBinding ? defaultBinding : "";
    if (!bindingText.empty() && !ParseKeyBinding(bindingText, parsed)) return 0;
    impl.shortcutDefs.erase(
        std::remove_if(impl.shortcutDefs.begin(), impl.shortcutDefs.end(),
                       [&](const ShortcutEntry& s) { return s.id == id; }),
        impl.shortcutDefs.end());
    ShortcutEntry entry;
    entry.id = id;
    entry.label = label;
    entry.category = category ? category : "插件";
    entry.defaultBinding = bindingText;
    entry.owner = r;
    entry.callback = callback;
    entry.userdata = userdata;
    impl.shortcutDefs.push_back(std::move(entry));
    if (impl.shortcuts) {
        impl.shortcuts->RegisterPluginShortcut(id, label, entry.category, bindingText);
    }
    return 1;
}

int HostUnregisterShortcut(IntroHost* host, const char* id) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !id) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.shortcutDefs.size();
    impl.shortcutDefs.erase(
        std::remove_if(impl.shortcutDefs.begin(), impl.shortcutDefs.end(),
                       [&](const ShortcutEntry& s) { return s.owner == r && s.id == id; }),
        impl.shortcutDefs.end());
    if (impl.shortcutDefs.size() == before) return 0;
    if (impl.shortcuts) impl.shortcuts->UnregisterPluginShortcut(id);
    return 1;
}

int HostSetShortcutBinding(IntroHost* host, const char* id, const char* bindingText) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !id || !bindingText) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    bool owns = false;
    for (const ShortcutEntry& s : impl.shortcutDefs) {
        if (s.owner == r && s.id == id) owns = true;
    }
    if (!owns) return 0;
    KeyBinding binding;
    if (!ParseKeyBinding(bindingText, binding)) return 0;
    if (impl.shortcuts && !impl.shortcuts->SetPluginShortcutBinding(id, binding)) return 0;
    return 1;
}

char* HostShortcutBinding(IntroHost*, const char* id) {
    if (!id) return nullptr;
    auto& impl = *PluginManager::Instance().ImplAccess();
    if (impl.shortcuts) {
        const std::string display = impl.shortcuts->DisplayPluginShortcut(id);
        if (!display.empty()) return DupString(display);
    }
    for (const ShortcutEntry& s : impl.shortcutDefs) {
        if (s.id == id) return DupString(s.defaultBinding);
    }
    return nullptr;
}

int HostRegisterTheme(IntroHost* host, const char* themeId, const char* label,
                      const char* baseMode, const char* colorsJson) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !themeId || !*themeId || !label) return 0;
    const std::string id = themeId;
    if (id == "system" || id == "light" || id == "dark" || !ValidPluginId(id)) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const ThemeEntry& entry : impl.themes) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    for (const ThemeEntry& entry : impl.cachedThemes) {
        if (entry.id == id && entry.pluginId != r->id) return 0;
    }
    for (const ThemeEntry& entry : impl.manifestThemes) {
        if (entry.id == id && entry.pluginId != r->id) return 0;
    }
    Theme probe;
    if (!ApplyThemeColors(&probe, colorsJson ? colorsJson : "")) return 0;
    impl.themes.erase(std::remove_if(impl.themes.begin(), impl.themes.end(),
                                     [&](const ThemeEntry& t) { return t.id == id; }),
                      impl.themes.end());
    ThemeEntry entry;
    entry.id = id;
    entry.label = label;
    entry.baseMode = baseMode && std::string(baseMode) == "light" ? "light" : "dark";
    entry.colorsJson = colorsJson ? colorsJson : "{}";
    entry.pluginId = r->id;
    entry.owner = r;
    bool declaredInManifest = false;
    for (const ThemeEntry& manifestTheme : impl.manifestThemes) {
        if (manifestTheme.pluginId == r->id && manifestTheme.id == id) {
            declaredInManifest = true;
            break;
        }
    }
    // Manifest-declared themes are already available while unloaded; the
    // manifest remains their source of truth after this plugin unloads.
    if (!declaredInManifest) impl.UpsertCachedTheme(entry);
    impl.themes.push_back(std::move(entry));
    impl.SaveThemeCache();
    return 1;
}

int HostUpdateTheme(IntroHost* host, const char* themeId, const char* label,
                    const char* colorsJson) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !themeId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (ThemeEntry& entry : impl.themes) {
        if (entry.id != themeId || entry.owner != r) continue;
        Theme probe;
        if (colorsJson && !ApplyThemeColors(&probe, colorsJson)) return 0;
        if (label && *label) entry.label = label;
        if (colorsJson) entry.colorsJson = colorsJson;
        bool cachedFound = false;
        for (ThemeEntry& cached : impl.cachedThemes) {
            if (cached.id != themeId || cached.pluginId != r->id) continue;
            cached.label = entry.label;
            cached.colorsJson = entry.colorsJson;
            cached.baseMode = entry.baseMode;
            cachedFound = true;
        }
        bool declaredInManifest = false;
        for (const ThemeEntry& manifestTheme : impl.manifestThemes) {
            if (manifestTheme.pluginId == r->id && manifestTheme.id == themeId) {
                declaredInManifest = true;
                break;
            }
        }
        if (!cachedFound && !declaredInManifest) impl.UpsertCachedTheme(entry);
        impl.SaveThemeCache();
        return 1;
    }
    return 0;
}

int HostUnregisterTheme(IntroHost* host, const char* themeId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !themeId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.themes.size();
    impl.themes.erase(std::remove_if(impl.themes.begin(), impl.themes.end(),
                                     [&](const ThemeEntry& t) {
                                         return t.owner == r && t.id == themeId;
                                     }),
                      impl.themes.end());
    impl.cachedThemes.erase(
        std::remove_if(impl.cachedThemes.begin(), impl.cachedThemes.end(),
                       [&](const ThemeEntry& t) {
                           return t.pluginId == r->id && t.id == themeId;
                       }),
        impl.cachedThemes.end());
    if (impl.themes.size() != before) impl.SaveThemeCache();
    return impl.themes.size() != before ? 1 : 0;
}

int HostRegisterPanelType(IntroHost* host, const char* typeId, const char* title,
                          IntroPanelDrawCallback draw, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !typeId || !*typeId || !title || !*title || !draw) return 0;
    const std::string id = typeId;
    if (!ValidPluginId(id) || IsReservedPanelType(id)) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const PanelTypeEntry& entry : impl.panelTypes) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    impl.panelTypes.erase(std::remove_if(impl.panelTypes.begin(), impl.panelTypes.end(),
                                         [&](const PanelTypeEntry& p) { return p.id == id; }),
                          impl.panelTypes.end());
    PanelTypeEntry entry;
    entry.id = id;
    entry.title = title;
    entry.pluginId = r->id;
    entry.owner = r;
    entry.draw = draw;
    entry.userdata = userdata;
    impl.panelTypes.push_back(std::move(entry));
    return 1;
}

int HostUnregisterPanelType(IntroHost* host, const char* typeId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !typeId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.panelTypes.size();
    bool owned = false;
    for (const PanelTypeEntry& p : impl.panelTypes) {
        if (p.owner == r && p.id == typeId) owned = true;
    }
    if (!owned) return 0;
    if (impl.workspace) impl.workspace->ClosePluginPanelsByType(typeId);
    impl.panelTypes.erase(std::remove_if(impl.panelTypes.begin(), impl.panelTypes.end(),
                                         [&](const PanelTypeEntry& p) {
                                             return p.owner == r && p.id == typeId;
                                         }),
                          impl.panelTypes.end());
    return impl.panelTypes.size() != before ? 1 : 0;
}

int HostOpenPanel(IntroHost*, const char* typeId, int activate) {
    if (!typeId) return -1;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const PanelTypeEntry& p : impl.panelTypes) {
        if (p.id == typeId && impl.workspace) {
            return impl.workspace->OpenPluginPanel(p.id, p.title, activate != 0);
        }
    }
    return -1;
}

int HostPanelClose(IntroHost*, int panelId) {
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    return ws && ws->ClosePluginPanel(panelId) ? 1 : 0;
}

int HostPanelSetTitle(IntroHost*, int panelId, const char* title) {
    if (!title) return 0;
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    return ws && ws->SetPluginPanelTitle(panelId, title) ? 1 : 0;
}

int HostPanelActivate(IntroHost*, int panelId) {
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    return ws && ws->ActivatePluginPanel(panelId) ? 1 : 0;
}

int HostRegisterObjectCategory(IntroHost* host, const char* categoryId, const char* label,
                               int order) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !categoryId || !label || !*label) return 0;
    const std::string id = categoryId;
    if (!ValidPluginId(id)) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const ObjectCategoryEntry& entry : impl.objectCategories) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    impl.objectCategories.erase(
        std::remove_if(impl.objectCategories.begin(), impl.objectCategories.end(),
                       [&](const ObjectCategoryEntry& c) { return c.id == id; }),
        impl.objectCategories.end());
    ObjectCategoryEntry entry;
    entry.id = id;
    entry.label = label;
    entry.order = order;
    entry.pluginId = r->id;
    entry.owner = r;
    impl.objectCategories.push_back(std::move(entry));
    return 1;
}

int HostUnregisterObjectCategory(IntroHost* host, const char* categoryId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !categoryId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const std::string id = categoryId;
    const size_t before = impl.objectCategories.size();
    impl.objectCategories.erase(
        std::remove_if(impl.objectCategories.begin(), impl.objectCategories.end(),
                       [&](const ObjectCategoryEntry& c) {
                           return c.owner == r && c.id == id;
                       }),
        impl.objectCategories.end());
    if (impl.objectCategories.size() == before) return 0;
    impl.objectTypes.erase(std::remove_if(impl.objectTypes.begin(), impl.objectTypes.end(),
                                          [&](const ObjectTypeEntry& t) {
                                              return t.owner == r && t.categoryId == id;
                                          }),
                           impl.objectTypes.end());
    return 1;
}

int HostRegisterObjectType(IntroHost* host, const char* typeId, const char* label,
                           const char* categoryId, const char* templateJson, int order) {
    (void)order;
    Runtime* r = RuntimeFromHost(host);
    if (!r || !typeId || !*typeId || !label || !*label || !categoryId || !templateJson)
        return 0;
    const std::string id = typeId;
    if (!ValidPluginId(id)) return 0;
    static const char* kBuiltinKinds[] = {"empty", "cube", "sphere", "plane", "circle",
                                          "ring", "cylinder", "cone", "light", "camera",
                                          "ui_panel"};
    for (const char* builtin : kBuiltinKinds) {
        if (id == builtin) return 0;
    }
    auto& impl = *PluginManager::Instance().ImplAccess();
    bool categoryExists = false;
    for (const ObjectCategoryEntry& c : impl.objectCategories) {
        if (c.id == categoryId) categoryExists = true;
    }
    if (!categoryExists) return 0;
    for (const ObjectTypeEntry& entry : impl.objectTypes) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    try {
        json parsed = json::parse(templateJson);
        if (!parsed.is_object()) return 0;
    } catch (...) {
        return 0;
    }
    impl.objectTypes.erase(
        std::remove_if(impl.objectTypes.begin(), impl.objectTypes.end(),
                       [&](const ObjectTypeEntry& t) { return t.id == id; }),
        impl.objectTypes.end());
    ObjectTypeEntry entry;
    entry.id = id;
    entry.label = label;
    entry.categoryId = categoryId;
    entry.templateJson = templateJson;
    entry.pluginId = r->id;
    entry.owner = r;
    impl.objectTypes.push_back(std::move(entry));
    return 1;
}

int HostUnregisterObjectType(IntroHost* host, const char* typeId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !typeId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.objectTypes.size();
    impl.objectTypes.erase(
        std::remove_if(impl.objectTypes.begin(), impl.objectTypes.end(),
                       [&](const ObjectTypeEntry& t) {
                           return t.owner == r && t.id == typeId;
                       }),
        impl.objectTypes.end());
    return impl.objectTypes.size() != before ? 1 : 0;
}

bool ParseComponentFieldsJson(const char* text, ScriptClassInfo* out) {
    if (!text || !out) return false;
    json document;
    try {
        document = json::parse(text);
    } catch (...) {
        return false;
    }
    if (!document.is_array() || document.size() > 32) return false;
    out->fields.clear();
    for (const json& item : document) {
        if (!item.is_object()) return false;
        if (!item.contains("name") || !item["name"].is_string()) return false;
        const std::string name = item["name"].get<std::string>();
        if (name.empty() || name.size() > 64) return false;
        for (const ScriptFieldInfo& existing : out->fields) {
            if (existing.name == name) return false;
        }
        const std::string type =
            item.contains("type") && item["type"].is_string()
                ? LowerAscii(item["type"].get<std::string>())
                : std::string("float");
        ScriptFieldInfo field;
        field.name = name;
        if (type == "float" || type == "double") {
            field.type = ScriptFieldType::Float;
        } else if (type == "int") {
            field.type = ScriptFieldType::Int;
        } else if (type == "bool") {
            field.type = ScriptFieldType::Bool;
        } else if (type == "vector2") {
            field.type = ScriptFieldType::Vector2;
        } else if (type == "vector3") {
            field.type = ScriptFieldType::Vector3;
        } else if (type == "vector4") {
            field.type = ScriptFieldType::Vector4;
        } else if (type == "string") {
            field.type = ScriptFieldType::String;
        } else if (type == "gameobject" || type == "object") {
            field.type = ScriptFieldType::GameObject;
            field.defaultValues[0] = -1.0f;
        } else {
            return false;
        }
        if (item.contains("default")) {
            const json& value = item["default"];
            if (field.type == ScriptFieldType::String) {
                if (value.is_string()) field.defaultString = value.get<std::string>();
            } else if (field.type == ScriptFieldType::Bool) {
                if (value.is_boolean()) field.defaultValues[0] = value.get<bool>() ? 1.0f : 0.0f;
                else if (value.is_number()) field.defaultValues[0] = value.get<double>() != 0.0;
            } else if (field.type == ScriptFieldType::Int || field.type == ScriptFieldType::Float ||
                       field.type == ScriptFieldType::GameObject) {
                if (value.is_number()) {
                    const double number = value.get<double>();
                    field.defaultValues[0] = field.type == ScriptFieldType::GameObject
                                                 ? static_cast<float>(std::llround(number))
                                                 : static_cast<float>(number);
                } else if (value.is_boolean()) {
                    field.defaultValues[0] = value.get<bool>() ? 1.0f : 0.0f;
                }
            } else {
                if (value.is_array()) {
                    for (size_t i = 0; i < 4 && i < value.size(); ++i) {
                        if (value[i].is_number())
                            field.defaultValues[i] = static_cast<float>(value[i].get<double>());
                    }
                } else if (value.is_number()) {
                    field.defaultValues[0] = static_cast<float>(value.get<double>());
                }
            }
        }
        out->fields.push_back(std::move(field));
    }
    return true;
}

int RegisterComponentEntry(IntroHost* host, const char* componentId, const char* label,
                           const char* fieldsJson, const IntroPluginComponentCallbacks* callbacks,
                           IntroPluginComponentUpdateCallback update, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !componentId || !*componentId || !label || !fieldsJson) return 0;
    const std::string id = componentId;
    if (!ValidPluginId(id) || id.size() > 64) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    for (const ComponentEntry& entry : impl.components) {
        if (entry.id == id && entry.owner != r) return 0;
    }
    ScriptClassInfo info;
    info.name = id;
    info.sourcePath = "@plugin/" + id;
    if (!ParseComponentFieldsJson(fieldsJson, &info)) return 0;
    impl.components.erase(
        std::remove_if(impl.components.begin(), impl.components.end(),
                       [&](const ComponentEntry& c) { return c.id == id; }),
        impl.components.end());
    ComponentEntry entry;
    entry.id = id;
    entry.label = label;
    entry.pluginId = r->id;
    entry.info = std::move(info);
    entry.update = callbacks != nullptr ? callbacks->update : update;
    if (callbacks != nullptr) {
        entry.start = callbacks->start;
        entry.fixedUpdate = callbacks->fixed_update;
        entry.destroyCallback = callbacks->destroy;
        entry.physicsEvent = callbacks->physics_event;
    }
    entry.userdata = userdata;
    entry.owner = r;
    impl.components.push_back(std::move(entry));
    return 1;
}

int HostRegisterComponent(IntroHost* host, const char* componentId, const char* label,
                          const char* fieldsJson,
                          IntroPluginComponentUpdateCallback update, void* userdata) {
    return RegisterComponentEntry(host, componentId, label, fieldsJson, nullptr, update,
                                  userdata);
}

int HostRegisterComponentEx(IntroHost* host, const char* componentId, const char* label,
                            const char* fieldsJson,
                            const IntroPluginComponentCallbacks* callbacks, void* userdata) {
    if (!callbacks || callbacks->struct_size < sizeof(IntroPluginComponentCallbacks)) return 0;
    return RegisterComponentEntry(host, componentId, label, fieldsJson, callbacks, nullptr,
                                  userdata);
}

int HostUnregisterComponent(IntroHost* host, const char* componentId) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !componentId) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.components.size();
    impl.components.erase(
        std::remove_if(impl.components.begin(), impl.components.end(),
                       [&](const ComponentEntry& c) {
                           return c.owner == r && c.id == componentId;
                       }),
        impl.components.end());
    return impl.components.size() != before ? 1 : 0;
}

int HostSceneAddPluginComponent(IntroHost*, int objectId, const char* componentId) {
    if (!componentId) return 0;
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    if (!ws) return 0;
    std::string error;
    const bool ok = ws->AddPluginComponentWithHistory(objectId, componentId, &error);
    if (!ok) LogWarn("Plugin scene_add_plugin_component failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostSceneRemovePluginComponent(IntroHost*, int objectId, const char* componentId) {
    if (!componentId) return 0;
    EditorWorkspace* ws = PluginManager::Instance().BoundWorkspace();
    if (!ws) return 0;
    std::string error;
    const bool ok = ws->RemovePluginComponentWithHistory(objectId, componentId, &error);
    if (!ok) LogWarn("Plugin scene_remove_plugin_component failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostRegisterHostHook(IntroHost* host, const char* name, int priority,
                         IntroHostHookCallback callback, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !name || !*name || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    impl.hostHooks.erase(
        std::remove_if(impl.hostHooks.begin(), impl.hostHooks.end(),
                       [&](const HostHookEntry& h) {
                           return h.owner == r && h.name == name && h.callback == callback;
                       }),
        impl.hostHooks.end());
    HostHookEntry entry;
    entry.name = name;
    entry.priority = priority;
    entry.order = impl.nextHostHookOrder++;
    entry.callback = callback;
    entry.userdata = userdata;
    entry.owner = r;
    impl.hostHooks.push_back(std::move(entry));
    std::stable_sort(impl.hostHooks.begin(), impl.hostHooks.end(),
                     [](const HostHookEntry& a, const HostHookEntry& b) {
                         if (a.priority != b.priority) return a.priority < b.priority;
                         return a.order < b.order;
                     });
    return 1;
}

int HostUnregisterHostHook(IntroHost* host, const char* name,
                           IntroHostHookCallback callback, void* userdata) {
    (void)userdata;
    Runtime* r = RuntimeFromHost(host);
    if (!r || !name || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    const size_t before = impl.hostHooks.size();
    impl.hostHooks.erase(
        std::remove_if(impl.hostHooks.begin(), impl.hostHooks.end(),
                       [&](const HostHookEntry& h) {
                           return h.owner == r && h.name == name && h.callback == callback;
                       }),
        impl.hostHooks.end());
    return impl.hostHooks.size() != before ? 1 : 0;
}

int HostSubscribe(IntroHost* host, const char* eventName, IntroEventCallback callback,
                  void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !eventName || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    HookEntry entry;
    entry.id = impl.nextSubscriptionId++;
    entry.owner = r;
    entry.event = eventName;
    entry.callback = callback;
    entry.userdata = userdata;
    impl.hooks.push_back(entry);
    return entry.id;
}

int HostUnsubscribe(IntroHost* host, int subscription) {
    Runtime* r = RuntimeFromHost(host);
    if (!r) return 0;
    auto& hooks = PluginManager::Instance().ImplAccess()->hooks;
    const size_t before = hooks.size();
    hooks.erase(std::remove_if(hooks.begin(), hooks.end(),
                               [&](const HookEntry& h) {
                                   return h.owner == r && h.id == subscription;
                               }),
                hooks.end());
    return hooks.size() != before ? 1 : 0;
}

EditorWorkspace* BoundWorkspace() { return PluginManager::Instance().BoundWorkspace(); }

char* HostSceneGetJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    std::string text;
    if (!ws->GetActiveSceneJson(&text)) return nullptr;
    return DupString(text);
}

int HostSceneSetJson(IntroHost*, const char* jsonText, const char* undoLabel) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !jsonText) return 0;
    std::string error;
    const bool ok = ws->SetActiveSceneJson(jsonText, undoLabel ? undoLabel : "插件修改", &error);
    if (!ok) LogWarn("Plugin scene_set_json failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostSceneOpen(IntroHost*, const char* path) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !path || !*path) return -1;
    const fs::path resolved = ResolveProjectPath(ws, path);
    const int panelId = ws->OpenSceneEditor(resolved);
    return panelId >= 0 ? panelId : -1;
}

int HostSceneSave(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return 0;
    return ws->SaveActiveScene() ? 1 : 0;
}

int HostSceneAddObject(IntroHost*, const char* kind, int parentObjectId, const char* name) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return -1;
    int newId = -1;
    std::string error;
    if (!ws->AddSceneObjectWithHistory(kind ? kind : "empty", parentObjectId, name ? name : "",
                                       &newId, &error)) {
        LogWarn("Plugin scene_add_object failed: %s", error.c_str());
        return -1;
    }
    return newId;
}

int HostSceneDeleteObject(IntroHost*, int objectId) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return 0;
    std::string error;
    const bool ok = ws->DeleteSceneObjectWithHistory(objectId, &error);
    if (!ok) LogWarn("Plugin scene_delete_object failed: %s", error.c_str());
    return ok ? 1 : 0;
}

char* HostSelectionGetJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    const int panelId = ws->ActiveScenePanelId();
    json doc;
    doc["panel"] = panelId;
    doc["active_object"] = panelId >= 0 ? ws->ActiveObjectId(panelId) : -1;
    doc["selected"] = panelId >= 0 ? ws->ActiveSceneSelectedObjectIds() : std::vector<int>{};
    doc["scene_path"] =
        panelId >= 0 ? platform::PathToUtf8(ws->ScenePath(panelId)) : std::string();
    return DupString(doc.dump());
}

char* HostSceneListObjectsJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    std::string text;
    if (!ws->GetActiveSceneJson(&text)) return nullptr;
    try {
        const json doc = json::parse(text);
        json result = json::array();
        if (doc.is_object() && doc.contains("objects") && doc["objects"].is_array()) {
            for (const json& object : doc["objects"]) {
                if (!object.is_object() || !object.contains("id")) continue;
                json item;
                item["id"] = object["id"];
                item["name"] = object.value("name", std::string());
                item["type"] = object.value("type", std::string());
                item["collection"] = object.value("collection", 0);
                item["parent"] = object.contains("parent") && object["parent"].is_number()
                                     ? object["parent"].get<int>()
                                     : -1;
                item["visible"] = object.value("visible", true);
                item["components"] =
                    object.contains("components") && object["components"].is_array()
                        ? object["components"]
                        : json::array();
                result.push_back(std::move(item));
            }
        }
        return DupString(result.dump());
    } catch (...) {
        return nullptr;
    }
}

char* HostSceneGetObjectJson(IntroHost*, int objectId) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    std::string text;
    if (!ws->GetActiveSceneJson(&text)) return nullptr;
    try {
        const json doc = json::parse(text);
        if (doc.is_object() && doc.contains("objects") && doc["objects"].is_array()) {
            for (const json& object : doc["objects"]) {
                if (object.is_object() && object.value("id", -1) == objectId) {
                    return DupString(object.dump());
                }
            }
        }
    } catch (...) {
    }
    return nullptr;
}

int HostSceneSetObjectJson(IntroHost*, int objectId, const char* jsonText,
                           const char* undoLabel) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !jsonText) return 0;
    std::string sceneText;
    if (!ws->GetActiveSceneJson(&sceneText)) return 0;
    try {
        json replacement = json::parse(jsonText);
        if (!replacement.is_object()) return 0;
        json doc = json::parse(sceneText);
        if (!doc.is_object() || !doc.contains("objects") || !doc["objects"].is_array()) {
            return 0;
        }
        bool found = false;
        for (json& object : doc["objects"]) {
            if (!object.is_object() || object.value("id", -1) != objectId) continue;
            found = true;
            if (!replacement.contains("name") && object.contains("name")) {
                replacement["name"] = object["name"];
            }
            if (!replacement.contains("collection") && object.contains("collection")) {
                replacement["collection"] = object["collection"];
            }
            replacement["id"] = objectId;
            object = replacement;
            break;
        }
        if (!found) return 0;
        const bool ok = ws->SetActiveSceneJson(
            doc.dump(), undoLabel ? undoLabel : "插件修改物体", nullptr);
        return ok ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

int HostSceneAddComponent(IntroHost*, int objectId, const char* componentName) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !componentName) return 0;
    std::string error;
    const bool ok = ws->AddSceneComponentWithHistory(objectId, componentName, &error);
    if (!ok) LogWarn("Plugin scene_add_component failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostSceneRemoveComponent(IntroHost*, int objectId, const char* componentName) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !componentName) return 0;
    std::string error;
    const bool ok = ws->RemoveSceneComponentWithHistory(objectId, componentName, &error);
    if (!ok) LogWarn("Plugin scene_remove_component failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostSceneRenameObject(IntroHost*, int objectId, const char* newName) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !newName || !*newName) return 0;
    std::string error;
    const bool ok = ws->RenameSceneObjectWithHistory(objectId, newName, &error);
    if (!ok) LogWarn("Plugin scene_rename_object failed: %s", error.c_str());
    return ok ? 1 : 0;
}

int HostSceneSelectObject(IntroHost*, int objectId) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return 0;
    return ws->SelectSceneObject(objectId) ? 1 : 0;
}

char* HostProjectInfoJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || ws->Root().empty()) return nullptr;
    json doc;
    const fs::path root = ws->Root();
    doc["root"] = platform::PathToUtf8(root);
    doc["name"] = platform::PathToUtf8(root.filename());
    const fs::path defaultScene = ws->DefaultScenePath();
    std::string scenePath;
    if (!defaultScene.empty()) {
        std::error_code ec;
        const fs::path absRoot = fs::absolute(root, ec).lexically_normal();
        const fs::path absScene = fs::absolute(defaultScene, ec).lexically_normal();
        const fs::path rel = absScene.lexically_relative(absRoot);
        scenePath = rel.empty() || *rel.begin() == L".." ? platform::PathToUtf8(defaultScene)
                                                          : platform::PathToUtf8(rel);
    }
    doc["default_scene"] = scenePath;
    doc["fixed_timestep"] = ws->ProjectFixedInterval();
    doc["scene_count"] = static_cast<int>(ws->ProjectSceneFiles().size());
    return DupString(doc.dump());
}

char* HostProjectListFilesJson(IntroHost*, const char* subdir, int recursive) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    fs::path base;
    std::string error;
    if (!ResolveInsideProject(ws, subdir ? subdir : "", &base, &error, true)) return nullptr;
    std::error_code ec;
    if (!fs::is_directory(base, ec)) return DupString("[]");
    const fs::path root = fs::absolute(ws->Root(), ec).lexically_normal();
    json result = json::array();
    size_t count = 0;
    constexpr size_t kMaxEntries = 4000;
    auto addEntry = [&](const fs::directory_entry& entry) {
        if (count >= kMaxEntries) return;
        std::error_code de;
        const fs::path path = entry.path();
        const bool dir = entry.is_directory(de);
        if (dir && path.filename() == L".git") return;
        const fs::path rel = fs::absolute(path, de).lexically_normal().lexically_relative(root);
        json item;
        item["path"] = platform::PathToUtf8(rel.generic_wstring());
        item["dir"] = dir;
        item["size"] = dir ? 0 : static_cast<uint64_t>(entry.file_size(de));
        result.push_back(std::move(item));
        ++count;
    };
    if (recursive) {
        fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied,
                                            ec);
        const fs::recursive_directory_iterator end;
        while (!ec && it != end && count < kMaxEntries) {
            std::error_code de;
            if (it->is_directory(de) && it->path().filename() == L".git") {
                it.disable_recursion_pending();
            } else {
                addEntry(*it);
            }
            it.increment(ec);
        }
    } else {
        for (fs::directory_iterator it(base, fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && it != end && count < kMaxEntries; it.increment(ec)) {
            addEntry(*it);
        }
    }
    return DupString(result.dump());
}

char* HostProjectReadTextFile(IntroHost*, const char* path) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !path || !*path) return nullptr;
    fs::path resolved;
    std::string error;
    if (!ResolveInsideProject(ws, path, &resolved, &error, false)) return nullptr;
    std::error_code ec;
    if (!fs::is_regular_file(resolved, ec)) return nullptr;
    const auto size = fs::file_size(resolved, ec);
    if (ec || size > 4u * 1024u * 1024u) return nullptr;
    std::ifstream input(resolved, std::ios::binary);
    if (!input) return nullptr;
    std::string text;
    text.resize(static_cast<size_t>(size));
    if (size > 0) input.read(text.data(), static_cast<std::streamsize>(size));
    if (!input && !input.eof()) return nullptr;
    text.resize(static_cast<size_t>(input.gcount() > 0 ? input.gcount() : size));
    return DupString(text);
}

int HostProjectWriteTextFile(IntroHost*, const char* path, const char* text) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !path || !*path) return 0;
    fs::path resolved;
    std::string error;
    if (!ResolveInsideProject(ws, path, &resolved, &error, false)) return 0;
    std::string content = text ? text : "";
    if (content.size() > 8u * 1024u * 1024u) return 0;
    std::error_code ec;
    fs::create_directories(resolved.parent_path(), ec);
    if (ec) return 0;
    return platform::WriteFileAtomically(resolved, content, &error) ? 1 : 0;
}

int HostProjectRevealPath(IntroHost*, const char* path) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws || !path || !*path) return 0;
    fs::path resolved;
    std::string error;
    if (!ResolveInsideProject(ws, path, &resolved, &error, true)) return 0;
    std::error_code ec;
    if (!fs::exists(resolved, ec)) return 0;
    platform::RevealInExplorer(resolved);
    return 1;
}

char* HostWorkspaceStateJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return nullptr;
    json doc;
    doc["project_root"] = platform::PathToUtf8(ws->Root());
    const int activePanelId = ws->ActivePanelId();
    PanelType activeType = PanelType::FileExplorer;
    bool activeTypeKnown = false;
    json panels = json::array();
    for (int i = 0; i < ws->PanelCount(); ++i) {
        const int id = ws->PanelIdAt(i);
        const PanelType type = ws->PanelTypeAt(i);
        json item;
        item["id"] = id;
        item["type"] = PanelTypePluginName(type);
        item["title"] = ws->PanelTitleAt(i);
        panels.push_back(std::move(item));
        if (id == activePanelId) {
            activeType = type;
            activeTypeKnown = true;
        }
    }
    doc["active_panel"] = activePanelId;
    doc["active_panel_type"] = activeTypeKnown ? PanelTypePluginName(activeType) : "";
    doc["panels"] = std::move(panels);

    const int scenePanel = ws->ActiveScenePanelId();
    if (scenePanel >= 0) {
        std::string sceneText;
        if (ws->GetActiveSceneJson(&sceneText)) {
            json scene;
            scene["panel"] = scenePanel;
            scene["path"] = platform::PathToUtf8(ws->ScenePath(scenePanel));
            scene["dirty"] = ws->SceneDirty(scenePanel);
            scene["selected"] = ws->ActiveSceneSelectedObjectIds();
            scene["active_object"] = ws->ActiveObjectId(scenePanel);
            try {
                const json parsed = json::parse(sceneText);
                scene["object_count"] = parsed.contains("objects") &&
                                                parsed["objects"].is_array()
                                            ? parsed["objects"].size()
                                            : 0;
            } catch (...) {
                scene["object_count"] = 0;
            }
            doc["scene"] = std::move(scene);
        } else {
            doc["scene"] = nullptr;
        }
    } else {
        doc["scene"] = nullptr;
    }

    if (activeTypeKnown && activeType == PanelType::CodeEditor) {
        if (const CodeEditor* code = ws->CodePanel(activePanelId)) {
            json info;
            info["panel"] = activePanelId;
            info["path"] = platform::PathToUtf8(code->ActivePath());
            info["title"] = code->ActiveTitle();
            info["dirty"] = code->ActiveDirty();
            info["line"] = code->ActiveLine();
            info["column"] = code->ActiveColumn();
            info["tabs"] = code->TabCount();
            doc["code"] = std::move(info);
        } else {
            doc["code"] = nullptr;
        }
    } else {
        doc["code"] = nullptr;
    }
    return DupString(doc.dump());
}

int HostWorkspaceCommand(IntroHost*, const char* command, const char* arg) {
    if (!command) return 0;
    const std::string cmd = command;
    const std::string value = arg ? arg : "";
    if (cmd == "set_theme") {
        auto& impl = *PluginManager::Instance().ImplAccess();
        if (!impl.themeSetter || value.empty()) return 0;
        impl.themeSetter(value);
        return 1;
    }
    if (cmd == "notify") {
        LogInfo("[plugin notify] %s", value.c_str());
        return 1;
    }
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return 0;
    if (cmd == "save_all") return ws->SaveAllForPackage() ? 1 : 1;
    if (cmd == "save_scene") return ws->SaveActiveScene() ? 1 : 0;
    if (cmd == "save_active_code") return ws->SaveActiveCode() ? 1 : 0;
    if (cmd == "undo") {
        const int panelId = ws->HistoryPanelId();
        return panelId >= 0 && ws->UndoSceneHistory(panelId) ? 1 : 0;
    }
    if (cmd == "redo") {
        const int panelId = ws->HistoryPanelId();
        return panelId >= 0 && ws->RedoSceneHistory(panelId) ? 1 : 0;
    }
    if (cmd == "compile_scripts") {
        ws->CompileProjectScriptsFromMenu();
        return 1;
    }
    if (cmd == "run_project") {
        ws->RunProjectScriptsFromMenu();
        return 1;
    }
    if (cmd == "open_code") {
        if (value.empty()) return 0;
        const fs::path resolved = ResolveProjectPath(ws, value);
        return ws->OpenCodeFileInPanel(resolved) >= 0 ? 1 : 0;
    }
    if (cmd == "open_scene") {
        if (value.empty()) return 0;
        const fs::path resolved = ResolveProjectPath(ws, value);
        return ws->OpenSceneEditor(resolved) >= 0 ? 1 : 0;
    }
    if (cmd == "open_panel") {
        if (PluginManager::Instance().HasPanelType(value)) {
            return ws->OpenPluginPanel(value, PluginManager::Instance().PanelTypeTitle(value)) >= 0
                       ? 1
                       : 0;
        }
        PanelType type = PanelType::SceneEditor;
        if (value == "explorer") type = PanelType::FileExplorer;
        else if (value == "code") type = PanelType::CodeEditor;
        else if (value == "scene") type = PanelType::SceneEditor;
        else if (value == "material") type = PanelType::MaterialGraph;
        else if (value == "terminal") type = PanelType::Terminal;
        else return 0;
        return ws->OpenPanel(type) >= 0 ? 1 : 0;
    }
    return 0;
}

void HostNotify(IntroHost*, const char* message, int isError) {
    if (isError) LogWarn("[plugin] %s", message ? message : "");
    else LogInfo("[plugin] %s", message ? message : "");
}

char* HostThemeGetJson(IntroHost*) {
    ThemeMode mode = ThemeMode::System;
    std::string selection;
    if (!LoadThemeSelection(ThemePreferencePath(), selection)) selection = "system";
    Theme theme;
    if (selection != "system" && selection != "light" && selection != "dark" &&
        PluginManager::Instance().BuildPluginTheme(selection, &theme)) {
        // custom plugin theme
    } else {
        (void)LoadThemePreference(ThemePreferencePath(), mode);
        const bool dark = ResolveDarkTheme(mode, platform::SystemUsesDarkTheme());
        theme = MakeTheme(dark);
    }
    json doc;
    doc["mode"] = selection;
    doc["dark"] = theme.dark;
    auto hex = [](Color c) {
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "%02x%02x%02x", c.r, c.g, c.b);
        return std::string(buffer);
    };
    doc["accent"] = hex(theme.accent);
    doc["text"] = hex(theme.text);
    doc["text_dim"] = hex(theme.textDim);
    doc["content_bg"] = hex(theme.contentBg);
    doc["nav_bg"] = hex(theme.navBg);
    doc["field_bg"] = hex(theme.fieldBg);
    doc["field_border"] = hex(theme.fieldBorder);
    doc["danger"] = hex(theme.danger);
    doc["code_bg"] = hex(theme.codeBg);
    doc["syntax_keyword"] = hex(theme.syntaxKeyword);
    doc["syntax_string"] = hex(theme.syntaxString);
    doc["syntax_comment"] = hex(theme.syntaxComment);
    return DupString(doc.dump());
}

Runtime* RuntimeForConfig(IntroHost* host) {
    Runtime* r = RuntimeFromHost(host);
    if (!r) return nullptr;
    // Reload lazily when the file was created outside config_set.
    return r;
}

char* HostConfigGet(IntroHost* host, const char* key) {
    Runtime* r = RuntimeForConfig(host);
    if (!r || !key) return nullptr;
    auto it = r->config.find(key);
    if (it == r->config.end()) return nullptr;
    return DupString(it->second);
}

int HostConfigSet(IntroHost* host, const char* key, const char* value) {
    Runtime* r = RuntimeForConfig(host);
    if (!r || !key) return 0;
    if (value) r->config[key] = value;
    else r->config.erase(key);
    auto* impl = PluginManager::Instance().ImplAccess();
    impl->SaveConfig(r);
    json payload;
    payload["plugin"] = r->id;
    payload["key"] = key;
    payload["value"] = value ? value : "";
    impl->DispatchEvent("config_changed", payload.dump());
    return 1;
}

char* HostClipboardGet(IntroHost*) {
    return DupString(platform::GetClipboardUtf8());
}

int HostClipboardSet(IntroHost*, const char* text) {
    return platform::SetClipboardUtf8(text ? text : "") ? 1 : 0;
}

void HostFreeString(IntroHost*, char* text) { std::free(text); }

char* HostPanelsJson(IntroHost*) {
    EditorWorkspace* ws = BoundWorkspace();
    if (!ws) return DupString("[]");
    return DupString(ws->PanelListJson());
}

IntroHostApi MakeHostApi() {
    IntroHostApi api{};
    api.api_version = INTRO_PLUGIN_API_VERSION;
    api.struct_size = sizeof(IntroHostApi);
    api.log = &HostLog;
    api.engine_version = &HostEngineVersion;
    api.app_data_dir = &HostAppDataDir;
    api.plugin_dir = &HostPluginDir;
    api.project_root = &HostProjectRoot;
    api.panels_json = &HostPanelsJson;
    api.subscribe = &HostSubscribe;
    api.unsubscribe = &HostUnsubscribe;
    api.register_menu = &HostRegisterMenu;
    api.unregister_menu = &HostUnregisterMenu;
    api.menu_add_item = &HostMenuAddItem;
    api.menu_remove_item = &HostMenuRemoveItem;
    api.menu_set_item_visible = &HostMenuSetItemVisible;
    api.register_shortcut = &HostRegisterShortcut;
    api.unregister_shortcut = &HostUnregisterShortcut;
    api.set_shortcut_binding = &HostSetShortcutBinding;
    api.shortcut_binding = &HostShortcutBinding;
    api.register_theme = &HostRegisterTheme;
    api.update_theme = &HostUpdateTheme;
    api.unregister_theme = &HostUnregisterTheme;
    api.register_panel_type = &HostRegisterPanelType;
    api.unregister_panel_type = &HostUnregisterPanelType;
    api.open_panel = &HostOpenPanel;
    api.panel_close = &HostPanelClose;
    api.panel_set_title = &HostPanelSetTitle;
    api.panel_activate = &HostPanelActivate;
    api.register_object_category = &HostRegisterObjectCategory;
    api.unregister_object_category = &HostUnregisterObjectCategory;
    api.register_object_type = &HostRegisterObjectType;
    api.unregister_object_type = &HostUnregisterObjectType;
    api.register_component = &HostRegisterComponent;
    api.unregister_component = &HostUnregisterComponent;
    api.scene_add_plugin_component = &HostSceneAddPluginComponent;
    api.scene_remove_plugin_component = &HostSceneRemovePluginComponent;
    api.register_host_hook = &HostRegisterHostHook;
    api.unregister_host_hook = &HostUnregisterHostHook;
    api.scene_get_json = &HostSceneGetJson;
    api.scene_set_json = &HostSceneSetJson;
    api.scene_open = &HostSceneOpen;
    api.scene_save = &HostSceneSave;
    api.scene_add_object = &HostSceneAddObject;
    api.scene_delete_object = &HostSceneDeleteObject;
    api.selection_get_json = &HostSelectionGetJson;
    api.scene_list_objects_json = &HostSceneListObjectsJson;
    api.scene_get_object_json = &HostSceneGetObjectJson;
    api.scene_set_object_json = &HostSceneSetObjectJson;
    api.scene_add_component = &HostSceneAddComponent;
    api.scene_remove_component = &HostSceneRemoveComponent;
    api.scene_rename_object = &HostSceneRenameObject;
    api.scene_select_object = &HostSceneSelectObject;
    api.project_info_json = &HostProjectInfoJson;
    api.project_list_files_json = &HostProjectListFilesJson;
    api.project_read_text_file = &HostProjectReadTextFile;
    api.project_write_text_file = &HostProjectWriteTextFile;
    api.project_reveal_path = &HostProjectRevealPath;
    api.workspace_state_json = &HostWorkspaceStateJson;
    api.workspace_command = &HostWorkspaceCommand;
    api.notify = &HostNotify;
    api.theme_get_json = &HostThemeGetJson;
    api.config_get = &HostConfigGet;
    api.config_set = &HostConfigSet;
    api.clipboard_get = &HostClipboardGet;
    api.clipboard_set = &HostClipboardSet;
    api.free_string = &HostFreeString;
    api.register_component_ex = &HostRegisterComponentEx;
    return api;
}

} // namespace

// ---------------------------------------------------------------------------
// PluginManager public interface
// ---------------------------------------------------------------------------

PluginManager::PluginManager() : impl_(new Impl()) {
    impl_->root = platform::AppDataDir() / L"plugins";
    impl_->registryPath = platform::AppDataDir() / L"plugins.json";
    impl_->themeCachePath = platform::AppDataDir() / L"plugin-themes.json";
    impl_->api = MakeHostApi();
}

PluginManager::~PluginManager() {
    Shutdown();
    delete impl_;
    impl_ = nullptr;
}

PluginManager& PluginManager::Instance() {
    static PluginManager manager;
    return manager;
}

std::string PluginManager::EngineVersion() {
    return "0.1.0";
}

fs::path PluginManager::PluginDataRoot() const { return impl_->root; }
const fs::path& PluginManager::PluginsRoot() const { return impl_->root; }
const fs::path& PluginManager::RegistryPath() const { return impl_->registryPath; }

void PluginManager::Initialize() {
    std::error_code ec;
    fs::create_directories(impl_->root, ec);
    impl_->LoadRegistry();
    impl_->LoadThemeCache();
    Rescan();
    for (const PluginInfo& info : impl_->infos) {
        if (info.enabled) {
            std::string error;
            if (!impl_->LoadPlugin(info.id, &error)) {
                LogWarn("Plugin '%s' failed to load: %s", info.id.c_str(), error.c_str());
            }
        }
    }
}

void PluginManager::InitializeRuntime(const fs::path& bundledPluginsRoot) {
    if (bundledPluginsRoot.empty()) {
        Initialize();
        return;
    }
    impl_->bundledMode = true;
    impl_->root = bundledPluginsRoot;
    impl_->registryPath = bundledPluginsRoot / L"plugins.json";
    impl_->themeCachePath = bundledPluginsRoot / L"plugin-themes.json";
    std::error_code ec;
    fs::create_directories(impl_->root, ec);
    Rescan();
    const std::vector<PluginInfo> infos = impl_->infos;
    for (const PluginInfo& info : infos) {
        if (!info.enabled) continue;
        std::string error;
        if (!impl_->LoadPlugin(info.id, &error)) {
            LogWarn("Bundled plugin '%s' failed to load: %s", info.id.c_str(), error.c_str());
        }
    }
}

void PluginManager::Shutdown() {
    if (!impl_) return;
    impl_->bundledMode = false;
    std::vector<std::string> ids;
    for (const auto& [id, runtime] : impl_->runtimes) ids.push_back(id);
    for (const std::string& id : ids) impl_->UnloadPlugin(id);
    impl_->workspace = nullptr;
    impl_->bound = false;
}

void PluginManager::Rescan() {
    std::vector<PluginInfo> infos;
    std::vector<ThemeEntry> manifestThemes;
    std::error_code ec;
    if (fs::is_directory(impl_->root, ec)) {
        for (fs::directory_iterator it(impl_->root, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code entryEc;
            if (!it->is_directory(entryEc)) continue;
            const fs::path dir = it->path();
            PluginInfo info;
            info.directory = dir;
            info.id = platform::PathToUtf8(dir.filename());
            bool manifestOk = false;
            std::ifstream input(dir / L"plugin.json", std::ios::binary);
            if (input) {
                try {
                    const json manifest = json::parse(input);
                    if (manifest.is_object()) {
                        auto str = [&](const char* key) {
                            return manifest.contains(key) && manifest[key].is_string()
                                       ? manifest[key].get<std::string>()
                                       : std::string();
                        };
                        const std::string manifestId = Trim(str("id"));
                        if (ValidPluginId(manifestId)) info.id = manifestId;
                        info.name = Trim(str("name"));
                        info.version = Trim(str("version"));
                        info.author = Trim(str("author"));
                        info.description = Trim(str("description"));
                        info.entry = Trim(str("entry"));
                        info.settings = ParseSettingsFromManifest(manifest);
                        info.thirdParty = !(manifest.contains("thirdParty") &&
                                            manifest["thirdParty"].is_boolean() &&
                                            !manifest["thirdParty"].get<bool>());
                        if (info.name.empty()) info.name = info.id;
                        manifestOk = true;
                        std::vector<ThemeEntry> themes =
                            ParseThemesFromManifest(manifest, info.id);
                        for (ThemeEntry& theme : themes) {
                            bool duplicate = false;
                            for (const ThemeEntry& existing : manifestThemes) {
                                if (existing.id == theme.id) {
                                    duplicate = true;
                                    break;
                                }
                            }
                            if (!duplicate) manifestThemes.push_back(std::move(theme));
                        }
                    }
                } catch (const std::exception& ex) {
                    info.error = std::string(Tr("plugin.json 解析失败：")) + ex.what();
                }
            } else {
                info.error = "缺少 plugin.json";
            }
            if (manifestOk) {
                if (info.entry.empty()) {
                    for (fs::directory_iterator dit(dir, entryEc), dend; !entryEc && dit != dend;
                         dit.increment(entryEc)) {
                        if (dit->is_regular_file(entryEc) &&
                            LowerAscii(platform::PathToUtf8(dit->path().extension())) == ".dll") {
                            info.entry = platform::PathToUtf8(dit->path().filename());
                            break;
                        }
                    }
                }
                if (impl_->bundledMode) {
                    // Plugins shipped inside a packaged game are part of the
                    // package and load unconditionally.
                    info.thirdParty = false;
                    info.enabled = true;
                    info.trusted = true;
                } else {
                    auto reg = impl_->registry.find(info.id);
                    const bool hasReg = reg != impl_->registry.end() && reg->second.is_object();
                    info.enabled =
                        hasReg && reg->second.contains("enabled") &&
                                reg->second["enabled"].is_boolean()
                            ? reg->second["enabled"].get<bool>()
                            : !info.thirdParty;
                    info.trusted = !info.thirdParty ||
                                   (hasReg && reg->second.value("trusted", false));
                    if (info.thirdParty && !info.trusted) info.enabled = false;
                }
                auto runtime = impl_->runtimes.find(info.id);
                if (runtime != impl_->runtimes.end()) {
                    info.loaded = runtime->second->onLoadOk;
                }
                if (!info.enabled) info.loaded = false;
            }
            infos.push_back(std::move(info));
        }
    }
    std::sort(infos.begin(), infos.end(), [](const PluginInfo& a, const PluginInfo& b) {
        return LowerAscii(a.name) < LowerAscii(b.name);
    });
    // Run error strings are stored on the live info; keep loaded/runtime error
    // in sync for entries that were loaded before this scan.
    impl_->infos = std::move(infos);
    impl_->manifestThemes = std::move(manifestThemes);
    impl_->PruneThemeCatalog(impl_->infos);
}

std::vector<PluginInfo> PluginManager::List() const { return impl_->infos; }

std::string PluginManager::GetConfigValue(const std::string& id, const std::string& key,
                                         const std::string& fallback) const {
    if (key.empty()) return fallback;
    auto runtime = impl_->runtimes.find(id);
    if (runtime != impl_->runtimes.end()) {
        auto it = runtime->second->config.find(key);
        return it == runtime->second->config.end() ? fallback : it->second;
    }
    const fs::path path = impl_->DataDirFor(id) / L"data.json";
    std::ifstream input(path, std::ios::binary);
    if (!input) return fallback;
    try {
        const json doc = json::parse(input);
        if (doc.is_object() && doc.contains(key) && doc[key].is_string()) {
            return doc[key].get<std::string>();
        }
    } catch (...) {
    }
    return fallback;
}

bool PluginManager::SetConfigValue(const std::string& id, const std::string& key,
                                   const std::string& value, std::string* error) {
    if (key.empty()) {
        if (error) *error = "设置键为空";
        return false;
    }
    if (!impl_->FindInfo(id)) {
        if (error) *error = "插件不存在";
        return false;
    }
    auto runtime = impl_->runtimes.find(id);
    if (runtime != impl_->runtimes.end()) {
        runtime->second->config[key] = value;
        impl_->SaveConfig(runtime->second.get());
    } else {
        const fs::path path = impl_->DataDirFor(id) / L"data.json";
        json doc = json::object();
        std::ifstream input(path, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) doc = parsed;
            } catch (...) {
            }
        }
        doc[key] = value;
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        std::string writeError;
        if (!platform::WriteFileAtomically(path, doc.dump(2), &writeError)) {
            if (error) *error = std::string(Tr("无法保存插件设置：")) + writeError;
            return false;
        }
    }
    json payload;
    payload["plugin"] = id;
    payload["key"] = key;
    payload["value"] = value;
    impl_->DispatchEvent("config_changed", payload.dump());
    return true;
}

bool PluginManager::SetEnabled(const std::string& id, bool enabled, std::string* error) {
    PluginInfo* info = impl_->FindInfo(id);
    if (!info) {
        if (error) *error = "插件不存在";
        return false;
    }
    if (enabled && info->thirdParty && !info->trusted) {
        if (error) *error = "第三方插件需要先在插件页确认信任";
        return false;
    }
    if (info->enabled == enabled) return true;
    impl_->registry[id]["enabled"] = enabled;
    impl_->SaveRegistry();
    info->enabled = enabled;
    if (enabled) {
        std::string loadError;
        if (!impl_->LoadPlugin(id, &loadError)) {
            info->enabled = true;
            info->loaded = false;
            info->error = loadError;
            if (error) *error = loadError;
            return false;
        }
    } else {
        impl_->UnloadPlugin(id);
        info->error.clear();
    }
    return true;
}

bool PluginManager::SetTrusted(const std::string& id, bool trusted, std::string* error) {
    PluginInfo* info = impl_->FindInfo(id);
    if (!info) {
        if (error) *error = "插件不存在";
        return false;
    }
    if (!info->thirdParty) return true;
    impl_->registry[id]["trusted"] = trusted;
    if (trusted) {
        impl_->registry[id]["enabled"] = true;
        impl_->SaveRegistry();
        info->trusted = true;
        info->enabled = true;
        std::string loadError;
        if (!impl_->LoadPlugin(id, &loadError)) {
            info->loaded = false;
            info->error = loadError;
            if (error) *error = loadError;
            return false;
        }
    } else {
        impl_->registry[id]["enabled"] = false;
        impl_->SaveRegistry();
        impl_->UnloadPlugin(id);
        info->trusted = false;
        info->enabled = false;
        info->error.clear();
    }
    return true;
}

bool PluginManager::Uninstall(const std::string& id, std::string* error) {
    PluginInfo* info = impl_->FindInfo(id);
    if (!info) {
        if (error) *error = "插件不存在";
        return false;
    }
    impl_->UnloadPlugin(id);
    std::error_code ec;
    fs::remove_all(info->directory, ec);
    if (ec) {
        if (error) *error = std::string(Tr("无法删除插件文件夹：")) + ec.message();
        return false;
    }
    impl_->registry.erase(id);
    impl_->SaveRegistry();
    Rescan();
    impl_->SaveThemeCache();
    LogInfo("Plugin uninstalled: %s", id.c_str());
    return true;
}

bool PluginManager::InstallFromFolder(const fs::path& folderIn, std::string* error) {
    std::error_code ec;
    fs::path folder = fs::absolute(folderIn, ec).lexically_normal();
    if (!fs::is_directory(folder, ec)) {
        if (error) *error = "所选路径不是文件夹";
        return false;
    }
    // Locate plugin.json: the folder itself first, then the shallowest one
    // inside (GitHub archives extract to <repo>-<branch>/).
    if (!fs::is_regular_file(folder / L"plugin.json", ec)) {
        fs::path found;
        int bestDepth = 1000;
        fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied,
                                            ec);
        const fs::recursive_directory_iterator end;
        if (!ec) {
            while (it != end) {
                const fs::path p = it->path();
                std::error_code de;
                if (it->is_directory(de) && it.depth() > 0 && p.filename() == L".git") {
                    it.disable_recursion_pending();
                } else if (it->is_regular_file(de) && p.filename() == L"plugin.json") {
                    const int depth = static_cast<int>(std::distance(folder.begin(), p.begin()));
                    if (depth < bestDepth) {
                        bestDepth = depth;
                        found = p.parent_path();
                    }
                }
                it.increment(ec);
                if (ec) break;
            }
        }
        if (found.empty()) {
            if (error) *error = "所选文件夹中没有 plugin.json，不是有效的插件目录";
            return false;
        }
        folder = found;
    }
    json manifest;
    {
        std::ifstream input(folder / L"plugin.json", std::ios::binary);
        if (!input) {
            if (error) *error = "无法读取 plugin.json";
            return false;
        }
        try {
            manifest = json::parse(input);
        } catch (const std::exception& ex) {
            if (error) *error = std::string(Tr("plugin.json 解析失败：")) + ex.what();
            return false;
        }
    }
    if (!manifest.is_object()) {
        if (error) *error = "plugin.json 格式无效";
        return false;
    }
    auto str = [&](const char* key) {
        return manifest.contains(key) && manifest[key].is_string()
                   ? Trim(manifest[key].get<std::string>())
                   : std::string();
    };
    std::string id = str("id");
    if (!ValidPluginId(id)) {
        if (error) *error = "plugin.json 的 id 无效（只能包含字母、数字、点、下划线和连字符）";
        return false;
    }
    std::string entry = str("entry");
    if (entry.empty()) {
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec) &&
                LowerAscii(platform::PathToUtf8(it->path().extension())) == ".dll") {
                entry = platform::PathToUtf8(it->path().filename());
                break;
            }
        }
    }
    if (entry.empty() || !fs::is_regular_file(folder / platform::Utf8ToWide(entry), ec)) {
        if (error) *error = std::string(Tr("插件目录缺少入口 DLL：")) + (entry.empty() ? std::string(Tr("未指定 entry")) : entry);
        return false;
    }
    if (entry.find('/') != std::string::npos || entry.find('\\') != std::string::npos) {
        if (error) *error = "plugin.json 的 entry 必须是插件目录内的文件名";
        return false;
    }

    impl_->UnloadPlugin(id);
    fs::create_directories(impl_->root, ec);
    const fs::path target = impl_->root / platform::Utf8ToWide(id);
    const fs::path staging = impl_->root / platform::Utf8ToWide("." + id + ".installing.tmp");
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (ec) {
        if (error) *error = std::string(Tr("无法创建插件目录：")) + ec.message();
        return false;
    }
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    bool copyOk = true;
    std::string copyError;
    if (ec) {
        copyOk = false;
        copyError = ec.message();
    }
    while (copyOk && it != end) {
        const fs::path src = it->path();
        const fs::path relative = fs::relative(src, folder, ec);
        std::error_code de;
        if (it->is_directory(de)) {
            if (src.filename() == L".git" || src.filename() == L".github") {
                it.disable_recursion_pending();
            } else {
                fs::create_directories(staging / relative, ec);
            }
        } else if (it->is_regular_file(de)) {
            fs::create_directories((staging / relative).parent_path(), ec);
            fs::copy_file(src, staging / relative, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                copyOk = false;
                copyError = ec.message();
                break;
            }
        }
        it.increment(ec);
        if (ec) {
            copyOk = false;
            copyError = ec.message();
        }
    }
    if (!copyOk) {
        fs::remove_all(staging, ec);
        if (error) *error = std::string(Tr("复制插件文件失败：")) + copyError;
        return false;
    }
    fs::remove_all(target, ec);
    fs::rename(staging, target, ec);
    if (ec) {
        fs::remove_all(staging, ec);
        if (error) *error = std::string(Tr("无法写入插件目录：")) + ec.message();
        return false;
    }
    impl_->LoadRegistry();
    const bool thirdParty = !(manifest.contains("thirdParty") &&
                              manifest["thirdParty"].is_boolean() &&
                              !manifest["thirdParty"].get<bool>());
    impl_->registry[id]["enabled"] = !thirdParty;
    impl_->registry[id]["trusted"] = !thirdParty;
    impl_->registry[id]["source"] = "installed";
    impl_->SaveRegistry();
    Rescan();
    std::string loadError;
    if (!thirdParty && !impl_->LoadPlugin(id, &loadError)) {
        // Installed but failed to load: surface the load error in the list.
        LogWarn("Plugin '%s' installed but failed to load: %s", id.c_str(), loadError.c_str());
    }
    LogInfo("Plugin installed: %s", id.c_str());
    return true;
}

bool PluginManager::DownloadRepository(const std::string& specIn, bool useMirror,
                                       fs::path* outExtracted, std::string* error) {
    const auto fail = [&](const std::string& text) {
        if (error) *error = text;
        return false;
    };
    const std::string spec = Trim(specIn);
    if (spec.empty()) return fail("请输入 GitHub 仓库地址（例如 owner/repo）");
    std::string directUrl;
    if (LowerAscii(spec).find("http://") == 0 || LowerAscii(spec).find("https://") == 0) {
        if (LowerAscii(spec).find(".zip") != std::string::npos &&
            LowerAscii(spec).find("github") == std::string::npos &&
            LowerAscii(spec).find("ghproxy") == std::string::npos &&
            LowerAscii(spec).find("ghfast") == std::string::npos) {
            directUrl = spec;
        }
        // Otherwise treat as https://github.com/owner/repo
    }
    std::vector<std::string> urls;
    if (!directUrl.empty()) {
        urls.push_back(directUrl);
    } else {
        std::string repo = spec;
        const std::string lower = LowerAscii(repo);
        if (lower.find("https://") == 0) repo = repo.substr(8);
        else if (lower.find("http://") == 0) repo = repo.substr(7);
        const std::string lower2 = LowerAscii(repo);
        if (lower2.find("github.com/") == 0) repo = repo.substr(11);
        while (!repo.empty() && (repo.back() == '/' || repo.back() == ' ')) repo.pop_back();
        if (repo.size() > 4 && LowerAscii(repo).substr(repo.size() - 4) == ".git") {
            repo.resize(repo.size() - 4);
        }
        std::vector<std::string> parts;
        std::stringstream ss(repo);
        std::string part;
        while (std::getline(ss, part, '/')) {
            if (!part.empty()) parts.push_back(part);
        }
        if (parts.size() < 2) return fail("无法解析仓库地址，请使用 owner/repo 或完整 GitHub 链接");
        auto validPart = [](const std::string& p) {
            for (char c : p) {
                const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
                if (!ok) return false;
            }
            return !p.empty() && p != "." && p != "..";
        };
        if (!validPart(parts[0]) || !validPart(parts[1])) return fail("仓库名称包含无效字符");
        // Optional explicit branch/ref in spec: owner/repo@branch.
        std::string ownerRepo = parts[0] + "/" + parts[1];
        std::string branchOverride;
        const size_t at = parts[1].find('@');
        if (at != std::string::npos) {
            ownerRepo = parts[0] + "/" + parts[1].substr(0, at);
            branchOverride = parts[1].substr(at + 1);
        }
        std::vector<std::string> branches;
        if (!branchOverride.empty()) branches.push_back(branchOverride);
        else {
            branches.push_back("main");
            branches.push_back("master");
        }
        const std::vector<std::string> mirrors = {"https://ghfast.top/",
                                                  "https://gh-proxy.com/"};
        for (const std::string& branch : branches) {
            const std::string base =
                "https://github.com/" + ownerRepo + "/archive/refs/heads/" + branch + ".zip";
            if (useMirror) {
                for (const std::string& mirror : mirrors) urls.push_back(mirror + base);
            }
            urls.push_back(base);
        }
    }

    const fs::path tempRoot =
        fs::temp_directory_path() /
        ("intro_plugin_dl_" +
         std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count()));
    std::error_code ec;
    fs::create_directories(tempRoot, ec);
    if (ec) return fail("无法创建临时目录");
    const fs::path zipPath = tempRoot / L"plugin.zip";
    const fs::path extractDir = tempRoot / L"extracted";
    std::string lastError = "下载失败";
    for (const std::string& url : urls) {
        std::error_code fec;
        fs::remove(zipPath, fec);
        fs::remove_all(extractDir, fec);
        const std::wstring script =
            L"$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; "
            L"[Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; "
            L"Invoke-WebRequest -Uri " + QuoteSingle(platform::Utf8ToWide(url)) + L" -OutFile " +
            QuoteSingle(zipPath.wstring()) +
            L" -UseBasicParsing -TimeoutSec 60; "
            L"Expand-Archive -LiteralPath " + QuoteSingle(zipPath.wstring()) +
            L" -DestinationPath " + QuoteSingle(extractDir.wstring()) + L" -Force";
        std::string output;
        const bool ok = RunPowerShellHidden(script, &output);
        if (!ok || !fs::is_directory(extractDir, fec) ||
            fs::directory_iterator(extractDir, fec) == fs::directory_iterator()) {
            lastError = ok ? std::string(Tr("下载的压缩包为空")) : std::string(Tr("下载或解压失败"));
            if (!output.empty()) {
                std::string trimmed = Trim(output);
                if (trimmed.size() > 160) trimmed.resize(160);
                lastError += std::string(Tr("：")) + trimmed;
            }
            continue;
        }
        if (outExtracted) *outExtracted = extractDir;
        return true;
    }
    fs::remove_all(tempRoot, ec);
    return fail(lastError + Tr("（已尝试国内镜像和直连）；请检查仓库地址或网络"));
}

std::vector<PluginMenuInfo> PluginManager::Menus() const {
    std::vector<PluginMenuInfo> result;
    for (const MenuEntry& menu : impl_->menus) {
        result.push_back({menu.id, menu.label, menu.order, menu.pluginId});
    }
    return result;
}

std::vector<PluginMenuItemInfo> PluginManager::MenuItems() const {
    std::vector<PluginMenuItemInfo> result;
    for (const MenuItemEntry& item : impl_->menuItems) {
        result.push_back(
            {item.menuId, item.id, item.label, item.shortcutId, item.order, item.pluginId});
    }
    return result;
}

bool PluginManager::IsMenuItemHidden(const std::string& menuId, const std::string& itemId) const {
    return impl_->hiddenMenuItems.count({menuId, itemId}) > 0;
}

bool PluginManager::InvokeMenuItem(const std::string& menuId, const std::string& itemId) {
    for (const MenuItemEntry& item : impl_->menuItems) {
        if (item.menuId != menuId || item.id != itemId) continue;
        const IntroCommandCallback callback = item.callback;
        void* userdata = item.userdata;
        json payload;
        payload["menu"] = menuId;
        payload["id"] = itemId;
        impl_->DispatchEvent("command", payload.dump());
        if (callback) callback(userdata);
        return true;
    }
    return false;
}

void PluginManager::InvokePluginShortcut(const std::string& shortcutId) {
    for (const ShortcutEntry& shortcut : impl_->shortcutDefs) {
        if (shortcut.id != shortcutId) continue;
        const IntroCommandCallback callback = shortcut.callback;
        void* userdata = shortcut.userdata;
        json payload;
        payload["id"] = shortcutId;
        impl_->DispatchEvent("shortcut", payload.dump());
        if (callback) callback(userdata);
        return;
    }
}

std::string PluginManager::PluginShortcutDisplay(const std::string& shortcutId) const {
    if (impl_->shortcuts) {
        const std::string display = impl_->shortcuts->DisplayPluginShortcut(shortcutId);
        if (!display.empty()) return display;
    }
    for (const ShortcutEntry& shortcut : impl_->shortcutDefs) {
        if (shortcut.id == shortcutId) return shortcut.defaultBinding;
    }
    return {};
}

std::vector<PluginThemeInfo> PluginManager::Themes() const {
    std::vector<PluginThemeInfo> result;
    std::set<std::string> seen;
    const auto add = [&](const ThemeEntry& theme) {
        if (!seen.insert(theme.id).second) return;
        result.push_back(
            {theme.id, theme.label, theme.baseMode, theme.colorsJson, theme.pluginId});
    };
    for (const ThemeEntry& theme : impl_->themes) add(theme);
    // Installed plugins contribute their cached runtime themes and any themes
    // declared in plugin.json even while the plugin DLL is not loaded.
    for (const PluginInfo& info : impl_->infos) {
        for (const ThemeEntry& theme : impl_->manifestThemes) {
            if (theme.pluginId == info.id) add(theme);
        }
        for (const ThemeEntry& theme : impl_->cachedThemes) {
            if (theme.pluginId == info.id) add(theme);
        }
    }
    for (const ThemeEntry& theme : impl_->manifestThemes) add(theme);
    for (const ThemeEntry& theme : impl_->cachedThemes) add(theme);
    return result;
}

bool PluginManager::BuildPluginTheme(const std::string& themeId, Theme* outTheme) const {
    if (!outTheme) return false;
    const auto apply = [&](const ThemeEntry& entry) {
        const bool dark = entry.baseMode != "light";
        *outTheme = MakeTheme(dark);
        return ApplyThemeColors(outTheme, entry.colorsJson);
    };
    for (const ThemeEntry& entry : impl_->themes) {
        if (entry.id == themeId) return apply(entry);
    }
    for (const ThemeEntry& entry : impl_->manifestThemes) {
        if (entry.id == themeId) return apply(entry);
    }
    for (const ThemeEntry& entry : impl_->cachedThemes) {
        if (entry.id == themeId) return apply(entry);
    }
    return false;
}

std::vector<PluginPanelTypeInfo> PluginManager::PanelTypes() const {
    std::vector<PluginPanelTypeInfo> result;
    for (const PanelTypeEntry& panel : impl_->panelTypes) {
        result.push_back({panel.id, panel.title, panel.pluginId});
    }
    return result;
}

bool PluginManager::HasPanelType(const std::string& typeId) const {
    for (const PanelTypeEntry& panel : impl_->panelTypes) {
        if (panel.id == typeId) return true;
    }
    return false;
}

std::string PluginManager::PanelTypeTitle(const std::string& typeId) const {
    for (const PanelTypeEntry& panel : impl_->panelTypes) {
        if (panel.id == typeId) return panel.title;
    }
    return {};
}

std::vector<PluginObjectCategoryInfo> PluginManager::ObjectCategories() const {
    std::vector<PluginObjectCategoryInfo> result;
    for (const ObjectCategoryEntry& c : impl_->objectCategories) {
        result.push_back({c.id, c.label, c.order, c.pluginId});
    }
    return result;
}

std::vector<PluginObjectTypeInfo> PluginManager::ObjectTypes() const {
    std::vector<PluginObjectTypeInfo> result;
    for (const ObjectTypeEntry& t : impl_->objectTypes) {
        result.push_back({t.id, t.label, t.categoryId, t.templateJson, t.pluginId});
    }
    return result;
}

bool PluginManager::HasObjectType(const std::string& typeId) const {
    for (const ObjectTypeEntry& t : impl_->objectTypes) {
        if (t.id == typeId) return true;
    }
    return false;
}

std::string PluginManager::ObjectTypeTemplate(const std::string& typeId) const {
    for (const ObjectTypeEntry& t : impl_->objectTypes) {
        if (t.id == typeId) return t.templateJson;
    }
    return {};
}

std::string PluginManager::RunHostHook(const std::string& name,
                                      const std::string& payloadJson) const {
    std::string current = payloadJson;
    // Callbacks may register/unregister hooks; iterate over a snapshot of
    // entries that match this hook name.
    std::vector<HostHookEntry> snapshot;
    for (const HostHookEntry& entry : impl_->hostHooks) {
        if (entry.name == name) snapshot.push_back(entry);
    }
    for (const HostHookEntry& entry : snapshot) {
        bool stillRegistered = false;
        for (const HostHookEntry& live : impl_->hostHooks) {
            if (live.owner == entry.owner && live.callback == entry.callback &&
                live.name == entry.name) {
                stillRegistered = true;
                break;
            }
        }
        if (!stillRegistered || !entry.callback) continue;
        std::vector<char> result(INTRO_HOST_HOOK_RESULT_CAPACITY, '\0');
        const int replaced = entry.callback(entry.userdata, name.c_str(), current.c_str(),
                                            result.data(),
                                            static_cast<uint32_t>(result.size() - 1));
        if (replaced && result[0] != '\0') {
            current.assign(result.data());
        }
    }
    return current;
}

bool PluginManager::HasComponentType(const std::string& componentId) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id == componentId) return true;
    }
    return false;
}

std::vector<PluginComponentInfo> PluginManager::ComponentTypes() const {
    std::vector<PluginComponentInfo> result;
    result.reserve(impl_->components.size());
    for (const ComponentEntry& entry : impl_->components) {
        result.push_back({entry.id, entry.label, entry.pluginId});
    }
    return result;
}

const ScriptClassInfo* PluginManager::FindComponentClassInfo(
    const std::string& componentId) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id == componentId) return &entry.info;
    }
    return nullptr;
}

bool PluginManager::UpdatePluginComponent(const std::string& componentId, int objectId,
                                         float dt, const std::string& fieldsJson,
                                         std::string* outFieldsJson) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id != componentId || !entry.update) continue;
        std::vector<char> result(INTRO_HOST_HOOK_RESULT_CAPACITY, '\0');
        const int changed = entry.update(entry.userdata, objectId, componentId.c_str(),
                                         fieldsJson.c_str(), dt, result.data(),
                                         static_cast<uint32_t>(result.size() - 1));
        if (changed && result[0] != '\0') {
            if (outFieldsJson) outFieldsJson->assign(result.data());
            return true;
        }
        return false;
    }
    return false;
}

bool PluginManager::StartPluginComponent(const std::string& componentId, int objectId) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id != componentId || !entry.start) continue;
        entry.start(entry.userdata, objectId, componentId.c_str());
        return true;
    }
    return false;
}

bool PluginManager::FixedUpdatePluginComponent(const std::string& componentId, int objectId,
                                               float dt, const std::string& fieldsJson,
                                               std::string* outFieldsJson) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id != componentId || !entry.fixedUpdate) continue;
        std::vector<char> result(INTRO_HOST_HOOK_RESULT_CAPACITY, '\0');
        const int changed = entry.fixedUpdate(entry.userdata, objectId, componentId.c_str(),
                                              fieldsJson.c_str(), dt, result.data(),
                                              static_cast<uint32_t>(result.size() - 1));
        if (changed && result[0] != '\0') {
            if (outFieldsJson) outFieldsJson->assign(result.data());
            return true;
        }
        return false;
    }
    return false;
}

void PluginManager::DestroyPluginComponent(const std::string& componentId, int objectId,
                                           const std::string& fieldsJson) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id != componentId || !entry.destroyCallback) continue;
        entry.destroyCallback(entry.userdata, objectId, componentId.c_str(), fieldsJson.c_str());
        return;
    }
}

void PluginManager::PhysicsPluginComponent(const std::string& componentId, int objectId,
                                           const std::string& fieldsJson, int event,
                                           int otherObjectId) const {
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id != componentId || !entry.physicsEvent) continue;
        entry.physicsEvent(entry.userdata, objectId, componentId.c_str(), fieldsJson.c_str(),
                           event, otherObjectId);
        return;
    }
}

std::filesystem::path PluginManager::PluginDirectory(const std::string& pluginId) const {
    const PluginInfo* info = impl_->FindInfo(pluginId);
    return info != nullptr ? info->directory : std::filesystem::path{};
}

#ifdef INTRO_SOURCE_DIR
bool PluginManager::RegisterTestComponent(const std::string& componentId,
                                          const std::string& label,
                                          const std::string& fieldsJson) {
    if (!ValidPluginId(componentId) || componentId.size() > 64) return false;
    for (const ComponentEntry& entry : impl_->components) {
        if (entry.id == componentId) return false;
    }
    ComponentEntry entry;
    entry.id = componentId;
    entry.label = label.empty() ? componentId : label;
    entry.pluginId = "intro.self_test";
    entry.info.name = componentId;
    entry.info.sourcePath = "@plugin/" + componentId;
    if (!ParseComponentFieldsJson(fieldsJson.c_str(), &entry.info)) return false;
    entry.owner = nullptr; // test-owned: never unloaded with a DLL runtime
    impl_->components.push_back(std::move(entry));
    return true;
}

bool PluginManager::UnregisterTestComponent(const std::string& componentId) {
    const size_t before = impl_->components.size();
    impl_->components.erase(
        std::remove_if(impl_->components.begin(), impl_->components.end(),
                       [&](const ComponentEntry& entry) {
                           return entry.owner == nullptr && entry.id == componentId;
                       }),
        impl_->components.end());
    return impl_->components.size() != before;
}
#endif

void PluginManager::SetPanelInput(const UiInput& input) { impl_->panelInput = input; }

void PluginManager::RenderPluginPanels(const PluginVulkanFrameContext& context) {
    if (!impl_->workspace) return;
    const std::vector<PluginPanelSurface> surfaces = impl_->workspace->PluginPanelSurfaces();
    for (const PluginPanelSurface& surface : surfaces) {
        IntroPanelDrawCallback callback = nullptr;
        void* userdata = nullptr;
        std::string typeId;
        for (const PanelTypeEntry& panel : impl_->panelTypes) {
            if (panel.id == surface.typeId) {
                callback = panel.draw;
                userdata = panel.userdata;
                typeId = panel.id;
                break;
            }
        }
        if (!callback || surface.width <= 0.0f || surface.height <= 0.0f) continue;
        IntroPanelFrame frame{};
        frame.struct_size = sizeof(frame);
        frame.panel_id = surface.panelId;
        frame.type_id = typeId.c_str();
        frame.instance = context.instance;
        frame.physical_device = context.physicalDevice;
        frame.device = context.device;
        frame.graphics_queue = context.graphicsQueue;
        frame.graphics_queue_family = context.graphicsFamily;
        frame.command_buffer = context.commandBuffer;
        frame.render_pass = context.renderPass;
        frame.framebuffer = context.framebuffer;
        frame.framebuffer_width = context.framebufferWidth;
        frame.framebuffer_height = context.framebufferHeight;
        frame.format = context.format;
        frame.sample_count = context.sampleCount;
        frame.frame_index = context.frameIndex;
        frame.x = static_cast<int32_t>(std::lround(surface.x));
        frame.y = static_cast<int32_t>(std::lround(surface.y));
        frame.width = static_cast<uint32_t>(std::max(0.0f, surface.width));
        frame.height = static_cast<uint32_t>(std::max(0.0f, surface.height));
        frame.scale = context.scale;
        frame.time = context.time;
        frame.dt = context.dt;
        frame.dark = context.dark ? 1u : 0u;
        frame.focused = surface.active ? 1u : 0u;
        const UiInput& input = impl_->panelInput;
        const float invScale = context.scale > 0.0f ? 1.0f / context.scale : 1.0f;
        frame.mouse_x = (input.mouseX - surface.x) * invScale;
        frame.mouse_y = (input.mouseY - surface.y) * invScale;
        frame.buttons = (input.mouseDown ? 1u : 0u) | (input.mouseDownRight ? 2u : 0u) |
                        (input.mouseDownMiddle ? 4u : 0u);
        frame.buttons_pressed = (input.mousePressed ? 1u : 0u) |
                                (input.mousePressedRight ? 2u : 0u) |
                                (input.mousePressedMiddle ? 4u : 0u);
        frame.buttons_released = (input.mouseReleased ? 1u : 0u) |
                                 (input.mouseReleasedRight ? 2u : 0u) |
                                 (input.mouseReleasedMiddle ? 4u : 0u);
        frame.wheel_y = input.scrollY;
        frame.keys_pressed = input.keys.empty() ? nullptr : input.keys.data();
        frame.keys_pressed_count = static_cast<uint32_t>(input.keys.size());
        frame.keys_held = input.keysHeld.empty() ? nullptr : input.keysHeld.data();
        frame.keys_held_count = static_cast<uint32_t>(input.keysHeld.size());
        frame.chars = input.chars.empty() ? nullptr : input.chars.data();
        frame.chars_count = static_cast<uint32_t>(input.chars.size());
        callback(userdata, &frame);
    }
}

void PluginManager::BindEditor(EditorWorkspace* workspace,
                               std::function<void(const std::string&)> themeSetter, void* hwnd) {
    impl_->workspace = workspace;
    impl_->shortcuts = workspace ? &workspace->ShortcutStore() : nullptr;
    impl_->themeSetter = std::move(themeSetter);
    impl_->hwnd = hwnd;
    impl_->bound = workspace != nullptr;
    impl_->lastScenePanel = -2;
    impl_->lastScenePath.clear();
    impl_->lastActiveObject = -2;
    impl_->lastActivePanel = -2;
    impl_->lastDirty.clear();
    if (workspace) {
        if (impl_->shortcuts) {
            for (const ShortcutEntry& shortcut : impl_->shortcutDefs) {
                impl_->shortcuts->RegisterPluginShortcut(shortcut.id, shortcut.label,
                                                         shortcut.category,
                                                         shortcut.defaultBinding);
            }
        }
        Rescan();
        json payload;
        payload["project_root"] = platform::PathToUtf8(workspace->Root());
        impl_->DispatchEvent("project_opened", payload.dump());
    }
}

void PluginManager::UnbindEditor() {
    if (impl_->bound) {
        impl_->DispatchEvent("editor_closed", "{}");
    }
    impl_->workspace = nullptr;
    impl_->shortcuts = nullptr;
    impl_->themeSetter = nullptr;
    impl_->hwnd = nullptr;
    impl_->panelInput = UiInput{};
    impl_->bound = false;
}

EditorWorkspace* PluginManager::BoundWorkspace() const { return impl_->workspace; }

void PluginManager::Tick(double time, float dt) {
    if (!impl_->bound || !impl_->workspace) return;
    {
        json payload;
        payload["dt"] = dt;
        payload["time"] = time;
        impl_->DispatchEvent("update", payload.dump());
    }
    EditorWorkspace* ws = impl_->workspace;
    if (!ws) return;
    ws->UpdatePluginComponents(dt);
    const int activePanel = ws->ActivePanelId();
    if (activePanel != impl_->lastActivePanel) {
        impl_->lastActivePanel = activePanel;
        std::string panelType;
        for (int i = 0; i < ws->PanelCount(); ++i) {
            if (ws->PanelIdAt(i) == activePanel) {
                panelType = PanelTypePluginName(ws->PanelTypeAt(i));
                break;
            }
        }
        json payload;
        payload["panel"] = activePanel;
        payload["type"] = panelType;
        impl_->DispatchEvent("panel_changed", payload.dump());
    }
    const int panelId = ws->ActiveScenePanelId();
    if (panelId != impl_->lastScenePanel) {
        impl_->lastScenePanel = panelId;
        std::string path = panelId >= 0 ? platform::PathToUtf8(ws->ScenePath(panelId)) : "";
        if (path != impl_->lastScenePath) {
            impl_->lastScenePath = path;
            json payload;
            payload["panel"] = panelId;
            payload["path"] = path;
            impl_->DispatchEvent("scene_switched", payload.dump());
        }
        impl_->lastActiveObject = -2;
    }
    if (panelId >= 0) {
        const int activeObject = ws->ActiveObjectId(panelId);
        if (activeObject != impl_->lastActiveObject) {
            impl_->lastActiveObject = activeObject;
            json payload;
            payload["panel"] = panelId;
            payload["object"] = activeObject;
            impl_->DispatchEvent("selection_changed", payload.dump());
        }
        const bool dirty = ws->SceneDirty(panelId);
        auto it = impl_->lastDirty.find(panelId);
        if (it != impl_->lastDirty.end() && it->second && !dirty) {
            json payload;
            payload["panel"] = panelId;
            payload["path"] = platform::PathToUtf8(ws->ScenePath(panelId));
            impl_->DispatchEvent("scene_saved", payload.dump());
        }
        impl_->lastDirty[panelId] = dirty;
    }
    (void)time;
}

void PluginManager::NotifyThemeChanged(const std::string& mode, bool dark) {
    if (!impl_->bound) return;
    json payload;
    payload["mode"] = mode;
    payload["dark"] = dark;
    impl_->DispatchEvent("theme_changed", payload.dump());
}

void PluginManager::DispatchPanelEvent(const std::string& event, const std::string& payload) {
    if (!impl_->bound) return;
    impl_->DispatchEvent(event, payload);
}

} // namespace intro
