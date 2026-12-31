// Intro Engine native plugin API (C ABI, version 2).
//
// A plugin is a Windows DLL that exports:
//
//   extern "C" __declspec(dllexport) const IntroPluginDescriptor* intro_plugin_entry();
//
// and lives in its own folder under %LOCALAPPDATA%/IntroEngine/plugins/<id>/
// together with a plugin.json manifest. Plugins are loaded into the editor
// process and may call the host API below from on_load / commands / hooks /
// overlay callbacks (all invoked on the editor's main thread).
//
// This header is self-contained: a plugin only needs this file (plus a C++
// compiler) to build. See docs/plugin-api.md for a full guide.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INTRO_PLUGIN_API_VERSION 2u

// Opaque host handle passed back to every host function.
typedef struct IntroHost IntroHost;
// Opaque per-frame drawing surface passed to overlay callbacks.
typedef struct IntroCanvas IntroCanvas;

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
//   "theme_changed"     payload: {"mode": "system|light|dark"}
//   "panel_changed"     payload: {"panel": id, "type": "scene|code|explorer|material"}
//   "config_changed"    payload: {"plugin": id, "key": "...", "value": "..."}
//                       a setting was edited in 个性设置 -> 插件 or config_set
//   "command"           payload: {"id": "command id"}               a registered command ran
//   "editor_closed"     payload: {}                                 editor window closed
// Callbacks are invoked on the main thread. Payload strings stay valid only for
// the duration of the call; copy what you need.

typedef void (*IntroEventCallback)(void* userdata, const char* event_name,
                                   const char* payload_json);
typedef void (*IntroCommandCallback)(void* userdata);
typedef void (*IntroOverlayCallback)(void* userdata, IntroCanvas* canvas);

// Drawing surface handed to overlay callbacks. All coordinates and sizes are in
// framebuffer pixels (multiply by the editor DPI scale for DIPs). Colors are
// 0xRRGGBBAA. The canvas is only valid during the callback.
struct IntroCanvas {
    void* ctx;
    uint32_t width;
    uint32_t height;
    float scale;
    int dark;
    // Filled rounded rectangle.
    void (*draw_rect)(void* ctx, float x, float y, float w, float h, uint32_t rgba,
                      float radius);
    void (*draw_rect_outline)(void* ctx, float x, float y, float w, float h, uint32_t rgba,
                              float thickness, float radius);
    // UTF-8 text; (x, y) is the top-left corner of the line box. size is the
    // font pixel height, bold != 0 selects the bold face.
    void (*draw_text)(void* ctx, float x, float y, const char* utf8, float size, uint32_t rgba,
                      int bold);
    void (*draw_line)(void* ctx, float x1, float y1, float x2, float y2, uint32_t rgba,
                      float thickness);
    void (*draw_circle)(void* ctx, float cx, float cy, float radius, uint32_t rgba);
    float (*measure_text)(void* ctx, const char* utf8, float size, int bold);
};

// Host services. Every function is safe to call with a valid IntroHostApi*.
// Strings returned by functions marked "caller frees" must be released with
// free_string (they are UTF-8).
struct IntroHostApi {
    uint32_t api_version;
    uint32_t struct_size;
    IntroHost* host;

    // ---- Logging / identity ----
    void (*log)(IntroHost* host, int level, const char* message);
    const char* (*engine_version)(IntroHost* host);
    const char* (*app_data_dir)(IntroHost* host);
    const char* (*plugin_dir)(IntroHost* host);
    // Project currently open in the editor, or "" when no editor is open.
    const char* (*project_root)(IntroHost* host);
    // Comma separated list of panel ids and types, e.g. "3:scene,4:code".
    char* (*panels_json)(IntroHost* host); // caller frees

    // ---- Extensibility: commands, hooks, overlays ----
    // Registers an entry in the editor's 插件 menu under `category`.
    // Returns 1 on success. Commands are removed automatically on unload.
    int (*register_command)(IntroHost* host, const char* id, const char* label,
                            const char* category, IntroCommandCallback callback,
                            void* userdata);
    int (*unregister_command)(IntroHost* host, const char* id);
    // Runs another registered command by id (including other plugins').
    int (*invoke_command)(IntroHost* host, const char* id);
    // Subscribes to an event (see list above). Returns a subscription id (>0)
    // or 0 on failure. Subscriptions are removed automatically on unload.
    int (*subscribe)(IntroHost* host, const char* event_name, IntroEventCallback callback,
                     void* userdata);
    int (*unsubscribe)(IntroHost* host, int subscription);
    // Draws on top of the editor every frame. Returns a subscription id.
    int (*register_overlay)(IntroHost* host, IntroOverlayCallback callback, void* userdata);
    int (*unregister_overlay)(IntroHost* host, int subscription);

    // ---- Scene access (active scene editor panel) ----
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
    // Convenience: adds an object (kind = "empty" | "cube" | "sphere" | "plane" |
    // "circle" | "ring" | "cylinder" | "cone" | "light" | "camera" | "ui_panel")
    // to the scene, optionally as a child of parent_object_id (-1 = root
    // collection), as one undoable edit. Returns the new object id or -1.
    int (*scene_add_object)(IntroHost* host, const char* kind, int parent_object_id,
                            const char* name);
    // Deletes an object as one undoable edit. Returns 1 on success.
    int (*scene_delete_object)(IntroHost* host, int object_id);
    // JSON: {"panel":id,"active_object":id,"selected":[ids],"scene_path":"..."}
    char* (*selection_get_json)(IntroHost* host); // caller frees

