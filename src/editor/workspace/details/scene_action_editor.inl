// Blender-style action editor docked below the scene editor.  It edits
// per-object transform keyframes (9 channels: position / rotation / scale
// XYZ) at 24 fps, with a draggable top edge, a slim collapsed bar and a
// play / pause + insert-keyframe header.  All state is transient per panel;
// keyframes are not serialized into the scene file.
namespace {

constexpr int kSceneActionFps = 24;
constexpr int kSceneActionChannelCount = 9;
constexpr float kSceneActionMaxFrame = 120.0f;

struct SceneActionLayoutRects {
    Rect dock{};
    Rect header{};
    Rect playButton{};
    Rect keyButton{};
    Rect list{};
    Rect timeline{};
    Rect ruler{};
    Rect objectRow{};
    Rect channelRows[kSceneActionChannelCount]{};
    float rowHeight = 0.0f;
    bool collapsed = false;
    bool valid = false;
};

SceneActionLayoutRects ComputeSceneActionLayout(const Rect& dock, float s, bool collapsed) {
    SceneActionLayoutRects r{};
    r.dock = dock;
    r.collapsed = collapsed;
    if (dock.w <= s * 8.0f || dock.h <= s * 4.0f) {
        return r;
    }
    r.valid = true;
    r.header = {dock.x, dock.y, dock.w, collapsed ? dock.h : std::min(s * 28.0f, dock.h)};
    const float btnH = std::min(s * 20.0f, std::max(s * 14.0f, r.header.h - s * 6.0f));
    const float btnY = r.header.y + (r.header.h - btnH) * 0.5f;
    const float keyW = std::min(s * 74.0f, r.header.w * 0.3f);
    const float playW = std::min(s * 48.0f, r.header.w * 0.22f);
    r.keyButton = {r.header.right() - s * 8.0f - keyW, btnY, keyW, btnH};
    r.playButton = {r.keyButton.x - s * 6.0f - playW, btnY, playW, btnH};
    if (collapsed) {
        return r;
    }
    const float bodyTop = r.header.bottom();
    const float bodyH = std::max(0.0f, dock.bottom() - bodyTop);
    if (bodyH <= 1.0f) {
        return r;
    }
    const float listW = std::min(s * 170.0f, std::max(s * 96.0f, dock.w * 0.24f));
    r.list = {dock.x, bodyTop, std::min(listW, dock.w), bodyH};
    r.timeline = {r.list.right(), bodyTop, std::max(0.0f, dock.w - r.list.w), bodyH};
    r.rowHeight = std::max(1.0f, std::min(s * 22.0f, bodyH / 10.0f));
    r.objectRow = {r.list.x, bodyTop, r.list.w, r.rowHeight};
    for (int i = 0; i < kSceneActionChannelCount; ++i) {
        r.channelRows[i] = {r.list.x, bodyTop + r.rowHeight * static_cast<float>(i + 1),
                            r.list.w, r.rowHeight};
    }
    const float rulerH = std::min(s * 18.0f, r.timeline.h);
    r.ruler = {r.timeline.x, r.timeline.y, r.timeline.w, rulerH};
    return r;
}

float SceneActionTimelineX(const Rect& timeline, double frame) {
    if (timeline.w <= 0.0f) {
        return timeline.x;
    }
    const double clamped = std::clamp(frame, 0.0, static_cast<double>(kSceneActionMaxFrame));
    return timeline.x +
           static_cast<float>(clamped / kSceneActionMaxFrame) * timeline.w;
}

double SceneActionFrameAtX(const Rect& timeline, float x) {
    if (timeline.w <= 0.0f) {
        return 0.0;
    }
    const float t = std::clamp((x - timeline.x) / timeline.w, 0.0f, 1.0f);
    return static_cast<double>(t) * kSceneActionMaxFrame;
}

void DrawSceneActionDiamond(DrawList& drawList, Vec2 center, float half, Color color) {
    const Vec2 points[4] = {
        {center.x, center.y - half},
        {center.x + half, center.y},
        {center.x, center.y + half},
        {center.x - half, center.y},
    };
    drawList.AddPolygonFan(points, 4, color);
}

template <typename Key>
bool SampleSceneActionChannel(const std::vector<Key>& keys, double frame, float& out) {
    if (keys.empty()) {
        return false;
    }
    if (frame <= static_cast<double>(keys.front().frame)) {
        out = keys.front().value;
        return true;
    }
    if (frame >= static_cast<double>(keys.back().frame)) {
        out = keys.back().value;
        return true;
    }
    for (size_t i = 1; i < keys.size(); ++i) {
        if (frame <= static_cast<double>(keys[i].frame)) {
            const Key& a = keys[i - 1];
            const Key& b = keys[i];
            const float span = static_cast<float>(b.frame - a.frame);
            const float t = span > 0.0f
                                ? static_cast<float>(frame - static_cast<double>(a.frame)) / span
                                : 0.0f;
            out = a.value + (b.value - a.value) * t;
            return true;
        }
    }
    out = keys.back().value;
    return true;
}

} // namespace

