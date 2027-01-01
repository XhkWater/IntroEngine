// Blender-style scene Append / Link: clone another scene's hierarchy and keep
// linked copies refreshable from their source .iscene file.
bool SceneDocument::SceneObjectIsLinked(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object != nullptr && !object->linkedSceneFile.empty();
}

bool SceneDocument::SceneCollectionIsLinked(int collectionId) const {
    const SceneCollection* collection = FindCollection(collectionId);
    return collection != nullptr && !collection->linkedSceneFile.empty();
}

bool SceneDocument::IsLinkedSceneFile(const std::string& sceneFile) const {
    return std::find(linkedScenes_.begin(), linkedScenes_.end(), sceneFile) !=
           linkedScenes_.end();
}

std::vector<int> SceneDocument::AppendScene(const SceneDocument& source,
                                            int targetCollectionId, int targetObjectId,
                                            std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error != nullptr) {
            *error = message;
        }
        return std::vector<int>{};
    };
    if (error != nullptr) {
        error->clear();
    }
    if (source.RootCollection() <= 0 || source.FindCollection(source.RootCollection()) == nullptr) {
        return fail("源场景无效");
    }
    if (targetObjectId >= 0) {
        const SceneObject* parent = FindObject(targetObjectId);
        if (parent == nullptr || !parent->linkedSceneFile.empty()) {
            return fail("目标物体不可用或为只读关联数据");
        }
        targetCollectionId = parent->collectionId;
    }
    const SceneCollection* targetCollection = FindCollection(targetCollectionId);
    if (targetCollection == nullptr || !targetCollection->linkedSceneFile.empty()) {
        return fail("目标集合不可用或为只读关联数据");
    }
    if (&source == this) {
        return fail("不能把场景追加到自身");
    }

    std::unordered_map<int, int> objectMap;
    std::unordered_map<int, int> collectionMap;
    std::vector<int> newObjects;
    std::vector<int> newRoots;

    std::function<int(int, int, int)> cloneObject = [&](int sourceId, int newParent,
                                                         int newCollection) -> int {
        const SceneObject* original = source.FindObject(sourceId);
        if (original == nullptr) {
            return -1;
        }
        SceneObject created = *original;
        created.id = AllocateId();
        created.name = UniqueObjectName(original->name);
        CanonicalizeComponents(created);
        created.linkedSceneFile.clear();
        created.collectionId = newCollection;
        created.parentObjectId = newParent;
        if (newParent < 0) {
            created.parentInverse = IdentityMat4();
        }
        const int newId = created.id;
        objects_.push_back(std::move(created));
        objectMap[sourceId] = newId;
        newObjects.push_back(newId);
        for (int childId : source.ChildObjectIds(sourceId)) {
            (void)cloneObject(childId, newId, newCollection);
        }
        return newId;
    };

    std::function<int(int, int)> cloneCollection = [&](int sourceId, int newParent) -> int {
        const SceneCollection* original = source.FindCollection(sourceId);
        if (original == nullptr) {
            return -1;
        }
        SceneCollection created;
        created.id = AllocateId();
        created.name = UniqueCollectionName(original->name);
        created.parentCollectionId = newParent;
        const int newId = created.id;
        collections_.push_back(created);
        collectionMap[sourceId] = newId;
        newRoots.push_back(newId);
        for (int childId : source.ChildCollectionIds(sourceId)) {
            (void)cloneCollection(childId, newId);
        }
        for (int objectId : source.RootObjectIdsInCollection(sourceId)) {
            (void)cloneObject(objectId, -1, newId);
        }
        return newId;
    };

    collectionMap[source.RootCollection()] = targetCollectionId;
    for (int childId : source.ChildCollectionIds(source.RootCollection())) {
        (void)cloneCollection(childId, targetCollectionId);
    }
    for (int objectId : source.RootObjectIdsInCollection(source.RootCollection())) {
        const int newId = cloneObject(objectId, targetObjectId, targetCollectionId);
        if (newId >= 0 && targetObjectId < 0) {
            newRoots.push_back(newId);
        }
    }

    // Repoint bone constraints that referenced imported objects; references
    // to objects left behind in the source scene cannot be valid here.
    for (int newId : newObjects) {
        SceneObject* object = FindObject(newId);
        if (object == nullptr) {
            continue;
        }
        for (SceneBone& bone : object->bones) {
            SceneBoneChildOf& constraint = bone.childOf;
            if (!constraint.enabled) {
                continue;
            }
            const auto mapped = objectMap.find(constraint.targetObjectId);
            if (mapped == objectMap.end()) {
                constraint = SceneBoneChildOf{};
                continue;
            }
            constraint.targetObjectId = mapped->second;
        }
    }

    // Actions reference objects by id, so copy their clips with remapped track
    // keys. Name collisions receive Blender-style .001 suffixes.
    for (const SceneActionClip& sourceClip : source.Actions()) {
        SceneActionClip clip = sourceClip;
        std::string name = sourceClip.name;
        if (FindAction(name) != nullptr) {
            for (int suffix = 1; suffix < 100000; ++suffix) {
                const std::string candidate = NumberedName(sourceClip.name, suffix);
                if (FindAction(candidate) == nullptr) {
                    name = candidate;
                    break;
                }
            }
        }
        clip.name = name;
        clip.tracks.clear();
        for (const auto& track : sourceClip.tracks) {
            const auto mapped = objectMap.find(track.first);
            if (mapped != objectMap.end()) {
                clip.tracks[mapped->second] = track.second;
            }
        }
        actions_.push_back(std::move(clip));
    }

    if (defaultCameraId_ < 0) {
        const int sourceCamera = source.ExplicitDefaultCameraId();
        const auto mapped = objectMap.find(sourceCamera);
        if (mapped != objectMap.end()) {
            defaultCameraId_ = mapped->second;
        }
    }
    return newRoots;
}

