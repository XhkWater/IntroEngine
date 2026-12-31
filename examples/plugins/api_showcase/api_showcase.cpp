// API Showcase - a feature tour of the Intro Engine native plugin API (v2).
//
// Build (x64 Native Tools / Developer Command Prompt for VS):
//   cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 api_showcase.cpp ^
//      /I ..\..\..\src\plugin /Fe:api_showcase.dll
// or run build.bat from the same prompt.
//
// What this example demonstrates:
//   - Registering 插件 menu commands and invoking workspace commands
//   - Subscribing to editor events (update, selection_changed, theme_changed,
//     scene_switched, scene_saved, project_opened, panel_changed,
//     config_changed, command, editor_closed)
//   - Drawing a DPI-aware overlay with rounded rects, lines, circles and text
//   - Declarative settings in plugin.json + config_get/config_set + config_changed
//   - Scene object APIs: add/select/rename, components, list/get/set JSON,
//     visibility toggle and undo labels
//   - Project APIs: info, recursive listing, text read/write, reveal in Explorer
//   - Workspace state, theme, notifications, clipboard and logging
//
// Install by copying plugin.json + the built api_showcase.dll into a folder and
// using 个性设置 -> 插件 -> 从磁盘安装.

#include "intro_plugin_api.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const IntroHostApi* g_api = nullptr;
int g_overlaySub = 0;
int g_eventSubs[12] = {};
int g_eventSubCount = 0;
int g_objectSerial = 0;
int g_actionCount = 0;
double g_elapsed = 0.0;
double g_refreshTimer = 0.0;
bool g_dark = true;

// Cached editor snapshot used by the overlay.
std::string g_engineVersion = "?";
std::string g_projectName = "未打开项目";
std::string g_projectRoot;
std::string g_activePanel = "none";
std::string g_selectedName;
int g_selectedId = -1;
int g_objectCount = 0;
int g_sceneCount = 0;

// Declarative settings (mirrored from plugin data.json).
bool g_showOverlay = true;
std::string g_title = "API Showcase";
std::string g_overlayPosition = "top_right";
std::string g_spawnKind = "sphere";
int g_refreshSeconds = 2;
bool g_logEvents = false;

void Log(int level, const std::string& message) {
    if (g_api && g_api->log) {
        g_api->log(g_api->host, level, message.c_str());
    }
}

void Notify(const std::string& message, bool error = false) {
    if (g_api && g_api->notify) {
        g_api->notify(g_api->host, message.c_str(), error ? 1 : 0);
    }
}

std::string TakeString(char* value) {
    if (!value) {
        return {};
    }
    std::string result = value;
    if (g_api && g_api->free_string) {
        g_api->free_string(g_api->host, value);
    }
    return result;
}

std::string ConfigString(const char* key, const char* fallback) {
    if (!g_api) {
        return fallback;
    }
    return TakeString(g_api->config_get(g_api->host, key));
}

std::string ConfigValue(const char* key, const char* fallback) {
    if (!g_api) {
        return fallback;
    }
    char* value = g_api->config_get(g_api->host, key);
    if (!value) {
        return fallback;
    }
    std::string result = TakeString(value);
    return result.empty() ? fallback : result;
}

void SetConfig(const char* key, const std::string& value) {
    if (g_api && g_api->config_set) {
        g_api->config_set(g_api->host, key, value.c_str());
    }
}

int ConfigInt(const char* key, int fallback) {
    const std::string text = ConfigString(key, "");
    if (text.empty()) {
        return fallback;
    }
    return std::atoi(text.c_str());
}

void ReloadSettings() {
    g_showOverlay = ConfigValue("show_overlay", "true") != "false";
    g_title = ConfigValue("title", "API Showcase");
    g_overlayPosition = ConfigValue("overlay_position", "top_right");
    g_spawnKind = ConfigValue("spawn_kind", "sphere");
    g_refreshSeconds = ConfigInt("refresh_seconds", 2);
    if (g_refreshSeconds < 1) g_refreshSeconds = 1;
    if (g_refreshSeconds > 30) g_refreshSeconds = 30;
    g_logEvents = ConfigValue("log_events", "false") == "true";
    g_actionCount = ConfigInt("action_count", g_actionCount);
    g_objectSerial = ConfigInt("object_serial", g_objectSerial);
}

// ---- Minimal JSON helpers for the host's compact JSON payloads ----

