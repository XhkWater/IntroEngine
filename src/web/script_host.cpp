// Web runtime bridge. The generated script glue and the project's C++ scripts
// are compiled to a WASI reactor module; this file gives that module the same
// IE::ScriptApi that the native DLL exposes and forwards scene services to the
// JavaScript WebGPU host.

#include "script/runtime/IE.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C" const IE::ScriptApi* IE_GetScriptApi();
extern "C" int IE_GetScriptApiVersion();

// Imports supplied by runtime.js. Keeping the hot paths numeric avoids JSON
// overhead for per-frame Input and logging calls.
extern "C" __attribute__((import_module("env"), import_name("host_key")))
int HostKey(int key);
extern "C" __attribute__((import_module("env"), import_name("host_log")))
void HostLog(int level, const char* text, int length);
extern "C" __attribute__((import_module("env"), import_name("host_mouse")))
int HostMouse(int op, float* x, float* y, float px, float py, int button);
extern "C" __attribute__((import_module("env"), import_name("host_rpc")))
int HostRpc(const char* request, int length, char* output, int capacity);

namespace {

using json = nlohmann::json;

const IE::ScriptApi* g_api = nullptr;
float g_fixedInterval = 0.02f;
std::string g_stringResult;

struct Instance {
    IE::Component* component = nullptr;
    int classIndex = -1;
    int objectId = -1;
};

std::map<IE::Component*, Instance> g_instances;
std::map<int, std::vector<IE::Component*>> g_byObject;
std::map<int, IE::Transform> g_transforms;

json Rpc(const char* op, const json& args = json::object()) {
    json request = args.is_object() ? args : json::object();
    request["op"] = op;
    const std::string text = request.dump();
    char buffer[16384];
    const int length =
        HostRpc(text.data(), static_cast<int>(text.size()), buffer,
                static_cast<int>(sizeof(buffer)) - 1);
    if (length <= 0) {
        return json();
    }
    buffer[std::min(length, static_cast<int>(sizeof(buffer)) - 1)] = '\0';
    json parsed = json::parse(
        buffer, buffer + std::min(length, static_cast<int>(sizeof(buffer)) - 1), nullptr, false);
    return parsed.is_discarded() ? json() : parsed;
}

int RpcInt(const char* op, const json& args = json::object(), int fallback = -1) {
    const json value = Rpc(op, args);
    if (value.is_number_integer()) return value.get<int>();
    if (value.is_number()) return static_cast<int>(value.get<double>());
    if (value.is_boolean()) return value.get<bool>() ? 1 : 0;
    if (value.is_object() && value.contains("value") && value["value"].is_number()) {
        return value["value"].get<int>();
    }
    return fallback;
}

bool RpcBool(const char* op, const json& args = json::object(), bool fallback = false) {
    const json value = Rpc(op, args);
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number()) return value.get<double>() != 0.0;
    if (value.is_object() && value.contains("value")) {
        if (value["value"].is_boolean()) return value["value"].get<bool>();
        if (value["value"].is_number()) return value["value"].get<double>() != 0.0;
    }
    return fallback;
}

double RpcNumber(const char* op, const json& args = json::object(), double fallback = 0.0) {
    const json value = Rpc(op, args);
    return value.is_number() ? value.get<double>() : fallback;
}

const char* RpcString(const char* op, const json& args = json::object()) {
    const json value = Rpc(op, args);
    if (value.is_string()) {
        g_stringResult = value.get<std::string>();
    } else if (value.is_object() && value.contains("value") &&
               value["value"].is_string()) {
        g_stringResult = value["value"].get<std::string>();
    } else {
        g_stringResult.clear();
    }
    return g_stringResult.c_str();
}

void RefreshTransformsFromHost() {
    const json all = Rpc("get_all_transforms");
    if (!all.is_object()) return;
    for (auto it = all.begin(); it != all.end(); ++it) {
        const int objectId = std::atoi(it.key().c_str());
        if (objectId < 0 || !it.value().is_object()) continue;
        IE::Transform& transform = g_transforms[objectId];
        const auto read3 = [&](const char* key, IE::Vector3& target) {
            if (it.value().contains(key) && it.value()[key].is_array() &&
                it.value()[key].size() >= 3) {
                target.x = it.value()[key][0].get<float>();
                target.y = it.value()[key][1].get<float>();
                target.z = it.value()[key][2].get<float>();
            }
        };
        read3("position", transform.position);
        read3("rotation", transform.rotation);
        read3("scale", transform.scale);
    }
}

