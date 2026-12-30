// Hierarchy queries, selection copy/paste, and local/world transforms.
Mat4 SceneBoneAtHeadMatrix(const SceneBone& bone) {
    // T(head) * R * T(-head). A zero rotation collapses to identity, which
    // keeps the rest pose exact regardless of bone length or head position.
    SceneTransform rotation;
    rotation.rotation = bone.rotation;
    const Mat4 rotate = SceneLocalMatrix(rotation);
    Mat4 matrix = rotate;
    const float head[3] = {bone.head.x, bone.head.y, bone.head.z};
    for (int row = 0; row < 3; ++row) {
        const float rotatedHead = rotate.m[row][0] * bone.head.x +
                                  rotate.m[row][1] * bone.head.y +
                                  rotate.m[row][2] * bone.head.z;
        matrix.m[row][3] = head[row] - rotatedHead;
    }
    return matrix;
}

std::vector<Mat4> SceneBonePoseMatrices(const std::vector<SceneBone>& bones) {
    const size_t count = bones.size();
    std::vector<Mat4> matrices(count, IdentityMat4());
    std::vector<uint8_t> state(count, 0);
    std::function<void(size_t)> visit = [&](size_t index) {
        if (index >= count || state[index] == 2) {
            return;
        }
        if (state[index] == 1) {
            return; // A cycle is cut at this edge and treated as a root.
        }
        state[index] = 1;
        Mat4 parentPose = IdentityMat4();
        const int parent = bones[index].parent;
        if (parent >= 0 && static_cast<size_t>(parent) < count &&
            static_cast<size_t>(parent) != index) {
            visit(static_cast<size_t>(parent));
            if (state[static_cast<size_t>(parent)] == 2) {
                parentPose = matrices[static_cast<size_t>(parent)];
            }
        }
        matrices[index] = MultiplyMat4(parentPose, SceneBoneAtHeadMatrix(bones[index]));
        state[index] = 2;
    };
    for (size_t i = 0; i < count; ++i) {
        visit(i);
    }
    return matrices;
}

namespace {
Mat4 SceneBoneBlendMatrices(const Mat4& from, const Mat4& to, float weight) {
    Mat4 result;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            result.m[row][column] =
                from.m[row][column] * (1.0f - weight) + to.m[row][column] * weight;
        }
    }
    return result;
}

bool SceneBoneChildOfTargetLocal(const SceneDocument& doc, const SceneObject& owner,
                                 const Mat4& ownerWorldInverse, int ownerBoneIndex,
                                 const std::vector<Mat4>& ownerBasePoses, Mat4* out) {
    if (ownerBoneIndex < 0 || static_cast<size_t>(ownerBoneIndex) >= owner.bones.size()) {
        return false;
    }
    const SceneBoneChildOf& constraint =
        owner.bones[static_cast<size_t>(ownerBoneIndex)].childOf;
    const SceneObject* target = doc.FindObject(constraint.targetObjectId);
    if (!target) {
        return false;
    }
    Mat4 targetLocal = IdentityMat4();
    if (target->id == owner.id) {
        if (constraint.targetBone >= 0 &&
            static_cast<size_t>(constraint.targetBone) < ownerBasePoses.size()) {
            targetLocal = ownerBasePoses[static_cast<size_t>(constraint.targetBone)];
        }
    } else {
        const std::vector<Mat4> targetPoses = SceneBonePoseMatrices(target->bones);
        Mat4 targetPose = IdentityMat4();
        if (constraint.targetBone >= 0 &&
            static_cast<size_t>(constraint.targetBone) < targetPoses.size()) {
            targetPose = targetPoses[static_cast<size_t>(constraint.targetBone)];
        }
        const Mat4 targetWorld = MultiplyMat4(doc.WorldMatrix(target->id), targetPose);
        targetLocal = MultiplyMat4(ownerWorldInverse, targetWorld);
    }
    if (out != nullptr) {
        *out = targetLocal;
    }
    return true;
}
} // namespace

