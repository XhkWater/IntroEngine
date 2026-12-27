#pragma once

#include <filesystem>

namespace intro {

int RunPreview(const std::filesystem::path& outputDir, bool enableValidation);
int RunSelfTest(const std::filesystem::path& outputDir);
int RunEditorWindowSmokeTest(bool enableValidation = false);

} // namespace intro
