#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "icons.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr Color kAxisXColor{0xE5, 0x48, 0x4D, 255};
constexpr Color kAxisYColor{0x5F, 0xBF, 0x4A, 255};
constexpr Color kAxisZColor{0x4A, 0x80, 0xE0, 255};

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string TrimNumberText(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t')) {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    return text.substr(start, end - start);
}

std::string FormatSceneNumber(float value) {
    if (!std::isfinite(value)) {
        return "0";
    }
    if (std::fabs(value) < 0.0000005f) {
        value = 0.0f;
    }
    char buffer[64]{};
    std::snprintf(buffer, sizeof(buffer), "%.6g", static_cast<double>(value));
    return std::string(buffer);
}

bool ParseSceneNumber(const std::string& raw, float& out) {
    const std::string text = TrimNumberText(raw);
    if (text.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || errno == ERANGE || !std::isfinite(parsed)) {
        return false;
    }
    const float converted = static_cast<float>(parsed);
    if (!std::isfinite(converted)) {
        return false;
    }
    out = converted == 0.0f ? 0.0f : converted;
    return true;
}

bool IsTransformField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::PositionX) &&
           static_cast<int>(field) <= static_cast<int>(ScenePropertyField::ScaleZ);
}

float SceneFieldValue(const SceneObject& object, ScenePropertyField field) {
    const Vec3* vector = &object.transform.position;
    int axis = 0;
    switch (field) {
    case ScenePropertyField::PositionX:
    case ScenePropertyField::PositionY:
    case ScenePropertyField::PositionZ:
        vector = &object.transform.position;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::PositionX);
        break;
    case ScenePropertyField::RotationX:
    case ScenePropertyField::RotationY:
    case ScenePropertyField::RotationZ:
        vector = &object.transform.rotation;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::RotationX);
        break;
    case ScenePropertyField::ScaleX:
    case ScenePropertyField::ScaleY:
    case ScenePropertyField::ScaleZ:
        vector = &object.transform.scale;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::ScaleX);
        break;
    default:
        return 0.0f;
    }
    return axis == 0 ? vector->x : (axis == 1 ? vector->y : vector->z);
}

void SetSceneFieldValue(SceneObject& object, ScenePropertyField field, float value) {
    Vec3* vector = &object.transform.position;
    int axis = 0;
    switch (field) {
    case ScenePropertyField::PositionX:
    case ScenePropertyField::PositionY:
    case ScenePropertyField::PositionZ:
        vector = &object.transform.position;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::PositionX);
        break;
    case ScenePropertyField::RotationX:
    case ScenePropertyField::RotationY:
    case ScenePropertyField::RotationZ:
        vector = &object.transform.rotation;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::RotationX);
        break;
    case ScenePropertyField::ScaleX:
    case ScenePropertyField::ScaleY:
    case ScenePropertyField::ScaleZ:
        vector = &object.transform.scale;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::ScaleX);
        break;
    default:
        return;
    }
    if (axis == 0) {
        vector->x = value;
    } else if (axis == 1) {
        vector->y = value;
    } else {
        vector->z = value;
    }
}

float TextInsetForField(const EditorWorkspace& workspace, ScenePropertyField field) {
    (void)workspace;
    return field == ScenePropertyField::Name ? 7.0f : 20.0f;
}

Color AxisColorForTheme(const Theme& theme, int axis) {
    Color color = axis == 0 ? kAxisXColor : (axis == 1 ? kAxisYColor : kAxisZColor);
    const int luma = (static_cast<int>(theme.fieldBg.r) * 3 + static_cast<int>(theme.fieldBg.g) * 6 +
                      static_cast<int>(theme.fieldBg.b)) /
                     10;
    if (luma > 170) {
        color.r = static_cast<uint8_t>(static_cast<int>(color.r) * 0.72);
        color.g = static_cast<uint8_t>(static_cast<int>(color.g) * 0.72);
        color.b = static_cast<uint8_t>(static_cast<int>(color.b) * 0.72);
    }
    return color;
}

} // namespace