Rect EditorWorkspace::SceneActionRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? SceneActionDockRect(*panel) : Rect{};
}

Rect EditorWorkspace::SceneActionSplitterRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const Rect dock = SceneActionDockRect(*panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return {};
    }
    const float thickness = S(8.0f);
    return {dock.x, dock.y - thickness * 0.5f, dock.w, thickness};
}

bool EditorWorkspace::SceneActionCollapsed(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->sceneAction.collapsed;
}

double EditorWorkspace::SceneActionPlayhead(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->sceneAction.playhead : 0.0;
}

int EditorWorkspace::SceneActionKeyframeCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0;
    }
    int count = 0;
    for (const auto& entry : panel->sceneAction.tracks) {
        for (const auto& keys : entry.second) {
            count += static_cast<int>(keys.size());
        }
    }
    return count;
}

bool EditorWorkspace::SceneActionPlaying(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->sceneAction.playing;
}

float EditorWorkspace::SceneActionDockHeight(const Panel& panel) const {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return 0.0f;
    }
    const float top = panel.headerRect.bottom();
    const float rawH = std::max(0.0f, panel.rect.bottom() - top);
    if (rawH <= S(40.0f)) {
        return 0.0f;
    }
    if (panel.sceneAction.collapsed) {
        return std::min(S(26.0f), rawH * 0.5f);
    }
    const float minH = std::min(S(110.0f), rawH * 0.5f);
    const float maxH = std::max(minH, rawH * 0.7f);
    return std::clamp(rawH * panel.sceneAction.ratio, minH, maxH);
}

Rect EditorWorkspace::SceneActionDockRect(const Panel& panel) const {
    const float h = SceneActionDockHeight(panel);
    if (h <= 0.0f) {
        return {};
    }
    return {panel.rect.x, panel.rect.bottom() - h, panel.rect.w, h};
}

Rect EditorWorkspace::SceneActionSplitterRect(const Panel& panel) const {
    const Rect dock = SceneActionDockRect(panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return {};
    }
    const float thickness = S(8.0f);
    return {dock.x, dock.y - thickness * 0.5f, dock.w, thickness};
}

int EditorWorkspace::SceneActionSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
            !panel->scene.loaded) {
            continue;
        }
        const Rect hit = SceneActionSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneActionSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneActionSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        activeSceneActionSplitter_ = SceneSideSplitterState{};
        return;
    }
    const float rawTop = panel->headerRect.bottom();
    const float rawH = std::max(0.0f, panel->rect.bottom() - rawTop);
    if (rawH <= S(40.0f)) {
        return;
    }
    const float dockTop = input.mouseY - activeSceneActionSplitter_.grabOffset;
    const float desiredH = panel->rect.bottom() - dockTop;
    // Dragging the edge down past the collapse threshold hides the dock into a
    // slim bottom bar; dragging up again restores the last expanded height.
    if (desiredH < S(56.0f)) {
        panel->sceneAction.collapsed = true;
        panel->sceneAction.playing = false;
        panel->sceneAction.scrubbing = false;
        return;
    }
    panel->sceneAction.collapsed = false;
    const float minH = std::min(S(110.0f), rawH * 0.5f);
    const float maxH = std::max(minH, rawH * 0.7f);
    panel->sceneAction.ratio = std::clamp(desiredH, minH, maxH) / rawH;
}

