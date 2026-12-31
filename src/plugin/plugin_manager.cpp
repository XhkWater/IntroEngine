#include "plugin/plugin_manager.h"

#include "plugin/intro_plugin_api.h"

#include "core/common.h"
#include "core/log.h"
#include "core/platform.h"
#include "editor/workspace/editor_workspace.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/theme.h"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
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

struct OverlayEntry {
    int id = 0;
    Runtime* owner = nullptr;
    IntroOverlayCallback callback = nullptr;
    void* userdata = nullptr;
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

// ---- Canvas implementation ----
struct CanvasCtx {
    DrawList* drawList = nullptr;
    FontAtlas* fonts = nullptr;
    float scale = 1.0f;
};

void CanvasDrawRect(void* ctx, float x, float y, float w, float h, uint32_t rgba, float radius) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->drawList || w <= 0.0f || h <= 0.0f) return;
    const Rect rect{x, y, w, h};
    if (radius > 0.5f) {
        c->drawList->AddRoundedRect(rect, radius, RgbaToColor(rgba));
    } else {
        c->drawList->AddRect(rect, RgbaToColor(rgba));
    }
}

void CanvasDrawRectOutline(void* ctx, float x, float y, float w, float h, uint32_t rgba,
                           float thickness, float radius) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->drawList || w <= 0.0f || h <= 0.0f) return;
    c->drawList->AddRoundedRectOutline({x, y, w, h}, radius, std::max(1.0f, thickness),
                                       RgbaToColor(rgba));
}

void CanvasDrawText(void* ctx, float x, float y, const char* utf8, float size, uint32_t rgba,
                    int bold) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->drawList || !c->fonts || !utf8) return;
    const int face = bold ? 1 : 0;
    const int px = std::clamp(static_cast<int>(size + 0.5f), 6, 96);
    c->drawList->AddText(*c->fonts, x, y + c->fonts->Ascent(face, px), utf8, face, px,
                         RgbaToColor(rgba));
}

void CanvasDrawLine(void* ctx, float x1, float y1, float x2, float y2, uint32_t rgba,
                    float thickness) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->drawList) return;
    c->drawList->AddLine({x1, y1}, {x2, y2}, std::max(1.0f, thickness), RgbaToColor(rgba));
}

void CanvasDrawCircle(void* ctx, float cx, float cy, float radius, uint32_t rgba) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->drawList || radius <= 0.0f) return;
    c->drawList->AddCircle({cx, cy}, radius, RgbaToColor(rgba), 32);
}

