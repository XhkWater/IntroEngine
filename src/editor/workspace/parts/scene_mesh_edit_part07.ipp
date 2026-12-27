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
    const SceneViewportMode activeMode = state.materialMode
                                             ? SceneViewportMode::Material
                                             : (state.editMode ? SceneViewportMode::Edit
                                                               : SceneViewportMode::Object);
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    const bool canEdit = active && active->mesh.has_value() && !active->mesh->polygons.empty();
    const bool canMaterial = canEdit && !active->meshRenderers.empty();
    const bool edit = activeMode == SceneViewportMode::Edit;
    const bool material = activeMode == SceneViewportMode::Material;
    const float radius = S(9.0f);
    const float hairline = std::max(1.0f, S(1.0f));
    // One glass capsule holds all three viewport modes. Its tint follows the
    // active mode: neutral for objects, warm orange for geometry editing and
    // cool blue for material assignment.
    const Color barFill = edit ? Color{0x27, 0x21, 0x1C, 247}
                               : (material ? Color{0x18, 0x22, 0x31, 247}
                                           : Color{0x1F, 0x22, 0x29, 246});
    const Color barBorder = edit ? Color{0x8A, 0x59, 0x30, 228}
                                 : (material ? Color{0x2F, 0x5F, 0x96, 235}
                                             : Color{0x4B, 0x50, 0x5C, 228});
    drawList.AddRoundedRect(capsule.bar, radius, barFill);
    drawList.AddRoundedRectOutline(capsule.bar, radius, hairline, barBorder);

    static const char* const kLabels[3] = {"物体模式", "编辑模式", "UV 材质"};
    const int buttonPx = Px(12.0f);
    const float iconSize = S(14.0f);
    for (int i = 0; i < 3; ++i) {
        const Rect segment = capsule.segments[i];
        if (segment.w <= 1.0f) {
            continue;
        }
        const bool activeSegment = static_cast<int>(activeMode) == i;
        const bool enabled = i == 0 || (i == 1 && canEdit) || (i == 2 && canMaterial);
        const bool hovered = interactive && enabled && segment.contains(mouseX_, mouseY_);
        const float segmentRadius = S(7.0f);
        if (activeSegment) {
            const Color activeFill = i == 1   ? Color{0xE8, 0x82, 0x22, 255}
                                     : (i == 2 ? Color{0x2F, 0x7F, 0xE0, 255}
                                               : Color{0x3A, 0x3F, 0x4B, 255});
            drawList.AddRoundedRect(segment, segmentRadius, activeFill);
            const Color activeEdge = i == 1   ? Color{0xFF, 0xD4, 0xA4, 130}
                                     : (i == 2 ? Color{0xB8, 0xDA, 0xFF, 130}
                                               : Color{0x9A, 0xA3, 0xB4, 110});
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
        } else {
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

float EditorWorkspace::ClampSceneMaterialUvRatio(const Panel& panel, float ratio) const {
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f) {
        return ratio;
    }
    // Both halves keep enough room for their controls: the 3D view for the
    // camera / gizmo and the UV dock for its header, square canvas and tools.
    const float minViewport = std::min(S(320.0f), body.w * 0.35f);
    const float minDock = std::min(S(280.0f), body.w * 0.30f);
    const float lo = minDock / body.w;
    const float hi = 1.0f - minViewport / body.w;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneMaterialUvPanelRect(const Panel& panel) const {
    if (!panel.scene.materialMode) {
        return {};
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    float width = 0.0f;
    if (panel.sceneMaterialUvRatio > 0.0f) {
        width = body.w * ClampSceneMaterialUvRatio(panel, panel.sceneMaterialUvRatio);
    } else {
        width = std::clamp(body.w * 0.36f, S(300.0f), S(380.0f));
        width = std::min(width, body.w * 0.52f);
    }
    return {body.right() - width, body.y, width, body.h};
}

Rect EditorWorkspace::SceneMaterialUvPanelRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvPanelRect(*panel);
}

Rect EditorWorkspace::SceneMaterialUvSplitterRect(const Panel& panel) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    const Rect body = SceneBodyRect(panel);
    if (dock.w <= 1.0f || body.w <= 1.0f) {
        return {};
    }
    const float hitWidth = std::max(8.0f, S(8.0f));
    const Rect rect{dock.x - hitWidth * 0.5f, body.y, hitWidth, body.h};
    const float left = std::max(body.x, rect.x);
    const float right = std::min(body.right(), rect.right());
    if (right <= left) {
        return {};
    }
    return {left, rect.y, right - left, rect.h};
}

Rect EditorWorkspace::SceneMaterialUvSplitterRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvSplitterRect(*panel);
}