std::vector<Mat4> SceneBonePoseMatrices(const SceneDocument& doc, int objectId) {
    const SceneObject* owner = doc.FindObject(objectId);
    if (!owner || owner->bones.empty()) {
        return {};
    }
    const size_t count = owner->bones.size();
    const std::vector<Mat4> base = SceneBonePoseMatrices(owner->bones);
    std::vector<Mat4> matrices(count, IdentityMat4());
    std::vector<uint8_t> state(count, 0);
    Mat4 ownerWorldInverse = IdentityMat4();
    if (!InvertMat4(doc.WorldMatrix(objectId), ownerWorldInverse)) {
        ownerWorldInverse = IdentityMat4();
    }
    std::function<void(size_t)> visit = [&](size_t index) {
        if (index >= count || state[index] == 2) {
            return;
        }
        if (state[index] == 1) {
            return; // malformed cycle: the edge is cut and acts as a root
        }
        state[index] = 1;
        Mat4 parentPose = IdentityMat4();
        const int parent = owner->bones[index].parent;
        if (parent >= 0 && static_cast<size_t>(parent) < count &&
            static_cast<size_t>(parent) != index) {
            visit(static_cast<size_t>(parent));
            if (state[static_cast<size_t>(parent)] == 2) {
                parentPose = matrices[static_cast<size_t>(parent)];
            }
        }
        Mat4 pose = MultiplyMat4(parentPose, SceneBoneAtHeadMatrix(owner->bones[index]));
        const SceneBoneChildOf& constraint = owner->bones[index].childOf;
        const float influence = std::clamp(constraint.influence, 0.0f, 1.0f);
        Mat4 targetLocal = IdentityMat4();
        if (constraint.enabled && influence > 0.0f &&
            SceneBoneChildOfTargetLocal(doc, *owner, ownerWorldInverse,
                                        static_cast<int>(index), base, &targetLocal)) {
            // Child Of replaces this bone's hierarchy pose with the target
            // pose; its own children then inherit the result through visit().
            const Mat4 driven = MultiplyMat4(targetLocal, constraint.inverse);
            pose = SceneBoneBlendMatrices(pose, driven, influence);
        }
        matrices[index] = pose;
        state[index] = 2;
    };
    for (size_t i = 0; i < count; ++i) {
        visit(i);
    }
    return matrices;
}

bool SceneBoneComputeChildOfInverse(const SceneDocument& doc, int objectId, int boneIndex,
                                    Mat4* outInverse) {
    const SceneObject* owner = doc.FindObject(objectId);
    if (!owner || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= owner->bones.size()) {
        return false;
    }
    const std::vector<Mat4> current = SceneBonePoseMatrices(doc, objectId);
    if (static_cast<size_t>(boneIndex) >= current.size()) {
        return false;
    }
    Mat4 ownerWorldInverse = IdentityMat4();
    if (!InvertMat4(doc.WorldMatrix(objectId), ownerWorldInverse)) {
        return false;
    }
    Mat4 targetLocal = IdentityMat4();
    if (!SceneBoneChildOfTargetLocal(doc, *owner, ownerWorldInverse, boneIndex,
                                     SceneBonePoseMatrices(owner->bones), &targetLocal)) {
        return false;
    }
    Mat4 targetInverse = IdentityMat4();
    if (!InvertMat4(targetLocal, targetInverse)) {
        return false;
    }
    const Mat4 result = MultiplyMat4(targetInverse, current[static_cast<size_t>(boneIndex)]);
    if (outInverse != nullptr) {
        *outInverse = result;
    }
    return true;
}

bool SceneBoneCanSetParent(const std::vector<SceneBone>& bones, int boneIndex,
                           int newParent) {
    if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= bones.size()) {
        return false;
    }
    if (newParent == bones[static_cast<size_t>(boneIndex)].parent) {
        return false;
    }
    if (newParent < 0) {
        return true;
    }
    if (newParent == boneIndex || static_cast<size_t>(newParent) >= bones.size()) {
        return false;
    }
    // Walk up from the prospective parent. Reaching the bone being moved means
    // the new edge would close a cycle.
    int current = newParent;
    for (size_t guard = 0; current >= 0 && guard <= bones.size(); ++guard) {
        if (current == boneIndex) {
            return false;
        }
        if (static_cast<size_t>(current) >= bones.size()) {
            break;
        }
        current = bones[static_cast<size_t>(current)].parent;
    }
    return true;
}