// ---------------------------------------------------------------------------
// Properties geometry
// ---------------------------------------------------------------------------

void EditorWorkspace::LayoutSceneProperties(Panel& panel) {
    SceneUiState& state = panel.scene;
    ScenePropertyLayout layout;
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        state.propertyLayout = layout;
        return;
    }
    const float padX = S(12.0f);
    const float contentW = std::max(0.0f, prop.w - padX * 2.0f);
    const float innerLeft = prop.x + padX + S(8.0f);
    const float innerRight = prop.x + padX + contentW - S(8.0f);
    const float innerW = std::max(0.0f, innerRight - innerLeft);
    const float labelCol = std::min(S(62.0f), innerW * 0.30f);
    const float fieldsX = innerLeft + labelCol;
    const float baseTop = prop.y + S(8.0f) - state.propertiesScroll;
    float y = baseTop + S(24.0f) + S(6.0f);
    const SceneObject* active =
        state.loaded ? state.doc.FindObject(state.activeObject) : nullptr;
    if (active) {
        layout.nameField = {fieldsX, y, std::max(0.0f, innerRight - fieldsX), S(28.0f)};
        layout.fields[static_cast<int>(ScenePropertyField::Name)] = layout.nameField;
        y = layout.nameField.bottom() + S(10.0f);
        layout.componentsHeader = {prop.x + padX, y, contentW, S(24.0f)};
        y = layout.componentsHeader.bottom() + S(4.0f);
        if (state.componentsExpanded) {
            const float headerH = S(36.0f);
            layout.transformHeader = {innerLeft, y + S(6.0f), innerW, S(24.0f)};
            float bottom = y + headerH;
            if (state.transformExpanded) {
                float rowY = layout.transformHeader.bottom() + S(4.0f);
                const float gap = S(4.0f);
                const float rowH = S(24.0f);
                const float step = S(29.0f);
                const float fieldW = std::max(S(24.0f), (innerRight - fieldsX - gap * 2.0f) / 3.0f);
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        const int index = 1 + row * 3 + column;
                        layout.fields[index] = {fieldsX + static_cast<float>(column) * (fieldW + gap),
                                                rowY, fieldW, rowH};
                    }
                    rowY += step;
                }
                bottom = rowY - step + rowH + S(8.0f);
            } else {
                bottom = layout.transformHeader.bottom() + S(8.0f);
            }
            layout.transformCard = {prop.x + padX, y, contentW, std::max(headerH, bottom - y)};
            y = bottom;
        }
    }
    const float used = y - baseTop;
    layout.contentHeight = active ? used + S(18.0f) : std::max(prop.h, used + S(10.0f));
    state.propertyLayout = layout;
}

void EditorWorkspace::ClampScenePropertiesScroll(Panel& panel) {
    SceneUiState& state = panel.scene;
    LayoutSceneProperties(panel);
    const Rect prop = ScenePropertiesRect(panel);
    const float maxScroll = std::max(0.0f, state.propertyLayout.contentHeight - std::max(0.0f, prop.h));
    const float clamped = std::clamp(state.propertiesScroll, 0.0f, maxScroll);
    if (std::fabs(clamped - state.propertiesScroll) > 0.01f) {
        state.propertiesScroll = clamped;
        LayoutSceneProperties(panel);
    } else {
        state.propertiesScroll = clamped;
    }
}

void EditorWorkspace::ScrollSceneProperties(Panel& panel, float delta) {
    panel.scene.propertiesScroll += delta;
    ClampScenePropertiesScroll(panel);
}

Rect EditorWorkspace::ScenePropertyFieldRect(int panelId, ScenePropertyField field) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return {};
    }
    return panel->scene.propertyLayout.fields[index];
}

