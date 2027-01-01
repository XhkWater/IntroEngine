#include "player/mp4_writer.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/platform.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace intro {
namespace {

std::string HrHex(HRESULT hr) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "0x%08lX",
                  static_cast<unsigned long>(hr));
    return buffer;
}

void SetError(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
}

} // namespace

Mp4Writer::Mp4Writer() = default;

Mp4Writer::~Mp4Writer() { Release(true); }

bool Mp4Writer::Open(const std::filesystem::path& path, uint32_t width, uint32_t height,
                     uint32_t fps, std::string* error) {
    Release(true);
    width_ = width & ~1u;
    height_ = height & ~1u;
    fps_ = std::clamp(fps, 1u, 240u);
    frameCount_ = 0;
    finalized_ = false;
    if (width_ < 2 || height_ < 2) {
        SetError(error, Tr("视频尺寸过小，无法写入 MP4"));
        return false;
    }
    if (path.empty()) {
        SetError(error, Tr("MP4 输出路径为空"));
        return false;
    }
    std::error_code ec;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
    }

    HRESULT hr = MFStartup(MF_VERSION);
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("无法初始化 Media Foundation：")) + HrHex(hr));
        return false;
    }
    mfStarted_ = true;

    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, nullptr, &writer);
    if (FAILED(hr) || writer == nullptr) {
        SetError(error, std::string(Tr("无法创建 MP4 写入器：")) + HrHex(hr));
        Release(true);
        return false;
    }

    IMFMediaType* outputType = nullptr;
    hr = MFCreateMediaType(&outputType);
    if (SUCCEEDED(hr)) {
        outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        const uint64_t pixels = static_cast<uint64_t>(width_) * height_;
        const uint64_t bitrate =
            std::clamp<uint64_t>(pixels * fps_ / 3, 2000000ull, 24000000ull);
        outputType->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate));
        outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outputType, MF_MT_FRAME_SIZE, width_, height_);
        MFSetAttributeRatio(outputType, MF_MT_FRAME_RATE, fps_, 1);
        MFSetAttributeRatio(outputType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        DWORD streamIndex = 0;
        hr = writer->AddStream(outputType, &streamIndex);
        if (SUCCEEDED(hr)) {
            streamIndex_ = streamIndex;
        }
    }
    if (outputType != nullptr) {
        outputType->Release();
    }
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("无法添加 H.264 视频流：")) + HrHex(hr));
        writer->Release();
        Release(true);
        return false;
    }

    IMFMediaType* inputType = nullptr;
    hr = MFCreateMediaType(&inputType);
    if (SUCCEEDED(hr)) {
        inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(inputType, MF_MT_FRAME_SIZE, width_, height_);
        MFSetAttributeRatio(inputType, MF_MT_FRAME_RATE, fps_, 1);
        MFSetAttributeRatio(inputType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        // Frames are supplied top-down; a negative default stride tells the
        // Media Foundation colour converter that row 0 is the top row.
        inputType->SetUINT32(MF_MT_DEFAULT_STRIDE,
                             static_cast<UINT32>(-static_cast<int32_t>(width_ * 4)));
        hr = writer->SetInputMediaType(static_cast<DWORD>(streamIndex_), inputType, nullptr);
    }
    if (inputType != nullptr) {
        inputType->Release();
    }
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("无法设置 H.264 输入格式：")) + HrHex(hr));
        writer->Release();
        Release(true);
        return false;
    }

    hr = writer->BeginWriting();
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("无法开始写入 MP4：")) + HrHex(hr));
        writer->Release();
        Release(true);
        return false;
    }
    writer_ = writer;
    LogInfo("MP4 writer opened: %s (%ux%u @ %u fps)",
            platform::PathToUtf8(path).c_str(), width_, height_, fps_);
    return true;
}

