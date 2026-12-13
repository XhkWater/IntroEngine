#include "project_store.h"

#include "common.h"
#include "log.h"
#include "platform.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <random>
#include <sstream>

#include <nlohmann/json.hpp>

#include <windows.h>

namespace intro {
namespace {

using json = nlohmann::json;

std::string GenerateId() {
    static std::mt19937_64 rng([] {
        std::random_device device;
        const auto now = static_cast<uint64_t>(platform::NowUnix());
        return static_cast<uint64_t>(device()) ^ now;
    }());
    static uint64_t counter = 0;
    const uint64_t value = rng() ^ (++counter * 0x9E3779B97F4A7C15ULL);
    char buffer[33]{};
    snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return buffer;
}

bool IsReservedName(const std::wstring& name) {
    std::wstring stem = name;
    const size_t dot = stem.find(L'.');
    if (dot != std::wstring::npos) {
        stem = stem.substr(0, dot);
    }
    std::transform(stem.begin(), stem.end(), stem.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towupper(c)); });
    static const wchar_t* kReserved[] = {
        L"CON",  L"PRN",  L"AUX",  L"NUL",  L"COM1", L"COM2", L"COM3", L"COM4",
        L"COM5", L"COM6", L"COM7", L"COM8", L"COM9", L"LPT1", L"LPT2", L"LPT3",
        L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"};
    for (const wchar_t* reserved : kReserved) {
        if (stem == reserved) {
            return true;
        }
    }
    return false;
}

std::string ValidateName(const std::string& rawName) {
    const std::string name = TrimAscii(rawName);
    if (name.empty()) {
        return "请输入项目名称";
    }
    const std::wstring wide = platform::Utf8ToWide(name);
    if (wide.empty()) {
        return "项目名称包含无效字符";
    }
    if (wide.size() > 96) {
        return "项目名称过长（最多 96 个字符）";
    }
    for (wchar_t c : wide) {
        if (c < 32 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' ||
            c == L'\\' || c == L'|' || c == L'?' || c == L'*') {
            return "项目名称不能包含 < > : \" / \\ | ? * 或控制字符";
        }
    }
    if (wide.back() == L'.' || wide.back() == L' ') {
        return "项目名称不能以空格或句点结尾";
    }
    if (IsReservedName(wide)) {
        return "该项目名称是 Windows 保留名称";
    }
    return {};
}

std::string ReadProjectName(const std::filesystem::path& folder) {
    std::ifstream stream(folder / L"project.intro", std::ios::binary);
    if (!stream) {
        return {};
    }
    try {
        json root;
        stream >> root;
        if (root.is_object() && root.contains("name") && root["name"].is_string()) {
            return root["name"].get<std::string>();
        }
    } catch (...) {
    }
    return {};
}

} // namespace

ProjectStore::ProjectStore() {
    dataDir_ = platform::AppDataDir();
    dataFile_ = dataDir_ / L"projects.json";
    defaultParent_ = platform::DefaultProjectParent();
}

