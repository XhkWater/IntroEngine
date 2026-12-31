// Intro Engine plugin API v3 showcase.
//
// Demonstrates menus, shortcuts, themes, dockable Vulkan panels, plugin object
// types/categories, event subscriptions and the retained scene/project APIs.
// Build (x64 Native Tools):  build.bat
#include "intro_plugin_api.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const IntroHostApi* g_api = nullptr;
const char* kMenu = "com.example.api_showcase";
const char* kPanelType = "com.example.api_showcase.panel";
const char* kShortcut = "com.example.api_showcase.summary";
const char* kTheme = "com.example.api_showcase.amber";
const char* kCategory = "com.example.api_showcase.objects";
const char* kType = "com.example.api_showcase.pyramid";
int g_frames = 0;

void Log(const char* text) {
    if (g_api) g_api->log(g_api->host, INTRO_LOG_INFO, text);
}

void Notify(const char* text, bool error = false) {
    if (g_api) g_api->notify(g_api->host, text, error ? 1 : 0);
}

bool ConfigEnabled(const char* key) {
    char* value = g_api->config_get(g_api->host, key);
    if (!value) return false;
    const bool on = std::strcmp(value, "true") == 0 || std::strcmp(value, "1") == 0;
    g_api->free_string(g_api->host, value);
    return on;
}

void ShowWorkspaceSummary(void*) {
    char* state = g_api->workspace_state_json(g_api->host);
    char* project = g_api->project_info_json(g_api->host);
    char* selection = g_api->selection_get_json(g_api->host);
    const std::string summary =
        std::string("工作区：") + (state ? state : "null") + "\n项目：" +
        (project ? project : "null") + "\n选择：" + (selection ? selection : "null");
    if (state) g_api->free_string(g_api->host, state);
    if (project) g_api->free_string(g_api->host, project);
    if (selection) g_api->free_string(g_api->host, selection);
    g_api->clipboard_set(g_api->host, summary.c_str());
    // project_write_text_file keeps its 8 MiB/project-root safety checks.
    g_api->project_write_text_file(g_api->host, "plugin-showcase-summary.json",
                                   state ? state : "{}");
    char* report = g_api->project_read_text_file(g_api->host, "plugin-showcase-summary.json");
    Log(report ? "工作区摘要已写入 plugin-showcase-summary.json 并复制到剪贴板"
               : "无法写入摘要文件");
    if (report) g_api->free_string(g_api->host, report);
}

void AddPyramid(void*) {
    const int id = g_api->scene_add_object(g_api->host, kType, -1, "插件金字塔");
    Notify(id >= 0 ? "已生成插件物体类型：金字塔" : "请先打开一个场景编辑器", id < 0);
}

void AddSphere(void*) {
    const int id = g_api->scene_add_object(g_api->host, "sphere", -1, "API 示例球体");
    Notify(id >= 0 ? "已生成球体" : "请先打开一个场景编辑器", id < 0);
}

void AddComponent(void*) {
    char* selection = g_api->selection_get_json(g_api->host);
    const int active = selection ? std::atoi([](const char* json) {
        const char* key = "\"active_object\":";
        const char* at = json ? std::strstr(json, key) : nullptr;
        return at ? at + std::strlen(key) : "0";
    }(selection)) : -1;
    if (selection) g_api->free_string(g_api->host, selection);
    if (active < 0) {
        Notify("没有选中的物体", true);
        return;
    }
    const bool ok = g_api->scene_add_component(g_api->host, active, "Collider") != 0;
    Notify(ok ? "已为选中物体添加 Collider（可撤销）" : "添加组件失败", !ok);
}

void ToggleObjectVisibility(void*) {
    char* selection = g_api->selection_get_json(g_api->host);
    const char* key = "\"active_object\":";
    const char* at = selection ? std::strstr(selection, key) : nullptr;
    const int active = at ? std::atoi(at + std::strlen(key)) : -1;
    if (selection) g_api->free_string(g_api->host, selection);
    if (active < 0) {
        Notify("没有选中的物体", true);
        return;
    }
    char* objectJson = g_api->scene_get_object_json(g_api->host, active);
    if (!objectJson) return;
    std::string text = objectJson;
    g_api->free_string(g_api->host, objectJson);
    const bool hidden = text.find("\"visible\":false") != std::string::npos;
    const size_t pos = text.find("\"visible\":");
    if (pos != std::string::npos) {
        text.replace(pos, std::strlen("\"visible\":"), std::string("\"visible\":") +
                                                            (hidden ? "true" : "false"));
    } else {
        text.insert(text.find('{') + 1, std::string("\"visible\":") + (hidden ? "true" : "false") + ",");
    }
    const bool ok = g_api->scene_set_object_json(g_api->host, active, text.c_str(),
                                                 "切换可见性") != 0;
    Notify(ok ? "已切换选中物体可见性" : "修改物体失败", !ok);
}

void OpenShowcasePanel(void*) {
    if (g_api->open_panel(g_api->host, kPanelType, 1) < 0) Notify("打开面板失败", true);
}

void ApplyTheme(void*) {
    g_api->workspace_command(g_api->host, "set_theme", kTheme);
}

