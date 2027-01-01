#include "app/tray.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/platform.h"

#include <shellapi.h>

namespace intro {
namespace {

constexpr UINT kTrayCallbackMessage = WM_APP + 1;
constexpr UINT kTrayIconId = 1;
constexpr UINT kCommandShow = 1;
constexpr UINT kCommandExit = 2;
const wchar_t* kTrayWindowClass = L"IntroEngineTrayWindow";

} // namespace

TrayIcon::~TrayIcon() { Remove(); }

bool TrayIcon::EnsureWindow() {
    if (hwnd_) {
        return true;
    }
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &TrayIcon::WindowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kTrayWindowClass;
    RegisterClassExW(&windowClass);

    // A hidden top-level window lets us receive TaskbarCreated broadcasts,
    // unlike a message-only window. It is never shown.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kTrayWindowClass, L"", WS_POPUP, 0, 0, 0, 0,
                            nullptr, nullptr, instance, this);
    if (!hwnd_) {
        LogError("Could not create the tray message window (error %lu)", GetLastError());
        return false;
    }
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
    return true;
}

bool TrayIcon::Add(HICON icon, const std::wstring& tooltip) {
    if (!EnsureWindow()) {
        return false;
    }
    if (icon_ && icon_ != icon) {
        DestroyIcon(icon_);
    }
    icon_ = icon;
    tooltip_ = tooltip;
    AddIcon();
    return added_;
}

void TrayIcon::AddIcon() {
    if (!hwnd_ || !icon_) {
        return;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = kTrayIconId;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayCallbackMessage;
    data.hIcon = icon_;
    wcsncpy_s(data.szTip, tooltip_.c_str(), _TRUNCATE);

    if (!Shell_NotifyIconW(NIM_ADD, &data)) {
        LogWarn("Shell_NotifyIcon(NIM_ADD) failed");
        added_ = false;
        return;
    }
    data.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &data);
    added_ = true;
}

void TrayIcon::Remove() {
    if (added_ && hwnd_) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = hwnd_;
        data.uID = kTrayIconId;
        Shell_NotifyIconW(NIM_DELETE, &data);
        added_ = false;
    }
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
}

void TrayIcon::ShowContextMenu() {
    if (!hwnd_) {
        return;
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    AppendMenuW(menu, MF_STRING, kCommandShow,
                platform::Utf8ToWide(Tr("显示起始页")).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCommandExit,
                platform::Utf8ToWide(Tr("退出 Intro Engine")).c_str());

    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(hwnd_);
    const UINT command = TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_BOTTOMALIGN, cursor.x,
        cursor.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);

    if (command == kCommandShow && onCommand) {
        onCommand(TrayCommand::ShowStartPage);
    } else if (command == kCommandExit && onCommand) {
        onCommand(TrayCommand::Exit);
    }
}

LRESULT CALLBACK TrayIcon::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    TrayIcon* self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT TrayIcon::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMessage_ != 0 && message == taskbarCreatedMessage_) {
        AddIcon();
        return 0;
    }
    if (message == kTrayCallbackMessage) {
        const UINT event = LOWORD(lParam);
#ifdef NIN_SELECT
        const bool activate = event == NIN_SELECT || event == NIN_KEYSELECT;
#else
        const bool activate = false;
#endif
        if (activate || event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK) {
            if (onCommand) {
                onCommand(TrayCommand::ShowStartPage);
            }
        } else if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
            ShowContextMenu();
        }
        return 0;
    }
    if (message == WM_COMMAND) {
        const UINT command = LOWORD(wParam);
        if (command == kCommandShow && onCommand) {
            onCommand(TrayCommand::ShowStartPage);
        } else if (command == kCommandExit && onCommand) {
            onCommand(TrayCommand::Exit);
        }
        return 0;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

} // namespace intro
