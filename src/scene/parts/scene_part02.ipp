Mat4 SceneLocalMatrix(const SceneTransform& transform) {
    const float x = transform.rotation.x * kPi / 180.0f;
    const float y = transform.rotation.y * kPi / 180.0f;
    const float z = transform.rotation.z * kPi / 180.0f;
    const float cx = std::cos(x);
    const float sx = std::sin(x);
    const float cy = std::cos(y);
    const float sy = std::sin(y);
    const float cz = std::cos(z);
    const float sz = std::sin(z);
    Mat4 matrix{};
    // Blender XYZ Euler: R = Rz * Ry * Rx, then scale, then translate.
    matrix.m[0][0] = cz * cy * transform.scale.x;
    matrix.m[0][1] = (cz * sy * sx - sz * cx) * transform.scale.y;
    matrix.m[0][2] = (cz * sy * cx + sz * sx) * transform.scale.z;
    matrix.m[0][3] = transform.position.x;
    matrix.m[1][0] = sz * cy * transform.scale.x;
    matrix.m[1][1] = (sz * sy * sx + cz * cx) * transform.scale.y;
    matrix.m[1][2] = (sz * sy * cx - cz * sx) * transform.scale.z;
    matrix.m[1][3] = transform.position.y;
    matrix.m[2][0] = -sy * transform.scale.x;
    matrix.m[2][1] = cy * sx * transform.scale.y;
    matrix.m[2][2] = cy * cx * transform.scale.z;
    matrix.m[2][3] = transform.position.z;
    matrix.m[3][3] = 1.0f;
    return matrix;
}

SceneTransform DecomposeSceneMatrix(const Mat4& matrix) {
    SceneTransform transform;
    transform.position = {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};
    Vec3 c0{matrix.m[0][0], matrix.m[1][0], matrix.m[2][0]};
    Vec3 c1{matrix.m[0][1], matrix.m[1][1], matrix.m[2][1]};
    Vec3 c2{matrix.m[0][2], matrix.m[1][2], matrix.m[2][2]};
    float scaleX = Vec3Length(c0);
    float scaleY = Vec3Length(c1);
    float scaleZ = Vec3Length(c2);
    const float determinant = Vec3Dot(c0, Vec3Cross(c1, c2));
    if (determinant < 0.0f) {
        scaleX = -scaleX;
        c0 = Vec3Scale(c0, -1.0f);
    }
    transform.scale = {scaleX, scaleY, scaleZ};
    // Normalized columns of the rotation matrix: column0 = (R00,R10,R20),
    // column1 = (R01,R11,R21), column2 = (R02,R12,R22).
    const Vec3 col0 = Vec3Normalize(c0);
    const Vec3 col1 = Vec3Normalize(c1);
    const Vec3 col2 = Vec3Normalize(c2);
    const float sinY = std::clamp(-col0.z, -1.0f, 1.0f);
    float ex = 0.0f;
    float ey = 0.0f;
    float ez = 0.0f;
    if (std::fabs(sinY) < 0.999999f) {
        ey = std::asin(sinY);
        ex = std::atan2(col1.z, col2.z);
        ez = std::atan2(col0.y, col0.x);
    } else {
        ey = std::copysign(kPi * 0.5f, sinY);
        ex = std::atan2(-col2.y, col1.y);
        ez = 0.0f;
    }
    const float toDegrees = 180.0f / kPi;
    transform.rotation = {ex * toDegrees, ey * toDegrees, ez * toDegrees};
    return transform;
}

bool Mat4IsIdentity(const Mat4& matrix, float epsilon) {
    const Mat4 identity = IdentityMat4();
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            if (std::fabs(matrix.m[row][column] - identity.m[row][column]) > epsilon) {
                return false;
            }
        }
    }
    return true;
}

SceneDocument::SceneDocument() { Reset(); }

void SceneDocument::Reset() {
    collections_.clear();
    objects_.clear();
    rootId_ = 1;
    nextId_ = 2;
    defaultCameraId_ = -1;
    collections_.push_back({rootId_, kRootCollectionName, -1});
}

