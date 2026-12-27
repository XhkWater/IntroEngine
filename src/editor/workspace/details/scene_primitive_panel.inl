// Flat plane / circle / ring creation and the 顶点数 panel used by Circle and
// Ring.  The panel is modal to the scene workspace: the new object is added
// only after Enter or the 创建 button confirms a requested vertex count.
namespace {

int ParseScenePrimitiveVertexCount(const std::string& text, int fallback) {
    if (text.empty()) {
        return fallback;
    }
    long long value = 0;
    for (char digit : text) {
        if (digit < '0' || digit > '9') {
            return fallback;
        }
        value = value * 10 + static_cast<long long>(digit - '0');
        if (value > 100000) {
            return kSceneCircleMaxVertices;
        }
    }
    return static_cast<int>(std::clamp(
        value, static_cast<long long>(kSceneCircleMinVertices),
        static_cast<long long>(kSceneCircleMaxVertices)));
}

// Draws the shape that 创建 / Enter would insert, in its final local space at
// the world origin.  The circle preview is its translucent n-gon plus outline;
// the ring preview is the closed wire loop with a dot at every vertex.
void DrawScenePrimitivePreviewGeometry(DrawList& drawList, const ViewportCamera& camera,
                                       const SceneMesh& mesh, float scale, Color accent) {
    if (mesh.vertices.empty()) {
        return;
    }
    const float nearClip = 0.05f;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (polygon.size() < 3) {
            continue;
        }
        std::vector<Vec2> points;
        points.reserve(polygon.size());
        bool visible = true;
        for (uint32_t index : polygon) {
            if (index >= mesh.vertices.size()) {
                visible = false;
                break;
            }
            const Vec3 cameraPoint = ToCameraSpace(camera, mesh.vertices[index]);
            if (camera.perspective && cameraPoint.z < nearClip) {
                visible = false;
                break;
            }
            points.push_back(ProjectCameraPoint(camera, cameraPoint));
        }
        if (visible) {
            drawList.AddPolygonFan(points.data(), static_cast<int>(points.size()),
                                   WithAlpha(accent, 58));
        }
    }
    const Color lineColor = WithAlpha(accent, 240);
    const float lineWidth = std::max(1.6f, scale * 2.0f);
    for (const SceneMeshEdge& edge : SceneMeshEdges(mesh)) {
        if (edge.a >= mesh.vertices.size() || edge.b >= mesh.vertices.size()) {
            continue;
        }
        Vec2 a{};
        Vec2 b{};
        float depthA = 0.0f;
        float depthB = 0.0f;
        if (!ProjectSceneSegmentWithDepth(camera, mesh.vertices[edge.a],
                                          mesh.vertices[edge.b], a, b, depthA, depthB,
                                          nearClip)) {
            continue;
        }
        drawList.AddLine(a, b, lineWidth, lineColor);
    }
    // A wire ring is "points and lines": show the vertices while the count is
    // being edited so the live topology change is immediately visible.
    if (mesh.polygons.empty()) {
        const float dotRadius = std::max(2.0f, scale * 2.4f);
        for (const Vec3& vertex : mesh.vertices) {
            const Vec3 cameraPoint = ToCameraSpace(camera, vertex);
            if (camera.perspective && cameraPoint.z < nearClip) {
                continue;
            }
            drawList.AddCircle(ProjectCameraPoint(camera, cameraPoint), dotRadius, lineColor, 14);
        }
    }
}

} // namespace

std::string EditorWorkspace::ScenePrimitivePanelVertexText() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.text : std::string();
}

int EditorWorkspace::ScenePrimitivePanelVertexCount() const {
    if (!scenePrimitivePanel_.active) {
        return 0;
    }
    return ParseScenePrimitiveVertexCount(scenePrimitivePanel_.text,
                                          kSceneCircleDefaultVertices);
}

Rect EditorWorkspace::ScenePrimitivePanelRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.rect : Rect{};
}

Rect EditorWorkspace::ScenePrimitivePanelFieldRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.field : Rect{};
}

Rect EditorWorkspace::ScenePrimitivePanelMinusRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.minus : Rect{};
}

Rect EditorWorkspace::ScenePrimitivePanelPlusRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.plus : Rect{};
}

Rect EditorWorkspace::ScenePrimitivePanelCancelRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.cancel : Rect{};
}