int EditorWorkspace::SceneMaterialUvSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
            continue;
        }
        const Rect hit = SceneMaterialUvSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneMaterialUvSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneUvSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        activeSceneUvSplitter_ = SceneSplitterState{};
        return;
    }
    const Rect body = SceneBodyRect(*panel);
    if (body.w <= 1.0f) {
        return;
    }
    const float dividerX = input.mouseX - activeSceneUvSplitter_.grabOffset;
    const float dockWidth = body.right() - dividerX;
    panel->sceneMaterialUvRatio = ClampSceneMaterialUvRatio(*panel, dockWidth / body.w);
}

Rect EditorWorkspace::SceneMeshViewportBody(const Panel& panel) const {
    const Rect body = SceneBodyRect(panel);
    const Rect uvPanel = SceneMaterialUvPanelRect(panel);
    if (uvPanel.w > 0.0f && uvPanel.x > body.x) {
        return {body.x, body.y, std::max(1.0f, uvPanel.x - body.x), body.h};
    }
    return body;
}

Rect EditorWorkspace::SceneMeshViewportRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMeshViewportBody(*panel);
}

Rect EditorWorkspace::SceneMaterialUvCanvasRect(const Panel& panel) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    if (dock.w <= 1.0f || dock.h <= 1.0f) {
        return {};
    }
    const float headerH = S(62.0f);
    const float toolbarH = S(36.0f);
    // Two footer rows: G / R / S transform buttons above the reset / fit /
    // rotate tools, plus a little room for the shortcut hint.
    const float footerH = S(90.0f);
    const float margin = S(14.0f);
    const float availableW = std::max(S(40.0f), dock.w - margin * 2.0f);
    const float availableH =
        std::max(S(40.0f), dock.h - headerH - toolbarH - footerH - margin * 2.0f);
    const float side = std::min(availableW, availableH);
    return {dock.x + (dock.w - side) * 0.5f,
            dock.y + headerH + toolbarH + margin + std::max(0.0f, (availableH - side) * 0.5f),
            side, side};
}

Rect EditorWorkspace::SceneMaterialUvCanvasRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvCanvasRect(*panel);
}

Rect EditorWorkspace::SceneMaterialUvButtonRect(const Panel& panel, int index) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    if (dock.w <= 1.0f || index < 0 || index > 2) {
        return {};
    }
    const float padding = S(12.0f);
    const float gap = S(6.0f);
    const float height = S(28.0f);
    const float width = std::max(S(30.0f), (dock.w - padding * 2.0f - gap * 2.0f) / 3.0f);
    return {dock.x + padding + static_cast<float>(index) * (width + gap),
            dock.bottom() - S(12.0f) - height, width, height};
}

Rect EditorWorkspace::SceneMaterialUvModeRect(int panelId, int modeIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.materialMode || modeIndex < 0 || modeIndex > 2) {
        return {};
    }
    const Rect dock = SceneMaterialUvPanelRect(*panel);
    if (dock.w <= 1.0f) {
        return {};
    }
    const float padding = S(12.0f);
    const float gap = S(5.0f);
    const float height = S(26.0f);
    const float width = std::max(S(30.0f), (dock.w - padding * 2.0f - gap * 2.0f) / 3.0f);
    return {dock.x + padding + static_cast<float>(modeIndex) * (width + gap),
            dock.y + S(62.0f) + S(5.0f), width, height};
}