IE::Transform& EnsureTransform(int objectId) {
    auto it = g_transforms.find(objectId);
    if (it != g_transforms.end()) {
        return it->second;
    }
    IE::Transform transform;
    const json data = Rpc("get_transform", {{"id", objectId}});
    if (data.is_object() && data.contains("position")) {
        const auto read3 = [&](const char* key, IE::Vector3& target) {
            if (data.contains(key) && data[key].is_array() && data[key].size() >= 3) {
                target.x = data[key][0].get<float>();
                target.y = data[key][1].get<float>();
                target.z = data[key][2].get<float>();
            }
        };
        read3("position", transform.position);
        read3("rotation", transform.rotation);
        read3("scale", transform.scale);
    }
    return g_transforms.emplace(objectId, transform).first->second;
}

// ---------------------------------------------------------------------------
// IE runtime callbacks
// ---------------------------------------------------------------------------

bool HostGetKey(int key) { return HostKey(key) != 0; }
void HostDebug(int level, const char* text) {
    if (text == nullptr) return;
    HostLog(level, text, static_cast<int>(std::strlen(text)));
}
bool HostGetMousePosition(float* x, float* y) {
    return HostMouse(0, x, y, 0.0f, 0.0f, 0) != 0;
}
bool HostSetMousePosition(float x, float y) {
    return HostMouse(1, nullptr, nullptr, x, y, 0) != 0;
}
bool HostMouseButton(int button) {
    return HostMouse(2, nullptr, nullptr, 0.0f, 0.0f, button) != 0;
}
bool HostMouseButtonDown(int button) {
    return HostMouse(3, nullptr, nullptr, 0.0f, 0.0f, button) != 0;
}
bool HostMouseButtonUp(int button) {
    return HostMouse(4, nullptr, nullptr, 0.0f, 0.0f, button) != 0;
}
bool HostSetFixedInterval(float seconds) {
    if (!std::isfinite(seconds) || !(seconds > 0.0f)) return false;
    g_fixedInterval = std::clamp(seconds, 0.001f, 10.0f);
    if (g_api != nullptr) {
        g_api->SetFixedInterval(g_fixedInterval);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Script component lookup (GetComponent<T> / GetComponents<T>)
// ---------------------------------------------------------------------------

void* ObjGetPhysicsComponent(int objectId, int type);
void* ObjGetUiComponent(int objectId, int type);

const char* ClassName(int classIndex) {
    return g_api != nullptr && g_api->GetClassName != nullptr
               ? g_api->GetClassName(classIndex)
               : nullptr;
}

int UiComponentTypeFromName(const char* typeName) {
    if (typeName == nullptr) return -1;
    if (std::strcmp(typeName, "UIImage") == 0) return 5;
    if (std::strcmp(typeName, "UIText") == 0) return 6;
    if (std::strcmp(typeName, "UIButton") == 0) return 7;
    if (std::strcmp(typeName, "UICheckbox") == 0) return 8;
    if (std::strcmp(typeName, "UISlider") == 0) return 9;
    if (std::strcmp(typeName, "UIInputField") == 0) return 10;
    if (std::strcmp(typeName, "UIPanel") == 0) return 11;
    return -1;
}

IE::Component* FindComponentCallback(IE::Component* source, const char* typeName) {
    const auto found = g_instances.find(source);
    if (found == g_instances.end()) return nullptr;
    if (typeName != nullptr &&
        (std::strcmp(typeName, "Collider") == 0 || std::strcmp(typeName, "Rigidbody") == 0)) {
        const int type = std::strcmp(typeName, "Collider") == 0 ? 12 : 13;
        return static_cast<IE::Component*>(ObjGetPhysicsComponent(found->second.objectId, type));
    }
    if (const int uiType = UiComponentTypeFromName(typeName); uiType >= 0) {
        return reinterpret_cast<IE::Component*>(
            ObjGetUiComponent(found->second.objectId, uiType));
    }
    const auto list = g_byObject.find(found->second.objectId);
    if (list == g_byObject.end()) return nullptr;
    for (IE::Component* component : list->second) {
        if (typeName == nullptr) return component;
        const auto info = g_instances.find(component);
        if (info == g_instances.end()) continue;
        const char* name = ClassName(info->second.classIndex);
        if (name != nullptr && std::strcmp(name, typeName) == 0) {
            return component;
        }
    }
    return nullptr;
}

int FindComponentsCallback(IE::Component* source, const char* typeName,
                           IE::Component** out, int capacity) {
    const auto found = g_instances.find(source);
    if (found == g_instances.end()) return 0;
    if (typeName != nullptr &&
        (std::strcmp(typeName, "Collider") == 0 || std::strcmp(typeName, "Rigidbody") == 0)) {
        const int type = std::strcmp(typeName, "Collider") == 0 ? 12 : 13;
        void* handle = ObjGetPhysicsComponent(found->second.objectId, type);
        if (handle == nullptr) return 0;
        if (out != nullptr && capacity > 0) out[0] = static_cast<IE::Component*>(handle);
        return 1;
    }
    if (const int uiType = UiComponentTypeFromName(typeName); uiType >= 0) {
        void* handle = ObjGetUiComponent(found->second.objectId, uiType);
        if (handle == nullptr) return 0;
        if (out != nullptr && capacity > 0) {
            out[0] = reinterpret_cast<IE::Component*>(handle);
        }
        return 1;
    }
    const auto list = g_byObject.find(found->second.objectId);
    if (list == g_byObject.end()) return 0;
    int count = 0;
    for (IE::Component* component : list->second) {
        bool match = typeName == nullptr;
        if (!match) {
            const auto info = g_instances.find(component);
            const char* name = info != g_instances.end() ? ClassName(info->second.classIndex)
                                                          : nullptr;
            match = name != nullptr && std::strcmp(name, typeName) == 0;
        }
        if (!match) continue;
        if (out != nullptr && count < capacity) {
            out[count] = component;
        }
        ++count;
    }
    return count;
}

// ---------------------------------------------------------------------------
// IE::GameObject and IE::Scene host API
// ---------------------------------------------------------------------------

int ObjFindObject(const char* name, int collectionId) {
    return RpcInt("find_object", {{"name", name != nullptr ? name : ""},
                                  {"collectionId", collectionId}});
}

int ObjCreateObject(const char* name, int parentId, int collectionId) {
    const int id = RpcInt("create_object", {{"name", name != nullptr ? name : ""},
                                            {"parentId", parentId},
                                            {"collectionId", collectionId}});
    if (id >= 0) (void)EnsureTransform(id);
    return id;
}

int ObjDuplicateObject(int sourceId, int parentId, int collectionId) {
    return RpcInt("duplicate_object", {{"id", sourceId},
                                      {"parentId", parentId},
                                      {"collectionId", collectionId}});
}

bool ObjIsObject(int objectId) {
    return RpcBool("is_object", {{"id", objectId}});
}

const char* ObjGetObjectName(int objectId) {
    return RpcString("get_object_name", {{"id", objectId}});
}

bool ObjSetObjectName(int objectId, const char* name) {
    return RpcBool("set_object_name", {{"id", objectId},
                                      {"name", name != nullptr ? name : ""}});
}

int ObjGetObjectParent(int objectId) {
    return RpcInt("get_object_parent", {{"id", objectId}});
}

bool ObjSetObjectParent(int objectId, int parentId, bool keepWorldTransform) {
    return RpcBool("set_object_parent", {{"id", objectId},
                                        {"parentId", parentId},
                                        {"keepWorldTransform", keepWorldTransform}});
}

int ObjGetObjectCollection(int objectId) {
    return RpcInt("get_object_collection", {{"id", objectId}});
}

bool ObjSetObjectCollection(int objectId, int collectionId) {
    return RpcBool("set_object_collection", {{"id", objectId},
                                            {"collectionId", collectionId}});
}

bool ObjDeleteObject(int objectId) {
    const bool ok = RpcBool("delete_object", {{"id", objectId}});
    if (ok) g_transforms.erase(objectId);
    return ok;
}

int ObjGetRootCollection() { return RpcInt("get_root_collection"); }

int ObjFindCollection(const char* name, int parentCollectionId) {
    return RpcInt("find_collection", {{"name", name != nullptr ? name : ""},
                                      {"parentId", parentCollectionId}});
}

int ObjCreateCollection(const char* name, int parentCollectionId) {
    return RpcInt("create_collection", {{"name", name != nullptr ? name : ""},
                                        {"parentId", parentCollectionId}});
}

const char* ObjGetCollectionName(int collectionId) {
    return RpcString("get_collection_name", {{"id", collectionId}});
}

IE::Transform* ObjGetTransform(int objectId) {
    // The JS host writes every existing object's transform before a script
    // tick, so a missing cache entry generally means the object is invalid.
    auto it = g_transforms.find(objectId);
    return it != g_transforms.end() ? &it->second : nullptr;
}

bool ObjHasBuiltinComponent(int objectId, int type) {
    return RpcBool("has_builtin", {{"id", objectId}, {"type", type}});
}

bool ObjAddBuiltinComponent(int objectId, int type) {
    return RpcBool("add_builtin", {{"id", objectId}, {"type", type}});
}

bool ObjRemoveBuiltinComponent(int objectId, int type) {
    return RpcBool("remove_builtin", {{"id", objectId}, {"type", type}});
}

IE::Component* ObjFindScriptComponent(int objectId, const char* className) {
    const auto list = g_byObject.find(objectId);
    if (list == g_byObject.end()) return nullptr;
    for (IE::Component* component : list->second) {
        const auto info = g_instances.find(component);
        if (info == g_instances.end()) continue;
        const char* name = ClassName(info->second.classIndex);
        if (name != nullptr && className != nullptr && std::strcmp(name, className) == 0) {
            return component;
        }
    }
    return nullptr;
}

int ObjFindScriptComponents(int objectId, const char* className, IE::Component** out,
                            int capacity) {
    const auto list = g_byObject.find(objectId);
    if (list == g_byObject.end()) return 0;
    int count = 0;
    for (IE::Component* component : list->second) {
        const auto info = g_instances.find(component);
        const char* name = info != g_instances.end() ? ClassName(info->second.classIndex)
                                                      : nullptr;
        if (className != nullptr && (name == nullptr || std::strcmp(name, className) != 0)) {
            continue;
        }
        if (out != nullptr && count < capacity) out[count] = component;
        ++count;
    }
    return count;
}

IE::Component* ObjAddScriptComponent(int objectId, const char* className) {
    if (g_api == nullptr || className == nullptr) return nullptr;
    const int classIndex = RpcInt("script_class_index", {{"name", className}});
    if (classIndex < 0) return nullptr;
    IE::Component* component = g_api->Create(classIndex);
    if (component == nullptr) return nullptr;
    Instance info;
    info.component = component;
    info.classIndex = classIndex;
    info.objectId = objectId;
    g_instances[component] = info;
    g_byObject[objectId].push_back(component);
    g_api->AttachTransform(component, &EnsureTransform(objectId));
    (void)Rpc("register_script_instance", {{"handle", static_cast<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(component))},
                                            {"objectId", objectId}, {"classIndex", classIndex}});
    return component;
}
bool ObjRemoveScriptComponent(IE::Component* component) {
    auto found = g_instances.find(component);
    if (found == g_instances.end()) return false;
    if (g_api != nullptr && g_api->CallDestroy != nullptr) g_api->CallDestroy(component);
    const int objectId = found->second.objectId;
    auto list = g_byObject.find(objectId);
    if (list != g_byObject.end()) {
        list->second.erase(std::remove(list->second.begin(), list->second.end(), component),
                           list->second.end());
        if (list->second.empty()) g_byObject.erase(list);
    }
    (void)Rpc("unregister_script_instance", {{"handle", static_cast<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(component))}});
    const int classIndex = found->second.classIndex;
    g_instances.erase(found);
    if (g_api != nullptr) g_api->Destroy(classIndex, component);
    return true;
}