std::string JsonString(const std::string& json, const char* key, const std::string& fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    while (pos != std::string::npos) {
        const size_t colon = json.find(':', pos + needle.size());
        if (colon == std::string::npos) {
            return fallback;
        }
        size_t i = colon + 1;
        while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
                                   json[i] == '\n')) {
            ++i;
        }
        if (i < json.size() && json[i] == '"') {
            ++i;
            std::string out;
            while (i < json.size() && json[i] != '"') {
                char c = json[i++];
                if (c == '\\' && i < json.size()) {
                    char esc = json[i++];
                    switch (esc) {
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    default: out.push_back(esc); break;
                    }
                } else {
                    out.push_back(c);
                }
            }
            return out;
        }
        pos = json.find(needle, pos + needle.size());
    }
    return fallback;
}

bool JsonBool(const std::string& json, const char* key, bool fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return fallback;
    }
    const size_t colon = json.find(':', pos + needle.size());
    if (colon == std::string::npos) {
        return fallback;
    }
    size_t i = colon + 1;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t')) {
        ++i;
    }
    if (json.compare(i, 4, "true") == 0) {
        return true;
    }
    if (json.compare(i, 5, "false") == 0) {
        return false;
    }
    return fallback;
}

int JsonInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return fallback;
    }
    const size_t colon = json.find(':', pos + needle.size());
    if (colon == std::string::npos) {
        return fallback;
    }
    size_t i = colon + 1;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t')) {
        ++i;
    }
    char* end = nullptr;
    const long value = std::strtol(json.c_str() + i, &end, 10);
    if (end == json.c_str() + i) {
        return fallback;
    }
    return static_cast<int>(value);
}

int CountObjectsInJsonArray(const std::string& json) {
    int count = 0;
    size_t pos = 0;
    while ((pos = json.find("\"id\":", pos)) != std::string::npos) {
        ++count;
        pos += 5;
    }
    return count;
}

// Refresh the cached snapshot used by the overlay. Called on load, on relevant
// events, on a timer, and after commands that change scene/editor state.
void RefreshSnapshot() {
    if (!g_api) {
        return;
    }
    if (g_api->engine_version) {
        const char* version = g_api->engine_version(g_api->host);
        g_engineVersion = version ? version : "?";
    }
    if (char* theme = g_api->theme_get_json(g_api->host)) {
        const std::string themeJson = TakeString(theme);
        g_dark = JsonBool(themeJson, "dark", g_dark);
    }
    g_projectName = "未打开项目";
    g_projectRoot.clear();
    g_sceneCount = 0;
    if (char* info = g_api->project_info_json(g_api->host)) {
        const std::string infoJson = TakeString(info);
        g_projectName = JsonString(infoJson, "name", "未命名项目");
        g_projectRoot = JsonString(infoJson, "root", "");
        g_sceneCount = JsonInt(infoJson, "scene_count", 0);
    }
    g_activePanel = "none";
    g_objectCount = 0;
    if (char* ws = g_api->workspace_state_json(g_api->host)) {
        const std::string wsJson = TakeString(ws);
        g_activePanel = JsonString(wsJson, "active_panel_type", "none");
        g_objectCount = JsonInt(wsJson, "object_count", 0);
    }
    g_selectedId = -1;
    g_selectedName.clear();
    if (char* selection = g_api->selection_get_json(g_api->host)) {
        const std::string selectionJson = TakeString(selection);
        g_selectedId = JsonInt(selectionJson, "active_object", -1);
    }
    if (g_selectedId >= 0) {
        if (char* object = g_api->scene_get_object_json(g_api->host, g_selectedId)) {
            const std::string objectJson = TakeString(object);
            g_selectedName = JsonString(objectJson, "name", "");
        }
    }
}

void BumpAction() {
    ++g_actionCount;
    SetConfig("action_count", std::to_string(g_actionCount));
}

// ---- Commands (插件 menu) ----

