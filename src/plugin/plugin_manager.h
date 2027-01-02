#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "core/ui_types.h"
#include "render/theme.h"

namespace intro {

class DrawList;
class EditorWorkspace;
class FontAtlas;
struct Theme;
struct ScriptClassInfo;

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
    // True unless the manifest explicitly says "thirdParty": false. Third-party
    // plugins stay disabled until the user trusts them.
    bool thirdParty = true;
    bool trusted = false;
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

// A top-level menu or item contributed by a loaded plugin.
struct PluginMenuInfo {
    std::string id;
    std::string label;
    int order = 0;
    std::string pluginId;
};

struct PluginMenuItemInfo {
    std::string menuId;
    std::string id;
    std::string label;
    std::string shortcutId;
    int order = 0;
    std::string pluginId;
};

struct PluginThemeInfo {
    std::string id;
    std::string label;
    std::string baseMode;   // "dark" | "light"
    std::string colorsJson;
    std::string pluginId;
};

struct PluginPanelTypeInfo {
    std::string id;
    std::string title;
    std::string pluginId;
};

struct PluginObjectCategoryInfo {
    std::string id;
    std::string label;
    int order = 0;
    std::string pluginId;
};

struct PluginObjectTypeInfo {
    std::string id;
    std::string label;
    std::string categoryId;
    std::string templateJson;
    std::string pluginId;
};

struct PluginComponentInfo {
    std::string id;
    std::string label;
    std::string pluginId;
};

// Vulkan state handed to plugin panel draw callbacks for one editor frame.
// Handles are stored as uint64_t so this header stays free of <vulkan/vulkan.h>.
struct PluginVulkanFrameContext {
    uint64_t instance = 0;
    uint64_t physicalDevice = 0;
    uint64_t device = 0;
    uint64_t graphicsQueue = 0;
    uint32_t graphicsFamily = 0;
    uint64_t commandBuffer = 0;
    uint64_t renderPass = 0;
    uint64_t framebuffer = 0;
    uint32_t framebufferWidth = 0;
    uint32_t framebufferHeight = 0;
    uint32_t format = 0;
    uint32_t sampleCount = 1;
    uint32_t frameIndex = 0;
    float scale = 1.0f;
    float time = 0.0f;
    float dt = 0.0f;
    bool dark = true;
};

// One plugin-owned dockable panel surface for drawing.
struct PluginPanelSurface {
    int panelId = 0;
    std::string typeId;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    bool active = false;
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
    // Player runtime: empty root uses the normal installed plugin store
    // (editor-launched `--run`), a non-empty root loads every plugin bundled
    // in a packaged game from that folder without checking the user registry.
    void InitializeRuntime(const std::filesystem::path& bundledPluginsRoot = {});
    void Shutdown();

    const std::filesystem::path& PluginsRoot() const;
    const std::filesystem::path& RegistryPath() const;

    // Reads the installed plugin list from disk (cheap; cached scan).
    void Rescan();
    std::vector<PluginInfo> List() const;

    // Enable / disable an installed plugin. Disabling unloads its DLL.
    bool SetEnabled(const std::string& id, bool enabled, std::string* error = nullptr);
    // Marks a third-party plugin as trusted (and enables it) or revokes trust
    // (which disables it). Third-party plugins never load before being trusted.
    bool SetTrusted(const std::string& id, bool trusted, std::string* error = nullptr);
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

    // ---- v3 menus ----
    std::vector<PluginMenuInfo> Menus() const;
    std::vector<PluginMenuItemInfo> MenuItems() const;
    bool IsMenuItemHidden(const std::string& menuId, const std::string& itemId) const;
    bool InvokeMenuItem(const std::string& menuId, const std::string& itemId);

    // ---- v3 shortcuts ----
    void InvokePluginShortcut(const std::string& shortcutId);
    std::string PluginShortcutDisplay(const std::string& shortcutId) const;

