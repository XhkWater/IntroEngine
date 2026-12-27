#include "core/platform.h"

#include "core/log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <ctime>

#include <dwmapi.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace intro::platform {
namespace {

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &raw)) && raw) {
        std::filesystem::path path(raw);
        CoTaskMemFree(raw);
        return path;
    }
    if (raw) {
        CoTaskMemFree(raw);
    }
    return {};
}

COLORREF ToColorRef(int r, int g, int b) {
    return RGB(r, g, b);
}

int64_t FileTimeToUnix(const FILETIME& ft) {
    ULARGE_INTEGER value{};
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    constexpr uint64_t kEpochOffset = 11644473600ULL; // 1601 -> 1970, seconds
    if (value.QuadPart < kEpochOffset * 10000000ULL) {
        return 0;
    }
    return static_cast<int64_t>(value.QuadPart / 10000000ULL - kEpochOffset);
}

bool InRoundedRect(float x, float y, float left, float top, float right, float bottom,
                   float radius) {
    const float cx = std::clamp(x, left + radius, right - radius);
    const float cy = std::clamp(y, top + radius, bottom - radius);
    const float dx = x - cx;
    const float dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

bool InRect(float x, float y, float left, float top, float right, float bottom) {
    return x >= left && x <= right && y >= top && y <= bottom;
}

} // namespace

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), out.data(), length);
    return out;
}

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length, nullptr, nullptr);
    return out;
}

std::filesystem::path PathFromUtf8(const std::string& text) {
    return std::filesystem::path(Utf8ToWide(text));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    return WideToUtf8(path.wstring());
}

std::filesystem::path AppDataDir() {
    auto roaming = KnownFolder(FOLDERID_RoamingAppData);
    if (roaming.empty()) {
        const wchar_t* appData = _wgetenv(L"APPDATA");
        if (appData) {
            roaming = appData;
        }
    }
    if (roaming.empty()) {
        roaming = std::filesystem::current_path();
    }
    return roaming / L"IntroEngine";
}

std::filesystem::path DefaultProjectParent() {
    auto documents = KnownFolder(FOLDERID_Documents);
    if (documents.empty()) {
        documents = std::filesystem::current_path();
    }
    return documents / L"IntroEngine Projects";
}

std::filesystem::path WindowsFontsDir() {
    wchar_t windowsDir[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryW(windowsDir, MAX_PATH);
    if (length > 0) {
        return std::filesystem::path(windowsDir) / L"Fonts";
    }
    return L"C:\\Windows\\Fonts";
}

bool SystemUsesDarkTheme() {
    DWORD value = 1; // AppsUseLightTheme == 1 means light
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (status != ERROR_SUCCESS) {
        return false;
    }
    return value == 0;
}

void ApplyWindowTheme(HWND hwnd, bool dark) {
    if (!hwnd) {
        return;
    }
    BOOL useDark = dark ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE (20) with fallback to the pre-20H1 id (19).
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark)))) {
        DwmSetWindowAttribute(hwnd, 19, &useDark, sizeof(useDark));
    }

    // Match the native caption / border to the custom-drawn client area on Win11.
    const COLORREF caption = dark ? ToColorRef(22, 22, 26) : ToColorRef(246, 247, 249);
    const COLORREF border = dark ? ToColorRef(36, 36, 43) : ToColorRef(225, 228, 234);
    const COLORREF text = dark ? ToColorRef(245, 246, 248) : ToColorRef(27, 28, 32);
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption)); // DWMWA_CAPTION_COLOR
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));   // DWMWA_BORDER_COLOR
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));       // DWMWA_TEXT_COLOR
}

int64_t NowUnix() {
    return static_cast<int64_t>(std::time(nullptr));
}

std::string FormatLocalTime(int64_t unixSeconds) {
    if (unixSeconds <= 0) {
        return "--";
    }
    const std::time_t time = static_cast<std::time_t>(unixSeconds);
    std::tm tm{};
    if (localtime_s(&tm, &time) != 0) {
        return "--";
    }
    char buffer[64]{};
    std::strftime(buffer, sizeof(buffer), "%Y/%m/%d %H:%M", &tm);
    return buffer;
}

std::string FormatIsoTime(int64_t unixSeconds) {
    const std::time_t time = static_cast<std::time_t>(unixSeconds);
    std::tm tm{};
    if (localtime_s(&tm, &time) != 0) {
        return {};
    }
    char buffer[64]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &tm);
    return buffer;
}

int64_t FileModifiedTime(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return 0;
    }
    return FileTimeToUnix(data.ftLastWriteTime);
}

void OpenInExplorer(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    HINSTANCE result = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr,
                                     SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        LogWarn("ShellExecuteW failed to open '%s'", PathToUtf8(path).c_str());
    }
}