void CommandWorkspaceSummary(void*) {
    if (!g_api) return;
    const char* rawVersion = g_api->engine_version(g_api->host);
    const std::string version = rawVersion ? rawVersion : "?";
    const std::string project = TakeString(g_api->project_info_json(g_api->host));
    const std::string workspace = TakeString(g_api->workspace_state_json(g_api->host));
    const std::string selection = TakeString(g_api->selection_get_json(g_api->host));
    const std::string theme = TakeString(g_api->theme_get_json(g_api->host));
    const std::string panels = TakeString(g_api->panels_json(g_api->host));

    std::string summary;
    summary += "Intro Engine " + version + "\n";
    summary += "[project_info_json] " + (project.empty() ? "(null)" : project) + "\n";
    summary += "[workspace_state_json] " + (workspace.empty() ? "(null)" : workspace) + "\n";
    summary += "[selection_get_json] " + (selection.empty() ? "(null)" : selection) + "\n";
    summary += "[theme_get_json] " + (theme.empty() ? "(null)" : theme) + "\n";
    summary += "[panels_json] " + panels + "\n";

    Log(INTRO_LOG_INFO, "工作区摘要: " + summary);
    const bool copied = g_api->clipboard_set(g_api->host, summary.c_str()) != 0;
    BumpAction();
    SetConfig("last_summary", summary.substr(0, 256));
    RefreshSnapshot();
    Notify(copied ? "工作区摘要已复制到剪贴板（详情见日志）"
                  : "工作区摘要已写入日志（剪贴板不可用）");
}

void CommandSpawnObject(void*) {
    if (!g_api) return;
    ++g_objectSerial;
    const std::string serial = std::to_string(g_objectSerial);
    const std::string name = "API 演示物体 " + serial;
    const int id = g_api->scene_add_object(g_api->host, g_spawnKind.c_str(), -1, name.c_str());
    if (id < 0) {
        --g_objectSerial;
        Notify("请先打开一个场景编辑器", true);
        return;
    }
    const bool selected = g_api->scene_select_object(g_api->host, id) != 0;
    const std::string renamed = name + " · 重命名";
    const bool renamedOk = g_api->scene_rename_object(g_api->host, id, renamed.c_str()) != 0;
    const bool componentOk = g_api->scene_add_component(g_api->host, id, "Rigidbody") != 0;

    // Round-trip the full serialized object through scene_get/set_object_json.
    const std::string objectJson =
        TakeString(g_api->scene_get_object_json(g_api->host, id));
    const bool setOk =
        !objectJson.empty() &&
        g_api->scene_set_object_json(g_api->host, id, objectJson.c_str(),
                                     "API 示例：更新物体") != 0;

    int count = 0;
    if (char* list = g_api->scene_list_objects_json(g_api->host)) {
        count = CountObjectsInJsonArray(TakeString(list));
    }

    SetConfig("object_serial", serial);
    BumpAction();
    RefreshSnapshot();

    std::string message = "场景演示：添加物体 #" + std::to_string(id);
    message += selected ? "，已选中" : "，选中失败";
    message += renamedOk ? "，已重命名" : "，重命名失败";
    message += componentOk ? "，已加 Rigidbody" : "，组件未添加";
    message += setOk ? "，JSON 往返成功" : "，JSON 往返失败";
    message += "，场景物体数 " + std::to_string(count);
    Log(INTRO_LOG_INFO, message);
    Notify(message, !(selected && renamedOk && setOk));
}

void CommandToggleSelected(void*) {
    if (!g_api) return;
    const std::string selection = TakeString(g_api->selection_get_json(g_api->host));
    if (selection.empty()) {
        Notify("请先打开一个场景编辑器", true);
        return;
    }
    const int active = JsonInt(selection, "active_object", -1);
    if (active < 0) {
        Notify("当前没有选中的物体", true);
        return;
    }
    std::string objectJson = TakeString(g_api->scene_get_object_json(g_api->host, active));
    if (objectJson.empty()) {
        Notify("读取物体 JSON 失败", true);
        return;
    }
    const bool visible = JsonBool(objectJson, "visible", true);
    bool modified = false;
    const size_t keyPos = objectJson.find("\"visible\":");
    if (keyPos != std::string::npos) {
        size_t valuePos = keyPos + 10;
        while (valuePos < objectJson.size() &&
               (objectJson[valuePos] == ' ' || objectJson[valuePos] == '\t')) {
            ++valuePos;
        }
        if (objectJson.compare(valuePos, 4, "true") == 0) {
            objectJson.replace(valuePos, 4, "false");
            modified = true;
        } else if (objectJson.compare(valuePos, 5, "false") == 0) {
            objectJson.replace(valuePos, 5, "true");
            modified = true;
        }
    } else if (visible) {
        const size_t brace = objectJson.find('{');
        if (brace != std::string::npos) {
            objectJson.insert(brace + 1, "\"visible\":false,");
            modified = true;
        }
    }
    if (!modified) {
        Notify("无法修改物体 JSON 的 visible 字段", true);
        return;
    }
    const bool ok = g_api->scene_set_object_json(g_api->host, active, objectJson.c_str(),
                                                 "API 示例：切换可见性") != 0;
    const std::string name =
        JsonString(objectJson, "name", "#" + std::to_string(active));
    BumpAction();
    RefreshSnapshot();
    if (ok) {
        Notify(std::string("已切换可见性：") + name + (visible ? "（隐藏）" : "（显示）"));
    } else {
        Notify("切换可见性失败", true);
    }
}

