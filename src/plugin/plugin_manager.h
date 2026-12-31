#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace intro {

class DrawList;
class EditorWorkspace;
class FontAtlas;
struct Theme;

// One option of a "select" plugin setting declared in plugin.json.
struct PluginSettingOption {
    std::string value;
    std::string label;
};

// One setting declared in plugin.json's "settings" array. The host renders
// these controls in 个性设置 -> 插件 and persists their string values through
// the plugin's data.json (the same store as config_get / config_set).
struct PluginSettingDef {
    std::string key;
    std::string type;  // "toggle" | "select" | "text" | "number"
    std::string label;
    std::string defaultValue;
    bool hasMin = false;
    bool hasMax = false;
    bool hasStep = false;
    double minValue = 0.0;
    double maxValue = 0.0;
    double step = 1.0;
    std::vector<PluginSettingOption> options;
};

// One installed plugin as shown in 个性设置 -> 插件.
struct PluginInfo {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string entry;
    std::filesystem::path directory;
    bool enabled = false;
    bool loaded = false;
    std::string error; // load / manifest error, empty when healthy
    std::vector<PluginSettingDef> settings;
};

// A command registered by a plugin; listed in the editor's 插件 menu.
struct PluginCommandInfo {
    std::string id;
    std::string label;
    std::string category;
    std::string pluginId;
};

// Process-wide plugin host. Plugins are native C++ DLLs installed under
// %LOCALAPPDATA%/IntroEngine/plugins/<id>/ with a plugin.json manifest.
// The public C ABI they compile against is src/plugin/intro_plugin_api.h.
class PluginManager {
public:
    static PluginManager& Instance();

    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;

    // Application lifetime: scans installed plugins and loads enabled ones.
    void Initialize();
    void Shutdown();

    const std::filesystem::path& PluginsRoot() const;
    const std::filesystem::path& RegistryPath() const;

    // Reads the installed plugin list from disk (cheap; cached scan).
    void Rescan();
    std::vector<PluginInfo> List() const;

    // Enable / disable an installed plugin. Disabling unloads its DLL.
    bool SetEnabled(const std::string& id, bool enabled, std::string* error = nullptr);
    // Unloads and removes the plugin directory.
    bool Uninstall(const std::string& id, std::string* error = nullptr);
    // Installs a plugin from a local folder that contains plugin.json and the
    // entry DLL (or a folder that contains exactly one such sub-folder).
    bool InstallFromFolder(const std::filesystem::path& folder, std::string* error = nullptr);

    // Downloads and extracts a GitHub repository archive into a fresh temp
    // folder. `spec` accepts "owner/repo", "https://github.com/owner/repo" or a
    // full archive URL. Safe to call from a worker thread (does not touch
    // manager state). `useMirror` routes the download through a domestic
    // GitHub mirror. On success `*outExtracted` is the extracted folder.
    static bool DownloadRepository(const std::string& spec, bool useMirror,
                                   std::filesystem::path* outExtracted,
                                   std::string* error);

    std::vector<PluginCommandInfo> Commands() const;
    void ExecuteCommand(const std::string& commandId);

    // Editor binding: called by EditorWindow. While bound, plugin hooks receive
    // editor events and overlays draw into the editor frame.
    void BindEditor(EditorWorkspace* workspace, std::function<void(const std::string&)> themeSetter,
                    void* hwnd);
    void UnbindEditor();
    EditorWorkspace* BoundWorkspace() const;

    // Per-frame pump from the editor loop: dispatches "update" and detects
    // selection / scene / save changes for hooks.
    void Tick(double time, float dt);
    // Emits the "theme_changed" hook (called by the editor on theme switches).
    void NotifyThemeChanged(const std::string& mode);
    // Draws every registered overlay on top of the editor frame.
    void DrawOverlays(DrawList& drawList, FontAtlas& fonts, float width, float height,
                      float scale, const Theme& theme, bool dark);

    // Settings page support: read / write a plugin's persistent key-value
    // config even while the plugin is disabled. SetConfigValue emits the
    // "config_changed" hook when the plugin is loaded.
    std::string GetConfigValue(const std::string& id, const std::string& key,
                               const std::string& fallback = {}) const;
    bool SetConfigValue(const std::string& id, const std::string& key, const std::string& value,
                        std::string* error = nullptr);

    static std::string EngineVersion();
    std::filesystem::path PluginDataRoot() const;

    // Internal: host-API callbacks in plugin_manager.cpp use this to reach the
    // private implementation. Not part of the public plugin host interface.
    struct Impl;
    Impl* ImplAccess() { return impl_; }

private:
    PluginManager();
    ~PluginManager();

    Impl* impl_ = nullptr;
};

inline PluginManager& Plugins() { return PluginManager::Instance(); }

} // namespace intro