Rect EditorWorkspace::ScenePrimitivePanelConfirmRect() const {
    return scenePrimitivePanel_.active ? scenePrimitivePanel_.confirm : Rect{};
}

const SceneMesh* EditorWorkspace::ScenePrimitivePanelPreviewMesh() const {
    return scenePrimitivePanel_.active ? &scenePrimitivePanel_.preview : nullptr;
}

void EditorWorkspace::RefreshScenePrimitivePanelPreview() {
    ScenePrimitivePanelState& state = scenePrimitivePanel_;
    if (!state.active) {
        return;
    }
    const int vertices = ScenePrimitivePanelVertexCount();
    state.preview = state.choice == 9 ? MakeCircleSceneMesh(vertices)
                                      : MakeRingSceneMesh(vertices);
}

void EditorWorkspace::LayoutScenePrimitivePanel() {
    ScenePrimitivePanelState& state = scenePrimitivePanel_;
    if (!state.active) {
        return;
    }
    const Panel* panel = FindPanel(state.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        CancelScenePrimitivePanel();
        return;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const float width = std::min(S(360.0f), std::max(S(240.0f), body.w - S(16.0f)));
    const float height = S(166.0f);
    // The 顶点数 panel sits in the bottom-left corner of the 3D viewport so the
    // live preview in the middle stays readable while the count is adjusted.
    const float margin = S(16.0f);
    const float minX = body.x + S(8.0f);
    const float minY = body.y + S(8.0f);
    const float x = std::clamp(body.x + margin, minX,
                               std::max(minX, body.right() - width - margin));
    const float y = std::clamp(body.bottom() - height - margin, minY,
                               std::max(minY, body.bottom() - height - margin));
    state.rect = {x, y, width, height};
    const float fieldY = state.rect.y + S(60.0f);
    const float fieldHeight = S(34.0f);
    state.field = {state.rect.x + S(92.0f), fieldY,
                   state.rect.w - S(92.0f) - S(58.0f), fieldHeight};
    state.minus = {state.field.x - S(34.0f), fieldY, S(28.0f), fieldHeight};
    state.plus = {state.field.right() + S(6.0f), fieldY, S(28.0f), fieldHeight};
    const float buttonY = state.rect.bottom() - S(50.0f);
    const float buttonWidth = std::min(S(112.0f), (state.rect.w - S(44.0f)) * 0.5f);
    state.cancel = {state.rect.x + S(16.0f), buttonY, buttonWidth, S(34.0f)};
    state.confirm = {state.rect.right() - S(16.0f) - buttonWidth, buttonY,
                     buttonWidth, S(34.0f)};
}

bool EditorWorkspace::OpenScenePrimitivePanel(Panel& panel, int collectionId, int choice) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || (choice != 9 && choice != 10)) {
        return false;
    }
    if (!panel.scene.doc.IsCollection(collectionId)) {
        collectionId = panel.scene.doc.RootCollection();
    }
    DismissActionMenu();
    if (sceneDeleteMenu_.open) {
        CloseSceneMeshDeleteMenu();
    }
    CancelScenePointerWrap();
    ScenePrimitivePanelState state;
    state.active = true;
    state.panelId = panel.id;
    state.collectionId = collectionId;
    state.choice = choice;
    state.text = std::to_string(kSceneCircleDefaultVertices);
    state.textSelected = true;
    scenePrimitivePanel_ = std::move(state);
    activePanelId_ = panel.id;
    RefreshScenePrimitivePanelPreview();
    LayoutScenePrimitivePanel();
    return scenePrimitivePanel_.active;
}

void EditorWorkspace::CancelScenePrimitivePanel() {
    scenePrimitivePanel_ = ScenePrimitivePanelState{};
}

void EditorWorkspace::StepScenePrimitivePanelVertexCount(int delta) {
    if (!scenePrimitivePanel_.active || delta == 0) {
        return;
    }
    const int current = ScenePrimitivePanelVertexCount();
    const int next = std::clamp(current + delta, kSceneCircleMinVertices,
                                kSceneCircleMaxVertices);
    scenePrimitivePanel_.text = std::to_string(next);
    scenePrimitivePanel_.textSelected = true;
    RefreshScenePrimitivePanelPreview();
}