void CommandWriteReport(void*) {
    if (!g_api) return;
    if (!g_api->project_root || g_api->project_root(g_api->host)[0] == '\0') {
        Notify("请先打开一个项目", true);
        return;
    }
    const std::string project = TakeString(g_api->project_info_json(g_api->host));
    if (project.empty()) {
        Notify("读取项目信息失败", true);
        return;
    }
    const std::string workspace = TakeString(g_api->workspace_state_json(g_api->host));
    const std::string theme = TakeString(g_api->theme_get_json(g_api->host));
    const std::string files = TakeString(g_api->project_list_files_json(g_api->host, "", 0));
    const char* rawVersion = g_api->engine_version(g_api->host);

    std::string report;
    report += "Intro Engine 插件 API 示例报告\n";
    report += "引擎版本: " + std::string(rawVersion ? rawVersion : "?") + "\n";
    report += "插件运行时长: " + std::to_string(static_cast<int>(g_elapsed)) + " 秒\n";
    report += "已执行命令次数: " + std::to_string(g_actionCount) + "\n\n";
    report += "[project_info_json]\n" + project + "\n\n";
    report += "[project_list_files_json(\"\", 0)]\n" +
              (files.empty() ? "[]" : files) + "\n\n";
    report += "[workspace_state_json]\n" + (workspace.empty() ? "null" : workspace) + "\n\n";
    report += "[theme_get_json]\n" + (theme.empty() ? "null" : theme) + "\n";

    const std::string path = "plugin_reports/api_showcase_report.txt";
    if (!g_api->project_write_text_file(g_api->host, path.c_str(), report.c_str())) {
        Notify("写入项目文件失败：" + path, true);
        return;
    }
    const std::string readBack =
        TakeString(g_api->project_read_text_file(g_api->host, path.c_str()));
    const std::string clipped =
        report.size() > 4096 ? report.substr(0, 4096) : report;
    g_api->clipboard_set(g_api->host, clipped.c_str());
    BumpAction();
    Log(INTRO_LOG_INFO, "已生成报告 " + path + "，回读 " +
                            std::to_string(readBack.size()) + " 字节");
    Notify("已写入 " + path + " 并复制到剪贴板");
}

void CommandRevealReport(void*) {
    if (!g_api) return;
    if (!g_api->project_root || g_api->project_root(g_api->host)[0] == '\0') {
        Notify("请先打开一个项目", true);
        return;
    }
    const std::string path = "plugin_reports/api_showcase_report.txt";
    if (!g_api->project_reveal_path(g_api->host, path.c_str())) {
        Notify("未找到报告文件，请先执行“生成项目报告文件”", true);
        return;
    }
    BumpAction();
}

void CommandSaveAll(void*) {
    if (!g_api) return;
    const bool ok = g_api->workspace_command(g_api->host, "save_all", nullptr) != 0;
    BumpAction();
    RefreshSnapshot();
    Notify(ok ? "已执行工作区命令：save_all" : "保存全部失败（可能没有打开编辑器）",
           !ok);
}

void CommandToggleTheme(void*) {
    if (!g_api) return;
    const std::string theme = TakeString(g_api->theme_get_json(g_api->host));
    const bool dark = JsonBool(theme, "dark", g_dark);
    const char* target = dark ? "light" : "dark";
    const bool ok = g_api->workspace_command(g_api->host, "set_theme", target) != 0;
    BumpAction();
    Notify(ok ? std::string("已切换主题为 ") + (dark ? "亮色" : "暗色")
              : "切换主题失败",
           !ok);
}

// ---- Event hook ----