void EditorWorkspace::StartScenePropertyEdit(Panel& panel, ScenePropertyField field) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        field == ScenePropertyField::None) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const int index = static_cast<int>(field);
    const Rect fieldRect = state.propertyLayout.fields[index];
    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
        return;
    }
    propertyEdit_ = PropertyEditState{};
    propertyEdit_.field = field;
    propertyEdit_.panelId = panel.id;
    propertyEdit_.objectId = state.activeObject;
    propertyEdit_.dirtyBefore = state.dirty;
    propertyEdit_.blinkStart = time_;
    propertyEdit_.mouseSelecting = false;
    propertyEdit_.scrollX = 0.0f;
    if (field == ScenePropertyField::Name) {
        propertyEdit_.text = object->name;
        propertyEdit_.originalText = object->name;
    } else {
        const float value = SceneFieldValue(*object, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    }
    propertyEdit_.SelectAll();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    RefreshScenePropertyEditScroll();
}

void EditorWorkspace::HandleScenePropertiesPress(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (!prop.contains(input.mouseX, input.mouseY)) {
        return;
    }
    if (!state.doc.FindObject(state.activeObject)) {
        return;
    }
    if (state.propertyLayout.componentsHeader.contains(input.mouseX, input.mouseY)) {
        state.componentsExpanded = !state.componentsExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded &&
        state.propertyLayout.transformHeader.contains(input.mouseX, input.mouseY)) {
        state.transformExpanded = !state.transformExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    for (int index = 0; index < static_cast<int>(ScenePropertyField::Count); ++index) {
        const Rect fieldRect = state.propertyLayout.fields[index];
        if (fieldRect.w > 1.0f && fieldRect.h > 1.0f &&
            fieldRect.contains(input.mouseX, input.mouseY)) {
            StartScenePropertyEdit(panel, static_cast<ScenePropertyField>(index));
            return;
        }
    }
}

bool EditorWorkspace::ApplyScenePropertyText(Panel& panel, const std::string& text,
                                             bool reportError) {
    if (propertyEdit_.field == ScenePropertyField::None || panel.type != PanelType::SceneEditor ||
        !panel.scene.loaded || propertyEdit_.panelId != panel.id) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(propertyEdit_.objectId);
    if (!object) {
        return false;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        const std::string previous = object->name;
        std::string error;
        if (!state.doc.RenameObject(propertyEdit_.objectId, text, error)) {
            if (reportError) {
                propertyEdit_.error = error.empty() ? "名称无效" : error;
            }
            return false;
        }
        propertyEdit_.error.clear();
        const SceneObject* renamed = state.doc.FindObject(propertyEdit_.objectId);
        if (renamed && renamed->name != previous) {
            MarkSceneDirty(panel);
            state.rowsDirty = true;
            RebuildOutlinerRows(panel);
            EnsureOutlinerRowVisible(panel, propertyEdit_.objectId);
        }
        return true;
    }
    float value = 0.0f;
    if (!ParseSceneNumber(text, value)) {
        if (reportError) {
            propertyEdit_.error = "请输入有效数字";
        }
        return false;
    }
    propertyEdit_.error.clear();
    const float previous = SceneFieldValue(*object, propertyEdit_.field);
    if (value != previous) {
        SetSceneFieldValue(*object, propertyEdit_.field, value);
    }
    const bool shouldDirty =
        propertyEdit_.dirtyBefore || value != propertyEdit_.originalValue;
    if (state.dirty != shouldDirty) {
        state.dirty = shouldDirty;
        RefreshSceneTitle(panel);
    }
    return true;
}

void EditorWorkspace::CancelScenePropertyEdit() {
    if (propertyEdit_.field == ScenePropertyField::None) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (Panel* panel = FindPanel(propertyEdit_.panelId)) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
            IsTransformField(propertyEdit_.field)) {
            if (SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId)) {
                if (SceneFieldValue(*object, propertyEdit_.field) != propertyEdit_.originalValue) {
                    SetSceneFieldValue(*object, propertyEdit_.field, propertyEdit_.originalValue);
                }
            }
            const bool shouldDirty = propertyEdit_.dirtyBefore;
            if (panel->scene.dirty != shouldDirty) {
                panel->scene.dirty = shouldDirty;
                RefreshSceneTitle(*panel);
            }
        }
    }
    propertyEdit_ = PropertyEditState{};
}

