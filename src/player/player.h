#pragma once

#include <filesystem>

namespace intro {

// Standalone player window: `IntroEngine.exe --run <projectRoot>`.
// Loads the project's default scene and compiled script library
// (.intro_build/IntroScripts.dll), renders through the default camera and
// ticks the attached C++ components. Progress / errors are appended to
// <projectRoot>/.intro_build/run.log for the editor's debug panel.
//
// `hiddenWindow` + `maxFrames` are an automation hook: the real window and
// renderer are still created, but the window is never shown and the loop exits
// after that many frames. `capturePath`, when non-empty, saves the final
// GPU-rendered frame as PNG for visual verification. Normal launches pass
// false / 0 / {}. `enableValidation` turns on the Vulkan validation layer for
// this run (the standalone `--validation` switch forwards it here).
int RunPlayer(const std::filesystem::path& projectRoot, bool hiddenWindow = false,
              int maxFrames = 0, const std::filesystem::path& capturePath = {},
              bool enableValidation = false, bool autoStartServer = false,
              int autoStartPort = 7777);

} // namespace intro
