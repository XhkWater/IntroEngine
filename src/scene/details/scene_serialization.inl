// Scene JSON serialization/deserialization and file/editor-camera persistence.
std::string SceneDocument::ToJson(const SceneEditorCamera* editorCamera) const {
    json document;
    document["version"] = 1;
    document["rootCollection"] = rootId_;
    json collections = json::array();
    for (const SceneCollection& collection : collections_) {
        json item;
        item["id"] = collection.id;
        item["name"] = collection.name;
        if (!collection.linkedSceneFile.empty()) {
            item["linkedScene"] = collection.linkedSceneFile;
        }
        if (collection.id == rootId_) {
            item["parent"] = nullptr;
        } else {
            item["parent"] = collection.parentCollectionId;
        }
        collections.push_back(std::move(item));
    }
    document["collections"] = std::move(collections);
    if (!linkedScenes_.empty()) {
        document["linkedScenes"] = linkedScenes_;
    }

    json objects = json::array();
    const auto colliderToJson = [](const SceneCollider& collider) {
        json data;
        data["isTrigger"] = collider.isTrigger;
        data["friction"] = collider.friction;
        data["bounciness"] = collider.bounciness;
        data["shape"] = SceneColliderShapeName(collider.shape);
        data["boxPosition"] = Vec3Json(collider.boxPosition);
        data["boxRotation"] = Vec3Json(collider.boxRotation);
        data["boxScale"] = Vec3Json(collider.boxScale);
        data["capsulePosition"] = Vec3Json(collider.capsulePosition);
        data["capsuleRadius"] = collider.capsuleRadius;
        data["capsuleHeight"] = collider.capsuleHeight;
        data["capsuleDirection"] = SceneCapsuleDirectionName(collider.capsuleDirection);
        return data;
    };
    for (const SceneObject& object : objects_) {
        json item;
        item["id"] = object.id;
        item["name"] = object.name;
        if (!object.customTypeId.empty()) {
            item["type"] = object.customTypeId;
        } else if (object.IsMeshLike()) {
            item["type"] =
                SceneShapeTypeName(object.shapeKind.value_or(SceneShapeKind::Cube));
        } else if (object.light.has_value()) {
            item["type"] = "Light";
        } else if (object.camera.has_value()) {
            item["type"] = "Camera";
        } else {
            item["type"] = "Empty";
        }
        item["collection"] = object.collectionId;
        if (!object.linkedSceneFile.empty()) {
            item["linkedScene"] = object.linkedSceneFile;
        }
        if (object.parentObjectId >= 0) {
            item["parent"] = object.parentObjectId;
        } else {
            item["parent"] = nullptr;
        }
        // Only stored when a parenting mode produced an inverse correction.
        // Older scenes without the field load it as the identity matrix.
        if (!Mat4IsIdentity(object.parentInverse)) {
            item["parentInverse"] = Mat4Json(object.parentInverse);
        }
        if (!object.visible) {
            item["visible"] = false;
        }
        // Every object owns exactly one Transform; shape objects add Mesh and
        // one or more MeshRenderer entries, lights add Unity's Light component.
        // The name is an object property, not a component.
        json components = json::array();
        for (SceneComponentType component : object.components) {
            components.push_back(SceneComponentTypeName(component));
        }
        item["components"] = std::move(components);
        json transform;
        transform["position"] = Vec3Json(object.transform.position);
        transform["rotation"] = Vec3Json(object.transform.rotation);
        transform["scale"] = Vec3Json(object.transform.scale);
        item["transform"] = std::move(transform);
        if (object.mesh.has_value()) {
            const SceneMesh& mesh = *object.mesh;
            json data;
            json vertices = json::array();
            for (const Vec3& vertex : mesh.vertices) {
                vertices.push_back(Vec3Json(vertex));
            }
            data["vertices"] = std::move(vertices);
            json polygons = json::array();
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                polygons.push_back(polygon);
            }
            data["polygons"] = std::move(polygons);
            if (SceneMeshHasValidUVs(mesh)) {
                json uvs = json::array();
                for (const std::vector<Vec2>& polygonUVs : mesh.polygonUVs) {
                    json face = json::array();
                    for (const Vec2& uv : polygonUVs) {
                        face.push_back({uv.x, uv.y});
                    }
                    uvs.push_back(std::move(face));
                }
                data["uvs"] = std::move(uvs);
            }
            if (!mesh.wireEdges.empty()) {
                json edges = json::array();
                for (const SceneMeshEdge& edge : mesh.wireEdges) {
                    edges.push_back({edge.a, edge.b});
                }
                data["edges"] = std::move(edges);
            }
            // Only written when enabled so existing flat-shaded files keep
            // their exact on-disk shape.
            if (mesh.smoothShading) {
                data["smoothShading"] = true;
            }
            if (mesh.smoothShading && mesh.autoSmoothAngle > 0.0f) {
                data["autoSmoothAngle"] = mesh.autoSmoothAngle;
            }
            item["mesh"] = std::move(data);
        }
        if (!object.meshRenderers.empty()) {
            json renderers = json::array();
            for (const SceneMeshRenderer& renderer : object.meshRenderers) {
                json data;
                data["id"] = renderer.id;
                data["materialFile"] = renderer.materialFile;
                data["materialMode"] = SceneMaterialModeName(renderer.materialMode);
                // Which faces this renderer draws lives here, in the renderer
                // itself, never as a per-face renderer index on the mesh.
                data["faces"] = renderer.faces;
                renderers.push_back(std::move(data));
            }
            item["meshRenderers"] = std::move(renderers);
        }
        if (object.light.has_value()) {
            const SceneLight& light = *object.light;
            json data;
            data["type"] = SceneLightTypeName(light.type);
            data["color"] = Vec3Json(light.color);
            data["mode"] = SceneLightModeName(light.mode);
            data["intensity"] = light.intensity;
            data["indirectMultiplier"] = light.indirectMultiplier;
            data["range"] = light.range;
            data["spotAngle"] = light.spotAngle;
            data["innerSpotAngle"] = light.innerSpotAngle;
            data["shape"] = SceneAreaLightShapeName(light.areaShape);
            data["width"] = light.areaWidth;
            data["height"] = light.areaHeight;
            data["radius"] = light.areaRadius;
            data["shadowType"] = SceneShadowTypeName(light.shadowType);
            data["shadowStrength"] = light.shadowStrength;
            data["shadowBias"] = light.shadowBias;
            data["shadowNormalBias"] = light.shadowNormalBias;
            data["shadowNearPlane"] = light.shadowNearPlane;
            item["light"] = std::move(data);
        }
        if (object.camera.has_value()) {
            const SceneCamera& camera = *object.camera;
            json data;
            data["backgroundColor"] = Vec3Json(camera.backgroundColor);
            data["projection"] = SceneCameraProjectionName(camera.projection);
            data["fieldOfView"] = camera.fieldOfView;
            data["orthographicSize"] = camera.orthographicSize;
            data["nearClipPlane"] = camera.nearClipPlane;
            data["farClipPlane"] = camera.farClipPlane;
            data["rect"] = {{"x", camera.rect.x},
                            {"y", camera.rect.y},
                            {"width", camera.rect.width},
                            {"height", camera.rect.height}};
            item["camera"] = std::move(data);
        }
        if (object.collider.has_value()) {
            item["collider"] = colliderToJson(*object.collider);
        }
        if (!object.extraColliders.empty()) {
            json colliders = json::array();
            for (const SceneCollider& collider : object.extraColliders) {
                colliders.push_back(colliderToJson(collider));
            }
            item["extraColliders"] = std::move(colliders);
        }
        if (object.rigidbody.has_value()) {
            const SceneRigidbody& rigidbody = *object.rigidbody;
            json data;
            data["mass"] = rigidbody.mass;
            data["drag"] = rigidbody.drag;
            data["angularDrag"] = rigidbody.angularDrag;
            data["useGravity"] = rigidbody.useGravity;
            data["interpolate"] = rigidbody.interpolate;
            item["rigidbody"] = std::move(data);
        }
        if (object.ui.has_value()) {
            const SceneUiElement& ui = *object.ui;
            const auto colorJson = [](Color color) {
                return json::array({color.r, color.g, color.b, color.a});
            };
            json data;
            data["type"] = SceneUiWidgetTypeName(ui.type);
            data["visible"] = ui.visible;
            if (ui.type == SceneUiWidgetType::Panel) {
                data["hud"] = ui.hud;
                data["hudAnchor"] = ui.hudAnchor;
                data["layer"] = ui.layer;
                data["hudDesignSize"] = {ui.hudDesignSize.x, ui.hudDesignSize.y};
                data["panelSize"] = {ui.panelSize.x, ui.panelSize.y};
            }
            if (ui.type == SceneUiWidgetType::Text || ui.type == SceneUiWidgetType::InputField) {
                data["textRectTopLeft"] = {ui.textRectTopLeft.x, ui.textRectTopLeft.y};
                data["textRectBottomRight"] = {ui.textRectBottomRight.x, ui.textRectBottomRight.y};
            }
            data["imageFile"] = ui.imageFile;
            data["text"] = ui.text;
            data["placeholder"] = ui.placeholder;
            data["fontFile"] = ui.fontFile;
            data["inputText"] = ui.inputText;
            data["fontSize"] = ui.fontSize;
            data["backgroundColor"] = colorJson(ui.backgroundColor);
            data["textColor"] = colorJson(ui.textColor);
            data["hoverColor"] = colorJson(ui.hoverColor);
            data["pressedColor"] = colorJson(ui.pressedColor);
            data["accentColor"] = colorJson(ui.accentColor);
            data["cornerRadius"] = ui.cornerRadius;
            data["padding"] = ui.padding;
            data["opacity"] = ui.opacity;
            data["checked"] = ui.checked;
            data["value"] = ui.value;
            data["minValue"] = ui.minValue;
            data["maxValue"] = ui.maxValue;
            data["step"] = ui.step;
            data["multiline"] = ui.multiline;
            data["password"] = ui.password;
            data["maxLength"] = ui.maxLength;
            data["showValue"] = ui.showValue;
            item["ui"] = std::move(data);
        }
        if (!object.scripts.empty()) {
            json scripts = json::array();
            for (const SceneScriptInstance& script : object.scripts) {
                json entry;
                entry["path"] = script.path;
                entry["class"] = script.className;
                json fields = json::object();
                for (const SceneScriptField& field : script.fields) {
                    switch (static_cast<ScriptFieldType>(field.type)) {
                    case ScriptFieldType::String:
                        fields[field.name] = field.text;
                        break;
                    case ScriptFieldType::Vector2:
                        fields[field.name] = {field.value[0], field.value[1]};
                        break;
                    case ScriptFieldType::Vector3:
                        fields[field.name] = {field.value[0], field.value[1], field.value[2]};
                        break;
                    case ScriptFieldType::Vector4:
                        fields[field.name] = {field.value[0], field.value[1], field.value[2],
                                              field.value[3]};
                        break;
                    case ScriptFieldType::GameObject:
                        fields[field.name] = static_cast<int>(std::lround(field.value[0]));
                        break;
                    case ScriptFieldType::Float:
                    case ScriptFieldType::Int:
                    case ScriptFieldType::Bool:
                    default: {
                        // Legacy scenes without a recorded type: preserve the
                        // old heuristic (a scalar unless a later component is
                        // non-zero, in which case write the three-component
                        // vector).
                        const bool vector = field.value[1] != 0.0f ||
                                            field.value[2] != 0.0f;
                        if (vector) {
                            fields[field.name] = {field.value[0], field.value[1],
                                                  field.value[2]};
                        } else {
                            fields[field.name] = field.value[0];
                        }
                        break;
                    }
                    }
                }
                entry["fields"] = std::move(fields);
                scripts.push_back(std::move(entry));
            }
            item["scripts"] = std::move(scripts);
        }
        if (!object.bones.empty()) {
            json bones = json::array();
            for (const SceneBone& bone : object.bones) {
                json entry;
                entry["name"] = bone.name;
                entry["parent"] = bone.parent;
                entry["head"] = {{"x", bone.head.x}, {"y", bone.head.y}, {"z", bone.head.z}};
                entry["tail"] = {{"x", bone.tail.x}, {"y", bone.tail.y}, {"z", bone.tail.z}};
                entry["rotation"] = {
                    {"x", bone.rotation.x}, {"y", bone.rotation.y}, {"z", bone.rotation.z}};
                if (bone.childOf.enabled || bone.childOf.targetObjectId >= 0 ||
                    bone.childOf.influence != 1.0f || !Mat4IsIdentity(bone.childOf.inverse)) {
                    json constraint;
                    constraint["enabled"] = bone.childOf.enabled;
                    constraint["targetObject"] = bone.childOf.targetObjectId;
                    constraint["targetBone"] = bone.childOf.targetBone;
                    constraint["influence"] = bone.childOf.influence;
                    constraint["inverse"] = Mat4Json(bone.childOf.inverse);
                    entry["childOf"] = std::move(constraint);
                }
                bones.push_back(std::move(entry));
            }
            item["bones"] = std::move(bones);
        }
        objects.push_back(std::move(item));
    }
    document["objects"] = std::move(objects);
    if (!actions_.empty()) {
        json actions = json::array();
        for (const SceneActionClip& clip : actions_) {
            json item;
            item["name"] = clip.name;
            item["fps"] = clip.fps;
            item["endFrame"] = clip.endFrame;
            json tracks = json::array();
            for (const auto& trackEntry : clip.tracks) {
                json track;
                track["objectId"] = trackEntry.first;
                json channels = json::array();
                for (const std::vector<SceneActionKeyframe>& keys : trackEntry.second) {
                    json channel = json::array();
                    for (const SceneActionKeyframe& key : keys) {
                        json entry;
                        entry["frame"] = key.frame;
                        entry["value"] = std::isfinite(key.value) ? key.value : 0.0f;
                        entry["interpolation"] =
                            SceneActionInterpolationName(key.interpolation);
                        if (key.easing != 0) {
                            entry["easing"] = key.easing;
                        }
                        if (!key.equation.empty()) {
                            entry["equation"] = key.equation;
                        }
                        channel.push_back(std::move(entry));
                    }
                    channels.push_back(std::move(channel));
                }
                track["channels"] = std::move(channels);
                tracks.push_back(std::move(track));
            }
            item["tracks"] = std::move(tracks);
            actions.push_back(std::move(item));
        }
        document["actions"] = std::move(actions);
    }
    if (defaultCameraId_ > 0) {
        const SceneObject* camera = FindObject(defaultCameraId_);
        if (camera && camera->camera.has_value()) {
            document["defaultCamera"] = defaultCameraId_;
        }
    }
    if (editorCamera != nullptr && editorCamera->valid) {
        document["editorCamera"] = EditorCameraJson(*editorCamera);
    }
    return document.dump(2) + "\n";
}