float CanvasMeasureText(void* ctx, const char* utf8, float size, int bold) {
    auto* c = static_cast<CanvasCtx*>(ctx);
    if (!c || !c->fonts || !utf8) return 0.0f;
    const int face = bold ? 1 : 0;
    const int px = std::clamp(static_cast<int>(size + 0.5f), 6, 96);
    return c->fonts->Measure(utf8, face, px);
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
    std::vector<OverlayEntry> overlays;
    int nextSubscriptionId = 1;

    EditorWorkspace* workspace = nullptr;
    std::function<void(const std::string&)> themeSetter;
    void* hwnd = nullptr;

    // Polled editor state for hook events.
    int lastScenePanel = -2;
    std::string lastScenePath;
    int lastActiveObject = -2;
    std::map<int, bool> lastDirty;
    bool bound = false;

    IntroHostApi api{};

    void LoadRegistry();
    void SaveRegistry();
    PluginInfo* FindInfo(const std::string& id);
    const PluginInfo* FindInfo(const std::string& id) const;
    bool LoadPlugin(const std::string& id, std::string* error);
    void UnloadPlugin(const std::string& id);
    void RemoveRuntimeBindings(Runtime* runtime);
    void DispatchEvent(const std::string& event, const std::string& payload);
    void SaveConfig(Runtime* runtime);
    fs::path DataDirFor(const std::string& id) const;
};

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
    overlays.erase(std::remove_if(overlays.begin(), overlays.end(),
                                  [&](const OverlayEntry& o) { return o.owner == runtime; }),
                   overlays.end());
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
    info->error.clear();
    const fs::path dllPath = info->directory / platform::Utf8ToWide(info->entry);
    std::error_code ec;
    if (info->entry.empty() || !fs::is_regular_file(dllPath, ec)) {
        info->error = "找不到插件 DLL：" + platform::PathToUtf8(dllPath);
        if (error) *error = info->error;
        return false;
    }
    HMODULE module = LoadLibraryW(dllPath.c_str());
    if (!module) {
        info->error = "无法加载插件 DLL（错误码 " + std::to_string(GetLastError()) + "）";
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
        info->error = "插件 API 版本不兼容（需要 API " + std::to_string(INTRO_PLUGIN_API_VERSION) +
                      "）";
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

    int loadedOk = 1;
    if (desc->on_load) {
        loadedOk = desc->on_load(&api);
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

int HostRegisterCommand(IntroHost* host, const char* id, const char* label, const char* category,
                        IntroCommandCallback callback, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !id || !label || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    // Replace an existing command with the same id (re-register after reload).
    impl.commands.erase(
        std::remove_if(impl.commands.begin(), impl.commands.end(),
                       [&](const CommandEntry& c) { return c.id == id; }),
        impl.commands.end());
    CommandEntry entry;
    entry.id = id;
    entry.label = label;
    entry.category = category ? category : "";
    entry.pluginId = r->id;
    entry.owner = r;
    entry.callback = callback;
    entry.userdata = userdata;
    impl.commands.push_back(std::move(entry));
    return 1;
}

int HostUnregisterCommand(IntroHost* host, const char* id) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !id) return 0;
    auto& commands = PluginManager::Instance().ImplAccess()->commands;
    const size_t before = commands.size();
    commands.erase(std::remove_if(commands.begin(), commands.end(),
                                  [&](const CommandEntry& c) {
                                      return c.owner == r && c.id == id;
                                  }),
                   commands.end());
    return commands.size() != before ? 1 : 0;
}

