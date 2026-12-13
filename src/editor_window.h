#pragma once

#include <string>

#include <windows.h>

struct GLFWwindow;

namespace intro {

class EditorWindow {
public:
    EditorWindow() = default;
    ~EditorWindow();

    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    bool Create(const std::string& projectName, bool darkTheme, bool showWindow = true);
    void Destroy();
    void ApplyTheme(bool darkTheme);

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    GLFWwindow* Window() const { return window_; }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    static HBRUSH MakeBackgroundBrush(bool dark);

    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    bool dark_ = true;
};

} // namespace intro
