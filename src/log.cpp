#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>

#include <windows.h>

namespace intro {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
bool g_mirror = false;
std::filesystem::path g_path;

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

    if (g_file) {
        std::fputs(line, g_file);
        std::fflush(g_file);
    }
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
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    std::error_code ec;
    std::filesystem::create_directories(logFile.parent_path(), ec);
    if (!ec) {
        g_file = _wfopen(logFile.c_str(), L"ab");
    }
    if (g_file) {
        std::fputs("---- Intro Engine session ----\n", g_file);
        std::fflush(g_file);
    }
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
    if (g_file) {
        std::fflush(g_file);
    }
    if (g_mirror) {
        std::fflush(stderr);
    }
}

const std::filesystem::path& LogFilePath() { return g_path; }

} // namespace intro