bool SceneBoneSetParent(std::vector<SceneBone>& bones, int boneIndex, int newParent) {
    if (!SceneBoneCanSetParent(bones, boneIndex, newParent)) {
        return false;
    }
    bones[static_cast<size_t>(boneIndex)].parent = newParent;
    return true;
}

Vec3 SceneBoneClosestPointOnSegment(const Vec3& point, const Vec3& head, const Vec3& tail) {
    const Vec3 segment{tail.x - head.x, tail.y - head.y, tail.z - head.z};
    const float lengthSq = segment.x * segment.x + segment.y * segment.y + segment.z * segment.z;
    if (lengthSq <= 1.0e-12f) {
        return head;
    }
    const float px = point.x - head.x;
    const float py = point.y - head.y;
    const float pz = point.z - head.z;
    const float t = std::clamp((px * segment.x + py * segment.y + pz * segment.z) / lengthSq,
                               0.0f, 1.0f);
    return Vec3{head.x + segment.x * t, head.y + segment.y * t, head.z + segment.z * t};
}

std::vector<Vec3> SceneDeformedMeshVertices(const SceneObject& object) {
    std::vector<Vec3> result;
    if (!object.mesh.has_value() || object.bones.empty()) {
        return result;
    }
    const std::vector<Mat4> poses = SceneBonePoseMatrices(object.bones);
    result.reserve(object.mesh->vertices.size());
    for (const Vec3& vertex : object.mesh->vertices) {
        size_t nearest = 0;
        float nearestDistanceSq = std::numeric_limits<float>::max();
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const Vec3 closest = SceneBoneClosestPointOnSegment(
                vertex, object.bones[b].head, object.bones[b].tail);
            const float dx = vertex.x - closest.x;
            const float dy = vertex.y - closest.y;
            const float dz = vertex.z - closest.z;
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq < nearestDistanceSq) {
                nearestDistanceSq = distanceSq;
                nearest = b;
            }
        }
        const Mat4& pose = poses[nearest];
        result.push_back(Vec3{
            pose.m[0][0] * vertex.x + pose.m[0][1] * vertex.y + pose.m[0][2] * vertex.z +
                pose.m[0][3],
            pose.m[1][0] * vertex.x + pose.m[1][1] * vertex.y + pose.m[1][2] * vertex.z +
                pose.m[1][3],
            pose.m[2][0] * vertex.x + pose.m[2][1] * vertex.y + pose.m[2][2] * vertex.z +
                pose.m[2][3]});
    }
    return result;
}

std::vector<Vec3> SceneDeformedMeshVertices(const SceneDocument& doc,
                                            const SceneObject& object) {
    std::vector<Vec3> result;
    if (!object.mesh.has_value() || object.bones.empty()) {
        return result;
    }
    const std::vector<Mat4> poses = SceneBonePoseMatrices(doc, object.id);
    result.reserve(object.mesh->vertices.size());
    for (const Vec3& vertex : object.mesh->vertices) {
        size_t nearest = 0;
        float nearestDistanceSq = std::numeric_limits<float>::max();
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const Vec3 closest = SceneBoneClosestPointOnSegment(
                vertex, object.bones[b].head, object.bones[b].tail);
            const float dx = vertex.x - closest.x;
            const float dy = vertex.y - closest.y;
            const float dz = vertex.z - closest.z;
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq < nearestDistanceSq) {
                nearestDistanceSq = distanceSq;
                nearest = b;
            }
        }
        const Mat4& pose = poses[nearest];
        result.push_back(Vec3{
            pose.m[0][0] * vertex.x + pose.m[0][1] * vertex.y + pose.m[0][2] * vertex.z +
                pose.m[0][3],
            pose.m[1][0] * vertex.x + pose.m[1][1] * vertex.y + pose.m[1][2] * vertex.z +
                pose.m[1][3],
            pose.m[2][0] * vertex.x + pose.m[2][1] * vertex.y + pose.m[2][2] * vertex.z +
                pose.m[2][3]});
    }
    return result;
}

