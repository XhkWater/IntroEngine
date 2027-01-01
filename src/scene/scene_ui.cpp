#include "scene/scene.h"

#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace intro {

bool SceneComponentIsUi(SceneComponentType type) {
    const int value = static_cast<int>(type);
    return value >= static_cast<int>(SceneComponentType::UIImage) &&
           value <= static_cast<int>(SceneComponentType::UIPanel);
}

SceneComponentType SceneUiComponentType(SceneUiWidgetType type) {
    return static_cast<SceneComponentType>(
        static_cast<int>(SceneComponentType::UIImage) + static_cast<int>(type));
}

SceneUiWidgetType SceneUiWidgetTypeFromComponent(SceneComponentType type) {
    const int value = static_cast<int>(type) - static_cast<int>(SceneComponentType::UIImage);
    return static_cast<SceneUiWidgetType>(std::clamp(value, 0, 6));
}

const char* SceneUiWidgetTypeName(SceneUiWidgetType type) {
    switch (type) {
    case SceneUiWidgetType::Image: return "UIImage";
    case SceneUiWidgetType::Text: return "UIText";
    case SceneUiWidgetType::Button: return "UIButton";
    case SceneUiWidgetType::Checkbox: return "UICheckbox";
    case SceneUiWidgetType::Slider: return "UISlider";
    case SceneUiWidgetType::InputField: return "UIInputField";
    case SceneUiWidgetType::Panel: return "UIPanel";
    }
    return "UIImage";
}

const char* SceneUiWidgetTypeDisplayName(SceneUiWidgetType type) {
    switch (type) {
    case SceneUiWidgetType::Image: return "UI 图片";
    case SceneUiWidgetType::Text: return "UI 文本";
    case SceneUiWidgetType::Button: return "UI 按钮";
    case SceneUiWidgetType::Checkbox: return "UI 复选框";
    case SceneUiWidgetType::Slider: return "UI 滑动条";
    case SceneUiWidgetType::InputField: return "UI 输入框";
    case SceneUiWidgetType::Panel: return "UI 面板";
    }
    return "UI 图片";
}

const char* SceneUiHudAnchorDisplayName(int anchor) {
    switch (static_cast<SceneUiHudAnchor>(std::clamp(anchor, 0, 6))) {
    case SceneUiHudAnchor::TopLeft: return "左上";
    case SceneUiHudAnchor::TopCenter: return "上中";
    case SceneUiHudAnchor::TopRight: return "右上";
    case SceneUiHudAnchor::BottomLeft: return "左下";
    case SceneUiHudAnchor::BottomCenter: return "下中";
        case SceneUiHudAnchor::BottomRight: return "右下";
        case SceneUiHudAnchor::Center: return "居中";
    }
    return "左上";
}

bool SceneUiWidgetTypeFromName(const std::string& name, SceneUiWidgetType& out) {
    for (int i = 0; i <= static_cast<int>(SceneUiWidgetType::Panel); ++i) {
        const SceneUiWidgetType type = static_cast<SceneUiWidgetType>(i);
        if (name == SceneUiWidgetTypeName(type)) {
            out = type;
            return true;
        }
    }
    return false;
}

Vec2 SceneUiLogicalSize(SceneUiWidgetType type) {
    switch (type) {
    case SceneUiWidgetType::Image: return {480.0f, 270.0f};
    case SceneUiWidgetType::Text: return {480.0f, 120.0f};
    case SceneUiWidgetType::Button: return {320.0f, 88.0f};
    case SceneUiWidgetType::Checkbox: return {320.0f, 64.0f};
    case SceneUiWidgetType::Slider: return {360.0f, 64.0f};
    case SceneUiWidgetType::InputField: return {420.0f, 72.0f};
    case SceneUiWidgetType::Panel: return {960.0f, 540.0f};
    }
    return {320.0f, 88.0f};
}

