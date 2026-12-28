#include "scene/scene.h"

#include <algorithm>
#include <cmath>

namespace intro {

bool SceneComponentIsUi(SceneComponentType type) {
    const int value = static_cast<int>(type);
    return value >= static_cast<int>(SceneComponentType::UIImage) &&
           value <= static_cast<int>(SceneComponentType::UIInputField);
}

SceneComponentType SceneUiComponentType(SceneUiWidgetType type) {
    return static_cast<SceneComponentType>(
        static_cast<int>(SceneComponentType::UIImage) + static_cast<int>(type));
}

SceneUiWidgetType SceneUiWidgetTypeFromComponent(SceneComponentType type) {
    const int value = static_cast<int>(type) - static_cast<int>(SceneComponentType::UIImage);
    return static_cast<SceneUiWidgetType>(std::clamp(value, 0, 5));
}

const char* SceneUiWidgetTypeName(SceneUiWidgetType type) {
    switch (type) {
    case SceneUiWidgetType::Image: return "UIImage";
    case SceneUiWidgetType::Text: return "UIText";
    case SceneUiWidgetType::Button: return "UIButton";
    case SceneUiWidgetType::Checkbox: return "UICheckbox";
    case SceneUiWidgetType::Slider: return "UISlider";
    case SceneUiWidgetType::InputField: return "UIInputField";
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
    }
    return "UI 图片";
}

bool SceneUiWidgetTypeFromName(const std::string& name, SceneUiWidgetType& out) {
    for (int i = 0; i <= static_cast<int>(SceneUiWidgetType::InputField); ++i) {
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

} // namespace intro
