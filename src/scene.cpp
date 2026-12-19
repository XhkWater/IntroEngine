#include "scene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
namespace {

using json = nlohmann::json;

constexpr const char* kRootCollectionName = "场景集合";
constexpr const char* kDefaultObjectName = "空物体";
constexpr const char* kDefaultCollectionName = "集合";
constexpr size_t kMaxSceneNameCodepoints = 120;

std::string LowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    return LowerAscii(a) == LowerAscii(b);
}

std::string TrimWhitespace(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(start, end - start);
}

bool ValidateSceneName(const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "名称不能为空";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F) {
            error = "名称包含无效字符";
            return false;
        }
    }
    size_t count = 0;
    size_t index = 0;
    while (index < name.size()) {
        (void)Utf8Decode(name, index);
        ++count;
    }
    if (count > kMaxSceneNameCodepoints) {
        error = "名称过长";
        return false;
    }
    error.clear();
    return true;
}

float JsonNumber(const json& value, float fallback) {
    if (!value.is_number()) {
        return fallback;
    }
    const double number = value.get<double>();
    if (!std::isfinite(number)) {
        return fallback;
    }
    const float converted = static_cast<float>(number);
    return std::isfinite(converted) ? converted : fallback;
}

Vec3 ParseVec3(const json& parent, const char* key, const Vec3& fallback) {
    if (!parent.is_object() || !parent.contains(key)) {
        return fallback;
    }
    const json& value = parent[key];
    if (value.is_array() && value.size() >= 3) {
        return {JsonNumber(value[0], fallback.x), JsonNumber(value[1], fallback.y),
                JsonNumber(value[2], fallback.z)};
    }
    if (value.is_object()) {
        return {JsonNumber(value.value("x", json(fallback.x)), fallback.x),
                JsonNumber(value.value("y", json(fallback.y)), fallback.y),
                JsonNumber(value.value("z", json(fallback.z)), fallback.z)};
    }
    return fallback;
}

json Vec3Json(const Vec3& value) {
    return json::array({value.x, value.y, value.z});
}

std::string NumberedName(const std::string& base, int index) {
    char suffix[24]{};
    std::snprintf(suffix, sizeof(suffix), ".%03d", index);
    return base + suffix;
}

} // namespace

SceneDocument::SceneDocument() { Reset(); }

void SceneDocument::Reset() {
    collections_.clear();
    objects_.clear();
    rootId_ = 1;
    nextId_ = 2;
    collections_.push_back({rootId_, kRootCollectionName, -1});
}

std::vector<SceneCollection>::iterator SceneDocument::FindCollectionIt(int id) {
    return std::find_if(collections_.begin(), collections_.end(),
                        [id](const SceneCollection& collection) { return collection.id == id; });
}

std::vector<SceneObject>::iterator SceneDocument::FindObjectIt(int id) {
    return std::find_if(objects_.begin(), objects_.end(),
                        [id](const SceneObject& object) { return object.id == id; });
}

SceneCollection* SceneDocument::FindCollection(int id) {
    auto it = FindCollectionIt(id);
    return it == collections_.end() ? nullptr : &*it;
}

const SceneCollection* SceneDocument::FindCollection(int id) const {
    auto it = std::find_if(collections_.begin(), collections_.end(),
                           [id](const SceneCollection& collection) { return collection.id == id; });
    return it == collections_.end() ? nullptr : &*it;
}

SceneObject* SceneDocument::FindObject(int id) {
    auto it = FindObjectIt(id);
    return it == objects_.end() ? nullptr : &*it;
}

const SceneObject* SceneDocument::FindObject(int id) const {
    auto it = std::find_if(objects_.begin(), objects_.end(),
                           [id](const SceneObject& object) { return object.id == id; });
    return it == objects_.end() ? nullptr : &*it;
}

std::string SceneDocument::UniqueObjectName(const std::string& base) const {
    const std::string stem = base.empty() ? std::string(kDefaultObjectName) : base;
    auto taken = [&](const std::string& candidate) {
        for (const SceneObject& object : objects_) {
            if (EqualsIgnoreCase(object.name, candidate)) {
                return true;
            }
        }
        return false;
    };
    if (!taken(stem)) {
        return stem;
    }
    for (int index = 1; index < 100000; ++index) {
        const std::string candidate = NumberedName(stem, index);
        if (!taken(candidate)) {
            return candidate;
        }
    }
    return stem;
}

