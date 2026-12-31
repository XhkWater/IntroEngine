// Hello Plugin - a complete Intro Engine native plugin example.
//
// Build (x64 Native Tools / Developer Command Prompt for VS):
//   cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 hello_plugin.cpp ^
//      /I ..\..\..\src\plugin /Fe:hello_plugin.dll
// or run build.bat from the same prompt.
//
// The resulting folder (plugin.json + hello_plugin.dll) can be installed from
// 个性设置 -> 插件 -> 从磁盘安装. Its declared "settings" appear under the
// plugin card in 个性设置 -> 插件 and are persisted as plugin config.

#include "intro_plugin_api.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const IntroHostApi* g_api = nullptr;
int g_overlaySub = 0;
int g_updateSub = 0;
int g_selectionSub = 0;
int g_themeSub = 0;
int g_configSub = 0;
int g_cubesSpawned = 0;
bool g_dark = true;
bool g_showOverlay = true;
int g_batchSize = 1;
std::string g_title = "Hello Plugin";
std::string g_spawnKind = "cube";
double g_elapsed = 0.0;

void Log(const char* message) {
    if (g_api && g_api->log) {
        g_api->log(g_api->host, INTRO_LOG_INFO, message);
    }
}

std::string ConfigString(const char* key, const char* fallback) {
    if (!g_api) return fallback;
    char* value = g_api->config_get(g_api->host, key);
    if (!value) return fallback;
    std::string result = value;
    g_api->free_string(g_api->host, value);
    return result;
}

void ReloadSettings() {
    g_showOverlay = ConfigString("show_overlay", "true") != "false";
    g_title = ConfigString("title", "Hello Plugin");
    g_batchSize = std::atoi(ConfigString("batch_size", "1").c_str());
    if (g_batchSize < 1) g_batchSize = 1;
    if (g_batchSize > 10) g_batchSize = 10;
    g_spawnKind = ConfigString("spawn_kind", "cube");
}

// ---- Menu command: 插件 -> 示例 · 添加测试物体 ----
void CommandSpawnCube(void* /*userdata*/) {
    if (!g_api) {
        return;
    }
    int created = 0;
    for (int i = 0; i < g_batchSize; ++i) {
        const std::string name =
            "Plugin " + g_spawnKind + " " + std::to_string(g_cubesSpawned + i + 1);
        const int objectId =
            g_api->scene_add_object(g_api->host, g_spawnKind.c_str(), -1, name.c_str());
        if (objectId < 0) break;
        ++created;
        ++g_cubesSpawned;
    }
    if (created > 0) {
        std::string message = "已添加 " + std::to_string(created) + " 个物体";
        g_api->notify(g_api->host, message.c_str(), 0);
        const std::string next = std::to_string(g_cubesSpawned);
        g_api->config_set(g_api->host, "total_spawned", next.c_str());
    } else {
        g_api->notify(g_api->host, "请先打开一个场景编辑器", 1);
    }
}

// ---- Hook: update ----
void OnUpdate(void* /*userdata*/, const char* /*eventName*/, const char* payload) {
    // payload looks like {"dt":0.016,"time":12.34}
    if (!payload) {
        return;
    }
    const char* dtText = std::strstr(payload, "\"dt\":");
    if (dtText) {
        const double dt = std::atof(dtText + 5);
        if (dt > 0.0 && dt < 1.0) {
            g_elapsed += dt;
        }
    }
}

// ---- Hook: selection_changed ----
void OnSelectionChanged(void* /*userdata*/, const char* /*eventName*/, const char* /*payload*/) {
    if (!g_api) {
        return;
    }
    char* selection = g_api->selection_get_json(g_api->host);
    if (selection) {
        std::string message = "当前选中：";
        message += selection;
        Log(message.c_str());
        g_api->free_string(g_api->host, selection);
    }
}

// ---- Hook: theme_changed ----
void OnThemeChanged(void* /*userdata*/, const char* /*eventName*/, const char* /*payload*/) {
    if (!g_api) {
        return;
    }
    char* theme = g_api->theme_get_json(g_api->host);
    if (theme) {
        g_dark = std::strstr(theme, "\"dark\":true") != nullptr;
        g_api->free_string(g_api->host, theme);
    }
}

