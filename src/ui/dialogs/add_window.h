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

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class AddPage;
class DrawList;
class UiRenderer;
class VulkanContext;

// Top-level "添加" window opened by File -> Add. It hosts an AddPage.
class AddWindow {
public:
    AddWindow();
    ~AddWindow();

    AddWindow(const AddWindow&) = delete;
    AddWindow& operator=(const AddWindow&) = delete;

    bool Create(const std::filesystem::path& projectRoot, bool darkTheme,
                bool showWindow = true, bool enableValidation = false,
                GLFWwindow* anchor = nullptr);
    void Destroy();
    void ApplyTheme(bool darkTheme);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    GLFWwindow* Window() const { return window_; }
    const AddPage& Page() const { return *page_; }
    AddPage& Page() { return *page_; }
    // Forwarded from the page after a scene file was created.
    std::function<void(const std::filesystem::path&)> onSceneCreated;
    // Forwarded from the page after a valid material blueprint was created.
    std::function<void(const std::filesystem::path&)> onMaterialCreated;
    // Forwarded from the page after a script template was created.
    std::function<void(const std::filesystem::path&)> onScriptCreated;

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
    std::unique_ptr<AddPage> page_;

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
};

} // namespace intro
