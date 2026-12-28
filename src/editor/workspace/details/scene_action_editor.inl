// Blender-style action editor docked below the scene editor.  It edits
// per-object transform keyframes (9 channels: position / rotation / scale
// XYZ) at a per-action fps (default 24), with a draggable top edge, a slim collapsed bar and a
// play / pause + insert-keyframe header.  All state is transient per panel;
// keyframes are not serialized into the scene file.
namespace {

constexpr int kSceneActionFps = 24;
constexpr int kSceneActionChannelCount = 9;
constexpr float kSceneActionMaxFrame = 120.0f;

struct SceneActionLayoutRects {
    Rect dock{};
    Rect header{};
    Rect actionButton{};
    Rect playButton{};
    Rect keyButton{};
    Rect newButton{};
    Rect renameButton{};
    Rect deleteButton{};
    Rect fpsMinus{};
    Rect fpsValue{};
    Rect fpsPlus{};
    Rect list{};
    Rect timeline{};
    Rect ruler{};
    Rect objectRow{};
    std::vector<Rect> channelRows;
    float rowHeight = 0.0f;
    bool collapsed = false;
    bool valid = false;
};

SceneActionLayoutRects ComputeSceneActionLayout(const Rect& dock, float s, bool collapsed,
                                                int boneCount = 0) {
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
    const float gap = s * 5.0f;
    const float scaleW = std::min(1.0f, std::max(0.55f, r.header.w / (s * 470.0f)));
    const float keyW = s * 66.0f * scaleW;
    const float playW = s * 46.0f * scaleW;
    const float delW = s * 42.0f * scaleW;
    const float renW = s * 42.0f * scaleW;
    const float newW = s * 40.0f * scaleW;
    float right = r.header.right() - s * 8.0f;
    r.keyButton = {right - keyW, btnY, keyW, btnH};
    right = r.keyButton.x - gap;
    r.playButton = {right - playW, btnY, playW, btnH};
    right = r.playButton.x - gap;
    r.deleteButton = {right - delW, btnY, delW, btnH};
    right = r.deleteButton.x - gap;
    r.renameButton = {right - renW, btnY, renW, btnH};
    right = r.renameButton.x - gap;
    r.newButton = {right - newW, btnY, newW, btnH};
    right = r.newButton.x - gap;
    const float fpsBtnW = s * 20.0f * scaleW;
    const float fpsValW = s * 46.0f * scaleW;
    r.fpsPlus = {right - fpsBtnW, btnY, fpsBtnW, btnH};
    right = r.fpsPlus.x - s * 2.0f;
    r.fpsValue = {right - fpsValW, btnY, fpsValW, btnH};
    right = r.fpsValue.x - s * 2.0f;
    r.fpsMinus = {right - fpsBtnW, btnY, fpsBtnW, btnH};
    right = r.fpsMinus.x - gap;
    const float actionW = std::min(s * 150.0f, std::max(s * 56.0f, right - (dock.x + s * 96.0f)));
    r.actionButton = {right - actionW, btnY, actionW, btnH};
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
    const int channelCount = kSceneActionChannelCount + std::max(0, boneCount) * 3;
    const int totalRows = 1 + channelCount;
    r.rowHeight = std::max(1.0f, std::min(s * 22.0f, bodyH / static_cast<float>(totalRows)));
    r.objectRow = {r.list.x, bodyTop, r.list.w, r.rowHeight};
    r.channelRows.resize(static_cast<size_t>(channelCount));
    for (int i = 0; i < channelCount; ++i) {
        r.channelRows[static_cast<size_t>(i)] = {
            r.list.x, bodyTop + r.rowHeight * static_cast<float>(i + 1), r.list.w, r.rowHeight};
    }
    const float rulerH = std::min(s * 18.0f, r.timeline.h);
    r.ruler = {r.timeline.x, r.timeline.y, r.timeline.w, rulerH};
    return r;
}

constexpr int kSceneActionDropdownMaxItems = 10;

template <typename ActionState>
int SceneActionDropdownFirstIndex(const ActionState& action) {
    const int count = static_cast<int>(action.actions.size());
    const int maxFirst = std::max(0, count - kSceneActionDropdownMaxItems);
    int first = std::clamp(action.actionDropdownFirst, 0, maxFirst);
    if (action.currentAction >= 0 &&
        action.currentAction < first) {
        first = action.currentAction;
    } else if (action.currentAction >= first + kSceneActionDropdownMaxItems) {
        first = action.currentAction - kSceneActionDropdownMaxItems + 1;
    }
    return std::clamp(first, 0, maxFirst);
}

template <typename LayoutRects>
Rect SceneActionDropdownItemRect(const LayoutRects& layout, float s, int visibleIndex) {
    const float rowH = s * 24.0f;
    return {layout.actionButton.x, layout.actionButton.bottom() + s * 2.0f +
                                       rowH * static_cast<float>(visibleIndex),
            std::max(layout.actionButton.w, s * 150.0f), rowH};
}

template <typename LayoutRects>
Rect SceneActionDropdownPanelRect(const LayoutRects& layout, float s, int itemCount) {
    const float pad = s * 3.0f;
    if (itemCount <= 0) {
        return {};
    }
    const Rect first = SceneActionDropdownItemRect(layout, s, 0);
    const float rowH = s * 24.0f;
    return {first.x, first.y - pad, first.w,
            rowH * static_cast<float>(itemCount) + pad * 2.0f};
}

std::string SceneActionChannelLabel(const SceneObject* object, int channel) {
    static const char* kTransformLabels[kSceneActionChannelCount] = {
        "位置 X", "位置 Y", "位置 Z", "旋转 X", "旋转 Y", "旋转 Z",
        "缩放 X", "缩放 Y", "缩放 Z",
    };
    if (channel >= 0 && channel < kSceneActionChannelCount) {
        return kTransformLabels[channel];
    }
    if (!object || channel < kSceneActionChannelCount) {
        return {};
    }
    const int boneChannel = channel - kSceneActionChannelCount;
    const int boneIndex = boneChannel / 3;
    const int axis = boneChannel % 3;
    if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return {};
    }
    static const char* kAxisNames[3] = {"X", "Y", "Z"};
    return object->bones[static_cast<size_t>(boneIndex)].name + " 旋转 " + kAxisNames[axis];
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
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return 0;
    }
    int count = 0;
    for (const auto& entry : clip->tracks) {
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

const EditorWorkspace::SceneActionClip* EditorWorkspace::CurrentSceneActionClip(
    const SceneActionState& action) const {
    if (action.currentAction < 0 ||
        static_cast<size_t>(action.currentAction) >= action.actions.size()) {
        return nullptr;
    }
    return &action.actions[static_cast<size_t>(action.currentAction)];
}

EditorWorkspace::SceneActionClip* EditorWorkspace::CurrentSceneActionClip(
    SceneActionState& action) {
    if (action.currentAction < 0 ||
        static_cast<size_t>(action.currentAction) >= action.actions.size()) {
        return nullptr;
    }
    return &action.actions[static_cast<size_t>(action.currentAction)];
}

int EditorWorkspace::SceneActionChannelCountForObject(const SceneObject& object) {
    return kSceneActionChannelCount +
           static_cast<int>(object.bones.size()) * 3;
}

EditorWorkspace::SceneActionClip& EditorWorkspace::EnsureSceneActionClip(Panel& panel) {
    SceneActionState& action = panel.sceneAction;
    if (SceneActionClip* current = CurrentSceneActionClip(action)) {
        return *current;
    }
    if (action.actions.empty()) {
        for (int suffix = 1;; ++suffix) {
            const std::string candidate = "动作 " + std::to_string(suffix);
            bool taken = false;
            for (const SceneActionClip& clip : action.actions) {
                if (clip.name == candidate) {
                    taken = true;
                    break;
                }
            }
            if (!taken) {
                SceneActionClip clip;
                clip.name = candidate;
                action.actions.push_back(std::move(clip));
                break;
            }
        }
    }
    action.currentAction = 0;
    return action.actions[0];
}

std::string EditorWorkspace::SceneActionName(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    return clip ? clip->name : std::string();
}

std::vector<std::string> EditorWorkspace::SceneActionNames(int panelId) const {
    std::vector<std::string> names;
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return names;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        names.push_back(clip.name);
    }
    return names;
}