int SceneDocument::FirstCameraObjectId() const {
    for (const SceneObject& object : objects_) {
        if (object.camera.has_value()) {
            return object.id;
        }
    }
    return -1;
}

int SceneDocument::DefaultCameraId() const {
    if (defaultCameraId_ > 0) {
        const SceneObject* object = FindObject(defaultCameraId_);
        if (object && object->camera.has_value()) {
            return object->id;
        }
    }
    return FirstCameraObjectId();
}

bool SceneDocument::SetDefaultCameraId(int id, bool* changed) {
    int next = -1;
    if (id >= 0) {
        const SceneObject* object = FindObject(id);
        if (!object || !object->camera.has_value()) {
            return false;
        }
        next = id;
    }
    if (changed != nullptr) {
        *changed = next != defaultCameraId_;
    }
    defaultCameraId_ = next;
    return true;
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

bool SceneDocument::HasComponent(int objectId, SceneComponentType type) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return false;
    }
    return std::find(object->components.begin(), object->components.end(), type) !=
           object->components.end();
}

int SceneDocument::ComponentCount(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object ? static_cast<int>(object->components.size()) : 0;
}

bool SceneDocument::AddComponent(int objectId, SceneComponentType type, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (type == SceneComponentType::Transform) {
        // Every object is born with one Transform, so adding it again can
        // never succeed. This keeps exactly one Transform per object.
        error = "每个物体必须有且仅有一个 Transform 组件";
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        if (object->mesh.has_value()) {
            error = "该物体已拥有 Mesh 组件";
            return false;
        }
        // Adding a Mesh to an Empty (or a Light) gives it editable geometry:
        // the same unit cube used by the built-in 正方体 shape.
        object->mesh = MakeCubeSceneMesh();
        object->shapeKind = SceneShapeKind::Cube;
        // A fresh Mesh starts with every polygon on the first renderer; any
        // older per-face assignment referred to geometry that no longer exists.
        for (size_t r = 0; r < object->meshRenderers.size(); ++r) {
            object->meshRenderers[r].faces.clear();
            if (r == 0) {
                const size_t count = object->mesh->polygons.size();
                for (size_t p = 0; p < count; ++p) {
                    object->meshRenderers[r].faces.push_back(static_cast<uint32_t>(p));
                }
            }
        }
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::MeshRenderer) {
        // Mesh Renderers are a list: every add appends one more renderer with
        // a unique 编号. Only the first renderer owns all faces by default.
        SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
        if (object->meshRenderers.empty()) {
            renderer.id = SceneObjectUniqueMeshRendererId(*object, "默认");
            if (object->mesh.has_value()) {
                const size_t count = object->mesh->polygons.size();
                for (size_t p = 0; p < count; ++p) {
                    renderer.faces.push_back(static_cast<uint32_t>(p));
                }
            }
        } else {
            const int ordinal = static_cast<int>(object->meshRenderers.size()) + 1;
            renderer.id =
                SceneObjectUniqueMeshRendererId(*object, "材质 " + std::to_string(ordinal));
        }
        object->meshRenderers.push_back(std::move(renderer));
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Light) {
        if (object->light.has_value() ||
            std::find(object->components.begin(), object->components.end(),
                      SceneComponentType::Light) != object->components.end()) {
            error = "该物体已拥有 Light 组件";
            return false;
        }
        object->light = MakeDefaultSceneLight(SceneLightType::Point);
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Camera) {
        if (object->camera.has_value() ||
            std::find(object->components.begin(), object->components.end(),
                      SceneComponentType::Camera) != object->components.end()) {
            error = "该物体已拥有 Camera 组件";
            return false;
        }
        object->camera = MakeDefaultSceneCamera();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    error = "未知组件";
    return false;
}

bool SceneDocument::RemoveComponent(int objectId, SceneComponentType type, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (type == SceneComponentType::Transform) {
        error = "Transform 组件是每个物体必需的，不能删除";
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        if (!object->mesh.has_value()) {
            error = "物体没有 Mesh 组件";
            return false;
        }
        object->mesh.reset();
        object->shapeKind.reset();
        for (SceneMeshRenderer& renderer : object->meshRenderers) {
            renderer.faces.clear();
        }
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::MeshRenderer) {
        if (object->meshRenderers.empty()) {
            error = "物体没有 Mesh Renderer 组件";
            return false;
        }
        return RemoveMeshRenderer(objectId, static_cast<int>(object->meshRenderers.size()) - 1,
                                  error);
    }
    if (type == SceneComponentType::Light) {
        if (!object->light.has_value()) {
            error = "物体没有 Light 组件";
            return false;
        }
        object->light.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Camera) {
        if (!object->camera.has_value()) {
            error = "物体没有 Camera 组件";
            return false;
        }
        object->camera.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    error = "未知组件";
    return false;
}

bool SceneDocument::RenameMeshRenderer(int objectId, int rendererIndex, const std::string& newId,
                                       std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        error = "Mesh Renderer 不存在";
        return false;
    }
    std::string normalized;
    if (!NormalizeMeshRendererId(newId, normalized, error)) {
        return false;
    }
    for (size_t i = 0; i < object->meshRenderers.size(); ++i) {
        if (static_cast<int>(i) != rendererIndex && object->meshRenderers[i].id == normalized) {
            error = "同一物体上的编号不能重复";
            return false;
        }
    }
    object->meshRenderers[static_cast<size_t>(rendererIndex)].id = normalized;
    error.clear();
    return true;
}

bool SceneDocument::RemoveMeshRenderer(int objectId, int rendererIndex, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        error = "物体没有 Mesh Renderer 组件";
        return false;
    }
    std::vector<uint32_t> orphaned =
        object->meshRenderers[static_cast<size_t>(rendererIndex)].faces;
    object->meshRenderers.erase(object->meshRenderers.begin() + rendererIndex);
    if (!object->meshRenderers.empty()) {
        // Faces of the removed renderer become faces of the first remaining
        // renderer, keeping the "first renderer is the default" invariant.
        SceneMeshRenderer& fallback = object->meshRenderers.front();
        fallback.faces.insert(fallback.faces.end(), orphaned.begin(), orphaned.end());
        std::sort(fallback.faces.begin(), fallback.faces.end());
        fallback.faces.erase(std::unique(fallback.faces.begin(), fallback.faces.end()),
                             fallback.faces.end());
    }
    CanonicalizeComponents(*object);
    error.clear();
    return true;
}

