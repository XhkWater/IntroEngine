bool EditorWorkspace::DropMaterialFileOnSceneRendererAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded || paths.empty()) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return false;
    }
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f || !prop.contains(x, y)) {
        return false;
    }
    for (size_t r = 0; r < object->meshRenderers.size() &&
                       r < state.propertyLayout.meshRenderers.size();
         ++r) {
        const SceneMeshRendererLayout& rendererLayout =
            state.propertyLayout.meshRenderers[r];
        const Rect& field =
            rendererLayout.fields[static_cast<int>(ScenePropertyField::MeshRendererMaterialFile)];
        const Rect& button = rendererLayout.materialFileButton;
        const bool onField = field.w > 1.0f && field.h > 1.0f && field.contains(x, y);
        const bool onButton = button.w > 1.0f && button.h > 1.0f && button.contains(x, y);
        if (!onField && !onButton) {
            continue;
        }
        for (const std::filesystem::path& source : paths) {
            std::error_code ec;
            if (!IsMaterialFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
                continue;
            }
            std::string error;
            if (SetSceneMeshRendererMaterialFile(panel.id, state.activeObject,
                                                 static_cast<int>(r), source, &error)) {
                return true;
            }
            LogWarn("Could not apply dropped material '%s': %s",
                    platform::PathToUtf8(source).c_str(), error.c_str());
            return false;
        }
        return false;
    }
    return false;
}

bool EditorWorkspace::DropImageFileOnMaterialInspectorAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::MaterialGraph || !panel.material || paths.empty()) {
        return false;
    }
    const Rect target = panel.material->InspectorImageDropRect();
    if (target.w <= 1.0f || target.h <= 1.0f || !target.contains(x, y)) {
        return false;
    }
    const int nodeId = panel.material->SelectedNodeId();
    for (const std::filesystem::path& source : paths) {
        std::error_code ec;
        if (!IsImageFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
            continue;
        }
        std::string error;
        if (SetMaterialImagePath(panel.id, nodeId, source, &error)) {
            return true;
        }
        LogWarn("Could not apply dropped image '%s': %s",
                platform::PathToUtf8(source).c_str(), error.c_str());
        return false;
    }
    return false;
}

bool EditorWorkspace::DropExternalFilesAt(float x, float y,
                                          const std::vector<std::filesystem::path>& paths) {
    ComputeLayout();
    if (paths.empty()) {
        return false;
    }
    Panel* panel = PanelAt(x, y);
    if (panel && panel->type == PanelType::CodeEditor && panel->code) {
        // Files dropped from Windows Explorer / the desktop onto a code
        // editor's title row or body open as tabs in that panel.
        bool openedAny = false;
        for (const std::filesystem::path& source : paths) {
            std::error_code sourceEc;
            if (!std::filesystem::is_regular_file(source, sourceEc)) {
                continue;
            }
            std::string error;
            if (panel->code->OpenFile(source, &error)) {
                openedAny = true;
            } else {
                LogWarn("Could not open dropped code file '%s': %s",
                        platform::PathToUtf8(source).c_str(), error.c_str());
            }
        }
        if (openedAny) {
            activePanelId_ = panel->id;
            RenumberTitles();
            return true;
        }
        return false;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropMaterialFileOnSceneRendererAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropScriptFileOnSceneObjectAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph &&
        DropImageFileOnMaterialInspectorAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph && paths.size() == 1 &&
        DropMaterialFileAt(x, y, paths.front())) {
        return true;
    }
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    // Dropping onto a folder row copies into that folder; dropping onto a file
    // row (or blank space) uses its parent / the explorer's current target.
    std::filesystem::path targetDirectory;
    const int row = ExplorerRowAt(*panel, x, y);
    if (row >= 0 && row < static_cast<int>(panel->explorer.rows.size())) {
        const VisibleRow& info = panel->explorer.rows[static_cast<size_t>(row)];
        if (!info.pendingCreate) {
            const std::filesystem::path rowPath =
                info.root ? panel->explorer.root : std::filesystem::path(info.key);
            targetDirectory = info.isDirectory ? rowPath : rowPath.parent_path();
        }
    }
    if (targetDirectory.empty()) {
        targetDirectory = ExplorerTargetDirectory(*panel);
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }

    const std::vector<std::filesystem::path> sources = TopLevelPaths(paths);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& rawSource : sources) {
        std::filesystem::path source = rawSource;
        std::error_code absoluteEc;
        const std::filesystem::path absolute = std::filesystem::absolute(source, absoluteEc);
        if (!absoluteEc) {
            source = absolute.lexically_normal();
        }
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            LogWarn("Dropped path does not exist: '%s'",
                    platform::PathToUtf8(source).c_str());
            continue;
        }
        // Never copy a folder into itself, and skip items already sitting in
        // the destination folder (that would only create a ' (2)' duplicate).
        if (PathIsInsideOrEqualIgnoringCase(targetDirectory, source) ||
            PathIsSame(targetDirectory, source.parent_path())) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code copyEc;
        std::filesystem::copy(source, destination,
                              std::filesystem::copy_options::recursive, copyEc);
        if (copyEc) {
            LogWarn("Failed to copy dropped '%s' to '%s': %s",
                    platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(),
                    copyEc.message().c_str());
            std::error_code cleanupEc;
            std::filesystem::remove_all(destination, cleanupEc);
            continue;
        }
        destinations.push_back(destination);
    }
    if (destinations.empty()) {
        return false;
    }
    FinishPaste(*panel, targetDirectory, destinations);
    LogInfo("Imported %zu dropped item(s) into '%s'", destinations.size(),
            platform::PathToUtf8(targetDirectory).c_str());
    return true;
}