Mat4 SceneDocument::LocalMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object ? SceneLocalMatrix(object->transform) : IdentityMat4();
}

Mat4 SceneDocument::WorldMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return IdentityMat4();
    }
    // Rendering may override the local pose (Rigidbody auto interpolation);
    // every other consumer sees the saved/simulated transform.
    const SceneTransform* transform = &object->transform;
    for (const auto& entry : presentationOverrides_) {
        if (entry.first == objectId) {
            transform = &entry.second;
            break;
        }
    }
    const Mat4 local = SceneLocalMatrix(*transform);
    if (object->parentObjectId < 0 || !IsObject(object->parentObjectId)) {
        return local;
    }
    const Mat4 parentWorld = WorldMatrix(object->parentObjectId);
    return MultiplyMat4(MultiplyMat4(parentWorld, object->parentInverse), local);
}

void SceneDocument::SetPresentationOverride(int objectId, const SceneTransform& transform) {
    for (auto& entry : presentationOverrides_) {
        if (entry.first == objectId) {
            entry.second = transform;
            return;
        }
    }
    presentationOverrides_.emplace_back(objectId, transform);
}

bool SceneDocument::ClearObjectParent(int objectId) {
    SceneObject* object = FindObject(objectId);
    if (!object || object->parentObjectId == -1) {
        return false;
    }
    if (!object->linkedSceneFile.empty()) {
        return false;
    }
    if (!SubtreeUiValidUnderParent(objectId, -1)) {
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
        SceneObject copied = *object;
        // Copying linked data creates an independent local snapshot; paste
        // must never keep the source link's read-only marker.
        copied.linkedSceneFile.clear();
        out.objects.push_back({objectId, std::move(copied)});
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
        SceneCollection copied = *collection;
        copied.linkedSceneFile.clear();
        out.collections.push_back({collectionId, std::move(copied)});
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
    const SceneCollection* targetCollection = FindCollection(targetCollectionId);
    if (targetCollection == nullptr || !targetCollection->linkedSceneFile.empty()) {
        return newRoots;
    }
    if (targetObjectId >= 0 && !IsObject(targetObjectId)) {
        targetObjectId = -1;
    }
    if (targetObjectId >= 0) {
        const SceneObject* targetObject = FindObject(targetObjectId);
        if (targetObject == nullptr || !targetObject->linkedSceneFile.empty()) {
            targetObjectId = -1;
        }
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
    // Child Of targets follow pasted objects by their new ids. A target that
    // was not part of this paste is dropped instead of pointing at an unrelated
    // original after the cloned object is edited.
    for (const auto& entry : clip.objects) {
        const auto mapped = newObjectIds.find(entry.sourceId);
        if (mapped == newObjectIds.end()) {
            continue;
        }
        SceneObject* cloned = FindObject(mapped->second);
        if (!cloned) {
            continue;
        }
        for (SceneBone& bone : cloned->bones) {
            const auto target = newObjectIds.find(bone.childOf.targetObjectId);
            if (target != newObjectIds.end()) {
                bone.childOf.targetObjectId = target->second;
            } else {
                bone.childOf = SceneBoneChildOf{};
            }
        }
    }
    // A copied widget can be pasted without its panel. Keep the invariant
    // that every widget lives below a panel by attaching such orphans to a
    // fresh panel in their destination collection.
    for (const auto& entry : newObjectIds) {
        const SceneObject* cloned = FindObject(entry.second);
        if (cloned != nullptr && cloned->ui.has_value() &&
            cloned->ui->type != SceneUiWidgetType::Panel &&
            NearestUiPanelAncestor(cloned->id) < 0) {
            (void)EnsureUiPanelForObject(cloned->id);
        }
    }
    return newRoots;
}