bool EditorWorkspace::SceneActionExists(int panelId, const std::string& actionName) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::SelectSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name == actionName) {
            action.currentAction = static_cast<int>(i);
            action.renaming = false;
            action.actionDropdownOpen = false;
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::CreateSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    std::string name = actionName;
    if (name.empty()) {
        for (int suffix = 1;; ++suffix) {
            const std::string candidate = "动作 " + std::to_string(suffix);
            bool taken = false;
            for (const SceneActionClip& clip : action.actions) {
                if (clip.name == candidate) {
                    taken = true;
                    break;
                }
            }
            if (!taken) {
                name = candidate;
                break;
            }
        }
    } else {
        for (const SceneActionClip& clip : action.actions) {
            if (clip.name == name) {
                return false;
            }
        }
    }
    SceneActionClip clip;
    clip.name = name;
    action.actions.push_back(std::move(clip));
    action.currentAction = static_cast<int>(action.actions.size()) - 1;
    action.renaming = false;
    action.actionDropdownOpen = false;
    return true;
}

bool EditorWorkspace::RenameSceneAction(int panelId, const std::string& oldName,
                                        const std::string& newName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    std::string trimmed = newName;
    while (!trimmed.empty() &&
           (trimmed.front() == ' ' || trimmed.front() == '\t')) {
        trimmed.erase(trimmed.begin());
    }
    while (!trimmed.empty() &&
           (trimmed.back() == ' ' || trimmed.back() == '\t')) {
        trimmed.pop_back();
    }
    if (trimmed.empty()) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    SceneActionClip* target = nullptr;
    for (SceneActionClip& clip : action.actions) {
        if (clip.name == trimmed && clip.name != oldName) {
            return false;
        }
        if (clip.name == oldName) {
            target = &clip;
        }
    }
    if (!target) {
        return false;
    }
    target->name = trimmed;
    action.renaming = false;
    action.actionDropdownOpen = false;
    return true;
}