int HostInvokeCommand(IntroHost*, const char* id) {
    if (!id) return 0;
    PluginManager::Instance().ExecuteCommand(id);
    return 1;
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

int HostRegisterOverlay(IntroHost* host, IntroOverlayCallback callback, void* userdata) {
    Runtime* r = RuntimeFromHost(host);
    if (!r || !callback) return 0;
    auto& impl = *PluginManager::Instance().ImplAccess();
    OverlayEntry entry;
    entry.id = impl.nextSubscriptionId++;
    entry.owner = r;
    entry.callback = callback;
    entry.userdata = userdata;
    impl.overlays.push_back(entry);
    return entry.id;
}

int HostUnregisterOverlay(IntroHost* host, int subscription) {
    Runtime* r = RuntimeFromHost(host);
    if (!r) return 0;
    auto& overlays = PluginManager::Instance().ImplAccess()->overlays;
    const size_t before = overlays.size();
    overlays.erase(std::remove_if(overlays.begin(), overlays.end(),
                                  [&](const OverlayEntry& o) {
                                      return o.owner == r && o.id == subscription;
                                  }),
                   overlays.end());
    return overlays.size() != before ? 1 : 0;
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

int HostWorkspaceCommand(IntroHost*, const char* command, const char* arg) {
    if (!command) return 0;
    const std::string cmd = command;
    const std::string value = arg ? arg : "";
    if (cmd == "set_theme") {
        auto& impl = *PluginManager::Instance().ImplAccess();
        if (!impl.themeSetter) return 0;
        if (value != "system" && value != "light" && value != "dark") return 0;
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
        PanelType type = PanelType::SceneEditor;
        if (value == "explorer") type = PanelType::FileExplorer;
        else if (value == "code") type = PanelType::CodeEditor;
        else if (value == "scene") type = PanelType::SceneEditor;
        else if (value == "material") type = PanelType::MaterialGraph;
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
    (void)LoadThemePreference(ThemePreferencePath(), mode);
    const bool dark = ResolveDarkTheme(mode, platform::SystemUsesDarkTheme());
    const Theme theme = MakeTheme(dark);
    json doc;
    doc["mode"] = ThemeModeStorageName(mode);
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
    PluginManager::Instance().ImplAccess()->SaveConfig(r);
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
    api.register_command = &HostRegisterCommand;
    api.unregister_command = &HostUnregisterCommand;
    api.invoke_command = &HostInvokeCommand;
    api.subscribe = &HostSubscribe;
    api.unsubscribe = &HostUnsubscribe;
    api.register_overlay = &HostRegisterOverlay;
    api.unregister_overlay = &HostUnregisterOverlay;
    api.scene_get_json = &HostSceneGetJson;
    api.scene_set_json = &HostSceneSetJson;
    api.scene_open = &HostSceneOpen;
    api.scene_save = &HostSceneSave;
    api.scene_add_object = &HostSceneAddObject;
    api.scene_delete_object = &HostSceneDeleteObject;
    api.selection_get_json = &HostSelectionGetJson;
    api.workspace_command = &HostWorkspaceCommand;
    api.notify = &HostNotify;
    api.theme_get_json = &HostThemeGetJson;
    api.config_get = &HostConfigGet;
    api.config_set = &HostConfigSet;
    api.clipboard_get = &HostClipboardGet;
    api.clipboard_set = &HostClipboardSet;
    api.free_string = &HostFreeString;
    return api;
}

} // namespace

// ---------------------------------------------------------------------------
// PluginManager public interface
// ---------------------------------------------------------------------------

PluginManager::PluginManager() : impl_(new Impl()) {
    impl_->root = platform::AppDataDir() / L"plugins";
    impl_->registryPath = platform::AppDataDir() / L"plugins.json";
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

void PluginManager::Shutdown() {
    if (!impl_) return;
    std::vector<std::string> ids;
    for (const auto& [id, runtime] : impl_->runtimes) ids.push_back(id);
    for (const std::string& id : ids) impl_->UnloadPlugin(id);
    impl_->workspace = nullptr;
    impl_->bound = false;
}

void PluginManager::Rescan() {
    std::vector<PluginInfo> infos;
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
                        if (info.name.empty()) info.name = info.id;
                        manifestOk = true;
                    }
                } catch (const std::exception& ex) {
                    info.error = std::string("plugin.json 解析失败：") + ex.what();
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
                auto reg = impl_->registry.find(info.id);
                info.enabled = reg == impl_->registry.end()
                                   ? true
                                   : (reg->second.is_object() && reg->second.contains("enabled") &&
                                      reg->second["enabled"].is_boolean()
                                          ? reg->second["enabled"].get<bool>()
                                          : true);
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
}

std::vector<PluginInfo> PluginManager::List() const { return impl_->infos; }

bool PluginManager::SetEnabled(const std::string& id, bool enabled, std::string* error) {
    PluginInfo* info = impl_->FindInfo(id);
    if (!info) {
        if (error) *error = "插件不存在";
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
        if (error) *error = "无法删除插件文件夹：" + ec.message();
        return false;
    }
    impl_->registry.erase(id);
    impl_->SaveRegistry();
    Rescan();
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
            if (error) *error = std::string("plugin.json 解析失败：") + ex.what();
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
        if (error) *error = "插件目录缺少入口 DLL：" + (entry.empty() ? "未指定 entry" : entry);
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
        if (error) *error = "无法创建插件目录：" + ec.message();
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
        if (error) *error = "复制插件文件失败：" + copyError;
        return false;
    }
    fs::remove_all(target, ec);
    fs::rename(staging, target, ec);
    if (ec) {
        fs::remove_all(staging, ec);
        if (error) *error = "无法写入插件目录：" + ec.message();
        return false;
    }
    impl_->LoadRegistry();
    impl_->registry[id]["enabled"] = true;
    impl_->registry[id]["source"] = "installed";
    impl_->SaveRegistry();
    Rescan();
    std::string loadError;
    if (!impl_->LoadPlugin(id, &loadError)) {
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
            lastError = ok ? "下载的压缩包为空" : "下载或解压失败";
            if (!output.empty()) {
                std::string trimmed = Trim(output);
                if (trimmed.size() > 160) trimmed.resize(160);
                lastError += "：" + trimmed;
            }
            continue;
        }
        if (outExtracted) *outExtracted = extractDir;
        return true;
    }
    fs::remove_all(tempRoot, ec);
    return fail(lastError + "（已尝试国内镜像和直连）；请检查仓库地址或网络");
}