void EditorWorkspace::ConfirmScenePropertyEdit(bool blur) {
    if (propertyEdit_.field == ScenePropertyField::None) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
            propertyEdit_ = PropertyEditState{};
            ClampScenePropertiesScroll(*panel);
        } else if (blur) {
            propertyEdit_ = PropertyEditState{};
        }
        return;
    }
    if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
        propertyEdit_ = PropertyEditState{};
        ClampScenePropertiesScroll(*panel);
    } else {
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
    }
}

void EditorWorkspace::RefreshScenePropertyEditScroll() {
    if (propertyEdit_.field == ScenePropertyField::None) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return;
    }
    const Rect field = panel->scene.propertyLayout.fields[index];
    if (field.w <= 1.0f || field.h <= 1.0f) {
        propertyEdit_.scrollX = 0.0f;
        return;
    }
    const int inputPx = Px(13.0f);
    const float inset = S(TextInsetForField(*this, propertyEdit_.field));
    const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
    const float caretX =
        fonts_.MeasurePrefix(propertyEdit_.text, propertyEdit_.caret, kFaceRegular, inputPx);
    if (caretX - propertyEdit_.scrollX > maxWidth) {
        propertyEdit_.scrollX = caretX - maxWidth;
    } else if (caretX - propertyEdit_.scrollX < 0.0f) {
        propertyEdit_.scrollX = caretX;
    }
    const float textWidth = fonts_.Measure(propertyEdit_.text, kFaceRegular, inputPx);
    propertyEdit_.scrollX =
        std::clamp(propertyEdit_.scrollX, 0.0f, std::max(0.0f, textWidth - maxWidth));
}

size_t EditorWorkspace::ScenePropertyEditCaretFromMouse(float mouseX) const {
    const Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        propertyEdit_.field == ScenePropertyField::None) {
        return propertyEdit_.caret;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return propertyEdit_.caret;
    }
    const Rect field = panel->scene.propertyLayout.fields[index];
    if (field.w <= 1.0f || field.h <= 1.0f) {
        return propertyEdit_.caret;
    }
    const int inputPx = Px(13.0f);
    const float inset = S(TextInsetForField(*this, propertyEdit_.field));
    const float local = mouseX - field.x - inset + propertyEdit_.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t cursor = 0;
    size_t best = 0;
    float bestDistance = local;
    while (cursor < propertyEdit_.text.size()) {
        const size_t next = Utf8NextIndex(propertyEdit_.text, cursor);
        const float width =
            fonts_.MeasurePrefix(propertyEdit_.text, next, kFaceRegular, inputPx);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        cursor = next;
    }
    return best;
}