SceneUiElement MakeDefaultSceneUiElement(SceneUiWidgetType type) {
    SceneUiElement ui;
    ui.type = type;
    ui.cornerRadius = 14.0f;
    ui.padding = 16.0f;
    ui.fontSize = 32.0f;
    switch (type) {
    case SceneUiWidgetType::Panel:
        ui.backgroundColor = {24, 32, 46, 210};
        ui.textColor = {245, 247, 250, 255};
        ui.cornerRadius = 18.0f;
        ui.padding = 0.0f;
        break;
    case SceneUiWidgetType::Image:
        ui.backgroundColor = {24, 32, 46, 235};
        ui.textColor = {148, 163, 184, 255};
        ui.text = "图片";
        break;
    case SceneUiWidgetType::Text:
        ui.backgroundColor = {0, 0, 0, 0};
        ui.textColor = {245, 247, 250, 255};
        ui.text = "文本";
        ui.fontSize = 36.0f;
        ui.cornerRadius = 10.0f;
        break;
    case SceneUiWidgetType::Button:
        ui.backgroundColor = {37, 99, 235, 255};
        ui.hoverColor = {59, 130, 246, 255};
        ui.pressedColor = {29, 78, 216, 255};
        ui.textColor = {255, 255, 255, 255};
        ui.text = "按钮";
        ui.cornerRadius = 16.0f;
        break;
    case SceneUiWidgetType::Checkbox:
        ui.backgroundColor = {0, 0, 0, 0};
        ui.accentColor = {96, 165, 250, 255};
        ui.textColor = {241, 245, 249, 255};
        ui.text = "复选框";
        ui.fontSize = 28.0f;
        ui.cornerRadius = 8.0f;
        ui.padding = 10.0f;
        break;
    case SceneUiWidgetType::Slider:
        ui.backgroundColor = {0, 0, 0, 0};
        ui.accentColor = {96, 165, 250, 255};
        ui.textColor = {226, 232, 240, 255};
        ui.fontSize = 24.0f;
        ui.value = 0.5f;
        ui.minValue = 0.0f;
        ui.maxValue = 1.0f;
        ui.cornerRadius = 8.0f;
        break;
    case SceneUiWidgetType::InputField:
        ui.backgroundColor = {17, 24, 39, 235};
        ui.accentColor = {96, 165, 250, 255};
        ui.textColor = {248, 250, 252, 255};
        ui.placeholder = "请输入…";
        ui.cornerRadius = 10.0f;
        ui.padding = 16.0f;
        ui.textRectTopLeft = {-210.0f, 36.0f};
        ui.textRectBottomRight = {210.0f, -36.0f};
        break;
    }
    NormalizeSceneUiElement(ui);
    return ui;
}

void NormalizeSceneUiElement(SceneUiElement& ui) {
    ui.hudDesignSize.x = std::clamp(std::isfinite(ui.hudDesignSize.x) ? ui.hudDesignSize.x : 1920.0f,
                                    16.0f, 16384.0f);
    ui.hudDesignSize.y = std::clamp(std::isfinite(ui.hudDesignSize.y) ? ui.hudDesignSize.y : 1080.0f,
                                    16.0f, 16384.0f);
    ui.panelSize.x = std::clamp(std::isfinite(ui.panelSize.x) ? ui.panelSize.x : 960.0f,
                                16.0f, 16384.0f);
    ui.panelSize.y = std::clamp(std::isfinite(ui.panelSize.y) ? ui.panelSize.y : 540.0f,
                                16.0f, 16384.0f);
    ui.hudAnchor = std::clamp(ui.hudAnchor, 0, 6);
    ui.layer = std::clamp(std::isfinite(static_cast<float>(ui.layer)) ? ui.layer : 0,
                          -10000, 10000);
    if (!std::isfinite(ui.textRectTopLeft.x) || !std::isfinite(ui.textRectTopLeft.y)) {
        ui.textRectTopLeft = {-240.0f, 60.0f};
    }
    if (!std::isfinite(ui.textRectBottomRight.x) || !std::isfinite(ui.textRectBottomRight.y)) {
        ui.textRectBottomRight = {240.0f, -60.0f};
    }
    if (ui.textRectBottomRight.x < ui.textRectTopLeft.x) {
        std::swap(ui.textRectTopLeft.x, ui.textRectBottomRight.x);
    }
    if (ui.textRectTopLeft.y < ui.textRectBottomRight.y) {
        std::swap(ui.textRectTopLeft.y, ui.textRectBottomRight.y);
    }
    if (ui.textRectBottomRight.x - ui.textRectTopLeft.x < 16.0f) {
        ui.textRectBottomRight.x = ui.textRectTopLeft.x + 16.0f;
    }
    if (ui.textRectTopLeft.y - ui.textRectBottomRight.y < 16.0f) {
        ui.textRectBottomRight.y = ui.textRectTopLeft.y - 16.0f;
    }
    ui.fontSize = std::clamp(std::isfinite(ui.fontSize) ? ui.fontSize : 32.0f, 6.0f, 256.0f);
    ui.cornerRadius =
        std::clamp(std::isfinite(ui.cornerRadius) ? ui.cornerRadius : 0.0f, 0.0f, 512.0f);
    ui.padding = std::clamp(std::isfinite(ui.padding) ? ui.padding : 0.0f, 0.0f, 256.0f);
    ui.opacity = std::clamp(std::isfinite(ui.opacity) ? ui.opacity : 1.0f, 0.0f, 1.0f);
    if (!std::isfinite(ui.minValue)) ui.minValue = 0.0f;
    if (!std::isfinite(ui.maxValue)) ui.maxValue = 1.0f;
    if (ui.maxValue < ui.minValue) std::swap(ui.maxValue, ui.minValue);
    if (ui.maxValue - ui.minValue < 1.0e-6f) ui.maxValue = ui.minValue + 1.0e-6f;
    if (!std::isfinite(ui.step)) ui.step = 0.0f;
    ui.step = std::clamp(ui.step, 0.0f, ui.maxValue - ui.minValue);
    if (!std::isfinite(ui.value)) ui.value = ui.minValue;
    ui.value = std::clamp(ui.value, ui.minValue, ui.maxValue);
    ui.maxLength = std::clamp(ui.maxLength, 0, 4096);
    if (ui.inputText.size() > static_cast<size_t>(std::max(1, ui.maxLength) * 4)) {
        // Truncation by code point happens in the interaction layer; the hard
        // bound here only keeps hand-edited / scripted strings finite.
        size_t bytes = std::min(ui.inputText.size(),
                                static_cast<size_t>(std::max(1, ui.maxLength) * 4));
        while (bytes > 0 && (static_cast<unsigned char>(ui.inputText[bytes]) & 0xC0) == 0x80) {
            --bytes;
        }
        ui.inputText.resize(bytes);
    }
}