std::string SceneDocument::UniqueCollectionName(const std::string& base) const {
    const std::string stem = base.empty() ? std::string(kDefaultCollectionName) : base;
    auto taken = [&](const std::string& candidate) {
        for (const SceneCollection& collection : collections_) {
            if (EqualsIgnoreCase(collection.name, candidate)) {
                return true;
            }
        }
        return false;
    };
    if (!taken(stem)) {
        return stem;
    }
    for (int index = 1; index < 100000; ++index) {
        const std::string candidate = NumberedName(stem, index);
        if (!taken(candidate)) {
            return candidate;
        }
    }
    return stem;
}

int SceneDocument::AddEmptyObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(kDefaultObjectName);
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCollection(int parentCollectionId) {
    if (!IsCollection(parentCollectionId)) {
        parentCollectionId = rootId_;
    }
    SceneCollection collection;
    collection.id = AllocateId();
    collection.name = UniqueCollectionName(kDefaultCollectionName);
    collection.parentCollectionId = parentCollectionId;
    collections_.push_back(std::move(collection));
    return collections_.back().id;
}

bool SceneDocument::RenameObject(int id, const std::string& newName, std::string& error) {
    SceneObject* object = FindObject(id);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    const std::string trimmed = TrimWhitespace(newName);
    if (!ValidateSceneName(trimmed, error)) {
        return false;
    }
    for (const SceneObject& other : objects_) {
        if (other.id != id && EqualsIgnoreCase(other.name, trimmed)) {
            error = "名称已存在";
            return false;
        }
    }
    object->name = trimmed;
    error.clear();
    return true;
}

bool SceneDocument::RenameCollection(int id, const std::string& newName, std::string& error) {
    SceneCollection* collection = FindCollection(id);
    if (!collection) {
        error = "集合不存在";
        return false;
    }
    const std::string trimmed = TrimWhitespace(newName);
    if (!ValidateSceneName(trimmed, error)) {
        return false;
    }
    for (const SceneCollection& other : collections_) {
        if (other.id != id && EqualsIgnoreCase(other.name, trimmed)) {
            error = "名称已存在";
            return false;
        }
    }
    collection->name = trimmed;
    error.clear();
    return true;
}

bool SceneDocument::DeleteObject(int id) {
    if (!IsObject(id)) {
        return false;
    }
    const std::vector<int> subtree = ObjectSubtreeIds(id);
    for (int objectId : subtree) {
        auto it = FindObjectIt(objectId);
        if (it != objects_.end()) {
            objects_.erase(it);
        }
    }
    return true;
}

bool SceneDocument::DeleteCollection(int id) {
    if (id == rootId_ || !IsCollection(id)) {
        return false;
    }
    std::vector<int> collectionIds{id};
    for (size_t i = 0; i < collectionIds.size(); ++i) {
        const int current = collectionIds[i];
        for (const SceneCollection& collection : collections_) {
            if (collection.parentCollectionId == current &&
                std::find(collectionIds.begin(), collectionIds.end(), collection.id) ==
                    collectionIds.end()) {
                collectionIds.push_back(collection.id);
            }
        }
    }
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                  [&](const SceneObject& object) {
                                      return std::find(collectionIds.begin(),
                                                       collectionIds.end(),
                                                       object.collectionId) !=
                                             collectionIds.end();
                                  }),
                   objects_.end());
    collections_.erase(std::remove_if(collections_.begin(), collections_.end(),
                                      [&](const SceneCollection& collection) {
                                          return std::find(collectionIds.begin(),
                                                           collectionIds.end(), collection.id) !=
                                                 collectionIds.end();
                                      }),
                       collections_.end());
    return true;
}

bool SceneDocument::IsAncestorObject(int ancestorId, int objectId) const {
    int current = objectId;
    size_t guard = 0;
    while (current != -1 && guard++ <= objects_.size()) {
        if (current == ancestorId) {
            return true;
        }
        const SceneObject* object = FindObject(current);
        if (!object) {
            return false;
        }
        current = object->parentObjectId;
    }
    return false;
}