void RevealInExplorer(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::path target = path;
    if (!std::filesystem::exists(target, ec)) {
        target = path.parent_path();
    }
    if (target.empty() || !std::filesystem::exists(target, ec)) {
        return;
    }

    std::wstring arguments = L"/select,\"";
    arguments += target.wstring();
    arguments += L"\"";
    HINSTANCE result = ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(),
                                     nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        LogWarn("Could not reveal '%s' in Explorer", PathToUtf8(target).c_str());
    }
}

bool MoveToRecycleBin(const std::filesystem::path& path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    // SHFileOperationW expects a double-NUL terminated list of source paths.
    std::wstring from = path.wstring();
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    const int result = SHFileOperationW(&op);
    if (result != 0 || op.fAnyOperationsAborted) {
        LogWarn("Failed to move '%s' to the Recycle Bin (code=%d)",
                PathToUtf8(path).c_str(), result);
        return false;
    }
    return true;
}

namespace {

// Another application (clipboard history, IME helpers, Explorer) can hold the
// clipboard open for a few milliseconds; retry briefly instead of dropping a
// Ctrl+V or a clipboard update.
bool OpenClipboardWithRetry() {
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (OpenClipboard(nullptr)) {
            return true;
        }
        Sleep(1);
    }
    return false;
}

} // namespace

std::string GetClipboardUtf8() {
    if (!OpenClipboardWithRetry()) {
        return {};
    }
    std::string result;
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (handle) {
        const auto* text = static_cast<const wchar_t*>(GlobalLock(handle));
        if (text) {
            result = WideToUtf8(text);
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return result;
}

bool SetClipboardUtf8(const std::string& text) {
    const std::wstring wide = Utf8ToWide(text);
    if (!OpenClipboardWithRetry()) {
        return false;
    }
    if (!EmptyClipboard()) {
        CloseClipboard();
        return false;
    }
    const size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) {
        CloseClipboard();
        return false;
    }
    void* destination = GlobalLock(memory);
    if (!destination) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    memcpy(destination, wide.c_str(), bytes);
    GlobalUnlock(memory);
    if (!SetClipboardData(CF_UNICODETEXT, memory)) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

std::vector<std::filesystem::path> GetClipboardFilePaths() {
    std::vector<std::filesystem::path> result;
    if (!OpenClipboardWithRetry()) {
        return result;
    }
    HANDLE handle = GetClipboardData(CF_HDROP);
    if (handle) {
        HDROP drop = static_cast<HDROP>(handle);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        result.reserve(count);
        for (UINT i = 0; i < count; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            if (length == 0) {
                continue;
            }
            std::wstring buffer(length + 1, L'\0');
            const UINT copied = DragQueryFileW(drop, i, buffer.data(), length + 1);
            if (copied > 0) {
                buffer.resize(copied);
                result.emplace_back(buffer);
            }
        }
    }
    CloseClipboard();
    return result;
}

uint32_t ClipboardSequenceNumber() {
    return static_cast<uint32_t>(GetClipboardSequenceNumber());
}

namespace {

std::atomic<uint64_t> g_atomicWriteCounter{0};

void SetStoreError(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
}

} // namespace

NamedMutex::NamedMutex(const std::wstring& name) {
    handle_ = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!handle_) {
        LogWarn("Could not create named mutex '%s' (error %lu)",
                WideToUtf8(name).c_str(), GetLastError());
    }
}

NamedMutex::~NamedMutex() {
    Unlock();
    if (handle_) {
        CloseHandle(handle_);
        handle_ = nullptr;
    }
}

bool NamedMutex::Lock(unsigned timeoutMs) {
    if (!handle_) {
        return false;
    }
    const DWORD result = WaitForSingleObject(handle_, timeoutMs);
    if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) {
        locked_ = true;
        return true;
    }
    return false;
}

void NamedMutex::Unlock() {
    if (handle_ && locked_) {
        ReleaseMutex(handle_);
        locked_ = false;
    }
}

