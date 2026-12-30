// Mesh-edit input dispatch plus shaded object, outline, and overlay drawing.
bool EditorWorkspace::HandleSceneMeshEditInput(const UiInput& input) {
    // The divider between the 3D view and the UV editor belongs to the
    // workspace splitters: let the generic press / drag driver own it instead
    // of starting a viewport marquee or a UV box on either side of its hit area.
    if (activeSceneUvSplitter_.panelId >= 0 || activeSceneActionSplitter_.panelId >= 0) {
        return false;
    }
    if (input.mousePressed && (SceneMaterialUvSplitterAt(mouseX_, mouseY_) >= 0 ||
                               SceneActionSplitterAt(mouseX_, mouseY_) >= 0)) {
        return false;
    }
    if (sceneUvBox_.active && HandleSceneMaterialUvInput(input)) {
        return true;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    // The view-orientation gizmo overlays the viewport in every scene mode.
    // Let its click reach HandleSceneViewportInput before Edit / UV Material
    // mode attempts a mesh or UV selection on the very same press.
    Vec3 gizmoDir{};
    if (input.mousePressed && SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
        return false;
    }
    // Let the generic marquee driver finish a release once a mesh-edit drag
    // has started.
    if (sceneMarquee_.pressed && sceneMarquee_.meshEdit) {
        return false;
    }
    SceneUiState& state = panel->scene;
    if (state.materialMode && HandleSceneMaterialUvInput(input)) {
        return true;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const bool overBody = body.w > 0.0f && body.h > 0.0f && body.contains(mouseX_, mouseY_);
    bool handled = false;

    if (input.mousePressed && overBody) {
        // Mode capsule: 物体模式 | 编辑模式 | UV 材质 | 姿态模式.
        for (int i = 0; i < kSceneViewportModeCount; ++i) {
            const Rect segment =
                SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
            if (segment.w > 0.0f && segment.contains(input.mouseX, input.mouseY)) {
                (void)SetSceneViewportMode(*panel, static_cast<SceneViewportMode>(i));
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ComputeLayout();
                UpdateCursor();
                return true;
            }
        }
        if (state.editMode) {
            for (int i = 0; i < 3; ++i) {
                const Rect tab = SceneEditSelectModeRect(panel->id,
                                                        static_cast<SceneMeshSelectMode>(i));
                if (tab.w > 0.0f && tab.contains(input.mouseX, input.mouseY)) {
                    SetSceneMeshEditSelectionMode(*panel, static_cast<SceneMeshSelectMode>(i));
                    return true;
                }
            }
            const Rect extrudeButton = SceneEditExtrudeButtonRect(panel->id);
            if (extrudeButton.w > 0.0f &&
                extrudeButton.contains(input.mouseX, input.mouseY)) {
                // Left-column tool button: same operation as the E shortcut.
                (void)StartSceneExtrudeModal(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect subdivideButton = SceneEditSubdivideButtonRect(panel->id);
            if (subdivideButton.w > 0.0f &&
                subdivideButton.contains(input.mouseX, input.mouseY)) {
                // Same operator panel as the D shortcut.
                (void)BeginSceneSubdivide(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect knifeButton = SceneEditKnifeButtonRect(panel->id);
            if (knifeButton.w > 0.0f &&
                knifeButton.contains(input.mouseX, input.mouseY)) {
                // Same interactive cut tool as the K shortcut.
                (void)BeginSceneKnife(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect connectButton = SceneEditConnectButtonRect(panel->id);
            if (connectButton.w > 0.0f &&
                connectButton.contains(input.mouseX, input.mouseY)) {
                // Same operator as the J shortcut.
                (void)ConnectSceneMeshVertexPath(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect projectionButton = SceneEditProjectionCutButtonRect(panel->id);
            if (projectionButton.w > 0.0f &&
                projectionButton.contains(input.mouseX, input.mouseY)) {
                (void)ApplySceneProjectionCut(panel->id);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect separateButton = SceneEditSeparateButtonRect(panel->id);
            if (separateButton.w > 0.0f &&
                separateButton.contains(input.mouseX, input.mouseY)) {
                (void)OpenSceneMeshSeparateMenu(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            state.editHover = -1;
            if (TryBeginSceneMeshEditDrag(*panel, input)) {
                return true;
            }
        } else if (state.materialMode) {
            const std::vector<Rect> buttons = SceneMaterialButtonRects(*panel);
            for (size_t i = 0; i < buttons.size(); ++i) {
                if (buttons[i].contains(input.mouseX, input.mouseY)) {
                    (void)AssignSelectedFacesToMaterialRenderer(panel->id,
                                                                static_cast<int>(i));
                    ComputeLayout();
                    UpdateCursor();
                    return true;
                }
            }
            state.editHover = -1;
            if (TryBeginSceneMeshEditDrag(*panel, input)) {
                return true;
            }
        } else if (state.poseMode) {
            state.editHover = -1;
        }
    }

    // Every key below comes from the ShortcutManager, so rebinding an action
    // in 个性设置 takes effect immediately in Edit Mode and Material Mode.
    if (MatchesShortcut(input, ShortcutAction::MeshEditToggle)) {
        if (state.editMode) {
            ExitSceneMeshEditMode(*panel);
        } else if (state.materialMode) {
            ExitSceneMaterialMode(*panel);
        } else if (state.poseMode) {
            ExitScenePoseMode(*panel);
        } else {
            (void)EnterSceneMeshEditMode(*panel);
        }
        handled = true;
    } else if (state.poseMode) {
        // Pose Mode owns R (TryStartSceneTransformModal). G / S have no pose
        // channel in this engine yet and are consumed so they cannot leak to
        // object transforms while posing.
        if (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
            MatchesShortcut(input, ShortcutAction::SceneScale) ||
            MatchesShortcut(input, ShortcutAction::MeshEditExtrude) ||
            MatchesShortcut(input, ShortcutAction::MeshEditSubdivide) ||
            MatchesShortcut(input, ShortcutAction::MeshEditKnife) ||
            MatchesShortcut(input, ShortcutAction::MeshEditConnectVertexPath) ||
            MatchesShortcut(input, ShortcutAction::MeshEditKnifeProject) ||
            MatchesShortcut(input, ShortcutAction::MeshEditSeparate) ||
            MatchesShortcut(input, ShortcutAction::MeshEditDelete) ||
            MatchesShortcut(input, ShortcutAction::MeshEditDeleteAlt)) {
            handled = true;
        }
    } else if (state.materialMode) {
        // Material Mode: 1..9 (main row only) assign the selected faces.
        for (int i = 0; i < 9; ++i) {
            if (MatchesShortcut(input, MaterialAssignAction(i))) {
                (void)AssignSelectedFacesToMaterialRenderer(panel->id, i);
                handled = true;
                break;
            }
        }
        if (!handled) {
            const SceneObject* object = state.doc.FindObject(state.editObjectId);
            const size_t faces =
                object && object->mesh.has_value() ? object->mesh->polygons.size() : 0;
            if (MatchesShortcut(input, ShortcutAction::MeshEditSelectAll, false, true)) {
                state.editSelected.clear();
                for (size_t i = 0; i < faces; ++i) {
                    state.editSelected.insert(static_cast<int>(i));
                }
                state.editHover = -1;
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::MeshEditDeselectAll)) {
                state.editSelected.clear();
                state.editHover = -1;
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::MeshEditInvertSelection)) {
                for (size_t i = 0; i < faces; ++i) {
                    const int index = static_cast<int>(i);
                    if (state.editSelected.count(index) > 0) {
                        state.editSelected.erase(index);
                    } else {
                        state.editSelected.insert(index);
                    }
                }
                state.editHover = -1;
                handled = true;
            } else if (overBody &&
                       (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
                        MatchesShortcut(input, ShortcutAction::SceneRotate) ||
                        MatchesShortcut(input, ShortcutAction::SceneScale) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditExtrude) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditSubdivide) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditKnife) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditConnectVertexPath) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditKnifeProject) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditSeparate) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditDelete) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditDeleteAlt))) {
                // Material Mode never edits geometry or objects; consume these
                // keys as no-ops so they cannot fall through to the outliner.
                handled = true;
            }
        }
    } else if (state.editMode) {
        const SceneObject* object = state.doc.FindObject(state.editObjectId);
        const bool hasMesh = object && object->mesh.has_value();
        const size_t count =
            hasMesh ? EditElementCount(*object->mesh, state.editSelectMode) : 0;
        if (overBody && MatchesShortcut(input, ShortcutAction::MeshEditSeparate)) {
            if (hasMesh) {
                (void)OpenSceneMeshSeparateMenu(*panel);
            }
            handled = true;
        } else if (overBody && (MatchesShortcut(input, ShortcutAction::MeshEditDelete) ||
                         MatchesShortcut(input, ShortcutAction::MeshEditDeleteAlt))) {
            // Edit Mode deletion removes mesh elements, never the active
            // object. Vertices delete directly; Edge / Face selections open
            // Blender's Delete menu (删除 / 融并边 / 融并面). With an empty
            // selection this is still consumed as a no-op so the outliner's
            // object-delete shortcut cannot fire by accident.
            if (!state.editSelected.empty() &&
                state.editSelectMode != SceneMeshSelectMode::Vertex) {
                (void)OpenSceneMeshDeleteMenu(*panel);
            } else {
                (void)DeleteSceneMeshEditSelection(*panel);
            }
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectVertex)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Vertex);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectEdge)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Edge);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectFace)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Face);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectAll, false, true)) {
            state.editSelected.clear();
            for (size_t i = 0; i < count; ++i) {
                state.editSelected.insert(static_cast<int>(i));
            }
            state.editSelectOrder.clear();
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditDeselectAll)) {
            state.editSelected.clear();
            state.editSelectOrder.clear();
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditInvertSelection)) {
            for (size_t i = 0; i < count; ++i) {
                const int index = static_cast<int>(i);
                if (state.editSelected.count(index) > 0) {
                    state.editSelected.erase(index);
                } else {
                    state.editSelected.insert(index);
                }
            }
            state.editSelectOrder.clear();
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
                   MatchesShortcut(input, ShortcutAction::SceneRotate) ||
                   MatchesShortcut(input, ShortcutAction::SceneScale) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditExtrude) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditSubdivide) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditKnife) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditConnectVertexPath) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditKnifeProject) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditSeparate)) {
            // TryStartSceneTransformModal and TryStartSceneExtrudeModal already
            // had the first chance. With nothing selected these are a harmless
            // no-op instead of leaking into the outliner's type-ahead search.
            handled = true;
        }
    } else if (MatchesShortcut(input, ShortcutAction::SceneJoin)) {
        // Object Mode: Ctrl+J merges all selected mesh objects into the
        // active one (Blender-style Join).
        if (JoinSelectedSceneObjects(panel->id)) {
            handled = true;
        }
    }
    if (handled) {
        if (state.materialMode) {
            SyncSceneUvFromMaterialSelection(*panel);
        }
        ComputeLayout();
        UpdateCursor();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Shaded software mesh renderer
// ---------------------------------------------------------------------------

namespace {

struct SceneMeshOutlineSegment {
    Vec3 a{};
    Vec3 b{};
    Color color{};
};

// Reused across frames; DrawSceneMeshObjects fills it and the separate
// DrawSceneMeshOutlines pass emits it after the depth-tested ground grid.
std::vector<SceneMeshOutlineSegment>& SceneMeshOutlineScratch() {
    static thread_local std::vector<SceneMeshOutlineSegment> outlines;
    return outlines;
}

} // namespace

void EditorWorkspace::DrawSceneMeshObjects(DrawList& drawList, const Panel& panel,
                                           SceneViewportDepthView* depthView) const {
    if (depthView != nullptr) {
        *depthView = SceneViewportDepthView{};
    }
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const float solidCell = std::max(1.0f, scale_);
    const int solidWidth = std::max(0, static_cast<int>(std::ceil(body.w / solidCell)));
    const int solidHeight = std::max(0, static_cast<int>(std::ceil(body.h / solidCell)));
    const bool rasterValid = solidWidth > 0 && solidHeight > 0 && solidWidth <= 8192 &&
                             solidHeight <= 8192;
    const size_t solidCells =
        rasterValid ? static_cast<size_t>(solidWidth) * static_cast<size_t>(solidHeight) : 0;
    constexpr uint32_t kNoShadedSurface = 0xFFFFFFFFu;
    using ShadedSurface = MeshShadedSurface;
    // The software rasteriser owns several megabytes of per-pixel buffers.
    // Reusing them across frames keeps their pages mapped and avoids paying
    // allocation / first-touch faults every time the viewport is drawn.
    struct MeshDrawScratch {
        std::vector<float> solidDepth;
        std::vector<Color> solidColors;
        std::vector<uint32_t> solidSurfaces;
        std::vector<uint8_t> solidFrontFaces;
        std::vector<Vec3> solidWorldPositions;
        std::vector<Color> solidAlbedos;
        std::vector<Vec3> solidNormals;
        std::vector<ShadedSurface> shadedSurfaces;
        std::vector<MeshShadowObject> shadowCasters;
        std::unordered_map<int, int> shadowCasterIndexByObject;
        std::vector<float> shadowVisibility;
        std::vector<float> shadowFiltered;
        std::vector<SolidRect> solidRects;
        std::vector<std::vector<SolidRect>> solidRectChunks;
        std::vector<MeshEditSolidTriangle> solidTriangles;
        // Staging mirrors for the Vulkan shadow compute pass. Kept alongside
        // the software buffers so switching between GPU and CPU never
        // reallocates every frame.
        std::vector<GpuShadowSurface> gpuSurfaces;
        std::vector<uint32_t> gpuSurfaceShadowCapable;
        std::vector<GpuShadowLight> gpuLights;
        std::vector<GpuShadowCaster> gpuCasters;
        std::vector<GpuShadowNode> gpuNodes;
        std::vector<int> gpuOrder;
        std::vector<GpuShadowTriangle> gpuTriangles;
    };
    static thread_local MeshDrawScratch scratch;
    std::vector<float>& solidDepth = scratch.solidDepth;
    std::vector<Color>& solidColors = scratch.solidColors;
    std::vector<uint32_t>& solidSurfaces = scratch.solidSurfaces;
    std::vector<uint8_t>& solidFrontFaces = scratch.solidFrontFaces;
    std::vector<Vec3>& solidWorldPositions = scratch.solidWorldPositions;
    std::vector<Color>& solidAlbedos = scratch.solidAlbedos;
    std::vector<Vec3>& solidNormals = scratch.solidNormals;
    // The rasteriser fills (and clears) these buffers row by row so the clear
    // pass runs on all workers and stays cache-warm for the triangles that
    // follow. Only resize here; contents are produced inside the rasteriser.
    solidDepth.resize(solidCells);
    solidColors.resize(solidCells);
    solidFrontFaces.resize(solidCells);
    scratch.solidAlbedos.resize(solidCells);
    std::vector<SceneMeshOutlineSegment>& outlines = SceneMeshOutlineScratch();
    outlines.clear();
    scratch.solidRects.clear();
    scratch.solidTriangles.clear();
    const std::vector<MeshShadeLight> shadeLights = CollectMeshShadeLights(doc);
    std::vector<ShadedSurface>& shadedSurfaces = scratch.shadedSurfaces;
    shadedSurfaces.clear();
    bool anySurfaceNeedsShadows = false;
    bool anyTexturedSurface = false;
    bool anySmoothSurface = false;
    bool anySmoothSurfaceNeedsShadows = false;
    // Occluders for projected shadows: only enabled renderers that opted into
    // casting shadows contribute their world-space triangles.
    std::vector<MeshShadowObject>& shadowCasters = scratch.shadowCasters;
    shadowCasters.clear();
    std::unordered_map<int, int>& shadowCasterIndexByObject = scratch.shadowCasterIndexByObject;
    shadowCasterIndexByObject.clear();
    if (!shadeLights.empty()) {
        for (const SceneObject& object : doc.Objects()) {
            if (!doc.IsObjectEffectivelyVisible(object.id) || !object.mesh.has_value() ||
                object.mesh->polygons.empty() ||
                object.meshRenderers.empty()) {
                continue;
            }
            SceneMesh posedMesh;
            if (!object.bones.empty() &&
                !(state.editMode && state.editObjectId == object.id)) {
                posedMesh = *object.mesh;
                posedMesh.vertices = SceneDeformedMeshVertices(doc, object);
            }
            const bool poseMesh = !object.bones.empty() &&
                                  !(state.editMode && state.editObjectId == object.id);
            const SceneMesh& mesh = poseMesh ? posedMesh : *object.mesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            const std::vector<int> owners = BuildFaceRendererOwners(object);
            MeshShadowObject caster;
            for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
                // Every renderer casts and receives shadows; those old switches
                // were removed with the other per-renderer material fields.
                const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : -1;
                if (owner < 0 || static_cast<size_t>(owner) >= object.meshRenderers.size()) {
                    continue;
                }
                const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
                if (polygon.size() < 3) {
                    continue;
                }
                bool polygonValid = true;
                for (uint32_t corner : polygon) {
                    if (corner >= mesh.vertices.size()) {
                        polygonValid = false;
                        break;
                    }
                }
                if (!polygonValid) {
                    continue;
                }
                const int shadowPolygonIndex = static_cast<int>(caster.polygons.size());
                const int firstVertex = static_cast<int>(caster.polygonVertices.size());
                for (uint32_t corner : polygon) {
                    caster.polygonVertices.push_back(MeshTransformPoint(world, mesh.vertices[corner]));
                }
                MeshShadowPolygon shadowPolygon;
                shadowPolygon.firstVertex = firstVertex;
                shadowPolygon.vertexCount = static_cast<int>(polygon.size());
                shadowPolygon.firstTriangle = static_cast<int>(caster.triangles.size());
                caster.polygons.push_back(shadowPolygon);
                const std::vector<uint32_t> triangles =
                    SceneMeshTriangulatePolygon(mesh.vertices, polygon);
                for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                    const uint32_t ia = triangles[t];
                    const uint32_t ib = triangles[t + 1];
                    const uint32_t ic = triangles[t + 2];
                    if (ia == ib || ib == ic || ia == ic || ia >= mesh.vertices.size() ||
                        ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) {
                        continue;
                    }
                    const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
                    const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
                    const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
                    const Vec3 normal = MeshCross(MeshSub(wb, wa), MeshSub(wc, wa));
                    if (MeshDot(normal, normal) < 1.0e-16f) {
                        continue;
                    }
                    MeshShadowTriangle shadowTriangle;
                    shadowTriangle.a = wa;
                    shadowTriangle.b = wb;
                    shadowTriangle.c = wc;
                    shadowTriangle.edge1 = MeshSub(wb, wa);
                    shadowTriangle.edge2 = MeshSub(wc, wa);
                    shadowTriangle.boundsMin = {std::min({wa.x, wb.x, wc.x}),
                                                std::min({wa.y, wb.y, wc.y}),
                                                std::min({wa.z, wb.z, wc.z})};
                    shadowTriangle.boundsMax = {std::max({wa.x, wb.x, wc.x}),
                                                std::max({wa.y, wb.y, wc.y}),
                                                std::max({wa.z, wb.z, wc.z})};
                    shadowTriangle.polygonIndex = shadowPolygonIndex;
                    caster.triangles.push_back(shadowTriangle);
                    MeshShadowObjectAddPoint(caster, wa);
                    MeshShadowObjectAddPoint(caster, wb);
                    MeshShadowObjectAddPoint(caster, wc);
                }
                caster.polygons[static_cast<size_t>(shadowPolygonIndex)].triangleCount =
                    static_cast<int>(caster.triangles.size()) -
                    caster.polygons[static_cast<size_t>(shadowPolygonIndex)].firstTriangle;
            }
            if (!caster.triangles.empty()) {
                if (MeshIsConvexClosed(mesh) && caster.triangles.size() == 12) {
                    const Vec3 extent = MeshSub(caster.boundsMax, caster.boundsMin);
                    const float epsilon =
                        1.0e-4f * std::max({1.0f, extent.x, extent.y, extent.z});
                    const auto cornerMask = [&](const Vec3& point, int& mask) {
                        mask = 0;
                        const float coordinates[3] = {point.x, point.y, point.z};
                        const float minimums[3] = {caster.boundsMin.x, caster.boundsMin.y,
                                                   caster.boundsMin.z};
                        const float maximums[3] = {caster.boundsMax.x, caster.boundsMax.y,
                                                   caster.boundsMax.z};
                        for (int axis = 0; axis < 3; ++axis) {
                            if (std::fabs(coordinates[axis] - minimums[axis]) <= epsilon) {
                                mask |= 1 << (axis * 2);
                            } else if (std::fabs(coordinates[axis] - maximums[axis]) <= epsilon) {
                                mask |= 2 << (axis * 2);
                            } else {
                                return false;
                            }
                        }
                        return true;
                    };
                    bool cornersUsed[64] = {};
                    bool isBox = true;
                    for (const MeshShadowTriangle& triangle : caster.triangles) {
                        int masks[3] = {};
                        isBox = isBox && cornerMask(triangle.a, masks[0]) &&
                                cornerMask(triangle.b, masks[1]) &&
                                cornerMask(triangle.c, masks[2]);
                        if (!isBox) {
                            break;
                        }
                        for (int mask : masks) {
                            cornersUsed[mask] = true;
                        }
                    }
                    for (int corner = 0; corner < 8 && isBox; ++corner) {
                        const int mask = ((corner & 1) ? 2 : 1) | ((corner & 2) ? 8 : 4) |
                                         ((corner & 4) ? 32 : 16);
                        isBox = cornersUsed[mask];
                    }
                caster.solidBounds = isBox;
                }
                if (!caster.solidBounds && caster.triangles.size() > 1) {
                    caster.bvhNodes.reserve(caster.triangles.size() * 2);
                    caster.bvhOrder.resize(caster.triangles.size());
                    for (size_t i = 0; i < caster.bvhOrder.size(); ++i) {
                        caster.bvhOrder[i] = static_cast<int>(i);
                    }
                    BuildMeshShadowBvh(caster, 0, static_cast<int>(caster.triangles.size()));
                }
                constexpr float kBoundsPadding = 1.0e-4f;
                caster.boundsMin = MeshSub(caster.boundsMin,
                                           {kBoundsPadding, kBoundsPadding, kBoundsPadding});
                caster.boundsMax = MeshAdd(caster.boundsMax,
                                           {kBoundsPadding, kBoundsPadding, kBoundsPadding});
                shadowCasterIndexByObject[object.id] =
                    static_cast<int>(shadowCasters.size());
                shadowCasters.push_back(std::move(caster));
            }
        }
    }
    for (const SceneObject& object : doc.Objects()) {
        if (!doc.IsObjectEffectivelyVisible(object.id) || !object.mesh.has_value()) {
            continue;
        }
        const bool editing = state.editMode && state.editObjectId == object.id;
        const bool material = state.materialMode && state.editObjectId == object.id;
        if (object.mesh->polygons.empty()) {
            // Wire-only meshes (the 圆环 primitive) have no surfaces to shade.
            // Emit their edges to the outline pass so they stay visible in
            // Object Mode; Edit Mode draws its own wire / vertex overlay.
            if (!editing && !material && !object.mesh->wireEdges.empty()) {
                const Mat4 world = doc.WorldMatrix(object.id);
                SceneMesh posedMesh;
                if (!object.bones.empty()) {
                    posedMesh = *object.mesh;
                    posedMesh.vertices = SceneDeformedMeshVertices(doc, object);
                }
                const SceneMesh& mesh = object.bones.empty() ? *object.mesh : posedMesh;
                const bool selected =
                    state.selected.count(object.id) > 0 || state.activeObject == object.id;
                const bool hovered = hoverSceneObjectId_ == object.id;
                const Color color = selected ? WithAlpha(theme_.accent, 240)
                                             : (hovered ? Color{0xF3, 0xF6, 0xFB, 250}
                                                        : Color{0xC9, 0xCF, 0xDA, 230});
                for (const SceneMeshEdge& edge : mesh.wireEdges) {
                    if (edge.a >= mesh.vertices.size() ||
                        edge.b >= mesh.vertices.size()) {
                        continue;
                    }
                    outlines.push_back(
                        {MeshTransformPoint(world, mesh.vertices[edge.a]),
                         MeshTransformPoint(world, mesh.vertices[edge.b]), color});
                }
            }
            continue;
        }
        const bool rendered = SceneObjectHasEnabledMeshRenderer(object);
        if (!editing && !material && !rendered) {
            continue;
        }
        const SceneMeshRenderer defaultRenderer = MakeDefaultSceneMeshRenderer();
        const std::vector<int> owners = BuildFaceRendererOwners(object);
        // Resolve each renderer's material once per object (not per polygon):
        // realtime entries are cached until the material file changes, baked
        // entries until their PNGs change.
        std::vector<SceneMaterialRuntimePtr> rendererMaterials;
        rendererMaterials.reserve(object.meshRenderers.size());
        for (const SceneMeshRenderer& item : object.meshRenderers) {
            rendererMaterials.push_back(
                AcquireSceneMaterialRuntime(projectRoot_, item.materialFile, item.materialMode));
        }
        SceneMesh posedMesh;
        if (!object.bones.empty() && !editing) {
            posedMesh = *object.mesh;
            posedMesh.vertices = SceneDeformedMeshVertices(doc, object);
        }
        const bool poseMesh = !object.bones.empty() && !editing;
        const SceneMesh& mesh = poseMesh ? posedMesh : *object.mesh;
        const Mat4 world = doc.WorldMatrix(object.id);
        const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
        const bool convexClosed = MeshIsConvexClosed(mesh);
        bool cullBackFaces = false;
        if (convexClosed) {
            Vec3 boundsMin{std::numeric_limits<float>::infinity(),
                           std::numeric_limits<float>::infinity(),
                           std::numeric_limits<float>::infinity()};
            Vec3 boundsMax{-std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity()};
            for (const Vec3& vertex : mesh.vertices) {
                const Vec3 point = MeshTransformPoint(world, vertex);
                boundsMin.x = std::min(boundsMin.x, point.x);
                boundsMin.y = std::min(boundsMin.y, point.y);
                boundsMin.z = std::min(boundsMin.z, point.z);
                boundsMax.x = std::max(boundsMax.x, point.x);
                boundsMax.y = std::max(boundsMax.y, point.y);
                boundsMax.z = std::max(boundsMax.z, point.z);
            }
            const bool eyeInsideBounds =
                camera.eye.x >= boundsMin.x && camera.eye.x <= boundsMax.x &&
                camera.eye.y >= boundsMin.y && camera.eye.y <= boundsMax.y &&
                camera.eye.z >= boundsMin.z && camera.eye.z <= boundsMax.z;
            cullBackFaces = !eyeInsideBounds;
        }
        const bool selected = state.selected.count(object.id) > 0 || state.activeObject == object.id;
        const bool hovered = hoverSceneObjectId_ == object.id && !editing && !material;
        // Blender-style Shade Smooth: average every face's (area-weighted
        // Newell) outward normal onto its corners. Shade Auto Smooth uses the
        // same data but splits the corner fans at edges above its angle
        // threshold, so sharp edges keep two separate normals. Edit Mode keeps
        // its flat per-face shading so the wire and orange selection overlays
        // stay crisp.
        const bool smoothEnabled = mesh.smoothShading && !editing;
        const std::vector<std::vector<Vec3>> smoothCornerNormals =
            smoothEnabled ? SceneMeshShadingNormals(mesh, world)
                          : std::vector<std::vector<Vec3>>{};
        std::vector<std::array<uint32_t, 3>> frontTriangles;
        // Shade one polygon as one face. Triangulation is only a rasterisation
        // detail: after editing, a quad can become non-planar, and shading its
        // two ear-clipped triangles with different normals would draw a fake
        // diagonal edge through the middle of the face. Use the n-gon's own
        // (Newell) normal and colour for every triangle instead, so a face
        // stays visibly one face just like Blender's flat-shaded solid mode.
        for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
            const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : -1;
            const SceneMeshRenderer& renderer =
                owner >= 0 && static_cast<size_t>(owner) < object.meshRenderers.size()
                    ? object.meshRenderers[static_cast<size_t>(owner)]
                    : defaultRenderer;
            const SceneMaterialRuntimePtr materialRuntime =
                owner >= 0 && static_cast<size_t>(owner) < rendererMaterials.size()
                    ? rendererMaterials[static_cast<size_t>(owner)]
                    : nullptr;
            const bool materialValid = materialRuntime && materialRuntime->valid &&
                                       materialRuntime->baseColor &&
                                       materialRuntime->baseColor->Valid();
            const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
            if (polygon.size() < 3) {
                continue;
            }
            // Bound renderers take their surface appearance exclusively from
            // the material runtime (realtime GPU evaluation or baked PNG
            // maps). Renderers without a material file (the default for every
            // newly created 形状 object) keep the previous Blender solid-mode
            // look: a neutral white material lit by the scene lights.
            Vec3 base{0.84f, 0.86f, 0.90f};
            if (materialValid) {
                base = {materialRuntime->averageBaseColor[0],
                        materialRuntime->averageBaseColor[1],
                        materialRuntime->averageBaseColor[2]};
            }
            SceneTexturePtr effectiveTexture;
            bool previewGrid = false;
            if (materialValid) {
                effectiveTexture = materialRuntime->baseColor;
            } else if (material || !TrimSceneMaterialFile(renderer.materialFile).empty()) {
                // Material Mode previews an unusable material binding with
                // the built-in UV grid. A renderer that is bound to a
                // material file keeps that same textured preview in Object
                // and Edit Mode (for example a missing/unreadable .imaterial,
                // an invalid graph, a failed GPU evaluation or a Baked
                // renderer that has not been baked yet) instead of turning
                // into an untextured flat surface after changing modes.
                // Renderers with an intentionally empty material file remain
                // on the neutral studio fallback shading.
                effectiveTexture = MakeBuiltinSceneTexture("uv_grid");
                previewGrid = true;
            }
            const bool textured = effectiveTexture != nullptr;
            (void)previewGrid;
            const Vec3 albedoTint{1.0f, 1.0f, 1.0f};
            const float materialMetallic =
                materialValid ? materialRuntime->averageMetallic : 0.0f;
            const float materialSmoothness =
                materialValid ? materialRuntime->smoothness : 0.5f;
            const Vec3 materialEmission =
                materialValid ? Vec3{materialRuntime->emissionAverage[0],
                                     materialRuntime->emissionAverage[1],
                                     materialRuntime->emissionAverage[2]}
                              : Vec3{};
            if (editing) {
                if (!materialValid) {
                    // Unmaterialed geometry keeps a neutral Edit Mode base so
                    // the wire and orange selection overlays stay readable.
                    // Materialed geometry keeps its real colour and texture.
                    base = {base.x * 0.72f + 0.16f, base.y * 0.72f + 0.16f,
                            base.z * 0.72f + 0.16f};
                }
            } else if (selected) {
                base = {base.x * 0.90f + 0.055f, base.y * 0.90f + 0.055f,
                        base.z * 0.90f + 0.055f};
            } else if (hovered) {
                base = {base.x * 0.97f + 0.035f, base.y * 0.97f + 0.035f,
                        base.z * 0.97f + 0.035f};
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            Vec3 rawFaceNormal{};
            Vec3 centroid{};
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const Vec3 a = MeshTransformPoint(world, mesh.vertices[polygon[corner]]);
                const Vec3 b =
                    MeshTransformPoint(world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                rawFaceNormal.x += (a.y - b.y) * (a.z + b.z);
                rawFaceNormal.y += (a.z - b.z) * (a.x + b.x);
                rawFaceNormal.z += (a.x - b.x) * (a.y + b.y);
                centroid = MeshAdd(centroid, a);
            }
            if (MeshDot(rawFaceNormal, rawFaceNormal) < 1.0e-16f) {
                continue;
            }
            const Vec3 outwardNormal = MeshNormalize(MeshScale(rawFaceNormal, determinantSign));
            centroid = MeshScale(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 view = camera.perspective
                                  ? MeshNormalize(MeshSub(camera.eye, centroid))
                                  : MeshScale(camera.forward, -1.0f);
            // Surfaces are two-sided. The back of an open mesh (the inside of
            // a cube with a removed face) is shaded with its normal flipped
            // toward the viewer instead of being dropped by back-face culling;
            // front-to-back ordering still lets nearer faces cover it.
            const bool frontFacing = MeshDot(outwardNormal, view) > 0.0001f;
            if (cullBackFaces && !frontFacing) {
                continue;
            }
            const Vec3 shadingNormal = frontFacing ? outwardNormal : MeshScale(outwardNormal, -1.0f);
            MeshFaceShade faceShade;
            Color faceColor{};
            if (!smoothEnabled) {
                faceShade = BuildMeshFaceShade(centroid, shadingNormal, view,
                                               textured ? albedoTint : base, materialMetallic,
                                               materialSmoothness, shadeLights);
                faceColor = textured ? Color{} : faceShade.Evaluate(nullptr);
            }
            Color tintColor{0x6F, 0xAE, 0xFF, 255};
            float tintAmount = 0.0f;
            if (!editing && !material && selected) {
                tintAmount = 0.055f;
                if (!smoothEnabled) {
                    faceColor = Mix(faceColor, tintColor, tintAmount);
                }
            }
            uint32_t surfaceIndex = kNoShadedSurface;
            Vec3 textureLightMul{1.0f, 1.0f, 1.0f};
            Vec3 textureLightAdd{};
            if (rasterValid) {
                ShadedSurface surface;
                surface.tintColor = tintColor;
                surface.tintAmount = tintAmount;
                surface.textured = textured;
                surface.texture = effectiveTexture;
                surface.emissive = materialEmission;
                surface.smooth = smoothEnabled;
                if (smoothEnabled) {
                    surface.shade = BuildMeshSmoothSurfaceShade(
                        textured ? albedoTint : base, materialMetallic, materialSmoothness,
                        shadeLights);
                    // Outward polygon normal doubles as the fallback if a
                    // vertex has no usable averaged normal.
                    surface.shade.normal = outwardNormal;
                    surface.shade.viewDirection = view;
                    anySmoothSurface = true;
                } else {
                    surface.shade = std::move(faceShade);
                }
                anyTexturedSurface = anyTexturedSurface || textured;
                if (convexClosed) {
                    const auto found = shadowCasterIndexByObject.find(object.id);
                    if (found != shadowCasterIndexByObject.end()) {
                        surface.skipCasterIndex = found->second;
                    }
                }
                if (!shadowCasters.empty()) {
                    for (const MeshFaceShadeLight& entry : surface.shade.lights) {
                        if (entry.shadowCapable) {
                            surface.needsShadows = true;
                            anySurfaceNeedsShadows = true;
                            if (smoothEnabled) {
                                anySmoothSurfaceNeedsShadows = true;
                            }
                            break;
                        }
                    }
                }
                if (textured && !smoothEnabled) {
                    surface.shade.TexturedAffine(surface.textureMul, surface.textureAdd);
                    // Fold the object-selection tint into the affine response
                    // so the parallel raster pass writes the final colour.
                    const float keep = 1.0f - tintAmount;
                    textureLightMul = {surface.textureMul.x * keep,
                                       surface.textureMul.y * keep,
                                       surface.textureMul.z * keep};
                    textureLightAdd = {
                        surface.textureAdd.x * keep +
                            (static_cast<float>(tintColor.r) / 255.0f) * tintAmount,
                        surface.textureAdd.y * keep +
                            (static_cast<float>(tintColor.g) / 255.0f) * tintAmount,
                        surface.textureAdd.z * keep +
                            (static_cast<float>(tintColor.b) / 255.0f) * tintAmount};
                    // Emission is self-lit: it bypasses scene light and shadows.
                    textureLightAdd.x += surface.emissive.x;
                    textureLightAdd.y += surface.emissive.y;
                    textureLightAdd.z += surface.emissive.z;
                }
                surfaceIndex = static_cast<uint32_t>(shadedSurfaces.size());
                shadedSurfaces.push_back(std::move(surface));
            }
            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            const std::vector<Vec2> fallbackUVs =
                (polygonIndex < mesh.polygonUVs.size() &&
                 mesh.polygonUVs[polygonIndex].size() == polygon.size())
                    ? std::vector<Vec2>{}
                    : SceneMeshDefaultFaceUVs(mesh.vertices, polygon);
            const std::vector<Vec2>& polygonUVs =
                fallbackUVs.empty() ? mesh.polygonUVs[polygonIndex] : fallbackUVs;
            const auto smoothCornerNormal = [&](uint32_t vertex) {
                if (polygonIndex < smoothCornerNormals.size()) {
                    const std::vector<Vec3>& normals = smoothCornerNormals[polygonIndex];
                    for (size_t corner = 0;
                         corner < polygon.size() && corner < normals.size(); ++corner) {
                        const Vec3& normal = normals[corner];
                        if (polygon[corner] == vertex &&
                            MeshDot(normal, normal) > 0.5f) {
                            return normal;
                        }
                    }
                }
                return outwardNormal;
            };
            const auto transformedUV = [&](uint32_t vertex) {
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    if (polygon[corner] == vertex) {
                        const Vec2 uv = corner < polygonUVs.size() ? polygonUVs[corner]
                                                                   : Vec2{};
                        return uv;
                    }
                }
                return Vec2{};
            };
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const uint32_t ia = triangles[t];
                const uint32_t ib = triangles[t + 1];
                const uint32_t ic = triangles[t + 2];
                if (ia == ib || ib == ic || ia == ic) {
                    continue;
                }
                const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
                const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
                const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
                const Vec3 rawTriangleNormal = MeshCross(MeshSub(wb, wa), MeshSub(wc, wa));
                if (MeshDot(rawTriangleNormal, rawTriangleNormal) < 1.0e-16f) {
                    continue;
                }
                const Vec2 uva = textured ? transformedUV(ia) : Vec2{};
                const Vec2 uvb = textured ? transformedUV(ib) : Vec2{};
                const Vec2 uvc = textured ? transformedUV(ic) : Vec2{};
                // Averaged outward normals of the three corners. A corner
                // without a usable smooth normal falls back to the polygon's
                // own outward normal so it can never produce NaNs.
                Vec3 normalA = outwardNormal;
                Vec3 normalB = outwardNormal;
                Vec3 normalC = outwardNormal;
                if (smoothEnabled) {
                    normalA = smoothCornerNormal(ia);
                    normalB = smoothCornerNormal(ib);
                    normalC = smoothCornerNormal(ic);
                }
                // Keep the part of a triangle in front of the near plane. A
                // first-person camera inside a mesh has every surrounding wall
                // crossing this plane; dropping the whole triangle would leave
                // only the few faces whose corners all stay in front.
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(
                    camera, wa, wb, wc, clipped, textured ? &uva : nullptr,
                    textured ? &uvb : nullptr, textured ? &uvc : nullptr,
                    smoothEnabled ? &normalA : nullptr,
                    smoothEnabled ? &normalB : nullptr,
                    smoothEnabled ? &normalC : nullptr);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& ca = clipped[0];
                    const SceneClippedVertex& cb = clipped[k];
                    const SceneClippedVertex& cc = clipped[k + 1];
                    if (rasterValid) {
                        MeshEditSolidTriangle prepared;
                        if (MeshEditPrepareSolidTriangle(
                                prepared, solidWidth, solidHeight, solidCell, body,
                                MeshProjectCamera(camera, ca.camera),
                                MeshProjectCamera(camera, cb.camera),
                                MeshProjectCamera(camera, cc.camera), ca.camera.z, cb.camera.z,
                                cc.camera.z, camera.perspective, faceColor, ca.world, cb.world,
                                cc.world, surfaceIndex, frontFacing, ca.uv, cb.uv, cc.uv,
                                textured ? effectiveTexture.get() : nullptr, albedoTint,
                                true, textureLightMul, textureLightAdd,
                                smoothEnabled ? ca.normal : normalA,
                                smoothEnabled ? cb.normal : normalB,
                                smoothEnabled ? cc.normal : normalC, smoothEnabled)) {
                            scratch.solidTriangles.push_back(prepared);
                        }
                    }
                }
                if (frontFacing) {
                    frontTriangles.push_back({ia, ib, ic});
                }
            }
        }
        if (!editing && !material && selected && !frontTriangles.empty() &&
            !panel.view.cameraPreview.active) {
            std::map<std::pair<uint32_t, uint32_t>, int> edgeUse;
            for (const auto& triangle : frontTriangles) {
                const uint32_t v[3] = {triangle[0], triangle[1], triangle[2]};
                for (int e = 0; e < 3; ++e) {
                    const uint32_t a = std::min(v[e], v[(e + 1) % 3]);
                    const uint32_t b = std::max(v[e], v[(e + 1) % 3]);
                    ++edgeUse[{a, b}];
                }
            }
            const Color outlineColor = WithAlpha(theme_.accent, 240);
            for (const auto& entry : edgeUse) {
                if (entry.second == 1) {
                    outlines.push_back(
                        {MeshTransformPoint(world, mesh.vertices[entry.first.first]),
                         MeshTransformPoint(world, mesh.vertices[entry.first.second]), outlineColor});
                }
            }
        }
    }
    MeshSmoothRasterContext smoothRasterContext;
    const MeshSmoothRasterContext* smoothRaster = nullptr;
    Vec3* solidNormalsData = nullptr;
    if (rasterValid && anySmoothSurface) {
        solidNormals.resize(solidCells);
        smoothRasterContext.surfaces = &shadedSurfaces;
        smoothRasterContext.lights = &shadeLights;
        smoothRasterContext.eye = camera.eye;
        smoothRasterContext.orthoViewDirection = MeshScale(camera.forward, -1.0f);
        smoothRasterContext.perspective = camera.perspective;
        smoothRaster = &smoothRasterContext;
        solidNormalsData = solidNormals.data();
    }
    if (rasterValid) {
        MeshEditRasterizeSolidTriangles(solidDepth, solidColors, solidSurfaces, solidFrontFaces,
                                        solidWorldPositions, scratch.solidAlbedos, solidNormalsData,
                                        solidWidth, solidHeight,
                                        scratch.solidTriangles, anySurfaceNeedsShadows,
                                        solidCells >= 180000u, smoothRaster);
    }
    if (depthView != nullptr && rasterValid) {
        // The grid is drawn right after this function while the thread-local
        // scratch depth buffer is still untouched by the next frame.
        depthView->depth = solidDepth.data();
        depthView->width = solidWidth;
        depthView->height = solidHeight;
        depthView->cell = solidCell;
        depthView->body = body;
    }
    // Textured pixels were sampled and lit in the same parallel raster pass:
    // the raw tinted albedo is kept in solidAlbedos for shadow recomputation,
    // while solidColors already holds the final lit colour.
    // Projected shadows: each visible pixel of a shadow-receiving face tests
    // visibility towards every contributing light. Only the direct light of a
    // blocked light is removed; ambient, rim and the indirect fill stay.
    if (rasterValid && anySurfaceNeedsShadows && !shadowCasters.empty() &&
        !shadeLights.empty()) {
        const size_t lightCount = shadeLights.size();
        std::vector<MeshDirectionalSoftTester> directionalTesters(lightCount);
        for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
            directionalTesters[lightIndex] =
                BuildMeshDirectionalSoftTester(shadeLights[lightIndex], shadowCasters);
        }
        std::vector<float>& shadowVisibility = scratch.shadowVisibility;
        shadowVisibility.resize(solidCells * lightCount);
        std::vector<float>& shadowFiltered = scratch.shadowFiltered;
        shadowFiltered.resize(solidCells * lightCount);
        // Raw visibility samples are independent for every (cell, light).
        // When the adaptive scheduler picks Vulkan compute, upload the coarse
        // pixel grid, BVH and lights and trace those rays in parallel on the
        // GPU.
        // The CPU still filters soft visibility and applies the final shading,
        // keeping colour quantisation and run-length emission bit-for-bit on
        // the existing code path. Any GPU failure returns false and the full
        // software ray pass below runs unchanged.
        ShadowGpuScheduler& scheduler = SceneShadowGpuScheduler();
        if (!scheduler.configured) {
            scheduler.configured = true;
            const char* force = std::getenv("INTRO_GPU_SHADOWS_ALWAYS");
            scheduler.alwaysGpu = force != nullptr && force[0] != '\0' &&
                                  std::strcmp(force, "0") != 0;
        }
        const auto rawStageStart = std::chrono::steady_clock::now();
        const bool cooldownActive =
            !scheduler.alwaysGpu && rawStageStart < scheduler.cooldownUntil;
        bool probeCpuFrame = false;
        if (!scheduler.alwaysGpu && scheduler.preferGpu && !cooldownActive) {
            if (++scheduler.gpuFramesSinceProbe >= 120) {
                // Periodically re-measure the CPU path so leaving a heavy
                // scene also releases the GPU instead of keeping a stale
                // heavy-workload decision.
                probeCpuFrame = true;
                scheduler.gpuFramesSinceProbe = 0;
            }
        }
        // The compute shader reads one normal per polygon surface. Smooth
        // surfaces need a per-pixel normal for the normal bias, so frames
        // containing them use the software ray pass below.
        const bool useGpu = !anySmoothSurfaceNeedsShadows &&
                            (scheduler.alwaysGpu ||
                             (scheduler.preferGpu && !cooldownActive && !probeCpuFrame));
        bool gpuRawVisibilityReady = false;
        if (useGpu) {
            std::vector<GpuShadowSurface>& gpuSurfaces = scratch.gpuSurfaces;
            gpuSurfaces.assign(shadedSurfaces.size(), GpuShadowSurface{});
            std::vector<uint32_t>& gpuShadowCapable = scratch.gpuSurfaceShadowCapable;
            gpuShadowCapable.assign(shadedSurfaces.size() * lightCount, 0u);
            for (size_t surfaceIndex = 0; surfaceIndex < shadedSurfaces.size();
                 ++surfaceIndex) {
                const ShadedSurface& surface = shadedSurfaces[surfaceIndex];
                GpuShadowSurface& gpuSurface = gpuSurfaces[surfaceIndex];
                gpuSurface.normal = surface.shade.normal;
                gpuSurface.skipCaster = static_cast<float>(surface.skipCasterIndex);
                gpuSurface.needsShadows = surface.needsShadows ? 1 : 0;
                if (!surface.needsShadows) {
                    continue;
                }
                for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                    const bool capable =
                        lightIndex < surface.shade.lights.size() &&
                        surface.shade.lights[lightIndex].shadowCapable;
                    gpuShadowCapable[surfaceIndex * lightCount + lightIndex] =
                        capable ? 1u : 0u;
                }
            }

            std::vector<GpuShadowLight>& gpuLights = scratch.gpuLights;
            gpuLights.resize(lightCount);
            for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                const MeshShadeLight& source = shadeLights[lightIndex];
                GpuShadowLight& target = gpuLights[lightIndex];
                target = GpuShadowLight{};
                target.position = source.position;
                target.type = static_cast<float>(static_cast<int>(source.light.type));
                target.forward = source.forward;
                target.shadowType =
                    static_cast<float>(static_cast<int>(source.light.shadowType));
                target.shadowStrength = source.light.shadowStrength;
                target.shadowBias = source.light.shadowBias;
                target.shadowNormalBias = source.light.shadowNormalBias;
                target.shadowNearPlane = source.light.shadowNearPlane;
                target.intensity = source.light.intensity;
            }

            std::vector<GpuShadowTriangle>& gpuTriangles = scratch.gpuTriangles;
            std::vector<GpuShadowNode>& gpuNodes = scratch.gpuNodes;
            std::vector<int>& gpuOrder = scratch.gpuOrder;
            std::vector<GpuShadowCaster>& gpuCasters = scratch.gpuCasters;
            gpuTriangles.clear();
            gpuNodes.clear();
            gpuOrder.clear();
            gpuCasters.clear();
            gpuCasters.reserve(shadowCasters.size());
            for (const MeshShadowObject& caster : shadowCasters) {
                GpuShadowCaster& gpuCaster = gpuCasters.emplace_back();
                gpuCaster = GpuShadowCaster{};
                gpuCaster.boundsMin = caster.boundsMin;
                gpuCaster.boundsMax = caster.boundsMax;
                gpuCaster.solidBounds = caster.solidBounds ? 1 : 0;

                gpuCaster.firstTriangle = static_cast<int>(gpuTriangles.size());
                gpuCaster.triangleCount = static_cast<int>(caster.triangles.size());
                for (const MeshShadowTriangle& triangle : caster.triangles) {
                    GpuShadowTriangle gpuTriangle;
                    gpuTriangle.a = triangle.a;
                    gpuTriangle.edge1 = triangle.edge1;
                    gpuTriangle.edge2 = triangle.edge2;
                    gpuTriangles.push_back(gpuTriangle);
                }
                gpuCaster.firstOrder = static_cast<int>(gpuOrder.size());
                gpuCaster.orderCount = static_cast<int>(caster.bvhOrder.size());
                for (int triangleIndex : caster.bvhOrder) {
                    gpuOrder.push_back(gpuCaster.firstTriangle + triangleIndex);
                }
                gpuCaster.firstNode = static_cast<int>(gpuNodes.size());
                gpuCaster.nodeCount = static_cast<int>(caster.bvhNodes.size());
                for (const MeshShadowBvhNode& node : caster.bvhNodes) {
                    GpuShadowNode gpuNode;
                    gpuNode.boundsMin = node.boundsMin;
                    gpuNode.boundsMax = node.boundsMax;
                    gpuNode.left =
                        node.left >= 0 ? gpuCaster.firstNode + node.left : -1;
                    gpuNode.right =
                        node.right >= 0 ? gpuCaster.firstNode + node.right : -1;
                    gpuNode.first = node.first;
                    gpuNode.count = node.count;
                    gpuNodes.push_back(gpuNode);
                }
            }

            GpuShadowFrame gpuFrame;
            gpuFrame.width = solidWidth;
            gpuFrame.height = solidHeight;
            gpuFrame.lightCount = static_cast<int>(lightCount);
            gpuFrame.worldPositions = solidWorldPositions.data();
            gpuFrame.pixelSurfaces = solidSurfaces.data();
            gpuFrame.surfaces = gpuSurfaces.data();
            gpuFrame.surfaceCount = static_cast<int>(gpuSurfaces.size());
            gpuFrame.surfaceShadowCapable = gpuShadowCapable.data();
            gpuFrame.lights = gpuLights.data();
            gpuFrame.casters = gpuCasters.data();
            gpuFrame.casterCount = static_cast<int>(gpuCasters.size());
            gpuFrame.nodes = gpuNodes.data();
            gpuFrame.nodeCount = static_cast<int>(gpuNodes.size());
            gpuFrame.bvhOrder = gpuOrder.data();
            gpuFrame.orderCount = static_cast<int>(gpuOrder.size());
            gpuFrame.triangles = gpuTriangles.data();
            gpuFrame.triangleCount = static_cast<int>(gpuTriangles.size());
            gpuRawVisibilityReady = ComputeGpuShadowVisibility(
                gpuFrame, shadowVisibility.data(), shadowVisibility.size());
        }
        // Shadow rays are independent per pixel. Split scanlines dynamically
        // across worker threads so large receivers with soft shadows do not
        // stall the frame on one CPU core. Each row writes only its own pixels.
        std::atomic<int> nextRow{0};
        const auto rawShadowFactor = [&](size_t index, int ix, int iy,
                                         const ShadedSurface& surface,
                                         size_t lightIndex) -> float {
            const SceneLight& light = shadeLights[lightIndex].light;
            Vec3 shadowNormal = surface.shade.normal;
            if (surface.smooth) {
                shadowNormal = index < solidNormals.size()
                                   ? solidNormals[index]
                                   : MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                if (MeshDot(shadowNormal, shadowNormal) < 0.5f) {
                    shadowNormal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                }
            }
            const float geometric = MeshLightVisibility(
                shadeLights[lightIndex], shadowCasters, solidWorldPositions[index],
                shadowNormal, surface.skipCasterIndex,
                MeshShadowSampleRotation(ix, iy, lightIndex),
                &directionalTesters[lightIndex]);
            const float strength = std::clamp(light.shadowStrength, 0.0f, 1.0f);
            return 1.0f - (1.0f - geometric) * strength;
        };
        bool anySoftShadowLight = false;
        for (const MeshShadeLight& item : shadeLights) {
            if (item.light.shadowType == SceneShadowType::SoftShadows) {
                anySoftShadowLight = true;
                break;
            }
        }
        const auto shadowRayWorker = [&]() {
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                for (int ix = 0; ix < solidWidth; ++ix) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable) {
                            continue;
                        }
                        if (shadeLights[lightIndex].light.shadowType ==
                                SceneShadowType::SoftShadows &&
                            ((ix | iy) & 1) != 0) {
                            // Soft visibility is low-frequency: trace the
                            // stochastic rays on every second row and column,
                            // then filter and reconstruct the missing samples.
                            continue;
                        }
                        shadowVisibility[index * lightCount + lightIndex] =
                            rawShadowFactor(index, ix, iy, surface, lightIndex);
                    }
                }
            }
        };
        // Soft shadows are filtered on the coarse grid before reconstruction.
        // A 5x5 binomial kernel over coarse samples spans 9x9 screen pixels,
        // averages out the stochastic noise and keeps the penumbra smooth.
        // Neighbours on another face are ignored so shadows never bleed across
        // geometry edges.
        static constexpr int kCoarseFilterRadius = 2;
        static constexpr int kCoarseFilterWeights[5] = {1, 4, 6, 4, 1};
        const auto shadowCoarseWorker = [&]() {
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                if ((iy & 1) != 0) {
                    continue;
                }
                for (int ix = 0; ix < solidWidth; ix += 2) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable ||
                            shadeLights[lightIndex].light.shadowType !=
                                SceneShadowType::SoftShadows) {
                            continue;
                        }
                        float weightedSum = 0.0f;
                        float weightTotal = 0.0f;
                        for (int dy = -kCoarseFilterRadius; dy <= kCoarseFilterRadius; ++dy) {
                            const int ny = iy + dy * 2;
                            if (ny < 0 || ny >= solidHeight) {
                                continue;
                            }
                            const int wy = kCoarseFilterWeights[dy + kCoarseFilterRadius];
                            for (int dx = -kCoarseFilterRadius; dx <= kCoarseFilterRadius; ++dx) {
                                const int nx = ix + dx * 2;
                                if (nx < 0 || nx >= solidWidth) {
                                    continue;
                                }
                                const size_t neighborIndex =
                                    static_cast<size_t>(ny) * static_cast<size_t>(solidWidth) +
                                    static_cast<size_t>(nx);
                                if (solidSurfaces[neighborIndex] != surfaceId) {
                                    continue;
                                }
                                const float weight = static_cast<float>(
                                    wy * kCoarseFilterWeights[dx + kCoarseFilterRadius]);
                                weightedSum +=
                                    weight * shadowVisibility[neighborIndex * lightCount + lightIndex];
                                weightTotal += weight;
                            }
                        }
                        shadowFiltered[index * lightCount + lightIndex] =
                            weightTotal > 0.0f
                                ? weightedSum / weightTotal
                                : shadowVisibility[index * lightCount + lightIndex];
                    }
                }
            }
        };
        // Resolve hard shadows directly and reconstruct soft visibility by
        // bilinear interpolation of the filtered coarse field. Pixels on a
        // face silhouette fall back to a full-resolution sample so one face's
        // shadow never leaks onto another.
        const auto shadowShadeWorker = [&]() {
            std::vector<float> visibility(lightCount, 1.0f);
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                for (int ix = 0; ix < solidWidth; ++ix) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    std::fill(visibility.begin(), visibility.end(), 1.0f);
                    bool darkened = false;
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable) {
                            continue;
                        }
                        if (shadeLights[lightIndex].light.shadowType !=
                            SceneShadowType::SoftShadows) {
                            // Hard shadows are already exact (one ray, 0 or 1);
                            // keep their crisp edge and full strength precision.
                            const float factor =
                                shadowVisibility[index * lightCount + lightIndex];
                            visibility[lightIndex] = factor;
                            if (factor < 0.9999f) {
                                darkened = true;
                            }
                            continue;
                        }
                        float resolved = 0.0f;
                        if (((ix | iy) & 1) == 0) {
                            resolved = shadowFiltered[index * lightCount + lightIndex];
                        } else {
                            const int x0 = ix & ~1;
                            const int y0 = iy & ~1;
                            const int x1 = (ix & 1) != 0 ? x0 + 2 : x0;
                            const int y1 = (iy & 1) != 0 ? y0 + 2 : y0;
                            const size_t row0 =
                                static_cast<size_t>(y0) * static_cast<size_t>(solidWidth);
                            bool sameFace = x1 < solidWidth && y1 < solidHeight &&
                                            solidSurfaces[row0 + static_cast<size_t>(x0)] ==
                                                surfaceId &&
                                            solidSurfaces[row0 + static_cast<size_t>(x1)] ==
                                                surfaceId;
                            const size_t row1 =
                                sameFace ? static_cast<size_t>(y1) *
                                               static_cast<size_t>(solidWidth)
                                         : 0;
                            sameFace = sameFace &&
                                       solidSurfaces[row1 + static_cast<size_t>(x0)] == surfaceId &&
                                       solidSurfaces[row1 + static_cast<size_t>(x1)] == surfaceId;
                            if (!sameFace) {
                                resolved = rawShadowFactor(index, ix, iy, surface, lightIndex);
                            } else {
                                const float v00 =
                                    shadowFiltered[(row0 + static_cast<size_t>(x0)) * lightCount +
                                                   lightIndex];
                                const float v10 =
                                    shadowFiltered[(row0 + static_cast<size_t>(x1)) * lightCount +
                                                   lightIndex];
                                const float v01 =
                                    shadowFiltered[(row1 + static_cast<size_t>(x0)) * lightCount +
                                                   lightIndex];
                                const float v11 =
                                    shadowFiltered[(row1 + static_cast<size_t>(x1)) * lightCount +
                                                   lightIndex];
                                if (x1 == x0) {
                                    resolved = 0.5f * (v00 + v01);
                                } else if (y1 == y0) {
                                    resolved = 0.5f * (v00 + v10);
                                } else {
                                    resolved = 0.25f * (v00 + v10 + v01 + v11);
                                }
                            }
                        }
                        const float quantized =
                            std::clamp(std::round(resolved * kShadowVisibilityLevels) /
                                           kShadowVisibilityLevels,
                                       0.0f, 1.0f);
                        visibility[lightIndex] = quantized;
                        if (quantized < 0.9999f) {
                            darkened = true;
                        }
                    }
                    if (!darkened) {
                        continue;
                    }
                    if (surface.smooth) {
                        // Shade Smooth surfaces must re-evaluate their
                        // per-pixel lighting response with the shadow
                        // visibility, using the same interpolated normal that
                        // the raster pass stored for this pixel.
                        Vec3 normal = index < solidNormals.size()
                                          ? solidNormals[index]
                                          : MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                        if (MeshDot(normal, normal) < 0.5f) {
                            normal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                        }
                        const Vec3 worldPosition = solidWorldPositions[index];
                        const Vec3 viewDirection =
                            camera.perspective
                                ? MeshNormalize(MeshSub(camera.eye, worldPosition))
                                : MeshScale(camera.forward, -1.0f);
                        Vec3 albedo = surface.shade.base;
                        if (surface.textured) {
                            const Color& texel = solidAlbedos[index];
                            albedo = {static_cast<float>(texel.r) / 255.0f,
                                      static_cast<float>(texel.g) / 255.0f,
                                      static_cast<float>(texel.b) / 255.0f};
                        }
                        solidColors[index] = EvaluateMeshSmoothSurfacePixel(
                            surface, worldPosition, normal, viewDirection, albedo,
                            visibility.data(), shadeLights);
                        continue;
                    }
                    Color color;
                    if (surface.textured) {
                        const Color& albedo = solidAlbedos[index];
                        const Vec3 base{static_cast<float>(albedo.r) / 255.0f,
                                        static_cast<float>(albedo.g) / 255.0f,
                                        static_cast<float>(albedo.b) / 255.0f};
                        color = surface.shade.EvaluateBase(base, visibility.data());
                        // Re-apply self-illumination that the affine raster pass
                        // added, independent of shadow visibility.
                        color.r = MeshChannel(static_cast<float>(color.r) / 255.0f +
                                              surface.emissive.x);
                        color.g = MeshChannel(static_cast<float>(color.g) / 255.0f +
                                              surface.emissive.y);
                        color.b = MeshChannel(static_cast<float>(color.b) / 255.0f +
                                              surface.emissive.z);
                    } else {
                        color = surface.shade.Evaluate(visibility.data());
                        color.r = MeshChannel(static_cast<float>(color.r) / 255.0f +
                                              surface.emissive.x);
                        color.g = MeshChannel(static_cast<float>(color.g) / 255.0f +
                                              surface.emissive.y);
                        color.b = MeshChannel(static_cast<float>(color.b) / 255.0f +
                                              surface.emissive.z);
                    }
                    if (surface.tintAmount > 0.0f) {
                        color = Mix(color, surface.tintColor, surface.tintAmount);
                    }
                    solidColors[index] = color;
                }
            }
        };
        if (!gpuRawVisibilityReady) {
            // CPU fallback: hard and soft ray samples are traced here.
            if (solidCells < 180000u) {
                shadowRayWorker();
            } else {
                GlobalSceneWorkerPool().Run(shadowRayWorker);
            }
        }
        {
            const auto rawStageEnd = std::chrono::steady_clock::now();
            const double rawStageMs =
                std::chrono::duration<double, std::milli>(rawStageEnd - rawStageStart).count();
            const auto backoff = [](int rejectedTrials) {
                const int shift = std::clamp(rejectedTrials, 0, 3);
                return std::chrono::seconds(10 * (1 << shift));
            };
            if (useGpu && gpuRawVisibilityReady) {
                scheduler.lastGpuRawMs = rawStageMs;
                scheduler.heavyCpuFrames = 0;
                if (!scheduler.alwaysGpu) {
                    const bool slower =
                        scheduler.lastCpuRawMs > 0.0 &&
                        rawStageMs > scheduler.lastCpuRawMs * 1.15 + 0.5;
                    scheduler.slowGpuFrames = slower ? scheduler.slowGpuFrames + 1 : 0;
                    if (scheduler.slowGpuFrames >= 4) {
                        // The GPU trial lost: return to the CPU path and do
                        // not retry immediately.
                        scheduler.preferGpu = false;
                        scheduler.slowGpuFrames = 0;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    } else if (!slower) {
                        scheduler.rejectedTrials = 0;
                    }
                }
            } else {
                scheduler.lastCpuRawMs = rawStageMs;
                scheduler.slowGpuFrames = 0;
                if (useGpu) {
                    // The compute device or submission failed; the CPU result
                    // above is already complete, so only update the policy.
                    if (!scheduler.alwaysGpu) {
                        scheduler.preferGpu = false;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    }
                    scheduler.heavyCpuFrames = 0;
                } else if (probeCpuFrame) {
                    if (rawStageMs + 0.25 < scheduler.lastGpuRawMs) {
                        scheduler.preferGpu = false;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    } else {
                        scheduler.rejectedTrials = 0;
                    }
                    scheduler.heavyCpuFrames = 0;
                } else if (scheduler.alwaysGpu || cooldownActive) {
                    scheduler.heavyCpuFrames = 0;
                } else if (rawStageMs >= 12.0) {
                    if (++scheduler.heavyCpuFrames >= 2) {
                        scheduler.preferGpu = true;
                        scheduler.heavyCpuFrames = 0;
                        scheduler.gpuFramesSinceProbe = 0;
                        scheduler.slowGpuFrames = 0;
                    }
                } else {
                    scheduler.heavyCpuFrames = 0;
                }
            }
        }
        nextRow.store(0, std::memory_order_relaxed);
        if (anySoftShadowLight) {
            if (solidCells < 180000u) {
                shadowCoarseWorker();
            } else {
                GlobalSceneWorkerPool().Run(shadowCoarseWorker);
            }
            nextRow.store(0, std::memory_order_relaxed);
        }
        if (solidCells < 180000u) {
            shadowShadeWorker();
        } else {
            GlobalSceneWorkerPool().Run(shadowShadeWorker);
        }
    }
    // Textured surfaces change colour almost every pixel. Emitting each
    // pixel as a SolidRect would build millions of UI vertices per frame as
    // soon as a textured face fills the viewport (the close-up frame-rate
    // collapse). Submit the finished RGBA8 buffer as one sampled bitmap quad
    // instead; flat-only frames keep the compact run-length rectangle path.
    // Shade Smooth surfaces also change colour almost every pixel (a continuous
    // lighting gradient), so they upload the same finished RGBA8 buffer instead
    // of degenerating into thousands of single-pixel rectangles.
    if (rasterValid && (anyTexturedSurface || anySmoothSurface)) {
        drawList.AddImage({body.x, body.y, static_cast<float>(solidWidth) * solidCell,
                           static_cast<float>(solidHeight) * solidCell},
                          static_cast<uint32_t>(solidWidth), static_cast<uint32_t>(solidHeight),
                          solidColors.data());
    } else {
        // Emit the z-buffered surface as horizontal runs of identical colour.
        // Every scanline is independent; large viewports split the rows into
        // chunks processed by the worker pool and concatenate the runs in row
        // order, so the emitted geometry is identical to the serial pass.
        const auto emitRow = [&](int iy, std::vector<SolidRect>& out) {
            const float y0 = body.y + static_cast<float>(iy) * solidCell;
            const float y1 = std::min(body.bottom(), y0 + solidCell);
            if (y1 <= y0) {
                return;
            }
            int runStart = -1;
            Color runColor{};
            const auto sameColor = [](const Color& a, const Color& b) {
                return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
            };
            const auto flushRun = [&](int endX) {
                if (runStart < 0 || endX <= runStart || runColor.a == 0) {
                    return;
                }
                const float x0 = body.x + static_cast<float>(runStart) * solidCell;
                const float x1 =
                    std::min(body.right(), body.x + static_cast<float>(endX) * solidCell);
                if (x1 > x0) {
                    out.push_back({{x0, y0, x1 - x0, y1 - y0}, runColor});
                }
            };
            for (int ix = 0; ix <= solidWidth; ++ix) {
                Color color{0, 0, 0, 0};
                if (ix < solidWidth) {
                    const size_t index = static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                                         static_cast<size_t>(ix);
                    if (std::isfinite(solidDepth[index])) {
                        color = solidColors[index];
                    }
                }
                if (runStart < 0) {
                    if (color.a != 0) {
                        runStart = ix;
                        runColor = color;
                    }
                } else if (color.a == 0 || !sameColor(color, runColor)) {
                    flushRun(ix);
                    runStart = color.a != 0 ? ix : -1;
                    runColor = color;
                }
            }
        };
        if (solidCells >= 180000u && solidHeight >= 32) {
            constexpr int kEmitRowsPerChunk = 16;
            const int chunkCount = (solidHeight + kEmitRowsPerChunk - 1) / kEmitRowsPerChunk;
            std::vector<std::vector<SolidRect>>& chunks = scratch.solidRectChunks;
            chunks.resize(static_cast<size_t>(chunkCount));
            for (std::vector<SolidRect>& chunk : chunks) {
                chunk.clear();
            }
            std::atomic<int> nextChunk{0};
            const auto emitWorker = [&]() {
                for (;;) {
                    const int chunk = nextChunk.fetch_add(1, std::memory_order_relaxed);
                    if (chunk >= chunkCount) {
                        return;
                    }
                    const int yBegin = chunk * kEmitRowsPerChunk;
                    const int yEnd = std::min(solidHeight, yBegin + kEmitRowsPerChunk);
                    std::vector<SolidRect>& out = chunks[static_cast<size_t>(chunk)];
                    for (int iy = yBegin; iy < yEnd; ++iy) {
                        emitRow(iy, out);
                    }
                }
            };
            GlobalSceneWorkerPool().Run(emitWorker);
            size_t total = 0;
            for (const std::vector<SolidRect>& chunk : chunks) {
                total += chunk.size();
            }
            scratch.solidRects.reserve(total);
            for (const std::vector<SolidRect>& chunk : chunks) {
                scratch.solidRects.insert(scratch.solidRects.end(), chunk.begin(), chunk.end());
            }
        } else {
            for (int iy = 0; iy < solidHeight; ++iy) {
                emitRow(iy, scratch.solidRects);
            }
        }
        drawList.AddSolidRects(scratch.solidRects.data(), scratch.solidRects.size());
    }
}

void EditorWorkspace::DrawSceneMeshOutlines(DrawList& drawList, const Panel& panel) const {
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    for (const SceneMeshOutlineSegment& outline : SceneMeshOutlineScratch()) {
        Vec2 a;
        Vec2 b;
        if (MeshProjectSegment(camera, outline.a, outline.b, a, b)) {
            drawList.AddLine(a, b, S(5.0f), WithAlpha(outline.color, 34));
            drawList.AddLine(a, b, std::max(1.4f, S(1.9f)), outline.color);
        }
    }
}

// ---------------------------------------------------------------------------
// Edit Mode overlay, mode bar and status HUD
// ---------------------------------------------------------------------------
