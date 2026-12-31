// Mode bar, HUD, and material palette drawing for viewport modes.
void EditorWorkspace::DrawSceneMeshEditOverlay(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    const bool editing = state.editMode;
    const bool material = state.materialMode;
    if (!editing && !material) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    // Shared, camera- and geometry-keyed cache: the overlay and hover picking
    // read the same depth-tested geometry instead of rebuilding it per frame.
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(panel);
    const Mat4& world = cache.world;
    const MeshEditCamera& camera = cache.camera;
    const size_t vertexCount = mesh.vertices.size();
    const MeshEditDepthMap& depthMap = cache.depthMap;
    const MeshEditIncidence& incidence = cache.incidence;
    const uint64_t objectKey = cache.objectKey;
    // Unselected vertices and wire edges stay depth-tested: hidden geometry
    // is not drawn as an X-ray ghost, and a nearer vertex marker hides farther
    // ones. Selected orange elements are promoted to the foreground pass below.
    const MeshEditVertexView& vertexView = cache.vertexView;
    const std::vector<Vec2>& screen = vertexView.screen;
    const std::vector<bool>& visible = vertexView.visible;
    std::vector<bool> selectedVertices(vertexCount, false);
    const std::vector<SceneMeshEdge>& edges = cache.edges;
    std::vector<bool> selectedEdges(edges.size(), false);
    std::unordered_map<uint64_t, int> edgeLookup;
    edgeLookup.reserve(edges.size() * 2);
    for (size_t i = 0; i < edges.size(); ++i) {
        const uint64_t key = (static_cast<uint64_t>(edges[i].a) << 32) | edges[i].b;
        edgeLookup.emplace(key, static_cast<int>(i));
    }
    auto edgeIndex = [&](uint32_t a, uint32_t b) -> int {
        const uint32_t low = std::min(a, b);
        const uint32_t high = std::max(a, b);
        const auto found = edgeLookup.find((static_cast<uint64_t>(low) << 32) | high);
        return found == edgeLookup.end() ? -1 : found->second;
    };
    // Selecting a polygon highlights every corner and border edge of that
    // polygon: one quad = four vertices + four sides, never a triangulation.
    auto selectPolygon = [&](size_t polygonIndex) {
        if (polygonIndex >= mesh.polygons.size()) {
            return;
        }
        const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const uint32_t a = polygon[corner];
            const uint32_t b = polygon[(corner + 1) % polygon.size()];
            if (a < vertexCount) {
                selectedVertices[a] = true;
            }
            const int edge = edgeIndex(a, b);
            if (edge >= 0 && static_cast<size_t>(edge) < selectedEdges.size()) {
                selectedEdges[static_cast<size_t>(edge)] = true;
            }
        }
    };
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < vertexCount) {
                selectedVertices[static_cast<size_t>(index)] = true;
            }
        }
        for (size_t i = 0; i < edges.size(); ++i) {
            if (selectedVertices[edges[i].a] && selectedVertices[edges[i].b]) {
                selectedEdges[i] = true;
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                selectedEdges[static_cast<size_t>(index)] = true;
                selectedVertices[edges[static_cast<size_t>(index)].a] = true;
                selectedVertices[edges[static_cast<size_t>(index)].b] = true;
            }
        }
    } else {
        for (int index : state.editSelected) {
            if (index >= 0) {
                selectPolygon(static_cast<size_t>(index));
            }
        }
    }
    // Translucent orange fills on selected / hovered faces sit directly over
    // the shaded mesh, before the wire and vertex overlay. The depth map
    // already knows which pixels each polygon won on screen, so tint only
    // those owned cells: a face covered part-way keeps its visible remainder
    // highlighted instead of switching its whole fill on or off from a single
    // sample point, and a hidden face tints nothing.
    if (state.editSelectMode == SceneMeshSelectMode::Face && depthMap.width > 0 &&
        depthMap.height > 0) {
        std::vector<Color> polygonFills(mesh.polygons.size(), Color{0, 0, 0, 0});
        bool anyFill = false;
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            const bool selected = state.editSelected.count(static_cast<int>(p)) > 0;
            const bool hovered = state.editHover == static_cast<int>(p) && !selected;
            if (!selected && !hovered) {
                continue;
            }
            Color fill = material ? (selected ? kMaterialAccent : kMaterialAccentBright)
                                  : (selected ? kMeshSelectOrange : kMeshHoverOrange);
            // Material Mode keeps the tint light so the renderer colours being
            // assigned stay clearly visible under the selection outline.
            fill.a = selected ? static_cast<uint8_t>(material ? 58 : 96)
                              : static_cast<uint8_t>(material ? 32 : 58);
            polygonFills[p] = fill;
            anyFill = true;
        }
        if (anyFill) {
            const uint64_t objectBits = objectKey >> 32;
            // Only selected / hovered faces can own tint pixels. Bound the
            // scan by their projected boxes instead of walking the whole
            // viewport depth map every frame (the common case is one face).
            int minCellX = depthMap.width;
            int maxCellX = -1;
            int minCellY = depthMap.height;
            int maxCellY = -1;
            for (size_t p = 0; p < mesh.polygons.size(); ++p) {
                if (polygonFills[p].a == 0) {
                    continue;
                }
                // Clip corners against the near plane exactly like the depth
                // map: a partly clipped face can extend beyond the projection
                // of its original in-front corners, and its tint must cover
                // every depth-map cell it owns.
                const std::vector<uint32_t>& polygon = mesh.polygons[p];
                const std::vector<uint32_t> triangles =
                    SceneMeshTriangulatePolygon(mesh.vertices, polygon);
                for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                    const uint32_t ia = triangles[t];
                    const uint32_t ib = triangles[t + 1];
                    const uint32_t ic = triangles[t + 2];
                    if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                        ic >= mesh.vertices.size()) {
                        continue;
                    }
                    SceneClippedVertex clipped[4];
                    const int count = SceneClipTriangleNear(
                        camera, MeshTransformPoint(world, mesh.vertices[ia]),
                        MeshTransformPoint(world, mesh.vertices[ib]),
                        MeshTransformPoint(world, mesh.vertices[ic]), clipped);
                    for (int k = 0; k < count; ++k) {
                        const Vec2 projected = MeshProjectCamera(camera, clipped[k].camera);
                        const float gx = (projected.x - depthMap.body.x) / depthMap.cell;
                        const float gy = (projected.y - depthMap.body.y) / depthMap.cell;
                        if (!std::isfinite(gx) || !std::isfinite(gy)) {
                            continue;
                        }
                        const float lowX = std::clamp(std::floor(gx) - 1.0f, 0.0f,
                                                      static_cast<float>(depthMap.width));
                        const float highX = std::clamp(std::ceil(gx) + 1.0f, 0.0f,
                                                       static_cast<float>(depthMap.width));
                        const float lowY = std::clamp(std::floor(gy) - 1.0f, 0.0f,
                                                      static_cast<float>(depthMap.height));
                        const float highY = std::clamp(std::ceil(gy) + 1.0f, 0.0f,
                                                       static_cast<float>(depthMap.height));
                        minCellX = std::min(minCellX, static_cast<int>(lowX));
                        maxCellX = std::max(maxCellX, static_cast<int>(highX));
                        minCellY = std::min(minCellY, static_cast<int>(lowY));
                        maxCellY = std::max(maxCellY, static_cast<int>(highY));
                    }
                }
            }
            minCellX = std::max(0, minCellX);
            minCellY = std::max(0, minCellY);
            maxCellX = std::min(depthMap.width - 1, maxCellX);
            maxCellY = std::min(depthMap.height - 1, maxCellY);
            for (int iy = minCellY; iy <= maxCellY; ++iy) {
                const float y0 = depthMap.body.y + static_cast<float>(iy) * depthMap.cell;
                const float y1 = std::min(depthMap.body.bottom(), y0 + depthMap.cell);
                if (y1 <= y0) {
                    continue;
                }
                int runPolygon = -1;
                int runStart = minCellX;
                const auto flushRun = [&](int endX) {
                    if (runPolygon < 0 || endX <= runStart) {
                        return;
                    }
                    const float x0 = depthMap.body.x + static_cast<float>(runStart) * depthMap.cell;
                    const float x1 =
                        std::min(depthMap.body.right(),
                                 depthMap.body.x + static_cast<float>(endX) * depthMap.cell);
                    if (x1 > x0) {
                        drawList.AddRect({x0, y0, x1 - x0, y1 - y0},
                                         polygonFills[static_cast<size_t>(runPolygon)]);
                    }
                };
                for (int ix = minCellX; ix <= maxCellX + 1; ++ix) {
                    int polygon = -1;
                    if (ix <= maxCellX) {
                        const size_t cellIndex =
                            static_cast<size_t>(iy) * static_cast<size_t>(depthMap.width) +
                            static_cast<size_t>(ix);
                        if (depthMap.HasCell(cellIndex)) {
                            const uint64_t owner = depthMap.owner[cellIndex];
                            if ((owner >> 32) == objectBits) {
                                const size_t index =
                                    static_cast<size_t>(owner & 0xFFFFFFFFull);
                                if (index < polygonFills.size() &&
                                    polygonFills[index].a != 0) {
                                    polygon = static_cast<int>(index);
                                }
                            }
                        }
                    }
                    if (polygon != runPolygon) {
                        flushRun(ix);
                        runPolygon = polygon;
                        runStart = ix;
                    }
                }
            }
        }
    }

    // Wire edges: first clip every polygon border against the depth map, then
    // split the visible runs into short depth-sorted chunks. Chunks nearer the
    // camera are emitted last, so a front edge or vertex naturally covers a
    // back one where they overlap on screen.
    const float wireThickness = std::max(1.2f, S(1.55f));
    const float selectedThickness = std::max(2.0f, S(2.7f));
    struct OverlayLine {
        Vec2 a{};
        Vec2 b{};
        float depth = 0.0f;
        float thickness = 1.0f;
        float glowWidth = 0.0f;
        Color color{};
        Color glow{};
        // Selected orange geometry is an editor overlay, not shaded scene
        // geometry: it is drawn after every depth-tested wire and marker.
        bool foreground = false;
    };
    struct OverlayPrimitive {
        float depth = 0.0f;
        bool foreground = false;
        bool isVertex = false;
        int vertexIndex = -1;
        OverlayLine line{};
    };
    std::vector<OverlayLine> lines;
    for (size_t i = 0; i < edges.size(); ++i) {
        const bool selected = selectedEdges[i];
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Edge &&
                             state.editHover == static_cast<int>(i);
        const MeshEditCachedEdge& view = cache.edgeViews[i];
        // Unselected wire stays depth-tested (hidden geometry is not an X-ray
        // ghost). The selected orange outline of an extrusion, however, must
        // stay readable where it coincides with, or sinks beneath, cube
        // faces: forcing it in front prevents z-fighting dotted fragments.
        const bool foreground = editing && !material && selected;
        if (!view.projected || (!foreground && view.spans.empty())) {
            continue;
        }
        const Vec2& pa = view.a;
        const Vec2& pb = view.b;
        const float depthA = view.depthA;
        const float depthB = view.depthB;
        OverlayLine style;
        style.foreground = foreground;
        style.thickness = selected ? selectedThickness : wireThickness;
        if (selected) {
            style.color = material ? (hovered ? kMaterialAccentBright : kMaterialAccent)
                                   : (hovered ? kMeshHoverOrange : kMeshSelectOrange);
            style.glowWidth = S(6.0f);
            style.glow = WithAlpha(material ? kMaterialAccent : kMeshSelectOrange, 44);
        } else if (hovered) {
            style.color = kMeshHoverOrange;
            style.glowWidth = S(5.5f);
            style.glow = WithAlpha(kMeshHoverOrange, 46);
        } else if (material) {
            const bool hoveredFaceEdge =
                state.editHover >= 0 &&
                std::find(incidence.polygonsByEdge[i].begin(),
                          incidence.polygonsByEdge[i].end(), state.editHover) !=
                    incidence.polygonsByEdge[i].end();
            if (hoveredFaceEdge) {
                style.thickness = std::max(1.6f, S(1.9f));
                style.color = kMaterialAccentBright;
                style.glowWidth = S(5.0f);
                style.glow = WithAlpha(kMaterialAccent, 40);
            } else {
                style.thickness = std::max(1.0f, S(1.1f));
                style.color = kMaterialWire;
            }
        } else {
            style.color = kMeshWireColor;
        }
        const float dx = pb.x - pa.x;
        const float dy = pb.y - pa.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        const auto appendSpan = [&](const std::pair<float, float>& span) {
            const bool pointSpan = span.second - span.first < 1.0e-6f;
            const float spanLength = length * (span.second - span.first);
            // Short chunks keep the painter's depth order accurate where two
            // strands cross at different depths.
            const int chunks =
                pointSpan ? 1
                          : std::max(1, static_cast<int>(std::ceil(spanLength / std::max(1.0f, S(8.0f)))));
            for (int chunk = 0; chunk < chunks; ++chunk) {
                const float u0 = static_cast<float>(chunk) / static_cast<float>(chunks);
                const float u1 = static_cast<float>(chunk + 1) / static_cast<float>(chunks);
                const float t0 = span.first + (span.second - span.first) * u0;
                const float t1 = span.first + (span.second - span.first) * u1;
                OverlayLine line = style;
                line.a = {pa.x + dx * t0, pa.y + dy * t0};
                line.b = {pa.x + dx * t1, pa.y + dy * t1};
                line.depth =
                    MeshEditDepthAlong(depthA, depthB, (t0 + t1) * 0.5f, camera.perspective);
                lines.push_back(line);
            }
        };
        if (foreground) {
            appendSpan({0.0f, 1.0f});
        } else {
            for (const auto& span : view.spans) {
                appendSpan(span);
            }
        }
    }
    std::vector<OverlayPrimitive> primitives;
    primitives.reserve(lines.size() + vertexCount);
    for (const OverlayLine& line : lines) {
        OverlayPrimitive primitive;
        primitive.depth = line.depth;
        primitive.foreground = line.foreground;
        primitive.line = line;
        primitives.push_back(primitive);
    }
    for (size_t i = 0; i < vertexCount && !material; ++i) {
        const bool foreground = editing && selectedVertices[i];
        if (!visible[i] && !foreground) {
            continue;
        }
        OverlayPrimitive primitive;
        primitive.depth = vertexView.depth[i];
        primitive.foreground = foreground;
        primitive.isVertex = true;
        primitive.vertexIndex = static_cast<int>(i);
        primitives.push_back(primitive);
    }
    std::stable_sort(primitives.begin(), primitives.end(),
                     [](const OverlayPrimitive& a, const OverlayPrimitive& b) {
                         if (a.foreground != b.foreground) {
                             return !a.foreground;
                         }
                         return a.depth > b.depth;
                     });
    // Painter's order: depth-tested wires and markers far to near first, then
    // the foreground selected orange outline and its vertex handles. Vertices
    // are charcoal dots with a light rim when idle, orange when selected,
    // bright orange-white when hovered.
    for (const OverlayPrimitive& primitive : primitives) {
        if (!primitive.isVertex) {
            const OverlayLine& line = primitive.line;
            if (line.glowWidth > 0.0f && line.glow.a > 0) {
                drawList.AddLineGradient(line.a, line.b, line.glowWidth, line.glow, line.glow);
            }
            drawList.AddLineGradient(line.a, line.b, line.thickness, line.color, line.color);
            continue;
        }
        const size_t i = static_cast<size_t>(primitive.vertexIndex);
        if (i >= vertexCount) {
            continue;
        }
        const bool selected = selectedVertices[i];
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Vertex &&
                             state.editHover == static_cast<int>(i);
        if (selected) {
            drawList.AddCircle(screen[i], S(8.6f), WithAlpha(kMeshSelectOrange, 48), 24);
            drawList.AddCircle(screen[i], S(5.0f), kMeshSelectOrange, 24);
            drawList.AddCircle(screen[i], S(2.0f), Color{0xFF, 0xE2, 0xB4, 245}, 18);
        } else if (hovered) {
            drawList.AddCircle(screen[i], S(6.0f), WithAlpha(kMeshHoverOrange, 92), 24);
            drawList.AddCircle(screen[i], S(4.7f), kMeshHoverOrange, 24);
            drawList.AddCircle(screen[i], S(2.0f), Color{255, 246, 232, 255}, 18);
        } else {
            drawList.AddCircle(screen[i], S(4.4f), kMeshVertexRim, 24);
            drawList.AddCircle(screen[i], S(3.2f), kMeshWireColor, 20);
        }
    }
}

