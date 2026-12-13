#pragma once

#include <functional>
#include <string>

#include <windows.h>

namespace intro {

enum class TrayCommand {
    ShowStartPage,
    Exit,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Add(HICON icon, const std::wstring& tooltip);
    void Remove();
    bool IsAdded() const { return added_; }

    std::function<void(TrayCommand)> onCommand;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    bool EnsureWindow();
    void AddIcon();
    void ShowContextMenu();

    HWND hwnd_ = nullptr;
    HICON icon_ = nullptr;
    bool added_ = false;
    UINT taskbarCreatedMessage_ = 0;
    std::wstring tooltip_ = L"Intro Engine";
};

} // namespace intro