bool SceneDocument::AssignFacesToMeshRenderer(int objectId, int rendererIndex,
                                              const std::vector<int>& polygonIndices,
                                              bool* changed) {
    if (changed != nullptr) {
        *changed = false;
    }
    SceneObject* object = FindObject(objectId);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    const size_t polygonCount = object->mesh.has_value() ? object->mesh->polygons.size() : 0;
    std::vector<uint32_t> target;
    target.reserve(polygonIndices.size());
    for (int index : polygonIndices) {
        if (index >= 0 && static_cast<size_t>(index) < polygonCount) {
            target.push_back(static_cast<uint32_t>(index));
        }
    }
    std::sort(target.begin(), target.end());
    target.erase(std::unique(target.begin(), target.end()), target.end());
    if (target.empty()) {
        return true;
    }
    const auto contains = [&](const std::vector<uint32_t>& list, uint32_t face) {
        return std::binary_search(list.begin(), list.end(), face);
    };
    bool modified = false;
    for (size_t r = 0; r < object->meshRenderers.size(); ++r) {
        std::vector<uint32_t>& faces = object->meshRenderers[r].faces;
        if (static_cast<int>(r) == rendererIndex) {
            const size_t before = faces.size();
            faces.insert(faces.end(), target.begin(), target.end());
            std::sort(faces.begin(), faces.end());
            faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
            if (faces.size() != before) {
                modified = true;
            }
            continue;
        }
        const size_t before = faces.size();
        faces.erase(std::remove_if(faces.begin(), faces.end(),
                                   [&](uint32_t face) { return contains(target, face); }),
                    faces.end());
        if (faces.size() != before) {
            modified = true;
        }
    }
    if (changed != nullptr) {
        *changed = modified;
    }
    return true;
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
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCubeObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("正方体");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeCubeSceneMesh();
    object.shapeKind = SceneShapeKind::Cube;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = "默认";
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddSphereObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("球体");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeSphereSceneMesh();
    object.shapeKind = SceneShapeKind::Sphere;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = "默认";
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddLightObject(int collectionId, SceneLightType type) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    const SceneLight light = MakeDefaultSceneLight(type);
    std::string baseName = "点光源";
    switch (type) {
    case SceneLightType::Directional:
        baseName = "平行光";
        break;
    case SceneLightType::Point:
        baseName = "点光源";
        break;
    case SceneLightType::Spot:
        baseName = "聚光灯";
        break;
    case SceneLightType::Area:
        baseName = "区域光";
        break;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(baseName);
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.light = light;
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCameraObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("相机");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.camera = MakeDefaultSceneCamera();
    CanonicalizeComponents(object);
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
    object->parentInverse = IdentityMat4();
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
    return SetObjectParent(objectId, newParentObjectId, SceneParentMode::Object);
}

bool SceneDocument::SetObjectParent(int objectId, int parentObjectId, SceneParentMode mode) {
    if (!IsObject(objectId) || !IsObject(parentObjectId) || objectId == parentObjectId) {
        return false;
    }
    if (IsAncestorObject(objectId, parentObjectId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    SceneObject* parent = FindObject(parentObjectId);
    if (!object || !parent) {
        return false;
    }

    const Mat4 childWorldBefore = WorldMatrix(objectId);
    const Mat4 parentWorld = WorldMatrix(parentObjectId);
    Mat4 parentWorldInverse = IdentityMat4();
    if (!InvertMat4(parentWorld, parentWorldInverse)) {
        parentWorldInverse = IdentityMat4();
    }

    switch (mode) {
    case SceneParentMode::Object:
        // Plain Blender "Object": keep the child's local values and cancel
        // the new parent's world transform with the parent-inverse matrix.
        object->parentInverse = parentWorldInverse;
        break;
    case SceneParentMode::KeepTransform: {
        // Bake the current world transform into the local TRS, then cancel
        // the parent's transform with the parent-inverse matrix.
        object->transform = DecomposeSceneMatrix(childWorldBefore);
        object->parentInverse = parentWorldInverse;
        break;
    }
    case SceneParentMode::WithoutInverse:
        // No parent-inverse correction; the local location snaps to the
        // parent's origin while rotation and scale stay local values.
        object->transform.position = {0.0f, 0.0f, 0.0f};
        object->parentInverse = IdentityMat4();
        break;
    case SceneParentMode::KeepTransformWithoutInverse: {
        // Port of BKE_object_apply_parent_inverse: keep the child's world
        // transform while storing an inverse that only removes the parent's
        // scale/shear, so the visible parent-inverse stays as neutral as
        // possible and local TRS is expressed in the parent's axes.
        const Mat4 parentOrthonormal = OrthonormalizeMat4Stable(parentWorld);
        Mat4 parentInverseCorrection = MultiplyMat4(parentWorldInverse, parentOrthonormal);
        Mat4 inverseCorrection = IdentityMat4();
        if (!InvertMat4(parentInverseCorrection, inverseCorrection)) {
            inverseCorrection = IdentityMat4();
        }
        const Mat4 localMatrix = MultiplyMat4(
            MultiplyMat4(inverseCorrection, parentWorldInverse), childWorldBefore);
        object->transform = DecomposeSceneMatrix(localMatrix);
        object->parentInverse = parentInverseCorrection;
        break;
    }
    }

    object->parentObjectId = parentObjectId;
    const int parentCollection = parent->collectionId;
    for (int id : ObjectSubtreeIds(objectId)) {
        if (SceneObject* member = FindObject(id)) {
            member->collectionId = parentCollection;
        }
    }
    return true;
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