int ObjGetFieldType(int objectId, const char* component, const char* field) {
    return RpcInt("get_field_type", {{"id", objectId},
                                     {"component", component != nullptr ? component : ""},
                                     {"field", field != nullptr ? field : ""}});
}

bool ObjGetFieldValue(int objectId, const char* component, const char* field,
                      double* out) {
    const json value = Rpc("get_field_value", {{"id", objectId},
                                               {"component", component != nullptr ? component : ""},
                                               {"field", field != nullptr ? field : ""}});
    if (!value.is_array()) return false;
    if (out != nullptr) {
        for (size_t i = 0; i < value.size() && i < 4; ++i) {
            out[i] = value[i].is_number() ? value[i].get<double>() : 0.0;
        }
    }
    return true;
}

bool ObjSetFieldValue(int objectId, const char* component, const char* field,
                      const double* in) {
    json values = json::array();
    for (int i = 0; i < 4; ++i) values.push_back(in != nullptr ? in[i] : 0.0);
    const bool changed = RpcBool("set_field_value", {{"id", objectId},
                                                     {"component", component != nullptr ? component : ""},
                                                     {"field", field != nullptr ? field : ""},
                                                     {"values", values}});
    if (changed) RefreshTransformsFromHost();
    return changed;
}

const char* ObjGetFieldString(int objectId, const char* component, const char* field) {
    return RpcString("get_field_string", {{"id", objectId},
                                          {"component", component != nullptr ? component : ""},
                                          {"field", field != nullptr ? field : ""}});
}

