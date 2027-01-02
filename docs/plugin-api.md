# Intro Engine 插件开发指南（API v3）

Intro Engine 的插件是**原生 C++ DLL**。编辑器启动时加载已启用、已信任的 DLL，插件通过纯 C ABI（`src/plugin/intro_plugin_api.h`）与编辑器交互。

> 插件运行在编辑器进程内，拥有与编辑器相同的权限。请只安装并信任你了解的插件。

> **v3 破坏性变更**：移除了「插件」菜单、`register_command`、CPU 浮层（`IntroCanvas` / `register_overlay`）。旧版 API 2 编译的 DLL 会被拒绝加载，请用最新头文件重新编译。

## 1. 插件目录、清单与信任

插件位于 `%LOCALAPPDATA%\IntroEngine\plugins\<id>\`，启用/信任状态在 `%LOCALAPPDATA%\IntroEngine\plugins.json`。

`plugin.json` 字段：

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `id` | 是 | 唯一标识，只含字母、数字、`.`、`_`、`-` |
| `name` / `version` / `author` / `description` | 否 | 显示信息 |
| `entry` | 否 | 入口 DLL；省略取目录中第一个 `.dll` |
| `themes` | 否 | 预先声明的主题数组：`{ "id", "label", "baseMode": "dark"\|"light", "colors": { ... } }`。即使插件 DLL 尚未加载，主题也会出现在「个性设置 → 外观」 |
| `settings` | 否 | 声明式设置项：`toggle` / `select` / `text` / `number`，渲染在「个性设置 → 插件」；值存于插件目录的 `data.json`，与 `config_get` / `config_set` 同一份存储 |
| `thirdParty` | 否 | 默认 **true**；只有显式写 `"thirdParty": false` 才视为引擎自带插件 |

**第三方插件需要信任**：`thirdParty` 不为 `false` 的插件安装后默认禁用，并在插件卡片显示红色「第三方插件 · 需要信任」。点击「信任并启用」后才会加载。之后可在卡片上禁用/启用；重新安装/卸载会清除信任。可信状态由用户操作决定，插件无法自行授予。

## 2. 最小插件

```cpp
#include "intro_plugin_api.h"

static const IntroHostApi* g_api = nullptr;

static void SayHi(void*) {
    g_api->notify(g_api->host, "你好，Intro Engine！", 0);
}

static int OnLoad(const IntroHostApi* api) {
    if (!api || api->api_version != INTRO_PLUGIN_API_VERSION) return 0;
    g_api = api;
    api->register_menu(api->host, "com.example.demo", "示例", 100);
    api->menu_add_item(api->host, "com.example.demo", "hi", "打招呼", 10, nullptr,
                       &SayHi, nullptr);
    return 1;
}

static void OnUnload() { g_api = nullptr; }

static const IntroPluginDescriptor kDescriptor = {
    INTRO_PLUGIN_API_VERSION, sizeof(IntroPluginDescriptor),
    "com.example.demo", "Demo", "1.0.0", "Your Name", "最小示例",
    &OnLoad, &OnUnload,
};

extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry() {
    return &kDescriptor;
}
```

必须导出 `intro_plugin_entry()`；所有回调都在编辑器主线程执行。卸载时自动清理菜单、菜单项、快捷键、面板类型、事件订阅；已注册的插件主题会保留在主题列表中（定义会缓存），重新加载插件时再次注册即可恢复。

构建示例（x64 Native Tools）：在示例目录执行 `build.bat`，或

```bat
cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 hello_plugin.cpp /I ..\..\..\src\plugin /Fe:hello_plugin.dll
```

## 3. 菜单（API 3 新）

没有隐式的「插件」菜单。内置顶级菜单 id：`file`、`edit`、`run`、`project`、`view`。内置项 id：

| 菜单 | 项 id |
| --- | --- |
| `file` | `add`、`save`、`package` |
| `edit` | `undo`、`redo`、`history`、`search`、`settings`、`project-settings` |
| `run` | `compile`、`run` |
| `project` | `project-settings` |
| `view` | `explorer`、`code`、`scene`、`material` |

```c
int register_menu(host, menu_id, label, order);          // 新建插件自有顶级菜单
int unregister_menu(host, menu_id);
int menu_add_item(host, menu_id, item_id, label, order, shortcut_id, callback, userdata);
int menu_remove_item(host, menu_id, item_id);            // 只移除本插件加的项
int menu_set_item_visible(host, menu_id, item_id, visible); // 显示/隐藏任意内置项或本插件项
```

- 插件项追加在内置项之后，按 `order` 排序（同 order 按 id）。
- `shortcut_id` 传已注册快捷键 id 时，菜单项右侧显示其当前绑定文本。
- 某个菜单的全部项被隐藏后该菜单仍会保留（空菜单）。
- 菜单模型每次布局都从 `PluginManager` 重建，启用/禁用/卸载后立即反映到运行中的编辑器页面（无需重启）。

## 4. 快捷键（API 3 新）

```c
int register_shortcut(host, id, label, category, default_binding, callback, userdata);
int unregister_shortcut(host, id);
int set_shortcut_binding(host, id, binding);
char* shortcut_binding(host, id);  // 由调用方 free_string
```

- `default_binding` 语法如 `Ctrl+Shift+B`、`F5`、`Ctrl+Alt+N`。
- 注册项自动出现在「个性设置 → 快捷键」的末尾，按 `category` 字符串分组，右侧按键按钮像内置项一样可点击重绑；重绑与「恢复默认」都会写入 `%LOCALAPPDATA%\IntroEngine\shortcuts.json` 的 `pluginShortcuts` 段。
- 触发时先派发 `shortcut` 事件（payload `{"id":"..."}`），再调用回调。仅在编辑器页面空闲（无打开菜单/模态/行内编辑）时匹配。
- 冲突：用户重绑时会阻止与任何内置快捷键或另一插件快捷键相同；插件调用 `set_shortcut_binding` 只校验格式，不检测冲突。
- 插件卸载时不删除 `shortcutPlugins` 中保存的用户绑定；下次注册同一 id 会恢复用户设置。

## 5. 自定义主题（API 3 新）

```c
int register_theme(host, theme_id, label, base_mode, colors_json); // base_mode: "dark" | "light"
int update_theme(host, theme_id, label, colors_json);
int unregister_theme(host, theme_id);
```

- 主题出现在「个性设置 → 界面」内置三选项下方，标记为「插件主题」，可点击选中；`workspace_command("set_theme", theme_id)` 也能切换。当前选择保存在 `appearance.json` 的 `themeMode` 字段（值即主题 id），重启后恢复。
- 起始页「设置」页同样列出并应用插件主题；主题选择与「语言」（English / 简体中文）在起始页与主引擎之间实时同步，语言也保存在 `appearance.json` 的 `language` 字段。
- 界面页会列出**所有已安装插件**的主题：当前已加载插件注册的主题排在前面，其余来自插件缓存（曾由 `register_theme` 注册的主题）和 `plugin.json` 的 `themes` 声明。因此禁用、未信任或尚未加载的插件不会让它的主题从列表消失；主题较多时列表可滚轮滚动。
- `register_theme` / `update_theme` 的定义会自动写入宿主缓存，`unregister_theme` 和卸载插件会清除对应缓存条目；插件清单中声明的主题在该插件加载后会被运行时注册的同 id 主题覆盖。
- 主题 id 不得是 `system`/`light`/`dark`；从该插件的 `id` 命名空间起名更安全。
- `colors_json` 是 `{ "key": "#RRGGBB" | "#RRGGBBAA" }` 对象，全部颜色可省略，缺省继承 `base_mode` 的内置调色板。

颜色键（Theme 字段的 snake_case）：

- 基础：`window_bg` `content_bg` `nav_bg` `divider` `text` `text_dim` `text_faint` `accent` `accent_hover` `accent_pressed` `accent_text` `nav_hover` `nav_selected_bg` `nav_selected_text` `nav_selected_icon`
- 输入/列表：`field_bg` `field_border` `field_border_focus` `header_bg` `header_text` `row_hover` `row_separator` `star_idle` `star_active` `shadow` `scroll_thumb` `overlay`
- 菜单/对话框：`menu_bg` `menu_border` `menu_hover` `dialog_bg` `dialog_border` `danger`
- 编辑器/代码：`editor_bg` `code_bg` `code_gutter_bg` `code_line_highlight` `code_selection` `code_tab_bar_bg` `code_tab_active_bg` `code_tab_hover_bg` `code_status_bg` `code_status_text`
- 语法高亮：`syntax_text` `syntax_keyword` `syntax_string` `syntax_number` `syntax_comment` `syntax_function` `syntax_type` `syntax_punctuation` `syntax_heading` `syntax_link` `syntax_tag` `syntax_attribute` `syntax_property`

`theme_get_json` 现在返回当前生效主题（含自定义主题）的 `mode`、`dark`、`accent`、`text`、`content_bg`、`code_bg`、`syntax_keyword`、`syntax_string`、`syntax_comment` 等字段。

## 6. 可停靠面板与 Vulkan（API 3 新，替代浮层）

```c
int register_panel_type(host, type_id, title, draw_callback, userdata);
int unregister_panel_type(host, type_id);
int open_panel(host, type_id, activate);   // 返回工作区面板 id，失败 -1
int panel_close(host, panel_id);
int panel_set_title(host, panel_id, title);
int panel_activate(host, panel_id);
```

- 面板打开在工作区的分栏树里，与场景/代码/材质/资源管理器面板同级：可拖动、分栏、关闭；标题栏由宿主绘制，右上角有关闭按钮。
- `draw_callback` 签名为 `void (*)(void* userdata, IntroPanelFrame* frame)`，**每个编辑器帧在主线程调用一次**，位置在宿主 UI 的 render pass 内、基础面板 UI 之后、菜单/弹出菜单/对话框等宿主覆盖层之前，`vkCmdEndRenderPass` 也在这之后。宿主会在回调返回后重新绑定自己的管线状态，因此顶部菜单、右键菜单、属性下拉、代码补全、材质弹窗和模态对话框都会盖在插件面板内容之上。
- 插件用 `frame->command_buffer` 记录自己的 Vulkan 绘制命令。必须使用与 `frame->render_pass` 兼容的管线（`format` / `sample_count` / `framebuffer_*`）；用 `vkCmdSetViewport` / `vkCmdSetScissor` 把绘制限制在 `x/y/width/height`（面板内容区，帧缓冲像素，不含标题栏）。宿主每帧会重新绑定自己的状态。
- 句柄以 `uint64_t` 传递；包含 `<vulkan/vulkan.h>` 后 cast 回 `VkInstance` / `VkDevice` / `VkCommandBuffer` 等。`IntroPanelFrame` 还给出 `instance`、`physical_device`、`device`、`graphics_queue`、`graphics_queue_family`、`frame_index`、`scale`、`time`、`dt`、`dark`。
- 输入快照：`mouse_x/mouse_y`（相对内容区左上角的 DIP）、`buttons`（bit0 左/bit1 右/bit2 中；held / pressed / released 各一）、`wheel_y`、`keys_pressed` / `keys_held`（GLFW 键码）、`chars`（Unicode 码点）、`focused`（是否为当前活动面板）。数组仅在回调期间有效。
- 生命周期事件通过 `subscribe` 获得：`plugin_panel_opened`、`plugin_panel_closed`（payload 含 `panel`、`type`；事件名为 v3 当前实现）；插件卸载会关闭其全部面板。
- 每个 `open_panel` 调用都会新建一个实例（不合并已有实例）。
- 示例见 `examples/plugins/hello_plugin/hello_plugin.cpp` 的 `DrawHelloPanel`（只计数，不包含管线代码）。

## 7. 物体分类与物体类型（API 3 新）

```c
int register_object_category(host, category_id, label, order);
int unregister_object_category(host, category_id);
int register_object_type(host, type_id, label, category_id, template_json, order);
int unregister_object_type(host, type_id);
```

- 类型必须先放在已注册的插件分类中；id 不能与内置物体种类（`empty` `cube` `sphere` `plane` `circle` `ring` `cylinder` `cone` `light` `camera` `ui_panel`）重名。
- `template_json` 是普通 `.iscene` 物体 JSON（`transform`、`components`、`mesh`、`meshRenderers`、`light`、`camera`……），不需要 `id`。
- `scene_add_object(host, type_id, parent_id, name)` 可用插件类型创建：宿主先建空物体，再用模板替换对象字段，`type` 保持为 type_id，最终作为一次可撤销编辑。`.iscene` 会原样保存/读取该自定义 `type` 字符串。
- 插件分类自动追加到大纲「添加物体」菜单和场景「添加物体」菜单末尾（最多显示 8 个分类，每分类最多 8 个类型）；点选分类弹出该分类的类型列表，点击类型即按模板在目标集合中创建并选中，记一次撤销历史。若通过菜单添加，`template_json` 的 `name` 或宿主默认命名生效。
- 插件也可以注册可复用「组件」（带字段与脚本式更新回调）；见下方「插件组件」一节。

## 8. 宿主拦截钩子（API 3 新）

```c
typedef int (*IntroHostHookCallback)(void* userdata, const char* hook_name,
                                     const char* payload_json, char* result_json,
                                     uint32_t result_capacity);
