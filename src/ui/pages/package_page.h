#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/common.h"
#include "project/packaging.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

// Content of the File -> Package window: Windows x64 and Web platform cards
// and a "打包" button that writes <project>/build/win64 or <project>/build/web.
// Packaging runs on a worker thread so the window keeps repainting while
// scripts compile.
class PackagePage {
public:
    explicit PackagePage(FontAtlas& fonts, std::filesystem::path projectRoot = {});
    ~PackagePage();

    PackagePage(const PackagePage&) = delete;
    PackagePage& operator=(const PackagePage&) = delete;

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void PreloadFonts();

    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Starts the background packaging job. No-op while a job is running.
    void StartPackaging();
    // Collects the worker result when it has finished; called from Update and
    // exposed for tests.
    void Poll();

    bool Busy() const { return phase_ == Phase::Running; }
    bool Finished() const { return phase_ == Phase::Done || phase_ == Phase::Failed; }
    bool Succeeded() const { return phase_ == Phase::Done; }
    const PackageResult& Result() const { return result_; }
    const std::string& StatusLine() const { return statusLine_; }
    const std::vector<std::string>& LogLines() const { return logLines_; }
    const std::filesystem::path& ProjectRoot() const { return projectRoot_; }

    // Test/preview hooks.
    bool WaitForPackagingForPreview(int timeoutMs = 180000);
    void SetPlayerExecutableForPreview(std::filesystem::path exePath) {
        playerExeOverride_ = std::move(exePath);
    }

    // Introspection for previews and self-tests.
    int PlatformCount() const { return 2; }
    std::string PlatformName(int index) const;
    int SelectedPlatform() const { return selectedPlatform_; }
    void SelectPlatform(int index) {
        if (index >= 0 && index < PlatformCount() && phase_ != Phase::Running) {
            selectedPlatform_ = index;
        }
    }
    Rect PlatformCardRect(int index) const;
    Rect PackageButtonRect() const { return layout_.packageButton; }
    Rect RunButtonRect() const { return layout_.runButton; }
    Rect StatusBoxRect() const { return layout_.statusBox; }
    // True when the selected platform's package exists on disk ("运行" enabled).
    bool CanRunPackaged() const { return runEnabled_; }
    void RefreshRunState();
    std::string OutputFileName() const;
    bool UsesNetworking() const;

    std::function<void()> onCancel;

private:
    enum class Phase {
        Idle,
        Running,
        Done,
        Failed,
    };

    struct Layout {
        Rect title;
        Rect subtitle;
        Rect platformLabel;
        Rect platformCards[2];
        Rect statusBox;
        Rect footerHint;
        Rect packageButton;
        Rect runButton;
    };

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    void ComputeLayout() const;
    void ApplyResult(PackageResult&& result);
    void AppendWrapped(DrawList& drawList, const std::string& text, float x, float& y,
                       float maxWidth, int face, int pixelSize, Color color, float lineStep,
                       float maxY) const;

    FontAtlas& fonts_;
    std::filesystem::path projectRoot_;
    mutable std::filesystem::path networkingCacheRoot_;
    mutable bool networkingCacheValue_ = false;
    mutable bool networkingCacheValid_ = false;
    std::filesystem::path playerExeOverride_;
    Theme theme_ = MakeTheme(true);
    float width_ = 720.0f;
    float height_ = 520.0f;
    float scale_ = 1.0f;
    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    double time_ = 0.0;
    mutable Layout layout_;

    int selectedPlatform_ = 0;
    bool packagePressed_ = false;
    bool runPressed_ = false;
    bool runEnabled_ = false;
    int runCheckPlatform_ = -1;
    double runCheckTime_ = -100.0;
    int cardPressed_ = -1;
    Phase phase_ = Phase::Idle;
    PackageResult result_;
    std::string statusLine_;
    std::vector<std::string> logLines_;

    // Worker-thread state.
    std::thread worker_;
    std::atomic<bool> workerFinished_{false};
    mutable std::mutex mutex_;
    std::string runningStep_;
    PackageResult workerResult_;
    bool workerResultReady_ = false;
    std::thread::id workerId_{};
};

} // namespace intro