bool ObjSetFieldString(int objectId, const char* component, const char* field,
                       const char* value) {
    return RpcBool("set_field_string", {{"id", objectId},
                                        {"component", component != nullptr ? component : ""},
                                        {"field", field != nullptr ? field : ""},
                                        {"value", value != nullptr ? value : ""}});
}

bool ObjGetObjectVisible(int objectId) {
    return RpcBool("get_object_visible", {{"id", objectId}});
}
bool ObjSetObjectVisible(int objectId, bool visible) {
    return RpcBool("set_object_visible", {{"id", objectId}, {"visible", visible}});
}
std::map<long long, IE::UIElement*> g_uiHandles;
std::map<int, IE::Collider*> g_colliderHandles;
std::map<int, IE::Rigidbody*> g_rigidbodyHandles;

void* ObjGetUiComponent(int objectId, int type) {
    if (type < 5 || type > 11 ||
        !RpcBool("get_ui_component", {{"id", objectId}, {"type", type}})) {
        return nullptr;
    }
    const long long key = static_cast<long long>(objectId) * 32 + type;
    auto found = g_uiHandles.find(key);
    if (found != g_uiHandles.end()) return found->second;
    IE::UIElement* handle = nullptr;
    switch (type) {
        case 5: handle = new IE::UIImage(objectId); break;
        case 6: handle = new IE::UIText(objectId); break;
        case 7: handle = new IE::UIButton(objectId); break;
        case 8: handle = new IE::UICheckbox(objectId); break;
        case 9: handle = new IE::UISlider(objectId); break;
        case 10: handle = new IE::UIInputField(objectId); break;
        case 11: handle = new IE::UIPanel(objectId); break;
        default: break;
    }
    if (handle != nullptr) g_uiHandles[key] = handle;
    return handle;
}
bool ObjUiWasClicked(int objectId) {
    return RpcBool("ui_was_clicked", {{"id", objectId}});
}
bool ObjUiIsDragging(int objectId) {
    return RpcBool("ui_is_dragging", {{"id", objectId}});
}
int ObjGetMeshRendererCount(int objectId) {
    return RpcInt("get_renderer_count", {{"id", objectId}}, 0);
}
int ObjGetFaceRenderer(int objectId, int polygonIndex) {
    return RpcInt("get_face_renderer", {{"id", objectId}, {"face", polygonIndex}});
}
bool ObjSetFaceRenderer(int objectId, int polygonIndex, int rendererIndex) {
    return RpcBool("set_face_renderer", {{"id", objectId},
                                        {"face", polygonIndex},
                                        {"renderer", rendererIndex}});
}
bool ObjSetFaceRenderers(int objectId, const int* polygonIndices, int count,
                         int rendererIndex) {
    json faces = json::array();
    for (int i = 0; i < count; ++i) faces.push_back(polygonIndices[i]);
    return RpcBool("set_face_renderers", {{"id", objectId},
                                          {"faces", faces},
                                          {"renderer", rendererIndex}});
}
bool ObjPlayAction(int objectId, const char* name, bool loop, bool recursive) {
    const bool started = RpcBool("play_action", {{"id", objectId},
                                                 {"name", name != nullptr ? name : ""},
                                                 {"loop", loop},
                                                 {"recursive", recursive}});
    if (started) RefreshTransformsFromHost();
    return started;
}
bool ObjStopAction(int objectId) {
    return RpcBool("stop_action", {{"id", objectId}});
}
bool ObjIsActionPlaying(int objectId) {
    return RpcBool("is_action_playing", {{"id", objectId}});
}
bool ObjHasAction(const char* name) {
    return RpcBool("has_action", {{"name", name != nullptr ? name : ""}});
}
void ObjStopAllActions() { (void)Rpc("stop_all_actions"); }
bool ObjPlayActionCollection(int collectionId, const char* name, bool loop) {
    const bool started = RpcBool("play_action_collection", {{"collectionId", collectionId},
                                                            {"name", name != nullptr ? name : ""},
                                                            {"loop", loop}});
    if (started) RefreshTransformsFromHost();
    return started;
}
bool ObjStopActionCollection(int collectionId) {
    return RpcBool("stop_action_collection", {{"collectionId", collectionId}});
}
void* ObjGetPhysicsComponent(int objectId, int type) {
    if (type == 12) {
        if (!RpcBool("has_builtin", {{"id", objectId}, {"type", 12}})) return nullptr;
        auto& handle = g_colliderHandles[objectId];
        if (handle == nullptr) handle = new IE::Collider(objectId);
        return handle;
    }
    if (type == 13) {
        if (!RpcBool("has_builtin", {{"id", objectId}, {"type", 13}})) return nullptr;
        auto& handle = g_rigidbodyHandles[objectId];
        if (handle == nullptr) handle = new IE::Rigidbody(objectId);
        return handle;
    }
    return nullptr;
}

