#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace intro {

enum class ProjectTemplate {
    Empty = 0,
    Count = 1,
};

const char* ProjectTemplateName(ProjectTemplate projectTemplate);
const char* ProjectTemplateDescription(ProjectTemplate projectTemplate);
const char* ProjectTemplateStorageName(ProjectTemplate projectTemplate);

// Reads "name" from <folder>/project.intro, or an empty string when absent.
std::string ReadProjectName(const std::filesystem::path& folder);
// Returns an empty string when valid, otherwise a user-facing error message.
std::string ValidateProjectName(const std::string& rawName);

struct Project {
    std::string id;
    std::string name;
    std::filesystem::path path;
    bool favorite = false;
    int64_t created = 0;
    int64_t modified = 0;
};

class ProjectStore {
public:
    ProjectStore();
    // Uses `dataDir` instead of %APPDATA%\IntroEngine (tests / isolated stores).
    explicit ProjectStore(std::filesystem::path dataDir);

    bool Load();
    bool Save();
    bool Reload();

    const std::vector<Project>& Projects() const { return projects_; }
    Project* FindById(const std::string& id);
    const Project* FindById(const std::string& id) const;

    // `id` is taken by value: the merge with disk below may replace the
    // projects vector, so callers such as StartPage may pass a reference into
    // an element of the current snapshot safely.
    bool SetFavorite(std::string id, bool favorite);

    bool CreateProject(const std::string& name, const std::filesystem::path& parent,
                       Project& outProject, std::string& errorMessage,
                       ProjectTemplate projectTemplate = ProjectTemplate::Empty);
    // Adds an existing project folder (anywhere on disk, including outside the
    // default project directory) to the start page list. If it is already in
    // the list, the existing entry is refreshed and returned.
    bool ImportProject(const std::filesystem::path& folder, Project& outProject,
                       std::string& errorMessage);
    bool RemoveFromList(const std::string& id);
    bool DeleteFromDisk(const std::string& id, std::string& errorMessage);

    float NavWidth() const { return navWidth_; }
    void SetNavWidth(float width);

    const std::filesystem::path& DefaultParent() const { return defaultParent_; }
    void SetDefaultParent(const std::filesystem::path& path);

    const std::filesystem::path& DataDir() const { return dataDir_; }
    const std::filesystem::path& DataFile() const { return dataFile_; }

    bool IsPreview() const { return preview_; }
    void CreatePreviewSamples();

private:
    void ResetDefaults();
    bool ReadFromDisk(std::vector<Project>& outProjects, float& outNavWidth,
                      std::filesystem::path& outDefaultParent, bool logMissing) const;
    bool WriteToDisk(const std::vector<Project>& projects, float navWidth,
                     const std::filesystem::path& defaultParent) const;
    void RefreshFromDiskLocked();

    std::vector<Project> projects_;
    std::filesystem::path dataDir_;
    std::filesystem::path dataFile_;
    std::filesystem::path defaultParent_;
    float navWidth_ = 242.0f;
    bool loaded_ = false;
    bool preview_ = false;
};

} // namespace intro
