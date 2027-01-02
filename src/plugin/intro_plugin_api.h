// Intro Engine native plugin API (C ABI, version 3).
//
// A plugin is a Windows DLL that exports:
//
//   extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry();
//
// and lives in its own folder under %LOCALAPPDATA%/IntroEngine/plugins/<id>/
// together with a plugin.json manifest. Plugins are loaded into the editor
// process and may call the host API below from on_load / menu items /
// shortcuts / event hooks from the editor's main thread.
//
// Version 3 removed the implicit 「插件」 menu and the CPU overlay canvas.
// Plugins now contribute:
//   - menus: register new top-level menus or add/remove/hide items in any menu
//   - dockable panels: drawn every frame inside the host Vulkan render pass
//   - shortcuts: registered in the key-binding page and rebindable by the user
//   - themes: full editor themes including code syntax colours
//   - object types / categories / components (see the tail of this header)
//   - host interceptors for built-in panels and dialogs
//
// This header is self-contained: a plugin only needs this file (plus a C++
// compiler). Vulkan handles are passed as uint64_t; include <vulkan/vulkan.h>
// and cast them to VkInstance / VkDevice / VkCommandBuffer etc.
// See docs/plugin-api.md for a full guide.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INTRO_PLUGIN_API_VERSION 3u

// Opaque host handle passed back to every host function.
typedef struct IntroHost IntroHost;

// Log levels for IntroHostApi::log.
enum {
    INTRO_LOG_INFO = 0,
    INTRO_LOG_WARN = 1,
    INTRO_LOG_ERROR = 2
};

// Hook event names (UTF-8):
//   "update"            payload: {"dt": seconds, "time": seconds}   every editor frame
//   "selection_changed" payload: {"panel": id, "object": id}        active object changed
//   "scene_switched"    payload: {"panel": id, "path": "..."}       active scene file changed
//   "scene_saved"       payload: {"panel": id, "path": "..."}       scene became clean on disk
//   "project_opened"    payload: {"project_root": "..."}            editor bound / opened
//   "theme_changed"     payload: {"mode": "..."}                    theme mode switched
//   "panel_changed"     payload: {"panel": id, "type": "..."}       active panel switched
//   "config_changed"    payload: {"plugin": id, "key": "...", "value": "..."}
//   "editor_closed"     payload: {}                                 editor window closed
//   "shortcut"          payload: {"id": "shortcut id"}               a plugin shortcut ran
// Callbacks are invoked on the main thread. Payload strings stay valid only for
// the duration of the call; copy what you need.

typedef void (*IntroEventCallback)(void* userdata, const char* event_name,
                                   const char* payload_json);
// Generic no-argument callback used by menu items and shortcut actions.
typedef void (*IntroCommandCallback)(void* userdata);

// ---------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------
// Built-in top-level menu ids: "file", "edit", "run", "project", "view".
// Built-in item ids:
//   file:    "add", "save", "package"
//   edit:    "undo", "redo", "history", "search", "settings", "project-settings"
//   run:     "compile", "run"
//   project: "project-settings"
//   view:    "explorer", "code", "scene", "material"
// `register_menu` creates a new top-level menu owned by the calling plugin.
// `menu_add_item` appends an item to a built-in menu or to a plugin menu.
// `menu_remove_item` removes an item registered by the calling plugin.
// `menu_set_item_visible` can hide or re-show any built-in item (and the
// calling plugin's own items) in the running editor page.
// `shortcut_id` may be null/empty or the id of a shortcut registered with
// `register_shortcut`; its current binding is shown next to the item.
// Menus and items are removed automatically when the plugin unloads.