const std::filesystem::path& EditorWorkspace::ScenePath(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    static const std::filesystem::path kEmpty;
    return panel && panel->type == PanelType::SceneEditor ? panel->scenePath : kEmpty;
}

float EditorWorkspace::SceneViewYaw(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.yaw : 0.0f;
}

float EditorWorkspace::SceneViewPitch(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.pitch : 0.0f;
}

float EditorWorkspace::SceneViewDistance(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.distance : 0.0f;
}

bool EditorWorkspace::SceneViewPerspective(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.perspective : false;
}

float EditorWorkspace::SceneViewRatio(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0.0f;
    }
    return ClampSceneViewRatio(*panel, panel->sceneViewRatio);
}

Vec3 EditorWorkspace::SceneViewTarget(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.target : Vec3{};
}

bool EditorWorkspace::SceneViewAnimating(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->view.animating;
}

bool EditorWorkspace::SceneCameraPreviewActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor &&
           panel->view.cameraPreview.active;
}

int EditorWorkspace::SceneCameraPreviewObject(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        !panel->view.cameraPreview.active) {
        return -1;
    }
    return panel->view.cameraPreview.objectId;
}

void EditorWorkspace::SetSceneViewForPreview(int panelId, float yaw, float pitch, float distance,
                                             const Vec3& target, bool perspective) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    SceneViewState& view = panel->view;
    view.animating = false;
    view.yaw = yaw;
    view.pitch = std::clamp(pitch, -kPi * 0.5f, kPi * 0.5f);
    view.distance = std::max(0.01f, distance);
    view.target = target;
    view.perspective = perspective;
}

void EditorWorkspace::AnimateSceneViewTo(Panel& panel, float targetYaw, float targetPitch) {
    SceneViewState& view = panel.view;
    float delta = targetYaw - view.yaw;
    while (delta > kPi) {
        delta -= 2.0f * kPi;
    }
    while (delta < -kPi) {
        delta += 2.0f * kPi;
    }
    view.animating = true;
    view.animFromYaw = view.yaw;
    view.animFromPitch = view.pitch;
    view.animToYaw = view.yaw + delta;
    view.animToPitch = std::clamp(targetPitch, -kPi * 0.5f, kPi * 0.5f);
    view.animFinalYaw = targetYaw;
    view.animElapsed = 0.0f;
    view.animLastTime = time_;
}

void EditorWorkspace::AdvanceSceneViewAnimations(double time) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->view.animating) {
            continue;
        }
        SceneViewState& view = panel->view;
        const float dt = static_cast<float>(std::max(0.0, time - view.animLastTime));
        view.animLastTime = time;
        view.animElapsed += dt;
        const float progress =
            view.animDuration > 0.0f
                ? std::clamp(view.animElapsed / view.animDuration, 0.0f, 1.0f)
                : 1.0f;
        const float eased = progress * progress * (3.0f - 2.0f * progress);
        if (progress >= 1.0f) {
            view.yaw = view.animFinalYaw;
            view.pitch = view.animToPitch;
            view.animating = false;
        } else {
            view.yaw = view.animFromYaw + (view.animToYaw - view.animFromYaw) * eased;
            view.pitch = view.animFromPitch + (view.animToPitch - view.animFromPitch) * eased;
        }
    }
}

Rect EditorWorkspace::SceneFullBodyRect(const Panel& panel) const {
    const float top = panel.headerRect.bottom();
    return {panel.rect.x, top, panel.rect.w, std::max(0.0f, panel.rect.bottom() - top)};
}

float EditorWorkspace::ClampSceneViewRatio(const Panel& panel, float ratio) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f) {
        return 0.5f;
    }
    // Keep both the 3D view and the properties panel usable in narrow panels.
    const float minView = std::min(S(160.0f), full.w * 0.4f);
    const float minProperties = std::min(S(160.0f), full.w * 0.4f);
    const float lo = minView / full.w;
    const float hi = 1.0f - minProperties / full.w;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneBodyRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return full;
    }
    const float ratio = ClampSceneViewRatio(panel, panel.sceneViewRatio);
    return {full.x, full.y, full.w * ratio, full.h};
}

Rect EditorWorkspace::ScenePropertyRect(const Panel& panel) const {
    return ScenePropertiesRect(panel);
}

Rect EditorWorkspace::SceneSplitterRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return {};
    }
    const float dividerX =
        full.x + full.w * ClampSceneViewRatio(panel, panel.sceneViewRatio);
    const float width = S(8.0f);
    return {dividerX - width * 0.5f, full.y, width, full.h};
}

int EditorWorkspace::SceneSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor) {
            continue;
        }
        const Rect hit = SceneSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        activeSceneSplitter_ = SceneSplitterState{};
        return;
    }
    const Rect full = SceneFullBodyRect(*panel);
    if (full.w <= 0.0f) {
        return;
    }
    const float dividerX = input.mouseX - activeSceneSplitter_.grabOffset;
    const float raw = (dividerX - full.x) / full.w;
    panel->sceneViewRatio = ClampSceneViewRatio(*panel, raw);
}

