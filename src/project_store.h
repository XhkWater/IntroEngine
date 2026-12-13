#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace intro {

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

    bool Load();
    bool Save();
    bool Reload();

    const std::vector<Project>& Projects() const { return projects_; }
    Project* FindById(const std::string& id);
    const Project* FindById(const std::string& id) const;

    bool SetFavorite(const std::string& id, bool favorite);

    bool CreateProject(const std::string& name, const std::filesystem::path& parent,
                       Project& outProject, std::string& errorMessage);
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
    std::vector<Project> projects_;
    std::filesystem::path dataDir_;
    std::filesystem::path dataFile_;
    std::filesystem::path defaultParent_;
    float navWidth_ = 242.0f;
    bool loaded_ = false;
    bool preview_ = false;
};

} // namespace intro