bool EditorWorkspace::ConfirmScenePrimitivePanel() {
    if (!scenePrimitivePanel_.active) {
        return false;
    }
    Panel* panel = FindPanel(scenePrimitivePanel_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        CancelScenePrimitivePanel();
        return false;
    }
    const int collectionId = scenePrimitivePanel_.collectionId;
    const int choice = scenePrimitivePanel_.choice;
    const int vertices = ScenePrimitivePanelVertexCount();
    // Close the panel before adding: AddOutlinerObject records history and
    // refreshes the layout, and must not observe an active creation modal.
    CancelScenePrimitivePanel();
    const int id = AddOutlinerObject(*panel, collectionId, choice, vertices);
    return id >= 0;
}

void EditorWorkspace::UpdateScenePrimitivePanelInput(const UiInput& input) {
    if (!scenePrimitivePanel_.active) {
        return;
    }
    Panel* panel = FindPanel(scenePrimitivePanel_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        CancelScenePrimitivePanel();
        return;
    }
    LayoutScenePrimitivePanel();
    if (!scenePrimitivePanel_.active) {
        return;
    }
    ScenePrimitivePanelState& state = scenePrimitivePanel_;
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelScenePrimitivePanel();
        return;
    }
    if (input.mousePressed) {
        if (state.field.contains(mouseX_, mouseY_)) {
            state.textSelected = true;
            return;
        }
        if (state.minus.contains(mouseX_, mouseY_)) {
            StepScenePrimitivePanelVertexCount(-1);
            return;
        }
        if (state.plus.contains(mouseX_, mouseY_)) {
            StepScenePrimitivePanelVertexCount(1);
            return;
        }
        if (state.cancel.contains(mouseX_, mouseY_)) {
            CancelScenePrimitivePanel();
            return;
        }
        if (state.confirm.contains(mouseX_, mouseY_)) {
            (void)ConfirmScenePrimitivePanel();
            return;
        }
        if (!state.rect.contains(mouseX_, mouseY_)) {
            CancelScenePrimitivePanel();
            return;
        }
        // A press on the panel's title or empty padding only keeps it open.
        return;
    }
    if (input.mousePressedRight) {
        CancelScenePrimitivePanel();
        return;
    }

    const auto appendDigit = [&](char digit) {
        if (digit < '0' || digit > '9') {
            return;
        }
        if (state.textSelected) {
            state.text.clear();
            state.textSelected = false;
        }
        if (state.text.size() < 3) {
            state.text.push_back(digit);
        }
    };
    for (int key : input.keys) {
        if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            (void)ConfirmScenePrimitivePanel();
            return;
        }
        if (key == GLFW_KEY_UP || key == GLFW_KEY_KP_ADD || key == GLFW_KEY_EQUAL) {
            StepScenePrimitivePanelVertexCount(1);
        } else if (key == GLFW_KEY_DOWN || key == GLFW_KEY_KP_SUBTRACT ||
                   key == GLFW_KEY_MINUS) {
            StepScenePrimitivePanelVertexCount(-1);
        } else if (key == GLFW_KEY_BACKSPACE) {
            if (state.textSelected) {
                state.text.clear();
                state.textSelected = false;
            } else if (!state.text.empty()) {
                state.text.pop_back();
            }
        } else if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
            appendDigit(static_cast<char>('0' + (key - GLFW_KEY_0)));
        } else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
            appendDigit(static_cast<char>('0' + (key - GLFW_KEY_KP_0)));
        }
    }
    // Prefer real text events when both callbacks arrive for the same digit.
    // Synthetic tests send key codes only, which the loop above already handled.
    if (!input.chars.empty()) {
        for (uint32_t codepoint : input.chars) {
            if (codepoint >= '0' && codepoint <= '9') {
                appendDigit(static_cast<char>(codepoint));
            }
        }
    }
    RefreshScenePrimitivePanelPreview();
}