bool EditorWorkspace::SceneGizmoHit(const Panel& panel, float x, float y, Vec3& dir) const {
    if (panel.view.cameraPreview.active) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const float radius = std::min(S(34.0f), std::min(body.w, body.h) * 0.12f);
    if (radius <= S(12.0f)) {
        return false;
    }
    const Vec2 center{body.right() - S(12.0f) - radius, body.y + S(12.0f) + radius};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    struct GizmoAxis {
        Vec3 dir;
        bool positive;
    };
    const GizmoAxis axes[6] = {
        {{1.0f, 0.0f, 0.0f}, true},  {{-1.0f, 0.0f, 0.0f}, false},
        {{0.0f, 1.0f, 0.0f}, true},  {{0.0f, -1.0f, 0.0f}, false},
        {{0.0f, 0.0f, 1.0f}, true},  {{0.0f, 0.0f, -1.0f}, false},
    };
    const float cp = std::cos(panel.view.pitch);
    const Vec3 viewDir{cp * std::sin(panel.view.yaw), -cp * std::cos(panel.view.yaw),
                       std::sin(panel.view.pitch)};
    float bestDistance = 1.0e9f;
    float bestDepth = -1.0e9f;
    bool found = false;
    for (const GizmoAxis& axis : axes) {
        const Vec2 pos{center.x + Dot(axis.dir, camera.right) * radius,
                       center.y - Dot(axis.dir, camera.up) * radius};
        const float hitRadius = S(11.0f);
        const float dx = x - pos.x;
        const float dy = y - pos.y;
        const float distance = dx * dx + dy * dy;
        if (distance > hitRadius * hitRadius) {
            continue;
        }
        // When the two ends of an axis overlap (viewing straight down that
        // axis), the handle facing the camera wins instead of the positive one.
        const float depth = Dot(axis.dir, viewDir);
        if (distance < bestDistance - 0.01f ||
            (distance <= bestDistance + 0.01f && depth > bestDepth)) {
            bestDistance = distance;
            bestDepth = depth;
            dir = axis.dir;
            found = true;
        }
    }
    return found;
}

// ---------------------------------------------------------------------------
// 3D viewport object picking and marquee selection.
// ---------------------------------------------------------------------------

bool EditorWorkspace::SceneMarqueeActive() const {
    return sceneMarquee_.pressed && sceneMarquee_.dragging;
}

Rect EditorWorkspace::SceneMarqueeRect() const {
    if (!sceneMarquee_.pressed || !sceneMarquee_.dragging) {
        return {};
    }
    const Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const Rect body = SceneBodyRect(*panel);
    const float left = std::clamp(std::min(sceneMarquee_.startX, sceneMarquee_.currentX),
                                  body.x, body.right());
    const float right = std::clamp(std::max(sceneMarquee_.startX, sceneMarquee_.currentX),
                                   body.x, body.right());
    const float top = std::clamp(std::min(sceneMarquee_.startY, sceneMarquee_.currentY),
                                 body.y, body.bottom());
    const float bottom = std::clamp(std::max(sceneMarquee_.startY, sceneMarquee_.currentY),
                                    body.y, body.bottom());
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

bool EditorWorkspace::SceneObjectScreenPosition(const Panel& panel, int objectId, Vec2& out,
                                                float& depth) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    const SceneDocument& doc = panel.scene.doc;
    if (!doc.IsObject(objectId)) {
        return false;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return false;
    }
    const Mat4 world = doc.WorldMatrix(objectId);
    const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const Vec3 cameraPoint = ToCameraSpace(camera, position);
    if (camera.perspective && cameraPoint.z < 0.05f) {
        return false;
    }
    out = ProjectCameraPoint(camera, cameraPoint);
    depth = cameraPoint.z;
    return true;
}

float EditorWorkspace::SceneObjectIconSize(const Panel& panel,
                                           const SceneObject& object) const {
    const SceneUiState& state = panel.scene;
    const bool selected =
        state.selected.count(object.id) > 0 || state.activeObject == object.id;
    const bool hovered = hoverSceneObjectId_ == object.id;
    if (object.light.has_value() || object.camera.has_value()) {
        return selected ? S(26.0f) : (hovered ? S(23.0f) : S(21.0f));
    }
    // Empties get a compact Blender-like plain-axes marker so they can be
    // seen and clicked directly in the viewport.
    return selected ? S(24.0f) : (hovered ? S(22.0f) : S(19.0f));
}

Rect EditorWorkspace::SceneObjectViewportRect(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return {};
    }
    Vec2 center{};
    float depth = 0.0f;
    if (!SceneObjectScreenPosition(*panel, objectId, center, depth)) {
        return {};
    }
    const float size = SceneObjectIconSize(*panel, *object);
    return {center.x - size * 0.5f, center.y - size * 0.5f, size, size};
}

