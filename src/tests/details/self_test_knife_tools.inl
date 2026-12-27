// Edit Mode Knife (K), Connect Vertex Path (J) and the Delete menu's
// Dissolve Edges / Dissolve Faces entries.
    {
        ShortcutManager knifeDefaults;
        check(knifeDefaults.Display(ShortcutAction::MeshEditKnife) == "K" &&
                  knifeDefaults.Display(ShortcutAction::MeshEditConnectVertexPath) == "J" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditKnife)) == "裁切" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditConnectVertexPath)) ==
                      "连接顶点路径" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditKnife) ==
                      ShortcutCategory::MeshEdit &&
                  ShortcutActionCategory(ShortcutAction::MeshEditConnectVertexPath) ==
                      ShortcutCategory::MeshEdit,
              "裁切 defaults to K and 连接顶点路径 to J in the 编辑模式 shortcut category");
    }

    if (fontOk) {
        const std::filesystem::path knifeScene = workRoot / L"knife-tools.iscene";
        SceneDocument knifeDoc;
        const int knifeCube = knifeDoc.AddCubeObject(knifeDoc.RootCollection());
        (void)knifeCube;
        const bool knifeSaved = knifeDoc.SaveToFile(knifeScene);

        ShortcutManager knifeShortcuts;
        EditorWorkspace knifeWs(fonts, workRoot);
        knifeWs.SetViewport(1280.0f, 800.0f, 1.0f);
        knifeWs.SetTheme(MakeTheme(true));
        knifeWs.SetShortcuts(&knifeShortcuts);
        const int kp = knifeWs.OpenSceneEditor(knifeScene);
        UiInput ki;
        ki.time = 2500.0;
        ki.mouseX = 640.0f;
        ki.mouseY = 400.0f;
        (void)knifeWs.Update(ki);
        double kt = 2500.0;
        const auto kAdvance = [&]() {
            ki.time += 0.05;
            return ki.time;
        };
        const auto kMove = [&](float x, float y) {
            ki.mouseX = x;
            ki.mouseY = y;
            UiInput hover;
            hover.time = kAdvance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)knifeWs.Update(hover);
        };
        const auto kClick = [&](float x, float y, bool shift = false) {
            kMove(x, y);
            UiInput down;
            down.time = kAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)knifeWs.Update(down);
            UiInput up = down;
            up.time = kAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)knifeWs.Update(up);
        };
        const auto kKeys = [&](std::vector<int> keys, bool ctrl = false, bool alt = false) {
            UiInput in;
            in.time = kAdvance();
            in.mouseX = ki.mouseX;
            in.mouseY = ki.mouseY;
            in.ctrl = ctrl;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)knifeWs.Update(in);
        };
        bool kCubePicked = false;
        for (int i = 0; i < knifeWs.OutlinerRowCount(kp); ++i) {
            if (!knifeWs.OutlinerRowIsCollection(kp, i) &&
                knifeWs.OutlinerRowName(kp, i) == "正方体") {
                const Rect row = knifeWs.OutlinerRowRect(kp, i);
                kClick(row.center().x, row.center().y);
                kCubePicked = true;
                break;
            }
        }
        const int kCubeId = knifeWs.ActiveObjectId(kp);
        const Rect kPanelRect = knifeWs.PanelRect(kp);
        kMove(kPanelRect.x + kPanelRect.w * 0.27f, kPanelRect.y + 300.0f);
        kKeys({GLFW_KEY_TAB});
        kKeys({GLFW_KEY_1});
        check(knifeSaved && kCubePicked && knifeWs.SceneEditModeActive(kp) &&
                  knifeWs.SceneMeshEditSelectionMode(kp) == SceneMeshSelectMode::Vertex,
              "knife test: the cube scene is open in Vertex Edit Mode");

        // ---- Tool column: 裁切 (K) and 连接 (J) sit below 细分 (D) ----------
        const Rect kExtrude = knifeWs.SceneEditExtrudeButtonRect(kp);
        const Rect kSubdivide = knifeWs.SceneEditSubdivideButtonRect(kp);
        const Rect kKnifeButton = knifeWs.SceneEditKnifeButtonRect(kp);
        const Rect kConnectButton = knifeWs.SceneEditConnectButtonRect(kp);
        check(kKnifeButton.w > 1.0f && kConnectButton.w > 1.0f &&
                  std::fabs(kKnifeButton.x - kExtrude.x) < 0.01f &&
                  std::fabs(kKnifeButton.w - kExtrude.w) < 0.01f &&
                  kKnifeButton.y >= kSubdivide.bottom() + 5.0f &&
                  kConnectButton.y >= kKnifeButton.bottom() + 5.0f &&
                  std::fabs(kConnectButton.x - kExtrude.x) < 0.01f,
              "the Edit Mode tool column lists 裁切 and 连接 below 挤出 / 细分 with the same compact size");

        const SceneMesh kBaseMesh = knifeWs.SceneObjectMesh(kp, kCubeId);
        const std::vector<SceneMeshEdge> kBaseEdges = SceneMeshEdges(kBaseMesh);
        const auto kEdgeIndex = [](const std::vector<SceneMeshEdge>& edges, uint32_t a,
                                   uint32_t b) {
            for (size_t i = 0; i < edges.size(); ++i) {
                if (edges[i].a == std::min(a, b) && edges[i].b == std::max(a, b)) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        const int ke45 = kEdgeIndex(kBaseEdges, 4, 5);
        const int ke56 = kEdgeIndex(kBaseEdges, 5, 6);
        const int ke67 = kEdgeIndex(kBaseEdges, 6, 7);
        Vec2 km45{};
        Vec2 km56{};
        Vec2 km67{};
        const bool kMidOk =
            ke45 >= 0 && ke56 >= 0 && ke67 >= 0 &&
            knifeWs.SceneMeshElementScreenPosition(kp, SceneMeshSelectMode::Edge, ke45, km45) &&
            knifeWs.SceneMeshElementScreenPosition(kp, SceneMeshSelectMode::Edge, ke56, km56) &&
            knifeWs.SceneMeshElementScreenPosition(kp, SceneMeshSelectMode::Edge, ke67, km67);
        const int kBaseHistory = knifeWs.SceneHistoryIndex(kp);
        check(kMidOk && knifeWs.SceneMeshViewportRect(kp).contains(km45.x, km45.y) &&
                  knifeWs.SceneMeshViewportRect(kp).contains(km67.x, km67.y),
              "knife test: visible top-face edge midpoints are located for cutting");

        // ---- K starts the knife; two edge clicks + Enter cut the top quad ---
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() == 0 &&
                  !knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneHistoryIndex(kp) == kBaseHistory &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6,
              "K starts the Knife session without changing the mesh yet");
        kClick(km45.x, km45.y);
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() == 1,
              "clicking a visible edge midpoint places the first knife point");
        kClick(km67.x, km67.y);
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() == 2 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).vertices.size() == 8,
              "a second edge click adds a point while the cut is still only a preview");
        {
            DrawList knifePreviewDraw;
            knifeWs.Draw(knifePreviewDraw);
            check(!knifePreviewDraw.Vertices().empty(),
                  "the Knife preview (cut line, point handles, rubber band and HUD) draws into the viewport");
        }
        kKeys({GLFW_KEY_ENTER});
        SceneMesh kAfterCut = knifeWs.SceneObjectMesh(kp, kCubeId);
        bool kCutVerticesOk = false;
        bool kChordOk = false;
        if (kAfterCut.vertices.size() == 10 && kAfterCut.polygons.size() == 7) {
            int frontMid = -1;
            int backMid = -1;
            for (size_t i = 8; i < kAfterCut.vertices.size(); ++i) {
                const Vec3& v = kAfterCut.vertices[i];
                // The clicked point is the projected edge midpoint, which is
                // not the 3D midpoint under perspective: it only has to lie
                // exactly on the edge that was clicked.
                if (std::fabs(v.x) < 0.5f && std::fabs(v.y + 0.5f) < 1.0e-4f &&
                    std::fabs(v.z - 0.5f) < 1.0e-4f) {
                    frontMid = static_cast<int>(i);
                }
                if (std::fabs(v.x) < 0.5f && std::fabs(v.y - 0.5f) < 1.0e-4f &&
                    std::fabs(v.z - 0.5f) < 1.0e-4f) {
                    backMid = static_cast<int>(i);
                }
            }
            kCutVerticesOk = frontMid >= 0 && backMid >= 0;
            int chordFaces = 0;
            for (const std::vector<uint32_t>& poly : kAfterCut.polygons) {
                bool hasA = false;
                bool hasB = false;
                for (uint32_t corner : poly) {
                    hasA = hasA || corner == static_cast<uint32_t>(frontMid);
                    hasB = hasB || corner == static_cast<uint32_t>(backMid);
                }
                if (hasA && hasB) {
                    ++chordFaces;
                }
            }
            kChordOk = chordFaces == 2;
        }
        check(!knifeWs.SceneKnifeActive() && kCutVerticesOk && kChordOk &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 2 &&
                  knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneHistoryIndex(kp) == kBaseHistory + 1 &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) == "裁切" &&
                  SceneMeshHasValidUVs(kAfterCut),
              "Enter applies the knife cut: the top quad splits into two quads joined by the new cut edge, the two new vertices are selected and 裁切 is recorded");
        kKeys({GLFW_KEY_Z}, true);
        check(knifeWs.SceneEditModeActive(kp) &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).vertices.size() == 8 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6 &&
                  !knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneHistoryIndex(kp) == kBaseHistory,
              "Ctrl+Z undoes the knife cut in one step and restores the cube");

        // ---- Esc cancels without touching the mesh ---------------------------
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        kClick(km45.x, km45.y);
        kClick(km67.x, km67.y);
        kKeys({GLFW_KEY_ESCAPE});
        check(!knifeWs.SceneKnifeActive() &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).vertices.size() == 8 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6 &&
                  !knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneHistoryIndex(kp) == kBaseHistory,
              "Esc cancels the Knife session with no history entry and the cube untouched");

        // ---- Backspace removes the last point; V toggles X-ray --------------
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        kClick(km45.x, km45.y);
        kClick(km67.x, km67.y);
        kKeys({GLFW_KEY_BACKSPACE});
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() == 1,
              "Backspace removes the last knife point without leaving the tool");
        const bool kXrayBefore = knifeWs.SceneKnifeXray();
        kKeys({GLFW_KEY_V});
        const bool kXrayAfter = knifeWs.SceneKnifeXray();
        kKeys({GLFW_KEY_V});
        check(!kXrayBefore && kXrayAfter && !knifeWs.SceneKnifeXray(),
              "V toggles the knife's X-ray cutting of hidden faces on and off");
        kKeys({GLFW_KEY_ENTER});
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() == 1 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6,
              "Enter with fewer than two points does not apply an incomplete cut");
        kClick(km67.x, km67.y);
        kKeys({GLFW_KEY_ENTER});
        check(!knifeWs.SceneKnifeActive() &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 7 &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) == "裁切",
              "re-placing the second point and pressing Enter cuts the top face again");
        kKeys({GLFW_KEY_Z}, true);

        // ---- Click-drag across the face: crossed edges add cut points ------
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        {
            UiInput down;
            down.time = kAdvance();
            down.mouseX = km45.x;
            down.mouseY = km45.y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)knifeWs.Update(down);
            for (int step = 1; step <= 16; ++step) {
                const float f = static_cast<float>(step) / 16.0f;
                UiInput move = down;
                move.time = kAdvance();
                move.mouseX = km45.x + (km67.x - km45.x) * f;
                move.mouseY = km45.y + (km67.y - km45.y) * f;
                move.mousePressed = false;
                (void)knifeWs.Update(move);
            }
            UiInput up = down;
            up.time = kAdvance();
            up.mouseX = km67.x;
            up.mouseY = km67.y;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)knifeWs.Update(up);
        }
        check(knifeWs.SceneKnifeActive() && knifeWs.SceneKnifePointCount() >= 2 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6,
              "dragging the knife across the face collects the crossed edge points while the cut is still a preview");
        kKeys({GLFW_KEY_ENTER});
        check(!knifeWs.SceneKnifeActive() &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 7 &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) == "裁切",
              "Enter applies the drag-cut: the crossed top face splits along the dragged path");
        kKeys({GLFW_KEY_Z}, true);

        // ---- Clicking the first point closes the loop and applies ----------
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        kClick(km45.x, km45.y);
        kClick(km56.x, km56.y);
        kClick(km67.x, km67.y);
        kClick(km45.x, km45.y);
        SceneMesh kClosed = knifeWs.SceneObjectMesh(kp, kCubeId);
        int kClosedTriangles = 0;
        for (const std::vector<uint32_t>& poly : kClosed.polygons) {
            if (poly.size() == 3) {
                ++kClosedTriangles;
            }
        }
        check(!knifeWs.SceneKnifeActive() && kClosed.vertices.size() == 11 &&
                  kClosed.polygons.size() == 9 && kClosedTriangles == 3 &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 3 &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) == "裁切 3 刀",
              "clicking the first point closes the knife loop: the top quad becomes four faces (three triangles and one quad), the neighbours absorb the split-edge stations, three new vertices are selected and 裁切 3 刀 is recorded");
        kKeys({GLFW_KEY_Z}, true);

        // ---- Double click confirms; Edge mode selects the new cut edge ------
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        kClick(km45.x, km45.y);
        kClick(km67.x, km67.y);
        kClick(km67.x, km67.y);
        check(!knifeWs.SceneKnifeActive() &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 7,
              "double-clicking closes and applies the knife cut");
        kKeys({GLFW_KEY_Z}, true);
        kKeys({GLFW_KEY_2});
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_K});
        kClick(km45.x, km45.y);
        kClick(km67.x, km67.y);
        kKeys({GLFW_KEY_ENTER});
        check(knifeWs.SceneMeshEditSelectionMode(kp) == SceneMeshSelectMode::Edge &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 1 &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 7,
              "a knife cut in Edge select leaves exactly the new cut edge selected");
        kKeys({GLFW_KEY_Z}, true);
        kKeys({GLFW_KEY_1});

        // ---- Connect Vertex Path (J): diagonal of the top face --------------
        Vec2 kv4{};
        Vec2 kv6{};
        const bool kVerticesLocated =
            knifeWs.SceneMeshVertexScreenPosition(kp, kCubeId, 4, kv4) &&
            knifeWs.SceneMeshVertexScreenPosition(kp, kCubeId, 6, kv6);
        kClick(kv4.x, kv4.y);
        kClick(kv6.x, kv6.y, true);
        check(kVerticesLocated && knifeWs.SceneMeshEditSelectedCount(kp) == 2,
              "two opposite top-face vertices are selected in order for Connect Vertex Path");
        kMove(kv4.x, kv4.y);
        kKeys({GLFW_KEY_J});
        SceneMesh kConnected = knifeWs.SceneObjectMesh(kp, kCubeId);
        int kTriangles = 0;
        bool kDiagonal = false;
        for (const std::vector<uint32_t>& poly : kConnected.polygons) {
            if (poly.size() == 3) {
                ++kTriangles;
                bool has4 = false;
                bool has6 = false;
                for (uint32_t corner : poly) {
                    has4 = has4 || corner == 4;
                    has6 = has6 || corner == 6;
                }
                kDiagonal = kDiagonal || (has4 && has6);
            }
        }
        check(kConnected.vertices.size() == 8 && kConnected.polygons.size() == 7 &&
                  kTriangles == 2 && kDiagonal && knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 2 &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) ==
                      "连接顶点",
              "J on two opposite quad corners splits the face into two triangles along the new diagonal and records 连接顶点");
        kKeys({GLFW_KEY_Z}, true);
        check(knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6 &&
                  !knifeWs.SceneDirty(kp),
              "undo restores the cube after Connect Vertex Path");

        // J with fewer than two selected vertices is a consumed no-op.
        kKeys({GLFW_KEY_A}, false, true);
        const int kNoOpHistory = knifeWs.SceneHistoryIndex(kp);
        kMove(kv4.x, kv4.y);
        kKeys({GLFW_KEY_J});
        check(knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6 &&
                  knifeWs.SceneHistoryIndex(kp) == kNoOpHistory &&
                  !knifeWs.SceneDirty(kp),
              "J with nothing selected leaves the mesh unchanged");

        // ---- Delete menu: Dissolve Edges merges two faces -------------------
        kKeys({GLFW_KEY_2});
        kClick(km45.x, km45.y);
        check(knifeWs.SceneMeshEditSelectionMode(kp) == SceneMeshSelectMode::Edge &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 1,
              "one shared cube edge is selected for Dissolve Edges");
        kMove(km45.x, km45.y);
        kKeys({GLFW_KEY_X});
        const Rect kDissolveEdgeItem = knifeWs.SceneMeshDeleteMenuItemRect(kp, 1);
        check(knifeWs.SceneMeshDeleteMenuOpen() && kDissolveEdgeItem.w > 1.0f &&
                  knifeWs.SceneMeshDeleteMenuItemLabel(kp, 0) == "删除" &&
                  knifeWs.SceneMeshDeleteMenuItemLabel(kp, 1) == "融并边",
              "X on an edge selection opens the two-item 删除 / 融并边 menu");
        {
            DrawList deleteMenuDraw;
            knifeWs.Draw(deleteMenuDraw);
            check(!deleteMenuDraw.Vertices().empty(),
                  "the Delete menu draws above the Edit Mode viewport");
        }
        kClick(kDissolveEdgeItem.center().x, kDissolveEdgeItem.center().y);
        SceneMesh kDissolvedEdge = knifeWs.SceneObjectMesh(kp, kCubeId);
        int kHexagonCorners = 0;
        for (const std::vector<uint32_t>& poly : kDissolvedEdge.polygons) {
            kHexagonCorners = std::max(kHexagonCorners, static_cast<int>(poly.size()));
        }
        check(!knifeWs.SceneMeshDeleteMenuOpen() &&
                  kDissolvedEdge.vertices.size() == 8 &&
                  kDissolvedEdge.polygons.size() == 5 && kHexagonCorners == 6 &&
                  SceneMeshValidPolygonCount(kDissolvedEdge) == 5 &&
                  SceneMeshHasValidUVs(kDissolvedEdge) && knifeWs.SceneDirty(kp) &&
                  knifeWs.SceneHistoryLabelAt(kp, knifeWs.SceneHistoryIndex(kp)) ==
                      "融并边" &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 6,
              "融并边 removes the shared edge, merges the two adjacent quads into one six-corner face and selects its six boundary edges");
        kKeys({GLFW_KEY_Z}, true);

        // ---- Delete menu: Dissolve Faces rejects two bent cube sides -------
        kKeys({GLFW_KEY_3});
        Vec2 kTopFace{};
        Vec2 kFrontFace{};
        const bool kFacesLocated =
            knifeWs.SceneMeshElementScreenPosition(kp, SceneMeshSelectMode::Face, 1, kTopFace) &&
            knifeWs.SceneMeshElementScreenPosition(kp, SceneMeshSelectMode::Face, 2, kFrontFace);
        kClick(kTopFace.x, kTopFace.y);
        kClick(kFrontFace.x, kFrontFace.y, true);
        check(kFacesLocated && knifeWs.SceneMeshEditSelectedCount(kp) == 2,
              "the top and front cube faces are selected for Dissolve Faces");
        const int kBeforeRejectedFaceDissolve = knifeWs.SceneHistoryIndex(kp);
        kKeys({GLFW_KEY_X});
        const Rect kDissolveFaceItem = knifeWs.SceneMeshDeleteMenuItemRect(kp, 1);
        check(knifeWs.SceneMeshDeleteMenuOpen() &&
                  knifeWs.SceneMeshDeleteMenuItemLabel(kp, 1) == "融并面" &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6,
              "X on a face selection opens the 删除 / 融并面 menu without changing the mesh yet");
        kClick(kDissolveFaceItem.center().x, kDissolveFaceItem.center().y);
        const SceneMesh kRejectedFaceDissolve = knifeWs.SceneObjectMesh(kp, kCubeId);
        check(kRejectedFaceDissolve.vertices.size() == 8 &&
                  kRejectedFaceDissolve.polygons.size() == 6 &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 2 &&
                  knifeWs.SceneHistoryIndex(kp) == kBeforeRejectedFaceDissolve &&
                  !knifeWs.SceneMeshDeleteMenuOpen(),
              "融并面 rejects two cube faces that are not coplanar and leaves topology, selection and history untouched");

        // ---- Esc dismisses the Delete menu without changing anything --------
        kClick(kTopFace.x, kTopFace.y);
        kClick(kFrontFace.x, kFrontFace.y, true);
        const int kMenuHistory = knifeWs.SceneHistoryIndex(kp);
        kKeys({GLFW_KEY_DELETE});
        check(knifeWs.SceneMeshDeleteMenuOpen(),
              "Delete opens the menu in Face select");
        kKeys({GLFW_KEY_ESCAPE});
        check(!knifeWs.SceneMeshDeleteMenuOpen() &&
                  knifeWs.SceneObjectMesh(kp, kCubeId).polygons.size() == 6 &&
                  knifeWs.SceneMeshEditSelectedCount(kp) == 2 &&
                  knifeWs.SceneHistoryIndex(kp) == kMenuHistory,
              "Esc closes the Delete menu and keeps the selection and mesh untouched");
    }

    // ---- Connect Vertex Path across two faces that share an edge -----------
    if (fontOk) {
        const std::filesystem::path gridPath = workRoot / L"knife-connect-grid.iscene";
        SceneDocument gridDoc;
        const int gridObject = gridDoc.AddCubeObject(gridDoc.RootCollection());
        SceneMesh gridMesh;
        gridMesh.vertices = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
                             {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
        gridMesh.polygons = {{0, 1, 4, 3}, {1, 2, 5, 4}};
        SceneMeshResetUVs(gridMesh);
        bool gridSaved = false;
        if (SceneObject* object = gridDoc.FindObject(gridObject);
            object && object->mesh.has_value()) {
            object->mesh = gridMesh;
            if (!object->meshRenderers.empty()) {
                object->meshRenderers.front().faces = {0, 1};
            }
            gridSaved = gridDoc.SaveToFile(gridPath);
        }
        ShortcutManager gridShortcuts;
        EditorWorkspace gridWs(fonts, workRoot);
        gridWs.SetViewport(1280.0f, 800.0f, 1.0f);
        gridWs.SetTheme(MakeTheme(true));
        gridWs.SetShortcuts(&gridShortcuts);
        const int gp = gridWs.OpenSceneEditor(gridPath);
        UiInput gi;
        gi.time = 2600.0;
        gi.mouseX = 640.0f;
        gi.mouseY = 400.0f;
        (void)gridWs.Update(gi);
        double gt = 2600.0;
        const auto gMove = [&](float x, float y) {
            gi.mouseX = x;
            gi.mouseY = y;
            UiInput hover;
            hover.time = gt += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)gridWs.Update(hover);
        };
        const auto gClick = [&](float x, float y, bool shift = false) {
            gMove(x, y);
            UiInput down;
            down.time = gt += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)gridWs.Update(down);
            UiInput up = down;
            up.time = gt += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)gridWs.Update(up);
        };
        const auto gKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = gt += 0.05;
            in.mouseX = gi.mouseX;
            in.mouseY = gi.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)gridWs.Update(in);
        };
        for (int i = 0; i < gridWs.OutlinerRowCount(gp); ++i) {
            if (!gridWs.OutlinerRowIsCollection(gp, i) &&
                gridWs.OutlinerRowName(gp, i) == "正方体") {
                const Rect row = gridWs.OutlinerRowRect(gp, i);
                gClick(row.center().x, row.center().y);
                break;
            }
        }
        const int gridId = gridWs.ActiveObjectId(gp);
        const Rect gridPanelRect = gridWs.PanelRect(gp);
        gMove(gridPanelRect.x + gridPanelRect.w * 0.27f, gridPanelRect.y + 300.0f);
        gKeys({GLFW_KEY_TAB});
        gKeys({GLFW_KEY_1});
        Vec2 gv3{};
        Vec2 gv2{};
        const bool gLocated = gridWs.SceneMeshVertexScreenPosition(gp, gridId, 3, gv3) &&
                              gridWs.SceneMeshVertexScreenPosition(gp, gridId, 2, gv2);
        gClick(gv3.x, gv3.y);
        gClick(gv2.x, gv2.y, true);
        const int gBaseHistory = gridWs.SceneHistoryIndex(gp);
        check(gridSaved && gLocated && gridWs.SceneMeshEditSelectedCount(gp) == 2,
              "connect test: two vertices that share no face are selected on a two-quad grid");
        gMove(gv3.x, gv3.y);
        gKeys({GLFW_KEY_J});
        const SceneMesh gConnected = gridWs.SceneObjectMesh(gp, gridId);
        bool gMidpoint = false;
        for (size_t i = 6; i < gConnected.vertices.size(); ++i) {
            const Vec3& v = gConnected.vertices[i];
            gMidpoint = gMidpoint ||
                        (std::fabs(v.x - 1.0f) < 1.0e-4f &&
                         std::fabs(v.y - 0.5f) < 1.0e-4f && std::fabs(v.z) < 1.0e-4f);
        }
        check(gConnected.vertices.size() == 7 && gConnected.polygons.size() == 4 &&
                  gMidpoint && SceneMeshValidPolygonCount(gConnected) == 4 &&
                  SceneMeshHasValidUVs(gConnected) &&
                  gridWs.SceneHistoryIndex(gp) == gBaseHistory + 1 &&
                  gridWs.SceneHistoryLabelAt(gp, gridWs.SceneHistoryIndex(gp)) ==
                      "连接顶点" &&
                  gridWs.SceneMeshEditSelectedCount(gp) == 3,
              "J between two vertices across a shared edge cuts both quads along the straight line, adds the shared-edge midpoint vertex and selects the path's three vertices");

        // ---- Coplanar faces still merge into one flat polygon --------------
        gKeys({GLFW_KEY_Z}, true);
        gKeys({GLFW_KEY_3});
        Vec2 gFirstFace{};
        Vec2 gSecondFace{};
        const bool gFacePointsLocated =
            gridWs.SceneMeshElementScreenPosition(gp, SceneMeshSelectMode::Face, 0,
                                                  gFirstFace) &&
            gridWs.SceneMeshElementScreenPosition(gp, SceneMeshSelectMode::Face, 1,
                                                  gSecondFace);
        gClick(gFirstFace.x, gFirstFace.y);
        gClick(gSecondFace.x, gSecondFace.y, true);
        gKeys({GLFW_KEY_X});
        const Rect gDissolveFaceItem = gridWs.SceneMeshDeleteMenuItemRect(gp, 1);
        if (gDissolveFaceItem.w > 1.0f) {
            gClick(gDissolveFaceItem.center().x, gDissolveFaceItem.center().y);
        }
        const SceneMesh gDissolvedFaces = gridWs.SceneObjectMesh(gp, gridId);
        check(gFacePointsLocated && gDissolvedFaces.polygons.size() == 1 &&
                  gDissolvedFaces.polygons[0].size() == 6 &&
                  SceneMeshValidPolygonCount(gDissolvedFaces) == 1 &&
                  SceneMeshHasValidUVs(gDissolvedFaces) &&
                  gridWs.SceneHistoryLabelAt(gp, gridWs.SceneHistoryIndex(gp)) ==
                      "融并面",
              "融并面 merges two coplanar neighbouring quads into one six-corner polygon");
    }

    // ---- Dissolve Edges on a boundary edge collapses the quad to a triangle -
    if (fontOk) {
        const std::filesystem::path quadPath = workRoot / L"knife-dissolve-quad.iscene";
        SceneDocument quadDoc;
        const int quadObject = quadDoc.AddCubeObject(quadDoc.RootCollection());
        SceneMesh quadMesh;
        quadMesh.vertices = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
                             {0.0f, 1.0f, 0.0f}};
        quadMesh.polygons = {{0, 1, 2, 3}};
        SceneMeshResetUVs(quadMesh);
        bool quadSaved = false;
        if (SceneObject* object = quadDoc.FindObject(quadObject);
            object && object->mesh.has_value()) {
            object->mesh = quadMesh;
            if (!object->meshRenderers.empty()) {
                object->meshRenderers.front().faces = {0};
            }
            quadSaved = quadDoc.SaveToFile(quadPath);
        }
        ShortcutManager quadShortcuts;
        EditorWorkspace quadWs(fonts, workRoot);
        quadWs.SetViewport(1280.0f, 800.0f, 1.0f);
        quadWs.SetTheme(MakeTheme(true));
        quadWs.SetShortcuts(&quadShortcuts);
        const int qp = quadWs.OpenSceneEditor(quadPath);
        UiInput qi;
        qi.time = 2700.0;
        qi.mouseX = 640.0f;
        qi.mouseY = 400.0f;
        (void)quadWs.Update(qi);
        double qt = 2700.0;
        const auto qMove = [&](float x, float y) {
            qi.mouseX = x;
            qi.mouseY = y;
            UiInput hover;
            hover.time = qt += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)quadWs.Update(hover);
        };
        const auto qClick = [&](float x, float y) {
            qMove(x, y);
            UiInput down;
            down.time = qt += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)quadWs.Update(down);
            UiInput up = down;
            up.time = qt += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)quadWs.Update(up);
        };
        const auto qKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = qt += 0.05;
            in.mouseX = qi.mouseX;
            in.mouseY = qi.mouseY;
            in.keys = std::move(keys);
            (void)quadWs.Update(in);
        };
        for (int i = 0; i < quadWs.OutlinerRowCount(qp); ++i) {
            if (!quadWs.OutlinerRowIsCollection(qp, i) &&
                quadWs.OutlinerRowName(qp, i) == "正方体") {
                const Rect row = quadWs.OutlinerRowRect(qp, i);
                qClick(row.center().x, row.center().y);
                break;
            }
        }
        const int quadId = quadWs.ActiveObjectId(qp);
        const Rect quadPanelRect = quadWs.PanelRect(qp);
        qMove(quadPanelRect.x + quadPanelRect.w * 0.27f, quadPanelRect.y + 300.0f);
        qKeys({GLFW_KEY_TAB});
        qKeys({GLFW_KEY_2});
        Vec2 qEdgeMid{};
        const bool qLocated =
            quadWs.SceneMeshElementScreenPosition(qp, SceneMeshSelectMode::Edge, 0, qEdgeMid);
        qClick(qEdgeMid.x, qEdgeMid.y);
        check(quadSaved && qLocated && quadWs.SceneMeshEditSelectedCount(qp) == 1,
              "dissolve test: one boundary edge of a single quad is selected");
        qMove(qEdgeMid.x, qEdgeMid.y);
        qKeys({GLFW_KEY_X});
        const Rect qDissolveItem = quadWs.SceneMeshDeleteMenuItemRect(qp, 1);
        if (qDissolveItem.w > 1.0f) {
            qClick(qDissolveItem.center().x, qDissolveItem.center().y);
        }
        const SceneMesh qDissolved = quadWs.SceneObjectMesh(qp, quadId);
        bool qMergedPosition = false;
        for (const Vec3& v : qDissolved.vertices) {
            qMergedPosition = qMergedPosition ||
                              (std::fabs(v.x - 0.5f) < 1.0e-4f &&
                               std::fabs(v.y) < 1.0e-4f && std::fabs(v.z) < 1.0e-4f);
        }
        check(qDissolved.vertices.size() == 3 && qDissolved.polygons.size() == 1 &&
                  qDissolved.polygons[0].size() == 3 && qMergedPosition &&
                  quadWs.SceneHistoryLabelAt(qp, quadWs.SceneHistoryIndex(qp)) ==
                      "融并边",
              "融并边 on a boundary edge collapses its two endpoints to their midpoint and turns the quad into a triangle, like Blender's Dissolve Edges");
    }
