// Flat plane / circle / ring creation and the 顶点数 HUD used by Circle and
// Ring.  The HUD is a single bottom-left line in the style of the G / R / S
// numeric bar; the live preview updates as the count changes and the object is
// added only after Enter / LMB confirms it (Esc / RMB cancels).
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
    if (!scenePrimitivePanel_.active) {
        return {};
    }
    const Panel* panel = FindPanel(scenePrimitivePanel_.panelId);
    return panel && panel->type == PanelType::SceneEditor ? ScenePrimitivePanelHudRect(*panel)
                                                           : Rect{};
}

std::string EditorWorkspace::ScenePrimitivePanelHudText() const {
    if (!scenePrimitivePanel_.active) {
        return {};
    }
    const ScenePrimitivePanelState& state = scenePrimitivePanel_;
    std::string status = state.choice == 9
                             ? Tr("创建圆形")
                             : (state.choice == 10 ? Tr("创建圆环")
                                                   : Tr("创建圆锥（底部顶点数）"));
    status += std::string(Tr("   顶点数 ")) + std::to_string(ScenePrimitivePanelVertexCount());
    if (!state.text.empty()) {
        const int size = static_cast<int>(state.text.size());
        const int caret = state.textSelected
                              ? size
                              : std::clamp(state.textCursor, 0, size);
        const std::string shown = state.text.substr(0, static_cast<size_t>(caret)) +
                                  "|" +
                                  state.text.substr(static_cast<size_t>(caret));
        status += std::string(Tr("   输入: ")) + shown;
    }
    status +=
        Tr("   Enter/LMB 确认 · Esc/RMB 取消 · ↑/↓ 或滚轮调整 · ←/→ 移动光标 · 数字键输入顶点数");
    return status;
}

Rect EditorWorkspace::ScenePrimitivePanelHudRect(const Panel& panel) const {
    if (!scenePrimitivePanel_.active || scenePrimitivePanel_.panelId != panel.id) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return {};
    }
    const std::string status = ScenePrimitivePanelHudText();
    const int hudPx = Px(13.0f);
    const float textWidth = fonts_.Measure(status, kFaceRegular, hudPx);
    return {body.x + S(12.0f), body.bottom() - S(46.0f),
            std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
            S(32.0f)};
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
    if (state.choice == 9) {
        state.preview = MakeCircleSceneMesh(vertices);
    } else if (state.choice == 10) {
        state.preview = MakeRingSceneMesh(vertices);
    } else {
        state.preview = MakeConeSceneMesh(vertices);
    }
}