int EditorWorkspace::PickSceneObject(const Panel& panel, float x, float y,
                                     Vec3* hitPoint) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return -1;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f || !body.contains(x, y)) {
        return -1;
    }
    const SceneDocument& doc = panel.scene.doc;
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    // Markers (lights, empties and unrendered meshes) are drawn after all
    // shaded geometry and therefore sit on top of it, without a depth test.
    // Keep marker and mesh hits separate so a visible marker always wins over
    // a face behind it; within each group pick by on-screen distance / depth.
    int bestMarkerId = -1;
    float bestMarkerDistanceSq = 1.0e30f;
    float bestMarkerDepth = 1.0e30f;
    Vec3 bestMarkerWorld{};
    auto betterMarker = [&](float distanceSq, float depth, int id, const Vec3& world) {
        if (distanceSq < bestMarkerDistanceSq - 0.01f ||
            (std::fabs(distanceSq - bestMarkerDistanceSq) <= 0.01f &&
             depth < bestMarkerDepth - 0.0001f)) {
            bestMarkerDistanceSq = distanceSq;
            bestMarkerDepth = depth;
            bestMarkerId = id;
            bestMarkerWorld = world;
        }
    };
    int bestMeshId = -1;
    float bestMeshDepth = 1.0e30f;
    Vec3 bestMeshWorld{};
    // Reconstructs the world-space point that projected onto (x, y) at the
    // given camera-forward depth, for both perspective and orthographic views.
    const auto worldAtScreen = [&](float depth) {
        Vec3 cameraPoint{};
        if (camera.perspective) {
            cameraPoint.x = (x - camera.center.x) / camera.focal * depth;
            cameraPoint.y = -(y - camera.center.y) / camera.focal * depth;
        } else {
            cameraPoint.x = (x - camera.center.x) / camera.orthoScale;
            cameraPoint.y = -(y - camera.center.y) / camera.orthoScale;
        }
        cameraPoint.z = depth;
        return camera.eye + camera.right * cameraPoint.x + camera.up * cameraPoint.y +
               camera.forward * cameraPoint.z;
    };
    auto insideTriangle = [](float px, float py, const Vec2& a, const Vec2& b, const Vec2& c) {
        auto edge = [&](const Vec2& u, const Vec2& v) {
            return (px - u.x) * (v.y - u.y) - (py - u.y) * (v.x - u.x);
        };
        const float e0 = edge(a, b);
        const float e1 = edge(b, c);
        const float e2 = edge(c, a);
        const bool negative = e0 < -1.0e-4f || e1 < -1.0e-4f || e2 < -1.0e-4f;
        const bool positive = e0 > 1.0e-4f || e1 > 1.0e-4f || e2 > 1.0e-4f;
        return !(negative && positive);
    };
    auto hitDepth = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c, float za,
                       float zb, float zc, bool perspective) {
        const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
            return (v.x - u.x) * (q.y - u.y) - (v.y - u.y) * (q.x - u.x);
        };
        const float area = edge(a, b, c);
        if (std::fabs(area) < 1.0e-8f) {
            return std::numeric_limits<float>::max();
        }
        const float w0 = std::max(0.0f, edge(b, c, p) / area);
        const float w1 = std::max(0.0f, edge(c, a, p) / area);
        const float w2 = std::max(0.0f, edge(a, b, p) / area);
        if (!perspective) {
            return w0 * za + w1 * zb + w2 * zc;
        }
        const float inverse = w0 / za + w1 / zb + w2 / zc;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    };
    for (const SceneObject& object : doc.Objects()) {
        // Shaded meshes are picked against their actual projected triangles,
        // not just a marker at the pivot.
        if (object.mesh.has_value() && SceneObjectHasEnabledMeshRenderer(object) &&
            SceneMeshValidTriangleCount(*object.mesh) > 0) {
            const SceneMesh& mesh = *object.mesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            const auto determinant = [&]() {
                return world.m[0][0] * (world.m[1][1] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][1]) -
                       world.m[0][1] * (world.m[1][0] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][0]) +
                       world.m[0][2] * (world.m[1][0] * world.m[2][1] -
                                        world.m[1][1] * world.m[2][0]);
            };
            const float determinantSign = determinant() < 0.0f ? -1.0f : 1.0f;
            // Polygons are triangulated only for this hit test; a concave face
            // still counts only where its own surface is.
            const std::vector<uint32_t> triangles = SceneMeshTriangles(mesh);
            for (size_t t = 0; t * 3 + 2 < triangles.size(); ++t) {
                const uint32_t ia = triangles[t * 3];
                const uint32_t ib = triangles[t * 3 + 1];
                const uint32_t ic = triangles[t * 3 + 2];
                if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                    ic >= mesh.vertices.size() || ia == ib || ib == ic || ia == ic) {
                    continue;
                }
                const Mat4& m = world;
                auto transformPoint = [&](const Vec3& p) {
                    return Vec3{m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
                                m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
                                m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
                };
                const Vec3 wa = transformPoint(mesh.vertices[ia]);
                const Vec3 wb = transformPoint(mesh.vertices[ib]);
                const Vec3 wc = transformPoint(mesh.vertices[ic]);
                Vec3 normal = Cross(wb - wa, wc - wa);
                const float normalLength = std::sqrt(Dot(normal, normal));
                if (normalLength < 1.0e-8f) {
                    continue;
                }
                normal = normal * (determinantSign / normalLength);
                const Vec3 centroid = (wa + wb + wc) * (1.0f / 3.0f);
                Vec3 toEye = camera.eye - centroid;
                const float eyeLength = std::sqrt(Dot(toEye, toEye));
                if (eyeLength < 1.0e-8f || Dot(normal, toEye) <= 0.0f) {
                    continue;
                }
                // Clip against the near plane before hit-testing: the visible
                // part of a wall that extends behind the camera is still part
                // of the object under the pointer.
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& ca = clipped[0];
                    const SceneClippedVertex& cb = clipped[k];
                    const SceneClippedVertex& cc = clipped[k + 1];
                    const Vec2 pa = ProjectCameraPoint(camera, ca.camera);
                    const Vec2 pb = ProjectCameraPoint(camera, cb.camera);
                    const Vec2 pc = ProjectCameraPoint(camera, cc.camera);
                    if (!insideTriangle(x, y, pa, pb, pc)) {
                        continue;
                    }
                    const float depth = hitDepth({x, y}, pa, pb, pc, ca.camera.z, cb.camera.z,
                                                 cc.camera.z, camera.perspective);
                    if (bestMeshId < 0 || depth < bestMeshDepth - 0.0001f) {
                        bestMeshDepth = depth;
                        bestMeshId = object.id;
                        bestMeshWorld = worldAtScreen(depth);
                    }
                }
            }
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        const float iconSize = SceneObjectIconSize(panel, object);
        const float hitRadius = std::max(iconSize * 0.5f, S(12.0f));
        const float dx = x - screen.x;
        const float dy = y - screen.y;
        const float distanceSq = dx * dx + dy * dy;
        if (distanceSq > hitRadius * hitRadius) {
            continue;
        }
        // Nearest marker to the pointer wins; overlapping markers fall back
        // to the one closest to the camera (the visually front-most icon).
        betterMarker(distanceSq, cameraPoint.z, object.id, position);
    }
    if (bestMarkerId >= 0) {
        if (hitPoint != nullptr) {
            *hitPoint = bestMarkerWorld;
        }
        return bestMarkerId;
    }
    if (bestMeshId >= 0 && hitPoint != nullptr) {
        *hitPoint = bestMeshWorld;
    }
    return bestMeshId;
}