bool HostPhysicsApply(int objectId, int kind, float x, float y, float z, float px, float py,
                      float pz, float radius, float upward, int mode) {
    return RpcBool("physics_apply", {{"id", objectId}, {"kind", kind},
                                     {"value", {x, y, z}}, {"position", {px, py, pz}},
                                     {"radius", radius}, {"upward", upward}, {"mode", mode}});
}
bool HostPhysicsMove(int objectId, bool rotation, float x, float y, float z) {
    const bool moved = RpcBool("physics_move", {{"id", objectId}, {"rotation", rotation},
                                                {"value", {x, y, z}}});
    if (moved) RefreshTransformsFromHost();
    return moved;
}
const IE::Detail::PhysicsApi g_physicsApi = {&HostPhysicsApply, &HostPhysicsMove};

std::string g_windowTitle = "Intro Engine";
bool HostAudioPlay(const char* path, bool loop, float volume) {
    return RpcBool("audio_play", {{"path", path != nullptr ? path : ""},
                                  {"loop", loop}, {"volume", volume}});
}
void HostAudioStop() { (void)Rpc("audio_stop"); }
bool HostAudioPause() { return RpcBool("audio_pause"); }
bool HostAudioResume() { return RpcBool("audio_resume"); }
bool HostAudioIsPlaying() { return RpcBool("audio_is_playing"); }
bool HostAudioIsPaused() { return RpcBool("audio_is_paused"); }
bool HostAudioSetVolume(float volume) {
    return RpcBool("audio_set_volume", {{"volume", volume}});
}
float HostAudioGetVolume() { return static_cast<float>(RpcNumber("audio_get_volume")); }
float HostAudioGetDuration() { return static_cast<float>(RpcNumber("audio_get_duration")); }
float HostAudioGetPosition() { return static_cast<float>(RpcNumber("audio_get_position")); }
bool HostAudioSetPosition(float seconds) {
    return RpcBool("audio_set_position", {{"seconds", seconds}});
}
const IE::Detail::AudioApi g_audioApi = {
    &HostAudioPlay, &HostAudioStop, &HostAudioPause, &HostAudioResume, &HostAudioIsPlaying,
    &HostAudioIsPaused, &HostAudioSetVolume, &HostAudioGetVolume, &HostAudioGetDuration,
    &HostAudioGetPosition, &HostAudioSetPosition};

