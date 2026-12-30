// Native physics + action playback for the browser package.
//
// The desktop player links physics_world.h and scene_action.cpp against the
// real SceneDocument.  The browser bridge compiles the very same files against
// the compact scene model in wasm_include/scene/scene.h, so rigid bodies,
// colliders, fixed-step contacts and action curves behave like the Windows
// player instead of a JavaScript approximation.

#include "physics/physics_world.h"
#include "scene/scene_action.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace {

using json = nlohmann::json;
using namespace intro;

SceneDocument g_doc;
physics::PhysicsWorld g_world;
std::vector<SceneActionClip> g_actions;
std::string g_result;

json ParseJson(const char* text) {
    json value = json::parse(text != nullptr ? text : "{}", nullptr, false);
    return value.is_discarded() ? json::object() : value;
}

float Number(const json& object, const char* key, float fallback) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_number()) {
        return fallback;
    }
    const float value = object[key].get<float>();
    return std::isfinite(value) ? value : fallback;
}

bool Boolean(const json& object, const char* key, bool fallback) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_boolean()) {
        return fallback;
    }
    return object[key].get<bool>();
}

Vec3 ReadVec3(const json& object, const char* key, const Vec3& fallback) {
    if (!object.is_object() || !object.contains(key)) return fallback;
    const json& value = object[key];
    if (value.is_array() && value.size() >= 3) {
        return {value[0].is_number() ? value[0].get<float>() : fallback.x,
                value[1].is_number() ? value[1].get<float>() : fallback.y,
                value[2].is_number() ? value[2].get<float>() : fallback.z};
    }
    if (value.is_object()) {
        return {Number(value, "x", fallback.x), Number(value, "y", fallback.y),
                Number(value, "z", fallback.z)};
    }
    return fallback;
}

int EnumIndex(const json& object, const char* key, const char* const* names, int count,
              int fallback) {
    if (!object.is_object() || !object.contains(key)) return fallback;
    if (object[key].is_number_integer()) {
        return std::clamp(object[key].get<int>(), 0, count - 1);
    }
    if (object[key].is_string()) {
        const std::string value = object[key].get<std::string>();
        for (int i = 0; i < count; ++i) {
            if (value == names[i]) return i;
        }
    }
    return fallback;
}

SceneCollider ReadCollider(const json& data) {
    SceneCollider collider;
    collider.isTrigger = Boolean(data, "isTrigger", collider.isTrigger);
    collider.friction = std::max(0.0f, Number(data, "friction", collider.friction));
    collider.bounciness = std::clamp(Number(data, "bounciness", collider.bounciness), 0.0f, 1.0f);
    static const char* const kShapes[] = {"Auto", "Box", "Capsule"};
    collider.shape = static_cast<SceneColliderShape>(
        EnumIndex(data, "shape", kShapes, 3, 0));
    collider.boxPosition = ReadVec3(data, "boxPosition", collider.boxPosition);
    collider.boxRotation = ReadVec3(data, "boxRotation", collider.boxRotation);
    collider.boxScale = ReadVec3(data, "boxScale", collider.boxScale);
    collider.capsulePosition = ReadVec3(data, "capsulePosition", collider.capsulePosition);
    collider.capsuleRadius = std::max(0.001f, Number(data, "capsuleRadius", collider.capsuleRadius));
    collider.capsuleHeight = std::max(0.0f, Number(data, "capsuleHeight", collider.capsuleHeight));
    static const char* const kDirections[] = {"X", "Y", "Z"};
    collider.capsuleDirection = static_cast<SceneCapsuleDirection>(
        EnumIndex(data, "capsuleDirection", kDirections, 3, 1));
    return collider;
}