void EditorWorkspace::DrawSceneMeshModeBar(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!panel.scenePath.empty() && !panel.scene.loaded) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const ModeCapsuleGeometry capsule = ComputeModeCapsule(fonts_, scale_, body, state.editMode);
    if (capsule.bar.w <= 1.0f || capsule.bar.h <= 1.0f) {
        return;
    }
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             !HasScenePropertyEdit();
    const SceneViewportMode activeMode = state.poseMode
                                             ? SceneViewportMode::Pose
                                             : (state.materialMode
                                                    ? SceneViewportMode::Material
                                                    : (state.editMode
                                                           ? SceneViewportMode::Edit
                                                           : SceneViewportMode::Object));
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    const bool canEdit = active && active->mesh.has_value() &&
                         (!active->mesh->polygons.empty() || !active->mesh->wireEdges.empty());
    const bool canMaterial = active && active->mesh.has_value() &&
                             !active->mesh->polygons.empty() &&
                             !active->meshRenderers.empty();
    bool canPose = false;
    for (const SceneObject& candidate : state.doc.Objects()) {
        if (!candidate.bones.empty()) {
            canPose = true;
            break;
        }
    }
    const bool edit = activeMode == SceneViewportMode::Edit;
    const bool material = activeMode == SceneViewportMode::Material;
    const bool pose = activeMode == SceneViewportMode::Pose;
    const float radius = S(9.0f);
    const float hairline = std::max(1.0f, S(1.0f));
    // One glass capsule holds all three viewport modes. Its tint follows the
    // active mode: neutral for objects, warm orange for geometry editing and
    // cool blue for material assignment.
    const Color barFill = edit ? Color{0x27, 0x21, 0x1C, 247}
                               : (material ? Color{0x18, 0x22, 0x31, 247}
                                           : (pose ? Color{0x18, 0x2A, 0x25, 247}
                                                   : Color{0x1F, 0x22, 0x29, 246}));
    const Color barBorder = edit ? Color{0x8A, 0x59, 0x30, 228}
                                 : (material ? Color{0x2F, 0x5F, 0x96, 235}
                                             : (pose ? Color{0x2F, 0x8E, 0x72, 235}
                                                     : Color{0x4B, 0x50, 0x5C, 228}));
    drawList.AddRoundedRect(capsule.bar, radius, barFill);
    drawList.AddRoundedRectOutline(capsule.bar, radius, hairline, barBorder);

    static const char* const kLabels[kSceneViewportModeCount] = {
        "物体模式", "编辑模式", "UV 材质", "姿态模式"};
    const int buttonPx = Px(12.0f);
    const float iconSize = S(14.0f);
    for (int i = 0; i < kSceneViewportModeCount; ++i) {
        const Rect segment = capsule.segments[i];
        if (segment.w <= 1.0f) {
            continue;
        }
        const bool activeSegment = static_cast<int>(activeMode) == i;
        const bool enabled = i == 0 || (i == 1 && canEdit) ||
                             (i == 2 && canMaterial) || (i == 3 && canPose);
        const bool hovered = interactive && enabled && segment.contains(mouseX_, mouseY_);
        const float segmentRadius = S(7.0f);
        if (activeSegment) {
            const Color activeFill = i == 1   ? Color{0xE8, 0x82, 0x22, 255}
                                     : (i == 2 ? Color{0x2F, 0x7F, 0xE0, 255}
                                               : (i == 3 ? Color{0x2B, 0xA5, 0x83, 255}
                                                         : Color{0x3A, 0x3F, 0x4B, 255}));
            drawList.AddRoundedRect(segment, segmentRadius, activeFill);
            const Color activeEdge = i == 1   ? Color{0xFF, 0xD4, 0xA4, 130}
                                     : (i == 2 ? Color{0xB8, 0xDA, 0xFF, 130}
                                               : (i == 3 ? Color{0xB4, 0xF5, 0xDF, 130}
                                                         : Color{0x9A, 0xA3, 0xB4, 110}));
            drawList.AddRoundedRectOutline(segment, segmentRadius, hairline, activeEdge);
        } else if (hovered) {
            drawList.AddRoundedRect(segment, segmentRadius, kMeshSegmentHover);
            drawList.AddRoundedRectOutline(segment, segmentRadius, hairline,
                                           Color{0x69, 0x6E, 0x7A, 205});
        }
        const Color glyphColor =
            activeSegment ? Color{255, 255, 255, 255}
                          : (enabled ? (hovered ? Color{0xF5, 0xF7, 0xFA, 255}
                                                : Color{0xC4, 0xCA, 0xD5, 238})
                                     : Color{0x74, 0x7A, 0x86, 170});
        const Rect iconBox{segment.x + S(10.0f), segment.center().y - iconSize * 0.5f,
                           iconSize, iconSize};
        if (i == 0) {
            icons::Cube(drawList, iconBox, glyphColor);
        } else if (i == 1) {
            DrawMeshSelectGlyph(drawList, iconBox, SceneMeshSelectMode::Vertex, glyphColor);
        } else if (i == 2) {
            // Material glyph: three overlapping paint swatches.
            const Color palette[3] = {Color{0xF2, 0x7A, 0x6B, 255},
                                      Color{0xF5, 0xC5, 0x5A, 255},
                                      Color{0x5B, 0xB8, 0xFF, 255}};
            const Vec2 center = iconBox.center();
            const float alpha = enabled || activeSegment ? 1.0f : 0.45f;
            const Vec2 points[3] = {{center.x - S(3.4f), center.y + S(2.2f)},
                                    {center.x, center.y - S(3.0f)},
                                    {center.x + S(3.4f), center.y + S(2.2f)}};
            for (int c = 0; c < 3; ++c) {
                Color color = palette[c];
                color.a = static_cast<uint8_t>(std::lround(255.0f * alpha));
                drawList.AddCircle(points[c], S(3.9f), color, 20);
            }
        } else {
            // Pose glyph: a simple two-joint bone.
            const Vec2 center = iconBox.center();
            const Vec2 a{center.x - S(4.4f), center.y + S(3.6f)};
            const Vec2 b{center.x + S(4.4f), center.y - S(3.6f)};
            drawList.AddLine(a, b, std::max(1.5f, S(1.8f)),
                             WithAlpha(glyphColor, enabled || activeSegment ? 255 : 120));
            drawList.AddCircle(a, S(2.5f), glyphColor, 10);
            drawList.AddCircle(b, S(2.5f), glyphColor, 10);
        }
        drawList.AddText(fonts_, segment.x + S(10.0f) + iconSize + S(6.0f),
                         BaselineInRect(segment, kMeshFaceBold, buttonPx), kLabels[i],
                         kMeshFaceBold, buttonPx,
                         activeSegment ? Color{255, 255, 255, 255}
                                       : (enabled ? glyphColor
                                                  : Color{0x78, 0x7E, 0x8A, 185}));
    }

    if (state.editMode) {
        // Hairline divider between the mode segments and the vertex / edge /
        // face select tabs.
        drawList.AddRect({capsule.dividerX, capsule.bar.y + S(8.0f), hairline,
                          capsule.bar.h - S(16.0f)},
                         Color{0x6B, 0x5A, 0x4C, 150});
        for (int i = 0; i < 3; ++i) {
            const Rect tab = capsule.tabs[i];
            if (tab.w <= 1.0f) {
                continue;
            }
            const bool activeTab = static_cast<int>(state.editSelectMode) == i;
            const bool hovered = interactive && tab.contains(mouseX_, mouseY_);
            const float tabRadius = S(7.0f);
            if (activeTab) {
                drawList.AddRoundedRect(tab, tabRadius,
                                        hovered ? Color{0xFF, 0x9D, 0x3D, 255}
                                                : Color{0xE8, 0x82, 0x22, 255});
                drawList.AddRoundedRectOutline(
                    tab, tabRadius, hairline, WithAlpha(Color{0xFF, 0xD4, 0xA4, 255}, 130));
            } else if (hovered) {
                drawList.AddRoundedRect(tab, tabRadius, kMeshSegmentHover);
                drawList.AddRoundedRectOutline(tab, tabRadius, hairline,
                                               Color{0x69, 0x6E, 0x7A, 210});
            }
            const Color glyphColor =
                activeTab ? Color{255, 255, 255, 255}
                          : (hovered ? Color{0xF5, 0xF7, 0xFA, 255}
                                     : Color{0xC2, 0xC8, 0xD3, 235});
            DrawMeshSelectGlyph(drawList, tab, static_cast<SceneMeshSelectMode>(i),
                                glyphColor);
        }
    }
}

