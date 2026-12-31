# Intro Engine 插件开发指南

Intro Engine 的插件是**原生 C++ DLL**。编辑器启动时会从插件目录加载已启用的 DLL，插件通过一个纯 C ABI（`src/plugin/intro_plugin_api.h`）与编辑器交互：注册「插件」菜单命令、订阅编辑器事件、在画面上绘制浮层，以及读写当前场景、打开面板、修改主题等。

> 插件运行在编辑器进程内，拥有与编辑器相同的权限。请只安装你信任的插件。

## 1. 插件目录与清单

已安装的插件位于：

```
%LOCALAPPDATA%\IntroEngine\plugins\<插件 id>\
```

启用/禁用状态保存在 `%LOCALAPPDATA%\IntroEngine\plugins.json`。

一个插件文件夹至少包含两个文件：

```
hello_plugin\
  plugin.json        清单
  hello_plugin.dll   入口 DLL
```

`plugin.json` 字段：

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `id` | 是 | 唯一标识，只能包含字母、数字、`.`、`_`、`-`，同时用作安装目录名，例如 `com.example.hello` |
| `name` | 否 | 显示名称，缺省为 `id` |
| `version` | 否 | 版本号，例如 `1.0.0` |
| `author` | 否 | 作者 |
| `description` | 否 | 简介 |
| `entry` | 否 | 入口 DLL 文件名，例如 `hello_plugin.dll`；省略时自动使用目录中第一个 `.dll` |
| `settings` | 否 | 声明式设置项数组，会直接渲染在「个性设置 → 插件」对应插件卡片下方 |

### 1.1 声明设置项（`settings`）

每个设置项是一个对象：

```json
{
  "settings": [
    { "key": "show_overlay", "type": "toggle", "label": "显示角落浮层", "default": true },
    { "key": "title", "type": "text", "label": "浮层标题", "default": "Hello Plugin" },
    {
      "key": "spawn_kind", "type": "select", "label": "生成类型", "default": "cube",
      "options": [
        { "value": "cube", "label": "立方体" },
        { "value": "sphere", "label": "球体" }
      ]
    },
    {
      "key": "batch_size", "type": "number", "label": "每次生成数量",
      "default": 1, "min": 1, "max": 10, "step": 1
    }
  ]
}
```

| 字段 | 说明 |
| --- | --- |
| `key` | 配置键，只能包含字母、数字、`.`、`_`、`-`，最长 64 字符 |
| `type` | `toggle`（开关）/ `select`（下拉选择）/ `text`（文本）/ `number`（数字） |
| `label` | 在设置页显示的标签；缺省为 `key` |
| `default` | 默认值；缺省时开关为 `false`、数字为 `0`、选择为第一个选项、文本为空 |
| `options` | 仅 `select`：`{ "value": "...", "label": "..." }` 数组（也接受纯字符串） |
| `min` / `max` / `step` | 仅 `number`：范围限制与加减步长（默认步长 1） |

设置值以字符串形式保存在插件自己的 `<插件目录>\data.json` 中，与 `config_get` / `config_set` 是同一份存储。玩家在设置页修改变更后，宿主会向已加载的插件派发 `config_changed` 事件；插件启动时应主动读取一次当前值。未加载/已禁用的插件也可以在设置页预先修改设置。

## 2. 最小插件

```cpp
#include "intro_plugin_api.h"

static const IntroHostApi* g_api = nullptr;

static int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) return 0;
    g_api = api;
    api->register_command(api->host, "demo.hello", "打个招呼", "示例",
                          [](void*) {
                              g_api->notify(g_api->host, "你好，Intro Engine！", 0);
                          }, nullptr);
    api->log(api->host, INTRO_LOG_INFO, "demo plugin loaded");
    return 1;
}

static void OnUnload() { g_api = nullptr; }

static const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION,      // api_version
    sizeof(IntroPluginDescriptor), // struct_size
    "com.example.demo",            // id
    "Demo",                        // name
    "1.0.0",                       // version
    "Your Name",                   // author
    "最小示例插件",                 // description
    &OnLoad,
    &OnUnload,
};

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}
```

要点：

- 必须导出 C 函数 `const IntroPluginDescriptor* intro_plugin_entry()`。
- `intro_plugin_api.h` 是自包含头文件，插件只需要它和 C++ 编译器。
- 描述符里的字符串必须使用 UTF-8，并且在 DLL 生命周期内保持有效（字符串字面量最合适）。
- `on_load` 返回 `1` 表示加载成功，返回 `0` 表示拒绝加载（插件仍保持安装状态并标记为「加载失败」）。
- 所有回调（命令、事件、浮层绘制）都在编辑器主线程执行。`on_load` 时编辑器可能尚未打开场景，此时场景相关函数返回空值或失败是正常现象。