bool SceneDocument::ReplaceLinkedScene(const std::string& sceneFile,
                                       const SceneDocument& source, std::string* error) {
    if (sceneFile.empty()) {
        if (error != nullptr) {
            *error = "关联场景路径为空";
        }
        return false;
    }
    if (source.FindCollection(source.RootCollection()) == nullptr) {
        if (error != nullptr) {
            *error = "关联场景无效";
        }
        return false;
    }
    if (!IsLinkedSceneFile(sceneFile)) {
        linkedScenes_.push_back(sceneFile);
    }

    int targetRoot = -1;
    for (const SceneCollection& collection : collections_) {
        if (collection.parentCollectionId == rootId_ &&
            collection.linkedSceneFile == sceneFile) {
            targetRoot = collection.id;
            break;
        }
    }
    if (targetRoot < 0) {
        std::filesystem::path displayPath = std::filesystem::u8path(sceneFile);
        std::string baseName = displayPath.stem().empty()
                                   ? std::string(Tr("关联场景"))
                                   : displayPath.stem().string();
        SceneCollection collection;
        collection.id = AllocateId();
        collection.name = UniqueCollectionName(baseName);
        collection.parentCollectionId = rootId_;
        collection.linkedSceneFile = sceneFile;
        targetRoot = collection.id;
        collections_.push_back(std::move(collection));
    } else {
        // Remove only the old materialized contents. The linked root itself
        // keeps its id so undo selections and the outliner stay stable.
        std::vector<int> descendants{targetRoot};
        for (size_t i = 0; i < descendants.size(); ++i) {
            for (int child : ChildCollectionIds(descendants[i])) {
                if (std::find(descendants.begin(), descendants.end(), child) ==
                    descendants.end()) {
                    descendants.push_back(child);
                }
            }
        }
        if (descendants.size() > 1) {
            const std::vector<int> childIds(descendants.begin() + 1, descendants.end());
            objects_.erase(
                std::remove_if(objects_.begin(), objects_.end(),
                               [&](const SceneObject& object) {
                                   return std::find(childIds.begin(), childIds.end(),
                                                    object.collectionId) != childIds.end();
                               }),
                objects_.end());
            collections_.erase(
                std::remove_if(collections_.begin(), collections_.end(),
                               [&](const SceneCollection& collection) {
                                   return collection.id != targetRoot &&
                                          std::find(childIds.begin(), childIds.end(),
                                                    collection.id) != childIds.end();
                               }),
                collections_.end());
        }
        objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                      [&](const SceneObject& object) {
                                          return object.collectionId == targetRoot;
                                      }),
                       objects_.end());
    }

    std::unordered_map<int, int> objectMap;
    std::unordered_map<int, int> collectionMap;
    std::vector<int> newObjects;
    collectionMap[source.RootCollection()] = targetRoot;

    std::function<int(int, int, int)> cloneObject = [&](int sourceId, int newParent,
                                                         int newCollection) -> int {
        const SceneObject* original = source.FindObject(sourceId);
        if (original == nullptr) {
            return -1;
        }
        SceneObject created = *original;
        created.id = AllocateId();
        created.name = UniqueObjectName(original->name);
        CanonicalizeComponents(created);
        created.linkedSceneFile = sceneFile;
        created.collectionId = newCollection;
        created.parentObjectId = newParent;
        if (newParent < 0) {
            created.parentInverse = IdentityMat4();
        }
        const int newId = created.id;
        objects_.push_back(std::move(created));
        objectMap[sourceId] = newId;
        newObjects.push_back(newId);
        for (int childId : source.ChildObjectIds(sourceId)) {
            (void)cloneObject(childId, newId, newCollection);
        }
        return newId;
    };

    std::function<int(int, int)> cloneCollection = [&](int sourceId, int newParent) -> int {
        const SceneCollection* original = source.FindCollection(sourceId);
        if (original == nullptr) {
            return -1;
        }
        SceneCollection created;
        created.id = AllocateId();
        created.name = UniqueCollectionName(original->name);
        created.parentCollectionId = newParent;
        created.linkedSceneFile = sceneFile;
        const int newId = created.id;
        collections_.push_back(created);
        collectionMap[sourceId] = newId;
        for (int childId : source.ChildCollectionIds(sourceId)) {
            (void)cloneCollection(childId, newId);
        }
        for (int objectId : source.RootObjectIdsInCollection(sourceId)) {
            (void)cloneObject(objectId, -1, newId);
        }
        return newId;
    };

    for (int childId : source.ChildCollectionIds(source.RootCollection())) {
        (void)cloneCollection(childId, targetRoot);
    }
    for (int objectId : source.RootObjectIdsInCollection(source.RootCollection())) {
        (void)cloneObject(objectId, -1, targetRoot);
    }
    for (int newId : newObjects) {
        SceneObject* object = FindObject(newId);
        if (object == nullptr) {
            continue;
        }
        for (SceneBone& bone : object->bones) {
            SceneBoneChildOf& constraint = bone.childOf;
            if (!constraint.enabled) {
                continue;
            }
            const auto mapped = objectMap.find(constraint.targetObjectId);
            if (mapped == objectMap.end()) {
                constraint = SceneBoneChildOf{};
            } else {
                constraint.targetObjectId = mapped->second;
            }
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool SceneDocument::LinkScene(const SceneDocument& source,
                              const std::filesystem::path& sceneDirectory,
                              const std::string& sceneFile, std::string* error) {
    (void)sceneDirectory;
    std::string message;
    if (!ReplaceLinkedScene(sceneFile, source, &message)) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool SceneDocument::RefreshLinkedScenes(const std::filesystem::path& sceneDirectory,
                                        std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    bool allOk = true;
    std::string firstError;
    const std::vector<std::string> references = linkedScenes_;
    for (const std::string& reference : references) {
        std::filesystem::path resolved = std::filesystem::u8path(reference);
        if (resolved.is_relative()) {
            resolved = sceneDirectory / resolved;
        }
        std::ifstream stream(resolved, std::ios::binary);
        if (!stream) {
            allOk = false;
            if (firstError.empty()) {
                firstError = std::string(Tr("无法读取关联场景：")) + reference;
            }
            continue;
        }
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        SceneDocument source;
        if (!source.LoadFromJson(buffer.str())) {
            allOk = false;
            if (firstError.empty()) {
                firstError = std::string(Tr("关联场景格式无效：")) + reference;
            }
            continue;
        }
        std::string message;
        if (!ReplaceLinkedScene(reference, source, &message)) {
            allOk = false;
            if (firstError.empty()) {
                firstError = message;
            }
        }
    }
    if (!allOk && error != nullptr) {
        *error = firstError;
    }
    return allOk;
}