void EditorWorkspace::UpdateScenePropertyEditInput(const UiInput& input) {
    if (propertyEdit_.field == ScenePropertyField::None) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (input.mousePressed || input.mousePressedRight) {
        const Rect field = panel->scene.propertyLayout.fields[index];
        if (!input.mousePressedRight && field.w > 0.0f && field.h > 0.0f &&
            field.contains(input.mouseX, input.mouseY)) {
            const size_t clicked = ScenePropertyEditCaretFromMouse(input.mouseX);
            if (input.shift) {
                propertyEdit_.caret = clicked;
            } else {
                propertyEdit_.SetCaret(clicked);
            }
            propertyEdit_.blinkStart = time_;
            propertyEdit_.mouseSelecting = true;
            RefreshScenePropertyEditScroll();
            return;
        }
        propertyEdit_.mouseSelecting = false;
        ConfirmScenePropertyEdit(true);
        return;
    }
    if (input.mouseReleased) {
        propertyEdit_.mouseSelecting = false;
    }
    if (propertyEdit_.mouseSelecting && input.mouseDown) {
        propertyEdit_.caret = ScenePropertyEditCaretFromMouse(input.mouseX);
        propertyEdit_.blinkStart = time_;
        RefreshScenePropertyEditScroll();
    }

    if (MatchesShortcut(input, ShortcutAction::Save)) {
        ConfirmScenePropertyEdit(false);
        if (propertyEdit_.field == ScenePropertyField::None) {
            if (Panel* target = FindPanel(panel->id)) {
                (void)SaveScenePanel(*target);
            }
        } else {
            RefreshScenePropertyEditScroll();
        }
        return;
    }

    if (input.keys.empty() && input.chars.empty()) {
        RefreshScenePropertyEditScroll();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        propertyEdit_.mouseSelecting = false;
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        propertyEdit_.mouseSelecting = false;
        ConfirmScenePropertyEdit(false);
        return;
    }

    const std::string beforeText = propertyEdit_.text;
    const size_t beforeCaret = propertyEdit_.caret;
    const size_t beforeAnchor = propertyEdit_.anchor;
    TextEditLimits limits;
    limits.maxCodepoints = propertyEdit_.field == ScenePropertyField::Name ? 120 : 32;
    limits.tabToSpace = false;
    bool changed = TextEditHandleKeys(propertyEdit_, input, limits);
    changed = TextEditHandleChars(propertyEdit_, input, limits) || changed;
    if (propertyEdit_.text != beforeText || propertyEdit_.caret != beforeCaret ||
        propertyEdit_.anchor != beforeAnchor) {
        propertyEdit_.blinkStart = time_;
    }
    if (changed) {
        propertyEdit_.error.clear();
        if (propertyEdit_.field != ScenePropertyField::Name) {
            (void)ApplyScenePropertyText(*panel, propertyEdit_.text, false);
        }
    }
    RefreshScenePropertyEditScroll();
}

// ---------------------------------------------------------------------------
// Properties drawing
// ---------------------------------------------------------------------------