bool EditorWorkspace::DeleteSceneAction(int panelId, const std::string& actionName) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name != actionName) {
            continue;
        }
        action.actions.erase(action.actions.begin() + static_cast<std::ptrdiff_t>(i));
        if (action.actions.empty()) {
            action.currentAction = -1;
        } else if (action.currentAction >= static_cast<int>(action.actions.size())) {
            action.currentAction = static_cast<int>(action.actions.size()) - 1;
        } else if (action.currentAction > static_cast<int>(i)) {
            --action.currentAction;
        }
        action.renaming = false;
        action.actionDropdownOpen = false;
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.playingRootObjectId = -1;
        return true;
    }
    return false;
}

int EditorWorkspace::SceneActionFps(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 24;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    return clip ? std::clamp(clip->fps, 1, 240) : 24;
}

int EditorWorkspace::SceneActionFpsForAction(int panelId,
                                             const std::string& actionName) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0;
    }
    for (const SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            return std::clamp(clip.fps, 1, 240);
        }
    }
    return 0;
}

bool EditorWorkspace::SetSceneActionFps(int panelId, int fps) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    SceneActionClip* clip = CurrentSceneActionClip(panel->sceneAction);
    if (!clip) {
        return false;
    }
    clip->fps = std::clamp(fps, 1, 240);
    return true;
}