## 3. 构建 DLL

在 **x64 Native Tools / Developer Command Prompt for Visual Studio** 中，进入插件源码目录执行：

```bat
cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 hello_plugin.cpp /I ..\..\..\src\plugin /Fe:hello_plugin.dll
```

或者把 `src/plugin/intro_plugin_api.h` 复制到插件目录，用你自己的 `CMakeLists.txt` / Visual Studio 工程编译为 x64 Release DLL。仓库自带完整示例：`examples/plugins/hello_plugin/`（含 `build.bat`）。

## 4. 安装插件

打开编辑器：**编辑 → 个性设置 → 插件**。

- **从磁盘安装**：点击后选择包含 `plugin.json` 的文件夹。若选择的是上层文件夹，会递归查找最浅层的 `plugin.json`。
- **从 GitHub 安装**：输入 `owner/repo`、`https://github.com/owner/repo` 或 `owner/repo@branch`，点击「从 GitHub 安装」。
  - 仓库输入框支持完整的文本编辑操作：鼠标点击/拖拽选择、双击选词、三击全选、`Shift` + 方向键/`Home`/`End` 扩展选区、`Ctrl` + 方向键按词移动、`Ctrl+A/C/X/V`、`Delete`、`Backspace`、右侧 `×` 清空按钮，以及右键菜单（剪切/复制/粘贴/全选/清空）。
  - 仓库根目录（或浅层子目录）需要包含 `plugin.json` 和编译好的入口 DLL。
  - 勾选「使用国内镜像」时，会优先通过 `https://ghfast.top/`、`https://gh-proxy.com/` 下载仓库 zip，失败后再直连 GitHub；分支依次尝试 `main`、`master`。
  - 下载在后台线程进行，完成后自动解压、安装并重新扫描插件列表。
- 已安装插件可随时**启用 / 禁用**（禁用会立即卸载 DLL）或**卸载**（卸载会删除插件目录）。

安装完成后，插件的命令会出现在编辑器菜单栏的 **插件** 菜单中（显示格式：`分类 · 命令名`），启用/禁用后菜单即时更新。

## 5. Host API 参考

`IntroHostApi` 中所有函数的第一个参数都是 `host`（`api->host`）。返回标记为「由调用方释放」的字符串必须用 `api->free_string(api->host, ptr)` 释放。

### 5.1 日志与身份

| 函数 | 说明 |
| --- | --- |
| `log(host, level, message)` | 写入日志，`level` 为 `INTRO_LOG_INFO` / `INTRO_LOG_WARN` / `INTRO_LOG_ERROR` |
| `engine_version(host)` | 编辑器版本字符串（无需释放） |
| `app_data_dir(host)` | `%LOCALAPPDATA%\IntroEngine`（无需释放） |
| `plugin_dir(host)` | 当前插件所在目录（无需释放） |
| `project_root(host)` | 当前打开项目的根目录，无编辑器时为空串（无需释放） |
| `panels_json(host)` | 当前面板列表，格式如 `3:scene,4:code`（由调用方释放） |

### 5.2 扩展点：命令、事件与浮层

| 函数 | 说明 |
| --- | --- |
| `register_command(host, id, label, category, callback, userdata)` | 注册「插件」菜单命令，成功返回 1；插件卸载时自动移除 |
| `unregister_command(host, id)` | 手动移除命令 |
| `invoke_command(host, id)` | 调用任意已注册命令（包括其他插件的命令） |
| `subscribe(host, event_name, callback, userdata)` | 订阅事件，返回订阅 id（>0），卸载时自动清理 |
| `unsubscribe(host, id)` | 取消订阅 |
| `register_overlay(host, callback, userdata)` | 注册每帧绘制的浮层，返回订阅 id |
| `unregister_overlay(host, id)` | 移除浮层 |

事件回调签名为 `void callback(void* userdata, const char* event_name, const char* payload_json)`。`payload_json` 仅在回调期间有效，需要保留请自行复制。

