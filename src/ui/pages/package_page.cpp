#include "ui/pages/package_page.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

Color SuccessColor(const Theme& theme) {
    return theme.dark ? Hex(0x56D364) : Hex(0x1A7F37);
}

std::vector<std::string> WrapText(FontAtlas& fonts, const std::string& text, int face,
                                  int pixelSize, float maxWidth) {
    const char* mapped = TranslateUiText(text.c_str());
    const std::string source = mapped != text.c_str() ? std::string(mapped) : text;
    std::vector<std::string> lines;
    std::string current;
    size_t at = 0;
    auto flush = [&]() {
        lines.push_back(current);
        current.clear();
    };
    while (at < source.size()) {
        if (source[at] == '\r') {
            ++at;
            continue;
        }
        if (source[at] == '\n') {
            flush();
            ++at;
            continue;
        }
        const size_t begin = at;
        const uint32_t cp = Utf8Decode(source, at);
        const std::string piece = source.substr(begin, at - begin);
        if (cp == ' ' && current.empty()) {
            continue;
        }
        const std::string candidate = current + piece;
        if (!current.empty() && fonts.Measure(candidate, face, pixelSize) > maxWidth) {
            flush();
            if (cp == ' ') {
                continue;
            }
            current = piece;
        } else {
            current = candidate;
        }
    }
    if (!current.empty() || lines.empty()) {
        flush();
    }
    for (std::string& line : lines) {
        while (!line.empty() && line.back() == ' ') {
            line.pop_back();
        }
    }
    return lines;
}

} // namespace

PackagePage::PackagePage(FontAtlas& fonts, std::filesystem::path projectRoot)
    : fonts_(fonts), projectRoot_(std::move(projectRoot)) {
    std::error_code ec;
    if (!projectRoot_.empty()) {
        projectRoot_ = std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    }
}

PackagePage::~PackagePage() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void PackagePage::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
    ComputeLayout();
}

void PackagePage::SetTheme(const Theme& theme) { theme_ = theme; }

void PackagePage::PreloadFonts() {
    const float dips[] = {12.0f, 13.0f, 14.0f, 15.0f, 16.0f, 20.0f, 24.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
    }
}

float PackagePage::S(float value) const { return std::round(value * scale_); }

int PackagePage::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float PackagePage::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

void PackagePage::ComputeLayout() const {
    Layout layout;
    const float pad = S(28.0f);
    const float contentWidth = std::max(S(200.0f), width_ - pad * 2.0f);
    layout.title = {pad, S(22.0f), contentWidth, S(34.0f)};
    layout.subtitle = {pad, S(60.0f), contentWidth, S(22.0f)};
    layout.platformLabel = {pad, S(96.0f), contentWidth, S(20.0f)};
    const float cardY = S(122.0f);
    const float cardGap = S(12.0f);
    const float cardWidth = (contentWidth - cardGap) * 0.5f;
    layout.platformCards[0] = {pad, cardY, cardWidth, S(78.0f)};
    layout.platformCards[1] = {pad + cardWidth + cardGap, cardY, cardWidth, S(78.0f)};

    const float buttonWidth = S(132.0f);
    const float runWidth = S(96.0f);
    const float buttonGap = S(10.0f);
    const float buttonHeight = S(40.0f);
    const float buttonY = height_ - S(26.0f) - buttonHeight;
    layout.packageButton = {width_ - pad - buttonWidth, buttonY, buttonWidth, buttonHeight};
    layout.runButton = {layout.packageButton.x - buttonGap - runWidth, buttonY, runWidth,
                        buttonHeight};
    layout.footerHint = {pad, buttonY,
                         std::max(0.0f, contentWidth - buttonWidth - runWidth - buttonGap -
                                            S(18.0f)),
                         buttonHeight};

    const float statusY = cardY + S(78.0f) + S(18.0f);
    const float statusBottom = buttonY - S(18.0f);
    layout.statusBox = {pad, statusY, contentWidth,
                        std::max(S(110.0f), statusBottom - statusY)};
    layout_ = layout;
}