void EditorWorkspace::UpdateSceneViewportHover() {
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.pressed) {
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return;
    }
    if (panel->view.cameraPreview.active) {
        return;
    }
    if (!SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
        return;
    }
    if (panel->scene.materialMode) {
        const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
        if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
            panel->scene.editHover = -1;
            return;
        }
    }
    Vec3 gizmoDir;
    if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
        return;
    }
    for (int i = 0; i < 3; ++i) {
        const Rect segment =
            SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
        if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
            return;
        }
    }
    if (panel->scene.editMode || panel->scene.materialMode) {
        for (int i = 0; i < 3; ++i) {
            const Rect tab =
                SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
            if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                return;
            }
        }
        if (panel->scene.materialMode) {
            for (int i = 0;; ++i) {
                const Rect button = SceneMaterialButtonRect(panel->id, i);
                if (button.w <= 0.0f || button.h <= 0.0f) {
                    break;
                }
                if (button.contains(mouseX_, mouseY_)) {
                    return;
                }
            }
        }
        const SceneMeshSelectMode selectMode =
            panel->scene.materialMode ? SceneMeshSelectMode::Face
                                      : panel->scene.editSelectMode;
        panel->scene.editHover = PickSceneMeshEditElement(
            *panel, mouseX_, mouseY_, selectMode);
        if (panel->scene.editHover >= 0) {
            hoverSceneObjectId_ = panel->scene.editObjectId;
        }
        return;
    }
    hoverSceneObjectId_ = PickSceneObject(*panel, mouseX_, mouseY_);
}

void EditorWorkspace::BeginSceneViewportSelection(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    sceneMarquee_ = SceneMarqueeState{};
    sceneMarquee_.pressed = true;
    sceneMarquee_.panelId = panel.id;
    sceneMarquee_.startX = input.mouseX;
    sceneMarquee_.startY = input.mouseY;
    sceneMarquee_.currentX = input.mouseX;
    sceneMarquee_.currentY = input.mouseY;
    sceneMarquee_.shift = input.shift;
    sceneMarquee_.ctrl = input.ctrl;
}

void EditorWorkspace::UpdateSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed) {
        return;
    }
    Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        sceneMarquee_ = SceneMarqueeState{};
        return;
    }
    if (input.mouseDown) {
        if (!sceneMarquee_.dragging) {
            const float dx = mouseX_ - sceneMarquee_.startX;
            const float dy = mouseY_ - sceneMarquee_.startY;
            const float threshold = S(kPanelDragThreshold);
            if (dx * dx + dy * dy >= threshold * threshold) {
                sceneMarquee_.dragging = true;
            }
        }
        if (sceneMarquee_.dragging) {
            const Rect body = SceneBodyRect(*panel);
            sceneMarquee_.currentX = std::clamp(mouseX_, body.x, body.right());
            sceneMarquee_.currentY = std::clamp(mouseY_, body.y, body.bottom());
        }
    } else if (!input.mouseReleased) {
        // The button was released outside the window or focus was lost.
        sceneMarquee_ = SceneMarqueeState{};
    }
}