typedef struct IntroPanelFrame {
    uint32_t struct_size;
    int32_t panel_id;
    const char* type_id;
    // Vulkan interop (cast to the matching Vulkan handle type).
    uint64_t instance;
    uint64_t physical_device;
    uint64_t device;
    uint64_t graphics_queue;
    uint32_t graphics_queue_family;
    uint64_t command_buffer;
    uint64_t render_pass;
    uint64_t framebuffer;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint32_t format;        // VkFormat
    uint32_t sample_count;  // VkSampleCountFlagBits (numeric)
    uint32_t frame_index;
    // Panel content rectangle in framebuffer pixels.
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    float scale;            // DPI scale (framebuffer pixels per DIP)
    float time;
    float dt;
    // Input snapshot.
    float mouse_x;          // DIPs relative to the content rectangle top-left
    float mouse_y;
    uint32_t buttons;         // held: bit0 left, bit1 right, bit2 middle
    uint32_t buttons_pressed; // bits pressed this frame
    uint32_t buttons_released;
    float wheel_y;
    uint32_t focused;
    uint32_t dark;
    const int32_t* keys_pressed; // GLFW key codes pressed / repeated this frame
    uint32_t keys_pressed_count;
    const int32_t* keys_held;
    uint32_t keys_held_count;
    const uint32_t* chars; // Unicode code points typed this frame
    uint32_t chars_count;
} IntroPanelFrame;

typedef void (*IntroPanelDrawCallback)(void* userdata, IntroPanelFrame* frame);

// Host interception hook. `payload_json` is the current chained payload.
// Return 0 to keep the payload unchanged. Return 1 after writing a JSON
// replacement (for example {"cancel":true}) into result_json; the host copies
// it into the chain. result_capacity is INTRO_HOST_HOOK_RESULT_CAPACITY.
#define INTRO_HOST_HOOK_RESULT_CAPACITY 16384u
typedef int (*IntroHostHookCallback)(void* userdata, const char* hook_name,
                                     const char* payload_json, char* result_json,
                                     uint32_t result_capacity);

// Plugin component update callback (script-like lifecycle). Called on the
// editor main thread for every instance of the component in every open scene
// editor once per editor frame. fields_json is an object with the instance's
// current field values. Return 1 and write a JSON object of changed fields
// (same field names/types) into result_json to update the instance; return 0
// to leave it unchanged.
typedef int (*IntroPluginComponentUpdateCallback)(void* userdata, int object_id,
                                                  const char* component_id,
                                                  const char* fields_json, float dt,
                                                  char* result_json,
                                                  uint32_t result_capacity);
typedef void (*IntroPluginComponentStartCallback)(void* userdata, int object_id,
                                                  const char* component_id);
typedef void (*IntroPluginComponentDestroyCallback)(void* userdata, int object_id,
                                                    const char* component_id,
                                                    const char* fields_json);
// Physics event codes: 0..2 collision enter/stay/exit, 3..5 trigger
// enter/stay/exit (same order as IntroPluginComponentCallbacks::physics_event).
typedef void (*IntroPluginComponentPhysicsCallback)(void* userdata, int object_id,
                                                    const char* component_id,
                                                    const char* fields_json, int event,
                                                    int other_object_id);

// Full script-like lifecycle for a component registered with
// register_component_ex. All callbacks are optional. `update` and
// `fixed_update` receive the current fields_json and may write a changed-fields
// JSON object into result_json (return 1), exactly like the update callback of
// register_component.
typedef struct IntroPluginComponentCallbacks {
    uint32_t struct_size; // sizeof(IntroPluginComponentCallbacks)
    IntroPluginComponentUpdateCallback update;
    IntroPluginComponentStartCallback start;
    IntroPluginComponentUpdateCallback fixed_update;
    IntroPluginComponentDestroyCallback destroy;
    IntroPluginComponentPhysicsCallback physics_event;
} IntroPluginComponentCallbacks;

