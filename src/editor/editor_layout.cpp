#include "editor/editor_layout.h"

#include "core/log.h"
#include "core/platform.h"

#include <cwchar>
#include <fstream>

#include <nlohmann/json.hpp>

#include <windows.h>

namespace intro {
namespace {

using json = nlohmann::json;

std::string LayoutKey(const std::filesystem::path& projectRoot) {
    return platform::PathToUtf8(projectRoot.lexically_normal());
}

bool ReadLayoutDocument(const std::filesystem::path& file, json& document) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return false;
    }
    try {
        stream >> document;
    } catch (...) {
        return false;
    }
    return document.is_object() && document.contains("projects") &&
           document["projects"].is_object();
}

bool WriteLayoutDocument(const std::filesystem::path& file, const json& document,
                         const std::filesystem::path& projectRoot) {
    std::string error;
    if (!platform::WriteFileAtomically(file, document.dump(2) + "\n", &error)) {
        LogWarn("Could not replace editor layout store for '%s': %s",
                platform::PathToUtf8(projectRoot).c_str(), error.c_str());
        return false;
    }
    return true;
}

const wchar_t* kEditorLayoutMutex = L"Local\\IntroEngine.EditorLayout.v1";

} // namespace

bool SaveProjectLayout(const std::filesystem::path& file,
                       const std::filesystem::path& projectRoot,
                       const std::string& layoutJson) {
    if (file.empty() || projectRoot.empty() || layoutJson.empty()) {
        return false;
    }
    json layout;
    try {
        layout = json::parse(layoutJson);
    } catch (...) {
        return false;
    }
    if (!layout.is_object()) {
        return false;
    }
    // editor_layout.json holds a document for every project. Several running
    // instances may save layouts for different projects, so the read-modify-
    // write below must be atomic across processes or one instance would
    // silently drop the project entries written by another.
    platform::NamedMutex lock(kEditorLayoutMutex);
    if (!lock.Lock()) {
        LogWarn("Could not lock the shared editor layout store");
        return false;
    }
    json document;
    document["version"] = 1;
    document["projects"] = json::object();
    json existing;
    if (ReadLayoutDocument(file, existing)) {
        document = std::move(existing);
        document["version"] = 1;
    }
    document["projects"][LayoutKey(projectRoot)] = std::move(layout);
    return WriteLayoutDocument(file, document, projectRoot);
}

bool LoadProjectLayout(const std::filesystem::path& file,
                       const std::filesystem::path& projectRoot,
                       std::string& layoutJson) {
    if (file.empty() || projectRoot.empty()) {
        return false;
    }
    platform::NamedMutex lock(kEditorLayoutMutex);
    if (!lock.Lock()) {
        return false;
    }
    json document;
    if (!ReadLayoutDocument(file, document)) {
        return false;
    }
    const json& projects = document["projects"];
    const std::string key = LayoutKey(projectRoot);
    if (projects.contains(key)) {
        layoutJson = projects[key].dump();
        return true;
    }
    const std::wstring wanted = platform::Utf8ToWide(key);
    for (auto it = projects.begin(); it != projects.end(); ++it) {
        if (_wcsicmp(platform::Utf8ToWide(it.key()).c_str(), wanted.c_str()) == 0) {
            layoutJson = it.value().dump();
            return true;
        }
    }
    return false;
}

} // namespace intro