void ResetTheme(void*) {
    g_api->workspace_command(g_api->host, "set_theme", "light");
}

void RunSavedCommands(void*) {
    g_api->workspace_command(g_api->host, "save_all", nullptr);
    g_api->workspace_command(g_api->host, "compile_scripts", nullptr);
    Notify("已调用 save_all 与 compile_scripts");
}

void ShowcaseShortcut(void*) {
    ShowWorkspaceSummary(nullptr);
}

int ActiveSceneObjectId() {
    char* selection = g_api->selection_get_json(g_api->host);
    const char* key = "\"active_object\":";
    const char* at = selection ? std::strstr(selection, key) : nullptr;
    const int id = at ? std::atoi(at + std::strlen(key)) : -1;
    if (selection) g_api->free_string(g_api->host, selection);
    return id;
}

const char* kSpinnerComponent = "com.example.api_showcase.spinner";

void AddSpinnerComponent(void*) {
    const int id = ActiveSceneObjectId();
    if (id < 0) {
        Notify("请先选中一个物体", true);
        return;
    }
    const bool ok = g_api->scene_add_plugin_component(g_api->host, id,
                                                      kSpinnerComponent) != 0;
    Notify(ok ? "已添加插件组件 Showcase 旋转器（可在检查器编辑字段）"
              : "添加插件组件失败（请确认已打开场景且插件已加载）",
           !ok);
}

void RemoveSpinnerComponent(void*) {
    const int id = ActiveSceneObjectId();
    if (id < 0) {
        Notify("请先选中一个物体", true);
        return;
    }
    const bool ok = g_api->scene_remove_plugin_component(g_api->host, id,
                                                         kSpinnerComponent) != 0;
    Notify(ok ? "已移除插件组件 Showcase 旋转器" : "物体上没有该插件组件", !ok);
}

// Script-like component update: once per editor frame for every instance.
// Return a JSON object with changed fields; the inspector reflects them.
int UpdateSpinner(void*, int objectId, const char* componentId, const char* fieldsJson,
                  float dt, char* result, uint32_t capacity) {
    (void)objectId;
    (void)componentId;
    if (!fieldsJson || !std::strstr(fieldsJson, "\"enabled\":true")) return 0;
    const char* speedText = std::strstr(fieldsJson, "\"speed\":");
    const char* phaseText = std::strstr(fieldsJson, "\"phase\":");
    const float speed = speedText ? std::atof(speedText + 8) : 1.0f;
    float phase = phaseText ? std::atof(phaseText + 8) : 0.0f;
    phase += speed * dt;
    if (phase > 360.0f) phase -= 360.0f;
    std::snprintf(result, capacity, "{\"phase\":%.4f}", phase);
    return 1;
}

void DrawShowcasePanel(void*, IntroPanelFrame* frame) {
    ++g_frames;
    // See hello_plugin/hello_plugin.cpp for the fields available on the frame.
    // A real panel creates its own VkPipeline objects for frame->render_pass /
    // format / sample_count and records draws using frame->command_buffer,
    // scissoring to frame->x/y/width/height.
    (void)frame;
}

void OnEvent(void*, const char* event, const char* payload) {
    if (!ConfigEnabled("log_events")) return;
    char line[512];
    std::snprintf(line, sizeof(line), "[showcase] %s: %.400s", event, payload ? payload : "{}");
    Log(line);
}

// Interception example: refuse deleting .iscene files from the built-in file
// explorer. Return {"cancel":true} to skip the built-in action.
int GuardSceneFiles(void*, const char* hook, const char* payloadJson, char* result,
                    uint32_t capacity) {
    if (std::strcmp(hook, "explorer.before_action") != 0) return 0;
    if (!payloadJson || !std::strstr(payloadJson, "\"action\":\"delete\"")) return 0;
    if (!std::strstr(payloadJson, ".iscene")) return 0;
    std::snprintf(result, capacity, "{\"cancel\":true}");
    return 1;
}