Rect EditorWorkspace::SceneMaterialUvToolRect(int panelId, int toolIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.materialMode || toolIndex < 0 || toolIndex > 2) {
        return {};
    }
    const Rect button = SceneMaterialUvButtonRect(*panel, toolIndex);
    if (button.w <= 1.0f) {
        return {};
    }
    return {button.x, button.y - S(6.0f) - S(28.0f), button.w, S(28.0f)};
}

Rect EditorWorkspace::SceneMaterialUvResetRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 0);
}

Rect EditorWorkspace::SceneMaterialUvFitRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 1);
}

Rect EditorWorkspace::SceneMaterialUvRotateRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 2);
}

int EditorWorkspace::SceneMaterialActiveRenderer(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return -1;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || object->meshRenderers.empty()) {
        return -1;
    }
    const int highlighted = SceneMaterialHighlightedRenderer(panel.id);
    if (highlighted >= 0 &&
        static_cast<size_t>(highlighted) < object->meshRenderers.size()) {
        return highlighted;
    }
    if (!state.editSelected.empty()) {
        const std::vector<int> owners = BuildFaceRendererOwners(*object);
        for (int face : state.editSelected) {
            if (face >= 0 && static_cast<size_t>(face) < owners.size() && owners[face] >= 0) {
                return owners[face];
            }
        }
    }
    return 0;
}

int EditorWorkspace::SceneMaterialActiveRenderer(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return SceneMaterialActiveRenderer(*panel);
}

SceneTexturePtr EditorWorkspace::SceneMaterialActiveTexture(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return nullptr;
    }
    const SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    const int rendererIndex = SceneMaterialActiveRenderer(*panel);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return nullptr;
    }
    const SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    const SceneMaterialRuntimePtr runtime =
        AcquireSceneMaterialRuntime(projectRoot_, renderer.materialFile, renderer.materialMode);
    return runtime && runtime->valid && runtime->baseColor ? runtime->baseColor
                                                           : MakeBuiltinSceneTexture("uv_grid");
}

bool EditorWorkspace::SceneMaterialUvCornerScreenPosition(int panelId, int faceIndex,
                                                          int cornerIndex, Vec2& out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        faceIndex < 0 || cornerIndex < 0) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(panel->scene.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const SceneMesh& mesh = *object->mesh;
    if (static_cast<size_t>(faceIndex) >= mesh.polygons.size() ||
        static_cast<size_t>(cornerIndex) >= mesh.polygons[static_cast<size_t>(faceIndex)].size()) {
        return false;
    }
    const Rect canvas = SceneMaterialUvCanvasRect(*panel);
    if (canvas.w <= 1.0f) {
        return false;
    }
    Vec2 uv{};
    if (static_cast<size_t>(faceIndex) < mesh.polygonUVs.size() &&
        static_cast<size_t>(cornerIndex) < mesh.polygonUVs[static_cast<size_t>(faceIndex)].size()) {
        uv = mesh.polygonUVs[static_cast<size_t>(faceIndex)][static_cast<size_t>(cornerIndex)];
    } else {
        const std::vector<Vec2> defaults = SceneMeshDefaultFaceUVs(
            mesh.vertices, mesh.polygons[static_cast<size_t>(faceIndex)]);
        if (static_cast<size_t>(cornerIndex) < defaults.size()) {
            uv = defaults[static_cast<size_t>(cornerIndex)];
        }
    }
    out = UvEditorToCanvas(canvas, panel->uvView, uv);
    return true;
}

// ---------------------------------------------------------------------------
// UV topology: welded UV vertices and UV edges.
// ---------------------------------------------------------------------------

struct UvTopology {
    struct Edge {
        int a = 0;
        int b = 0;
    };

    std::vector<std::vector<int>> faceVerts;
    std::vector<Vec2> verts;
    std::vector<Edge> edges;
    std::vector<std::vector<int>> faceEdges;
};

