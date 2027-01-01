#include "core/log.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>

#include <windows.h>

namespace intro {
namespace {

std::mutex g_mutex;
HANDLE g_file = INVALID_HANDLE_VALUE;
bool g_mirror = false;
std::filesystem::path g_path;

void AppendBytes(const char* data, size_t length) {
    if (g_file == INVALID_HANDLE_VALUE || length == 0) {
        return;
    }
    // Each log line is submitted as one append-only WriteFile. Opening with
    // FILE_APPEND_DATA and FILE_SHARE_READ | FILE_SHARE_WRITE lets several
    // engine instances log to the same file without truncating each other or
    // splitting a line across processes.
    size_t offset = 0;
    while (offset < length) {
        const DWORD chunk =
            static_cast<DWORD>(std::min<size_t>(length - offset, 1u << 20));
        DWORD wrote = 0;
        if (!WriteFile(g_file, data + offset, chunk, &wrote, nullptr) || wrote == 0) {
            break;
        }
        offset += wrote;
    }
}

void WriteLine(const char* level, const char* format, va_list args) {
    std::lock_guard<std::mutex> lock(g_mutex);

    char message[4096];
    vsnprintf(message, sizeof(message), format, args);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char line[4608];
    snprintf(line, sizeof(line), "[%04u-%02u-%02u %02u:%02u:%02u] [%s] %s\n",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
             level, message);

    AppendBytes(line, std::strlen(line));
    if (g_mirror) {
        std::fputs(line, stderr);
        std::fflush(stderr);
    }
    OutputDebugStringA(line);
}

} // namespace

void LogInit(const std::filesystem::path& logFile, bool mirrorToConsole) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_path = logFile;
    g_mirror = mirrorToConsole;
    if (g_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    std::error_code ec;
    std::filesystem::create_directories(logFile.parent_path(), ec);
    if (!ec) {
        g_file = CreateFileW(logFile.c_str(), FILE_APPEND_DATA,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (g_file != INVALID_HANDLE_VALUE) {
        char header[96]{};
        const int length = snprintf(header, sizeof(header),
                                    "---- Intro Engine session (pid %lu) ----\n",
                                    static_cast<unsigned long>(GetCurrentProcessId()));
        if (length > 0) {
            AppendBytes(header, static_cast<size_t>(length));
        }
    }
}

void LogSetMirrorToConsole(bool mirror) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_mirror = mirror;
}

void LogInfo(const char* format, ...) {
    va_list args;
    va_start(args, format);
    WriteLine("info", format, args);
    va_end(args);
}

void LogWarn(const char* format, ...) {
    va_list args;
    va_start(args, format);
    WriteLine("warn", format, args);
    va_end(args);
}

void LogError(const char* format, ...) {
    va_list args;
    va_start(args, format);
    WriteLine("error", format, args);
    va_end(args);
}

void LogFlush() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
    }
    if (g_mirror) {
        std::fflush(stderr);
    }
}

const std::filesystem::path& LogFilePath() { return g_path; }

} // namespace intro
