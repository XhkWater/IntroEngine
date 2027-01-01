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
//
// `renderMode` is the offline video render used by 运行 → 渲染: FixedUpdate and
// Update both advance by exactly 1 / renderFps per output frame (a slow frame
// simply delays the next one instead of catching up), and every presented
// frame is encoded into an H.264 MP4 at `renderOutput` (or
// <project>/build/render/<name>.mp4 when empty). `renderFps <= 0` /
// `renderEndFrame <= 0` read "renderFps" / "renderEndFrame" from project.intro
// (defaults 30 and 300); `maxFrames > 0` overrides the end frame.
int RunPlayer(const std::filesystem::path& projectRoot, bool hiddenWindow = false,
              int maxFrames = 0, const std::filesystem::path& capturePath = {},
              bool enableValidation = false, bool autoStartServer = false,
              int autoStartPort = 7777, bool renderMode = false, int renderFps = 0,
              int renderEndFrame = 0, const std::filesystem::path& renderOutput = {});

} // namespace intro