void SyncDocument(const json& scene) {
    g_doc.objects.clear();
    g_doc.presentationOverrides.clear();
    if (!scene.is_object() || !scene.contains("objects") || !scene["objects"].is_array()) {
        return;
    }
    for (const json& item : scene["objects"]) {
        if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) {
            continue;
        }
        SceneObject object;
        object.id = item["id"].get<int>();
        object.name = item.value("name", std::string());
        object.parentObjectId =
            item.contains("parent") && item["parent"].is_number_integer()
                ? item["parent"].get<int>()
                : -1;
        object.collectionId =
            item.contains("collection") && item["collection"].is_number_integer()
                ? item["collection"].get<int>()
                : 1;
        if (item.contains("transform") && item["transform"].is_object()) {
            const json& transform = item["transform"];
            object.transform.position = ReadVec3(transform, "position", {0, 0, 0});
            object.transform.rotation = ReadVec3(transform, "rotation", {0, 0, 0});
            object.transform.scale = ReadVec3(transform, "scale", {1, 1, 1});
        }
        if (item.contains("mesh") && item["mesh"].is_object() &&
            item["mesh"].contains("vertices") && item["mesh"]["vertices"].is_array()) {
            SceneMesh mesh;
            for (const json& vertex : item["mesh"]["vertices"]) {
                if (vertex.is_array() && vertex.size() >= 3) {
                    mesh.vertices.push_back({vertex[0].get<float>(), vertex[1].get<float>(),
                                             vertex[2].get<float>()});
                }
            }
            if (item["mesh"].contains("polygons") && item["mesh"]["polygons"].is_array()) {
                for (const json& polygon : item["mesh"]["polygons"]) {
                    std::vector<uint32_t> indices;
                    if (polygon.is_array()) {
                        for (const json& corner : polygon) {
                            if (corner.is_number_integer()) {
                                indices.push_back(static_cast<uint32_t>(corner.get<int>()));
                            }
                        }
                    }
                    mesh.polygons.push_back(std::move(indices));
                }
            }
            object.mesh = std::move(mesh);
        }
        if (item.contains("collider") && item["collider"].is_object()) {
            object.collider = ReadCollider(item["collider"]);
        }
        if (item.contains("extraColliders") && item["extraColliders"].is_array()) {
            for (const json& extra : item["extraColliders"]) {
                if (extra.is_object()) object.extraColliders.push_back(ReadCollider(extra));
            }
        }
        if (item.contains("rigidbody") && item["rigidbody"].is_object()) {
            const json& data = item["rigidbody"];
            SceneRigidbody body;
            body.mass = std::max(0.001f, Number(data, "mass", body.mass));
            body.drag = std::max(0.0f, Number(data, "drag", body.drag));
            body.angularDrag = std::max(0.0f, Number(data, "angularDrag", body.angularDrag));
            body.useGravity = Boolean(data, "useGravity", body.useGravity);
            body.interpolate = Boolean(data, "interpolate", body.interpolate);
            object.rigidbody = body;
        }
        if (item.contains("bones") && item["bones"].is_array()) {
            for (const json& bone : item["bones"]) {
                SceneBone value;
                value.rotation = ReadVec3(bone, "rotation", {0, 0, 0});
                object.bones.push_back(value);
            }
        }
        g_doc.objects.push_back(std::move(object));
    }
}

std::vector<int> ParseIds(const char* csv) {
    std::vector<int> ids;
    if (csv == nullptr) return ids;
    std::stringstream stream(csv);
    std::string token;
    while (std::getline(stream, token, ',')) {
        char* end = nullptr;
        const long value = std::strtol(token.c_str(), &end, 10);
        if (end != token.c_str()) ids.push_back(static_cast<int>(value));
    }
    return ids;
}

void WriteVec3(json& target, const Vec3& value) {
    target = json::array({value.x, value.y, value.z});
}

json BodyJson(const SceneObject& object) {
    json body;
    body["id"] = object.id;
    json position;
    WriteVec3(position, object.transform.position);
    body["position"] = position;
    json rotation;
    WriteVec3(rotation, object.transform.rotation);
    body["rotation"] = rotation;
    json scale;
    WriteVec3(scale, object.transform.scale);
    body["scale"] = scale;
    const Vec3 velocity = g_world.GetVelocity(object.id);
    const Vec3 angular = g_world.GetAngularVelocity(object.id);
    json velocityJson;
    WriteVec3(velocityJson, velocity);
    body["velocity"] = velocityJson;
    json angularJson;
    WriteVec3(angularJson, angular);
    body["angularVelocity"] = angularJson;
    return body;
}