int SceneDocument::NearestUiPanelAncestor(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    if (object == nullptr) {
        return -1;
    }
    int current = object->parentObjectId;
    size_t guard = 0;
    while (current != -1 && guard++ <= Objects().size()) {
        const SceneObject* parent = FindObject(current);
        if (parent == nullptr) {
            break;
        }
        if (parent->ui.has_value() && parent->ui->type == SceneUiWidgetType::Panel) {
            return parent->id;
        }
        current = parent->parentObjectId;
    }
    return -1;
}

int SceneDocument::AddUiPanelObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = RootCollection();
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(Tr("UI 面板"));
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.ui = MakeDefaultSceneUiElement(SceneUiWidgetType::Panel);
    object.components.push_back(SceneComponentType::UIPanel);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::EnsureUiPanelForObject(int objectId) {
    const SceneObject* object = FindObject(objectId);
    if (object == nullptr) {
        return -1;
    }
    const int existing = NearestUiPanelAncestor(objectId);
    if (existing >= 0) {
        return existing;
    }
    if (object->ui.has_value() && object->ui->type == SceneUiWidgetType::Panel) {
        return objectId;
    }
    const int collectionId = object->collectionId;
    const int panelId = AddUiPanelObject(collectionId);
    if (!SetObjectParent(objectId, panelId, SceneParentMode::Object)) {
        std::string ignored;
        (void)DeleteObject(panelId);
        return -1;
    }
    return panelId;
}

int SceneDocument::AddUiObject(int collectionId, SceneUiWidgetType type, int panelId) {
    if (type == SceneUiWidgetType::Panel) {
        return AddUiPanelObject(collectionId);
    }
    if (!IsCollection(collectionId)) {
        collectionId = RootCollection();
    }
    const SceneObject* panel = FindObject(panelId);
    if (panel == nullptr || !panel->ui.has_value() ||
        panel->ui->type != SceneUiWidgetType::Panel) {
        panelId = -1;
        // Prefer a panel that already lives in the target collection.
        for (const SceneObject& candidate : objects_) {
            if (candidate.collectionId == collectionId && candidate.ui.has_value() &&
                candidate.ui->type == SceneUiWidgetType::Panel) {
                panelId = candidate.id;
                break;
            }
        }
        if (panelId < 0) {
            for (const SceneObject& candidate : objects_) {
                if (candidate.ui.has_value() &&
                    candidate.ui->type == SceneUiWidgetType::Panel) {
                    panelId = candidate.id;
                    break;
                }
            }
        }
        if (panelId < 0) {
            panelId = AddUiPanelObject(collectionId);
        }
    }
    const int id = AddEmptyObject(collectionId);
    if (id < 0) {
        return -1;
    }
    if (!SetObjectParent(id, panelId, SceneParentMode::Object)) {
        std::string ignored;
        (void)DeleteObject(id);
        return -1;
    }
    std::string error;
    if (!AddComponent(id, SceneUiComponentType(type), error)) {
        (void)DeleteObject(id);
        return -1;
    }
    (void)RenameObject(id, UniqueObjectName(Tr(SceneUiWidgetTypeDisplayName(type))), error);
    return id;
}