std::string PackagePage::PlatformName(int index) const {
    if (index == 0) return "Windows";
    if (index == 1) return "Web";
    return {};
}

Rect PackagePage::PlatformCardRect(int index) const {
    if (index < 0 || index >= PlatformCount()) {
        return {};
    }
    ComputeLayout();
    return layout_.platformCards[index];
}

bool PackagePage::UsesNetworking() const {
    if (!networkingCacheValid_ || networkingCacheRoot_ != projectRoot_) {
        networkingCacheRoot_ = projectRoot_;
        networkingCacheValue_ = !projectRoot_.empty() && ProjectUsesNetworking(projectRoot_);
        networkingCacheValid_ = true;
    }
    return networkingCacheValue_;
}

std::string PackagePage::OutputFileName() const {
    const bool networked = UsesNetworking();
    if (selectedPlatform_ == 1) {
        return "build\\client\\web\\index.html";
    }
    const std::string name = PackageProjectDisplayName(projectRoot_);
    return "build\\client\\win64\\" + name + ".exe";
}

void PackagePage::StartPackaging() {
    if (phase_ == Phase::Running) {
        return;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    if (projectRoot_.empty()) {
        PackageResult failed;
        failed.success = false;
        failed.summary = "打包失败：没有打开项目";
        ApplyResult(std::move(failed));
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        runningStep_ = "正在准备打包…";
        workerResult_ = PackageResult{};
        workerResultReady_ = false;
    }
    workerFinished_.store(false);
    phase_ = Phase::Running;
    result_ = PackageResult{};
    statusLine_ = "正在打包…";
    logLines_.clear();

    const std::filesystem::path playerExe = playerExeOverride_;
    const PackagePlatform targetPlatform =
        selectedPlatform_ == 1 ? PackagePlatform::Web : PackagePlatform::WindowsX64;
    worker_ = std::thread([this, playerExe, targetPlatform]() {
        PackageResult produced = PackageProject(
            projectRoot_, playerExe, [this](const std::string& step) {
                std::lock_guard<std::mutex> lock(mutex_);
                runningStep_ = step;
            }, targetPlatform);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            workerResult_ = std::move(produced);
            workerResultReady_ = true;
        }
        workerFinished_.store(true);
    });
}

void PackagePage::Poll() {
    if (phase_ != Phase::Running || !workerFinished_.load()) {
        return;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    PackageResult produced;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        produced = std::move(workerResult_);
        workerResultReady_ = false;
    }
    ApplyResult(std::move(produced));
}

void PackagePage::ApplyResult(PackageResult&& produced) {
    networkingCacheValid_ = false;
    result_ = std::move(produced);
    statusLine_ = result_.summary;
    logLines_ = result_.messages;
    phase_ = result_.success ? Phase::Done : Phase::Failed;
    runCheckPlatform_ = -1;
    RefreshRunState();
}

void PackagePage::RefreshRunState() {
    if (projectRoot_.empty()) {
        runEnabled_ = false;
        return;
    }
    const PackagePlatform platform =
        selectedPlatform_ == 1 ? PackagePlatform::Web : PackagePlatform::WindowsX64;
    runEnabled_ = HasPackagedOutput(projectRoot_, platform);
}

bool PackagePage::WaitForPackagingForPreview(int timeoutMs) {
    const auto start = std::chrono::steady_clock::now();
    while (phase_ == Phase::Running) {
        Poll();
        if (phase_ != Phase::Running) {
            break;
        }
        if (std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start)
                .count() >= timeoutMs) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    Poll();
    return phase_ != Phase::Running;
}

