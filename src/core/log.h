#pragma once

#include <filesystem>
#include <string>

namespace intro {

void LogInit(const std::filesystem::path& logFile, bool mirrorToConsole);
void LogSetMirrorToConsole(bool mirror);
void LogInfo(const char* format, ...);
void LogWarn(const char* format, ...);
void LogError(const char* format, ...);
void LogFlush();
const std::filesystem::path& LogFilePath();

} // namespace intro