| 事件名 | payload 示例 | 触发时机 |
| --- | --- | --- |
| `update` | `{"dt":0.016,"time":12.3}` | 编辑器每一帧 |
| `selection_changed` | `{"panel":3,"object":12}` | 活动场景的当前选中物体变化 |
| `scene_switched` | `{"panel":3,"path":"scenes/main.iscene"}` | 活动场景文件切换 |
| `scene_saved` | `{"panel":3,"path":"scenes/main.iscene"}` | 活动场景保存完成（从未保存变为已保存） |
| `project_opened` | `{"project_root":"D:/proj"}` | 编辑器绑定项目 |
| `theme_changed` | `{"mode":"dark"}` | 主题切换（`system` / `light` / `dark`） |
| `panel_changed` | `{"panel":4,"type":"code"}` | 活动面板切换；`type` 为 `scene` / `code` / `explorer` / `material` |
| `config_changed` | `{"plugin":"com.example.hello","key":"title","value":"Hi"}` | 设置页修改了插件设置，或插件调用 `config_set` |
| `command` | `{"id":"hello.spawn_cube"}` | 某个已注册命令被触发 |
| `editor_closed` | `{}` | 编辑器窗口关闭、插件解绑前 |

### 5.3 场景访问（活动场景编辑器面板）

| 函数 | 说明 |
| --- | --- |
| `scene_get_json(host)` | 返回完整场景文档 JSON（与 `.iscene` 文件同格式），无打开的 Scene 编辑器时返回 `nullptr`；由调用方释放 |
| `scene_set_json(host, json, undo_label)` | 解析 JSON 并整体替换活动场景，作为一次可撤销编辑；成功返回 1 |
| `scene_open(host, path)` | 打开或聚焦场景文件，相对路径基于项目根目录；返回面板 id 或 -1 |
| `scene_save(host)` | 保存活动场景及其 `.iscene` 文件；成功返回 1 |
| `scene_add_object(host, kind, parent_object_id, name)` | 添加物体（可撤销），返回新物体 id 或 -1 |
| `scene_delete_object(host, object_id)` | 删除物体（可撤销），成功返回 1 |
| `selection_get_json(host)` | 返回 `{"panel":id,"active_object":id,"selected":[ids],"scene_path":"..."}`；由调用方释放 |
| `scene_list_objects_json(host)` | 返回物体摘要数组：`id`、`name`、`type`、`collection`、`parent`、`visible`、`components`；无场景返回 `nullptr`；由调用方释放 |
| `scene_get_object_json(host, object_id)` | 返回单个物体的完整序列化 JSON；找不到返回 `nullptr`；由调用方释放 |
| `scene_set_object_json(host, object_id, json, undo_label)` | 用给定物体 JSON 替换指定物体（保留 id，缺失的 `name`/`collection` 沿用旧值），作为一次可撤销编辑；成功返回 1 |
| `scene_add_component(host, object_id, component_name)` | 给物体添加内置组件（可撤销），成功返回 1 |
| `scene_remove_component(host, object_id, component_name)` | 移除物体上的内置组件（可撤销），成功返回 1 |
| `scene_rename_object(host, object_id, new_name)` | 重命名物体（可撤销），成功返回 1 |
| `scene_select_object(host, object_id)` | 在活动场景编辑器中选中单个物体，成功返回 1 |

`kind` 支持：`empty`、`cube`、`sphere`、`plane`、`circle`、`ring`、`cylinder`、`cone`、`light`、`camera`、`ui_panel`。`parent_object_id` 传 `-1` 表示放到场景根集合；`name` 传 `nullptr` 或 `""` 使用默认命名。添加/删除后会自动选中新物体。

组件名支持（忽略大小写、空格、`_`、`-`）：`Transform`、`Mesh`、`MeshRenderer`、`Light`、`Camera`、`UIImage`、`UIText`、`UIButton`、`UICheckbox`、`UISlider`、`UIInputField`、`UIPanel`、`Collider`、`Rigidbody`。返回值与错误原因可通过日志查看。

### 5.4 项目文件与编辑器状态

| 函数 | 说明 |
| --- | --- |
| `project_info_json(host)` | 项目信息：`root`、`name`、`default_scene`、`fixed_timestep`、`scene_count`；无项目返回 `nullptr`；由调用方释放 |
| `project_list_files_json(host, subdir, recursive)` | 列出项目内文件：`[{"path":"scripts/Main.cpp","dir":false,"size":123}]`；`subdir` 可传 `""`，`recursive != 0` 递归（最多 4000 项）；由调用方释放 |
| `project_read_text_file(host, path)` | 读取项目内 UTF-8 文本文件（≤ 4 MiB）；越出项目目录或失败返回 `nullptr`；由调用方释放 |
| `project_write_text_file(host, path, text)` | 写入项目内 UTF-8 文本文件（≤ 8 MiB），自动创建父目录；路径必须在项目目录内；成功返回 1 |
| `project_reveal_path(host, path)` | 在 Windows 资源管理器中定位项目内文件/文件夹；存在返回 1 |
| `workspace_state_json(host)` | 工作区状态快照：活动面板、面板列表、场景信息、代码编辑器信息；由调用方释放 |

