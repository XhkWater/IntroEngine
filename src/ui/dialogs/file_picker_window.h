#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "ui/dialogs/file_picker.h"
#include "render/font.h"
#include "render/theme.h"
#include "core/ui_types.h"

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class DrawList;
class UiRenderer;
class VulkanContext;

// Independent, draggable native window hosting the self-drawn FilePicker page,
// styled after the Add window. Used for the start page's project folder
// selection, the scene editor's .iscene selection and the material
// blueprint's .imaterial selection.
class FilePickerWindow {
public:
    FilePickerWindow();
    ~FilePickerWindow();

    FilePickerWindow(const FilePickerWindow&) = delete;
    FilePickerWindow& operator=(const FilePickerWindow&) = delete;

    bool Create(FilePicker::Mode mode, const std::filesystem::path& root,
                const std::filesystem::path& initial, bool darkTheme,
                bool showWindow = true, bool enableValidation = false,
                GLFWwindow* anchor = nullptr);
    void Destroy();
    void ApplyTheme(bool darkTheme);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    GLFWwindow* Window() const { return window_; }
    FilePicker& Page() { return *page_; }
    const FilePicker& Page() const { return *page_; }

    std::function<void(const std::filesystem::path&)> onAccepted;
    std::function<void()> onCancelled;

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

    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    bool dark_ = true;
    bool validationEnabled_ = false;
    Theme theme_ = MakeTheme(true);

    FontAtlas fonts_;
    std::unique_ptr<VulkanContext> vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<DrawList> drawList_;
    std::unique_ptr<FilePicker> page_;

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
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;
    // Paths received through WM_DROPFILES from Windows Explorer/desktop.
    std::vector<std::filesystem::path> pendingDrops_;
};

} // namespace intro