void OnEvent(void* /*userdata*/, const char* eventName, const char* payload) {
    if (!g_api || !eventName) {
        return;
    }
    const std::string name = eventName;
    const std::string data = payload ? payload : "";
    if (name == "update") {
        const size_t dtPos = data.find("\"dt\":");
        double delta = 0.0;
        if (dtPos != std::string::npos) {
            delta = std::atof(data.c_str() + dtPos + 5);
        }
        if (delta > 0.0 && delta < 1.0) {
            g_elapsed += delta;
            g_refreshTimer -= delta;
            if (g_refreshTimer <= 0.0) {
                g_refreshTimer = static_cast<double>(g_refreshSeconds);
                RefreshSnapshot();
            }
        }
        return;
    }
    if (g_logEvents) {
        Log(INTRO_LOG_INFO, "事件 " + name + " " + data);
    }
    if (name == "config_changed") {
        ReloadSettings();
        g_refreshTimer = 0.0;
        RefreshSnapshot();
    } else if (name == "selection_changed" || name == "scene_switched" ||
               name == "scene_saved" || name == "project_opened" ||
               name == "panel_changed") {
        RefreshSnapshot();
    } else if (name == "theme_changed") {
        const std::string theme = TakeString(g_api->theme_get_json(g_api->host));
        g_dark = JsonBool(theme, "dark", g_dark);
    } else if (name == "editor_closed") {
        Log(INTRO_LOG_INFO, "API Showcase: editor closed");
    }
}

// ---- Overlay ----

void DrawOverlay(void* /*userdata*/, IntroCanvas* canvas) {
    if (!canvas || !g_api || !g_showOverlay) {
        return;
    }
    const float s = canvas->scale > 0.0f ? canvas->scale : 1.0f;
    const std::string title = g_title.empty() ? "API Showcase" : g_title;
    const std::string selected =
        g_selectedId >= 0
            ? (g_selectedName.empty() ? "#" + std::to_string(g_selectedId)
                                      : g_selectedName + " #" + std::to_string(g_selectedId))
            : "无";
    const std::string line1 =
        "项目 " + g_projectName + " · 场景 " + std::to_string(g_sceneCount);
    const std::string line2 =
        "面板 " + g_activePanel + " · 物体 " + std::to_string(g_objectCount) +
        " · 选中 " + selected;
    const std::string line3 =
        std::string("引擎 ") + g_engineVersion + " · 运行 " +
        std::to_string(static_cast<int>(g_elapsed)) + "s · 命令 " +
        std::to_string(g_actionCount);

    const float titleSize = 13.0f * s;
    const float bodySize = 11.5f * s;
    const float padX = 14.0f * s;
    const float padY = 10.0f * s;
    const float headerH = 20.0f * s;
    const float lineH = 16.0f * s;
    const float titleW = canvas->measure_text(canvas->ctx, title.c_str(), titleSize, 1);
    const float w1 = canvas->measure_text(canvas->ctx, line1.c_str(), bodySize, 0);
    const float w2 = canvas->measure_text(canvas->ctx, line2.c_str(), bodySize, 0);
    const float w3 = canvas->measure_text(canvas->ctx, line3.c_str(), bodySize, 0);
    const float contentW = std::max(std::max(titleW + 16.0f * s, w1), std::max(w2, w3));
    const float boxW = contentW + padX * 2.0f;
    const float boxH = padY * 2.0f + headerH + 8.0f * s + lineH * 3.0f + 4.0f * s;

    const float margin = 16.0f * s;
    const float topBase = 44.0f * s;
    const float bottomMargin = 46.0f * s;
    float x = static_cast<float>(canvas->width) - boxW - margin;
    float y = topBase;
    if (g_overlayPosition == "top_left") {
        x = margin;
        y = topBase;
    } else if (g_overlayPosition == "bottom_left") {
        x = margin;
        y = static_cast<float>(canvas->height) - boxH - bottomMargin;
    } else if (g_overlayPosition == "bottom_right") {
        x = static_cast<float>(canvas->width) - boxW - margin;
        y = static_cast<float>(canvas->height) - boxH - bottomMargin;
    }

    const bool dark = canvas->dark != 0;
    const uint32_t shadow = dark ? 0x00000066u : 0x0000002Eu;
    const uint32_t bg = dark ? 0x202027EBu : 0xF7F8FBF0u;
    const uint32_t border = 0x4C8DFF88u;
    const uint32_t titleFg = dark ? 0xF0F1F6FFu : 0x1E2028FFu;
    const uint32_t bodyFg = dark ? 0xB8BDCCFFu : 0x4A5060FFu;
    const uint32_t accent = 0x4C8DFFFF;

    canvas->draw_rect(canvas->ctx, x + 2.0f * s, y + 4.0f * s, boxW, boxH, shadow, 10.0f * s);
    canvas->draw_rect(canvas->ctx, x, y, boxW, boxH, bg, 10.0f * s);
    canvas->draw_rect_outline(canvas->ctx, x, y, boxW, boxH, border, 1.0f * s, 10.0f * s);
    canvas->draw_circle(canvas->ctx, x + padX + 4.0f * s, y + padY + 10.0f * s, 4.0f * s,
                        accent);
    canvas->draw_text(canvas->ctx, x + padX + 16.0f * s, y + padY, title.c_str(), titleSize,
                      titleFg, 1);
    const float dividerY = y + padY + headerH + 2.0f * s;
    canvas->draw_line(canvas->ctx, x + padX, dividerY, x + boxW - padX, dividerY,
                      dark ? 0x3A3F4DFF : 0xD8DCE6FF, 1.0f * s);
    float textY = dividerY + 7.0f * s;
    canvas->draw_text(canvas->ctx, x + padX, textY, line1.c_str(), bodySize, bodyFg, 0);
    textY += lineH;
    canvas->draw_text(canvas->ctx, x + padX, textY, line2.c_str(), bodySize, bodyFg, 0);
    textY += lineH;
    canvas->draw_text(canvas->ctx, x + padX, textY, line3.c_str(), bodySize, bodyFg, 0);
}