bool SceneDocument::SubtreeUiValidUnderParent(int objectId, int newParentObjectId) const {
    if (!IsObject(objectId)) {
        return false;
    }
    bool parentHasPanel = false;
    for (int parent = newParentObjectId; parent != -1;) {
        const SceneObject* object = FindObject(parent);
        if (object == nullptr) {
            break;
        }
        if (object->ui.has_value() && object->ui->type == SceneUiWidgetType::Panel) {
            parentHasPanel = true;
            break;
        }
        parent = object->parentObjectId;
    }
    for (int id : ObjectSubtreeIds(objectId)) {
        const SceneObject* object = FindObject(id);
        if (object == nullptr || !object->ui.has_value() ||
            object->ui->type == SceneUiWidgetType::Panel) {
            continue;
        }
        // A panel inside the moved subtree travels with the widget. Otherwise
        // the widget needs a panel somewhere above the subtree root.
        bool insidePanel = false;
        for (int parent = object->parentObjectId;
             parent != -1 && IsAncestorObject(objectId, parent);) {
            const SceneObject* ancestor = FindObject(parent);
            if (ancestor == nullptr) {
                break;
            }
            if (ancestor->ui.has_value() &&
                ancestor->ui->type == SceneUiWidgetType::Panel) {
                insidePanel = true;
                break;
            }
            parent = ancestor->parentObjectId;
        }
        if (!insidePanel && !parentHasPanel) {
            return false;
        }
    }
    return true;
}

void SceneDocument::MigrateLegacyUi() {
    std::vector<int> legacy;
    for (const SceneObject& object : objects_) {
        if (object.ui.has_value() && object.ui->type != SceneUiWidgetType::Panel &&
            NearestUiPanelAncestor(object.id) < 0) {
            legacy.push_back(object.id);
        }
    }
    if (legacy.empty()) {
        return;
    }
    // HUD widgets sharing a design resolution belong to one screen panel.
    std::vector<std::pair<std::pair<long long, long long>, int>> hudPanels;
    int worldPanel = -1;
    for (int id : legacy) {
        const SceneObject* object = FindObject(id);
        if (object == nullptr || !object->ui.has_value() ||
            NearestUiPanelAncestor(id) >= 0) {
            continue;
        }
        const bool legacyHud = object->ui->hud;
        const Vec2 design = object->ui->hudDesignSize;
        const Vec3 position = object->transform.position;
        const Vec3 scale = object->transform.scale;
        int panelId = -1;
        if (legacyHud) {
            const long long width = std::llround(design.x);
            const long long height = std::llround(design.y);
            for (const auto& entry : hudPanels) {
                if (entry.first.first == width && entry.first.second == height) {
                    panelId = entry.second;
                    break;
                }
            }
            if (panelId < 0) {
                panelId = AddUiPanelObject(object->collectionId);
                if (SceneObject* panel = FindObject(panelId)) {
                    panel->name = UniqueObjectName(Tr("HUD 面板"));
                    panel->ui->hud = true;
                    panel->ui->hudDesignSize = design;
                    panel->ui->panelSize = design;
                    panel->ui->backgroundColor = {0, 0, 0, 0};
                    panel->ui->cornerRadius = 0.0f;
                }
                hudPanels.push_back({{width, height}, panelId});
            }
        } else {
            if (worldPanel < 0) {
                worldPanel = AddUiPanelObject(object->collectionId);
                if (SceneObject* panel = FindObject(worldPanel)) {
                    panel->name = UniqueObjectName(Tr("UI 面板"));
                    panel->ui->hud = false;
                    // 10000 design pixels = 100 world units, with the panel
                    // centred on the legacy widget's world origin.
                    panel->ui->panelSize = {10000.0f, 10000.0f};
                    panel->ui->backgroundColor = {0, 0, 0, 0};
                    panel->ui->cornerRadius = 0.0f;
                }
            }
            panelId = worldPanel;
        }
        SceneObject* widget = FindObject(id);
        if (widget == nullptr || panelId < 0) {
            continue;
        }
        if (legacyHud) {
            // Old HUD X/Y were already viewport-centre offsets in design
            // pixels, which is exactly the new panel-relative layout.
            widget->transform.position = {position.x, position.y, 0.0f};
            widget->transform.rotation = {0.0f, 0.0f, 0.0f};
            widget->transform.scale.z = 1.0f;
        } else {
            // Old world widgets were XZ billboards with one world unit per
            // 100 logical pixels; the new panel maps design pixels the same
            // way, so (x, z) becomes design-space (x, y) in hundreds.
            widget->transform.position = {position.x * 100.0f, position.z * 100.0f, 0.0f};
            widget->transform.rotation = {0.0f, 0.0f, 0.0f};
            widget->transform.scale = {scale.x, scale.z, 1.0f};
        }
        widget->ui->hud = false;
        if (!SetObjectParent(id, panelId, SceneParentMode::Object)) {
            continue;
        }
    }
}

} // namespace intro