int register_host_hook(host, name, priority, callback, userdata);
int unregister_host_hook(host, name, callback, userdata);
```

- 钩子按 `priority` 升序（同值按注册顺序）串行执行；每个回调收到上一个回调产生的 JSON payload。返回 1 并往 `result_json`（容量 `INTRO_HOST_HOOK_RESULT_CAPACITY` = 16384 字节）写入 JSON，就把修改后的 payload 传给下一个钩子；返回 0 表示不修改。
- **`explorer.before_action`**：文件资源管理器启动一个操作前触发。payload：`{"panel":id,"action":"new_file"|"new_folder"|"copy"|"cut"|"paste"|"rename"|"delete"|"refresh"|"edit_root","paths":[...]}`。返回 `{"cancel":true}` 可取消内置操作（例如禁止删除某些扩展名的文件）。目前只能取消，不能改写操作参数。
- **`file_picker.before_accept`**：内置文件/文件夹选择窗口点「确定」时触发。payload：`{"mode":"Folder"|"SceneFile"|"TextureFile"|"ImageFile"|"MaterialFile"|"FontFile","root":"...","path":"..."}`。返回 `{"cancel":true}` 拒绝选择；返回 `{"path":"..."}` 可替换路径，随后仍走原有类型与存在性校验。
- 这些钩子是「拦截/否决/改写这个操作」级别，不能整体替换内置面板的绘制或内容；文件选择器目前只支持接受时改写/否决，不支持改写浏览列表。
- 回调中的 JSON 必须是合法对象；解析失败时宿主忽略该钩子的修改。插件卸载时自动移除其全部钩子。

示例（禁止资源管理器删除 `.iscene` 文件）：

```cpp
static int GuardScenes(void* userdata, const char* hook, const char* payloadJson,
                       char* result, uint32_t capacity) {
    if (std::strcmp(hook, "explorer.before_action") != 0) return 0;
    if (!std::strstr(payloadJson, "\"action\":\"delete\"")) return 0;
    if (!std::strstr(payloadJson, ".iscene")) return 0;
    std::snprintf(result, capacity, "{\"cancel\":true}");
    return 1;
}
// OnLoad: api->register_host_hook(api->host, "explorer.before_action", 0, &GuardScenes, nullptr);
```

## 9. 插件组件（API 3 新，脚本式）

```c
typedef int (*IntroPluginComponentUpdateCallback)(void* userdata, int object_id,
        const char* component_id, const char* fields_json, float dt,
        char* result_json, uint32_t result_capacity);