CursorType PackagePage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    time_ = input.time;
    Poll();
    ComputeLayout();

    // Re-check the packaged output periodically (and whenever the platform
    // changes) so the 运行 button enables as soon as a package exists on disk.
    if (runCheckPlatform_ != selectedPlatform_ || time_ - runCheckTime_ > 0.4 ||
        time_ < runCheckTime_) {
        runCheckPlatform_ = selectedPlatform_;
        runCheckTime_ = time_;
        RefreshRunState();
    }

    const Rect button = layout_.packageButton;
    const bool overButton = button.contains(mouseX_, mouseY_) && phase_ != Phase::Running;
    const Rect runButton = layout_.runButton;
    const bool overRun =
        runEnabled_ && runButton.contains(mouseX_, mouseY_) && phase_ != Phase::Running;

    if (input.mousePressed) {
        packagePressed_ = false;
        runPressed_ = false;
        cardPressed_ = -1;
        if (overButton) {
            packagePressed_ = true;
        } else if (overRun) {
            runPressed_ = true;
        } else if (phase_ != Phase::Running) {
            for (int i = 0; i < PlatformCount(); ++i) {
                if (layout_.platformCards[i].contains(mouseX_, mouseY_)) {
                    cardPressed_ = i;
                    break;
                }
            }
        }
    }
    if (input.mouseReleased) {
        if (packagePressed_ && overButton) {
            StartPackaging();
        } else if (runPressed_ && overRun) {
            const PackagePlatform platform =
                selectedPlatform_ == 1 ? PackagePlatform::Web : PackagePlatform::WindowsX64;
            std::string error;
            if (!RunPackagedOutput(projectRoot_, platform, &error)) {
                statusLine_ = error;
            } else {
                statusLine_ = selectedPlatform_ == 1 ? "已在浏览器中打开 Web 打包"
                                                     : "已启动打包后的程序";
            }
        } else if (cardPressed_ >= 0 && cardPressed_ < PlatformCount() &&
                   layout_.platformCards[cardPressed_].contains(mouseX_, mouseY_)) {
            selectedPlatform_ = cardPressed_;
            runCheckPlatform_ = -1;
        }
        packagePressed_ = false;
        runPressed_ = false;
        cardPressed_ = -1;
    }
    if (!input.mouseDown) {
        packagePressed_ = false;
        runPressed_ = false;
        cardPressed_ = -1;
    }

    for (int key : input.keys) {
        if (key == GLFW_KEY_ESCAPE) {
            if (phase_ != Phase::Running && onCancel) {
                onCancel();
            }
        } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            if (phase_ != Phase::Running) {
                StartPackaging();
            }
        }
    }

    bool overCard = false;
    for (int i = 0; i < PlatformCount(); ++i) {
        overCard = overCard || (layout_.platformCards[i].contains(mouseX_, mouseY_) &&
                                phase_ != Phase::Running);
    }
    const bool hand = overButton || overRun || overCard;
    return hand ? CursorType::Hand : CursorType::Arrow;
}

void PackagePage::AppendWrapped(DrawList& drawList, const std::string& text, float x,
                                float& y, float maxWidth, int face, int pixelSize,
                                Color color, float lineStep, float maxY) const {
    const std::vector<std::string> lines =
        WrapText(fonts_, text, face, pixelSize, maxWidth);
    for (const std::string& line : lines) {
        if (y + lineStep > maxY + S(2.0f)) {
            break;
        }
        drawList.AddText(fonts_, x, y + fonts_.Ascent(face, pixelSize), line, face, pixelSize,
                         color);
        y += lineStep;
    }
}