bool WriteFileAtomically(const std::filesystem::path& target, const std::string& data,
                         std::string* error) {
    if (error) {
        error->clear();
    }
    if (target.empty()) {
        SetStoreError(error, "empty target path");
        return false;
    }
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            SetStoreError(error, "could not create parent directory: " + ec.message());
            return false;
        }
    }
    const unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
    const unsigned long tid = static_cast<unsigned long>(GetCurrentThreadId());
    for (int attempt = 0; attempt < 8; ++attempt) {
        const uint64_t serial = g_atomicWriteCounter.fetch_add(1, std::memory_order_relaxed);
        const std::filesystem::path temporary =
            target.wstring() + L".tmp." + std::to_wstring(pid) + L"." + std::to_wstring(tid) +
            L"." + std::to_wstring(serial);
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            SetStoreError(error, "could not create temporary file (error " +
                                     std::to_string(GetLastError()) + ")");
            continue;
        }
        bool written = true;
        size_t offset = 0;
        while (offset < data.size()) {
            const DWORD chunk = static_cast<DWORD>(
                std::min<size_t>(data.size() - offset, 1u << 20));
            DWORD wrote = 0;
            if (!WriteFile(file, data.data() + offset, chunk, &wrote, nullptr) ||
                wrote != chunk) {
                written = false;
                break;
            }
            offset += wrote;
        }
        if (written) {
            written = FlushFileBuffers(file) != 0;
        }
        const DWORD writeError = written ? 0 : GetLastError();
        CloseHandle(file);
        if (!written) {
            DeleteFileW(temporary.c_str());
            SetStoreError(error, "could not write temporary file (error " +
                                     std::to_string(writeError) + ")");
            continue;
        }
        DWORD moveError = 0;
        for (int retry = 0; retry < 40; ++retry) {
            if (MoveFileExW(temporary.c_str(), target.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                if (error) {
                    error->clear();
                }
                return true;
            }
            moveError = GetLastError();
            if (moveError != ERROR_ACCESS_DENIED && moveError != ERROR_SHARING_VIOLATION &&
                moveError != ERROR_LOCK_VIOLATION) {
                break;
            }
            Sleep(2);
        }
        DeleteFileW(temporary.c_str());
        SetStoreError(error, "could not atomically replace target (error " +
                                 std::to_string(moveError) + ")");
    }
    return false;
}

std::vector<uint8_t> MakeAppIconRGBA(int size) {
    size = std::max(16, size);
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4, 0);

    // The icon is drawn procedurally: a rounded blue tile with a white "I".
    const float inv = 1.0f / static_cast<float>(size);
    constexpr int kSubsamples = 4;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float coverage = 0.0f;
            float whiteCoverage = 0.0f;
            for (int sy = 0; sy < kSubsamples; ++sy) {
                for (int sx = 0; sx < kSubsamples; ++sx) {
                    const float px = (static_cast<float>(x) + (sx + 0.5f) / kSubsamples) * inv;
                    const float py = (static_cast<float>(y) + (sy + 0.5f) / kSubsamples) * inv;
                    if (!InRoundedRect(px, py, 0.035f, 0.035f, 0.965f, 0.965f, 0.22f)) {
                        continue;
                    }
                    coverage += 1.0f;
                    const bool vertical = InRect(px, py, 0.445f, 0.22f, 0.555f, 0.78f);
                    const bool topBar = InRect(px, py, 0.28f, 0.22f, 0.72f, 0.315f);
                    const bool bottomBar = InRect(px, py, 0.28f, 0.685f, 0.72f, 0.78f);
                    if (vertical || topBar || bottomBar) {
                        whiteCoverage += 1.0f;
                    }
                }
            }
            coverage /= kSubsamples * kSubsamples;
            whiteCoverage /= kSubsamples * kSubsamples;
            if (coverage <= 0.0f) {
                continue;
            }

            const float t = static_cast<float>(y) / static_cast<float>(size - 1);
            const float baseR = 79.0f + (37.0f - 79.0f) * t;
            const float baseG = 141.0f + (99.0f - 141.0f) * t;
            const float baseB = 247.0f + (235.0f - 247.0f) * t;
            const float w = whiteCoverage / coverage;
            const auto r = static_cast<uint8_t>(std::lround(baseR + (255.0f - baseR) * w));
            const auto g = static_cast<uint8_t>(std::lround(baseG + (255.0f - baseG) * w));
            const auto b = static_cast<uint8_t>(std::lround(baseB + (255.0f - baseB) * w));
            const auto a = static_cast<uint8_t>(std::lround(coverage * 255.0f));

            const size_t index = (static_cast<size_t>(y) * size + x) * 4;
            pixels[index + 0] = r;
            pixels[index + 1] = g;
            pixels[index + 2] = b;
            pixels[index + 3] = a;
        }
    }
    return pixels;
}

HICON CreateAppIconHICON(int size) {
    const std::vector<uint8_t> rgba = MakeAppIconRGBA(size);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    void* bits = nullptr;
    HBITMAP colorBitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!colorBitmap || !bits) {
        if (colorBitmap) DeleteObject(colorBitmap);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return nullptr;
    }

    auto* bgra = static_cast<uint8_t*>(bits);
    for (size_t i = 0; i < rgba.size(); i += 4) {
        bgra[i + 0] = rgba[i + 2];
        bgra[i + 1] = rgba[i + 1];
        bgra[i + 2] = rgba[i + 0];
        bgra[i + 3] = rgba[i + 3];
    }

    const int maskStride = ((size + 15) / 16) * 2;
    std::vector<uint8_t> mask(static_cast<size_t>(maskStride) * size, 0);
    HBITMAP maskBitmap = CreateBitmap(size, size, 1, 1, mask.data());

    ICONINFO iconInfo{};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmMask = maskBitmap;
    iconInfo.hbmColor = colorBitmap;
    HICON icon = CreateIconIndirect(&iconInfo);

    if (maskBitmap) DeleteObject(maskBitmap);
    DeleteObject(colorBitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return icon;
}

} // namespace intro::platform