void EditorWorkspace::ApplySceneActionAnimation(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    bool changed = false;
    for (const auto& entry : action.tracks) {
        SceneObject* object = panel.scene.doc.FindObject(entry.first);
        if (!object) {
            continue;
        }
        float values[kSceneActionChannelCount]{};
        bool has[kSceneActionChannelCount]{};
        for (int c = 0; c < kSceneActionChannelCount; ++c) {
            has[c] = SampleSceneActionChannel(entry.second[c], action.playhead, values[c]);
        }
        const auto applyVector = [&](int base, Vec3& vector) {
            float* components[3] = {&vector.x, &vector.y, &vector.z};
            for (int i = 0; i < 3; ++i) {
                if (!has[base + i]) {
                    continue;
                }
                if (*components[i] != values[base + i]) {
                    *components[i] = values[base + i];
                    changed = true;
                }
            }
        };
        applyVector(0, object->transform.position);
        applyVector(3, object->transform.rotation);
        applyVector(6, object->transform.scale);
    }
    if (changed) {
        MarkSceneDirty(panel);
    }
}

void EditorWorkspace::UpdateSceneActionPlayback(double time) {
    for (auto& panelPtr : panels_) {
        Panel& panel = *panelPtr;
        if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
            panel.sceneAction.playing = false;
            panel.sceneAction.scrubbing = false;
            continue;
        }
        SceneActionState& action = panel.sceneAction;
        if (!action.playing || action.scrubbing) {
            action.lastPlayTime = -1.0;
            continue;
        }
        if (action.lastPlayTime < 0.0) {
            action.lastPlayTime = time;
        }
        double dt = time - action.lastPlayTime;
        action.lastPlayTime = time;
        dt = std::clamp(dt, 0.0, 0.25);
        int highestFrame = 0;
        for (const auto& entry : action.tracks) {
            for (const auto& keys : entry.second) {
                if (!keys.empty()) {
                    highestFrame = std::max(highestFrame, keys.back().frame);
                }
            }
        }
        const double loopEnd = static_cast<double>(std::max(48, highestFrame));
        action.playhead += dt * static_cast<double>(kSceneActionFps);
        if (action.playhead > loopEnd) {
            action.playhead = std::fmod(action.playhead, loopEnd + 1.0);
        }
        ApplySceneActionAnimation(panel);
    }
}

void EditorWorkspace::InsertSceneActionKeyframes(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneObject* object = panel.scene.doc.FindObject(panel.scene.activeObject);
    if (!object) {
        return;
    }
    const int frame = static_cast<int>(
        std::llround(std::max(0.0, std::min(panel.sceneAction.playhead,
                                               static_cast<double>(kSceneActionMaxFrame)))));
    const Vec3& p = object->transform.position;
    const Vec3& r = object->transform.rotation;
    const Vec3& s = object->transform.scale;
    const float values[kSceneActionChannelCount] = {p.x, p.y, p.z, r.x, r.y, r.z,
                                                    s.x, s.y, s.z};
    auto& channels = panel.sceneAction.tracks[object->id];
    const int selected = panel.sceneAction.selectedChannel;
    for (int c = 0; c < kSceneActionChannelCount; ++c) {
        if (selected >= 0 && c != selected) {
            continue;
        }
        auto& keys = channels[c];
        auto it = std::lower_bound(
            keys.begin(), keys.end(), frame,
            [](const SceneActionKeyframe& key, int value) { return key.frame < value; });
        if (it != keys.end() && it->frame == frame) {
            it->value = values[c];
        } else {
            keys.insert(it, SceneActionKeyframe{frame, values[c]});
        }
    }
    MarkSceneDirty(panel);
}