void PackagePage::Draw(DrawList& drawList) {
    ComputeLayout();
    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.contentBg);
    const Color success = SuccessColor(theme_);

    const int titlePx = Px(24.0f);
    drawList.AddText(fonts_, layout_.title.x,
                     BaselineInRect(layout_.title, kFaceBold, titlePx), "打包", kFaceBold,
                     titlePx, theme_.text);
    const int subtitlePx = Px(13.0f);
    drawList.AddText(fonts_, layout_.subtitle.x,
                     BaselineInRect(layout_.subtitle, kFaceRegular, subtitlePx),
                     "选择一个平台，将项目打包为原生桌面程序或可直接部署的 WebGPU 网页",
                     kFaceRegular, subtitlePx, theme_.textDim);

    const int labelPx = Px(13.0f);
    drawList.AddText(fonts_, layout_.platformLabel.x,
                     BaselineInRect(layout_.platformLabel, kFaceBold, labelPx), "选择平台",
                     kFaceBold, labelPx, theme_.textDim);

    // ---- Platform tab list: icon on the left, label on the right. ----
    for (int i = 0; i < PlatformCount(); ++i) {
        const Rect& card = layout_.platformCards[i];
        const bool selected = selectedPlatform_ == i;
        const bool hovered = card.contains(mouseX_, mouseY_) && phase_ != Phase::Running;
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        float borderThickness = std::max(1.0f, S(1.0f));
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, hovered ? 0.17f : 0.11f);
            border = theme_.accent;
            borderThickness = std::max(1.5f, S(2.0f));
        } else if (hovered) {
            background = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
        }
        drawList.AddRoundedRect(card, S(12.0f), background);
        drawList.AddRoundedRectOutline(card, S(12.0f), borderThickness, border);

        const float tileSize = S(52.0f);
        const Rect tile{card.x + S(16.0f), card.y + (card.h - tileSize) * 0.5f, tileSize,
                        tileSize};
        drawList.AddRoundedRect(tile, S(12.0f),
                                Mix(theme_.fieldBg, theme_.accent, selected ? 0.22f : 0.07f));
        if (selected) {
            drawList.AddRoundedRectOutline(tile, S(12.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 150));
        }
        const Rect logo = tile.inset(S(14.0f));
        const Color logoColor = selected ? theme_.accent : theme_.textDim;
        const float gap = std::max(1.0f, logo.w * 0.10f);
        if (i == 0) {
            const float paneW = (logo.w - gap) * 0.5f;
            const float paneH = (logo.h - gap) * 0.5f;
            const float paneRadius = std::max(1.0f, S(1.5f));
            drawList.AddRoundedRect({logo.x, logo.y, paneW, paneH}, paneRadius, logoColor);
            drawList.AddRoundedRect({logo.x + paneW + gap, logo.y, paneW, paneH}, paneRadius,
                                    logoColor);
            drawList.AddRoundedRect({logo.x, logo.y + paneH + gap, paneW, paneH}, paneRadius,
                                    logoColor);
            drawList.AddRoundedRect({logo.x + paneW + gap, logo.y + paneH + gap, paneW, paneH},
                                    paneRadius, logoColor);
        } else {
            // Web card: a small globe with a meridian and a latitude line.
            const Vec2 center = logo.center();
            const float radius = logo.w * 0.5f;
            const float line = std::max(1.2f, S(1.5f));
            drawList.AddRing(center, radius, radius - line, logoColor, 28);
            drawList.AddRing(center, radius * 0.44f, radius * 0.44f - line, logoColor, 24);
            drawList.AddLine({center.x - radius, center.y}, {center.x + radius, center.y},
                             line, logoColor);
            drawList.AddArc(center, radius * 0.92f, 0.0f, 3.1415926f, line, logoColor, 16);
        }

        const float textX = tile.right() + S(16.0f);
        const int namePx = Px(16.0f);
        const int detailPx = Px(12.0f);
        const Rect nameRect{textX, card.y + card.h * 0.5f - S(22.0f), card.w, S(26.0f)};
        const Rect detailRect{textX, nameRect.bottom() + S(1.0f), card.w, S(18.0f)};
        drawList.AddText(fonts_, textX, BaselineInRect(nameRect, kFaceBold, namePx),
                         PlatformName(i), kFaceBold, namePx, theme_.text);
        drawList.AddText(fonts_, textX, BaselineInRect(detailRect, kFaceRegular, detailPx),
                         i == 0 ? "Windows 10 / 11 · x64"
                                : "WebGPU · 静态网页 · WASM",
                         kFaceRegular, detailPx,
                         theme_.textDim);

        // Selection marker on the far right.
        const float markerRadius = S(11.0f);
        const Vec2 markerCenter{card.right() - S(30.0f), card.center().y};
        if (selected) {
            drawList.AddCircle(markerCenter, markerRadius, theme_.accent, 32);
            const Rect checkBox{markerCenter.x - S(7.0f), markerCenter.y - S(7.0f), S(14.0f),
                                S(14.0f)};
            icons::Check(drawList, checkBox, theme_.accentText);
        } else {
            drawList.AddRing(markerCenter, markerRadius, markerRadius - std::max(1.0f, S(1.5f)),
                             theme_.fieldBorder, 32);
        }
    }

    // ---- Status panel ----
    const Rect box = layout_.statusBox;
    drawList.AddRoundedRect(box, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(box, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);
    const float contentX = box.x + S(18.0f);
    const float contentWidth = std::max(0.0f, box.w - S(36.0f));
    const float contentBottom = box.bottom() - S(12.0f);
    const float iconCenterX = box.x + S(32.0f);
    const float headerY = box.y + S(18.0f);
    const float bodyX = box.x + S(54.0f);
    const float bodyWidth = std::max(S(80.0f), box.right() - S(18.0f) - bodyX);
    const int headerPx = Px(15.0f);
    const int bodyPx = Px(13.0f);
    const float bodyStep = S(21.0f);

    if (phase_ == Phase::Running) {
        const Vec2 center{iconCenterX, headerY + S(11.0f)};
        const float angle = static_cast<float>(std::fmod(time_ * 2.4, 6.28318530718));
        drawList.AddArc(center, S(9.0f), angle, angle + 4.3f, std::max(1.5f, S(2.5f)),
                        theme_.accent, 24);
        drawList.AddText(fonts_, bodyX, headerY + fonts_.Ascent(kFaceBold, headerPx),
                         "正在打包…", kFaceBold, headerPx, theme_.text);
        std::string step;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            step = runningStep_;
        }
        float y = headerY + S(34.0f);
        AppendWrapped(drawList, step, contentX, y, contentWidth, kFaceRegular, bodyPx,
                      theme_.textDim, bodyStep, contentBottom - S(24.0f));
        const std::string hint = std::string(Tr("输出位置：")) + OutputFileName();
        drawList.AddText(fonts_, contentX, box.bottom() - S(16.0f) - fonts_.Descent(kFaceRegular, Px(12.0f)),
                         hint, kFaceRegular, Px(12.0f), theme_.textFaint);
    } else if (phase_ == Phase::Done) {
        const Vec2 center{iconCenterX, headerY + S(11.0f)};
        drawList.AddCircle(center, S(10.0f), success, 32);
        const Rect checkBox{center.x - S(6.0f), center.y - S(6.0f), S(12.0f), S(12.0f)};
        icons::Check(drawList, checkBox, theme_.contentBg);
        drawList.AddText(fonts_, bodyX, headerY + fonts_.Ascent(kFaceBold, headerPx),
                         "打包成功", kFaceBold, headerPx, theme_.text);
        float y = headerY + S(34.0f);
        AppendWrapped(drawList, std::string(Tr("已生成 ")) + OutputFileName(), contentX, y, contentWidth,
                      kFaceBold, bodyPx, theme_.text, bodyStep, contentBottom - S(52.0f));
        const std::string fullPath = platform::PathToUtf8(result_.outputPath);
        AppendWrapped(drawList, std::string(Tr("完整路径：")) + fullPath, contentX, y, contentWidth, kFaceRegular,
                      Px(12.0f), theme_.textDim, S(20.0f), contentBottom - S(26.0f));
        float hintY = y + S(2.0f);
        std::string doneHint;
        if (selectedPlatform_ == 1) {
            doneHint = "build/client/web 是纯静态前端：把整个文件夹上传到任意静态站点即可运行，"
                       "无需后端；C++ 脚本已编译为 WebAssembly，图形使用 WebGPU。";
        } else if (result_.hasServerPackage) {
            doneHint = "客户端位于 build\\client\\win64，专用服务器位于 build\\server\\win64；"
                       "服务器程序打开控制台显示调试信息并自动监听 7777 端口。";
        } else {
            doneHint = "整个输出文件夹就是可运行的游戏，无需解压；复制整个文件夹到其他 Windows "
                       "电脑即可直接运行，无需安装 Visual C++ 运行库。";
        }
        AppendWrapped(drawList, doneHint, contentX, hintY, contentWidth, kFaceRegular,
                      Px(12.0f), theme_.textDim, S(20.0f), contentBottom);
    } else if (phase_ == Phase::Failed) {
        const Vec2 center{iconCenterX, headerY + S(11.0f)};
        drawList.AddCircle(center, S(10.0f), theme_.danger, 32);
        const float markW = std::max(1.5f, S(2.2f));
        drawList.AddLine({center.x, center.y - S(5.0f)}, {center.x, center.y + S(1.5f)}, markW,
                         theme_.contentBg);
        drawList.AddCircle({center.x, center.y + S(5.0f)}, std::max(1.0f, S(1.4f)),
                           theme_.contentBg, 12);
        drawList.AddText(fonts_, bodyX, headerY + fonts_.Ascent(kFaceBold, headerPx),
                         "打包失败", kFaceBold, headerPx, theme_.text);
        float y = headerY + S(34.0f);
        bool first = true;
        for (const std::string& line : result_.messages) {
            std::string text = line;
            if (text.rfind("[错误] ", 0) == 0) {
                text.erase(0, std::string("[错误] ").size());
            } else if (text.rfind("[Error] ", 0) == 0) {
                text.erase(0, std::string("[Error] ").size());
            } else if (text.rfind("[信息] ", 0) == 0 ||
                       text.rfind("[Info] ", 0) == 0) {
                continue;
            }
            AppendWrapped(drawList, text, contentX, y, contentWidth, kFaceRegular, bodyPx,
                          first ? theme_.danger : theme_.textDim, bodyStep,
                          contentBottom - S(2.0f));
            first = false;
        }
        if (result_.messages.empty()) {
            AppendWrapped(drawList, result_.summary, contentX, y, contentWidth, kFaceRegular,
                          bodyPx, theme_.danger, bodyStep, contentBottom - S(2.0f));
        }
    } else {
        const Vec2 center{iconCenterX, headerY + S(11.0f)};
        drawList.AddRing(center, S(10.0f), S(10.0f) - std::max(1.5f, S(2.0f)),
                         theme_.textFaint, 32);
        drawList.AddCircle(center, std::max(1.0f, S(2.0f)), theme_.textFaint, 12);
        drawList.AddText(fonts_, bodyX, headerY + fonts_.Ascent(kFaceBold, headerPx),
                         "准备就绪", kFaceBold, headerPx, theme_.text);
        float y = headerY + S(34.0f);
        const bool networked = UsesNetworking();
        const std::string readyText =
            selectedPlatform_ == 1
                ? (networked
                       ? "检测到网络脚本：Web 打包会把 C++ 脚本编译为 WebAssembly，并输出静态客户端到 "
                         "build\\client\\web；专用服务器仅支持 win64。"
                       : "Web 打包会把默认场景的 C++ 脚本编译为 WebAssembly，并生成纯前端 "
                         "WebGPU 运行页面；输出到 build\\client\\web，不依赖后端服务。")
                : (networked
                       ? "检测到网络脚本：Windows 打包会同时生成客户端 build\\client\\win64 与"
                         "专用服务器 build\\server\\win64。"
                       : "Windows 打包会重新编译默认场景的脚本，并把项目文件、脚本库和引擎 EXE "
                         "复制到 build\\client\\win64；不会生成自解压 EXE。");
        AppendWrapped(drawList, readyText, contentX, y, contentWidth, kFaceRegular, bodyPx,
                      theme_.textDim, bodyStep, contentBottom - S(50.0f));
        AppendWrapped(drawList, std::string(Tr("输出位置：")) + OutputFileName(), contentX, y, contentWidth,
                      kFaceRegular, Px(12.0f), theme_.textDim, S(20.0f), contentBottom - S(24.0f));
        float hintY = y + S(2.0f);
        AppendWrapped(drawList, "提示：打包前会保存当前已打开并且有未保存修改的场景和代码文件。",
                      contentX, hintY, contentWidth, kFaceRegular, Px(12.0f),
                      theme_.textFaint, S(20.0f), contentBottom);
    }

    // ---- Footer: output hint on the left, the "打包" button on the right. ----
    const std::string outputHint = std::string(Tr("输出：")) + OutputFileName();
    drawList.AddTextEllipsized(fonts_, layout_.footerHint.x,
                               BaselineInRect(layout_.footerHint, kFaceRegular, Px(12.0f)),
                               outputHint, kFaceRegular, Px(12.0f), theme_.textFaint,
                               layout_.footerHint.w);

    // ---- "运行" button (left of 打包), enabled only when the selected
    // platform already has a package on disk. ----
    {
        const Rect& runRect = layout_.runButton;
        const bool running = phase_ == Phase::Running;
        const bool enabled = runEnabled_ && !running;
        const bool overRun = enabled && runRect.contains(mouseX_, mouseY_);
        Color bg = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        Color fg = theme_.textFaint;
        if (enabled) {
            fg = theme_.text;
            border = Mix(theme_.fieldBorder, theme_.text, 0.28f);
        }
        if (runPressed_ && overRun) {
            bg = Mix(theme_.fieldBg, theme_.accent, 0.22f);
            border = theme_.accent;
        } else if (overRun) {
            bg = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.accent, 0.55f);
        }
        drawList.AddRoundedRect(runRect, S(8.0f), bg);
        drawList.AddRoundedRectOutline(runRect, S(8.0f), std::max(1.0f, S(1.0f)), border);
        const std::string runLabel = "运行";
        const int runPx = Px(14.0f);
        const float runLabelWidth = fonts_.Measure(runLabel, kFaceBold, runPx);
        // Small play triangle to the left of the label.
        const float triSize = S(8.0f);
        const float triX = runRect.center().x - (runLabelWidth + triSize + S(6.0f)) * 0.5f;
        const float triY = runRect.center().y;
        const Vec2 tri[3] = {{triX, triY - triSize * 0.55f},
                             {triX + triSize, triY},
                             {triX, triY + triSize * 0.55f}};
        drawList.AddPolygonFan(tri, 3, fg);
        drawList.AddText(fonts_, triX + triSize + S(6.0f),
                         BaselineInRect(runRect, kFaceBold, runPx), runLabel, kFaceBold, runPx,
                         fg);
    }

    const Rect& button = layout_.packageButton;
    const bool running = phase_ == Phase::Running;
    const bool overButton = button.contains(mouseX_, mouseY_) && !running;
    Color buttonBackground = theme_.accent;
    Color buttonText = theme_.accentText;
    Color buttonBorder = theme_.accent;
    if (running) {
        buttonBackground = theme_.fieldBg;
        buttonText = theme_.textFaint;
        buttonBorder = theme_.fieldBorder;
    } else if (packagePressed_ && overButton) {
        buttonBackground = theme_.accentPressed;
        buttonBorder = theme_.accentPressed;
    } else if (overButton) {
        buttonBackground = theme_.accentHover;
        buttonBorder = theme_.accentHover;
    }
    drawList.AddRoundedRect(button, S(8.0f), buttonBackground);
    drawList.AddRoundedRectOutline(button, S(8.0f), std::max(1.0f, S(1.0f)), buttonBorder);
    const std::string buttonLabel = running ? "正在打包…" : "打包";
    const int buttonPx = Px(14.0f);
    const float labelWidth = fonts_.Measure(buttonLabel, kFaceBold, buttonPx);
    drawList.AddText(fonts_, button.center().x - labelWidth * 0.5f,
                     BaselineInRect(button, kFaceBold, buttonPx), buttonLabel, kFaceBold,
                     buttonPx, buttonText);
}

} // namespace intro
