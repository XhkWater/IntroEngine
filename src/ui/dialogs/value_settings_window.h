#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "render/font.h"
#include "render/theme.h"
#include "core/ui_types.h"
#include "ui/text_edit.h"

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class DrawList;
class UiRenderer;
class VulkanContext;

enum class ValueSettingsKind {
    SceneDefaultCamera,
    ProjectDefaultScene,
};

enum class ProjectSettingsTab {
    General = 0,
    GameRender = 1,
};

struct ValueSettingsChoice {
    int id = -1;
    std::string name;
    bool selected = false;
};

// Independent, draggable native window hosting one compact settings option:
// either the scene's default camera or the project's default scene. The value
// is chosen through the 选择 button (an inline outliner-like camera list or the
// project scene picker); dragging from the main window is intentionally not
// supported.
class ValueSettingsWindow {
public:
    ValueSettingsWindow();
    ~ValueSettingsWindow();

    ValueSettingsWindow(const ValueSettingsWindow&) = delete;
    ValueSettingsWindow& operator=(const ValueSettingsWindow&) = delete;

    bool Create(ValueSettingsKind kind, bool darkTheme, bool showWindow = true,
                bool enableValidation = false, GLFWwindow* anchor = nullptr);
    void Destroy();
    void ApplyTheme(bool darkTheme);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    GLFWwindow* Window() const { return window_; }
    ValueSettingsKind Kind() const { return kind_; }

    // Read live display data from the owning workspace.
    std::function<std::string()> getDisplayValue;
    // Project settings: editable project name stored in project.intro.
    std::function<std::string()> getNameDisplayValue;
    std::function<bool(const std::string&, std::string*)> onSetProjectName;
    // Project settings: current FixedUpdate interval formatted for display.
    std::function<std::string()> getFixedDisplayValue;
    std::function<std::vector<ValueSettingsChoice>()> getChoices;
    std::function<bool(int)> onChooseId;
    std::function<bool(const std::filesystem::path&)> onChoosePath;
    std::function<void()> onBrowse;
    // Project settings: the editable 包含场景 list. `selected` marks the
    // default scene; `name` is the project-relative scene path shown in the UI.
    std::function<std::vector<ValueSettingsChoice>()> getIncludedScenes;
    std::function<bool(const std::string&)> onRemoveIncludedScene;
    std::function<void()> onAddIncluded;
    void SetSceneMessage(const std::string& message, bool error = true);
    // Project settings: called with the parsed FixedUpdate interval on Enter.
    std::function<bool(float)> onSetFixedInterval;
    // Project settings: offline render mode settings ("renderFps" default 30,
    // "renderEndFrame" default 300), edited inline on Enter.
    std::function<std::string()> getRenderFpsDisplayValue;
    std::function<bool(int)> onSetRenderFps;
    std::function<std::string()> getRenderEndFrameDisplayValue;
    std::function<bool(int)> onSetRenderEndFrame;

    // Project settings: switch the left category tab (also used by tests).
    void SetProjectTab(ProjectSettingsTab tab);
    ProjectSettingsTab ProjectTab() const { return projectTab_; }
    Rect ProjectTabRect(ProjectSettingsTab tab) const {
        return tab == ProjectSettingsTab::General ? generalTabRect_ : gameRenderTabRect_;
    }
    Rect SidebarRect() const { return sidebarRect_; }

    // Preview / self-test helpers.
    bool ChooserOpen() const { return chooserOpen_; }
    int IncludedSceneRowCount() const {
        return static_cast<int>(includeRows_.size());
    }
    Rect IncludedSceneRowRect(int row) const {
        return row >= 0 && row < static_cast<int>(includeRows_.size())
                   ? includeRows_[static_cast<size_t>(row)]
                   : Rect{};
    }
    Rect IncludedSceneRemoveRect(int row) const {
        return row >= 0 && row < static_cast<int>(includeRemoveButtons_.size())
                   ? includeRemoveButtons_[static_cast<size_t>(row)]
                   : Rect{};
    }
    Rect IncludedSceneAddRect() const { return includeAddButton_; }
    Rect ProjectNameRect() const { return nameValueRect_; }
    bool ProjectNameEditing() const { return nameEditing_; }
    Rect IncludedSceneHintRect() const { return includeHintRect_; }
    Rect FixedHintRect() const { return hintRect_; }
    Rect RenderFpsRect() const { return renderFpsValueRect_; }
    Rect RenderEndFrameRect() const { return renderEndFrameValueRect_; }
    Rect DefaultSceneSelectRect() const { return buttonRect_; }
    const std::string& SceneMessage() const { return sceneMessage_; }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    static HBRUSH MakeBackgroundBrush(bool dark);

