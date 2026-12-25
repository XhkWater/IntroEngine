#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace intro {

// Result of "File -> Package". On success the standalone player executable is
// written to <projectRoot>/build/<project name>.exe. The exe is the editor
// executable with a compressed-free, self-contained archive of the project
// (project.intro, assets, sources and the statically linked IntroScripts.dll)
// appended after the PE image.
struct PackageResult {
    bool success = false;
    bool cancelled = false;
    std::string summary;
    std::vector<std::string> messages;
    std::filesystem::path outputPath;
    std::uint64_t payloadBytes = 0;
    std::size_t fileCount = 0;
};

enum class EmbeddedPackageStatus {
    None,  // The exe has no Intro Engine package appended (normal editor).
    Ready, // The payload was found and extracted; extractedRoot is runnable.
    Error, // A package footer was found but the payload is damaged/unusable.
};

// Project name used for the packaged exe. Reads "name" from project.intro when
// present, otherwise uses the project folder name, and strips characters that
// are not valid in a Windows file name.
std::string PackageProjectDisplayName(const std::filesystem::path& projectRoot);

// <projectRoot>/build
std::filesystem::path PackageOutputDirectory(const std::filesystem::path& projectRoot);

// Builds the standalone executable for a project.
//
// Steps: compile the default scene's scripts (static CRT), collect project
// files (without build/ and the old .intro_build/ outputs), append the archive
// to a copy of playerExePath (the currently running editor when empty), and
// atomically replace <projectRoot>/build/<name>.exe.
//
// `progress` is invoked from the calling thread with short status lines.
PackageResult PackageProject(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& playerExePath = {},
    const std::function<void(const std::string&)>& progress = {});

// Default per-user extraction directory for an embedded package
// (%LOCALAPPDATA%/IntroEngine/packaged by default, or the directory named by
// INTRO_PACKAGE_EXTRACT_ROOT when set - used by tests).
std::filesystem::path EmbeddedPackageBaseDirectory();

// Finds a package appended to exePath and extracts it below
// EmbeddedPackageBaseDirectory(). Extraction is cached per payload hash, so a
// second launch of the same packaged exe reuses the files.
EmbeddedPackageStatus ExtractEmbeddedPackage(const std::filesystem::path& exePath,
                                             std::filesystem::path& extractedRoot,
                                             std::string& error);

} // namespace intro