bool SceneDocument::IsAncestorCollection(int ancestorId, int collectionId) const {
    int current = collectionId;
    size_t guard = 0;
    while (current != -1 && guard++ <= collections_.size()) {
        if (current == ancestorId) {
            return true;
        }
        const SceneCollection* collection = FindCollection(current);
        if (!collection) {
            return false;
        }
        current = collection->parentCollectionId;
    }
    return false;
}

bool SceneDocument::CanMoveCollection(int collectionId, int newParentCollectionId) const {
    if (collectionId == rootId_ || !IsCollection(collectionId) ||
        !IsCollection(newParentCollectionId)) {
        return false;
    }
    return collectionId != newParentCollectionId &&
           !IsAncestorCollection(collectionId, newParentCollectionId);
}

bool SceneDocument::MoveCollection(int collectionId, int newParentCollectionId) {
    if (!CanMoveCollection(collectionId, newParentCollectionId)) {
        return false;
    }
    SceneCollection* collection = FindCollection(collectionId);
    if (collection->parentCollectionId == newParentCollectionId) {
        return false;
    }
    collection->parentCollectionId = newParentCollectionId;
    return true;
}

bool SceneDocument::CanMoveObjectToObject(int objectId, int newParentObjectId) const {
    if (!IsObject(objectId) || !IsObject(newParentObjectId)) {
        return false;
    }
    return !IsAncestorObject(objectId, newParentObjectId);
}