bool EditorWorkspace::HandleSceneActionKeys(const UiInput& input) {
    if (input.ctrl || input.alt || press_.kind != PressKind::None || input.mousePressed ||
        input.mousePressedRight || draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
        outlinerDragPanelId_ >= 0 || activeSplitter_.node != nullptr ||
        activeSceneSplitter_.panelId >= 0 || activeSceneSideSplitter_.panelId >= 0 ||
        activeSceneUvSplitter_.panelId >= 0 || activeSceneActionSplitter_.panelId >= 0) {
        return false;
    }
    Panel* panel = nullptr;
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::SceneEditor && hovered->scene.loaded) {
            const Rect dock = SceneActionDockRect(*hovered);
            if (dock.w > 0.0f && dock.contains(mouseX_, mouseY_)) {
                panel = hovered;
            }
        }
    }
    if (!panel) {
        panel = FindPanel(activePanelId_);
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    if (ContainsKey(input, GLFW_KEY_SPACE)) {
        action.playing = !action.playing;
        action.lastPlayTime = -1.0;
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_K)) {
        action.playing = false;
        action.lastPlayTime = -1.0;
        InsertSceneActionKeyframes(*panel);
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_LEFT) || ContainsKey(input, GLFW_KEY_RIGHT)) {
        const double step = input.shift ? 6.0 : 1.0;
        const double delta = ContainsKey(input, GLFW_KEY_RIGHT) ? step : -step;
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.playhead = std::clamp(action.playhead + delta, 0.0,
                                     static_cast<double>(kSceneActionMaxFrame));
        ApplySceneActionAnimation(*panel);
        return true;
    }
    return false;
}

void EditorWorkspace::HandleSceneActionPress(Panel& panel, const UiInput& input) {
    (void)input;
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    const SceneActionLayoutRects layout =
        ComputeSceneActionLayout(SceneActionDockRect(panel), scale_, action.collapsed);
    if (!layout.valid) {
        return;
    }
    if (action.collapsed) {
        action.collapsed = false;
        return;
    }
    if (layout.playButton.contains(mouseX_, mouseY_)) {
        action.playing = !action.playing;
        action.lastPlayTime = -1.0;
        return;
    }
    if (layout.keyButton.contains(mouseX_, mouseY_)) {
        action.playing = false;
        InsertSceneActionKeyframes(panel);
        return;
    }
    if (layout.objectRow.contains(mouseX_, mouseY_)) {
        action.selectedChannel = -1;
        return;
    }
    for (int i = 0; i < kSceneActionChannelCount; ++i) {
        if (layout.channelRows[i].h > 0.0f &&
            layout.channelRows[i].contains(mouseX_, mouseY_)) {
            action.selectedChannel = i;
            return;
        }
    }
    if (layout.timeline.w > 0.0f && layout.timeline.contains(mouseX_, mouseY_)) {
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.scrubbing = true;
        action.playhead = SceneActionFrameAtX(layout.timeline, mouseX_);
        ApplySceneActionAnimation(panel);
    }
}