const char* Publish(const json& value) {
    g_result = value.dump();
    return g_result.c_str();
}

} // namespace

extern "C" {

void* web_runtime_alloc(int bytes) {
    return std::malloc(static_cast<std::size_t>(std::max(1, bytes)));
}
void web_runtime_free(void* pointer) { std::free(pointer); }

const char* web_phys_step(float dt, float alpha, const char* sceneJson) {
    json scene = ParseJson(sceneJson);
    if (!scene.is_object()) {
        return Publish(json{{"error", "invalid scene json"}});
    }
    SyncDocument(scene);
    // EnsureBodies()/SyncToDocument() must run before the first FixedUpdate:
    // scripts can query and teleport Rigidbody handles in their very first
    // callback, exactly like the desktop player which initializes the world
    // before entering the tick loop.
    g_world.Initialize(g_doc);
    if (dt > 0.0f) g_world.Step(g_doc, dt);

    json bodies = json::array();
    for (const SceneObject& object : g_doc.objects) {
        if (!object.rigidbody.has_value()) continue;
        bodies.push_back(BodyJson(object));
    }

    // Automatic interpolation: expose the presentation-only local pose of
    // each interpolating Rigidbody so the renderer can smooth it while
    // scripts and physics keep the real stepped transform.
    g_doc.ClearPresentationOverrides();
    g_world.ApplyPresentationOverrides(g_doc, alpha);
    json presentation = json::array();
    for (const SceneObject& object : g_doc.objects) {
        if (!object.rigidbody.has_value() || !object.rigidbody->interpolate) continue;
        const auto& entry = std::find_if(
            g_doc.presentationOverrides.begin(), g_doc.presentationOverrides.end(),
            [&](const auto& item) { return item.first == object.id; });
        if (entry == g_doc.presentationOverrides.end()) continue;
        json pose;
        pose["id"] = object.id;
        json position;
        WriteVec3(position, entry->second.position);
        pose["position"] = position;
        json rotation;
        WriteVec3(rotation, entry->second.rotation);
        pose["rotation"] = rotation;
        presentation.push_back(std::move(pose));
    }
    g_doc.ClearPresentationOverrides();

    json events = json::array();
    for (const physics::PhysicsWorld::Event& event : g_world.TakeEvents()) {
        json item;
        item["type"] = event.type;
        item["a"] = event.colliderA;
        item["b"] = event.colliderB;
        json point;
        WriteVec3(point, event.point);
        item["point"] = point;
        json normal;
        WriteVec3(normal, event.normal);
        item["normal"] = normal;
        events.push_back(std::move(item));
    }
    return Publish(json{{"bodies", bodies}, {"events", events}, {"presentation", presentation}});
}

// Applies the same Rigidbody / Collider API operations as PlayerPhysicsApply
// and PlayerPhysicsMove.  Returns 1 on success, 0 otherwise.
int web_phys_apply(int objectId, int kind, float x, float y, float z, float px, float py,
                   float pz, float radius, float upward, int mode) {
    return g_world.Apply(objectId, kind, {x, y, z}, {px, py, pz}, radius, upward, mode) ? 1 : 0;
}

int web_phys_move(int objectId, int rotation, float x, float y, float z) {
    if (!g_world.HasBody(objectId)) return 0;
    if (rotation) {
        g_world.SetRotation(g_doc, objectId, {x, y, z});
    } else {
        g_world.SetPosition(g_doc, objectId, {x, y, z});
    }
    return 1;
}

int web_phys_set_position(int objectId, float x, float y, float z) {
    if (!g_world.HasBody(objectId)) return 0;
    g_world.SetPosition(g_doc, objectId, {x, y, z});
    return 1;
}

int web_phys_set_rotation(int objectId, float x, float y, float z) {
    if (!g_world.HasBody(objectId)) return 0;
    g_world.SetRotation(g_doc, objectId, {x, y, z});
    return 1;
}

int web_phys_set_velocity(int objectId, float x, float y, float z) {
    if (!g_world.HasBody(objectId)) return 0;
    g_world.SetVelocity(objectId, {x, y, z});
    return 1;
}

int web_phys_set_angular_velocity(int objectId, float x, float y, float z) {
    if (!g_world.HasBody(objectId)) return 0;
    g_world.SetAngularVelocity(objectId, {x, y, z});
    return 1;
}

int web_phys_has_body(int objectId) { return g_world.HasBody(objectId) ? 1 : 0; }

const char* web_phys_body(int objectId) {
    const SceneObject* object = g_doc.FindObject(objectId);
    if (object == nullptr || !object->rigidbody.has_value()) return "null";
    return Publish(BodyJson(*object));
}

// Samples an action clip and returns every changed object transform and bone
// rotation.  The clip data is sent with the call so scripts can create objects
// or edit clips at runtime without rebuilding the module.
const char* web_action_apply(const char* sceneJson, const char* clipName, double frame,
                             const char* idsCsv) {
    json scene = ParseJson(sceneJson);
    if (!scene.is_object()) {
        return Publish(json{{"changed", false}, {"objects", json::array()}});
    }
    SyncDocument(scene);
    g_actions.clear();
    if (scene.contains("actions") && scene["actions"].is_array()) {
        for (const json& item : scene["actions"]) {
            if (!item.is_object()) continue;
            SceneActionClip clip;
            clip.name = item.value("name", std::string());
            clip.fps = item.value("fps", kSceneActionFps);
            clip.endFrame = item.value("endFrame", 120);
            if (item.contains("tracks") && item["tracks"].is_array()) {
                for (const json& track : item["tracks"]) {
                    if (!track.is_object() || !track.contains("objectId") ||
                        !track["objectId"].is_number_integer() ||
                        !track.contains("channels") || !track["channels"].is_array()) {
                        continue;
                    }
                    std::vector<std::vector<SceneActionKeyframe>> channels;
                    for (const json& channel : track["channels"]) {
                        std::vector<SceneActionKeyframe> keys;
                        if (channel.is_array()) {
                            for (const json& key : channel) {
                                if (!key.is_object()) continue;
                                SceneActionKeyframe frameKey;
                                frameKey.frame = key.value("frame", 0);
                                frameKey.value = Number(key, "value", 0.0f);
                                frameKey.easing = key.value("easing", 0);
                                frameKey.equation = key.value("equation", std::string());
                                SceneActionInterpolation interpolation =
                                    SceneActionInterpolation::Linear;
                                (void)SceneActionParseInterpolation(
                                    key.value("interpolation", std::string("linear")),
                                    interpolation);
                                frameKey.interpolation = interpolation;
                                keys.push_back(std::move(frameKey));
                            }
                        }
                        channels.push_back(std::move(keys));
                    }
                    clip.tracks[track["objectId"].get<int>()] = std::move(channels);
                }
            }
            g_actions.push_back(std::move(clip));
        }
    }
    const SceneActionClip* clip = nullptr;
    for (const SceneActionClip& candidate : g_actions) {
        if (candidate.name == (clipName != nullptr ? clipName : "")) {
            clip = &candidate;
            break;
        }
    }
    json result;
    result["changed"] = false;
    result["objects"] = json::array();
    if (clip == nullptr) return Publish(result);
    const std::vector<int> ids = ParseIds(idsCsv);
    const bool changed = SceneActionApplyToObjects(g_doc, *clip, frame, ids);
    result["changed"] = changed;
    if (changed) {
        for (int id : ids) {
            const SceneObject* object = g_doc.FindObject(id);
            if (object == nullptr) continue;
            json entry;
            entry["id"] = id;
            json position;
            WriteVec3(position, object->transform.position);
            entry["position"] = position;
            json rotation;
            WriteVec3(rotation, object->transform.rotation);
            entry["rotation"] = rotation;
            json scale;
            WriteVec3(scale, object->transform.scale);
            entry["scale"] = scale;
            json bones = json::array();
            for (const SceneBone& bone : object->bones) {
                json boneRotation;
                WriteVec3(boneRotation, bone.rotation);
                bones.push_back(std::move(boneRotation));
            }
            entry["bones"] = std::move(bones);
            result["objects"].push_back(std::move(entry));
        }
    }
    return Publish(result);
}

} // extern "C"
