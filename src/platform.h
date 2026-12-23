#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>

namespace intro::platform {

std::wstring Utf8ToWide(const std::string& text);
std::string WideToUtf8(const std::wstring& text);
std::filesystem::path PathFromUtf8(const std::string& text);
std::string PathToUtf8(const std::filesystem::path& path);

std::filesystem::path AppDataDir();
std::filesystem::path DefaultProjectParent();
std::filesystem::path WindowsFontsDir();

bool SystemUsesDarkTheme();
void ApplyWindowTheme(HWND hwnd, bool dark);

int64_t NowUnix();
std::string FormatLocalTime(int64_t unixSeconds);
std::string FormatIsoTime(int64_t unixSeconds);
int64_t FileModifiedTime(const std::filesystem::path& path);

// Cross-process named mutex used to serialise read-modify-write updates of
// shared per-user stores (projects.json, editor_layout.json, shortcuts.json
// and explorer.json) when several Intro Engine instances are running.
class NamedMutex {
public:
    explicit NamedMutex(const std::wstring& name);
    ~NamedMutex();
    NamedMutex(const NamedMutex&) = delete;
    NamedMutex& operator=(const NamedMutex&) = delete;

    bool Lock(unsigned timeoutMs = 5000);
    void Unlock();
    bool IsLocked() const { return locked_; }

private:
    HANDLE handle_ = nullptr;
    bool locked_ = false;
};

// Replaces `target` atomically with `data`: writes a process/thread-unique
// sibling temporary file, flushes it, then MoveFileEx(REPLACE_EXISTING).
// Concurrent instances never share a fixed ".tmp" name and readers never see a
// half-written JSON file.
bool WriteFileAtomically(const std::filesystem::path& target, const std::string& data,
                         std::string* error = nullptr);

void OpenInExplorer(const std::filesystem::path& path);
void RevealInExplorer(const std::filesystem::path& path);
bool MoveToRecycleBin(const std::filesystem::path& path);
std::string GetClipboardUtf8();
bool SetClipboardUtf8(const std::string& text);
// File/folder paths currently copied or cut in Windows Explorer (CF_HDROP).
std::vector<std::filesystem::path> GetClipboardFilePaths();
// Monotonic clipboard change counter (GetClipboardSequenceNumber).
uint32_t ClipboardSequenceNumber();

std::vector<uint8_t> MakeAppIconRGBA(int size);
HICON CreateAppIconHICON(int size);

} // namespace intro::platform