    // ---- v3 themes ----
    // All installed plugin themes: active registrations first, then runtime
    // themes cached from earlier loads and declarative manifest themes, so
    // disabled / unloaded plugins still appear in the appearance panel.
    std::vector<PluginThemeInfo> Themes() const;
    // Builds a complete Theme from a plugin theme definition (active, cached
    // or declared in plugin.json). Returns false for an unknown id.
    bool BuildPluginTheme(const std::string& themeId, Theme* outTheme) const;

    // ---- v3 panels ----
    std::vector<PluginPanelTypeInfo> PanelTypes() const;
    bool HasPanelType(const std::string& typeId) const;
    std::string PanelTypeTitle(const std::string& typeId) const;
    void SetPanelInput(const UiInput& input);
    void RenderPluginPanels(const PluginVulkanFrameContext& context);

    // ---- v3 object types / categories ----
    std::vector<PluginObjectCategoryInfo> ObjectCategories() const;
    std::vector<PluginObjectTypeInfo> ObjectTypes() const;
    bool HasObjectType(const std::string& typeId) const;
    std::string ObjectTypeTemplate(const std::string& typeId) const;

    // ---- v3 host interception hooks ----
    // Runs the registered hooks for `name` in priority order, chaining their
    // JSON replacements, and returns the final payload.
    std::string RunHostHook(const std::string& name, const std::string& payloadJson) const;

    // ---- v3 plugin components ----
    bool HasComponentType(const std::string& componentId) const;
    // All component definitions in registration order (used by the inspector's
    // 添加组件 picker in addition to the built-in component types).
    std::vector<PluginComponentInfo> ComponentTypes() const;
    // Field definitions of a registered plugin component (for the inspector's
    // script-component field rendering). Returns nullptr when unregistered.
    const ScriptClassInfo* FindComponentClassInfo(const std::string& componentId) const;
    // Runs the component's update callback; on a JSON-object result returns
    // true and stores the replacement fields in outFieldsJson.
    bool UpdatePluginComponent(const std::string& componentId, int objectId, float dt,
                               const std::string& fieldsJson,
                               std::string* outFieldsJson) const;
    // Script-like lifecycle callbacks registered with register_component_ex.
    bool StartPluginComponent(const std::string& componentId, int objectId) const;
    bool FixedUpdatePluginComponent(const std::string& componentId, int objectId, float dt,
                                    const std::string& fieldsJson,
                                    std::string* outFieldsJson) const;
    void DestroyPluginComponent(const std::string& componentId, int objectId,
                                const std::string& fieldsJson) const;
    void PhysicsPluginComponent(const std::string& componentId, int objectId,
                                const std::string& fieldsJson, int event,
                                int otherObjectId) const;
    // Installed directory of the plugin (empty when unknown / not installed).
    std::filesystem::path PluginDirectory(const std::string& pluginId) const;
#ifdef INTRO_SOURCE_DIR
    // In-process registration used by the built-in self-test to cover the
    // inspector's component picker without installing a DLL into the user's
    // real plugin directory. Entries are not owned by a plugin runtime.
    bool RegisterTestComponent(const std::string& componentId, const std::string& label,
                               const std::string& fieldsJson);
    bool UnregisterTestComponent(const std::string& componentId);
#endif

    // Editor binding: called by EditorWindow. While bound, plugin hooks receive
    // editor events, plugin panels draw inside the editor's Vulkan frame and
    // plugin shortcuts are synced into the editor's ShortcutManager.
    void BindEditor(EditorWorkspace* workspace, std::function<void(const std::string&)> themeSetter,
                    void* hwnd);
    void UnbindEditor();
    EditorWorkspace* BoundWorkspace() const;

    // Per-frame pump from the editor loop: dispatches "update" and detects
    // selection / scene / save changes for hooks.
    void Tick(double time, float dt);
    // Emits the "theme_changed" hook (called by the editor on theme switches).
    void NotifyThemeChanged(const std::string& mode, bool dark = true);
    // Emits a panel lifecycle event to plugin subscribers (for example
    // "plugin_panel_opened" / "plugin_panel_closed").
    void DispatchPanelEvent(const std::string& event, const std::string& payload);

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
