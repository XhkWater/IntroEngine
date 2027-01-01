#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace intro {

// Offline H.264 / MP4 video writer backed by the Windows Media Foundation
// Sink Writer. Used by the player's render mode (运行 → 渲染) to write each
// presented frame into an .mp4 file without third-party dependencies.
class Mp4Writer {
public:
    Mp4Writer();
    ~Mp4Writer();

    Mp4Writer(const Mp4Writer&) = delete;
    Mp4Writer& operator=(const Mp4Writer&) = delete;

    // Opens `path` for H.264 encoding at `fps`. Odd dimensions are rounded
    // down to the nearest even size (H.264 requires even frame sizes).
    bool Open(const std::filesystem::path& path, uint32_t width, uint32_t height, uint32_t fps,
              std::string* error = nullptr);
    // Writes one tightly packed RGBA8 frame of `sourceWidth` x `sourceHeight`.
    // Frames larger than the video size are cropped to the top-left corner.
    bool WriteFrame(const uint8_t* rgba, uint32_t sourceWidth, uint32_t sourceHeight,
                    std::string* error = nullptr);
    // Finalizes the MP4 container. Called automatically by the destructor.
    bool Close(std::string* error = nullptr);

    bool IsOpen() const { return writer_ != nullptr; }
    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }
    uint32_t Fps() const { return fps_; }
    uint32_t FrameCount() const { return frameCount_; }

private:
    void Release(bool finalize);

    void* writer_ = nullptr; // IMFSinkWriter*
    uint32_t streamIndex_ = 0;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    uint32_t fps_ = 30;
    uint32_t frameCount_ = 0;
    bool mfStarted_ = false;
    bool finalized_ = false;
};

} // namespace intro
