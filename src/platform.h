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
