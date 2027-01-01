// SceneDocument lifecycle, lookup, components, objects, collections, and hierarchy edits.
SceneDocument::SceneDocument() { Reset(); }

void SceneDocument::Reset() {
    collections_.clear();
    objects_.clear();
    presentationOverrides_.clear();
    actions_.clear();
    linkedScenes_.clear();
    rootId_ = 1;
    nextId_ = 2;
    defaultCameraId_ = -1;
    collections_.push_back({rootId_, Tr(kRootCollectionName), -1});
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
    const std::string stem = base.empty() ? std::string(Tr(kDefaultObjectName)) : base;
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
    const std::string stem = base.empty() ? std::string(Tr(kDefaultCollectionName)) : base;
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

bool SceneDocument::IsObjectEffectivelyVisible(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return false;
    }
    const SceneObject* current = object;
    size_t guard = 0;
    while (current != nullptr && guard++ <= objects_.size()) {
        if (!current->visible) {
            return false;
        }
        if (current->parentObjectId < 0) {
            break;
        }
        current = FindObject(current->parentObjectId);
    }
    return true;
}

bool SceneDocument::AddComponent(int objectId, SceneComponentType type, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读，不能添加组件";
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
            renderer.id = SceneObjectUniqueMeshRendererId(*object, Tr("默认"));
            if (object->mesh.has_value()) {
                const size_t count = object->mesh->polygons.size();
                for (size_t p = 0; p < count; ++p) {
                    renderer.faces.push_back(static_cast<uint32_t>(p));
                }
            }
        } else {
            const int ordinal = static_cast<int>(object->meshRenderers.size()) + 1;
            renderer.id =
                SceneObjectUniqueMeshRendererId(*object, std::string(Tr("材质 ")) + std::to_string(ordinal));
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
    if (type == SceneComponentType::Collider) {
        if (object->collider.has_value()) {
            object->extraColliders.push_back(MakeDefaultSceneCollider());
        } else {
            object->collider = MakeDefaultSceneCollider();
        }
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Rigidbody) {
        if (object->rigidbody.has_value()) {
            error = "该物体已拥有 Rigidbody 组件";
            return false;
        }
        object->rigidbody = MakeDefaultSceneRigidbody();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (SceneComponentIsUi(type)) {
        if (object->ui.has_value()) {
            error = "该物体已拥有 UI 组件（每种物体只能有一个 UI 组件）";
            return false;
        }
        if (type != SceneComponentType::UIPanel) {
            // Every widget must live below a UI panel. Existing objects that
            // were not created through the UI category receive a panel here.
            object = nullptr;
            const int panelId = EnsureUiPanelForObject(objectId);
            if (panelId < 0) {
                error = "无法为 UI 物体创建面板";
                return false;
            }
            object = FindObject(objectId);
            if (object == nullptr) {
                error = "物体不存在";
                return false;
            }
        }
        object->ui = MakeDefaultSceneUiElement(SceneUiWidgetTypeFromComponent(type));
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
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读，不能移除组件";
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
    if (type == SceneComponentType::Collider) {
        return RemoveCollider(objectId, object->ColliderCount() - 1, error);
    }
    if (type == SceneComponentType::Rigidbody) {
        if (!object->rigidbody.has_value()) {
            error = "物体没有 Rigidbody 组件";
            return false;
        }
        object->rigidbody.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (SceneComponentIsUi(type)) {
        if (!object->ui.has_value() ||
            SceneUiComponentType(object->ui->type) != type) {
            error = "物体没有该 UI 组件";
            return false;
        }
        if (type == SceneComponentType::UIPanel) {
            for (const SceneObject& candidate : objects_) {
                if (candidate.id != objectId && candidate.ui.has_value() &&
                    candidate.ui->type != SceneUiWidgetType::Panel &&
                    NearestUiPanelAncestor(candidate.id) == objectId) {
                    error = "面板仍有 UI 子物体，无法移除 UI 面板组件";
                    return false;
                }
            }
        }
        object->ui.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    error = "未知组件";
    return false;
}

bool SceneDocument::RemoveCollider(int objectId, int colliderIndex, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (object == nullptr) {
        error = "物体不存在";
        return false;
    }
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读，不能移除组件";
        return false;
    }
    if (object->ColliderAt(colliderIndex) == nullptr) {
        error = "Collider 组件不存在";
        return false;
    }
    if (colliderIndex == 0) {
        if (!object->extraColliders.empty()) {
            object->collider = object->extraColliders.front();
            object->extraColliders.erase(object->extraColliders.begin());
        } else {
            object->collider.reset();
        }
    } else {
        object->extraColliders.erase(
            object->extraColliders.begin() + (colliderIndex - 1));
    }
    CanonicalizeComponents(*object);
    error.clear();
    return true;
}

bool SceneDocument::RenameMeshRenderer(int objectId, int rendererIndex, const std::string& newId,
                                       std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读";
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
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读";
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
    if (!object->linkedSceneFile.empty()) {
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
    object.name = UniqueObjectName(Tr(kDefaultObjectName));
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
    object.name = UniqueObjectName(Tr("正方体"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeCubeSceneMesh();
    object.shapeKind = SceneShapeKind::Cube;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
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
    object.name = UniqueObjectName(Tr("球体"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeSphereSceneMesh();
    object.shapeKind = SceneShapeKind::Sphere;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddPlaneObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("平面"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakePlaneSceneMesh();
    object.shapeKind = SceneShapeKind::Plane;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.push_back(0);
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCircleObject(int collectionId, int vertices) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("圆形"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeCircleSceneMesh(vertices);
    object.shapeKind = SceneShapeKind::Circle;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.push_back(0);
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddRingObject(int collectionId, int vertices) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("圆环"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeRingSceneMesh(vertices);
    object.shapeKind = SceneShapeKind::Ring;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCylinderObject(int collectionId, int vertices) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("圆柱体"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeCylinderSceneMesh(vertices);
    object.shapeKind = SceneShapeKind::Cylinder;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddConeObject(int collectionId, int vertices) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("圆锥体"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeConeSceneMesh(vertices);
    object.shapeKind = SceneShapeKind::Cone;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = Tr("默认");
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddMeshObject(int collectionId, const std::string& name,
                                 const SceneMesh& mesh,
                                 std::vector<SceneMeshRenderer> renderers) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(name);
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = mesh;
    object.meshRenderers = std::move(renderers);
    if (object.meshRenderers.empty()) {
        object.meshRenderers.push_back(MakeDefaultSceneMeshRenderer());
    }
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
    object.name = UniqueObjectName(Tr(baseName.c_str()));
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
    object.name = UniqueObjectName(Tr("相机"));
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
    collection.name = UniqueCollectionName(Tr(kDefaultCollectionName));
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
    if (!object->linkedSceneFile.empty()) {
        error = "关联场景数据为只读，不能重命名";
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
    if (!collection->linkedSceneFile.empty()) {
        error = "关联场景集合为只读，不能重命名";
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
    const SceneObject* target = FindObject(id);
    if (!target || !target->linkedSceneFile.empty()) {
        return false;
    }
    const std::vector<int> subtree = ObjectSubtreeIds(id);
    for (int objectId : subtree) {
        const SceneObject* object = FindObject(objectId);
        if (object == nullptr || !object->linkedSceneFile.empty()) {
            return false;
        }
    }
    for (int objectId : subtree) {
        auto it = FindObjectIt(objectId);
        if (it != objects_.end()) {
            objects_.erase(it);
        }
    }
    return true;
}

bool SceneDocument::DeleteCollection(int id) {
    const SceneCollection* target = FindCollection(id);
    if (id == rootId_ || !target || !target->linkedSceneFile.empty()) {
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
    for (int collectionId : collectionIds) {
        const SceneCollection* collection = FindCollection(collectionId);
        if (collection && !collection->linkedSceneFile.empty()) {
            return false;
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
    const SceneCollection* collection = FindCollection(collectionId);
    const SceneCollection* parent = FindCollection(newParentCollectionId);
    if (!collection || !parent || !collection->linkedSceneFile.empty() ||
        !parent->linkedSceneFile.empty()) {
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
    const SceneObject* object = FindObject(objectId);
    const SceneObject* parent = FindObject(newParentObjectId);
    if (!object || !parent || !object->linkedSceneFile.empty() ||
        !parent->linkedSceneFile.empty()) {
        return false;
    }
    return !IsAncestorObject(objectId, newParentObjectId) &&
           SubtreeUiValidUnderParent(objectId, newParentObjectId);
}

bool SceneDocument::MoveObjectToCollection(int objectId, int collectionId) {
    const SceneObject* moving = FindObject(objectId);
    const SceneCollection* target = FindCollection(collectionId);
    if (!moving || !target || !moving->linkedSceneFile.empty() ||
        !target->linkedSceneFile.empty()) {
        return false;
    }
    // Moving to a collection unparents the object; UI widgets must stay below
    // their panel, so only whole panel subtrees may move this way.
    if (!SubtreeUiValidUnderParent(objectId, -1)) {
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
    const SceneObject* childBefore = FindObject(objectId);
    const SceneObject* parentBefore = FindObject(parentObjectId);
    const SceneCollection* parentCollectionBefore =
        parentBefore != nullptr ? FindCollection(parentBefore->collectionId) : nullptr;
    if (!childBefore || !parentBefore || !childBefore->linkedSceneFile.empty() ||
        !parentBefore->linkedSceneFile.empty() ||
        parentCollectionBefore == nullptr ||
        !parentCollectionBefore->linkedSceneFile.empty()) {
        return false;
    }
    if (!SubtreeUiValidUnderParent(objectId, parentObjectId)) {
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