bool Mp4Writer::WriteFrame(const uint8_t* rgba, uint32_t sourceWidth, uint32_t sourceHeight,
                           std::string* error) {
    if (writer_ == nullptr) {
        SetError(error, Tr("MP4 写入器尚未打开"));
        return false;
    }
    if (rgba == nullptr || sourceWidth < width_ || sourceHeight < height_) {
        SetError(error, Tr("视频帧尺寸小于输出尺寸"));
        return false;
    }
    IMFSinkWriter* writer = static_cast<IMFSinkWriter*>(writer_);
    const DWORD bufferSize = width_ * height_ * 4;
    IMFMediaBuffer* buffer = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(bufferSize, &buffer);
    if (FAILED(hr) || buffer == nullptr) {
        SetError(error, std::string(Tr("无法分配视频帧缓冲：")) + HrHex(hr));
        return false;
    }
    BYTE* destination = nullptr;
    hr = buffer->Lock(&destination, nullptr, nullptr);
    if (FAILED(hr) || destination == nullptr) {
        buffer->Release();
        SetError(error, std::string(Tr("无法锁定视频帧缓冲：")) + HrHex(hr));
        return false;
    }
    for (uint32_t y = 0; y < height_; ++y) {
        const uint8_t* source = rgba + static_cast<size_t>(y) * sourceWidth * 4;
        uint8_t* target = destination + static_cast<size_t>(y) * width_ * 4;
        for (uint32_t x = 0; x < width_; ++x) {
            target[x * 4 + 0] = source[x * 4 + 2];
            target[x * 4 + 1] = source[x * 4 + 1];
            target[x * 4 + 2] = source[x * 4 + 0];
            target[x * 4 + 3] = 255;
        }
    }
    buffer->Unlock();
    buffer->SetCurrentLength(bufferSize);

    IMFSample* sample = nullptr;
    hr = MFCreateSample(&sample);
    if (FAILED(hr) || sample == nullptr) {
        buffer->Release();
        SetError(error, std::string(Tr("无法创建视频采样：")) + HrHex(hr));
        return false;
    }
    sample->AddBuffer(buffer);
    buffer->Release();

    const LONGLONG startTime =
        static_cast<LONGLONG>(frameCount_) * 10000000ll / static_cast<LONGLONG>(fps_);
    const LONGLONG endTime =
        (static_cast<LONGLONG>(frameCount_) + 1) * 10000000ll / static_cast<LONGLONG>(fps_);
    sample->SetSampleTime(startTime);
    sample->SetSampleDuration(std::max<LONGLONG>(endTime - startTime, 1));
    hr = writer->WriteSample(static_cast<DWORD>(streamIndex_), sample);
    sample->Release();
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("写入视频帧失败：")) + HrHex(hr));
        return false;
    }
    ++frameCount_;
    return true;
}

bool Mp4Writer::Close(std::string* error) {
    if (writer_ == nullptr) {
        if (mfStarted_) {
            MFShutdown();
            mfStarted_ = false;
        }
        return true;
    }
    IMFSinkWriter* writer = static_cast<IMFSinkWriter*>(writer_);
    writer_ = nullptr;
    const HRESULT hr = writer->Finalize();
    writer->Release();
    if (mfStarted_) {
        MFShutdown();
        mfStarted_ = false;
    }
    finalized_ = true;
    if (FAILED(hr)) {
        SetError(error, std::string(Tr("完成 MP4 写入失败：")) + HrHex(hr));
        return false;
    }
    return true;
}

void Mp4Writer::Release(bool finalize) {
    if (writer_ == nullptr) {
        if (mfStarted_) {
            MFShutdown();
            mfStarted_ = false;
        }
        return;
    }
    IMFSinkWriter* writer = static_cast<IMFSinkWriter*>(writer_);
    writer_ = nullptr;
    if (finalize && !finalized_) {
        writer->Finalize();
        finalized_ = true;
    }
    writer->Release();
    if (mfStarted_) {
        MFShutdown();
        mfStarted_ = false;
    }
}

} // namespace intro