void EditorWorkspace::DrawSceneMaterialPalette(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || object->meshRenderers.empty()) {
        return;
    }
    const std::vector<Rect> buttons = SceneMaterialButtonRects(panel);
    if (buttons.empty()) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             !HasScenePropertyEdit();
    const int highlighted = SceneMaterialHighlightedRenderer(panel.id);
    const int px = Px(12.0f);
    const int keyPx = Px(10.5f);
    const float hairline = std::max(1.0f, S(1.0f));
    for (size_t i = 0; i < buttons.size() && i < object->meshRenderers.size(); ++i) {
        const Rect button = buttons[i];
        const SceneMeshRenderer& renderer = object->meshRenderers[i];
        const bool active = static_cast<int>(i) == highlighted;
        const bool hovered = interactive && button.contains(mouseX_, mouseY_);
        const float radius = S(8.0f);
        const Color fill = active ? (hovered ? Color{0x24, 0x42, 0x66, 249}
                                             : Color{0x1D, 0x35, 0x53, 247})
                                  : (hovered ? Color{0x2C, 0x31, 0x3A, 247}
                                             : Color{0x21, 0x24, 0x2B, 242});
        const Color border = active ? (hovered ? kMaterialAccentBright : kMaterialAccent)
                                    : (hovered ? Color{0x7D, 0x86, 0x96, 235}
                                               : Color{0x49, 0x4E, 0x5A, 228});
        drawList.AddRoundedRect(button, radius, fill);
        drawList.AddRoundedRectOutline(button, radius, hairline, border);
        float x = button.x + S(10.0f);
        if (i < 9) {
            // Only the first nine renderers carry a shortcut; the badge shows
            // the live binding (1..9 by default, customizable in 个性设置).
            const float keySize = S(19.0f);
            const std::string keyText =
                Shortcuts().Display(MaterialAssignAction(static_cast<int>(i)));
            const float keyWidth =
                std::min(S(76.0f), std::max(keySize, fonts_.Measure(keyText, kMeshFaceBold,
                                                                     keyPx) +
                                                       S(8.0f)));
            const Rect keyRect{x, button.center().y - keySize * 0.5f, keyWidth, keySize};
            drawList.AddRoundedRect(keyRect, S(5.0f),
                                    active ? Color{0x12, 0x28, 0x42, 250}
                                           : Color{0x15, 0x18, 0x1E, 248});
            drawList.AddRoundedRectOutline(keyRect, S(5.0f), hairline,
                                           active ? WithAlpha(kMaterialAccent, 220)
                                                  : Color{0x58, 0x5F, 0x6C, 225});
            const float available = std::max(0.0f, keyWidth - S(8.0f));
            const float textWidth =
                std::min(fonts_.Measure(keyText, kMeshFaceBold, keyPx), available);
            drawList.AddTextEllipsized(
                fonts_, keyRect.center().x - textWidth * 0.5f,
                BaselineInRect(keyRect, kMeshFaceBold, keyPx), keyText, kMeshFaceBold, keyPx,
                active ? Color{0xEA, 0xF4, 0xFF, 255} : Color{0xC5, 0xCC, 0xD8, 245},
                available);
            x += keyWidth + S(6.0f);
        }
        // Blender-style material preview swatch: the assigned texture (or the
        // generated UV preview) as a tiny rounded thumbnail instead of a flat
        // colour dot, so each slot is recognisable at a glance.
        const float thumbSize = S(20.0f);
        const Rect thumbRect{x, button.center().y - thumbSize * 0.5f, thumbSize, thumbSize};
        const SceneMaterialRuntimePtr runtime = AcquireSceneMaterialRuntime(
            projectRoot_, renderer.materialFile, renderer.materialMode);
        const SceneTexturePtr thumbnail = runtime && runtime->valid && runtime->baseColor
                                              ? runtime->baseColor
                                              : MakeBuiltinSceneTexture("uv_grid");
        drawList.AddRoundedRect(thumbRect, S(4.5f), Color{0x0E, 0x11, 0x17, 250});
        if (thumbnail) {
            AddMaterialThumbnail(drawList, *thumbnail, thumbRect.inset(S(1.6f)), 16, 255);
        }
        drawList.AddRoundedRectOutline(thumbRect, S(4.5f), hairline,
                                       active ? WithAlpha(kMaterialAccentBright, 220)
                                              : Color{0x4A, 0x52, 0x62, 220});
        x += thumbSize + S(7.0f);
        const Rect textRect{x, button.y, std::max(0.0f, button.right() - S(8.0f) - x), button.h};
        if (textRect.w > 1.0f) {
            const Color textColor = active ? Color{0xF3, 0xF8, 0xFF, 255}
                                           : Color{0xDD, 0xE2, 0xEA, 245};
            drawList.AddTextEllipsized(fonts_, textRect.x,
                                       BaselineInRect(textRect, kMeshFaceRegular, px),
                                       renderer.id, kMeshFaceRegular, px, textColor, textRect.w);
        }
    }
}

// ---------------------------------------------------------------------------
// Material Mode UV workspace: docked Blender-style UV editor and UV editing
// ---------------------------------------------------------------------------