bool HostWindowGetSize(int* width, int* height) {
    const json value = Rpc("window_get_size");
    if (!value.is_object() || !value.contains("width") || !value.contains("height")) return false;
    if (width != nullptr) *width = value["width"].get<int>();
    if (height != nullptr) *height = value["height"].get<int>();
    return true;
}
bool HostWindowGetPosition(int* x, int* y) {
    const json value = Rpc("window_get_position");
    if (!value.is_object() || !value.contains("x") || !value.contains("y")) return false;
    if (x != nullptr) *x = value["x"].get<int>();
    if (y != nullptr) *y = value["y"].get<int>();
    return true;
}
const char* HostWindowGetTitle() { return g_windowTitle.c_str(); }
bool HostWindowSetSize(int width, int height) {
    return RpcBool("window_set_size", {{"width", width}, {"height", height}});
}
bool HostWindowSetPosition(int x, int y) {
    return RpcBool("window_set_position", {{"x", x}, {"y", y}});
}
bool HostWindowSetTitle(const char* title) {
    g_windowTitle = title != nullptr ? title : "";
    return RpcBool("window_set_title", {{"title", g_windowTitle}});
}
bool HostWindowIsFullscreen() { return RpcBool("window_is_fullscreen"); }
bool HostWindowSetFullscreen(bool fullscreen) {
    return RpcBool("window_set_fullscreen", {{"fullscreen", fullscreen}});
}
bool HostWindowIsDecorated() { return RpcBool("window_is_decorated"); }
bool HostWindowSetDecorated(bool decorated) {
    return RpcBool("window_set_decorated", {{"decorated", decorated}});
}
bool HostWindowRequestClose() { return RpcBool("window_request_close"); }
const IE::Detail::WindowApi g_windowApi = {
    &HostWindowGetSize, &HostWindowGetPosition, &HostWindowGetTitle, &HostWindowSetSize,
    &HostWindowSetPosition, &HostWindowSetTitle, &HostWindowIsFullscreen,
    &HostWindowSetFullscreen, &HostWindowIsDecorated, &HostWindowSetDecorated,
    &HostWindowRequestClose};

bool HostSceneIsIncluded(const char* sceneName) {
    return RpcBool("scene_is_included", {{"scene", sceneName != nullptr ? sceneName : ""}});
}
bool HostSceneSwitchTo(const char* sceneName) {
    return RpcBool("scene_switch", {{"scene", sceneName != nullptr ? sceneName : ""}});
}
const char* HostSceneCurrent() { return RpcString("scene_current"); }
const IE::Detail::SceneApi g_sceneApi = {
    &HostSceneIsIncluded, &HostSceneSwitchTo, &HostSceneCurrent};

int HostSceneGetCamera() {
    const json value = Rpc("scene_get_camera");
    return value.is_number_integer() ? value.get<int>() : -1;
}
bool HostSceneSetCamera(int objectId) {
    return RpcBool("scene_set_camera", {{"objectId", objectId}});
}