`workspace_state_json` 结构示例：

```json
{
  "project_root": "D:/MyProject",
  "active_panel": 3,
  "active_panel_type": "scene",
  "panels": [{ "id": 3, "type": "scene", "title": "main.iscene" }],
  "scene": { "panel": 3, "path": "scenes/main.iscene", "dirty": false,
             "selected": [1], "active_object": 1, "object_count": 5 },
  "code": null
}
```

### 5.5 编辑器 / 工作区命令与主题

| 函数 | 说明 |
| --- | --- |
| `workspace_command(host, command, arg)` | 执行编辑器命令，成功返回 1 |
| `notify(host, message, is_error)` | 显示编辑器通知（`is_error != 0` 时使用错误样式） |
| `theme_get_json(host)` | 当前主题 JSON：`mode`、`dark`、`accent`、`text`、`content_bg` 等颜色十六进制值；由调用方释放 |

`workspace_command` 支持的命令：

| command | arg | 说明 |
| --- | --- | --- |
| `save_all` | — | 保存所有文件 |
| `save_scene` | — | 保存活动场景 |
| `save_active_code` | — | 保存当前代码编辑器标签页 |
| `undo` / `redo` | — | 撤销 / 重做活动场景 |
| `compile_scripts` | — | 编译项目脚本 |
| `run_project` | — | 运行项目 |
| `open_code` | 文件路径（相对项目根） | 在代码编辑器中打开文件 |
| `open_scene` | 场景路径（相对项目根） | 打开场景文件 |
| `open_panel` | `explorer` / `code` / `scene` / `material` | 打开对应面板 |
| `set_theme` | `system` / `light` / `dark` | 切换编辑器主题 |
| `notify` | 文本 | 写入日志 |

### 5.6 配置与剪贴板

| 函数 | 说明 |
| --- | --- |
| `config_get(host, key)` | 读取插件配置，不存在返回 `nullptr`；由调用方释放 |
| `config_set(host, key, value)` | 写入并持久化到 `<插件目录>\data.json`，并派发 `config_changed` |
| `clipboard_get(host)` | 读取系统剪贴板文本；由调用方释放 |
| `clipboard_set(host, text)` | 写入系统剪贴板 |
| `free_string(host, text)` | 释放由 Host API 返回的字符串 |

### 5.7 浮层绘制（`IntroCanvas`）

`register_overlay` 注册的回调每帧收到 `IntroCanvas*`。画布坐标和尺寸均为**帧缓冲像素**，使用 `canvas->scale`（DPI 缩放）把 DIP 换算为像素。颜色格式为 `0xRRGGBBAA`。画布指针仅在回调期间有效，不要保存。

| 成员 | 说明 |
| --- | --- |
| `width`, `height` | 帧缓冲尺寸（像素） |
| `scale` | DPI 缩放 |
| `dark` | 当前是否为深色主题 |
| `draw_rect(ctx, x, y, w, h, rgba, radius)` | 填充圆角矩形 |
| `draw_rect_outline(ctx, x, y, w, h, rgba, thickness, radius)` | 圆角矩形描边 |
| `draw_text(ctx, x, y, utf8, size, rgba, bold)` | 绘制 UTF-8 文本，`(x, y)` 为行框左上角，`size` 为字体像素高度，`bold != 0` 使用粗体 |
| `draw_line(ctx, x1, y1, x2, y2, rgba, thickness)` | 线段 |
| `draw_circle(ctx, cx, cy, radius, rgba)` | 实心圆 |
| `measure_text(ctx, utf8, size, bold)` | 测量文本宽度（像素） |

所有绘制函数的第一个参数都是 `canvas->ctx`。

## 6. 完整示例

仓库提供两个可直接构建安装的插件示例：

### 6.1 `examples/plugins/hello_plugin/`（入门）