bool SceneDocument::LoadFromJson(const std::string& text, SceneEditorCamera* editorCamera) {
    Reset();
    if (editorCamera != nullptr) {
        *editorCamera = SceneEditorCamera{};
    }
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
    if (editorCamera != nullptr && document.contains("editorCamera") &&
        document["editorCamera"].is_object()) {
        const json& camera = document["editorCamera"];
        const Vec3 invalid{std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::quiet_NaN()};
        const Vec3 position = ParseVec3(camera, "position", invalid);
        const Vec3 rawDirection = ParseVec3(camera, "direction", invalid);
        const Vec3 direction = Vec3Normalize(rawDirection);
        const float distance = camera.contains("distance")
                                   ? JsonNumber(camera["distance"],
                                                std::numeric_limits<float>::quiet_NaN())
                                   : std::numeric_limits<float>::quiet_NaN();
        const bool positionFinite = std::isfinite(position.x) &&
                                    std::isfinite(position.y) &&
                                    std::isfinite(position.z);
        const bool directionFinite = std::isfinite(direction.x) &&
                                     std::isfinite(direction.y) &&
                                     std::isfinite(direction.z) &&
                                     Vec3LengthSquared(direction) > 0.25f;
        if (positionFinite && directionFinite && std::isfinite(distance) &&
            distance > 1.0e-4f) {
            SceneEditorCamera parsed;
            parsed.position = position;
            parsed.direction = direction;
            parsed.distance = distance;
            if (camera.contains("yaw") && camera.contains("pitch")) {
                const float yaw = JsonNumber(camera["yaw"],
                                             std::numeric_limits<float>::quiet_NaN());
                const float pitch = JsonNumber(camera["pitch"],
                                               std::numeric_limits<float>::quiet_NaN());
                if (std::isfinite(yaw) && std::isfinite(pitch)) {
                    parsed.yaw = yaw;
                    parsed.pitch = pitch;
                    parsed.hasOrbitAngles = true;
                }
            }
            parsed.perspective =
                camera.contains("perspective") && camera["perspective"].is_boolean()
                    ? camera["perspective"].get<bool>()
                    : true;
            parsed.valid = true;
            *editorCamera = parsed;
        }
    }

    collections_.clear();
    objects_.clear();
    presentationOverrides_.clear();
    linkedScenes_.clear();
    if (document.contains("linkedScenes") && document["linkedScenes"].is_array()) {
        for (const json& item : document["linkedScenes"]) {
            if (item.is_string()) {
                const std::string reference = item.get<std::string>();
                if (!reference.empty() &&
                    std::find(linkedScenes_.begin(), linkedScenes_.end(), reference) ==
                        linkedScenes_.end()) {
                    linkedScenes_.push_back(reference);
                }
            }
        }
    }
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
            if (item.contains("linkedScene") && item["linkedScene"].is_string()) {
                collection.linkedSceneFile = item["linkedScene"].get<std::string>();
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
        const auto parseColliderJson = [](const json& data) {
            static const char* const kColliderShapes[] = {"Auto", "Box", "Capsule"};
            SceneCollider collider = MakeDefaultSceneCollider();
            collider.isTrigger = data.value("isTrigger", collider.isTrigger);
            collider.friction = JsonNumber(json(data.value("friction", json(collider.friction))),
                                           collider.friction);
            collider.bounciness =
                JsonNumber(json(data.value("bounciness", json(collider.bounciness))),
                           collider.bounciness);
            collider.shape = static_cast<SceneColliderShape>(ParseEnumValue(
                data.value("shape", json(std::string("Auto"))), kColliderShapes, 3, 0));
            const auto readVec = [&](const char* key, Vec3& target) {
                if (!data.contains(key)) {
                    return;
                }
                const json& v = data[key];
                if (v.is_array() && v.size() >= 3) {
                    target = {JsonNumber(v[0], target.x), JsonNumber(v[1], target.y),
                              JsonNumber(v[2], target.z)};
                } else if (v.is_object()) {
                    target = {JsonNumber(json(v.value("x", target.x)), target.x),
                              JsonNumber(json(v.value("y", target.y)), target.y),
                              JsonNumber(json(v.value("z", target.z)), target.z)};
                }
            };
            readVec("boxPosition", collider.boxPosition);
            readVec("boxRotation", collider.boxRotation);
            readVec("boxScale", collider.boxScale);
            readVec("capsulePosition", collider.capsulePosition);
            collider.capsuleRadius =
                JsonNumber(json(data.value("capsuleRadius", json(collider.capsuleRadius))),
                           collider.capsuleRadius);
            collider.capsuleHeight =
                JsonNumber(json(data.value("capsuleHeight", json(collider.capsuleHeight))),
                           collider.capsuleHeight);
            const std::string direction = data.value("capsuleDirection", std::string("Y"));
            if (direction == "X" || direction == "x") {
                collider.capsuleDirection = SceneCapsuleDirection::X;
            } else if (direction == "Z" || direction == "z") {
                collider.capsuleDirection = SceneCapsuleDirection::Z;
            } else {
                collider.capsuleDirection = SceneCapsuleDirection::Y;
            }
            collider.capsuleRadius = std::max(0.001f, collider.capsuleRadius);
            collider.capsuleHeight = std::max(0.0f, collider.capsuleHeight);
            collider.friction = std::max(0.0f, collider.friction);
            collider.bounciness = std::clamp(collider.bounciness, 0.0f, 1.0f);
            for (float* s : {&collider.boxScale.x, &collider.boxScale.y,
                             &collider.boxScale.z}) {
                if (!(*s > 0.0f)) {
                    *s = 0.001f;
                }
            }
            return collider;
        };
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
            object.name = item.value("name", std::string(Tr(kDefaultObjectName)));
            if (object.name.empty()) {
                object.name = Tr(kDefaultObjectName);
            }
            if (item.contains("linkedScene") && item["linkedScene"].is_string()) {
                object.linkedSceneFile = item["linkedScene"].get<std::string>();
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
            if (item.contains("parentInverse")) {
                Mat4 inverse;
                if (ParseMat4(item["parentInverse"], inverse)) {
                    object.parentInverse = inverse;
                }
            }
            if (item.contains("visible") && item["visible"].is_boolean()) {
                object.visible = item["visible"].get<bool>();
            }
            // Legacy / hand-edited scenes may list components in any order,
            // duplicate Transform or omit the list entirely. Remember whether
            // Mesh / MeshRenderer / Light were requested; the physical data
            // below decides what is owned, and CanonicalizeComponents
            // restores the invariant.
            bool listedMesh = false;
            int listedMeshRendererCount = 0;
            bool listedLight = false;
            bool listedCamera = false;
            bool listedCollider = false;
            bool listedRigidbody = false;
            if (item.contains("components") && item["components"].is_array()) {
                for (const json& component : item["components"]) {
                    if (!component.is_string()) {
                        continue;
                    }
                    const std::string name = component.get<std::string>();
                    if (name == "Light") {
                        listedLight = true;
                    } else if (name == "Camera") {
                        listedCamera = true;
                    } else if (name == "Mesh") {
                        listedMesh = true;
                    } else if (name == "MeshRenderer" || name == "Mesh Renderer") {
                        ++listedMeshRendererCount;
                    } else if (name == "Collider") {
                        listedCollider = true;
                    } else if (name == "Rigidbody") {
                        listedRigidbody = true;
                    }
                }
            }
            const std::string declaredType =
                item.value("type", std::string("Empty"));
            if (declaredType != "Cube" && declaredType != "Sphere" &&
                declaredType != "Plane" && declaredType != "Circle" &&
                declaredType != "Ring" && declaredType != "Cylinder" &&
                declaredType != "Cone" && declaredType != "Light" &&
                declaredType != "Camera" && declaredType != "Empty") {
                object.customTypeId = declaredType;
            }
            if (item.contains("mesh") && item["mesh"].is_object()) {
                const json& data = item["mesh"];
                SceneMesh mesh;
                constexpr size_t kMaxMeshVertices = 65536;
                constexpr size_t kMaxMeshPolygons = 65536;
                constexpr size_t kMaxMeshPolygonCorners = 300000;
                if (data.contains("vertices") && data["vertices"].is_array()) {
                    for (const json& entry : data["vertices"]) {
                        if (mesh.vertices.size() >= kMaxMeshVertices) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() < 3 || !entry[0].is_number() ||
                            !entry[1].is_number() || !entry[2].is_number()) {
                            continue;
                        }
                        const float x =
                            JsonNumber(entry[0], std::numeric_limits<float>::quiet_NaN());
                        const float y =
                            JsonNumber(entry[1], std::numeric_limits<float>::quiet_NaN());
                        const float z =
                            JsonNumber(entry[2], std::numeric_limits<float>::quiet_NaN());
                        if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
                            mesh.vertices.push_back({x, y, z});
                        }
                    }
                }
                auto parseIndex = [](const json& entry, uint32_t& out) {
                    if (!entry.is_number_integer()) {
                        return false;
                    }
                    if (entry.is_number_unsigned()) {
                        const uint64_t index = entry.get<uint64_t>();
                        if (index > std::numeric_limits<uint32_t>::max()) {
                            return false;
                        }
                        out = static_cast<uint32_t>(index);
                        return true;
                    }
                    const int64_t index = entry.get<int64_t>();
                    if (index < 0 ||
                        index > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
                        return false;
                    }
                    out = static_cast<uint32_t>(index);
                    return true;
                };
                size_t storedCorners = 0;
                if (data.contains("polygons") && data["polygons"].is_array()) {
                    // Primary format: every face is a closed corner loop, so a
                    // quad or n-gon stays one polygon all the way to disk.
                    for (const json& entry : data["polygons"]) {
                        if (mesh.polygons.size() >= kMaxMeshPolygons ||
                            storedCorners >= kMaxMeshPolygonCorners) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() < 3 ||
                            entry.size() > kMaxMeshPolygonCorners - storedCorners) {
                            continue;
                        }
                        std::vector<uint32_t> polygon;
                        polygon.reserve(entry.size());
                        bool ok = true;
                        for (const json& corner : entry) {
                            uint32_t index = 0;
                            if (!parseIndex(corner, index)) {
                                ok = false;
                                break;
                            }
                            polygon.push_back(index);
                        }
                        // Drop loops with out-of-range or repeated corners,
                        // keeping only real polygons in the document.
                        if (ok && IsValidMeshPolygon(mesh.vertices, polygon)) {
                            storedCorners += polygon.size();
                            mesh.polygons.push_back(std::move(polygon));
                        }
                    }
                } else if (data.contains("triangles") && data["triangles"].is_array()) {
                    // Backwards compatibility: older .iscene files stored a
                    // flat triangle list. Each surviving triangle becomes a
                    // three-corner polygon.
                    constexpr size_t kMaxLegacyTriangleIndices = 300000;
                    std::vector<uint32_t> raw;
                    raw.reserve(std::min(data["triangles"].size(),
                                         kMaxLegacyTriangleIndices));
                    for (const json& entry : data["triangles"]) {
                        if (raw.size() >= kMaxLegacyTriangleIndices) {
                            break;
                        }
                        uint32_t index = 0;
                        raw.push_back(parseIndex(entry, index)
                                          ? index
                                          : std::numeric_limits<uint32_t>::max());
                    }
                    for (size_t i = 0; i + 2 < raw.size(); i += 3) {
                        std::vector<uint32_t> triangle{raw[i], raw[i + 1], raw[i + 2]};
                        if (IsValidMeshPolygon(mesh.vertices, triangle)) {
                            mesh.polygons.push_back(std::move(triangle));
                        }
                    }
                    // The built-in cube used to be saved as twelve triangles.
                    // Recognise that exact topology and restore its six quads
                    // so old scenes open with real polygon faces too.
                    static const uint32_t kLegacyCubeTopology[36] = {
                        0, 3, 2, 0, 2, 1, 4, 5, 6, 4, 6, 7,
                        0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2,
                        0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5,
                    };
                    bool legacyCube = mesh.polygons.size() == 12;
                    for (size_t i = 0; legacyCube && i < 12; ++i) {
                        const std::vector<uint32_t>& face = mesh.polygons[i];
                        legacyCube = face.size() == 3 &&
                                     face[0] == kLegacyCubeTopology[i * 3] &&
                                     face[1] == kLegacyCubeTopology[i * 3 + 1] &&
                                     face[2] == kLegacyCubeTopology[i * 3 + 2];
                    }
                    if (legacyCube) {
                        mesh.polygons = MakeCubeSceneMesh().polygons;
                    }
                }
                if (data.contains("edges") && data["edges"].is_array()) {
                    // Wire-only edges (for example from extruding single
                    // vertices) are stored as index pairs above the polygons.
                    constexpr size_t kMaxWireEdges = 200000;
                    for (const json& entry : data["edges"]) {
                        if (mesh.wireEdges.size() >= kMaxWireEdges) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() != 2) {
                            continue;
                        }
                        uint32_t a = 0;
                        uint32_t b = 0;
                        if (!parseIndex(entry[0], a) || !parseIndex(entry[1], b) || a == b ||
                            a >= mesh.vertices.size() || b >= mesh.vertices.size()) {
                            continue;
                        }
                        if (a > b) {
                            std::swap(a, b);
                        }
                        mesh.wireEdges.push_back({a, b});
                    }
                }
                if (data.contains("uvs") && data["uvs"].is_array() &&
                    data["uvs"].size() == mesh.polygons.size()) {
                    bool validLayer = true;
                    std::vector<std::vector<Vec2>> parsedUVs;
                    parsedUVs.reserve(mesh.polygons.size());
                    for (size_t p = 0; p < mesh.polygons.size() && validLayer; ++p) {
                        const json& face = data["uvs"][p];
                        if (!face.is_array() || face.size() != mesh.polygons[p].size()) {
                            validLayer = false;
                            break;
                        }
                        std::vector<Vec2> uvs;
                        uvs.reserve(face.size());
                        for (const json& entry : face) {
                            if (!entry.is_array() || entry.size() < 2 ||
                                !entry[0].is_number() || !entry[1].is_number()) {
                                validLayer = false;
                                break;
                            }
                            const float u = JsonNumber(entry[0],
                                                       std::numeric_limits<float>::quiet_NaN());
                            const float v = JsonNumber(entry[1],
                                                       std::numeric_limits<float>::quiet_NaN());
                            if (!std::isfinite(u) || !std::isfinite(v)) {
                                validLayer = false;
                                break;
                            }
                            uvs.push_back({std::clamp(u, -1024.0f, 1024.0f),
                                           std::clamp(v, -1024.0f, 1024.0f)});
                        }
                        if (!validLayer) {
                            break;
                        }
                        parsedUVs.push_back(std::move(uvs));
                    }
                    if (validLayer) {
                        mesh.polygonUVs = std::move(parsedUVs);
                    }
                }
                if (data.contains("smoothShading") && data["smoothShading"].is_boolean()) {
                    mesh.smoothShading = data["smoothShading"].get<bool>();
                }
                if (data.contains("autoSmoothAngle") && data["autoSmoothAngle"].is_number()) {
                    const float angle = JsonNumber(
                        data["autoSmoothAngle"], std::numeric_limits<float>::quiet_NaN());
                    if (std::isfinite(angle) && angle > 0.0f) {
                        mesh.autoSmoothAngle = std::clamp(angle, 0.0f, 180.0f);
                        mesh.smoothShading = true;
                    }
                }
                SceneMeshEnsureUVs(mesh);
                if (!mesh.vertices.empty() &&
                    (!mesh.polygons.empty() || !mesh.wireEdges.empty())) {
                    object.mesh = std::move(mesh);
                }
            }
            std::optional<SceneShapeKind> declaredShape;
            if (declaredType == "Cube") {
                declaredShape = SceneShapeKind::Cube;
            } else if (declaredType == "Sphere") {
                declaredShape = SceneShapeKind::Sphere;
            } else if (declaredType == "Plane") {
                declaredShape = SceneShapeKind::Plane;
            } else if (declaredType == "Circle") {
                declaredShape = SceneShapeKind::Circle;
            } else if (declaredType == "Ring") {
                declaredShape = SceneShapeKind::Ring;
            } else if (declaredType == "Cylinder") {
                declaredShape = SceneShapeKind::Cylinder;
            } else if (declaredType == "Cone") {
                declaredShape = SceneShapeKind::Cone;
            }
            if (!object.mesh.has_value() && (listedMesh || declaredShape.has_value())) {
                switch (declaredShape.value_or(SceneShapeKind::Cube)) {
                case SceneShapeKind::Sphere:
                    object.mesh = MakeSphereSceneMesh();
                    break;
                case SceneShapeKind::Plane:
                    object.mesh = MakePlaneSceneMesh();
                    break;
                case SceneShapeKind::Circle:
                    object.mesh = MakeCircleSceneMesh();
                    break;
                case SceneShapeKind::Ring:
                    object.mesh = MakeRingSceneMesh();
                    break;
                case SceneShapeKind::Cylinder:
                    object.mesh = MakeCylinderSceneMesh();
                    break;
                case SceneShapeKind::Cone:
                    object.mesh = MakeConeSceneMesh();
                    break;
                case SceneShapeKind::Cube:
                default:
                    object.mesh = MakeCubeSceneMesh();
                    break;
                }
            }
            if (object.mesh.has_value()) {
                object.shapeKind = declaredShape.value_or(SceneShapeKind::Cube);
            }
            const size_t polygonCount =
                object.mesh.has_value() ? object.mesh->polygons.size() : 0;
            // Parses the shared renderer fields. Returns whether the entry
            // carried an explicit "faces" list; the legacy single-renderer
            // format has none and defaults to all polygons.
            const auto parseRenderer = [&](const json& data, bool& hasFaces) {
                SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
                hasFaces = false;
                if (data.contains("id") && data["id"].is_string()) {
                    renderer.id = data["id"].get<std::string>();
                }
                if (data.contains("materialFile") && data["materialFile"].is_string()) {
                    renderer.materialFile =
                        TrimSceneMaterialFile(data["materialFile"].get<std::string>());
                    if (renderer.materialFile.size() > 260) {
                        renderer.materialFile.resize(260);
                    }
                }
                if (data.contains("materialMode") && data["materialMode"].is_string()) {
                    SceneMaterialMode parsedMode = renderer.materialMode;
                    if (ParseSceneMaterialModeName(data["materialMode"].get<std::string>(),
                                                   parsedMode)) {
                        renderer.materialMode = parsedMode;
                    }
                }
                if (data.contains("faces") && data["faces"].is_array()) {
                    hasFaces = true;
                    for (const json& entry : data["faces"]) {
                        if (!entry.is_number_integer()) {
                            continue;
                        }
                        const int64_t face = entry.get<int64_t>();
                        if (face >= 0 && static_cast<uint64_t>(face) < polygonCount) {
                            renderer.faces.push_back(static_cast<uint32_t>(face));
                        }
                    }
                }
                return renderer;
            };
            struct ParsedRenderer {
                SceneMeshRenderer renderer;
                bool hasFaces = false;
            };
            std::vector<ParsedRenderer> parsedRenderers;
            if (item.contains("meshRenderers") && item["meshRenderers"].is_array()) {
                constexpr size_t kMaxMeshRenderers = 256;
                for (const json& entry : item["meshRenderers"]) {
                    if (parsedRenderers.size() >= kMaxMeshRenderers) {
                        break;
                    }
                    if (!entry.is_object()) {
                        continue;
                    }
                    ParsedRenderer parsed;
                    parsed.renderer = parseRenderer(entry, parsed.hasFaces);
                    parsedRenderers.push_back(std::move(parsed));
                }
            } else if (item.contains("meshRenderer") && item["meshRenderer"].is_object()) {
                ParsedRenderer parsed;
                parsed.renderer = parseRenderer(item["meshRenderer"], parsed.hasFaces);
                parsedRenderers.push_back(std::move(parsed));
            }
            if (parsedRenderers.empty() && (listedMeshRendererCount > 0 || declaredShape)) {
                const int count = std::max(listedMeshRendererCount, 1);
                for (int i = 0; i < count; ++i) {
                    ParsedRenderer parsed;
                    parsed.renderer = MakeDefaultSceneMeshRenderer();
                    parsedRenderers.push_back(std::move(parsed));
                }
            }
            // Repair ids and face ownership: ids are trimmed, non-empty and
            // unique per object; each polygon belongs to at most one renderer;
            // a renderer without an explicit face list defaults to all faces
            // only when it is the first one.
            std::unordered_set<uint32_t> claimedFaces;
            for (size_t r = 0; r < parsedRenderers.size(); ++r) {
                SceneMeshRenderer renderer = std::move(parsedRenderers[r].renderer);
                std::string normalized;
                std::string ignored;
                bool validId = NormalizeMeshRendererId(renderer.id, normalized, ignored);
                bool duplicateId = false;
                if (validId) {
                    for (const SceneMeshRenderer& existing : object.meshRenderers) {
                        if (existing.id == normalized) {
                            duplicateId = true;
                            break;
                        }
                    }
                }
                if (validId && !duplicateId) {
                    renderer.id = normalized;
                } else if (validId) {
                    // A repeated 编号 is repaired with a numeric suffix that
                    // keeps the user's original text.
                    renderer.id = SceneObjectUniqueMeshRendererId(object, normalized);
                } else {
                    renderer.id = SceneObjectUniqueMeshRendererId(
                        object, r == 0 ? std::string(Tr("默认"))
                                       : std::string(Tr("材质 ")) + std::to_string(r + 1));
                }
                std::vector<uint32_t> faces;
                if (parsedRenderers[r].hasFaces) {
                    std::sort(renderer.faces.begin(), renderer.faces.end());
                    renderer.faces.erase(std::unique(renderer.faces.begin(), renderer.faces.end()),
                                         renderer.faces.end());
                    for (uint32_t face : renderer.faces) {
                        if (claimedFaces.insert(face).second) {
                            faces.push_back(face);
                        }
                    }
                } else if (r == 0) {
                    for (size_t p = 0; p < polygonCount; ++p) {
                        claimedFaces.insert(static_cast<uint32_t>(p));
                        faces.push_back(static_cast<uint32_t>(p));
                    }
                }
                renderer.faces = std::move(faces);
                object.meshRenderers.push_back(std::move(renderer));
            }
            if (item.contains("light") && item["light"].is_object()) {
                const json& data = item["light"];
                static const char* const kTypes[] = {"Directional", "Point", "Spot", "Area"};
                static const char* const kModes[] = {"Realtime", "Mixed", "Baked"};
                static const char* const kShapes[] = {"Rectangle", "Disc"};
                static const char* const kShadows[] = {"No Shadows", "Hard Shadows",
                                                       "Soft Shadows"};
                const auto type = static_cast<SceneLightType>(ParseEnumValue(
                    data.value("type", json("Point")), kTypes, 4,
                    static_cast<int>(SceneLightType::Point)));
                SceneLight light = MakeDefaultSceneLight(type);
                light.type = type;
                if (data.contains("color")) {
                    const Vec3 color = ParseVec3(data, "color", light.color);
                    light.color = {std::clamp(color.x, 0.0f, 1.0f),
                                   std::clamp(color.y, 0.0f, 1.0f),
                                   std::clamp(color.z, 0.0f, 1.0f)};
                }
                light.mode = static_cast<SceneLightMode>(ParseEnumValue(
                    data.value("mode", json(SceneLightModeName(light.mode))), kModes, 3,
                    static_cast<int>(light.mode)));
                light.intensity = std::max(0.0f, JsonNumber(data.value("intensity", json(light.intensity)), light.intensity));
                light.indirectMultiplier = std::max(
                    0.0f, JsonNumber(data.value("indirectMultiplier", json(light.indirectMultiplier)),
                                     light.indirectMultiplier));
                const float range =
                    JsonNumber(data.value("range", json(light.range)), light.range);
                light.range = range > 0.0001f ? range : 10.0f;
                light.spotAngle = std::clamp(
                    JsonNumber(data.value("spotAngle", json(light.spotAngle)), light.spotAngle),
                    1.0f, 179.0f);
                light.innerSpotAngle = std::clamp(
                    JsonNumber(data.value("innerSpotAngle", json(light.innerSpotAngle)),
                               light.innerSpotAngle),
                    0.0f, light.spotAngle);
                light.areaShape = static_cast<SceneAreaLightShape>(ParseEnumValue(
                    data.value("shape", json(SceneAreaLightShapeName(light.areaShape))), kShapes,
                    2, static_cast<int>(light.areaShape)));
                const float width =
                    JsonNumber(data.value("width", json(light.areaWidth)), light.areaWidth);
                const float height =
                    JsonNumber(data.value("height", json(light.areaHeight)), light.areaHeight);
                const float radius =
                    JsonNumber(data.value("radius", json(light.areaRadius)), light.areaRadius);
                light.areaWidth = width > 0.0001f ? width : 1.0f;
                light.areaHeight = height > 0.0001f ? height : 1.0f;
                light.areaRadius = radius > 0.0001f ? radius : 1.0f;
                light.shadowType = static_cast<SceneShadowType>(ParseEnumValue(
                    data.value("shadowType", json(SceneShadowTypeName(light.shadowType))),
                    kShadows, 3, static_cast<int>(light.shadowType)));
                light.shadowStrength = std::clamp(
                    JsonNumber(data.value("shadowStrength", json(light.shadowStrength)),
                               light.shadowStrength),
                    0.0f, 1.0f);
                light.shadowBias = std::clamp(
                    JsonNumber(data.value("shadowBias", json(light.shadowBias)), light.shadowBias),
                    0.0f, 2.0f);
                light.shadowNormalBias = std::clamp(
                    JsonNumber(data.value("shadowNormalBias", json(light.shadowNormalBias)),
                               light.shadowNormalBias),
                    0.0f, 3.0f);
                light.shadowNearPlane = std::clamp(
                    JsonNumber(data.value("shadowNearPlane", json(light.shadowNearPlane)),
                               light.shadowNearPlane),
                    0.1f, 10.0f);
                if (type == SceneLightType::Area) {
                    light.mode = SceneLightMode::Baked;
                }
                object.light = light;
            } else if (listedLight || declaredType == "Light") {
                // A Light component without stored data (or a bare "Light"
                // object) receives Unity's default Point light.
                object.light = MakeDefaultSceneLight(SceneLightType::Point);
            }
            if (item.contains("camera") && item["camera"].is_object()) {
                const json& data = item["camera"];
                SceneCamera camera = MakeDefaultSceneCamera();
                if (data.contains("backgroundColor")) {
                    const Vec3 color =
                        ParseVec3(data, "backgroundColor", camera.backgroundColor);
                    camera.backgroundColor = {std::clamp(color.x, 0.0f, 1.0f),
                                              std::clamp(color.y, 0.0f, 1.0f),
                                              std::clamp(color.z, 0.0f, 1.0f)};
                }
                if (data.contains("projection")) {
                    static const char* const kProjections[] = {"Perspective", "Orthographic"};
                    camera.projection = static_cast<SceneCameraProjection>(ParseEnumValue(
                        data["projection"], kProjections, 2,
                        static_cast<int>(camera.projection)));
                } else if (data.contains("orthographic") && data["orthographic"].is_boolean()) {
                    camera.projection = data["orthographic"].get<bool>()
                                            ? SceneCameraProjection::Orthographic
                                            : SceneCameraProjection::Perspective;
                }
                camera.fieldOfView = std::clamp(
                    JsonNumber(data.value("fieldOfView", json(camera.fieldOfView)),
                               camera.fieldOfView),
                    1.0f, 179.0f);
                const float orthoSize =
                    JsonNumber(data.value("orthographicSize", json(camera.orthographicSize)),
                               camera.orthographicSize);
                camera.orthographicSize = orthoSize > 0.0001f ? orthoSize : 5.0f;
                const float nearPlane =
                    JsonNumber(data.value("nearClipPlane", json(camera.nearClipPlane)),
                               camera.nearClipPlane);
                camera.nearClipPlane = nearPlane > 0.0001f ? nearPlane : 0.3f;
                const float farPlane =
                    JsonNumber(data.value("farClipPlane", json(camera.farClipPlane)),
                               camera.farClipPlane);
                camera.farClipPlane =
                    farPlane > camera.nearClipPlane + 0.0001f
                        ? farPlane
                        : std::max(1000.0f, camera.nearClipPlane + 1.0f);
                if (data.contains("rect")) {
                    const json& rect = data["rect"];
                    float x = camera.rect.x;
                    float y = camera.rect.y;
                    float width = camera.rect.width;
                    float height = camera.rect.height;
                    if (rect.is_object()) {
                        x = JsonNumber(rect.value("x", json(x)), x);
                        y = JsonNumber(rect.value("y", json(y)), y);
                        width = JsonNumber(rect.value("width", json(width)), width);
                        height = JsonNumber(rect.value("height", json(height)), height);
                    } else if (rect.is_array() && rect.size() >= 4) {
                        x = JsonNumber(rect[0], x);
                        y = JsonNumber(rect[1], y);
                        width = JsonNumber(rect[2], width);
                        height = JsonNumber(rect[3], height);
                    }
                    camera.rect.x = std::clamp(x, 0.0f, 1.0f);
                    camera.rect.y = std::clamp(y, 0.0f, 1.0f);
                    camera.rect.width =
                        width > 0.0f ? std::clamp(width, 1.0e-4f, 1.0f) : 1.0f;
                    camera.rect.height =
                        height > 0.0f ? std::clamp(height, 1.0e-4f, 1.0f) : 1.0f;
                }
                object.camera = camera;
            } else if (listedCamera || declaredType == "Camera") {
                object.camera = MakeDefaultSceneCamera();
            }
            if (item.contains("collider") && item["collider"].is_object()) {
                object.collider = parseColliderJson(item["collider"]);
            } else if (listedCollider) {
                object.collider = MakeDefaultSceneCollider();
            }
            if (item.contains("extraColliders") && item["extraColliders"].is_array()) {
                for (const json& data : item["extraColliders"]) {
                    if (data.is_object()) {
                        object.extraColliders.push_back(parseColliderJson(data));
                    }
                }
            }
            if (item.contains("rigidbody") && item["rigidbody"].is_object()) {
                const json& data = item["rigidbody"];
                SceneRigidbody rigidbody = MakeDefaultSceneRigidbody();
                rigidbody.mass = JsonNumber(json(data.value("mass", json(rigidbody.mass))),
                                            rigidbody.mass);
                rigidbody.drag = JsonNumber(json(data.value("drag", json(rigidbody.drag))),
                                            rigidbody.drag);
                rigidbody.angularDrag =
                    JsonNumber(json(data.value("angularDrag", json(rigidbody.angularDrag))),
                               rigidbody.angularDrag);
                rigidbody.useGravity = data.value("useGravity", rigidbody.useGravity);
                rigidbody.interpolate = data.value("interpolate", rigidbody.interpolate);
                rigidbody.mass = std::max(0.001f, rigidbody.mass);
                rigidbody.drag = std::max(0.0f, rigidbody.drag);
                rigidbody.angularDrag = std::max(0.0f, rigidbody.angularDrag);
                object.rigidbody = rigidbody;
            } else if (listedRigidbody) {
                object.rigidbody = MakeDefaultSceneRigidbody();
            }
            if (item.contains("ui") && item["ui"].is_object()) {
                const json& data = item["ui"];
                SceneUiWidgetType uiType = SceneUiWidgetType::Image;
                static const char* const kUiTypes[] = {
                    "UIImage", "UIText", "UIButton", "UICheckbox", "UISlider", "UIInputField",
                    "UIPanel"};
                if (data.contains("type")) {
                    uiType = static_cast<SceneUiWidgetType>(ParseEnumValue(
                        data["type"], kUiTypes, 7, 0));
                }
                SceneUiElement ui = MakeDefaultSceneUiElement(uiType);
                ui.visible = data.value("visible", ui.visible);
                if (uiType == SceneUiWidgetType::Panel) {
                    ui.hud = data.value("hud", ui.hud);
                    ui.hudAnchor = data.value("hudAnchor", ui.hudAnchor);
                    ui.layer = data.value("layer", ui.layer);
                } else if (data.contains("hud") && data["hud"].is_boolean()) {
                    // Legacy scene: the widget's HUD flag is migrated below
                    // into a parent panel.
                    ui.hud = data["hud"].get<bool>();
                }
                if (data.contains("hudDesignSize")) {
                    const Vec2 size = ParseVec2(data, "hudDesignSize", ui.hudDesignSize);
                    ui.hudDesignSize = size;
                }
                if (data.contains("panelSize")) {
                    ui.panelSize = ParseVec2(data, "panelSize", ui.panelSize);
                }
                if (data.contains("textRectTopLeft")) {
                    ui.textRectTopLeft = ParseVec2(data, "textRectTopLeft", ui.textRectTopLeft);
                }
                if (data.contains("textRectBottomRight")) {
                    ui.textRectBottomRight =
                        ParseVec2(data, "textRectBottomRight", ui.textRectBottomRight);
                }
                if (ui.type == SceneUiWidgetType::InputField) {
                    // Older scenes had no draggable InputField bounds; keep the
                    // historical default rect instead of the generic Text one.
                    if (!data.contains("textRectTopLeft")) {
                        ui.textRectTopLeft = {-210.0f, 36.0f};
                    }
                    if (!data.contains("textRectBottomRight")) {
                        ui.textRectBottomRight = {210.0f, -36.0f};
                    }
                }
                ui.imageFile = data.value("imageFile", ui.imageFile);
                ui.text = data.value("text", ui.text);
                ui.placeholder = data.value("placeholder", ui.placeholder);
                ui.fontFile = data.value("fontFile", ui.fontFile);
                ui.inputText = data.value("inputText", ui.inputText);
                ui.fontSize = JsonNumber(json(data.value("fontSize", json(ui.fontSize))), ui.fontSize);
                const auto parseColor = [&](const char* key, Color& target) {
                    if (!data.contains(key)) {
                        return;
                    }
                    const json& value = data[key];
                    if (value.is_array() && value.size() >= 3) {
                        for (int i = 0; i < 4 && i < static_cast<int>(value.size()); ++i) {
                            const int channel = std::clamp(
                                static_cast<int>(std::lround(JsonNumber(value[i], 0.0f))), 0, 255);
                            if (i == 0) target.r = static_cast<uint8_t>(channel);
                            if (i == 1) target.g = static_cast<uint8_t>(channel);
                            if (i == 2) target.b = static_cast<uint8_t>(channel);
                            if (i == 3) target.a = static_cast<uint8_t>(channel);
                        }
                    }
                };
                parseColor("backgroundColor", ui.backgroundColor);
                parseColor("textColor", ui.textColor);
                parseColor("hoverColor", ui.hoverColor);
                parseColor("pressedColor", ui.pressedColor);
                parseColor("accentColor", ui.accentColor);
                ui.cornerRadius = JsonNumber(json(data.value("cornerRadius", json(ui.cornerRadius))), ui.cornerRadius);
                ui.padding = JsonNumber(json(data.value("padding", json(ui.padding))), ui.padding);
                ui.opacity = JsonNumber(json(data.value("opacity", json(ui.opacity))), ui.opacity);
                ui.checked = data.value("checked", ui.checked);
                ui.value = JsonNumber(json(data.value("value", json(ui.value))), ui.value);
                ui.minValue = JsonNumber(json(data.value("minValue", json(ui.minValue))), ui.minValue);
                ui.maxValue = JsonNumber(json(data.value("maxValue", json(ui.maxValue))), ui.maxValue);
                ui.step = JsonNumber(json(data.value("step", json(ui.step))), ui.step);
                ui.multiline = data.value("multiline", ui.multiline);
                ui.password = data.value("password", ui.password);
                ui.maxLength = data.value("maxLength", ui.maxLength);
                ui.showValue = data.value("showValue", ui.showValue);
                NormalizeSceneUiElement(ui);
                object.ui = std::move(ui);
            }
            if (item.contains("scripts") && item["scripts"].is_array()) {
                for (const json& entry : item["scripts"]) {
                    if (!entry.is_object() || object.scripts.size() >= 64) {
                        continue;
                    }
                    SceneScriptInstance script;
                    script.path = entry.value("path", std::string());
                    script.className = entry.value("class", std::string());
                    if (script.path.empty() || script.className.empty()) {
                        continue;
                    }
                    if (entry.contains("fields") && entry["fields"].is_object()) {
                        for (auto it = entry["fields"].begin();
                             it != entry["fields"].end(); ++it) {
                            SceneScriptField field;
                            field.name = it.key();
                            const json& value = it.value();
                            if (value.is_number()) {
                                field.type = static_cast<int>(ScriptFieldType::Float);
                                field.value[0] = JsonNumber(value, 0.0f);
                            } else if (value.is_array()) {
                                if (value.size() == 2) {
                                    field.type = static_cast<int>(ScriptFieldType::Vector2);
                                } else if (value.size() == 3) {
                                    field.type = static_cast<int>(ScriptFieldType::Vector3);
                                } else if (value.size() >= 4) {
                                    field.type = static_cast<int>(ScriptFieldType::Vector4);
                                } else {
                                    field.type = static_cast<int>(ScriptFieldType::Float);
                                }
                                for (size_t i = 0; i < 4 && i < value.size(); ++i) {
                                    field.value[i] = JsonNumber(value[i], 0.0f);
                                }
                            } else if (value.is_boolean()) {
                                field.type = static_cast<int>(ScriptFieldType::Bool);
                                field.value[0] = value.get<bool>() ? 1.0f : 0.0f;
                            } else if (value.is_string()) {
                                field.type = static_cast<int>(ScriptFieldType::String);
                                field.text = value.get<std::string>();
                            }
                            script.fields.push_back(std::move(field));
                        }
                    }
                    object.scripts.push_back(std::move(script));
                }
            }
            if (item.contains("bones") && item["bones"].is_array()) {
                for (const json& entry : item["bones"]) {
                    if (!entry.is_object() || object.bones.size() >= 256) {
                        continue;
                    }
                    SceneBone bone;
                    bone.name = entry.value("name", std::string());
                    bone.parent = entry.value("parent", -1);
                    if (entry.contains("head") && entry["head"].is_object()) {
                        const json& h = entry["head"];
                        bone.head = {JsonNumber(json(h.value("x", 0.0)), 0.0f),
                                     JsonNumber(json(h.value("y", 0.0)), 0.0f),
                                     JsonNumber(json(h.value("z", 0.0)), 0.0f)};
                    }
                    if (entry.contains("tail") && entry["tail"].is_object()) {
                        const json& t = entry["tail"];
                        bone.tail = {JsonNumber(json(t.value("x", 0.0)), 0.0f),
                                     JsonNumber(json(t.value("y", 0.0)), 0.0f),
                                     JsonNumber(json(t.value("z", 1.0)), 1.0f)};
                    }
                    if (entry.contains("rotation") && entry["rotation"].is_object()) {
                        const json& r = entry["rotation"];
                        bone.rotation = {JsonNumber(json(r.value("x", 0.0)), 0.0f),
                                         JsonNumber(json(r.value("y", 0.0)), 0.0f),
                                         JsonNumber(json(r.value("z", 0.0)), 0.0f)};
                    }
                    if (entry.contains("childOf") && entry["childOf"].is_object()) {
                        const json& c = entry["childOf"];
                        bone.childOf.enabled = c.value("enabled", false);
                        bone.childOf.targetObjectId = c.value("targetObject", -1);
                        bone.childOf.targetBone = c.value("targetBone", -1);
                        bone.childOf.influence =
                            std::clamp(JsonNumber(json(c.value("influence", 1.0)), 1.0f),
                                       0.0f, 1.0f);
                        if (c.contains("inverse")) {
                            Mat4 inverse = IdentityMat4();
                            if (ParseMat4(c["inverse"], inverse)) {
                                bone.childOf.inverse = inverse;
                            }
                        }
                    }
                    object.bones.push_back(std::move(bone));
                }
                for (SceneBone& bone : object.bones) {
                    if (bone.parent < 0 ||
                        static_cast<size_t>(bone.parent) >= object.bones.size()) {
                        bone.parent = -1;
                    }
                }
                for (size_t i = 0; i < object.bones.size(); ++i) {
                    int current = object.bones[i].parent;
                    size_t guard = 0;
                    while (current >= 0 && guard++ <= object.bones.size()) {
                        if (static_cast<size_t>(current) == i) {
                            object.bones[i].parent = -1;
                            break;
                        }
                        current = object.bones[static_cast<size_t>(current)].parent;
                    }
                }
            }
            CanonicalizeComponents(object);
            objects_.push_back(std::move(object));
            usedIds.insert(id);
            maxId = std::max(maxId, id);
        }
    }
    if (document.contains("actions") && document["actions"].is_array()) {
        for (const json& item : document["actions"]) {
            if (!item.is_object()) {
                continue;
            }
            SceneActionClip clip;
            if (item.contains("name") && item["name"].is_string()) {
                clip.name = item["name"].get<std::string>();
            }
            if (clip.name.empty() || FindAction(clip.name) != nullptr) {
                continue;
            }
            if (item.contains("fps") && item["fps"].is_number_integer()) {
                clip.fps = item["fps"].get<int>();
            }
            clip.fps = std::clamp(clip.fps, 1, kSceneActionMaxFps);
            if (item.contains("endFrame") && item["endFrame"].is_number_integer()) {
                clip.endFrame = item["endFrame"].get<int>();
            }
            clip.endFrame = std::clamp(clip.endFrame, 1,
                                       static_cast<int>(kSceneActionMaxFrame));
            if (item.contains("tracks") && item["tracks"].is_array()) {
                for (const json& track : item["tracks"]) {
                    if (!track.is_object() || !track.contains("objectId") ||
                        !track["objectId"].is_number_integer()) {
                        continue;
                    }
                    const int objectId = track["objectId"].get<int>();
                    if (objectId <= 0) {
                        continue;
                    }
                    std::vector<std::vector<SceneActionKeyframe>> channels;
                    if (track.contains("channels") && track["channels"].is_array()) {
                        for (const json& channelJson : track["channels"]) {
                            std::vector<SceneActionKeyframe> keys;
                            if (channelJson.is_array()) {
                                for (const json& keyJson : channelJson) {
                                    if (!keyJson.is_object() ||
                                        !keyJson.contains("frame") ||
                                        !keyJson["frame"].is_number_integer()) {
                                        continue;
                                    }
                                    SceneActionKeyframe key;
                                    key.frame = std::clamp(keyJson["frame"].get<int>(), 0,
                                                           static_cast<int>(kSceneActionMaxFrame));
                                    if (keyJson.contains("value") &&
                                        keyJson["value"].is_number()) {
                                        key.value = JsonNumber(keyJson["value"], 0.0f);
                                    }
                                    if (!std::isfinite(key.value)) {
                                        key.value = 0.0f;
                                    }
                                    if (keyJson.contains("interpolation")) {
                                        const json& interpolation = keyJson["interpolation"];
                                        if (interpolation.is_string()) {
                                            SceneActionParseInterpolation(
                                                interpolation.get<std::string>(),
                                                key.interpolation);
                                        } else if (interpolation.is_number_integer()) {
                                            const int value =
                                                interpolation.get<int>();
                                            if (value >= 0 &&
                                                value <= static_cast<int>(
                                                             SceneActionInterpolation::Custom)) {
                                                key.interpolation =
                                                    static_cast<SceneActionInterpolation>(value);
                                            }
                                        }
                                    }
                                    if (keyJson.contains("easing") &&
                                        keyJson["easing"].is_number_integer()) {
                                        key.easing =
                                            std::clamp(keyJson["easing"].get<int>(), 0, 3);
                                    }
                                    if (keyJson.contains("equation") &&
                                        keyJson["equation"].is_string()) {
                                        key.equation =
                                            keyJson["equation"].get<std::string>();
                                    }
                                    keys.push_back(std::move(key));
                                }
                            }
                            std::stable_sort(keys.begin(), keys.end(),
                                             [](const SceneActionKeyframe& a,
                                                const SceneActionKeyframe& b) {
                                                 return a.frame < b.frame;
                                             });
                            keys.erase(std::unique(keys.begin(), keys.end(),
                                                   [](const SceneActionKeyframe& a,
                                                      const SceneActionKeyframe& b) {
                                                       return a.frame == b.frame;
                                                   }),
                                       keys.end());
                            channels.push_back(std::move(keys));
                        }
                    }
                    clip.tracks[objectId] = std::move(channels);
                }
            }
            actions_.push_back(std::move(clip));
        }
    }
    nextId_ = maxId + 1;

    for (SceneObject& object : objects_) {
        for (SceneBone& bone : object.bones) {
            SceneBoneChildOf& constraint = bone.childOf;
            const SceneObject* target = FindObject(constraint.targetObjectId);
            if (!target) {
                constraint.targetObjectId = -1;
                constraint.targetBone = -1;
                constraint.enabled = false;
                constraint.inverse = IdentityMat4();
            } else if (constraint.targetBone < 0 ||
                       static_cast<size_t>(constraint.targetBone) >= target->bones.size()) {
                constraint.targetBone = -1;
            }
            constraint.influence = std::clamp(constraint.influence, 0.0f, 1.0f);
        }
        if (object.parentObjectId == object.id || !FindObject(object.parentObjectId)) {
            object.parentObjectId = -1;
            object.parentInverse = IdentityMat4();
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
            object.parentInverse = IdentityMat4();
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
    if (document.contains("defaultCamera") && document["defaultCamera"].is_number_integer()) {
        const int cameraId = document["defaultCamera"].get<int>();
        const SceneObject* camera = FindObject(cameraId);
        defaultCameraId_ = (camera && camera->camera.has_value()) ? cameraId : -1;
    }
    MigrateLegacyUi();
    return true;
}

bool SceneDocument::LoadFromFile(const std::filesystem::path& path,
                                 SceneEditorCamera* editorCamera) {
    Reset();
    if (editorCamera != nullptr) {
        *editorCamera = SceneEditorCamera{};
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!LoadFromJson(buffer.str(), editorCamera)) {
        return false;
    }
    // Linked data is persisted as a self-contained snapshot for undo / redo
    // and offline viewing, then refreshed from its source whenever the real
    // scene file is opened.
    std::string linkError;
    (void)RefreshLinkedScenes(path.parent_path(), &linkError);
    return true;
}

bool SceneDocument::SaveToFile(const std::filesystem::path& path,
                               const SceneEditorCamera* editorCamera) const {
    if (path.empty()) {
        return false;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << ToJson(editorCamera);
    stream.flush();
    return stream.good();
}

bool SceneDocument::SaveEditorCameraOnly(const std::filesystem::path& path,
                                         const SceneEditorCamera& editorCamera) {
    if (path.empty() || !editorCamera.valid) {
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    input.close();
    const std::string text = buffer.str();
    bool blank = true;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            blank = false;
            break;
        }
    }
    json document = json::object();
    if (!blank) {
        try {
            document = json::parse(text);
        } catch (...) {
            return false;
        }
        if (!document.is_object()) {
            return false;
        }
    }
    document["editorCamera"] = EditorCameraJson(editorCamera);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << document.dump(2) << '\n';
    stream.flush();
    return stream.good();
}