IE::Detail::GameObjectApi MakeGameObjectApi() {
    IE::Detail::GameObjectApi api{};
    api.FindObject = &ObjFindObject;
    api.CreateObject = &ObjCreateObject;
    api.DuplicateObject = &ObjDuplicateObject;
    api.IsObject = &ObjIsObject;
    api.GetObjectName = &ObjGetObjectName;
    api.SetObjectName = &ObjSetObjectName;
    api.GetObjectParent = &ObjGetObjectParent;
    api.SetObjectParent = &ObjSetObjectParent;
    api.GetObjectCollection = &ObjGetObjectCollection;
    api.SetObjectCollection = &ObjSetObjectCollection;
    api.DeleteObject = &ObjDeleteObject;
    api.GetRootCollection = &ObjGetRootCollection;
    api.FindCollection = &ObjFindCollection;
    api.CreateCollection = &ObjCreateCollection;
    api.GetCollectionName = &ObjGetCollectionName;
    api.GetTransform = &ObjGetTransform;
    api.HasBuiltinComponent = &ObjHasBuiltinComponent;
    api.AddBuiltinComponent = &ObjAddBuiltinComponent;
    api.RemoveBuiltinComponent = &ObjRemoveBuiltinComponent;
    api.FindScriptComponent = &ObjFindScriptComponent;
    api.FindScriptComponents = &ObjFindScriptComponents;
    api.AddScriptComponent = &ObjAddScriptComponent;
    api.RemoveScriptComponent = &ObjRemoveScriptComponent;
    api.GetFieldType = &ObjGetFieldType;
    api.GetFieldValue = &ObjGetFieldValue;
    api.SetFieldValue = &ObjSetFieldValue;
    api.GetFieldString = &ObjGetFieldString;
    api.SetFieldString = &ObjSetFieldString;
    api.GetObjectVisible = &ObjGetObjectVisible;
    api.SetObjectVisible = &ObjSetObjectVisible;
    api.GetUiComponent = &ObjGetUiComponent;
    api.UiWasClicked = &ObjUiWasClicked;
    api.UiIsDragging = &ObjUiIsDragging;
    api.GetMeshRendererCount = &ObjGetMeshRendererCount;
    api.GetFaceRenderer = &ObjGetFaceRenderer;
    api.SetFaceRenderer = &ObjSetFaceRenderer;
    api.SetFaceRenderers = &ObjSetFaceRenderers;
    api.PlayAction = &ObjPlayAction;
    api.StopAction = &ObjStopAction;
    api.IsActionPlaying = &ObjIsActionPlaying;
    api.HasAction = &ObjHasAction;
    api.StopAllActions = &ObjStopAllActions;
    api.PlayActionCollection = &ObjPlayActionCollection;
    api.StopActionCollection = &ObjStopActionCollection;
    api.GetPhysicsComponent = &ObjGetPhysicsComponent;
    api.physicsApi = &g_physicsApi;
    api.SetViewportCamera = &HostSceneSetCamera;
    api.GetViewportCamera = &HostSceneGetCamera;
    return api;
}

IE::Detail::GameObjectApi g_gameObjectApi = MakeGameObjectApi();

const char* FindClassSource(int classIndex) {
    return g_api != nullptr && g_api->GetClassSourcePath != nullptr
               ? g_api->GetClassSourcePath(classIndex)
               : nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// Exports consumed by runtime.js
// ---------------------------------------------------------------------------

extern "C" {

int web_script_init() {
    g_api = IE_GetScriptApi();
    if (g_api == nullptr || IE_GetScriptApiVersion() != IE::kScriptApiVersion) {
        g_api = nullptr;
        return 0;
    }
    if (g_api->InitRuntime) g_api->InitRuntime(&HostGetKey);
    if (g_api->InitDebug) g_api->InitDebug(&HostDebug);
    if (g_api->InitMouse) g_api->InitMouse(&HostGetMousePosition, &HostSetMousePosition);
    if (g_api->InitMouseButtons) {
        g_api->InitMouseButtons(&HostMouseButton, &HostMouseButtonDown, &HostMouseButtonUp);
    }
    if (g_api->InitComponentLookup) {
        g_api->InitComponentLookup(&FindComponentCallback, &FindComponentsCallback);
    }
    if (g_api->InitGameObject) g_api->InitGameObject(&g_gameObjectApi);
    if (g_api->InitAudio) g_api->InitAudio(&g_audioApi);
    if (g_api->InitWindow) g_api->InitWindow(&g_windowApi);
    if (g_api->InitScene) g_api->InitScene(&g_sceneApi);
    if (g_api->InitFixedInterval) g_api->InitFixedInterval(&HostSetFixedInterval);
    g_fixedInterval = 0.02f;
    if (g_api->SetFixedInterval) g_api->SetFixedInterval(g_fixedInterval);
    return g_api->GetClassCount();
}

int web_script_class_count() {
    return g_api != nullptr ? g_api->GetClassCount() : 0;
}

const char* web_script_class_name(int classIndex) { return ClassName(classIndex); }
const char* web_script_class_source(int classIndex) { return FindClassSource(classIndex); }

int web_script_field_count(int classIndex) {
    return g_api != nullptr ? g_api->GetFieldCount(classIndex) : 0;
}

const char* web_script_field_name(int classIndex, int fieldIndex) {
    return g_api != nullptr ? g_api->GetFieldName(classIndex, fieldIndex) : nullptr;
}

int web_script_field_type(int classIndex, int fieldIndex) {
    return g_api != nullptr ? g_api->GetFieldType(classIndex, fieldIndex) : -1;
}

int web_component_create(int classIndex, int objectId) {
    if (g_api == nullptr) return 0;
    IE::Component* component = g_api->Create(classIndex);
    if (component == nullptr) return 0;
    Instance info;
    info.component = component;
    info.classIndex = classIndex;
    info.objectId = objectId;
    g_instances[component] = info;
    g_byObject[objectId].push_back(component);
    g_api->AttachTransform(component, &EnsureTransform(objectId));
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(component));
}

void web_component_call_start(int handle) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found != g_instances.end() && g_api != nullptr) {
        g_api->CallStart(found->second.component);
    }
}