    // ---- Extended scene object access ----
    // JSON array of object summaries:
    // [{"id":1,"name":"...","type":"Cube|Sphere|...|Light|Camera|Empty",
    //   "collection":0,"parent":-1,"visible":true,"components":["Transform",...]}]
    // Returns nullptr when no scene editor is open. Caller frees.
    char* (*scene_list_objects_json)(IntroHost* host);
    // Full serialized JSON of one object (same shape as an entry of the scene
    // document's "objects" array), or nullptr when not found. Caller frees.
    char* (*scene_get_object_json)(IntroHost* host, int object_id);
    // Replaces one object with the given serialized object JSON as one undoable
    // edit. The object id is preserved; missing name/collection fields keep
    // their previous values. Returns 1 on success.
    int (*scene_set_object_json)(IntroHost* host, int object_id, const char* json,
                                 const char* undo_label);
    // Adds / removes a built-in component by serialized name: "Mesh",
    // "MeshRenderer", "Light", "Camera", "Collider", "Rigidbody", "UIImage",
    // "UIText", "UIButton", "UICheckbox", "UISlider", "UIInputField", "UIPanel".
    // Each call is one undoable edit. Returns 1 on success.
    int (*scene_add_component)(IntroHost* host, int object_id, const char* component_name);
    int (*scene_remove_component)(IntroHost* host, int object_id, const char* component_name);
    // Renames an object as one undoable edit. Returns 1 on success.
    int (*scene_rename_object)(IntroHost* host, int object_id, const char* new_name);
    // Selects a single object in the active scene editor. Returns 1 on success.
    int (*scene_select_object)(IntroHost* host, int object_id);

    // ---- Project files ----
    // JSON: {"root":"...","name":"...","default_scene":"...",
    //        "fixed_timestep":0.02,"scene_count":3}
    char* (*project_info_json)(IntroHost* host); // caller frees
    // JSON array of entries under project_root/subdir (subdir may be ""):
    // [{"path":"scripts/Main.cpp","dir":false,"size":1234}]
    // `recursive` != 0 walks subdirectories (up to 4000 entries). Caller frees.
    char* (*project_list_files_json)(IntroHost* host, const char* subdir, int recursive);
    // Reads a UTF-8 text file inside the project (relative paths are resolved
    // against project_root; paths escaping the project are rejected). Files
    // larger than 4 MiB or unreadable return nullptr. Caller frees.
    char* (*project_read_text_file)(IntroHost* host, const char* path);
    // Writes a UTF-8 text file inside the project, creating parent folders as
    // needed (one undoable editor step is not recorded; file changes are
    // external to scene history). Returns 1 on success.
    int (*project_write_text_file)(IntroHost* host, const char* path, const char* text);
    // Reveals a project file / folder in Windows Explorer. Returns 1 if found.
    int (*project_reveal_path)(IntroHost* host, const char* path);

    // ---- Editor state ----
    // JSON snapshot of the editor workspace:
    // {"project_root":"...","active_panel":3,"active_panel_type":"scene",
    //  "panels":[{"id":3,"type":"scene","title":"..."}],
    //  "scene":{"panel":3,"path":"...","dirty":false,"selected":[1],
    //           "active_object":1,"object_count":5},
    //  "code":{"panel":4,"path":"...","title":"...","dirty":false,
    //          "line":1,"column":1,"tabs":2}}
    // "scene" / "code" are null when no such panel is active. Caller frees.
    char* (*workspace_state_json)(IntroHost* host);

    // ---- Editor / workspace commands ----
    // command: "save_all", "save_scene", "save_active_code", "undo", "redo",
    //          "compile_scripts", "run_project", "open_code" (arg = path),
    //          "open_panel" (arg = "explorer"|"code"|"scene"|"material"),
    //          "set_theme" (arg = "system"|"light"|"dark"),
    //          "open_scene" (arg = path).
    // Returns 1 on success.
    int (*workspace_command)(IntroHost* host, const char* command, const char* arg);
    // Shows a short editor notification (toast). is_error != 0 uses the danger color.
    void (*notify)(IntroHost* host, const char* message, int is_error);
    // Current theme as JSON: {"mode":"system","dark":true,"accent":"rrggbb",...}
    char* (*theme_get_json)(IntroHost* host); // caller frees

    // ---- Per-plugin persistent settings & utilities ----
    // Key/value string store saved next to the plugin's data (<plugin_dir>/data.json).
    char* (*config_get)(IntroHost* host, const char* key); // caller frees or nullptr
    int (*config_set)(IntroHost* host, const char* key, const char* value);
    char* (*clipboard_get)(IntroHost* host); // caller frees
    int (*clipboard_set)(IntroHost* host, const char* text);

    void (*free_string)(IntroHost* host, char* text);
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
    int (*on_load)(const IntroHostApi* api);
    // Called before the DLL is unloaded (disable / uninstall / app exit).
    void (*on_unload)(void);
} IntroPluginDescriptor;

#ifdef __cplusplus
}
#endif
