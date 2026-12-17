#pragma once

#include <filesystem>
#include <string>

namespace intro {

// Per-project editor dock layout persistence. Layouts are stored in one JSON
// file keyed by the normalized project folder path.
bool SaveProjectLayout(const std::filesystem::path& file,
                       const std::filesystem::path& projectRoot,
                       const std::string& layoutJson);
bool LoadProjectLayout(const std::filesystem::path& file,
                       const std::filesystem::path& projectRoot,
                       std::string& layoutJson);

} // namespace intro