UvTopology BuildUvTopology(const SceneMesh& mesh,
                           const std::vector<std::vector<Vec2>>& uvs) {
    UvTopology topology;
    const size_t faceCount = mesh.polygons.size();
    topology.faceVerts.resize(faceCount);
    std::map<std::tuple<int, long long, long long>, int> vertexLookup;
    std::map<std::pair<int, int>, int> edgeLookup;
    for (size_t p = 0; p < faceCount; ++p) {
        const size_t corners = mesh.polygons[p].size();
        topology.faceVerts[p].assign(corners, -1);
        if (p >= uvs.size() || uvs[p].size() != corners) {
            continue;
        }
        for (size_t c = 0; c < corners; ++c) {
            const Vec2& uv = uvs[p][c];
            if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                continue;
            }
            // A UV vertex is welded across corners only when they belong to
            // the same mesh vertex and share the same UV coordinate. Separate
            // UV loops that merely touch at a coordinate stay independent,
            // while continuous faces across a shared mesh edge move together.
            const std::tuple<int, long long, long long> key{
                static_cast<int>(mesh.polygons[p][c]),
                std::llround(static_cast<double>(uv.x) * 1.0e5),
                std::llround(static_cast<double>(uv.y) * 1.0e5)};
            auto found = vertexLookup.find(key);
            int id = -1;
            if (found == vertexLookup.end()) {
                id = static_cast<int>(topology.verts.size());
                vertexLookup.emplace(key, id);
                topology.verts.push_back(uv);
            } else {
                id = found->second;
            }
            topology.faceVerts[p][c] = id;
        }
    }
    topology.faceEdges.resize(faceCount);
    for (size_t p = 0; p < faceCount; ++p) {
        const size_t corners = topology.faceVerts[p].size();
        topology.faceEdges[p].assign(corners, -1);
        if (corners < 2) {
            continue;
        }
        for (size_t c = 0; c < corners; ++c) {
            const int a = topology.faceVerts[p][c];
            const int b = topology.faceVerts[p][(c + 1) % corners];
            if (a < 0 || b < 0 || a == b) {
                continue;
            }
            const std::pair<int, int> key{std::min(a, b), std::max(a, b)};
            auto found = edgeLookup.find(key);
            int id = -1;
            if (found == edgeLookup.end()) {
                id = static_cast<int>(topology.edges.size());
                edgeLookup.emplace(key, id);
                topology.edges.push_back({key.first, key.second});
            } else {
                id = found->second;
            }
            topology.faceEdges[p][c] = id;
        }
    }
    return topology;
}

// Only the active Mesh Renderer's UV islands are shown and editable in the
// UV editor. These masks mark the faces the active renderer owns and the UV
// vertices / edges used by those faces.
struct UvVisibility {
    std::vector<bool> faces;
    std::vector<bool> verts;
    std::vector<bool> edges;
};

UvVisibility BuildUvVisibility(const SceneObject& object, const UvTopology& topology,
                               int activeRenderer) {
    UvVisibility visible;
    visible.faces.assign(topology.faceVerts.size(), false);
    visible.verts.assign(topology.verts.size(), false);
    visible.edges.assign(topology.edges.size(), false);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    for (size_t p = 0; p < topology.faceVerts.size(); ++p) {
        if (p >= owners.size() || owners[p] != activeRenderer) {
            continue;
        }
        visible.faces[p] = true;
        for (int vertex : topology.faceVerts[p]) {
            if (vertex >= 0 && static_cast<size_t>(vertex) < visible.verts.size()) {
                visible.verts[static_cast<size_t>(vertex)] = true;
            }
        }
        for (int edge : topology.faceEdges[p]) {
            if (edge >= 0 && static_cast<size_t>(edge) < visible.edges.size()) {
                visible.edges[static_cast<size_t>(edge)] = true;
            }
        }
    }
    return visible;
}

const std::vector<std::vector<Vec2>>* SceneUvDisplayLayer(
    const SceneMesh& mesh, std::vector<std::vector<Vec2>>& storage) {
    if (SceneMeshHasValidUVs(mesh)) {
        return &mesh.polygonUVs;
    }
    storage = SceneMeshDefaultUVs(mesh);
    return &storage;
}

