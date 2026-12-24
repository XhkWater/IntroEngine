#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "font.h"
#include "theme.h"
#include "ui_types.h"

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

struct ValueSettingsChoice {
    int id = -1;
    std::string name;
    bool selected = false;
};

// Independent, draggable native window hosting one compact settings option:
// either the scene's default camera or the project's default scene. The value
// can be chosen through the 选择 button (an inline outliner-like camera list or
// the project scene picker) or by dragging an item onto the option card.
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
    std::function<std::vector<ValueSettingsChoice>()> getChoices;
    std::function<bool(int)> onChooseId;
    std::function<bool(const std::filesystem::path&)> onChoosePath;
    std::function<void()> onBrowse;

    // Cross-window drag state, set by the host before each RenderFrame.
    void SetCameraDragState(bool active, bool valid, int objectId, const std::string& name,
                            bool released);
    void SetFileDragState(bool active, bool valid, const std::filesystem::path& path,
                          bool released);

    // Preview / self-test helpers.
    bool ChooserOpen() const { return chooserOpen_; }
    bool DropFilesForPreview(const std::vector<std::filesystem::path>& paths);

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
    bool ApplyFileDrop(const std::filesystem::path& path);
    bool ApplyChoice(int id);
    int ChooserRowAt(float x, float y) const;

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
    std::vector<std::filesystem::path> pendingDrops_;

    Rect bounds_{};
    Rect titleRect_{};
    Rect subtitleRect_{};
    Rect cardRect_{};
    Rect valueRect_{};
    Rect buttonRect_{};
    Rect hintRect_{};
    Rect chooserRect_{};
    Rect chooserHeaderRect_{};
    Rect chooserListRect_{};

    bool chooserOpen_ = false;
    float chooserScroll_ = 0.0f;
    std::vector<ValueSettingsChoice> choices_;
    float lastMouseX_ = 0.0f;
    float lastMouseY_ = 0.0f;

    bool cameraDragActive_ = false;
    bool cameraDragValid_ = false;
    int cameraDragId_ = -1;
    std::string cameraDragName_;
    bool cameraDragReleased_ = false;
    bool fileDragActive_ = false;
    bool fileDragValid_ = false;
    std::filesystem::path fileDragPath_;
    bool fileDragReleased_ = false;
};

} // namespace intro