bool ProjectStore::Load() {
    projects_.clear();
    navWidth_ = 242.0f;
    defaultParent_ = platform::DefaultProjectParent();
    loaded_ = true;

    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);

    std::ifstream stream(dataFile_, std::ios::binary);
    if (!stream) {
        LogInfo("No project store yet at '%s'", platform::PathToUtf8(dataFile_).c_str());
        return true;
    }

    json root;
    try {
        stream >> root;
    } catch (const std::exception& ex) {
        LogError("Project store is not valid JSON: %s", ex.what());
        stream.close();
        std::filesystem::path backup = dataFile_;
        backup += L".corrupt";
        std::filesystem::copy_file(dataFile_, backup, std::filesystem::copy_options::overwrite_existing, ec);
        return false;
    }

    if (!root.is_object()) {
        LogError("Project store root is not an object");
        return false;
    }

    if (root.contains("navWidth") && root["navWidth"].is_number()) {
        navWidth_ = std::clamp(root["navWidth"].get<float>(), 190.0f, 420.0f);
    }
    if (root.contains("defaultProjectPath") && root["defaultProjectPath"].is_string()) {
        const auto value = root["defaultProjectPath"].get<std::string>();
        if (!value.empty()) {
            defaultParent_ = platform::PathFromUtf8(value);
        }
    }

    if (root.contains("projects") && root["projects"].is_array()) {
        for (const auto& item : root["projects"]) {
            if (!item.is_object()) {
                continue;
            }
            Project project;
            try {
                project.id = item.value("id", std::string());
                project.name = item.value("name", std::string());
                project.path = platform::PathFromUtf8(item.value("path", std::string()));
                project.favorite = item.value("favorite", false);
                project.created = item.value("created", static_cast<int64_t>(0));
                project.modified = item.value("modified", static_cast<int64_t>(0));
            } catch (...) {
                continue;
            }
            if (project.name.empty()) {
                continue;
            }
            if (project.id.empty()) {
                project.id = GenerateId();
            }
            std::error_code statError;
            if (std::filesystem::exists(project.path, statError)) {
                const int64_t folderTime = platform::FileModifiedTime(project.path);
                const int64_t projectFileTime =
                    platform::FileModifiedTime(project.path / L"project.intro");
                project.modified = std::max({project.modified, folderTime, projectFileTime});
            }
            projects_.push_back(std::move(project));
        }
    }

    LogInfo("Loaded %zu project(s)", projects_.size());
    return true;
}

bool ProjectStore::Save() {
    if (preview_) {
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);

    json root;
    root["version"] = 1;
    root["navWidth"] = navWidth_;
    root["defaultProjectPath"] = platform::PathToUtf8(defaultParent_);
    json array = json::array();
    for (const Project& project : projects_) {
        json item;
        item["id"] = project.id;
        item["name"] = project.name;
        item["path"] = platform::PathToUtf8(project.path);
        item["favorite"] = project.favorite;
        item["created"] = project.created;
        item["modified"] = project.modified;
        array.push_back(std::move(item));
    }
    root["projects"] = std::move(array);

    const std::filesystem::path temporary = dataFile_.wstring() + L".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            LogError("Could not write project store '%s'", platform::PathToUtf8(temporary).c_str());
            return false;
        }
        out << root.dump(2) << '\n';
    }
    if (!MoveFileExW(temporary.c_str(), dataFile_.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        LogError("Could not replace project store (error %lu)", GetLastError());
        std::filesystem::remove(temporary, ec);
        return false;
    }
    return true;
}

bool ProjectStore::Reload() { return Load(); }

Project* ProjectStore::FindById(const std::string& id) {
    auto it = std::find_if(projects_.begin(), projects_.end(),
                           [&](const Project& p) { return p.id == id; });
    return it == projects_.end() ? nullptr : &*it;
}

const Project* ProjectStore::FindById(const std::string& id) const {
    auto it = std::find_if(projects_.begin(), projects_.end(),
                           [&](const Project& p) { return p.id == id; });
    return it == projects_.end() ? nullptr : &*it;
}

bool ProjectStore::SetFavorite(const std::string& id, bool favorite) {
    Project* project = FindById(id);
    if (!project) {
        return false;
    }
    project->favorite = favorite;
    if (!preview_) {
        Save();
    }
    return true;
}

