#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace intro {

enum class PackagePlatform {
    WindowsX64,
    Web,
};

const char* PackagePlatformDisplayName(PackagePlatform platform);
const char* PackagePlatformDirectoryName(PackagePlatform platform);

// Name of the small manifest written next to a packaged player executable.
// Its presence tells the engine executable that it is a folder-packaged player
// and should run the project in its own directory instead of opening the
// editor. The packaged folder is fully extracted on disk; nothing is embedded
// in the EXE or unpacked at launch.
inline constexpr wchar_t kPackageMarkerFileName[] = L".intro_packaged";

// Result of "File -> Package". Output is grouped by platform under the
// project's build directory:
//   build/win64/<project name>.exe  (plus .intro_packaged and project files)
//   build/web/index.html            (static WebGPU frontend, no backend)
struct PackageResult {
    bool success = false;
    bool cancelled = false;
    std::string summary;
    std::vector<std::string> messages;
    // Executable for Windows or index.html for Web. For networked packages
    // this points at the client build under build/<platform>/client.
    std::filesystem::path outputPath;
    // Dedicated server executable for networked Windows packages
    // (build/win64/server/<name>.exe); empty otherwise.
    std::filesystem::path serverOutputPath;
    bool networked = false;
    bool hasServerPackage = false;
    // Sum of the copied project file bytes (not including the engine EXE).
    std::uint64_t payloadBytes = 0;
    // Number of copied project files (including IntroScripts.dll).
    std::size_t fileCount = 0;
};

enum class PackagedPlayerStatus {
    None,  // No .intro_packaged marker next to the EXE (ordinary editor).
    Ready, // Marker and project.intro exist; run the folder directly.
    Error, // Marker exists but the packaged folder is incomplete.
};

// Project name used for the packaged folder and EXE. Reads "name" from
// project.intro when present, otherwise uses the project folder name, and
// strips characters that are not valid in a Windows file name.
std::string PackageProjectDisplayName(const std::filesystem::path& projectRoot);

// <projectRoot>/build/win64 or <projectRoot>/build/web.
std::filesystem::path PackageOutputDirectory(
    const std::filesystem::path& projectRoot,
    PackagePlatform platform = PackagePlatform::WindowsX64);

// Builds the folder package for a project. No self-extracting archive is
// produced: the output folder is ready to run as-is.
//
// Steps: compile the included scenes' scripts (static CRT), collect project
// files (without build/, the old .intro_build/ outputs, and .iscene files not
// listed under "includedScenes" in project.intro) into a staging folder, copy
// the engine executable next to them, write the folder marker, then replace
// <projectRoot>/build/win64/ as a whole. Web packages compile the C++ scripts
// to a WASI reactor WebAssembly module and write build/web/.
//
// `progress` is invoked from the calling thread with short status lines.
PackageResult PackageProject(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& playerExePath = {},
    const std::function<void(const std::string&)>& progress = {},
    PackagePlatform targetPlatform = PackagePlatform::WindowsX64);

// True when any script attached in the project's included scenes references
// the networking scripting API (NetworkBehaviour / NetworkManager / RPCs).
bool ProjectUsesNetworking(const std::filesystem::path& projectRoot);

// Checks whether exePath sits in a packaged folder. When `role` is non-null
// it receives the marker's `role=` value ("client" or "server"; "client" for
// legacy packages without the key).
PackagedPlayerStatus FindPackagedPlayer(const std::filesystem::path& exePath,
                                        std::filesystem::path& projectRoot,
                                        std::string& error, std::string* role = nullptr);

// True when the project already has a complete package for the platform under
// <projectRoot>/build/win64 (EXE + marker + project.intro) or
// <projectRoot>/build/web (index.html).
bool HasPackagedOutput(const std::filesystem::path& projectRoot,
                       PackagePlatform platform = PackagePlatform::WindowsX64);

// Launches the existing package for the platform: starts the packaged EXE
// detached (working directory = package folder) or opens index.html with the
// default browser. Returns false and fills `error` when nothing is packaged or
// the launch fails.
bool RunPackagedOutput(const std::filesystem::path& projectRoot,
                       PackagePlatform platform = PackagePlatform::WindowsX64,
                       std::string* error = nullptr);

// True when a networked Windows package has a complete dedicated server
// folder under <projectRoot>/build/win64/server (EXE + marker + project.intro).
bool HasPackagedServerOutput(const std::filesystem::path& projectRoot);

// Launches the packaged dedicated server executable (working directory =
// server folder). The server window stays visible; returns false and fills
// `error` when no server package exists or the launch fails.
bool RunPackagedServerOutput(const std::filesystem::path& projectRoot,
                             std::string* error = nullptr);

} // namespace intro