bool EditorWorkspace::SetSceneActionFpsForAction(int panelId, const std::string& actionName,
                                                  int fps) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    for (SceneActionClip& clip : panel->sceneAction.actions) {
        if (clip.name == actionName) {
            clip.fps = std::clamp(fps, 1, 240);
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::PlaySceneActionOnObject(int panelId, const std::string& actionName,
                                              int objectId) {
    return PlaySceneAction(panelId, actionName, objectId);
}

bool EditorWorkspace::PlaySceneAction(int panelId, const std::string& actionName,
                                      int rootObjectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneActionState& action = panel->sceneAction;
    int clipIndex = -1;
    for (size_t i = 0; i < action.actions.size(); ++i) {
        if (action.actions[i].name == actionName) {
            clipIndex = static_cast<int>(i);
            break;
        }
    }
    if (clipIndex < 0) {
        return false;
    }
    const int root = rootObjectId >= 0 ? rootObjectId : panel->scene.activeObject;
    if (root < 0 || !panel->scene.doc.FindObject(root)) {
        return false;
    }
    action.currentAction = clipIndex;
    action.actionDropdownOpen = false;
    action.playingRootObjectId = root;
    action.playing = true;
    action.scrubbing = false;
    action.playhead = 0.0;
    action.lastPlayTime = -1.0;
    ApplySceneActionAnimation(*panel);
    return true;
}

void EditorWorkspace::StopSceneAction(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    panel->sceneAction.playing = false;
    panel->sceneAction.scrubbing = false;
    panel->sceneAction.lastPlayTime = -1.0;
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
        panel->sceneAction.actionDropdownOpen = false;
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
    const SceneActionClip* clip = CurrentSceneActionClip(action);
    if (!clip) {
        return;
    }
    const int root = action.playingRootObjectId >= 0 ? action.playingRootObjectId
                                                     : panel.scene.activeObject;
    std::vector<int> objectIds;
    if (root >= 0 && panel.scene.doc.FindObject(root)) {
        // Playing one object recursively drives all of its child objects;
        // children without channels in this clip are simply skipped.
        objectIds = panel.scene.doc.ObjectSubtreeIds(root);
    }
    bool changed = false;
    for (int objectId : objectIds) {
        const auto entry = clip->tracks.find(objectId);
        SceneObject* object = panel.scene.doc.FindObject(objectId);
        if (!object || entry == clip->tracks.end()) {
            continue;
        }
        const int channelCount =
            std::min(SceneActionChannelCountForObject(*object),
                     static_cast<int>(entry->second.size()));
        const auto sampleApply = [&](int channel, float& out) {
            if (channel < 0 || channel >= channelCount) {
                return false;
            }
            if (!SampleSceneActionChannel(entry->second[static_cast<size_t>(channel)],
                                          action.playhead, out)) {
                return false;
            }
            if (out != out) {
                return false;
            }
            return true;
        };
        const auto applyVector = [&](int base, Vec3& vector) {
            float* components[3] = {&vector.x, &vector.y, &vector.z};
            for (int i = 0; i < 3; ++i) {
                float value = 0.0f;
                if (!sampleApply(base + i, value)) {
                    continue;
                }
                if (*components[i] != value) {
                    *components[i] = value;
                    changed = true;
                }
            }
        };
        applyVector(0, object->transform.position);
        applyVector(3, object->transform.rotation);
        applyVector(6, object->transform.scale);
        for (size_t b = 0; b < object->bones.size(); ++b) {
            applyVector(kSceneActionChannelCount + static_cast<int>(b) * 3,
                        object->bones[b].rotation);
        }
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
        if (const SceneActionClip* clip = CurrentSceneActionClip(action)) {
            for (const auto& entry : clip->tracks) {
                for (const auto& keys : entry.second) {
                    if (!keys.empty()) {
                        highestFrame = std::max(highestFrame, keys.back().frame);
                    }
                }
            }
        }
        const double loopEnd = static_cast<double>(std::max(48, highestFrame));
        const SceneActionClip* currentClip = CurrentSceneActionClip(action);
        const int fps = std::clamp(currentClip ? currentClip->fps : kSceneActionFps, 1, 240);
        action.playhead += dt * static_cast<double>(fps);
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
    std::vector<float> values = {p.x, p.y, p.z, r.x, r.y, r.z, s.x, s.y, s.z};
    for (const SceneBone& bone : object->bones) {
        values.push_back(bone.rotation.x);
        values.push_back(bone.rotation.y);
        values.push_back(bone.rotation.z);
    }
    SceneActionClip& clip = EnsureSceneActionClip(panel);
    auto& channels = clip.tracks[object->id];
    if (channels.size() < values.size()) {
        channels.resize(values.size());
    }
    const int selected = panel.sceneAction.selectedChannel;
    const int channelCount = static_cast<int>(values.size());
    for (int c = 0; c < channelCount; ++c) {
        if (selected >= 0 && c != selected) {
            continue;
        }
        auto& keys = channels[static_cast<size_t>(c)];
        auto it = std::lower_bound(
            keys.begin(), keys.end(), frame,
            [](const SceneActionKeyframe& key, int value) { return key.frame < value; });
        if (it != keys.end() && it->frame == frame) {
            it->value = values[static_cast<size_t>(c)];
        } else {
            keys.insert(it, SceneActionKeyframe{frame, values[static_cast<size_t>(c)]});
        }
    }
    MarkSceneDirty(panel);
}

bool EditorWorkspace::HandleSceneActionKeys(const UiInput& input) {
    if (press_.kind != PressKind::None || input.mousePressed ||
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
    if (action.renaming) {
        // Inline action-name edit owns text input until Enter / Esc / blur.
        if (input.ctrl || input.alt) {
            return true;
        }
        for (uint32_t codepoint : input.chars) {
            if (codepoint >= 32 && codepoint != 127 && action.renameText.size() < 48) {
                if (codepoint < 128) {
                    action.renameText.push_back(static_cast<char>(codepoint));
                }
            }
        }
        for (int key : input.keys) {
            if (key == GLFW_KEY_BACKSPACE) {
                if (!action.renameText.empty()) {
                    action.renameText.pop_back();
                }
            } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
                const SceneActionClip* clip = CurrentSceneActionClip(action);
                const std::string oldName = clip ? clip->name : std::string();
                if (oldName.empty() ||
                    !RenameSceneAction(panel->id, oldName, action.renameText)) {
                    action.renaming = false;
                }
                return true;
            } else if (key == GLFW_KEY_ESCAPE) {
                action.renaming = false;
                action.renameText.clear();
                return true;
            }
        }
        return true;
    }
    if (action.actionDropdownOpen) {
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            action.actionDropdownOpen = false;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            action.actionDropdownOpen = false;
            return true;
        }
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        if ((ContainsKey(input, GLFW_KEY_DOWN) || ContainsKey(input, GLFW_KEY_UP)) &&
            visible > 0) {
            const int delta = ContainsKey(input, GLFW_KEY_DOWN) ? 1 : -1;
            if (action.currentAction < first || action.currentAction >= first + visible) {
                action.currentAction = first;
            } else {
                action.currentAction =
                    first + (action.currentAction - first + delta + visible) % visible;
            }
            action.actionDropdownFirst = first;
            return true;
        }
        if (input.ctrl || input.alt) {
            return true;
        }
    }
    if (input.ctrl || input.alt) {
        return false;
    }
    if (ContainsKey(input, GLFW_KEY_SPACE)) {
        action.playing = !action.playing;
        if (action.playing) {
            action.playingRootObjectId = panel->scene.activeObject;
        }
        action.lastPlayTime = -1.0;
        return true;
    }
    if (ContainsKey(input, GLFW_KEY_I)) {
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
        action.playingRootObjectId = panel->scene.activeObject;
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
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const int boneCount = activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout = ComputeSceneActionLayout(
        SceneActionDockRect(panel), scale_, action.collapsed, boneCount);
    if (!layout.valid) {
        return;
    }
    if (action.collapsed) {
        action.collapsed = false;
        return;
    }
    if (layout.playButton.contains(mouseX_, mouseY_)) {
        action.playing = !action.playing;
        if (action.playing) {
            action.playingRootObjectId = panel.scene.activeObject;
            if (!CurrentSceneActionClip(action) && panel.scene.activeObject >= 0) {
                (void)EnsureSceneActionClip(panel);
            }
        }
        action.lastPlayTime = -1.0;
        return;
    }
    if (layout.keyButton.contains(mouseX_, mouseY_)) {
        action.playing = false;
        InsertSceneActionKeyframes(panel);
        return;
    }
    if (action.actionDropdownOpen) {
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        for (int i = 0; i < visible; ++i) {
            const Rect item = SceneActionDropdownItemRect(layout, scale_, i);
            if (item.contains(mouseX_, mouseY_)) {
                action.currentAction = first + i;
                action.actionDropdownOpen = false;
                action.renaming = false;
                return;
            }
        }
        const Rect dropdown =
            SceneActionDropdownPanelRect(layout, scale_, visible);
        if (dropdown.w > 0.0f && dropdown.contains(mouseX_, mouseY_)) {
            action.actionDropdownOpen = false;
            return;
        }
        action.actionDropdownOpen = false;
        if (layout.actionButton.contains(mouseX_, mouseY_)) {
            return;
        }
    }
    if (layout.actionButton.contains(mouseX_, mouseY_)) {
        if (action.actions.empty()) {
            (void)CreateSceneAction(panel.id);
        }
        action.actionDropdownOpen = !action.actionDropdownOpen;
        action.actionDropdownFirst = 0;
        action.renaming = false;
        return;
    }
    if (layout.fpsMinus.contains(mouseX_, mouseY_)) {
        SceneActionClip* current = CurrentSceneActionClip(action);
        if (!current && panel.scene.activeObject >= 0) {
            current = &EnsureSceneActionClip(panel);
        }
        if (current) {
            current->fps = std::max(1, current->fps - 1);
        }
        return;
    }
    if (layout.fpsPlus.contains(mouseX_, mouseY_)) {
        SceneActionClip* current = CurrentSceneActionClip(action);
        if (!current && panel.scene.activeObject >= 0) {
            current = &EnsureSceneActionClip(panel);
        }
        if (current) {
            current->fps = std::min(240, current->fps + 1);
        }
        return;
    }
    if (layout.newButton.contains(mouseX_, mouseY_)) {
        (void)CreateSceneAction(panel.id);
        return;
    }
    if (layout.renameButton.contains(mouseX_, mouseY_)) {
        if (const SceneActionClip* clip = CurrentSceneActionClip(action)) {
            action.renaming = true;
            action.renameText = clip->name;
            action.renameOriginal = clip->name;
        }
        return;
    }
    if (layout.deleteButton.contains(mouseX_, mouseY_)) {
        if (const SceneActionClip* clip = CurrentSceneActionClip(action)) {
            (void)DeleteSceneAction(panel.id, clip->name);
        }
        return;
    }
    if (layout.objectRow.contains(mouseX_, mouseY_)) {
        action.selectedChannel = -1;
        return;
    }
    for (size_t i = 0; i < layout.channelRows.size(); ++i) {
        if (layout.channelRows[i].h > 0.0f &&
            layout.channelRows[i].contains(mouseX_, mouseY_)) {
            action.selectedChannel = static_cast<int>(i);
            return;
        }
    }
    if (layout.timeline.w > 0.0f && layout.timeline.contains(mouseX_, mouseY_)) {
        action.playing = false;
        action.lastPlayTime = -1.0;
        action.scrubbing = true;
        action.playingRootObjectId = panel.scene.activeObject;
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
    const SceneObject* activeObject = panel.scene.doc.FindObject(panel.scene.activeObject);
    const int boneCount = activeObject ? static_cast<int>(activeObject->bones.size()) : 0;
    const SceneActionLayoutRects layout =
        ComputeSceneActionLayout(dock, scale_, action.collapsed, boneCount);
    if (!layout.valid) {
        return;
    }
    const SceneActionClip* clip = CurrentSceneActionClip(action);
    const auto channelsEnd = clip ? clip->tracks.end() : decltype(clip->tracks.end()){};
    const auto channels =
        activeObject && clip ? clip->tracks.find(activeObject->id) : channelsEnd;
    const bool hasChannels = clip && channels != clip->tracks.end();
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
    const float titleRight = std::max(titleX + S(16.0f), layout.actionButton.x - S(8.0f));
    drawList.AddTextEllipsized(fonts_, titleX,
                               BaselineInRect(layout.header, kFaceBold, titlePx), title,
                               kFaceBold, titlePx, theme_.text, titleRight - titleX);

    // Header buttons: action selector, new / rename / delete action, play and
    // insert keyframe.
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
    const std::string actionLabel =
        action.renaming ? (action.renameText + "|")
                        : (clip ? clip->name : std::string("无动作"));
    // Action selector: styled like a combo box with a downward chevron.
    if (layout.actionButton.w > 1.0f && layout.actionButton.h > 1.0f) {
        const Rect& rect = layout.actionButton;
        const bool hovered = mouseInDock && rect.contains(mouseX_, mouseY_);
        const bool open = action.actionDropdownOpen || action.renaming;
        const Color bg = action.renaming ? WithAlpha(theme_.accent, 235)
                                         : ((open || hovered) ? theme_.menuHover
                                                              : theme_.fieldBg);
        drawList.AddRoundedRect(rect, S(5.0f), bg);
        drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                       open ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const int px = Px(10.0f);
        const float chevronSize = S(12.0f);
        const Rect chevron{rect.right() - chevronSize - S(5.0f),
                           rect.center().y - chevronSize * 0.5f, chevronSize, chevronSize};
        const float textMax = std::max(0.0f, chevron.x - rect.x - S(8.0f));
        drawList.AddTextEllipsized(fonts_, rect.x + S(8.0f),
                                   BaselineInRect(rect, kFaceBold, px), actionLabel,
                                   kFaceBold, px,
                                   action.renaming ? theme_.accentText : theme_.text, textMax);
        icons::Chevron(drawList, chevron, action.actionDropdownOpen,
                       action.renaming ? theme_.accentText : theme_.textDim);
    }
    drawHeaderButton(layout.fpsMinus, "-", false,
                     mouseInDock && layout.fpsMinus.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.fpsValue,
                     std::to_string(std::clamp(clip ? clip->fps : kSceneActionFps, 1, 240)) +
                         " FPS",
                     false, false);
    drawHeaderButton(layout.fpsPlus, "+", false,
                     mouseInDock && layout.fpsPlus.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.newButton, "新建", false,
                     mouseInDock && layout.newButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.renameButton, "改名", action.renaming,
                     mouseInDock && layout.renameButton.contains(mouseX_, mouseY_));
    drawHeaderButton(layout.deleteButton, "删除", false,
                     mouseInDock && layout.deleteButton.contains(mouseX_, mouseY_));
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

    // Transform channel rows followed by one 3-axis rotation row per bone.
    for (size_t i = 0; i < layout.channelRows.size(); ++i) {
        const Rect& row = layout.channelRows[i];
        if (row.h <= 0.5f) {
            continue;
        }
        const bool selected = action.selectedChannel == static_cast<int>(i);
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
                                   SceneActionChannelLabel(activeObject,
                                                           static_cast<int>(i)),
                                   kFaceRegular, rowPx, labelColor, row.w - S(36.0f));
        // Small diamond indicator when this channel holds a key at the playhead.
        if (hasChannels && i < channels->second.size()) {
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
    const int rowDivisions = static_cast<int>(layout.channelRows.size()) + 1;
    for (int i = 1; i < rowDivisions; ++i) {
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
        const std::string hint = "在场景大纲中选择物体，按 I 或在时间轴上插入关键帧";
        const int hintPx = Px(11.0f);
        const float width = std::min(fonts_.Measure(hint, kFaceRegular, hintPx),
                                     layout.timeline.w - S(24.0f));
        if (width > 0.0f) {
            drawList.AddTextEllipsized(
                fonts_, layout.timeline.center().x - width * 0.5f,
                layout.timeline.center().y + S(4.0f), hint, kFaceRegular, hintPx,
                theme_.textFaint, layout.timeline.w - S(24.0f));
        }
    } else if (hasChannels) {
        const Color keyColor{0xE8, 0xB3, 0x4D, 255};
        const float half = std::max(2.6f, std::min(S(4.2f), rowH * 0.3f));
        // Summary diamonds on the object row (union of all channel frames).
        std::vector<int> objectFrames;
        for (const auto& keys : channels->second) {
            for (const SceneActionKeyframe& key : keys) {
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
        for (size_t c = 0; c < layout.channelRows.size() &&
                           c < channels->second.size(); ++c) {
            const Rect& row = layout.channelRows[c];
            if (row.h <= 0.5f) {
                continue;
            }
            const bool selected =
                action.selectedChannel < 0 || action.selectedChannel == static_cast<int>(c);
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

    // Vertical playhead line and ruler marker.  (Bones are drawn by
    // DrawSceneBones below in the viewport overlay pass.)
    // -- end DrawSceneActionEditor --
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

    // Action selector dropdown: drawn last so it overlays the timeline.
    if (action.actionDropdownOpen && !action.collapsed) {
        const int count = static_cast<int>(action.actions.size());
        const int first = SceneActionDropdownFirstIndex(action);
        const int visible = std::min(count - first, kSceneActionDropdownMaxItems);
        if (visible > 0) {
            const Rect panelRect =
                SceneActionDropdownPanelRect(layout, scale_, visible);
            drawList.AddRoundedRect(panelRect, S(6.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(panelRect, S(6.0f), std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorderFocus);
            const int itemPx = Px(11.0f);
            for (int i = 0; i < visible; ++i) {
                const Rect item = SceneActionDropdownItemRect(layout, scale_, i);
                const bool current = (first + i) == action.currentAction;
                const bool hovered = item.contains(mouseX_, mouseY_) &&
                                     modal_.kind == ModalKind::None && !actionMenu_.open;
                if (current) {
                    drawList.AddRect(item.inset(S(2.0f)),
                                     WithAlpha(theme_.accent, 60));
                } else if (hovered) {
                    drawList.AddRect(item.inset(S(2.0f)), theme_.menuHover);
                }
                drawList.AddTextEllipsized(
                    fonts_, item.x + S(9.0f),
                    BaselineInRect(item, kFaceRegular, itemPx),
                    action.actions[static_cast<size_t>(first + i)].name, kFaceRegular,
                    itemPx, current ? theme_.text : theme_.textDim,
                    item.w - S(18.0f));
            }
            if (first > 0) {
                const Rect top = SceneActionDropdownItemRect(layout, scale_, 0);
                drawList.AddText(fonts_, top.x + S(5.0f), top.y + S(9.0f), "▲",
                                 kFaceRegular, Px(7.0f), theme_.textFaint);
            }
            if (first + visible < count) {
                const Rect bottom =
                    SceneActionDropdownItemRect(layout, scale_, visible - 1);
                drawList.AddText(fonts_, bottom.x + S(5.0f),
                                 bottom.bottom() - S(2.0f), "▼", kFaceRegular,
                                 Px(7.0f), theme_.textFaint);
            }
        }
    }
}

void EditorWorkspace::DrawSceneBones(DrawList& drawList, const Panel& panel) {
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode ||
        panel.view.cameraPreview.active) {
        return;
    }
    const SceneDocument& doc = panel.scene.doc;
    if (doc.Objects().empty()) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const auto rotateEuler = [](Vec3 v, const Vec3& degrees) {
        const float d2r = 0.017453292519943295f;
        const float rx = degrees.x * d2r;
        const float ry = degrees.y * d2r;
        const float rz = degrees.z * d2r;
        // X axis
        {
            const float c = std::cos(rx);
            const float s = std::sin(rx);
            const float y = v.y * c - v.z * s;
            const float z = v.y * s + v.z * c;
            v.y = y;
            v.z = z;
        }
        // Y axis
        {
            const float c = std::cos(ry);
            const float s = std::sin(ry);
            const float x = v.x * c + v.z * s;
            const float z = -v.x * s + v.z * c;
            v.x = x;
            v.z = z;
        }
        // Z axis
        {
            const float c = std::cos(rz);
            const float s = std::sin(rz);
            const float x = v.x * c - v.y * s;
            const float y = v.x * s + v.y * c;
            v.x = x;
            v.y = y;
        }
        return v;
    };
    const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
    };
    for (const SceneObject& object : doc.Objects()) {
        if (object.bones.empty()) {
            continue;
        }
        const bool active = object.id == panel.scene.activeObject;
        const Mat4 world = doc.WorldMatrix(object.id);
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const SceneBone& bone = object.bones[b];
            const Vec3 localHead = bone.head;
            const Vec3 rotated = rotateEuler(
                Vec3{bone.tail.x - bone.head.x, bone.tail.y - bone.head.y,
                     bone.tail.z - bone.head.z},
                bone.rotation);
            const Vec3 localTail{bone.head.x + rotated.x, bone.head.y + rotated.y,
                                 bone.head.z + rotated.z};
            const Vec3 worldHead = transformPoint(world, localHead);
            const Vec3 worldTail = transformPoint(world, localTail);
            const bool selected = active && panel.scene.selectedBone == static_cast<int>(b);
            const Color color =
                selected ? Color{0xFF, 0xD9, 0x6A, 255}
                         : (active ? WithAlpha(theme_.accent, 235)
                                   : Color{0xE0, 0x9A, 0x43, 175});
            const float width = selected ? std::max(2.5f, S(3.0f))
                                         : (active ? std::max(2.0f, S(2.2f))
                                                   : std::max(1.2f, S(1.5f)));
            Vec2 a{};
            Vec2 c{};
            float depthA = 0.0f;
            float depthB = 0.0f;
            if (!ProjectSceneSegmentWithDepth(camera, worldHead, worldTail, a, c, depthA,
                                              depthB, 0.05f)) {
                continue;
            }
            drawList.AddLine(a, c, width, color);
            // Small joint markers at the head and tail, plus a short cross on
            // the bone body so chains read clearly from any angle.
            const float jointR = selected ? std::max(3.0f, S(4.0f))
                                          : std::max(2.0f, S(2.8f));
            drawList.AddCircle(a, jointR, color, 12);
            drawList.AddCircle(c, jointR * 0.8f, color, 10);
            const Vec2 mid{(a.x + c.x) * 0.5f, (a.y + c.y) * 0.5f};
            const Vec2 dir{c.x - a.x, c.y - a.y};
            const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
            if (len > 1.0e-3f) {
                const Vec2 normal{-dir.y / len, dir.x / len};
                const float shoulder = std::min(len * 0.22f, S(7.0f));
                const Vec2 s1{mid.x + normal.x * shoulder, mid.y + normal.y * shoulder};
                const Vec2 s2{mid.x - normal.x * shoulder, mid.y - normal.y * shoulder};
                drawList.AddLine(s1, s2, std::max(1.0f, width * 0.6f), color);
            }
        }
    }
}