- 在 `plugin.json` 中声明 `show_overlay`（开关）、`title`（文本）、`spawn_kind`（选择）、`batch_size`（数字）四个设置项；
- 订阅 `update`、`selection_changed`、`theme_changed`、`config_changed` 事件；
- 在 `config_changed` 回调里即时重新读取设置；
- 注册「示例 · 添加测试物体」命令，按 `batch_size` 调用 `scene_add_object` 生成所选类型的物体；
- 注册右上角状态浮层，根据主题切换配色，并可通过设置页开关；
- 使用 `config_get` / `config_set` 持久化累计生成数量；
- 使用 `notify`、`log`、`theme_get_json`。

### 6.2 `examples/plugins/api_showcase/`（主要 API 巡览）

`api_showcase.cpp` 演示了大部分插件 API，适合作为新插件的起点：

- 在 `plugin.json` 声明 6 个设置项（开关/文本/选择/数字），并在 `config_changed` 中即时生效；
- 注册 7 个「API 示例」菜单命令：
  - **显示工作区摘要并复制到剪贴板**：调用 `workspace_state_json`、`project_info_json`、`selection_get_json`、`theme_get_json`、`panels_json`、`clipboard_set`、`log`、`notify`；
  - **场景操作：添加并修改物体**：调用 `scene_add_object`、`scene_select_object`、`scene_rename_object`、`scene_add_component`、`scene_get_object_json` / `scene_set_object_json`（可撤销标签）、`scene_list_objects_json`；
  - **切换选中物体可见性**：读取选中物体 JSON，修改 `visible` 后通过 `scene_set_object_json` 写回；
  - **生成项目报告文件**：调用 `project_list_files_json`、`project_write_text_file`、`project_read_text_file`、`clipboard_set`；
  - **在资源管理器中显示报告文件**：调用 `project_reveal_path`；
  - **工作区命令：保存全部**：调用 `workspace_command("save_all", nullptr)`；
  - **工作区命令：切换亮色/暗色主题**：调用 `workspace_command("set_theme", ...)`。
- 订阅 `update`、`selection_changed`、`scene_switched`、`scene_saved`、`project_opened`、`theme_changed`、`panel_changed`、`config_changed`、`command`、`editor_closed` 事件；
- 绘制可切换四角位置的 DPI 感知状态浮层，使用 `draw_rect`、`draw_rect_outline`、`draw_line`、`draw_circle`、`draw_text`、`measure_text`；
- 使用 `config_get` / `config_set` 持久化命令次数与物体序号。

构建后在「个性设置 → 插件 → 从磁盘安装」选择对应示例文件夹即可体验；插件卡片下方会显示其声明的设置控件。

## 7. 注意事项与排错

- **加载失败**：插件列表中会显示错误原因。常见原因：DLL 不是 x64、缺少 `plugin.json`、`api_version` 不匹配、`on_load` 返回 0、入口 DLL 名与 `entry` 不一致。
- **无法卸载**：确认插件没有在编辑器外部被占用；卸载时编辑器会先调用 `on_unload` 并释放 DLL。
- **场景操作无效**：需要先在编辑器中打开至少一个场景编辑器面板；否则 `scene_*`、`selection_get_json` 会返回 `nullptr` / `-1` / `0`。
- **API 版本**：当前为 `INTRO_PLUGIN_API_VERSION = 2`，旧版 API 1 编译的 DLL 会被拒绝加载，请用最新 `intro_plugin_api.h` 重新编译。
- **声明式设置不生效**：检查 `plugin.json` 的 `settings` 数组格式；`key` 只能包含字母、数字、`.`、`_`、`-`，`type` 必须是 `toggle` / `select` / `text` / `number`，`select` 必须提供非空 `options`。修改清单后卸载并重新安装插件（或重启编辑器）即可重新扫描。
- **线程**：Host API 只能在主线程调用（命令、事件、浮层回调以及 `on_load`/`on_unload` 都在主线程）。如需网络或耗时任务，请自行创建工作线程，完成后把结果投递回主线程（例如在 `update` 里轮询）。
- **GitHub 安装**：仓库里的插件必须是已编译好的 DLL + `plugin.json`；编辑器不会自动编译源码。若仓库把插件放在子目录（如 `plugins/hello/plugin.json`），安装器会自动定位最浅层的 `plugin.json`。
- **国内镜像**：默认勾选「使用国内镜像」，依次尝试 `https://ghfast.top/` 和 `https://gh-proxy.com/` 代理 GitHub 的 codeload 压缩包地址；取消勾选后直接访问 GitHub。