// ---- Hook: config_changed ----
void OnConfigChanged(void* /*userdata*/, const char* /*eventName*/, const char* /*payload*/) {
    ReloadSettings();
}

// ---- Overlay: a small status card in the top-right corner ----
void DrawOverlay(void* /*userdata*/, IntroCanvas* canvas) {
    if (!canvas || !g_api || !g_showOverlay) {
        return;
    }
    const float s = canvas->scale > 0.0f ? canvas->scale : 1.0f;
    const std::string text = g_title + "  ·  已生成 " + std::to_string(g_cubesSpawned) +
                             "  ·  " + std::to_string(static_cast<int>(g_elapsed)) + "s";
    const float fontSize = 13.0f * s;
    const float textWidth = canvas->measure_text(canvas->ctx, text.c_str(), fontSize, 0);
    const float padX = 12.0f * s;
    const float padY = 8.0f * s;
    const float boxW = textWidth + padX * 2.0f;
    const float boxH = fontSize + padY * 2.0f;
    const float x = static_cast<float>(canvas->width) - boxW - 16.0f * s;
    const float y = 34.0f * s + 10.0f * s;
    const uint32_t bg = canvas->dark ? 0x202027E6u : 0xF4F5F8E6u;
    const uint32_t fg = canvas->dark ? 0xE6E6F0FFu : 0x202027FFu;
    canvas->draw_rect(canvas->ctx, x, y, boxW, boxH, bg, 8.0f * s);
    canvas->draw_rect_outline(canvas->ctx, x, y, boxW, boxH, 0x4C8DFF66u, 1.0f * s, 8.0f * s);
    canvas->draw_text(canvas->ctx, x + padX, y + padY, text.c_str(), fontSize, fg, 0);
}

int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) {
        return 0;
    }
    g_api = api;

    api->register_command(api->host, "hello.spawn_cube", "添加测试物体", "示例",
                          &CommandSpawnCube, nullptr);
    g_updateSub = api->subscribe(api->host, "update", &OnUpdate, nullptr);
    g_selectionSub =
        api->subscribe(api->host, "selection_changed", &OnSelectionChanged, nullptr);
    g_themeSub = api->subscribe(api->host, "theme_changed", &OnThemeChanged, nullptr);
    g_configSub = api->subscribe(api->host, "config_changed", &OnConfigChanged, nullptr);
    g_overlaySub = api->register_overlay(api->host, &DrawOverlay, nullptr);

    // Read persisted config from a previous run, if any.
    ReloadSettings();
    if (char* value = api->config_get(api->host, "total_spawned")) {
        g_cubesSpawned = std::atoi(value);
        api->free_string(api->host, value);
    }
    if (char* theme = api->theme_get_json(api->host)) {
        g_dark = std::strstr(theme, "\"dark\":true") != nullptr;
        api->free_string(api->host, theme);
    }

    api->log(api->host, INTRO_LOG_INFO, "Hello Plugin loaded");
    api->notify(api->host, "Hello 插件已加载", 0);
    return 1;
}

void OnUnload() {
    if (g_api) {
        // Host removes subscriptions automatically on unload; these calls are
        // shown here for completeness and are harmless.
        if (g_overlaySub) g_api->unregister_overlay(g_api->host, g_overlaySub);
        if (g_updateSub) g_api->unsubscribe(g_api->host, g_updateSub);
        if (g_selectionSub) g_api->unsubscribe(g_api->host, g_selectionSub);
        if (g_themeSub) g_api->unsubscribe(g_api->host, g_themeSub);
        if (g_configSub) g_api->unsubscribe(g_api->host, g_configSub);
    }
    g_api = nullptr;
    g_overlaySub = 0;
    g_updateSub = 0;
    g_selectionSub = 0;
    g_themeSub = 0;
    g_configSub = 0;
}

const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION,
    sizeof(IntroPluginDescriptor),
    "com.example.hello",
    "Hello Plugin",
    "1.1.0",
    "Intro Engine",
    "示例插件：在「插件」菜单添加命令，绘制角落浮层，在场景中生成物体，并在个性设置里声明插件自己的设置项。",
    &OnLoad,
    &OnUnload,
};

} // namespace

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}