void EditorWorkspace::DrawScenePropertiesPanel(DrawList& drawList, Panel& panel) {
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        return;
    }
    drawList.AddRect(prop, theme_.editorBg);
    const float padX = S(12.0f);
    const int titlePx = Px(13.0f);
    const Rect titleRect{prop.x + padX, prop.y + S(6.0f), std::max(0.0f, prop.w - padX * 2.0f),
                         S(24.0f)};
    drawList.AddTextEllipsized(fonts_, titleRect.x,
                               BaselineInRect(titleRect, kFaceBold, titlePx), "属性", kFaceBold,
                               titlePx, theme_.text, titleRect.w);

    const float clipTop = titleRect.bottom() + S(2.0f);
    const Rect contentClip{prop.x, clipTop, prop.w, std::max(0.0f, prop.bottom() - clipTop)};
    const int bodyPx = Px(12.0f);
    const int inputPx = Px(13.0f);
    drawList.SetScissor(contentClip);

    if (!state.loaded || panel.scenePath.empty()) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "尚未创建场景",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (!active) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "未选择物体",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const ScenePropertyLayout& layout = state.propertyLayout;
    const bool overlayOpen = actionMenu_.open || draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
                             outlinerDragPanelId_ >= 0 || modal_.kind != ModalKind::None ||
                             inlineEdit_.kind != InlineEditKind::None ||
                             propertyEdit_.field != ScenePropertyField::None;

    auto fieldEditing = [&](ScenePropertyField field) {
        return propertyEdit_.field == field && propertyEdit_.panelId == panel.id &&
               propertyEdit_.objectId == active->id;
    };
    auto drawEditableField = [&](const Rect& field, ScenePropertyField fieldId,
                                 const std::string& displayText) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool editing = fieldEditing(fieldId);
        Color border = editing ? (propertyEdit_.error.empty() ? theme_.fieldBorderFocus
                                                              : theme_.danger)
                               : theme_.fieldBorder;
        drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)), border);
        const float inset = S(TextInsetForField(*this, fieldId));
        if (editing) {
            RefreshScenePropertyEditScroll();
            const float textStart = field.x + inset - propertyEdit_.scrollX;
            const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
            drawList.SetScissor(field.inset(S(1.0f)));
            if (!propertyEdit_.text.empty() && propertyEdit_.HasSelection()) {
                const float startX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text,
                                                     propertyEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text,
                                                     propertyEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX, field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!propertyEdit_.text.empty()) {
                drawList.AddText(fonts_, textStart, baseline, propertyEdit_.text, kFaceRegular,
                                 inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - propertyEdit_.blinkStart);
            const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (caretVisible) {
                const float caretX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text, propertyEdit_.caret,
                                                     kFaceRegular, inputPx);
                drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(8.0f)},
                                 theme_.accent);
            }
            drawList.ResetScissor();
            drawList.SetScissor(contentClip);
        } else {
            const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
            if (maxWidth > 0.0f) {
                drawList.AddTextEllipsized(fonts_, field.x + inset,
                                           BaselineInRect(field, kFaceRegular, inputPx), displayText,
                                           kFaceRegular, inputPx, theme_.text, maxWidth);
            }
        }
    };

    // Object name: an object property, not a component.
    const Rect nameRowLabel{prop.x + padX, layout.nameField.y, std::max(0.0f, layout.nameField.x - prop.x - padX),
                            layout.nameField.h};
    drawList.AddTextEllipsized(fonts_, nameRowLabel.x,
                               BaselineInRect(nameRowLabel, kFaceRegular, bodyPx), "名称",
                               kFaceRegular, bodyPx, theme_.textDim, nameRowLabel.w);
    drawEditableField(layout.nameField, ScenePropertyField::Name, active->name);

    // "组件" category.
    const Rect componentsHeader = layout.componentsHeader;
    const bool componentsHover = !overlayOpen && componentsHeader.w > 0.0f &&
                                 componentsHeader.contains(mouseX_, mouseY_);
    if (componentsHover) {
        drawList.AddRoundedRect(componentsHeader.inset(S(1.0f)), S(5.0f), theme_.rowHover);
    }
    const float chevronSize = S(16.0f);
    const Rect componentsChevron{componentsHeader.x + S(2.0f),
                                 componentsHeader.center().y - chevronSize * 0.5f, chevronSize,
                                 chevronSize};
    icons::Chevron(drawList, componentsChevron, state.componentsExpanded, theme_.textDim);
    drawList.AddText(fonts_, componentsHeader.x + S(22.0f),
                     BaselineInRect(componentsHeader, kFaceBold, bodyPx), "组件", kFaceBold,
                     bodyPx, theme_.text);
    {
        const std::string countText = "1";
        const float countWidth = fonts_.Measure(countText, kFaceRegular, bodyPx);
        drawList.AddText(fonts_, componentsHeader.right() - S(8.0f) - countWidth,
                         BaselineInRect(componentsHeader, kFaceRegular, bodyPx), countText,
                         kFaceRegular, bodyPx, theme_.textFaint);
    }

    if (state.componentsExpanded) {
        const Rect card = layout.transformCard;
        if (card.w > 1.0f && card.h > 1.0f) {
            drawList.AddRoundedRect(card, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(card, S(7.0f), std::max(1.0f, S(1.0f)), theme_.divider);
        }
        const Rect header = layout.transformHeader;
        const bool headerHover = !overlayOpen && header.w > 0.0f &&
                                 header.contains(mouseX_, mouseY_);
        const Rect transformChevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                    chevronSize, chevronSize};
        icons::Chevron(drawList, transformChevron, state.transformExpanded, theme_.textDim);
        drawList.AddText(fonts_, header.x + S(22.0f),
                         BaselineInRect(header, kFaceBold, titlePx), "Transform", kFaceBold,
                         titlePx, headerHover ? theme_.text : theme_.text);
        const float transformWidth = fonts_.Measure("Transform", kFaceBold, titlePx);
        const Rect subRect{header.x + S(22.0f) + transformWidth + S(8.0f), header.y,
                           std::max(0.0f, header.right() - (header.x + S(22.0f) + transformWidth + S(8.0f))),
                           header.h};
        if (subRect.w > 0.0f) {
            drawList.AddTextEllipsized(fonts_, subRect.x,
                                       BaselineInRect(subRect, kFaceRegular, bodyPx), "变换",
                                       kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
        }
        if (state.transformExpanded) {
            static const char* kRowLabels[3] = {"位置", "旋转 (°)", "缩放"};
            for (int row = 0; row < 3; ++row) {
                const Rect firstField = layout.fields[1 + row * 3];
                if (firstField.w <= 1.0f || firstField.h <= 1.0f) {
                    break;
                }
                const Rect labelRect{
                    prop.x + padX + S(8.0f), firstField.y,
                    std::max(0.0f, firstField.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                    firstField.h};
                if (labelRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, labelRect.x,
                                               BaselineInRect(labelRect, kFaceRegular, bodyPx),
                                               kRowLabels[row], kFaceRegular, bodyPx,
                                               theme_.textDim, labelRect.w);
                }
                for (int column = 0; column < 3; ++column) {
                    const ScenePropertyField fieldId =
                        static_cast<ScenePropertyField>(1 + row * 3 + column);
                    const int index = static_cast<int>(fieldId);
                    const Rect field = layout.fields[index];
                    if (field.w <= 1.0f || field.h <= 1.0f) {
                        continue;
                    }
                    drawEditableField(field, fieldId, FormatSceneNumber(SceneFieldValue(*active, fieldId)));
                    const char* axisLabel = column == 0 ? "X" : (column == 1 ? "Y" : "Z");
                    const Rect axisRect{field.x + S(7.0f), field.y, S(12.0f), field.h};
                    const int axisPx = Px(11.0f);
                    drawList.AddText(fonts_, axisRect.x,
                                     BaselineInRect(axisRect, kFaceBold, axisPx), axisLabel,
                                     kFaceBold, axisPx, AxisColorForTheme(theme_, column));
                }
            }
        }
    }
    drawList.ResetScissor();

    if (fieldEditing(ScenePropertyField::Name) && !propertyEdit_.error.empty()) {
        const int errorPx = Px(12.0f);
        const Rect field = layout.nameField;
        const float errorWidth = fonts_.Measure(propertyEdit_.error, kFaceRegular, errorPx);
        const float boxWidth =
            std::min(std::max(S(48.0f), errorWidth + S(14.0f)),
                     std::max(S(48.0f), prop.right() - field.x - S(8.0f)));
        const float boxHeight = S(22.0f);
        float boxY = field.bottom() + S(2.0f);
        if (boxY + boxHeight > prop.bottom() - S(2.0f)) {
            boxY = field.y - boxHeight - S(2.0f);
        }
        const Rect box{field.x, boxY, boxWidth, boxHeight};
        drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
        drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)), theme_.danger);
        drawList.AddTextEllipsized(fonts_, box.x + S(7.0f),
                                   BaselineInRect(box, kFaceRegular, errorPx), propertyEdit_.error,
                                   kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
    }
}

void EditorWorkspace::DrawActionSubmenu(DrawList& drawList, float alpha, float slide) {
    if (!actionMenu_.open || !actionMenu_.submenuOpen || ContextMenuSubmenuCount() <= 0) {
        return;
    }
    const float subAnimation = EaseOutCubic(actionMenu_.submenuAnim);
    if (subAnimation <= 0.001f) {
        return;
    }
    Rect menu = actionMenu_.submenuRect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float subAlpha = alpha * subAnimation;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, subAlpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, subAlpha));
    const int itemPx = Px(13.0f);
    const int subCount = ContextMenuSubmenuCount();
    for (int i = 0; i < subCount; ++i) {
        Rect item = actionMenu_.submenuItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.submenuEnabled[i];
        const bool pressed = enabled && actionMenu_.pressedSubmenuItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.submenuItemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * subAlpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx), ContextMenuSubmenuLabel(i),
                         kFaceRegular, itemPx, WithOpacity(textColor, subAlpha));
    }
}

} // namespace intro