bool ProjectStore::CreateProject(const std::string& rawName,
                                 const std::filesystem::path& parent, Project& outProject,
                                 std::string& errorMessage) {
    const std::string name = TrimAscii(rawName);
    errorMessage = ValidateName(name);
    if (!errorMessage.empty()) {
        return false;
    }
    if (parent.empty()) {
        errorMessage = "请选择项目路径";
        return false;
    }

    const std::filesystem::path target = parent / platform::Utf8ToWide(name);
    std::error_code ec;
    bool existed = std::filesystem::exists(target, ec);
    if (existed) {
        if (!std::filesystem::is_directory(target, ec)) {
            errorMessage = "目标路径下已存在同名文件";
            return false;
        }
        if (!std::filesystem::is_empty(target, ec)) {
            errorMessage = "目标文件夹已存在且不为空";
            return false;
        }
    }

    std::filesystem::create_directories(target, ec);
    if (ec) {
        errorMessage = "无法创建项目文件夹（请检查路径和权限）";
        LogWarn("create_directories failed for '%s': %s",
                platform::PathToUtf8(target).c_str(), ec.message().c_str());
        return false;
    }

    const int64_t now = platform::NowUnix();
    Project project;
    project.id = GenerateId();
    project.name = name;
    project.path = target;
    project.favorite = false;
    project.created = now;
    project.modified = now;

    json metadata;
    metadata["engine"] = "Intro Engine";
    metadata["engineVersion"] = "0.1.0";
    metadata["formatVersion"] = 1;
    metadata["id"] = project.id;
    metadata["name"] = name;
    metadata["created"] = platform::FormatIsoTime(now);
    {
        std::ofstream out(target / L"project.intro", std::ios::binary | std::ios::trunc);
        if (!out) {
            errorMessage = "无法写入项目文件（请检查路径权限）";
            if (!existed) {
                std::filesystem::remove_all(target, ec);
            }
            return false;
        }
        out << metadata.dump(2) << '\n';
    }

    project.modified = platform::FileModifiedTime(target / L"project.intro");
    if (project.modified <= 0) {
        project.modified = now;
    }
    outProject = project;
    projects_.push_back(project);
    if (!preview_) {
        Save();
    }
    LogInfo("Created project '%s' at '%s'", name.c_str(), platform::PathToUtf8(target).c_str());
    return true;
}

bool ProjectStore::RemoveFromList(const std::string& id) {
    auto it = std::find_if(projects_.begin(), projects_.end(),
                           [&](const Project& project) { return project.id == id; });
    if (it == projects_.end()) {
        return false;
    }
    projects_.erase(it);
    if (!preview_) {
        Save();
    }
    LogInfo("Removed project '%s' from the list", id.c_str());
    return true;
}

bool ProjectStore::DeleteFromDisk(const std::string& id, std::string& errorMessage) {
    auto it = std::find_if(projects_.begin(), projects_.end(),
                           [&](const Project& project) { return project.id == id; });
    if (it == projects_.end()) {
        errorMessage = "项目不存在";
        return false;
    }

    const std::filesystem::path path = it->path;
    if (path.empty() || !path.has_parent_path() || path == path.root_path()) {
        errorMessage = "项目路径无效，已拒绝删除";
        return false;
    }

    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        std::filesystem::remove_all(path, ec);
        if (ec) {
            errorMessage = "无法删除项目文件夹（请检查权限或关闭占用文件的程序）";
            LogWarn("Failed to remove project folder '%s': %s",
                    platform::PathToUtf8(path).c_str(), ec.message().c_str());
            return false;
        }
    }

    projects_.erase(it);
    if (!preview_) {
        Save();
    }
    LogInfo("Deleted project folder '%s'", platform::PathToUtf8(path).c_str());
    return true;
}

void ProjectStore::SetNavWidth(float width) {
    navWidth_ = std::clamp(width, 190.0f, 420.0f);
    if (!preview_) {
        Save();
    }
}

void ProjectStore::SetDefaultParent(const std::filesystem::path& path) {
    defaultParent_ = path;
    if (!preview_) {
        Save();
    }
}

void ProjectStore::CreatePreviewSamples() {
    preview_ = true;
    projects_.clear();
    const int64_t now = platform::NowUnix();
    auto add = [&](const char* name, const wchar_t* path, int64_t modified, bool favorite) {
        Project p;
        p.id = GenerateId();
        p.name = name;
        p.path = path;
        p.favorite = favorite;
        p.created = modified - 86400 * 3;
        p.modified = modified;
        projects_.push_back(std::move(p));
    };
    add("星海远征", L"C:\\Projects\\StarSea", now - 3600 * 3, true);
    add("Neon Runner", L"C:\\Projects\\NeonRunner", now - 86400 - 1800, false);
    add("Intro Engine Sandbox", L"C:\\Projects\\IntroEngineSandbox", now - 86400 * 4, false);
    add("Rift Lab", L"C:\\Projects\\RiftLab", now - 86400 * 9, true);
    add("像素工坊", L"C:\\Projects\\PixelForge", now - 86400 * 15, false);
    navWidth_ = 242.0f;
    defaultParent_ = L"C:\\Projects";
}

} // namespace intro