std::vector<PluginCommandInfo> PluginManager::Commands() const {
    std::vector<PluginCommandInfo> result;
    for (const CommandEntry& command : impl_->commands) {
        PluginCommandInfo info;
        info.id = command.id;
        info.label = command.label;
        info.category = command.category;
        info.pluginId = command.pluginId;
        result.push_back(std::move(info));
    }
    return result;
}

void PluginManager::ExecuteCommand(const std::string& commandId) {
    CommandEntry found;
    bool exists = false;
    for (const CommandEntry& command : impl_->commands) {
        if (command.id == commandId) {
            found = command;
            exists = true;
            break;
        }
    }
    if (!exists) return;
    impl_->DispatchEvent("command", "{\"id\":" + json(commandId).dump() + "}");
    if (found.callback) found.callback(found.userdata);
}

void PluginManager::BindEditor(EditorWorkspace* workspace,
                               std::function<void(const std::string&)> themeSetter, void* hwnd) {
    impl_->workspace = workspace;
    impl_->themeSetter = std::move(themeSetter);
    impl_->hwnd = hwnd;
    impl_->bound = workspace != nullptr;
    impl_->lastScenePanel = -2;
    impl_->lastScenePath.clear();
    impl_->lastActiveObject = -2;
    impl_->lastDirty.clear();
    if (workspace) {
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
    impl_->themeSetter = nullptr;
    impl_->hwnd = nullptr;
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

void PluginManager::NotifyThemeChanged(const std::string& mode) {
    if (!impl_->bound) return;
    json payload;
    payload["mode"] = mode;
    impl_->DispatchEvent("theme_changed", payload.dump());
}

void PluginManager::DrawOverlays(DrawList& drawList, FontAtlas& fonts, float width, float height,
                                 float scale, const Theme& theme, bool dark) {
    if (impl_->overlays.empty() || !impl_->bound) return;
    CanvasCtx ctx;
    ctx.drawList = &drawList;
    ctx.fonts = &fonts;
    ctx.scale = scale;
    IntroCanvas canvas{};
    canvas.ctx = &ctx;
    canvas.width = static_cast<uint32_t>(std::max(0.0f, width));
    canvas.height = static_cast<uint32_t>(std::max(0.0f, height));
    canvas.scale = scale;
    canvas.dark = dark ? 1 : 0;
    canvas.draw_rect = &CanvasDrawRect;
    canvas.draw_rect_outline = &CanvasDrawRectOutline;
    canvas.draw_text = &CanvasDrawText;
    canvas.draw_line = &CanvasDrawLine;
    canvas.draw_circle = &CanvasDrawCircle;
    canvas.measure_text = &CanvasMeasureText;

    std::vector<std::pair<IntroOverlayCallback, void*>> targets;
    for (const OverlayEntry& overlay : impl_->overlays) {
        targets.push_back({overlay.callback, overlay.userdata});
    }
    for (auto& [cb, userdata] : targets) {
        if (cb) cb(userdata, &canvas);
    }
}

} // namespace intro