bool EditorWorkspace::OpenScenePrimitivePanel(Panel& panel, int collectionId, int choice) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || (choice != 9 && choice != 10 && choice != 19)) {
        return false;
    }
    if (!panel.scene.doc.IsCollection(collectionId)) {
        collectionId = panel.scene.doc.RootCollection();
    }
    DismissActionMenu();
    if (sceneDeleteMenu_.open) {
        CloseSceneMeshDeleteMenu();
    }
    if (sceneSeparateMenu_.open) {
        CloseSceneMeshSeparateMenu();
    }
    CancelScenePointerWrap();
    ScenePrimitivePanelState state;
    state.active = true;
    state.panelId = panel.id;
    state.collectionId = collectionId;
    state.choice = choice;
    state.text = std::to_string(kSceneCircleDefaultVertices);
    state.textSelected = true;
    state.textCursor = static_cast<int>(state.text.size());
    scenePrimitivePanel_ = std::move(state);
    activePanelId_ = panel.id;
    RefreshScenePrimitivePanelPreview();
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
    scenePrimitivePanel_.textCursor =
        static_cast<int>(scenePrimitivePanel_.text.size());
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
    // Close the HUD before adding: AddOutlinerObject records history and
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
    ScenePrimitivePanelState& state = scenePrimitivePanel_;
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelScenePrimitivePanel();
        return;
    }
    if (input.mousePressedRight) {
        CancelScenePrimitivePanel();
        return;
    }
    // Like the G / R / S bar, left click confirms anywhere in the viewport.
    if (input.mousePressed) {
        (void)ConfirmScenePrimitivePanel();
        return;
    }
    if (!input.ctrl && !input.alt && std::fabs(input.scrollY) > 0.0001f) {
        StepScenePrimitivePanelVertexCount(input.scrollY > 0.0f ? 1 : -1);
    }

    const auto clampCursor = [&]() {
        state.textCursor =
            std::clamp(state.textCursor, 0, static_cast<int>(state.text.size()));
    };
    const auto appendDigit = [&](char digit) {
        if (digit < '0' || digit > '9') {
            return;
        }
        if (state.textSelected) {
            state.text.clear();
            state.textSelected = false;
            state.textCursor = 0;
        }
        if (state.text.size() < 3) {
            clampCursor();
            state.text.insert(state.text.begin() + state.textCursor, digit);
            ++state.textCursor;
        }
    };
    // A real key press delivers both a key code and a text event (possibly in
    // adjacent frames). Prefer the text stream whenever this frame has one so
    // a quick tap of "1" never gets appended twice; key codes are only the
    // fallback for synthetic / keypad input with no character event (keypad
    // digits still produce text, so this also keeps one digit per tap).
    const bool hasTextInput = !input.chars.empty();
    const auto appendFromKey = [&](int key) {
        if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
            appendDigit(static_cast<char>('0' + (key - GLFW_KEY_0)));
        } else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
            appendDigit(static_cast<char>('0' + (key - GLFW_KEY_KP_0)));
        }
    };
    bool handledDigitThisFrame = hasTextInput;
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
        } else if (key == GLFW_KEY_LEFT) {
            if (state.textSelected) {
                state.textSelected = false;
                state.textCursor = 0;
            } else {
                clampCursor();
                state.textCursor = std::max(0, state.textCursor - 1);
            }
        } else if (key == GLFW_KEY_RIGHT) {
            if (state.textSelected) {
                state.textSelected = false;
                state.textCursor = static_cast<int>(state.text.size());
            } else {
                clampCursor();
                state.textCursor =
                    std::min(static_cast<int>(state.text.size()), state.textCursor + 1);
            }
        } else if (key == GLFW_KEY_HOME) {
            state.textSelected = false;
            state.textCursor = 0;
        } else if (key == GLFW_KEY_END) {
            state.textSelected = false;
            state.textCursor = static_cast<int>(state.text.size());
        } else if (key == GLFW_KEY_BACKSPACE) {
            if (state.textSelected) {
                state.text.clear();
                state.textSelected = false;
                state.textCursor = 0;
            } else {
                clampCursor();
                if (state.textCursor > 0) {
                    state.text.erase(state.text.begin() + state.textCursor - 1);
                    --state.textCursor;
                }
            }
        } else if (key == GLFW_KEY_DELETE) {
            if (state.textSelected) {
                state.text.clear();
                state.textSelected = false;
                state.textCursor = 0;
            } else {
                clampCursor();
                if (state.textCursor < static_cast<int>(state.text.size())) {
                    state.text.erase(state.text.begin() + state.textCursor);
                }
            }
        } else if (!hasTextInput &&
                   (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)) {
            appendFromKey(key);
        } else if (!handledDigitThisFrame &&
                   key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
            appendFromKey(key);
        }
    }
    if (hasTextInput) {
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
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    const ScenePrimitivePanelState& state = scenePrimitivePanel_;
    {
        const ViewportCamera camera = BuildViewportCamera(panel.view, body);
        DrawScenePrimitivePreviewGeometry(drawList, camera, state.preview, scale_, theme_.accent);
    }
    const Rect hud = ScenePrimitivePanelHudRect(panel);
    if (hud.w <= 1.0f || hud.h <= 1.0f) {
        return;
    }
    // Same bottom bar as the G / R / S numeric HUD: dark rounded strip with an
    // accent hairline, identical font and padding.
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x1C, 0x1C, 0x22, 235});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 220));
    const int hudPx = Px(13.0f);
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kFaceRegular, hudPx),
                               ScenePrimitivePanelHudText(), kFaceRegular, hudPx,
                               Color{0xF4, 0xF5, 0xF8, 255}, hud.w - S(24.0f));
}
