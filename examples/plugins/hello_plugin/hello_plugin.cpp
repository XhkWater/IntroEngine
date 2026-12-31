// Intro Engine plugin API v3 example.
// Build (x64 Native Tools):  build.bat
//
// A plugin contributes real editor features: a top-level menu, a menu item in
// 视图, an editable shortcut, a custom theme, a dockable Vulkan panel and a
// new object type (with its category). There is no implicit 插件 menu and no
// CPU overlay canvas any more.
#include "intro_plugin_api.h"

#include <cstdio>
#include <cstring>

namespace {

const IntroHostApi* g_api = nullptr;
int g_panelFrames = 0;

const char* kHelloMenu = "com.example.hello";
const char* kPanelType = "com.example.hello.panel";
const char* kShortcutSpawn = "com.example.hello.spawn";
const char* kThemeId = "com.example.hello.ocean";
const char* kObjectCategory = "com.example.hello.shapes";
const char* kObjectType = "com.example.hello.diamond";

void OnSpawn(void*);

void HelloMenuCommand(void*) {
    g_api->notify(g_api->host, "Hello Plugin v3：来自插件自有菜单的命令", 0);
}

void OpenHelloPanel(void*) {
    const int panelId = g_api->open_panel(g_api->host, kPanelType, 1);
    if (panelId < 0) {
        g_api->notify(g_api->host, "无法创建 Hello 面板", 1);
    }
}

void ApplyOceanTheme(void*) {
    if (!g_api->workspace_command(g_api->host, "set_theme", kThemeId)) {
        g_api->notify(g_api->host, "无法应用 Hello Ocean 主题", 1);
    }
}

void ResetTheme(void*) {
    g_api->workspace_command(g_api->host, "set_theme", "system");
}

void OnShortcut(void*) {
    g_api->notify(g_api->host, "Hello 快捷键被触发", 0);
}

// Called by the host inside the editor UI render pass. A real plugin would
// create VkPipeline objects from frame->instance/device/render_pass/format/
// sample_count once and record vkCmdBindPipeline + vkCmdDraw here. This
// example only records the frame counter so it stays dependency-free.
void DrawHelloPanel(void*, IntroPanelFrame* frame) {
    ++g_panelFrames;
    // The frame exposes: command_buffer, render_pass, framebuffer, format,
    // sample_count, extent, panel content rect (x/y/width/height) in pixels,
    // Vulkan instance/physical_device/device/graphics_queue/family and an
    // input snapshot (mouse_x/y in DIPs, buttons, wheel, keys, chars).
    (void)frame;
}

int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) return 0;
    g_api = api;
    IntroHost* host = api->host;

    // 1. Menus: a top-level menu owned by this plugin plus an item in 视图.
    api->register_menu(host, kHelloMenu, "Hello", 100);
    api->menu_add_item(host, kHelloMenu, "say_hi", "打个招呼", 10, nullptr,
                       &HelloMenuCommand, nullptr);
    api->menu_add_item(host, "view", "hello.panel", "Hello 面板", 50, nullptr,
                       &OpenHelloPanel, nullptr);
    api->menu_add_item(host, kHelloMenu, "ocean_theme", "应用 Hello Ocean 主题", 20,
                       nullptr, &ApplyOceanTheme, nullptr);
    api->menu_add_item(host, kHelloMenu, "system_theme", "恢复系统主题", 30, nullptr,
                       &ResetTheme, nullptr);

    // 2. Shortcut: appears in 个性设置 -> 快捷键 under its own category and is
    //    rebindable there. The menu item below shows its current binding.
    api->register_shortcut(host, kShortcutSpawn, "生成 Hello 物体", "插件 · Hello",
                           "Ctrl+Alt+H", &OnSpawn, nullptr);
    api->menu_add_item(host, kHelloMenu, "spawn", "生成 Hello 物体", 40, kShortcutSpawn,
                       &OnSpawn, nullptr);

    // 3. Theme: full palette override including code syntax highlighting.
    static const char* kOceanColors = R"({
      "window_bg":"#0b1a24","content_bg":"#0e2230","nav_bg":"#081621",
      "editor_bg":"#091824","accent":"#3fb6c9","accent_hover":"#55c8db",
      "accent_pressed":"#2d97a8","text":"#e2f2f7","text_dim":"#9fc0cc",
      "menu_bg":"#102a3a","menu_border":"#1e4558",
      "code_bg":"#081722","code_gutter_bg":"#0a1d29",
      "code_line_highlight":"#123243","code_selection":"#1d4b60",
      "syntax_text":"#d7edf4","syntax_keyword":"#7fd7ff","syntax_string":"#a5e6b8",
      "syntax_number":"#ffcf8a","syntax_comment":"#618796","syntax_function":"#8fd0ff",
      "syntax_type":"#e9c46a","syntax_punctuation":"#b7d4de",
      "syntax_heading":"#9fe0ff","syntax_link":"#7fd7ff","syntax_tag":"#f4a261",
      "syntax_attribute":"#f6bd60","syntax_property":"#c3a6ff"
    })";
    api->register_theme(host, kThemeId, "Hello Ocean", "dark", kOceanColors);

    // 4. Dockable panel type drawn by the plugin inside the host render pass.
    api->register_panel_type(host, kPanelType, "Hello 面板", &DrawHelloPanel, nullptr);

    // 5. Object category + type. The template is a normal .iscene object
    //    (transform, mesh, components, ...) without an id.
    static const char* kTemplate = R"({
      "type":"com.example.hello.diamond",
      "transform":{"position":[0,0,0],"rotation":[0,0,0],"scale":[1,1,1]},
      "components":["Transform","Mesh","MeshRenderer"],
      "mesh":{
        "vertices":[[0,0,0.9],[0.9,0,0],[0,0.9,0],[-0.9,0,0],[0,-0.9,0],[0,0,-0.9]],
        "polygons":[[0,1,2],[0,2,3],[0,3,4],[0,4,1],[5,2,1],[5,3,2],[5,4,3],[5,1,4]],
        "wireEdges":[]
      },
      "meshRenderers":[{"id":"默认","materialFile":"","materialMode":"Realtime","faces":[]}]
    })";
    api->register_object_category(host, kObjectCategory, "Hello 物体", 100);
    api->register_object_type(host, kObjectType, "八面体", kObjectCategory, kTemplate, 0);

    api->log(host, INTRO_LOG_INFO, "Hello Plugin v3 loaded");
    return 1;
}

void OnSpawn(void*) {
    const int id = g_api->scene_add_object(g_api->host, kObjectType, -1, "八面体");
    if (id < 0) {
        g_api->notify(g_api->host, "请先打开一个场景编辑器", 1);
    } else {
        g_api->notify(g_api->host, "已生成八面体（插件物体类型）", 0);
    }
}

void OnUnload() {
    g_api = nullptr;
}

const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION,
    sizeof(IntroPluginDescriptor),
    "com.example.hello",
    "Hello Plugin",
    "2.0.0",
    "Intro Engine",
    "API v3 示例：自有菜单、快捷键、自定义主题、Vulkan 面板、自定义物体类型。",
    &OnLoad,
    &OnUnload,
};

} // namespace

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}