const char* const kCommandIds[] = {
    "showcase.workspace_summary", "showcase.spawn_object",
    "showcase.toggle_selected",   "showcase.write_report",
    "showcase.reveal_report",     "showcase.save_all",
    "showcase.toggle_theme",
};

const char* const kEventNames[] = {
    "update",         "selection_changed", "scene_switched", "scene_saved",
    "project_opened", "theme_changed",     "panel_changed",  "config_changed",
    "command",        "editor_closed",
};

int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) {
        return 0;
    }
    g_api = api;
    g_engineVersion = api->engine_version(api->host);

    api->register_command(api->host, kCommandIds[0], "显示工作区摘要并复制到剪贴板",
                          "API 示例", &CommandWorkspaceSummary, nullptr);
    api->register_command(api->host, kCommandIds[1], "场景操作：添加并修改物体",
                          "API 示例", &CommandSpawnObject, nullptr);
    api->register_command(api->host, kCommandIds[2], "切换选中物体可见性",
                          "API 示例", &CommandToggleSelected, nullptr);
    api->register_command(api->host, kCommandIds[3], "生成项目报告文件",
                          "API 示例", &CommandWriteReport, nullptr);
    api->register_command(api->host, kCommandIds[4], "在资源管理器中显示报告文件",
                          "API 示例", &CommandRevealReport, nullptr);
    api->register_command(api->host, kCommandIds[5], "工作区命令：保存全部",
                          "API 示例", &CommandSaveAll, nullptr);
    api->register_command(api->host, kCommandIds[6], "工作区命令：切换亮色/暗色主题",
                          "API 示例", &CommandToggleTheme, nullptr);

    g_eventSubCount = static_cast<int>(sizeof(kEventNames) / sizeof(kEventNames[0]));
    for (int i = 0; i < g_eventSubCount; ++i) {
        g_eventSubs[i] = api->subscribe(api->host, kEventNames[i], &OnEvent, nullptr);
    }
    g_overlaySub = api->register_overlay(api->host, &DrawOverlay, nullptr);

    ReloadSettings();
    RefreshSnapshot();
    g_refreshTimer = static_cast<double>(g_refreshSeconds);
    api->log(api->host, INTRO_LOG_INFO, "API Showcase loaded");
    api->notify(api->host, "API Showcase 插件已加载", 0);
    return 1;
}

void OnUnload() {
    if (g_api) {
        if (g_overlaySub) {
            g_api->unregister_overlay(g_api->host, g_overlaySub);
        }
        for (int i = 0; i < g_eventSubCount; ++i) {
            if (g_eventSubs[i]) {
                g_api->unsubscribe(g_api->host, g_eventSubs[i]);
            }
        }
        for (const char* id : kCommandIds) {
            g_api->unregister_command(g_api->host, id);
        }
    }
    g_api = nullptr;
    g_overlaySub = 0;
    g_eventSubCount = 0;
    for (int& sub : g_eventSubs) {
        sub = 0;
    }
}

const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION,
    sizeof(IntroPluginDescriptor),
    "com.example.api_showcase",
    "API Showcase",
    "1.0.0",
    "Intro Engine",
    "完整示例插件：展示命令、事件、浮层、声明式设置、场景与物体操作、项目文件、工作区命令、主题与剪贴板等主要插件 API。",
    &OnLoad,
    &OnUnload,
};

} // namespace

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}
