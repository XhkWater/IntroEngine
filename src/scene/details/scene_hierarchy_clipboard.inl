// Hierarchy queries, selection copy/paste, and local/world transforms.
Mat4 SceneDocument::LocalMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object ? SceneLocalMatrix(object->transform) : IdentityMat4();
}

Mat4 SceneDocument::WorldMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return IdentityMat4();
    }
    const Mat4 local = SceneLocalMatrix(object->transform);
    if (object->parentObjectId < 0 || !IsObject(object->parentObjectId)) {
        return local;
    }
    const Mat4 parentWorld = WorldMatrix(object->parentObjectId);
    return MultiplyMat4(MultiplyMat4(parentWorld, object->parentInverse), local);
}

bool SceneDocument::ClearObjectParent(int objectId) {
    SceneObject* object = FindObject(objectId);
    if (!object || object->parentObjectId == -1) {
        return false;
    }
    object->parentObjectId = -1;
    object->parentInverse = IdentityMat4();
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
        CanonicalizeComponents(created);
        created.parentObjectId = newParent;
        created.collectionId = newCollection;
        if (newParent < 0) {
            created.parentInverse = IdentityMat4();
        }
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