bool SceneDocument::MoveObjectToCollection(int objectId, int collectionId) {
    if (!IsObject(objectId) || !IsCollection(collectionId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    if (object->parentObjectId == -1 && object->collectionId == collectionId) {
        return false;
    }
    object->parentObjectId = -1;
    for (int id : ObjectSubtreeIds(objectId)) {
        if (SceneObject* member = FindObject(id)) {
            member->collectionId = collectionId;
        }
    }
    return true;
}

bool SceneDocument::MoveObjectToObject(int objectId, int newParentObjectId) {
    if (!CanMoveObjectToObject(objectId, newParentObjectId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    SceneObject* parent = FindObject(newParentObjectId);
    if (object->parentObjectId == newParentObjectId &&
        object->collectionId == parent->collectionId) {
        return false;
    }
    object->parentObjectId = newParentObjectId;
    for (int id : ObjectSubtreeIds(objectId)) {
        if (SceneObject* member = FindObject(id)) {
            member->collectionId = parent->collectionId;
        }
    }
    return true;
}

bool SceneDocument::ClearObjectParent(int objectId) {
    SceneObject* object = FindObject(objectId);
    if (!object || object->parentObjectId == -1) {
        return false;
    }
    object->parentObjectId = -1;
    return true;
}

std::vector<int> SceneDocument::ChildCollectionIds(int parentCollectionId) const {
    std::vector<int> result;
    for (const SceneCollection& collection : collections_) {
        if (collection.parentCollectionId == parentCollectionId) {
            result.push_back(collection.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::RootObjectIdsInCollection(int collectionId) const {
    std::vector<int> result;
    for (const SceneObject& object : objects_) {
        if (object.collectionId == collectionId && object.parentObjectId == -1) {
            result.push_back(object.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::ChildObjectIds(int parentObjectId) const {
    std::vector<int> result;
    for (const SceneObject& object : objects_) {
        if (object.parentObjectId == parentObjectId) {
            result.push_back(object.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::ObjectSubtreeIds(int objectId) const {
    std::vector<int> result;
    if (!IsObject(objectId)) {
        return result;
    }
    std::function<void(int)> visit = [&](int id) {
        result.push_back(id);
        for (int child : ChildObjectIds(id)) {
            visit(child);
        }
    };
    visit(objectId);
    return result;
}

std::vector<int> SceneDocument::TopLevelIds(const std::vector<int>& ids) const {
    const std::unordered_set<int> selected(ids.begin(), ids.end());
    std::vector<int> result;
    std::unordered_set<int> added;
    for (int id : ids) {
        if (id == rootId_ || added.count(id) > 0) {
            continue;
        }
        bool covered = false;
        if (const SceneObject* object = FindObject(id)) {
            for (int parent = object->parentObjectId; parent != -1;) {
                if (selected.count(parent) > 0) {
                    covered = true;
                    break;
                }
                const SceneObject* parentObject = FindObject(parent);
                parent = parentObject ? parentObject->parentObjectId : -1;
            }
            for (int collection = object->collectionId; !covered && collection != -1;) {
                if (collection != rootId_ && selected.count(collection) > 0) {
                    covered = true;
                    break;
                }
                const SceneCollection* parentCollection = FindCollection(collection);
                collection = parentCollection ? parentCollection->parentCollectionId : -1;
            }
        } else if (const SceneCollection* collection = FindCollection(id)) {
            for (int parent = collection->parentCollectionId; parent != -1;) {
                if (parent != rootId_ && selected.count(parent) > 0) {
                    covered = true;
                    break;
                }
                const SceneCollection* parentCollection = FindCollection(parent);
                parent = parentCollection ? parentCollection->parentCollectionId : -1;
            }
        } else {
            continue;
        }
        if (!covered) {
            result.push_back(id);
            added.insert(id);
        }
    }
    return result;
}

void SceneDocument::CopySelectionToClipboard(const std::vector<int>& ids,
                                             SceneClipboard& out) const {
    out = SceneClipboard{};
    const std::vector<int> top = TopLevelIds(ids);
    std::unordered_set<int> copiedObjects;
    std::unordered_set<int> copiedCollections;

    std::function<void(int)> addObject = [&](int objectId) {
        if (copiedObjects.count(objectId) > 0) {
            return;
        }
        const SceneObject* object = FindObject(objectId);
        if (!object) {
            return;
        }
        copiedObjects.insert(objectId);
        out.objects.push_back({objectId, *object});
        for (int child : ChildObjectIds(objectId)) {
            addObject(child);
        }
    };
    std::function<void(int)> addCollection = [&](int collectionId) {
        if (copiedCollections.count(collectionId) > 0) {
            return;
        }
        const SceneCollection* collection = FindCollection(collectionId);
        if (!collection) {
            return;
        }
        copiedCollections.insert(collectionId);
        out.collections.push_back({collectionId, *collection});
        for (const SceneCollection& child : collections_) {
            if (child.parentCollectionId == collectionId) {
                addCollection(child.id);
            }
        }
        for (int objectId : RootObjectIdsInCollection(collectionId)) {
            addObject(objectId);
        }
    };

    for (int id : top) {
        if (id == rootId_) {
            continue;
        }
        if (FindCollection(id)) {
            out.roots.push_back({true, id});
            addCollection(id);
        } else if (FindObject(id)) {
            out.roots.push_back({false, id});
            addObject(id);
        }
    }
}

std::vector<int> SceneDocument::PasteClipboard(SceneClipboard& clip, int targetCollectionId,
                                               int targetObjectId) {
    std::vector<int> newRoots;
    if (clip.roots.empty()) {
        return newRoots;
    }
    if (!IsCollection(targetCollectionId)) {
        targetCollectionId = rootId_;
    }
    if (targetObjectId >= 0 && !IsObject(targetObjectId)) {
        targetObjectId = -1;
    }

    std::unordered_map<int, const SceneObject*> clipObjects;
    std::unordered_map<int, const SceneCollection*> clipCollections;
    for (const auto& entry : clip.objects) {
        clipObjects[entry.sourceId] = &entry.data;
    }
    for (const auto& entry : clip.collections) {
        clipCollections[entry.sourceId] = &entry.data;
    }

    if (clip.cut) {
        // A cut never overwrites its own source. If the requested destination
        // is part of the cut, fall back to the scene root.
        std::unordered_set<int> cutCollections;
        for (const auto& root : clip.roots) {
            if (!root.collection) {
                continue;
            }
            for (const auto& entry : clip.collections) {
                int current = entry.sourceId;
                size_t guard = 0;
                while (current != -1 && guard++ <= clip.collections.size()) {
                    if (current == root.sourceId) {
                        cutCollections.insert(entry.sourceId);
                        break;
                    }
                    const auto it = clipCollections.find(current);
                    current = it == clipCollections.end() ? -1
                                                          : it->second->parentCollectionId;
                }
            }
        }
        if (cutCollections.count(targetCollectionId) > 0) {
            targetCollectionId = rootId_;
            targetObjectId = -1;
        }
        if (targetObjectId >= 0) {
            const SceneObject* target = FindObject(targetObjectId);
            if (target && cutCollections.count(target->collectionId) > 0) {
                targetObjectId = -1;
            }
            for (const auto& root : clip.roots) {
                if (!root.collection && IsAncestorObject(root.sourceId, targetObjectId)) {
                    targetObjectId = -1;
                    break;
                }
            }
        }
    }

    std::unordered_map<int, int> newObjectIds;
    std::unordered_map<int, int> newCollectionIds;

    std::function<int(int, int, int)> cloneObject = [&](int oldId, int newParent,
                                                        int newCollection) -> int {
        const auto found = clipObjects.find(oldId);
        if (found == clipObjects.end()) {
            return -1;
        }
        SceneObject created = *found->second;
        created.id = AllocateId();
        created.name = UniqueObjectName(found->second->name);
        created.parentObjectId = newParent;
        created.collectionId = newCollection;
        const int newId = created.id;
        objects_.push_back(created);
        newObjectIds[oldId] = newId;
        for (const auto& entry : clip.objects) {
            if (entry.data.parentObjectId == oldId) {
                cloneObject(entry.sourceId, newId, newCollection);
            }
        }
        return newId;
    };

    std::function<int(int, int)> cloneCollection = [&](int oldId, int newParent) -> int {
        const auto found = clipCollections.find(oldId);
        if (found == clipCollections.end()) {
            return -1;
        }
        SceneCollection created;
        created.id = AllocateId();
        created.name = UniqueCollectionName(found->second->name);
        created.parentCollectionId = newParent;
        const int newId = created.id;
        collections_.push_back(created);
        newCollectionIds[oldId] = newId;
        for (const auto& entry : clip.collections) {
            if (entry.data.parentCollectionId == oldId) {
                cloneCollection(entry.sourceId, newId);
            }
        }
        for (const auto& entry : clip.objects) {
            if (entry.data.collectionId == oldId && entry.data.parentObjectId == -1) {
                cloneObject(entry.sourceId, -1, newId);
            }
        }
        return newId;
    };

    std::vector<int> pastedCollections;
    std::vector<int> pastedObjects;
    std::vector<SceneClipboard::RootEntry> remaining;

    for (const auto& root : clip.roots) {
        bool valid = true;
        bool consumed = false;
        if (root.collection) {
            if (root.sourceId == rootId_) {
                consumed = true;
            } else if (clip.cut) {
                if (!IsCollection(root.sourceId)) {
                    consumed = true;
                } else {
                    const SceneCollection* original = FindCollection(root.sourceId);
                    const int ancestorCheck = targetObjectId >= 0
                                                  ? FindObject(targetObjectId)->collectionId
                                                  : targetCollectionId;
                    if (IsAncestorCollection(root.sourceId, ancestorCheck)) {
                        valid = false;
                    } else if (targetObjectId < 0 &&
                               original->parentCollectionId == targetCollectionId) {
                        consumed = true;
                    }
                }
            }
            if (valid && !consumed) {
                const int newId = cloneCollection(root.sourceId, targetCollectionId);
                if (newId >= 0) {
                    newRoots.push_back(newId);
                    pastedCollections.push_back(root.sourceId);
                }
            }
        } else {
            const auto found = clipObjects.find(root.sourceId);
            if (found == clipObjects.end()) {
                consumed = true;
            } else {
                int newParent = targetObjectId;
                int destinationCollection = targetCollectionId;
                if (newParent >= 0) {
                    destinationCollection = FindObject(newParent)->collectionId;
                }
                if (clip.cut) {
                    if (!IsObject(root.sourceId)) {
                        consumed = true;
                    } else if (newParent >= 0 && IsAncestorObject(root.sourceId, newParent)) {
                        valid = false;
                    } else if (newParent < 0 && found->second->parentObjectId == -1 &&
                               found->second->collectionId == destinationCollection) {
                        consumed = true;
                    }
                }
                if (valid && !consumed) {
                    const int newId = cloneObject(root.sourceId, newParent, destinationCollection);
                    if (newId >= 0) {
                        newRoots.push_back(newId);
                        pastedObjects.push_back(root.sourceId);
                    }
                }
            }
        }
        if (clip.cut && valid && !consumed) {
            // Pasted: drop this entry from the cut clipboard.
            continue;
        }
        if (clip.cut && !valid) {
            remaining.push_back(root);
            continue;
        }
        // Copy keeps all roots; a cut consumes pasted / already-gone entries.
        if (!clip.cut) {
            remaining.push_back(root);
        }
    }

    if (clip.cut) {
        for (int id : pastedObjects) {
            DeleteObject(id);
        }
        for (int id : pastedCollections) {
            DeleteCollection(id);
        }
        // Originals are gone now, so restored names no longer collide.
        for (const auto& entry : clip.collections) {
            const auto mapped = newCollectionIds.find(entry.sourceId);
            if (mapped != newCollectionIds.end()) {
                std::string error;
                (void)RenameCollection(mapped->second, entry.data.name, error);
            }
        }
        for (const auto& entry : clip.objects) {
            const auto mapped = newObjectIds.find(entry.sourceId);
            if (mapped != newObjectIds.end()) {
                std::string error;
                (void)RenameObject(mapped->second, entry.data.name, error);
            }
        }
        clip.roots = std::move(remaining);
        if (clip.roots.empty()) {
            clip.cut = false;
        }
    }
    return newRoots;
}

std::string SceneDocument::ToJson() const {
    json document;
    document["version"] = 1;
    document["rootCollection"] = rootId_;
    json collections = json::array();
    for (const SceneCollection& collection : collections_) {
        json item;
        item["id"] = collection.id;
        item["name"] = collection.name;
        if (collection.id == rootId_) {
            item["parent"] = nullptr;
        } else {
            item["parent"] = collection.parentCollectionId;
        }
        collections.push_back(std::move(item));
    }
    document["collections"] = std::move(collections);

    json objects = json::array();
    for (const SceneObject& object : objects_) {
        json item;
        item["id"] = object.id;
        item["name"] = object.name;
        item["type"] = "Empty";
        item["collection"] = object.collectionId;
        if (object.parentObjectId >= 0) {
            item["parent"] = object.parentObjectId;
        } else {
            item["parent"] = nullptr;
        }
        // An Empty owns exactly one component. The name is an object property,
        // not a component.
        item["components"] = json::array({"Transform"});
        json transform;
        transform["position"] = Vec3Json(object.transform.position);
        transform["rotation"] = Vec3Json(object.transform.rotation);
        transform["scale"] = Vec3Json(object.transform.scale);
        item["transform"] = std::move(transform);
        objects.push_back(std::move(item));
    }
    document["objects"] = std::move(objects);
    return document.dump(2) + "\n";
}

bool SceneDocument::LoadFromJson(const std::string& text) {
    Reset();
    bool blank = true;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            blank = false;
            break;
        }
    }
    if (blank) {
        return false;
    }
    json document;
    try {
        document = json::parse(text);
    } catch (...) {
        return false;
    }
    if (!document.is_object()) {
        return false;
    }

    collections_.clear();
    objects_.clear();
    std::unordered_set<int> usedIds;
    int maxId = 0;

    if (document.contains("collections") && document["collections"].is_array()) {
        for (const json& item : document["collections"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) {
                continue;
            }
            const int id = item["id"].get<int>();
            if (id <= 0 || usedIds.count(id) > 0) {
                continue;
            }
            SceneCollection collection;
            collection.id = id;
            collection.name = item.value("name", std::string(kDefaultCollectionName));
            if (collection.name.empty()) {
                collection.name = kDefaultCollectionName;
            }
            if (item.contains("parent") && item["parent"].is_number_integer()) {
                collection.parentCollectionId = item["parent"].get<int>();
            }
            collections_.push_back(std::move(collection));
            usedIds.insert(id);
            maxId = std::max(maxId, id);
        }
    }

    int root = 0;
    if (document.contains("rootCollection") && document["rootCollection"].is_number_integer()) {
        const int candidate = document["rootCollection"].get<int>();
        if (usedIds.count(candidate) > 0) {
            root = candidate;
        }
    }
    if (root == 0) {
        for (const SceneCollection& collection : collections_) {
            if (collection.parentCollectionId == -1 ||
                collection.parentCollectionId == collection.id ||
                usedIds.count(collection.parentCollectionId) == 0) {
                root = collection.id;
                break;
            }
        }
    }
    if (root == 0 && !collections_.empty()) {
        root = collections_.front().id;
    }
    if (root == 0) {
        root = maxId + 1;
        collections_.insert(collections_.begin(), {root, kRootCollectionName, -1});
        usedIds.insert(root);
        maxId = std::max(maxId, root);
    }
    rootId_ = root;

    for (SceneCollection& collection : collections_) {
        if (collection.id == rootId_) {
            collection.parentCollectionId = -1;
        } else if (collection.parentCollectionId == -1 ||
                   collection.parentCollectionId == collection.id ||
                   !FindCollection(collection.parentCollectionId)) {
            collection.parentCollectionId = rootId_;
        }
    }
    // Break any parent cycles by attaching the offending collections to root.
    for (SceneCollection& collection : collections_) {
        if (collection.id == rootId_) {
            continue;
        }
        std::unordered_set<int> seen;
        int current = collection.id;
        size_t guard = 0;
        while (current != rootId_ && current != -1 && guard++ <= collections_.size()) {
            if (!seen.insert(current).second) {
                FindCollection(collection.id)->parentCollectionId = rootId_;
                break;
            }
            const SceneCollection* next = FindCollection(current);
            if (!next) {
                FindCollection(collection.id)->parentCollectionId = rootId_;
                break;
            }
            current = next->parentCollectionId;
        }
        if (current == -1 && collection.id != rootId_) {
            FindCollection(collection.id)->parentCollectionId = rootId_;
        }
    }
    // The root must be first for deterministic serialization.
    auto rootIt = FindCollectionIt(rootId_);
    if (rootIt != collections_.end() && rootIt != collections_.begin()) {
        SceneCollection rootCopy = *rootIt;
        collections_.erase(rootIt);
        collections_.insert(collections_.begin(), rootCopy);
    }

    if (document.contains("objects") && document["objects"].is_array()) {
        for (const json& item : document["objects"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) {
                continue;
            }
            const int id = item["id"].get<int>();
            if (id <= 0 || usedIds.count(id) > 0) {
                continue;
            }
            SceneObject object;
            object.id = id;
            object.name = item.value("name", std::string(kDefaultObjectName));
            if (object.name.empty()) {
                object.name = kDefaultObjectName;
            }
            object.collectionId = item.value("collection", rootId_);
            if (!FindCollection(object.collectionId)) {
                object.collectionId = rootId_;
            }
            if (item.contains("parent") && item["parent"].is_number_integer()) {
                object.parentObjectId = item["parent"].get<int>();
            }
            if (item.contains("transform") && item["transform"].is_object()) {
                const json& transform = item["transform"];
                object.transform.position =
                    ParseVec3(transform, "position", SceneTransform{}.position);
                object.transform.rotation =
                    ParseVec3(transform, "rotation", SceneTransform{}.rotation);
                object.transform.scale = ParseVec3(transform, "scale", SceneTransform{}.scale);
            }
            objects_.push_back(std::move(object));
            usedIds.insert(id);
            maxId = std::max(maxId, id);
        }
    }
    nextId_ = maxId + 1;

    for (SceneObject& object : objects_) {
        if (object.parentObjectId == object.id || !FindObject(object.parentObjectId)) {
            object.parentObjectId = -1;
            continue;
        }
        if (object.parentObjectId == -1) {
            continue;
        }
        bool cycle = false;
        int current = object.parentObjectId;
        size_t guard = 0;
        while (current != -1 && guard++ <= objects_.size()) {
            if (current == object.id) {
                cycle = true;
                break;
            }
            const SceneObject* parent = FindObject(current);
            if (!parent) {
                break;
            }
            current = parent->parentObjectId;
        }
        if (cycle) {
            object.parentObjectId = -1;
        }
    }
    // A child object always shares its parent's collection.
    std::function<void(int, int)> syncCollection = [&](int objectId, int collectionId) {
        SceneObject* object = FindObject(objectId);
        if (!object) {
            return;
        }
        object->collectionId = collectionId;
        const std::vector<int> children = ChildObjectIds(objectId);
        for (int child : children) {
            syncCollection(child, collectionId);
        }
    };
    for (const SceneObject& object : objects_) {
        if (object.parentObjectId == -1) {
            const int collection =
                FindCollection(object.collectionId) ? object.collectionId : rootId_;
            syncCollection(object.id, collection);
        }
    }
    return true;
}

bool SceneDocument::LoadFromFile(const std::filesystem::path& path) {
    Reset();
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return LoadFromJson(buffer.str());
}

bool SceneDocument::SaveToFile(const std::filesystem::path& path) const {
    if (path.empty()) {
        return false;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << ToJson();
    stream.flush();
    return stream.good();
}

} // namespace intro