    static void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void CharCallback(GLFWwindow* window, unsigned int codepoint);
    static void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void ContentScaleCallback(GLFWwindow* window, float xscale, float yscale);

    UiInput BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                       int windowHeight) const;
    void ResetInputEdges();
    void ApplyCursor(CursorType cursor);
    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;
    void Layout();
    void Draw(DrawList& drawList, const UiInput& input);
    bool ApplyChoice(int id);
    int ChooserRowAt(float x, float y) const;
    int IncludedRowAt(float x, float y) const;

    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    bool dark_ = true;
    bool validationEnabled_ = false;
    Theme theme_ = MakeTheme(true);
    ValueSettingsKind kind_ = ValueSettingsKind::SceneDefaultCamera;

    FontAtlas fonts_;
    std::unique_ptr<VulkanContext> vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<DrawList> drawList_;

    GLFWcursor* handCursor_ = nullptr;
    GLFWcursor* ibeamCursor_ = nullptr;
    CursorType currentCursor_ = CursorType::Arrow;
    float scale_ = 1.0f;

    bool mouseDown_ = false;
    bool mousePressed_ = false;
    bool mouseReleased_ = false;
    bool mousePressedRight_ = false;
    bool mouseReleasedRight_ = false;
    float pendingScroll_ = 0.0f;
    float pendingScrollX_ = 0.0f;
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;

    Rect bounds_{};
    Rect titleRect_{};
    Rect subtitleRect_{};
    Rect sidebarRect_{};
    Rect generalTabRect_{};
    Rect gameRenderTabRect_{};
    ProjectSettingsTab projectTab_ = ProjectSettingsTab::General;
    Rect cardRect_{};
    Rect valueRect_{};
    Rect buttonRect_{};
    Rect hintRect_{};
    Rect chooserRect_{};
    Rect chooserHeaderRect_{};
    Rect chooserListRect_{};
    Rect nameCardRect_{};
    Rect nameValueRect_{};
    Rect fixedCardRect_{};
    Rect fixedValueRect_{};
    Rect renderFpsCardRect_{};
    Rect renderFpsValueRect_{};
    Rect renderEndFrameCardRect_{};
    Rect renderEndFrameValueRect_{};
    Rect includeCardRect_{};
    Rect includeHeaderRect_{};
    Rect includeListRect_{};
    Rect includeAddButton_{};
    Rect includeHintRect_{};
    Rect includeScrollTrack_{};
    std::vector<Rect> includeRows_;
    std::vector<Rect> includeRemoveButtons_;
    std::vector<bool> includeRemovable_;
    std::vector<std::string> includePaths_;
    float includeMaxScroll_ = 0.0f;

    bool chooserOpen_ = false;
    float chooserScroll_ = 0.0f;
    float includeScroll_ = 0.0f;
    std::vector<ValueSettingsChoice> choices_;
    std::string sceneMessage_;
    bool sceneMessageError_ = false;
    float lastMouseX_ = 0.0f;
    float lastMouseY_ = 0.0f;
    // Inline editors of the project's name and FixedUpdate interval.
    TextEditState nameEdit_;
    bool nameEditing_ = false;
    bool nameEditError_ = false;
    std::string nameEditMessage_;
    TextEditState fixedEdit_;
    bool fixedEditing_ = false;
    bool fixedEditError_ = false;
    TextEditState renderFpsEdit_;
    bool renderFpsEditing_ = false;
    bool renderFpsEditError_ = false;
    TextEditState renderEndFrameEdit_;
    bool renderEndFrameEditing_ = false;
    bool renderEndFrameEditError_ = false;

};

} // namespace intro