void EditorWorkspace::FinishSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed || !input.mouseReleased) {
        return;
    }
    SceneMarqueeState finished = sceneMarquee_;
    sceneMarquee_ = SceneMarqueeState{};
    Panel* panel = FindPanel(finished.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return;
    }
    if (finished.meshEdit) {
        if (!panel->scene.editMode && !panel->scene.materialMode) {
            return;
        }
        if (finished.dragging) {
            const Rect body = SceneBodyRect(*panel);
            finished.currentX = std::clamp(input.mouseX, body.x, body.right());
            finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
            const float left = std::min(finished.startX, finished.currentX);
            const float right = std::max(finished.startX, finished.currentX);
            const float top = std::min(finished.startY, finished.currentY);
            const float bottom = std::max(finished.startY, finished.currentY);
            ApplySceneMeshEditBox(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
        } else {
            ApplySceneMeshEditClick(*panel, finished.currentX, finished.currentY,
                                    finished.shift, finished.ctrl);
        }
        return;
    }
    if (finished.dragging) {
        const Rect body = SceneBodyRect(*panel);
        finished.currentX = std::clamp(input.mouseX, body.x, body.right());
        finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
        const float left = std::min(finished.startX, finished.currentX);
        const float right = std::max(finished.startX, finished.currentX);
        const float top = std::min(finished.startY, finished.currentY);
        const float bottom = std::max(finished.startY, finished.currentY);
        ApplySceneViewportMarquee(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
    } else {
        ApplySceneViewportClick(*panel, finished.startX, finished.startY, finished.shift,
                                finished.ctrl);
    }
}

void EditorWorkspace::FinalizeSceneViewportSelection(Panel& panel,
                                                     const std::set<int>& selection,
                                                     int activeObject) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    std::set<int> valid;
    for (int id : selection) {
        if (doc.IsObject(id)) {
            valid.insert(id);
        }
    }
    int active = -1;
    if (activeObject >= 0 && valid.count(activeObject) > 0) {
        active = activeObject;
    } else if (!valid.empty()) {
        active = *valid.rbegin();
    }
    state.selected = valid;
    state.activeObject = active;
    state.activeCollection = doc.RootCollection();
    state.selectionAnchor = active >= 0 ? active : -1;
    if (active >= 0) {
        if (const SceneObject* object = doc.FindObject(active)) {
            state.activeCollection = object->collectionId;
        }
        ExpandOutlinerAncestors(panel, active);
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    if (active >= 0) {
        EnsureOutlinerRowVisible(panel, active);
    } else {
        ClampOutlinerScroll(panel);
    }
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
}

void EditorWorkspace::ApplySceneViewportClick(Panel& panel, float x, float y, bool shift,
                                              bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    const int hit = PickSceneObject(panel, x, y);
    if (hit < 0) {
        if (shift || ctrl) {
            return; // Additive clicks on empty space keep the current selection.
        }
        FinalizeSceneViewportSelection(panel, {}, -1);
        return;
    }
    const SceneObject* object = doc.FindObject(hit);
    if (!object) {
        return;
    }
    std::set<int> base;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            base.insert(id);
        }
    }
    if (ctrl) {
        // Ctrl+click toggles the picked object and makes a newly added object
        // active. Removing the active object falls back to another selection.
        if (base.count(hit) > 0) {
            base.erase(hit);
            const int active = base.count(state.activeObject) > 0 ? state.activeObject : -1;
            FinalizeSceneViewportSelection(panel, base, active);
        } else {
            base.insert(hit);
            FinalizeSceneViewportSelection(panel, base, hit);
        }
        return;
    }
    if (shift) {
        // Shift+click adds the object without dropping the existing objects
        // and makes it the active object shown in the properties panel.
        base.insert(hit);
        FinalizeSceneViewportSelection(panel, base, hit);
        return;
    }
    base.clear();
    base.insert(hit);
    FinalizeSceneViewportSelection(panel, base, hit);
}

void EditorWorkspace::ApplySceneViewportMarquee(Panel& panel, const Rect& box, bool shift,
                                                bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    struct Hit {
        int id = -1;
        float depth = 0.0f;
    };
    std::vector<Hit> hits;
    for (const SceneObject& object : doc.Objects()) {
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        // A box selects every object whose projected pivot / marker centre
        // lies inside it, including objects behind fully enclosing boxes that
        // are hidden under collapsed outliner branches.
        if (screen.x >= box.x && screen.x <= box.right() && screen.y >= box.y &&
            screen.y <= box.bottom()) {
            hits.push_back({object.id, cameraPoint.z});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (std::fabs(a.depth - b.depth) > 0.0001f) {
            return a.depth < b.depth;
        }
        return a.id < b.id;
    });
    std::set<int> result;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            result.insert(id);
        }
    }
    if (shift) {
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    } else if (ctrl) {
        for (const Hit& hit : hits) {
            if (result.count(hit.id) > 0) {
                result.erase(hit.id);
            } else {
                result.insert(hit.id);
            }
        }
    } else {
        result.clear();
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    }
    const int frontmost = hits.empty() ? -1 : hits.front().id;
    int active = -1;
    if (shift) {
        active = frontmost >= 0 ? frontmost
                                : (result.count(state.activeObject) > 0 ? state.activeObject
                                                                        : -1);
    } else if (ctrl) {
        if (result.empty()) {
            active = -1;
        } else if (result.count(state.activeObject) > 0) {
            active = state.activeObject;
        } else if (frontmost >= 0 && result.count(frontmost) > 0) {
            active = frontmost;
        } else {
            active = -1; // Finalize falls back to another selected object.
        }
    } else {
        active = frontmost;
    }
    FinalizeSceneViewportSelection(panel, result, active);
}

void EditorWorkspace::ApplySceneViewKeys(Panel& panel, const UiInput& input) {
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active && ContainsKey(input, GLFW_KEY_ESCAPE)) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneCameraPreview)) {
        const bool wasActive = view.cameraPreview.active;
        ToggleSceneCameraPreview(panel);
        // Only consume the key when it actually toggled the preview, so an
        // older custom binding sharing '.' (for example 复位视角) still works
        // when there is no selected camera to look through.
        if (wasActive || view.cameraPreview.active) {
            return;
        }
    }
    if (view.cameraPreview.active) {
        // A preview is a read-only look through the scene Camera: orbit,
        // pan, zoom and axis shortcuts must not change the hidden editor view
        // or the camera being previewed.
        return;
    }
    const float step = kPi / 12.0f; // 15 degrees per key, like Blender's numpad orbit.
    const Rect body = SceneBodyRect(panel);
    const ViewportCamera camera = BuildViewportCamera(view, body);
    const float panStep = std::max(0.1f, view.distance * 0.08f);
    if (MatchesShortcut(input, ShortcutAction::ScenePerspective, true)) {
        view.perspective = !view.perspective;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewFront, true)) {
        AnimateSceneViewTo(panel, 0.0f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBack, true)) {
        AnimateSceneViewTo(panel, kPi, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewRight, true)) {
        AnimateSceneViewTo(panel, kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewLeft, true)) {
        AnimateSceneViewTo(panel, -kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewTop, true)) {
        AnimateSceneViewTo(panel, 0.0f, kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBottom, true)) {
        AnimateSceneViewTo(panel, 0.0f, -kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitLeft, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.right * panStep;
        } else {
            view.yaw += step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitRight, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.right * panStep;
        } else {
            view.yaw -= step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitUp, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch + step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitDown, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch - step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomIn, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, 1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomOut, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, -1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneResetView, true) ||
        MatchesShortcut(input, ShortcutAction::SceneResetViewHome, true)) {
        view.animating = false;
        view.target = {};
        view.distance = 14.0f;
    }
}