int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) return 0;
    g_api = api;
    IntroHost* host = api->host;

    // Menus: a plugin-owned top-level menu, also exposed through 视图.
    api->register_menu(host, kMenu, "API 示例", 110);
    api->menu_add_item(host, kMenu, "summary", "导出工作区摘要", 10, kShortcut,
                       &ShowWorkspaceSummary, nullptr);
    api->menu_add_item(host, kMenu, "add_pyramid", "生成插件物体：金字塔", 20, nullptr,
                       &AddPyramid, nullptr);
    api->menu_add_item(host, kMenu, "add_sphere", "生成球体", 30, nullptr, &AddSphere,
                       nullptr);
    api->menu_add_item(host, kMenu, "add_collider", "为选中物体添加 Collider", 40,
                       nullptr, &AddComponent, nullptr);
    api->menu_add_item(host, kMenu, "toggle_visible", "切换选中物体可见性", 50, nullptr,
                       &ToggleObjectVisibility, nullptr);
    api->menu_add_item(host, kMenu, "add_spinner", "为选中物体添加 Showcase 旋转器", 52,
                       nullptr, &AddSpinnerComponent, nullptr);
    api->menu_add_item(host, kMenu, "remove_spinner", "移除 Showcase 旋转器", 54, nullptr,
                       &RemoveSpinnerComponent, nullptr);
    api->menu_add_item(host, kMenu, "panel", "打开 Showcase 面板", 60, nullptr,
                       &OpenShowcasePanel, nullptr);
    api->menu_add_item(host, kMenu, "theme", "应用 Showcase Amber 主题", 70, nullptr,
                       &ApplyTheme, nullptr);
    api->menu_add_item(host, kMenu, "theme_light", "恢复浅色主题", 80, nullptr,
                       &ResetTheme, nullptr);
    api->menu_add_item(host, kMenu, "save", "保存并编译脚本", 90, nullptr,
                       &RunSavedCommands, nullptr);
    api->menu_add_item(host, "view", "showcase.panel", "API 示例面板", 60, nullptr,
                       &OpenShowcasePanel, nullptr);

    // Shortcut shown in 个性设置 -> 快捷键 and rebindable there.
    api->register_shortcut(host, kShortcut, "导出工作区摘要", "插件 · API 示例",
                           "Ctrl+Alt+W", &ShowcaseShortcut, nullptr);

    // Custom theme (dark base) with UI + syntax colours.
    static const char* kAmberColors = R"({
      "window_bg":"#1b1408","content_bg":"#221a0c","nav_bg":"#161006",
      "editor_bg":"#191307","accent":"#ffb703","accent_hover":"#ffc233",
      "accent_pressed":"#e09e00","text":"#fff3d6","text_dim":"#d9c79c",
      "menu_bg":"#2a1f0d","menu_border":"#4a3818",
      "code_bg":"#171106","code_gutter_bg":"#1d1609",
      "syntax_keyword":"#ffcc66","syntax_string":"#b8e986","syntax_number":"#ff9966",
      "syntax_comment":"#8a7a5c","syntax_function":"#ffd479","syntax_type":"#ffa94d",
      "syntax_text":"#f7ecd2","syntax_punctuation":"#d9c79c"
    })";
    api->register_theme(host, kTheme, "Showcase Amber", "dark", kAmberColors);

    // Dockable panel drawn inside the editor's Vulkan render pass.
    api->register_panel_type(host, kPanelType, "API 示例面板", &DrawShowcasePanel, nullptr);

    // Object category + type using a regular .iscene object template.
    api->register_object_category(host, kCategory, "API 示例物体", 110);
    static const char* kTemplate = R"({
      "type":"com.example.api_showcase.pyramid",
      "transform":{"position":[0,0,0],"rotation":[0,0,0],"scale":[1,1,1]},
      "components":["Transform","Mesh","MeshRenderer"],
      "mesh":{
        "vertices":[[0,0,0.8],[0.8,0,-0.5],[-0.8,0,-0.5],[0,0.9,0]],
        "polygons":[[0,1,2],[0,2,3],[0,3,1],[1,3,2]],
        "wireEdges":[]
      },
      "meshRenderers":[{"id":"默认","materialFile":"","materialMode":"Realtime","faces":[]}]
    })";
    api->register_object_type(host, kType, "金字塔", kCategory, kTemplate, 0);

    // Script-like plugin component packaged with this DLL. Fields become an
    // inspector card; UpdateSpinner runs every editor frame.
    static const char* kComponentFields = R"([
      {"name":"speed","type":"float","default":30.0},
      {"name":"enabled","type":"bool","default":true},
      {"name":"phase","type":"float","default":0.0},
      {"name":"title","type":"string","default":"Showcase 旋转器"}
    ])";
    api->register_component(host, kSpinnerComponent, "Showcase 旋转器", kComponentFields,
                            &UpdateSpinner, nullptr);

    // Event subscriptions.
    api->subscribe(host, "update", &OnEvent, nullptr);
    api->subscribe(host, "selection_changed", &OnEvent, nullptr);
    api->subscribe(host, "scene_switched", &OnEvent, nullptr);
    api->subscribe(host, "scene_saved", &OnEvent, nullptr);
    api->subscribe(host, "project_opened", &OnEvent, nullptr);
    api->subscribe(host, "theme_changed", &OnEvent, nullptr);
    api->subscribe(host, "panel_changed", &OnEvent, nullptr);
    api->subscribe(host, "config_changed", &OnEvent, nullptr);
    api->subscribe(host, "plugin_panel_opened", &OnEvent, nullptr);
    api->subscribe(host, "plugin_panel_closed", &OnEvent, nullptr);

    // Host interception hook (veto deleting .iscene files in the explorer).
    api->register_host_hook(host, "explorer.before_action", 0, &GuardSceneFiles, nullptr);

    Log("API Showcase v3 loaded");
    return 1;
}

void OnUnload() { g_api = nullptr; }

const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION,
    sizeof(IntroPluginDescriptor),
    "com.example.api_showcase",
    "API Showcase",
    "2.0.0",
    "Intro Engine",
    "API v3 综合示例：菜单、快捷键、主题、Vulkan 面板、物体类型、事件与场景/项目 API。",
    &OnLoad,
    &OnUnload,
};

} // namespace

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}