struct IntroHostApi {
    uint32_t api_version;
    uint32_t struct_size;
    IntroHost* host;


// Host services. Every function is safe to call with a valid IntroHostApi*.
// Strings returned by functions marked "caller frees" must be released with
// free_string (they are UTF-8).
int (*register_menu)(IntroHost* host, const char* menu_id, const char* label, int order);
int (*unregister_menu)(IntroHost* host, const char* menu_id);
int (*menu_add_item)(IntroHost* host, const char* menu_id, const char* item_id,
                     const char* label, int order, const char* shortcut_id,
                     IntroCommandCallback callback, void* userdata);
int (*menu_remove_item)(IntroHost* host, const char* menu_id, const char* item_id);
int (*menu_set_item_visible)(IntroHost* host, const char* menu_id, const char* item_id,
                             int visible);

// ---------------------------------------------------------------------------
// Shortcuts (shown in 个性设置 → 快捷键 and editable there)
// ---------------------------------------------------------------------------
// `id` is unique, `label` is the action name, `category` groups rows in the
// key settings page (for example "插件 · My Plugin"). `default_binding` uses
// the editor's binding syntax, e.g. "Ctrl+Shift+B" or "F5". `callback` runs on
// the main thread when the binding is pressed while the editor page has focus.
// Returns 1 on success. `set_shortcut_binding` changes the user binding and
// persists it through the normal shortcut store. `shortcut_binding` returns
// the current display text ("Ctrl+Shift+B"), caller frees.
int (*register_shortcut)(IntroHost* host, const char* id, const char* label,
                         const char* category, const char* default_binding,
                         IntroCommandCallback callback, void* userdata);
int (*unregister_shortcut)(IntroHost* host, const char* id);
int (*set_shortcut_binding)(IntroHost* host, const char* id, const char* binding);
char* (*shortcut_binding)(IntroHost* host, const char* id);

// ---------------------------------------------------------------------------
// Themes (same level as 系统 / 浅色 / 深色)
// ---------------------------------------------------------------------------
// `register_theme` adds a named theme. `base_mode` is "dark" or "light" and
// chooses the built-in palette the missing colour keys fall back to.
// `colors_json` is a JSON object of colour overrides keyed by the snake_case
// names listed in docs/plugin-api.md: "window_bg", "content_bg", "nav_bg",
// "accent", "menu_bg", "code_bg", "syntax_keyword", "syntax_string", ...
// Values are "#RRGGBB" or "#RRGGBBAA" (alpha optional). Every key is optional.
// The theme appears in the appearance page next to the built-in modes and can
// be selected with workspace_command("set_theme", "<theme_id>"). Returning 1
// from `register_theme` signals success; duplicate ids from the same plugin
// update the theme. The host caches runtime theme definitions, so a theme
// stays listed (and selectable) after the plugin is disabled or unloaded.
// Themes may also be declared up front in plugin.json's "themes" array, which
// makes them available before the plugin has ever been loaded.
int (*register_theme)(IntroHost* host, const char* theme_id, const char* label,
                      const char* base_mode, const char* colors_json);
int (*update_theme)(IntroHost* host, const char* theme_id, const char* label,
                    const char* colors_json);
int (*unregister_theme)(IntroHost* host, const char* theme_id);

// ---------------------------------------------------------------------------
// Dockable panels drawn with Vulkan
// ---------------------------------------------------------------------------
// `register_panel_type` registers a panel type (like the scene editor). The
// host adds it to the 视图 / 添加面板 menu; `open_panel` opens a dockable
// instance in the workspace at the same level as the scene editor.
//
// `draw` is called once per editor frame INSIDE the editor UI render pass,
// after the CPU-drawn base editor UI (panel bodies/titles) and before the
// host's menu / popup overlay layer and vkCmdEndRenderPass. Use the given
// command buffer to record your own Vulkan draw commands. The command buffer
// is in the render pass `render_pass` with framebuffer `framebuffer` and the
// format / sample count / extent in the frame. Restrict drawing to
// (x, y, width, height) — the panel's content rectangle in framebuffer pixels
// (excluding the host-drawn title bar) — with vkCmdSetViewport and
// vkCmdSetScissor. The host re-binds its own state after the callback so host
// menus, popups and dialogs draw on top of the plugin's content.
// Pipelines must be created for `render_pass` compatibility and the given
// format / sample count. The frame and its pointers are valid only during
// the callback. The draw callback runs on the main thread.
//
// Input is delivered as a snapshot in the frame: mouse position in DIPs
// relative to the content rectangle, held/pressed/released buttons, wheel,
// keys pressed this frame (GLFW key codes) and typed characters. The host
// gives keyboard focus to the active panel; `focused` is 1 when this panel is
// the active one. Event callbacks for "activate", "deactivate", "resize" and
// "close" are delivered through the normal `subscribe` hooks.