void EditorWorkspace::ToggleSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode) {
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = state.activeObject;
    if (objectId < 0 || state.selected.count(objectId) == 0) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return;
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    if (sceneDragPanelId_ == panel.id) {
        sceneDragPanelId_ = -1;
        sceneDragMode_ = SceneDragMode::None;
    }
    view.animating = false;
    view.cameraPreview = SceneCameraPreviewState{};
    view.cameraPreview.active = true;
    view.cameraPreview.objectId = objectId;
    RefreshSceneCameraPreview(panel);
}

void EditorWorkspace::RefreshSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor) {
        return;
    }
    SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const auto endPreview = [&]() { preview = SceneCameraPreviewState{}; };
    if (panel.scenePath.empty() || !panel.scene.loaded) {
        endPreview();
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = preview.objectId;
    // Edit / UV Material modes own the viewport for mesh editing; switching to
    // them ends the look-through preview. Changing the selection away from the
    // previewed camera (or removing its Camera component) does the same.
    if (state.editMode || state.materialMode || state.activeObject != objectId ||
        state.selected.count(objectId) == 0) {
        endPreview();
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        endPreview();
        return;
    }
    const auto normalize = [](const Vec3& value) {
        const float length = std::sqrt(Dot(value, value));
        return length > 1.0e-8f && std::isfinite(length) ? value * (1.0f / length) : Vec3{};
    };
    const Mat4 world = state.doc.WorldMatrix(objectId);
    const Vec3 rawRight{world.m[0][0], world.m[1][0], world.m[2][0]};
    const Vec3 rawUp{world.m[0][1], world.m[1][1], world.m[2][1]};
    const Vec3 rawBack{world.m[0][2], world.m[1][2], world.m[2][2]};
    // Camera convention: local -Z looks forward, +Y is up. Normalize the
    // Transform columns so object scale only affects the frustum drawing and
    // never stretches the rendered image.
    Vec3 forward = normalize(rawBack * -1.0f);
    if (Dot(forward, forward) < 0.5f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = normalize(rawRight - forward * Dot(rawRight, forward));
    if (Dot(right, right) < 0.5f) {
        right = normalize(Cross(forward, rawUp));
    }
    if (Dot(right, right) < 0.5f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = normalize(Cross(right, forward));
    if (Dot(up, up) < 0.5f) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    const SceneCamera& camera = *object->camera;
    preview.eye = {world.m[0][3], world.m[1][3], world.m[2][3]};
    preview.right = right;
    preview.up = up;
    preview.forward = forward;
    preview.perspective = camera.projection != SceneCameraProjection::Orthographic;
    const float fov =
        std::clamp(finiteOr(camera.fieldOfView, 60.0f), 1.0f, 179.0f);
    preview.tanHalfFov =
        std::max(1.0e-4f, std::tan(fov * 0.5f * kPi / 180.0f));
    preview.orthoSize =
        std::max(finiteOr(camera.orthographicSize, 5.0f), 1.0e-4f);
    preview.nearPlane =
        std::max(finiteOr(camera.nearClipPlane, kSceneNearPlane), 1.0e-4f);
    preview.background = {finiteOr(camera.backgroundColor.x, 0.19215687f),
                          finiteOr(camera.backgroundColor.y, 0.30196078f),
                          finiteOr(camera.backgroundColor.z, 0.47450980f)};
    preview.viewportX = finiteOr(camera.rect.x, 0.0f);
    preview.viewportY = finiteOr(camera.rect.y, 0.0f);
    preview.viewportWidth = finiteOr(camera.rect.width, 1.0f);
    preview.viewportHeight = finiteOr(camera.rect.height, 1.0f);
}

void EditorWorkspace::HandleSceneViewportInput(const UiInput& input) {
    Panel* scenePanel = nullptr;
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::SceneEditor && !hovered->scenePath.empty()) {
            scenePanel = hovered;
        }
    } else if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && !active->scenePath.empty()) {
            scenePanel = active;
        }
    }
    if (scenePanel && !input.keys.empty()) {
        ApplySceneViewKeys(*scenePanel, input);
    }

    if (input.mousePressed) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active) {
            Vec3 dir;
            if (SceneGizmoHit(*panel, mouseX_, mouseY_, dir)) {
                activePanelId_ = panel->id;
                // Clicking the handle that already faces the camera switches
                // to the opposite view, like Blender's orientation gizmo.
                const SceneViewState& view = panel->view;
                const float cp = std::cos(view.pitch);
                const Vec3 viewDir{cp * std::sin(view.yaw), -cp * std::cos(view.yaw),
                                   std::sin(view.pitch)};
                if (Dot(dir, viewDir) > 0.9f) {
                    dir = dir * -1.0f;
                }
                if (std::fabs(dir.x) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.x > 0.0f ? kPi * 0.5f : -kPi * 0.5f,
                                       0.0f);
                } else if (std::fabs(dir.y) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.y > 0.0f ? kPi : 0.0f, 0.0f);
                } else {
                    AnimateSceneViewTo(*panel, 0.0f,
                                       dir.z > 0.0f ? kPi * 0.5f : -kPi * 0.5f);
                }
            }
        }
    }

    if (input.mousePressedMiddle) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            activePanelId_ = panel->id;
            panel->view.animating = false;
            sceneDragPanelId_ = panel->id;
            sceneDragMode_ = input.shift ? SceneDragMode::Pan : SceneDragMode::Orbit;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
        }
    }
    if (sceneDragPanelId_ >= 0) {
        Panel* panel = FindPanel(sceneDragPanelId_);
        if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        } else if (input.mouseDownMiddle) {
            const float dx = mouseX_ - sceneDragLastX_;
            const float dy = mouseY_ - sceneDragLastY_;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
            if (std::fabs(dx) > 0.0001f || std::fabs(dy) > 0.0001f) {
                panel->view.animating = false;
                if (sceneDragMode_ == SceneDragMode::Orbit) {
                    panel->view.yaw -= dx * 0.008f;
                    panel->view.pitch =
                        WrapSceneOrbitPitch(panel->view.pitch + dy * 0.008f);
                } else if (sceneDragMode_ == SceneDragMode::Pan) {
                    const ViewportCamera camera =
                        BuildViewportCamera(panel->view, SceneBodyRect(*panel));
                    const float panScale =
                        panel->view.distance / std::max(camera.focal, 1.0f);
                    panel->view.target = panel->view.target -
                                         camera.right * (dx * panScale) +
                                         camera.up * (dy * panScale);
                }
            }
        } else {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        }
    }

    const bool hasScroll =
        std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f;
    if (hasScroll && sceneDragPanelId_ < 0) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            const double dt = input.time - lastScrollEventTime_;
            lastScrollEventTime_ = input.time;
            // A mouse wheel gives whole vertical lines only (no horizontal
            // component), while a trackpad reports fractional values or a
            // horizontal axis. Windows delivers the two axes of a diagonal
            // touchpad swipe as separate messages, so a trackpad gesture stays
            // active for the following vertical events of the same swipe.
            // Wheel clicks arriving in quick succession keep their own state
            // and therefore never turn into an orbit near the zoom limit.
            const float wheelFraction =
                std::fabs(input.scrollY) - std::floor(std::fabs(input.scrollY));
            const bool trackpadSignal =
                std::fabs(input.scrollX) > 0.0001f || wheelFraction > 0.01f;
            if (trackpadSignal) {
                scrollGestureTrackpad_ = true;
            } else if (dt < 0.0 || dt > 0.08) {
                scrollGestureTrackpad_ = false;
            }
            SceneViewState& view = panel->view;
            view.animating = false;
            // Wheel zoom is anchored to the shaded surface under the pointer.
            // Advancing both the eye and the orbit target toward that point
            // keeps it under the cursor while the view closes in, like
            // Blender's zoom-to-mouse. This also walks a panned orbit pivot
            // back onto the hovered object, so zooming in can never stall with
            // the object merely off-axis while the distance is already tiny.
            const auto zoomTowardPointer = [&](float amount) {
                if (amount <= 0.0f || !view.perspective) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float before = view.distance;
                Vec3 anchor{};
                const bool hasAnchor =
                    PickSceneObject(*panel, mouseX_, mouseY_, &anchor) >= 0;
                if (!hasAnchor || before <= 1.0e-8f) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float cp = std::cos(view.pitch);
                const float sp = std::sin(view.pitch);
                const Vec3 offset{cp * std::sin(view.yaw), -cp * std::cos(view.yaw), sp};
                const Vec3 eyeBefore = view.target + offset * before;
                ZoomSceneViewDistance(view, amount);
                float progress = 1.0f - view.distance / before;
                if (progress < 1.0e-4f) {
                    // Already at the near limit: keep walking the pivot and
                    // eye toward the hovered surface by the nominal step.
                    progress = 1.0f - std::pow(kSceneZoomInStepFactor, amount);
                }
                progress = Clamp01(progress);
                view.target = eyeBefore + (anchor - eyeBefore) * progress - offset * view.distance;
            };
            if (scrollGestureTrackpad_) {
                // Blender trackpad gestures: two-finger drag orbits, Shift
                // + two-finger drag pans and Ctrl + two-finger drag zooms.
                if (input.shift) {
                    const ViewportCamera camera =
                        BuildViewportCamera(view, SceneBodyRect(*panel));
                    const float panScale =
                        view.distance / std::max(camera.focal, 1.0f);
                    const float panPixels = 28.0f;
                    view.target = view.target -
                                  camera.right * (input.scrollX * panPixels * panScale) +
                                  camera.up * (input.scrollY * panPixels * panScale);
                } else if (input.ctrl) {
                    zoomTowardPointer(input.scrollY);
                } else {
                    view.yaw -= input.scrollX * 0.06f;
                    view.pitch = WrapSceneOrbitPitch(view.pitch + input.scrollY * 0.06f);
                }
            } else {
                zoomTowardPointer(input.scrollY);
            }
        }
    }
}