std::vector<bool> UvVertexPreference(const UvTopology& topology, const std::set<int>& faces) {
    std::vector<bool> preferred(topology.verts.size(), false);
    for (int face : faces) {
        if (face < 0 || static_cast<size_t>(face) >= topology.faceVerts.size()) {
            continue;
        }
        for (int vertex : topology.faceVerts[static_cast<size_t>(face)]) {
            if (vertex >= 0 && static_cast<size_t>(vertex) < preferred.size()) {
                preferred[static_cast<size_t>(vertex)] = true;
            }
        }
    }
    return preferred;
}

std::vector<bool> UvEdgePreference(const UvTopology& topology, const std::set<int>& faces) {
    std::vector<bool> preferred(topology.edges.size(), false);
    for (int face : faces) {
        if (face < 0 || static_cast<size_t>(face) >= topology.faceEdges.size()) {
            continue;
        }
        for (int edge : topology.faceEdges[static_cast<size_t>(face)]) {
            if (edge >= 0 && static_cast<size_t>(edge) < preferred.size()) {
                preferred[static_cast<size_t>(edge)] = true;
            }
        }
    }
    return preferred;
}

int PickUvVertexAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                   float x, float y, const std::vector<bool>* preferred = nullptr,
                   const std::vector<bool>* visible = nullptr) {
    const float radius = 10.0f;
    float best = radius * radius;
    bool bestPreferred = false;
    int hit = -1;
    for (size_t i = 0; i < topology.verts.size(); ++i) {
        if (visible && (i >= visible->size() || !(*visible)[i])) {
            continue;
        }
        const Vec2 point = UvEditorToCanvas(canvas, view, topology.verts[i]);
        const float dx = point.x - x;
        const float dy = point.y - y;
        const float distance = dx * dx + dy * dy;
        const bool isPreferred =
            preferred && i < preferred->size() && (*preferred)[i];
        if (distance > radius * radius) {
            continue;
        }
        if (hit < 0 || distance < best - 0.01f ||
            (std::fabs(distance - best) <= 0.01f && (isPreferred || !bestPreferred)) ||
            (distance <= best && !isPreferred && !bestPreferred)) {
            best = distance;
            bestPreferred = isPreferred;
            hit = static_cast<int>(i);
        }
    }
    return hit;
}

int PickUvEdgeAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                 float x, float y, const std::vector<bool>* preferred = nullptr,
                 const std::vector<bool>* visible = nullptr) {
    const float radius = 8.0f;
    float best = radius;
    bool bestPreferred = false;
    int hit = -1;
    for (size_t i = 0; i < topology.edges.size(); ++i) {
        if (visible && (i >= visible->size() || !(*visible)[i])) {
            continue;
        }
        const UvTopology::Edge& edge = topology.edges[i];
        if (edge.a < 0 || edge.b < 0 ||
            static_cast<size_t>(edge.a) >= topology.verts.size() ||
            static_cast<size_t>(edge.b) >= topology.verts.size()) {
            continue;
        }
        const Vec2 a =
            UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(edge.a)]);
        const Vec2 b =
            UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(edge.b)]);
        const float distance = DistanceToSegment({x, y}, a, b);
        if (distance > radius) {
            continue;
        }
        const bool isPreferred =
            preferred && i < preferred->size() && (*preferred)[i];
        if (hit < 0 || distance < best - 0.01f ||
            (std::fabs(distance - best) <= 0.01f && (isPreferred || !bestPreferred)) ||
            (distance <= best && !isPreferred && !bestPreferred)) {
            best = distance;
            bestPreferred = isPreferred;
            hit = static_cast<int>(i);
        }
    }
    return hit;
}

int PickUvFaceAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                 float x, float y, const std::vector<bool>* visible = nullptr) {
    const Vec2 mouse{x, y};
    // Later polygons are drawn on top of earlier ones, so search back to front.
    for (size_t p = topology.faceVerts.size(); p-- > 0;) {
        if (visible && (p >= visible->size() || !(*visible)[p])) {
            continue;
        }
        const std::vector<int>& corners = topology.faceVerts[p];
        if (corners.size() < 3) {
            continue;
        }
        std::vector<Vec2> points;
        points.reserve(corners.size());
        bool valid = true;
        for (int vertex : corners) {
            if (vertex < 0 || static_cast<size_t>(vertex) >= topology.verts.size()) {
                valid = false;
                break;
            }
            points.push_back(
                UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(vertex)]));
        }
        if (!valid) {
            continue;
        }
        for (size_t c = 1; c + 1 < points.size(); ++c) {
            if (PointInTriangle2D(mouse, points[0], points[c], points[c + 1])) {
                return static_cast<int>(p);
            }
        }
    }
    return -1;
}

bool EditorWorkspace::StartSceneUvTransformModal(Panel& panel, SceneTransformMode mode) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !panel.scene.materialMode ||
        (mode != SceneTransformMode::Grab && mode != SceneTransformMode::Rotate &&
         mode != SceneTransformMode::Scale)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || state.uvSelected.empty()) {
        return false;
    }
    SceneMesh& mesh = *object->mesh;
    SceneMeshEnsureUVs(mesh);
    const UvTopology topology = BuildUvTopology(mesh, mesh.polygonUVs);

    std::set<int> vertexIds;
    std::set<int> faceIds;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < topology.verts.size()) {
                vertexIds.insert(index);
            }
        }
    } else if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < topology.edges.size()) {
                const UvTopology::Edge& edge = topology.edges[static_cast<size_t>(index)];
                vertexIds.insert(edge.a);
                vertexIds.insert(edge.b);
            }
        }
    } else {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.polygons.size()) {
                faceIds.insert(index);
            }
        }
    }

    std::set<std::pair<int, int>> corners;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex ||
        state.uvSelectMode == SceneMeshSelectMode::Edge) {
        if (vertexIds.empty()) {
            return false;
        }
        // Moving a UV vertex / edge moves every loop welded at that UV
        // coordinate, exactly like picking the shared point in Blender.
        for (size_t p = 0; p < topology.faceVerts.size(); ++p) {
            for (size_t c = 0; c < topology.faceVerts[p].size(); ++c) {
                if (vertexIds.count(topology.faceVerts[p][c]) > 0) {
                    corners.emplace(static_cast<int>(p), static_cast<int>(c));
                }
            }
        }
    } else {
        if (faceIds.empty()) {
            return false;
        }
        // Moving a UV face only moves that face's own loops, even when
        // another face happens to touch it at the same coordinate.
        for (int face : faceIds) {
            for (size_t c = 0; c < topology.faceVerts[static_cast<size_t>(face)].size(); ++c) {
                corners.emplace(face, static_cast<int>(c));
            }
        }
    }
    if (corners.empty()) {
        return false;
    }

    SceneTransformModalState modal;
    modal.active = true;
    modal.panelId = panel.id;
    modal.target = SceneTransformTarget::UvElements;
    modal.mode = mode;
    modal.axis = SceneTransformAxis::None;
    modal.startMouseX = mouseX_;
    modal.startMouseY = mouseY_;
    modal.dirtyBefore = state.dirty;
    modal.meshObjectId = object->id;
    bool haveBounds = false;
    Vec2 minimum{};
    Vec2 maximum{};
    for (const std::pair<int, int>& corner : corners) {
        const Vec2 uv = mesh.polygonUVs[static_cast<size_t>(corner.first)]
                                      [static_cast<size_t>(corner.second)];
        modal.uvCorners.push_back(corner);
        modal.uvOriginals.push_back(uv);
        if (!haveBounds) {
            minimum = uv;
            maximum = uv;
            haveBounds = true;
        } else {
            minimum.x = std::min(minimum.x, uv.x);
            minimum.y = std::min(minimum.y, uv.y);
            maximum.x = std::max(maximum.x, uv.x);
            maximum.y = std::max(maximum.y, uv.y);
        }
    }
    if (!haveBounds) {
        return false;
    }
    modal.uvPivot = {(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f};
    state.editHover = -1;
    state.uvHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    transformModal_ = std::move(modal);
    return true;
}