    int (*register_panel_type)(IntroHost* host, const char* type_id, const char* title,
                           IntroPanelDrawCallback draw, void* userdata);
int (*unregister_panel_type)(IntroHost* host, const char* type_id);
// Opens a new instance (or focuses the existing one for single-instance
// types). Returns the workspace panel id (>0) or -1 on failure.
int (*open_panel)(IntroHost* host, const char* type_id, int activate);
int (*panel_close)(IntroHost* host, int panel_id);
int (*panel_set_title)(IntroHost* host, int panel_id, const char* title);
int (*panel_activate)(IntroHost* host, int panel_id);

// ---------------------------------------------------------------------------
// Object categories and object types (same level as 形状 / 平面 / 正方体)
// ---------------------------------------------------------------------------
// `register_object_category` / `register_object_type` add a named category and
// a new object type to the host registry. `template_json` is the serialized
// object shape used when the type is created: any .iscene object fields are
// accepted (transform, mesh, meshRenderers, light, camera, components, ...),
// without an id. The created object keeps `type` = type_id in the .iscene file
// and is created with scene_add_object(type_id, ...). NOTE: adding these
// entries to the built-in outliner add-object menu is not wired yet.
int (*register_object_category)(IntroHost* host, const char* category_id,
                                const char* label, int order);
int (*unregister_object_category)(IntroHost* host, const char* category_id);
int (*register_object_type)(IntroHost* host, const char* type_id, const char* label,
                            const char* category_id, const char* template_json, int order);
int (*unregister_object_type)(IntroHost* host, const char* type_id);

// ---------------------------------------------------------------------------
// Plugin components (same inspector/serialization level as script components)
// ---------------------------------------------------------------------------
// `register_component` adds a reusable component definition packaged with the
// plugin. `fields_json` is a JSON array of field definitions, at most 32:
//   [{"name":"speed","type":"float","default":1.5},
//    {"name":"enabled","type":"bool","default":true},
//    {"name":"color","type":"vector3","default":[1,1,1]},
//    {"name":"label","type":"string","default":"hello"}]
// Supported types: float, int, bool, vector2, vector3, vector4, string.
// Instances are stored with the scene document (under the scripts array, with
// a "@plugin/<component_id>" path). They appear in the scene inspector as a
// component card with editable fields and the normal remove button. Registered
// components also appear after the built-ins in the inspector's add-component
// picker (searchable by label or component_id); an entry is disabled once the
// object already owns that component. Add an instance with
// scene_add_plugin_component (one undoable edit); remove all instances of the
// type from an object with scene_remove_plugin_component.
// `update` receives the current field values each editor frame and may return
// changed values (see IntroPluginComponentUpdateCallback). Plugin components
// also run at runtime in the player (and packaged games, which bundle the
// plugin folders of components used by the project), with Start / Update /
// FixedUpdate / Destroy / physics callbacks when registered through
// register_component_ex. Scripts can fetch the runtime instance with
// GetComponentByName(component_id) or GetComponent<IE::PluginComponent>(id) and
// edit its parameters through the returned object / GameObject field helpers.
// Returns 1 on success. Definitions are removed on unload; existing instances
// stay in the scene (their field definitions disappear until re-registered).
int (*register_component)(IntroHost* host, const char* component_id, const char* label,
                          const char* fields_json, IntroPluginComponentUpdateCallback update,
                          void* userdata);
// register_component_ex is appended at the end of IntroHostApi (see below).
int (*unregister_component)(IntroHost* host, const char* component_id);
int (*scene_add_plugin_component)(IntroHost* host, int object_id, const char* component_id);
int (*scene_remove_plugin_component)(IntroHost* host, int object_id,
                                     const char* component_id);

// ---------------------------------------------------------------------------
// Host interception hooks
// ---------------------------------------------------------------------------
// Points where plugins can inspect or change built-in behaviour. Hooks run in
// ascending `priority`, then registration order. Each hook receives the JSON
// produced by the previous one; return 1 with a replacement written to
// result_json to pass a modified payload on (return 0 keeps it unchanged).
//
// Current hook names:
//   "explorer.before_action"
//       payload: {"panel":id,"action":"new_file"|"new_folder"|"copy"|"cut"|
//                 "paste"|"rename"|"delete"|"refresh"|"edit_root",
//                 "paths":["relative path",...]}
//       Result key: {"cancel":true} skips the built-in explorer action.
//   "file_picker.before_accept"   (file / folder picker windows)
//       payload: {"mode":"Folder"|"SceneFile"|"TextureFile"|"ImageFile"|
//                 "MaterialFile"|"FontFile","root":"...","path":"..."}
//       Result keys: {"cancel":true} refuses the selection; {"path":"..."}
//       replaces the accepted path before the normal validation runs.
//
// These hooks can veto or adjust those operations; replacing a whole built-in
// panel or its drawing is not included.
int (*register_host_hook)(IntroHost* host, const char* name, int priority,
                          IntroHostHookCallback callback, void* userdata);
int (*unregister_host_hook)(IntroHost* host, const char* name,
                            IntroHostHookCallback callback, void* userdata);

// ---------------------------------------------------------------------------
// Host event hooks
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Logging / identity
// ---------------------------------------------------------------------------
void (*log)(IntroHost* host, int level, const char* message);
const char* (*engine_version)(IntroHost* host);
const char* (*app_data_dir)(IntroHost* host);
const char* (*plugin_dir)(IntroHost* host);
// Project currently open in the editor, or "" when no editor is open.
const char* (*project_root)(IntroHost* host);
// Comma separated list of panel ids and types, e.g. "3:scene,4:code".
char* (*panels_json)(IntroHost* host); // caller frees

// ---------------------------------------------------------------------------
// Event subscriptions
// ---------------------------------------------------------------------------
// Subscribes to an event (see list above). Returns a subscription id (>0)
// or 0 on failure. Subscriptions are removed automatically on unload.
int (*subscribe)(IntroHost* host, const char* event_name, IntroEventCallback callback,
                 void* userdata);
int (*unsubscribe)(IntroHost* host, int subscription);

// ---------------------------------------------------------------------------
// Scene access (active scene editor panel)
// ---------------------------------------------------------------------------
// Full scene document as JSON (the same format as .iscene files).
// Returns nullptr when no scene editor is open. Caller frees.
char* (*scene_get_json)(IntroHost* host);
// Parses JSON and replaces the active scene document as one undoable edit
// labelled `undo_label` (nullptr = "插件修改"). Returns 1 on success.
int (*scene_set_json)(IntroHost* host, const char* json, const char* undo_label);
// Opens (or focuses) a scene file; relative paths are resolved against the
// project root. Returns the panel id or -1.
int (*scene_open)(IntroHost* host, const char* path);
// Saves the active scene (and its .iscene file). Returns 1 on success.
int (*scene_save)(IntroHost* host);
// Convenience: adds an object (kind = built-in type "empty" | "cube" | ... |
// "ui_panel", or any type registered with register_object_type) to the scene,
// optionally as a child of parent_object_id (-1 = root collection), as one
// undoable edit. Returns the new object id or -1.
int (*scene_add_object)(IntroHost* host, const char* kind, int parent_object_id,
                        const char* name);
// Deletes an object as one undoable edit. Returns 1 on success.
int (*scene_delete_object)(IntroHost* host, int object_id);
// JSON: {"panel":id,"active_object":id,"selected":[ids],"scene_path":"..."}
char* (*selection_get_json)(IntroHost* host); // caller frees

// Object summaries: [{"id":1,"name":"...","type":"Cube|...|Light|Camera|Empty",
//   "collection":0,"parent":-1,"visible":true,"components":["Transform",...]}]
char* (*scene_list_objects_json)(IntroHost* host); // caller frees
// Full serialized JSON of one object, or nullptr. Caller frees.
char* (*scene_get_object_json)(IntroHost* host, int object_id);
// Replaces one object's JSON as one undoable edit (id preserved). Returns 1.
int (*scene_set_object_json)(IntroHost* host, int object_id, const char* json,
                             const char* undo_label);
// Adds / removes a built-in component: "Mesh", "MeshRenderer", "Light",
// "Camera", "Collider", "Rigidbody", "UIImage", "UIText", "UIButton",
// "UICheckbox", "UISlider", "UIInputField", "UIPanel". Each call is undoable.
int (*scene_add_component)(IntroHost* host, int object_id, const char* component_name);
int (*scene_remove_component)(IntroHost* host, int object_id, const char* component_name);
// Renames an object as one undoable edit. Returns 1 on success.
int (*scene_rename_object)(IntroHost* host, int object_id, const char* new_name);
// Selects a single object in the active scene editor. Returns 1 on success.
int (*scene_select_object)(IntroHost* host, int object_id);

// ---------------------------------------------------------------------------
// Project files
// ---------------------------------------------------------------------------
// JSON: {"root":"...","name":"...","default_scene":"...",
//        "fixed_timestep":0.02,"scene_count":3}
char* (*project_info_json)(IntroHost* host); // caller frees
// JSON array of entries under project_root/subdir (subdir may be ""):
// [{"path":"scripts/Main.cpp","dir":false,"size":1234}]
char* (*project_list_files_json)(IntroHost* host, const char* subdir, int recursive);
// Reads a UTF-8 text file inside the project (≤ 4 MiB). Caller frees.
char* (*project_read_text_file)(IntroHost* host, const char* path);
// Writes a UTF-8 text file inside the project (≤ 8 MiB). Returns 1.
int (*project_write_text_file)(IntroHost* host, const char* path, const char* text);
// Reveals a project file / folder in Windows Explorer. Returns 1 if found.
int (*project_reveal_path)(IntroHost* host, const char* path);

// ---------------------------------------------------------------------------
// Editor state
// ---------------------------------------------------------------------------
// JSON snapshot of the editor workspace:
// {"project_root":"...","active_panel":3,"active_panel_type":"scene",
//  "panels":[{"id":3,"type":"scene","title":"..."}],
//  "scene":{...} | null, "code":{...} | null}
char* (*workspace_state_json)(IntroHost* host); // caller frees

// ---------------------------------------------------------------------------
// Editor / workspace commands
// ---------------------------------------------------------------------------
// command: "save_all", "save_scene", "save_active_code", "undo", "redo",
//          "compile_scripts", "run_project", "open_code" (arg = path),
//          "open_panel" (arg = "explorer"|"code"|"scene"|"material" or a
//          registered plugin panel type id),
//          "set_theme" (arg = "system"|"light"|"dark" or a plugin theme id),
//          "open_scene" (arg = path), "notify" (arg = text).
// Returns 1 on success.
int (*workspace_command)(IntroHost* host, const char* command, const char* arg);
// Shows a short editor notification (toast). is_error != 0 uses the danger color.
void (*notify)(IntroHost* host, const char* message, int is_error);
// Current theme as JSON: {"mode":"...","dark":true,"accent":"rrggbb",...}
char* (*theme_get_json)(IntroHost* host); // caller frees

// ---------------------------------------------------------------------------
// Per-plugin persistent settings & utilities
// ---------------------------------------------------------------------------
char* (*config_get)(IntroHost* host, const char* key); // caller frees or nullptr
int (*config_set)(IntroHost* host, const char* key, const char* value);
char* (*clipboard_get)(IntroHost* host); // caller frees
int (*clipboard_set)(IntroHost* host, const char* text);

void (*free_string)(IntroHost* host, char* text);

// Appended ABI (existing members keep their positions): register a plugin
// component with the full lifecycle callbacks. See IntroPluginComponentCallbacks.
int (*register_component_ex)(IntroHost* host, const char* component_id, const char* label,
                             const char* fields_json,
                             const IntroPluginComponentCallbacks* callbacks, void* userdata);
};

// Descriptor returned by intro_plugin_entry(). Strings must be UTF-8 and stay
// valid for the lifetime of the DLL (string literals are ideal).
typedef struct IntroPluginDescriptor {
    uint32_t api_version;  // must be INTRO_PLUGIN_API_VERSION
    uint32_t struct_size;  // sizeof(IntroPluginDescriptor)
    const char* id;        // unique id, e.g. "com.example.hello" (also folder name)
    const char* name;      // display name
    const char* version;   // e.g. "1.0.0"
    const char* author;
    const char* description;
    // Called once after the host API is ready. Return 1 on success, 0 to
    // reject loading (the plugin stays installed but marked failed).
    int (*on_load)(const struct IntroHostApi* api);
    // Called before the DLL is unloaded (disable / uninstall / app exit).
    void (*on_unload)(void);
} IntroPluginDescriptor;

#ifdef __cplusplus
}
#endif