void EditorWorkspace::DrawScenePrimitivePanel(DrawList& drawList, const Panel& panel) {
    if (!scenePrimitivePanel_.active || scenePrimitivePanel_.panelId != panel.id) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const ScenePrimitivePanelState& state = scenePrimitivePanel_;
    const Rect& rect = state.rect;
    if (rect.w <= 1.0f || rect.h <= 1.0f || body.w <= 1.0f) {
        return;
    }
    const bool circle = state.choice == 9;
    // Dim only the geometry viewport; the modal itself sits above it.
    drawList.AddRect(body, Color{0, 0, 0, 82});
    {
        const ViewportCamera camera = BuildViewportCamera(panel.view, body);
        DrawScenePrimitivePreviewGeometry(drawList, camera, state.preview, scale_, theme_.accent);
    }
    drawList.AddRoundedRect({rect.x + S(3.0f), rect.y + S(7.0f), rect.w, rect.h},
                            S(12.0f), Color{0, 0, 0, 95});
    drawList.AddRoundedRect(rect, S(12.0f), theme_.menuBg);
    drawList.AddRoundedRectOutline(rect, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.menuBorder);

    const int titlePx = Px(14.0f);
    const int labelPx = Px(12.5f);
    const int hintPx = Px(10.5f);
    drawList.AddText(fonts_, rect.x + S(16.0f),
                     BaselineInRect({rect.x + S(16.0f), rect.y + S(12.0f),
                                     rect.w - S(32.0f), S(26.0f)},
                                    kFaceBold, titlePx),
                     circle ? "创建圆形" : "创建圆环", kFaceBold, titlePx, theme_.text);
    drawList.AddText(fonts_, rect.x + S(16.0f),
                     BaselineInRect({rect.x + S(16.0f), rect.y + S(34.0f),
                                     rect.w - S(32.0f), S(20.0f)},
                                    kFaceRegular, hintPx),
                     "设置顶点数（3 至 512），4 个顶点为正方形", kFaceRegular, hintPx,
                     theme_.textDim);
    drawList.AddText(fonts_, rect.x + S(16.0f),
                     BaselineInRect({rect.x + S(16.0f), state.field.y, S(72.0f),
                                     state.field.h},
                                    kFaceRegular, labelPx),
                     "顶点数", kFaceRegular, labelPx, theme_.textDim);

    auto drawStepButton = [&](const Rect& button, const char* label) {
        const bool hovered = button.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(button, S(6.0f), hovered ? theme_.menuHover : theme_.fieldBg);
        drawList.AddRoundedRectOutline(button, S(6.0f), std::max(1.0f, S(1.0f)),
                                       theme_.fieldBorder);
        const int px = Px(17.0f);
        const float width = fonts_.Measure(label, kFaceBold, px);
        drawList.AddText(fonts_, button.center().x - width * 0.5f,
                         BaselineInRect(button, kFaceBold, px), label, kFaceBold, px,
                         theme_.text);
    };
    drawStepButton(state.minus, "-");
    drawStepButton(state.plus, "+");

    drawList.AddRoundedRect(state.field, S(7.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(state.field, S(7.0f), std::max(1.0f, S(1.0f)),
                                   state.textSelected ? theme_.fieldBorderFocus
                                                      : theme_.fieldBorder);
    const std::string shown =
        state.text.empty() ? std::string("输入顶点数") : state.text;
    const int valuePx = Px(15.0f);
    const float valueWidth = fonts_.Measure(shown, kFaceBold, valuePx);
    drawList.AddText(fonts_, state.field.center().x - valueWidth * 0.5f,
                     BaselineInRect(state.field, kFaceBold, valuePx), shown, kFaceBold,
                     valuePx, state.text.empty() ? theme_.textFaint : theme_.text);

    auto drawActionButton = [&](const Rect& button, const char* label, bool primary) {
        const bool hovered = button.contains(mouseX_, mouseY_);
        const Color fill = primary
                               ? (hovered ? theme_.accentHover : theme_.accent)
                               : (hovered ? theme_.menuHover : theme_.fieldBg);
        const Color border = primary ? theme_.accent : theme_.fieldBorder;
        const Color textColor = primary ? theme_.accentText : theme_.text;
        drawList.AddRoundedRect(button, S(7.0f), fill);
        drawList.AddRoundedRectOutline(button, S(7.0f), std::max(1.0f, S(1.0f)), border);
        const int px = Px(12.5f);
        const float width = fonts_.Measure(label, kFaceBold, px);
        drawList.AddText(fonts_, button.center().x - width * 0.5f,
                         BaselineInRect(button, kFaceBold, px), label, kFaceBold, px,
                         textColor);
    };
    drawActionButton(state.cancel, "取消", false);
    drawActionButton(state.confirm, "创建", true);
}