typedef struct IntroPluginComponentCallbacks {
    uint32_t struct_size; // sizeof(IntroPluginComponentCallbacks)
    IntroPluginComponentUpdateCallback update;
    void (*start)(void* userdata, int object_id, const char* component_id);
    IntroPluginComponentUpdateCallback fixed_update;
    void (*destroy)(void* userdata, int object_id, const char* component_id,
                    const char* fields_json);
    void (*physics_event)(void* userdata, int object_id, const char* component_id,
                          const char* fields_json, int event, int other_object_id);
} IntroPluginComponentCallbacks;
int register_component(host, component_id, label, fields_json, update_callback, userdata);
int register_component_ex(host, component_id, label, fields_json, callbacks, userdata);
int unregister_component(host, component_id);
int scene_add_plugin_component(host, object_id, component_id);
int scene_remove_plugin_component(host, object_id, component_id);
```

- `register_component_ex` 是追加在 `IntroHostApi` 末尾的新入口（原有字段偏移不变，旧插件 DLL 无需重编）。`callbacks->struct_size` 必须为 `sizeof(IntroPluginComponentCallbacks)`；除 `update` 外的回调都可为 `nullptr`。`fixed_update` 与 `update` 一样接收当前字段 JSON 并可写回修改后的字段；`destroy` 在组件实例销毁/场景切换/退出时调用；`physics_event` 的 `event` 为 0..2 碰撞进入/停留/离开、3..5 触发进入/停留/离开，`other_object_id` 为另一个物体 id。

- **字段定义**：`fields_json` 是最多 32 项的 JSON 数组：`{"name":"speed","type":"float","default":1.5}`。支持 `float`、`int`、`bool`、`vector2`、`vector3`、`vector4`、`string`、`gameobject`；默认值按类型写数字 / 布尔 / 字符串 / 数字数组。`gameobject` 的值为场景物体 id（整数），默认 `-1` 表示未指定。
- **添加/移除**：`scene_add_plugin_component` 往活动场景的指定物体追加一个实例（一次可撤销编辑）；`scene_remove_plugin_component` 移除该物体上所有该类型实例。重复调用添加会得到多个独立实例。
- **检查器卡片**：实例按「脚本组件」同款卡片显示在场景检查器中（标题为组件 id，字段可编辑、右侧 × 可移除），无需额外代码。字段编辑、撤销/重做、场景保存都走已有脚本组件通道。
- **添加组件下拉框**：`register_component` 成功后，组件会追加在检查器「＋ 添加组件」选择器的内置条目之后，显示 `label`，并可按 `label` 或 `component_id` 搜索。点击（或按 Enter）走与 `scene_add_plugin_component` 相同的可撤销添加路径并立即生成检查器卡片；该物体已有同类实例时条目禁用并提示「已有」。条目超过一屏（16 行）时可用鼠标滚轮滚动；搜索会匹配全部已注册组件，不受可见窗口限制。
- **场景序列化**：实例保存在 `.iscene` 的 `scripts` 数组里，`path` 为 `@plugin/<component_id>`、`class` 为组件 id，字段值照常保存/读取。
- **生命周期（更新回调）**：编辑器每个主窗口帧对**每个打开的 Scene 编辑器**里的每个实例调用一次 `update`（主线程）。`fields_json` 是当前字段值对象。返回 0 表示不修改；返回 1 并在 `result_json`（≤16384 字节）写入同名字段的 JSON 对象（如 `{"phase":12.5}`），宿主把匹配类型的值写回实例并标脏场景（不新增撤销历史、不保存到磁盘，等待正常保存）。`dt` 为该帧秒数。
- **独立播放器与打包游戏**：插件组件和脚本组件一样在运行时生效。运行项目时播放器按同样顺序执行 Start / FixedUpdate / Update / 物理回调 / Destroy；`fields_json` 的写回直接更新实例参数。打包（Windows x64）会自动把项目场景用到的插件组件所属插件目录复制到包的 `plugins/<plugin_id>/`，打包后的游戏从该目录加载这些插件，无需用户本机安装。通过编辑器启动的 `--run` 则使用本机已启用/信任的插件。`scripts` 中 `@plugin/` 路径仍不会进入脚本编译器（插件 DLL 提供逻辑）。
- **脚本读写插件组件参数**：脚本可用 `GetComponent<IE::PluginComponent>("<component_id>")` 或 `GetComponentByName("<component_id>")` / `GetPluginComponent("<component_id>")` 取得运行时实例，并通过 `IE::PluginComponent` 的类型化 `GetFloat/SetFloat/GetInt/SetInt/GetBool/SetBool/GetVector2/3/4/.../GetString/SetString` 或 `GetField/SetField` 读写参数；也可以继续使用 `GameObject::GetFloat/SetFloat` 等以 `component_id` 为组件名的字段接口。脚本写入的值会在下一次插件回调的 `fields_json` 中出现，插件回调写回的值也立即可被脚本读到（仅运行时内存，不回写 `.iscene`）。
- 卸载插件会注销定义与回调，但场景里的实例保留；重新安装同 id 插件后继续可用，检查器字段丢失定义时按已存字段值兜底显示。

示例见 `examples/plugins/api_showcase/`：注册 `com.example.api_showcase.spinner`（`speed`、`enabled`、`phase`、`title` 四个字段），`update` 每帧按 `speed` 推进 `phase` 并写回检查器；菜单里有「为选中物体添加 Showcase 旋转器」「移除 Showcase 旋转器」。

## 10. 保留的 v2 能力

- 事件：`subscribe` / `unsubscribe`；事件 `update`、`selection_changed`、`scene_switched`、`scene_saved`、`project_opened`、`theme_changed`、`panel_changed`、`config_changed`、`shortcut`、`command`、`plugin_panel_opened`、`plugin_panel_closed`。payload 字符串只在回调期间有效。
- 场景：`scene_get_json` / `scene_set_json`（整场景可撤销）、`scene_open` / `scene_save`、`scene_add_object`、`scene_delete_object`、`selection_get_json`、`scene_list_objects_json`、`scene_get_object_json` / `scene_set_object_json`、`scene_add_component` / `scene_remove_component`（内置组件）、`scene_rename_object`、`scene_select_object`。
- 项目文件：`project_info_json`、`project_list_files_json`（≤4000 项）、`project_read_text_file`（≤4 MiB）、`project_write_text_file`（≤8 MiB，仅项目目录内 UTF-8 文本）、`project_reveal_path`。
- 编辑器状态/命令：`workspace_state_json`、`workspace_command`（`save_all`、`save_scene`、`save_active_code`、`undo`、`redo`、`compile_scripts`、`run_project`、`open_code`、`open_scene`、`open_panel`（内置名或插件面板类型 id）、`set_theme`（内置名或插件主题 id）、`notify`）。
- 身份/工具：`log`、`engine_version`、`app_data_dir`、`plugin_dir`、`project_root`、`panels_json`、`notify`、`theme_get_json`、`config_get` / `config_set`、`clipboard_get` / `clipboard_set`、`free_string`。返回字符串标记为 caller frees 的必须用 `free_string` 释放。

## 11. 完整示例

- `examples/plugins/hello_plugin/`：自有菜单 + 「视图」菜单项、快捷键（Ctrl+Alt+H）、Hello Ocean 主题、`Hello 面板`、`Hello 物体` 分类与八面体类型。
- `examples/plugins/api_showcase/`：在 hello 的基础上增加工作区摘要/剪贴板、项目文件读写、内置组件添加、物体 JSON 读写、隐藏切换、事件日志（`log_events` 设置）、宿主拦截钩子（禁止删除 `.iscene`）与插件组件 `spinner`。

安装：**编辑 → 个性设置 → 插件 → 从磁盘安装** 选择示例文件夹；安装后点击插件卡片上的 **信任并启用**。之后在顶部菜单栏会看到插件创建的新顶级菜单，在「视图」菜单末尾可打开插件面板，在外观页可选择插件主题，在快捷键页可重绑插件快捷键。

## 12. 注意与排错

- API 版本当前为 `INTRO_PLUGIN_API_VERSION = 3`；`api_version` 不匹配或 `struct_size` 小于当前结构体大小会被拒绝加载。
- 「加载失败」「第三方插件尚未信任」等错误显示在插件卡片。第三方插件必须在卡片上点「信任并启用」。
- 自定义主题在插件卸载/禁用后仍然保留在列表中并可继续使用；只有显式 `unregister_theme` 或卸载插件本身才会移除其缓存定义。若当前选择的主题 id 已不存在，编辑器才回退到系统主题。
- 面板绘制在每个编辑器主窗口帧发生（设置等独立窗口没有编辑器工作区，不会触发），不可在回调外保存 `IntroPanelFrame` 指针。
- 需要网络/耗时任务的插件自行创建工作线程，然后在 `update` 事件里把结果投递回主线程。
- 仍是 x64 DLL、MSVC C++17 构建；`.iscene` 自定义 type 仅保存字符串，绘制/行为依赖模板中的内置组件。
