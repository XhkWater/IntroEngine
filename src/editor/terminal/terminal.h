#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

#include "core/common.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;
struct Theme;

// Embedded cmd terminal panel. The child cmd.exe runs inside a hidden Windows
// pseudoconsole (ConPTY); its VT output is parsed into a character grid and
// rendered by the engine's Vulkan 2D draw list. Input is forwarded to the
// pseudoconsole's input pipe.
class Terminal {
public:
    explicit Terminal(FontAtlas& fonts);
    ~Terminal();

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    void SetScale(float scale);

    // Starts a hidden cmd.exe session in `cwd` (the project root). Stops any
    // previous session first.
    bool Start(const std::filesystem::path& cwd);
    bool Restart(const std::filesystem::path& cwd);
    void Stop();
    bool Running() const { return process_ != nullptr; }
    bool Started() const { return started_; }
    void Poll();

    const std::filesystem::path& WorkingDirectory() const { return cwd_; }
    const std::string& LastError() const { return error_; }
    int Columns() const { return cols_; }
    int Rows() const { return rows_; }
    std::size_t HistoryLineCount() const { return history_.size(); }
    std::string ScreenText() const;

    // Handles pointer / wheel / keyboard input for one frame and polls the
    // process. Returns true when the event was consumed by this terminal.
    bool Update(const UiInput& input, const Rect& body, bool focused);
    void Draw(DrawList& drawList, const Rect& body, const Theme& theme, bool focused) const;

    // Preview / self-test hook: feeds raw VT bytes into the emulator without
    // spawning a child process.
    void FeedForPreview(const std::string& bytes);

private:
    static constexpr uint32_t kDefaultColor = 0x01000000u;
    static constexpr uint32_t kPaletteFlag = 0x02000000u;
    static constexpr uint32_t kRgbFlag = 0x04000000u;
    enum CellFlags : uint8_t {
        kBold = 1,
        kUnderline = 2,
        kInverse = 4,
        kWide = 8,
        kContinuation = 16,
    };
    struct Cell {
        uint32_t cp = 0;
        uint32_t fg = kDefaultColor;
        uint32_t bg = kDefaultColor;
        uint8_t flags = 0;
    };
    using Line = std::vector<Cell>;
    struct Pos {
        int line = -1;
        int col = 0;
    };

    void UpdateMetrics();
    void UpdateLayout(const Rect& body);
    void ResetEmulator();
    void ResetScreenState();
    Line MakeLine(int columns) const;
    Cell BlankCell() const;
    void ResizeGrid(int newCols, int newRows);
    void PushHistory(Line&& line);
    void ScrollUpRegion(int top, int bottom, int count);
    void ScrollDownRegion(int top, int bottom, int count);
    void LineFeed();
    void PutChar(uint32_t cp, int width);
    void ClearCellForOverwrite(int row, int col);
    void Feed(std::string_view bytes);
    void HandleOsc(const std::string& payload);
    void ParsePending();
    void HandleCsi(const std::string& params, char finalChar);
    void HandleSgr(const std::vector<int>& params);
    void ResetAttributes();
    void WriteInput(const std::string& text);
    void PollOutput();
    void CleanupSession(bool appendExitNotice);
    void ScrollByWheel(float scrollY);
    void CopySelection();
    void PasteClipboard();
    Pos PositionAt(float x, float y, const Rect& body) const;
    bool CellSelected(int line, int col) const;
    std::string SelectionText() const;
    Line* CombinedLine(int index);
    const Line* CombinedLine(int index) const;

    FontAtlas& fonts_;
    float scale_ = 1.0f;
    int pixelSize_ = 13;
    float cellWidth_ = 8.0f;
    float lineHeight_ = 18.0f;
    float paddingX_ = 8.0f;
    float paddingY_ = 6.0f;
    int cols_ = 80;
    int rows_ = 24;
    double lastTime_ = 0.0;

    // Child process / ConPTY handles (kept as void* so this header does not
    // pull in <windows.h>).
    void* pseudoConsole_ = nullptr;
    void* process_ = nullptr;
    void* inputWrite_ = nullptr;
    void* outputRead_ = nullptr;
    bool started_ = false;
    std::filesystem::path cwd_;
    std::string error_;

    // Emulator state.
    std::deque<Line> history_;
    std::vector<Line> screen_;
    int cursorRow_ = 0;
    int cursorCol_ = 0;
    int savedRow_ = 0;
    int savedCol_ = 0;
    bool wrapPending_ = false;
    bool cursorVisible_ = true;
    int scrollTop_ = 0;
    int scrollBottom_ = 23;
    uint32_t fg_ = kDefaultColor;
    uint32_t bg_ = kDefaultColor;
    uint8_t styleFlags_ = 0;
    uint32_t lastPrintedCp_ = 0;
    int lastPrintedWidth_ = 1;
    int scrollOffset_ = 0;
    bool selecting_ = false;
    bool selectionActive_ = false;
    Pos selectionAnchor_{};
    Pos selectionEnd_{};
    std::string pending_;
};

} // namespace intro