void EditorWorkspace::DrawSceneActionEditor(DrawList& drawList, Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    const Rect dock = SceneActionDockRect(panel);
    if (dock.w <= 0.0f || dock.h <= 0.0f) {
        return;
    }
    SceneActionState& action = panel.sceneAction;
    const SceneActionLayoutRects layout =
        ComputeSceneActionLayout(dock, scale_, action.collapsed);
    if (!layout.valid) {
        return;
    }
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const auto& channels =
        activeObject ? action.tracks.find(activeObject->id) : action.tracks.end();
    const int currentFrame =
        static_cast<int>(std::llround(std::clamp(action.playhead, 0.0,
                                                 static_cast<double>(kSceneActionMaxFrame))));
    const bool mouseInDock = dock.contains(mouseX_, mouseY_) && modal_.kind == ModalKind::None &&
                             !actionMenu_.open;

    // Dock background, header strip and top divider.
    drawList.AddRect(dock, theme_.contentBg);
    drawList.AddRect(layout.header, theme_.navBg);
    drawList.AddRect({dock.x, dock.y, dock.w, std::max(1.0f, S(1.0f))}, theme_.divider);

    // Header title with the active object name and current frame.
    const int titlePx = Px(12.0f);
    std::string title = "动作编辑器";
    if (action.collapsed) {
        title += "  ·  点击展开";
        if (activeObject) {
            title += "  ·  " + activeObject->name;
        }
    } else if (activeObject) {
        title += "  ·  " + activeObject->name + "  ·  帧 " + std::to_string(currentFrame);
    } else {
        title += "  ·  未选择物体";
    }
    const float titleX = layout.header.x + S(10.0f);
    const float titleRight = std::max(titleX + S(16.0f), layout.playButton.x - S(8.0f));
    drawList.AddTextEllipsized(fonts_, titleX,
                               BaselineInRect(layout.header, kFaceBold, titlePx), title,
                               kFaceBold, titlePx, theme_.text, titleRight - titleX);

    // Header buttons: play / pause and insert keyframe.
    const auto drawHeaderButton = [&](const Rect& rect, const std::string& label, bool active,
                                      bool hot) {
        if (rect.w <= 1.0f || rect.h <= 1.0f) {
            return;
        }
        const Color bg = active ? WithAlpha(theme_.accent, 235)
                                : (hot ? theme_.menuHover : theme_.fieldBg);
        drawList.AddRoundedRect(rect, S(5.0f), bg);
        drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                       active ? theme_.accent : theme_.fieldBorder);
        const int px = Px(10.0f);
        const float textW =
            std::min(fonts_.Measure(label, kFaceBold, px), rect.w - S(8.0f));
        if (textW > 0.0f) {
            drawList.AddTextEllipsized(
                fonts_, rect.center().x - textW * 0.5f, BaselineInRect(rect, kFaceBold, px),
                label, kFaceBold, px, active ? theme_.accentText : theme_.text,
                rect.w - S(8.0f));
        }
    };
    drawHeaderButton(layout.playButton, action.playing ? "暂停" : "播放", action.playing,
                     mouseInDock && layout.playButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.keyButton, "关键帧", false,
                     mouseInDock && layout.keyButton.contains(mouseX_, mouseY_));

    // Splitter highlight on the dock's top edge.
    if (activeSceneActionSplitter_.panelId == panel.id ||
        hoverSceneActionSplitterPanelId_ == panel.id) {
        const bool active = activeSceneActionSplitter_.panelId == panel.id;
        const float lineH = active ? S(2.0f) : S(1.5f);
        drawList.AddRect({dock.x, dock.y - lineH * 0.5f, dock.w, lineH},
                         WithAlpha(theme_.accent, active ? 255 : 180));
    }

    if (action.collapsed || layout.timeline.w <= 1.0f || layout.timeline.h <= 1.0f) {
        return;
    }

    // Left channel list and right timeline backgrounds.
    drawList.AddRect(layout.list, theme_.contentBg);
    drawList.AddRect(layout.timeline, theme_.editorBg);
    drawList.AddRect({layout.timeline.x, layout.timeline.y, std::max(1.0f, S(1.0f)),
                      layout.timeline.h},
                     theme_.divider);
    drawList.AddRect({dock.x, layout.header.bottom(), dock.w,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);

    const float rowH = layout.rowHeight;
    const int rowPx = Px(10.0f);

    // Object row (selects all channels).
    const bool objectRowSelected = action.selectedChannel < 0;
    if (objectRowSelected) {
        drawList.AddRect(layout.objectRow, theme_.rowHover);
    } else if (mouseInDock && layout.objectRow.contains(mouseX_, mouseY_)) {
        drawList.AddRect(layout.objectRow, WithAlpha(theme_.rowHover, 140));
    }
    drawList.AddRect({layout.objectRow.x, layout.objectRow.y, S(2.0f), layout.objectRow.h},
                     objectRowSelected ? theme_.accent : WithAlpha(theme_.accent, 90));
    drawList.AddTextEllipsized(
        fonts_, layout.objectRow.x + S(10.0f),
        BaselineInRect(layout.objectRow, kFaceBold, rowPx),
        activeObject ? activeObject->name : std::string("未选择物体"), kFaceBold, rowPx,
        activeObject ? theme_.text : theme_.textFaint, layout.objectRow.w - S(18.0f));

    // Nine transform channel rows.
    static const char* kChannelLabels[kSceneActionChannelCount] = {
        "位置 X", "位置 Y", "位置 Z", "旋转 X", "旋转 Y", "旋转 Z", "缩放 X", "缩放 Y", "缩放 Z",
    };
    for (int i = 0; i < kSceneActionChannelCount; ++i) {
        const Rect& row = layout.channelRows[i];
        if (row.h <= 0.5f) {
            continue;
        }
        const bool selected = action.selectedChannel == i;
        if (selected) {
            drawList.AddRect(row, WithAlpha(theme_.accent, 46));
            drawList.AddRect({row.x, row.y, S(2.0f), row.h}, theme_.accent);
        } else if (mouseInDock && row.contains(mouseX_, mouseY_)) {
            drawList.AddRect(row, WithAlpha(theme_.rowHover, 150));
        }
        const Color labelColor = selected ? theme_.accent
                                          : (activeObject ? theme_.textDim : theme_.textFaint);
        drawList.AddTextEllipsized(fonts_, row.x + S(14.0f),
                                   BaselineInRect(row, kFaceRegular, rowPx),
                                   kChannelLabels[i], kFaceRegular, rowPx, labelColor,
                                   row.w - S(36.0f));
        // Small diamond indicator when this channel holds a key at the playhead.
        if (activeObject && channels != action.tracks.end()) {
            const auto& keys = channels->second[i];
            const bool onKey = std::any_of(
                keys.begin(), keys.end(),
                [&](const SceneActionKeyframe& key) { return key.frame == currentFrame; });
            if (onKey) {
                const Color dotColor{0xE8, 0xB3, 0x4D, 255};
                DrawSceneActionDiamond(drawList,
                                       {row.right() - S(12.0f), row.center().y},
                                       std::max(2.0f, S(3.4f)), selected ? theme_.accent : dotColor);
            }
        }
    }

    // Timeline row separators.
    const float timelineBottom = layout.timeline.bottom();
    for (int i = 1; i < 10; ++i) {
        const float y = layout.timeline.y + rowH * static_cast<float>(i);
        if (y < timelineBottom) {
            drawList.AddRect({layout.timeline.x, y, layout.timeline.w,
                              std::max(1.0f, S(1.0f))},
                             WithAlpha(theme_.divider, 90));
        }
    }

    // Ruler with frame ticks and labels every 12 frames (major every 24).
    drawList.AddRect(layout.ruler, theme_.navBg);
    drawList.AddRect({layout.ruler.x, layout.ruler.bottom(), layout.ruler.w,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);
    const int tickPx = Px(8.0f);
    for (int f = 0; f <= static_cast<int>(kSceneActionMaxFrame); f += 6) {
        const float x = SceneActionTimelineX(layout.timeline, static_cast<double>(f));
        const bool major = (f % 24) == 0;
        const bool labeled = (f % 12) == 0;
        const float tickH = major ? std::min(S(9.0f), layout.ruler.h * 0.5f)
                                  : std::min(S(5.0f), layout.ruler.h * 0.3f);
        drawList.AddLine({x, layout.ruler.bottom() - tickH}, {x, layout.ruler.bottom()},
                         std::max(1.0f, S(1.0f)),
                         major ? theme_.textDim : theme_.textFaint);
        if (major && f > 0) {
            drawList.AddRect({x, layout.timeline.y + layout.ruler.h, std::max(1.0f, S(1.0f)),
                              std::max(0.0f, timelineBottom - (layout.timeline.y + layout.ruler.h))},
                             WithAlpha(theme_.divider, 110));
        }
        if (labeled) {
            const std::string label = std::to_string(f);
            const float width = fonts_.Measure(label, kFaceRegular, tickPx);
            float textX = x + S(3.0f);
            if (textX + width > layout.ruler.right() - S(2.0f)) {
                textX = layout.ruler.right() - S(2.0f) - width;
            }
            drawList.AddText(fonts_, textX,
                             BaselineInRect(layout.ruler, kFaceRegular, tickPx), label,
                             kFaceRegular, tickPx, theme_.textDim);
        }
    }

    // Keyframe diamonds, live playhead and empty-state hint.
    if (!activeObject) {
        const std::string hint = "在场景大纲中选择物体，按 K 或在时间轴上插入关键帧";
        const int hintPx = Px(11.0f);
        const float width = std::min(fonts_.Measure(hint, kFaceRegular, hintPx),
                                     layout.timeline.w - S(24.0f));
        if (width > 0.0f) {
            drawList.AddTextEllipsized(
                fonts_, layout.timeline.center().x - width * 0.5f,
                layout.timeline.center().y + S(4.0f), hint, kFaceRegular, hintPx,
                theme_.textFaint, layout.timeline.w - S(24.0f));
        }
    } else if (channels != action.tracks.end()) {
        const Color keyColor{0xE8, 0xB3, 0x4D, 255};
        const float half = std::max(2.6f, std::min(S(4.2f), rowH * 0.3f));
        // Summary diamonds on the object row (union of all channel frames).
        std::vector<int> objectFrames;
        for (int c = 0; c < kSceneActionChannelCount; ++c) {
            for (const SceneActionKeyframe& key : channels->second[c]) {
                objectFrames.push_back(key.frame);
            }
        }
        std::sort(objectFrames.begin(), objectFrames.end());
        objectFrames.erase(std::unique(objectFrames.begin(), objectFrames.end()),
                           objectFrames.end());
        for (int frame : objectFrames) {
            const float x = SceneActionTimelineX(layout.timeline,
                                                 static_cast<double>(frame));
            const bool atPlayhead = frame == currentFrame;
            DrawSceneActionDiamond(
                drawList, {x, layout.objectRow.center().y}, half,
                atPlayhead ? Color{0xFF, 0xE2, 0x8A, 255}
                           : (action.selectedChannel < 0 ? keyColor
                                                         : WithAlpha(keyColor, 175)));
        }
        for (int c = 0; c < kSceneActionChannelCount; ++c) {
            const Rect& row = layout.channelRows[c];
            if (row.h <= 0.5f) {
                continue;
            }
            const bool selected = action.selectedChannel < 0 || action.selectedChannel == c;
            for (const SceneActionKeyframe& key : channels->second[c]) {
                const float x = SceneActionTimelineX(layout.timeline,
                                                     static_cast<double>(key.frame));
                const bool atPlayhead = key.frame == currentFrame;
                DrawSceneActionDiamond(
                    drawList, {x, row.center().y}, half,
                    atPlayhead ? Color{0xFF, 0xE2, 0x8A, 255}
                               : (selected ? keyColor : WithAlpha(keyColor, 150)));
            }
        }
    }

    // Vertical playhead line and ruler marker.
    {
        const float x = SceneActionTimelineX(layout.timeline, action.playhead);
        drawList.AddLine({x, layout.timeline.y + layout.ruler.h}, {x, timelineBottom},
                         std::max(1.5f, S(1.5f)), WithAlpha(theme_.accent, 235));
        const Vec2 head[3] = {
            {x - S(4.5f), layout.ruler.y},
            {x + S(4.5f), layout.ruler.y},
            {x, layout.ruler.y + std::min(S(8.0f), layout.ruler.h)},
        };
        drawList.AddPolygonFan(head, 3, theme_.accent);
    }
}