void web_component_call_update(int handle) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found != g_instances.end() && g_api != nullptr) {
        g_api->CallUpdate(found->second.component);
    }
}

void web_component_call_fixed(int handle) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found != g_instances.end() && g_api != nullptr && g_api->CallFixedUpdate != nullptr) {
        g_api->CallFixedUpdate(found->second.component);
    }
}

void web_component_call_destroy(int handle) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found != g_instances.end() && g_api != nullptr) {
        g_api->CallDestroy(found->second.component);
    }
}

void web_component_call_physics(int handle, int event, int otherObjectId) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end() || g_api == nullptr ||
        g_api->CallPhysicsEvent == nullptr) {
        return;
    }
    IE::Collider other(otherObjectId);
    g_api->CallPhysicsEvent(found->second.component, event, &other);
}

void web_component_free(int handle) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end()) return;
    IE::Component* component = found->second.component;
    const int objectId = found->second.objectId;
    const int classIndex = found->second.classIndex;
    auto list = g_byObject.find(objectId);
    if (list != g_byObject.end()) {
        list->second.erase(std::remove(list->second.begin(), list->second.end(), component),
                           list->second.end());
        if (list->second.empty()) g_byObject.erase(list);
    }
    g_instances.erase(found);
    if (g_api != nullptr) g_api->Destroy(classIndex, component);
}

void web_component_get_field(int handle, int fieldIndex, double* out) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end() || g_api == nullptr) return;
    g_api->GetFieldValue(found->second.classIndex, found->second.component, fieldIndex, out);
}

void web_component_set_field(int handle, int fieldIndex, const double* in) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end() || g_api == nullptr) return;
    g_api->SetFieldValue(found->second.classIndex, found->second.component, fieldIndex, in);
}

const char* web_component_get_string(int handle, int fieldIndex) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end() || g_api == nullptr) return "";
    const char* value =
        g_api->GetFieldString(found->second.classIndex, found->second.component, fieldIndex);
    return value != nullptr ? value : "";
}

void web_component_set_string(int handle, int fieldIndex, const char* value) {
    auto found = g_instances.find(reinterpret_cast<IE::Component*>(
        static_cast<std::uintptr_t>(handle)));
    if (found == g_instances.end() || g_api == nullptr) return;
    g_api->SetFieldString(found->second.classIndex, found->second.component, fieldIndex,
                          value != nullptr ? value : "");
}

void web_set_transform(int objectId, const double* values) {
    if (values == nullptr) return;
    IE::Transform& transform = g_transforms[objectId];
    transform.position = {static_cast<float>(values[0]), static_cast<float>(values[1]),
                          static_cast<float>(values[2])};
    transform.rotation = {static_cast<float>(values[3]), static_cast<float>(values[4]),
                          static_cast<float>(values[5])};
    transform.scale = {static_cast<float>(values[6]), static_cast<float>(values[7]),
                       static_cast<float>(values[8])};
}

int web_get_transform(int objectId, double* values) {
    const auto found = g_transforms.find(objectId);
    if (found == g_transforms.end() || values == nullptr) return 0;
    const IE::Transform& transform = found->second;
    values[0] = transform.position.x;
    values[1] = transform.position.y;
    values[2] = transform.position.z;
    values[3] = transform.rotation.x;
    values[4] = transform.rotation.y;
    values[5] = transform.rotation.z;
    values[6] = transform.scale.x;
    values[7] = transform.scale.y;
    values[8] = transform.scale.z;
    return 1;
}

void web_set_time(float dt, float fps, float fixedTime) {
    if (g_api == nullptr) return;
    if (g_api->SetDeltaTime) g_api->SetDeltaTime(dt);
    if (g_api->SetFPS) g_api->SetFPS(fps);
    if (g_api->SetFixedTime) g_api->SetFixedTime(fixedTime);
}

float web_fixed_interval() { return g_fixedInterval; }

void web_reset_scene_state() {
    g_transforms.clear();
    g_byObject.clear();
    g_stringResult.clear();
}

void* web_alloc(int bytes) {
    return std::malloc(static_cast<std::size_t>(std::max(1, bytes)));
}

void web_free(void* pointer) { std::free(pointer); }

} // extern "C"
