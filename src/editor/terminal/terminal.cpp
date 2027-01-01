#include "editor/terminal/terminal.h"

#include "core/i18n.h"
#include "core/platform.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/theme.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include <windows.h>

namespace intro {
namespace {

constexpr uint32_t kDefaultColor = 0x01000000u;
constexpr uint32_t kPaletteFlag = 0x02000000u;
constexpr uint32_t kRgbFlag = 0x04000000u;
constexpr size_t kMaxHistoryLines = 2000;

constexpr uint32_t kDarkPalette[16] = {
    0x000000, 0xCD3131, 0x0DBC79, 0xE5E510, 0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5,
    0x666666, 0xF14C4C, 0x23D18B, 0xF5F543, 0x3B8EEA, 0xD670D6, 0x29B8DB, 0xFFFFFF,
};
constexpr uint32_t kLightPalette[16] = {
    0x000000, 0xCD3131, 0x00BC00, 0x949800, 0x0451A5, 0xBC05BC, 0x0598BC, 0x555555,
    0x666666, 0xCD3131, 0x14CE14, 0xB5BA00, 0x0451A5, 0xBC05BC, 0x0598BC, 0xA5A5A5,
};

uint32_t XtermRgb(int index) {
    if (index < 16) {
        return kDarkPalette[index];
    }
    if (index < 232) {
        static const int levels[6] = {0, 95, 135, 175, 215, 255};
        const int value = index - 16;
        const int r = value / 36;
        const int g = (value / 6) % 6;
        const int b = value % 6;
        return (static_cast<uint32_t>(levels[r]) << 16) |
               (static_cast<uint32_t>(levels[g]) << 8) |
               static_cast<uint32_t>(levels[b]);
    }
    const int gray = std::min(255, 8 + (index - 232) * 10);
    return (static_cast<uint32_t>(gray) << 16) | (static_cast<uint32_t>(gray) << 8) |
           static_cast<uint32_t>(gray);
}

Color ResolveColor(uint32_t encoded, Color defaultColor, bool dark) {
    if (encoded == kDefaultColor) {
        return defaultColor;
    }
    if ((encoded & kPaletteFlag) != 0) {
        const int index = static_cast<int>(encoded & 0x0Fu);
        return Hex(dark ? kDarkPalette[index] : kLightPalette[index]);
    }
    return Hex(encoded & 0x00FFFFFFu);
}

int CodepointWidth(uint32_t cp) {
    if (cp == 0) {
        return 0;
    }
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) {
        return 0;
    }
    // Combining marks / zero-width joiners / variation selectors.
    if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
        (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x200B && cp <= 0x200F) ||
        (cp >= 0x20D0 && cp <= 0x20FF) || (cp >= 0xFE00 && cp <= 0xFE0F) ||
        (cp >= 0xFE20 && cp <= 0xFE2F)) {
        return 0;
    }
    // Wide East Asian / emoji ranges.
    if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) ||
        (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
        (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
        (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1FAFF) ||
        (cp >= 0x20000 && cp <= 0x3FFFD)) {
        return 2;
    }
    return 1;
}

struct ConPtyApi {
    HRESULT(WINAPI* create)(COORD, HANDLE, HANDLE, DWORD, void**);
    HRESULT(WINAPI* resize)(void*, COORD);
    void(WINAPI* close)(void*);
};

ConPtyApi LoadConPtyApi() {
    ConPtyApi api{};
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    if (!kernel) {
        return api;
    }
    api.create = reinterpret_cast<decltype(api.create)>(
        reinterpret_cast<void*>(GetProcAddress(kernel, "CreatePseudoConsole")));
    api.resize = reinterpret_cast<decltype(api.resize)>(
        reinterpret_cast<void*>(GetProcAddress(kernel, "ResizePseudoConsole")));
    api.close = reinterpret_cast<decltype(api.close)>(
        reinterpret_cast<void*>(GetProcAddress(kernel, "ClosePseudoConsole")));
    return api;
}

bool IsModifierKey(int key) {
    return key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_RIGHT_SHIFT ||
           key == GLFW_KEY_LEFT_CONTROL || key == GLFW_KEY_RIGHT_CONTROL ||
           key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT ||
           key == GLFW_KEY_LEFT_SUPER || key == GLFW_KEY_RIGHT_SUPER;
}

std::string KeySequence(int key) {
    switch (key) {
    case GLFW_KEY_ENTER:
    case GLFW_KEY_KP_ENTER:
        return "\r";
    case GLFW_KEY_BACKSPACE:
        return "\x7f";
    case GLFW_KEY_TAB:
        return "\t";
    case GLFW_KEY_ESCAPE:
        return "\x1b";
    case GLFW_KEY_UP:
        return "\x1b[A";
    case GLFW_KEY_DOWN:
        return "\x1b[B";
    case GLFW_KEY_RIGHT:
        return "\x1b[C";
    case GLFW_KEY_LEFT:
        return "\x1b[D";
    case GLFW_KEY_HOME:
        return "\x1b[H";
    case GLFW_KEY_END:
        return "\x1b[F";
    case GLFW_KEY_INSERT:
        return "\x1b[2~";
    case GLFW_KEY_DELETE:
        return "\x1b[3~";
    case GLFW_KEY_PAGE_UP:
        return "\x1b[5~";
    case GLFW_KEY_PAGE_DOWN:
        return "\x1b[6~";
    case GLFW_KEY_F1:
        return "\x1bOP";
    case GLFW_KEY_F2:
        return "\x1bOQ";
    case GLFW_KEY_F3:
        return "\x1bOR";
    case GLFW_KEY_F4:
        return "\x1bOS";
    case GLFW_KEY_F5:
        return "\x1b[15~";
    case GLFW_KEY_F6:
        return "\x1b[17~";
    case GLFW_KEY_F7:
        return "\x1b[18~";
    case GLFW_KEY_F8:
        return "\x1b[19~";
    case GLFW_KEY_F9:
        return "\x1b[20~";
    case GLFW_KEY_F10:
        return "\x1b[21~";
    case GLFW_KEY_F11:
        return "\x1b[23~";
    case GLFW_KEY_F12:
        return "\x1b[24~";
    default:
        return {};
    }
}

} // namespace

Terminal::Terminal(FontAtlas& fonts) : fonts_(fonts) {
    UpdateMetrics();
    ResetEmulator();
}

Terminal::~Terminal() {
    Stop();
}

void Terminal::SetScale(float scale) {
    scale_ = std::max(0.5f, scale);
    UpdateMetrics();
}

void Terminal::UpdateMetrics() {
    pixelSize_ = std::max(6, static_cast<int>(std::lround(13.0f * scale_)));
    float advance = fonts_.Measure("M", FontAtlas::kFaceMono, pixelSize_);
    if (advance < 1.0f) {
        advance = fonts_.Measure("M", FontAtlas::kFaceRegular, pixelSize_);
    }
    if (advance < 1.0f) {
        advance = static_cast<float>(pixelSize_) * 0.6f;
    }
    cellWidth_ = std::max(1.0f, advance);
    float height = fonts_.LineHeight(FontAtlas::kFaceMono, pixelSize_);
    if (height < static_cast<float>(pixelSize_)) {
        height = fonts_.LineHeight(FontAtlas::kFaceRegular, pixelSize_);
    }
    if (height < static_cast<float>(pixelSize_)) {
        height = static_cast<float>(pixelSize_) * 1.25f;
    }
    lineHeight_ = std::max(static_cast<float>(pixelSize_),
                           std::ceil(height + 2.0f * scale_));
    paddingX_ = std::round(8.0f * scale_);
    paddingY_ = std::round(6.0f * scale_);
}

Terminal::Cell Terminal::BlankCell() const {
    Cell cell;
    cell.cp = 0;
    cell.fg = kDefaultColor;
    cell.bg = bg_;
    cell.flags = 0;
    return cell;
}

Terminal::Line Terminal::MakeLine(int columns) const {
    return Line(static_cast<size_t>(std::max(1, columns)), Cell{});
}

void Terminal::ResetScreenState() {
    history_.clear();
    screen_.assign(static_cast<size_t>(rows_), MakeLine(cols_));
    cursorRow_ = 0;
    cursorCol_ = 0;
    savedRow_ = 0;
    savedCol_ = 0;
    wrapPending_ = false;
    cursorVisible_ = true;
    scrollTop_ = 0;
    scrollBottom_ = rows_ - 1;
    ResetAttributes();
    lastPrintedCp_ = 0;
    lastPrintedWidth_ = 1;
    scrollOffset_ = 0;
    selecting_ = false;
    selectionActive_ = false;
}

void Terminal::ResetEmulator() {
    pending_.clear();
    ResetScreenState();
}

bool Terminal::Start(const std::filesystem::path& cwd) {
    Stop();
    error_.clear();
    cwd_ = cwd;
    started_ = true;
    ResetEmulator();

    const ConPtyApi api = LoadConPtyApi();
    if (!api.create || !api.resize || !api.close) {
        error_ = "当前系统不支持 ConPTY，无法启动终端";
        started_ = false;
        FeedForPreview(std::string(Tr(error_.c_str())) + "\r\n");
        return false;
    }

    HANDLE ptyIn = INVALID_HANDLE_VALUE;
    HANDLE ptyOut = INVALID_HANDLE_VALUE;
    HANDLE inputWrite = INVALID_HANDLE_VALUE;
    HANDLE outputRead = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&ptyIn, &inputWrite, nullptr, 0) ||
        !CreatePipe(&outputRead, &ptyOut, nullptr, 0)) {
        if (ptyIn != INVALID_HANDLE_VALUE) CloseHandle(ptyIn);
        if (ptyOut != INVALID_HANDLE_VALUE) CloseHandle(ptyOut);
        if (inputWrite != INVALID_HANDLE_VALUE) CloseHandle(inputWrite);
        if (outputRead != INVALID_HANDLE_VALUE) CloseHandle(outputRead);
        error_ = "无法创建终端管道";
        started_ = false;
        FeedForPreview(std::string(Tr(error_.c_str())) + "\r\n");
        return false;
    }
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);

    void* pseudoConsole = nullptr;
    const COORD size{static_cast<SHORT>(cols_), static_cast<SHORT>(rows_)};
    HRESULT hr = api.create(size, ptyIn, ptyOut, 0, &pseudoConsole);
    // ConPTY duplicates the PTY ends of the pipes; close our copies.
    CloseHandle(ptyIn);
    CloseHandle(ptyOut);
    if (FAILED(hr) || !pseudoConsole) {
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        error_ = "无法创建伪控制台（ConPTY）";
        started_ = false;
        FeedForPreview(std::string(Tr(error_.c_str())) + "\r\n");
        return false;
    }

    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<BYTE> attributeBuffer(std::max<SIZE_T>(attributeSize, 1));
    auto* attributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
    bool attributeReady =
        InitializeProcThreadAttributeList(attributeList, 1, 0, &attributeSize) != FALSE;
    if (attributeReady) {
        attributeReady =
            UpdateProcThreadAttribute(attributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                      pseudoConsole, sizeof(pseudoConsole), nullptr, nullptr) !=
            FALSE;
    }
    if (!attributeReady) {
        DeleteProcThreadAttributeList(attributeList);
        api.close(pseudoConsole);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        error_ = "无法配置伪控制台属性";
        started_ = false;
        FeedForPreview(std::string(Tr(error_.c_str())) + "\r\n");
        return false;
    }

    wchar_t comspecBuffer[1024]{};
    const DWORD comspecLength = GetEnvironmentVariableW(L"ComSpec", comspecBuffer, 1024);
    std::wstring comspec =
        (comspecLength > 0 && comspecLength < 1024)
            ? std::wstring(comspecBuffer, comspecLength)
            : std::wstring(L"C:\\Windows\\System32\\cmd.exe");
    std::wstring commandLine =
        L"\"" + comspec +
        L"\" /Q /K \"chcp 65001>nul & prompt $E]7;file:///$P$E\\$P$G\"";

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    startup.StartupInfo.wShowWindow = SW_HIDE;
    startup.lpAttributeList = attributeList;
    PROCESS_INFORMATION processInfo{};
    const std::wstring workDir = cwd_.empty() ? std::wstring() : cwd_.wstring();
    const BOOL created = CreateProcessW(
        comspec.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, nullptr,
        workDir.empty() ? nullptr : workDir.c_str(), &startup.StartupInfo, &processInfo);
    const DWORD createError = created ? 0 : GetLastError();
    DeleteProcThreadAttributeList(attributeList);
    if (!created) {
        api.close(pseudoConsole);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        error_ = std::string(Tr("无法启动隐藏的 cmd.exe（Win32 错误 ")) +
                 std::to_string(static_cast<unsigned long>(createError)) + Tr("）");
        started_ = false;
        FeedForPreview(std::string(Tr(error_.c_str())) + "\r\n");
        return false;
    }
    CloseHandle(processInfo.hThread);
    pseudoConsole_ = pseudoConsole;
    process_ = processInfo.hProcess;
    inputWrite_ = inputWrite;
    outputRead_ = outputRead;
    return true;
}

bool Terminal::Restart(const std::filesystem::path& cwd) {
    return Start(cwd);
}

void Terminal::CleanupSession(bool appendExitNotice) {
    if (inputWrite_) {
        CloseHandle(static_cast<HANDLE>(inputWrite_));
        inputWrite_ = nullptr;
    }
    if (process_) {
        HANDLE process = static_cast<HANDLE>(process_);
        if (WaitForSingleObject(process, 50) != WAIT_OBJECT_0) {
            TerminateProcess(process, 0);
        }
        CloseHandle(process);
        process_ = nullptr;
    }
    if (outputRead_) {
        // Closing the read end unblocks conhost if it is waiting on a full
        // output pipe while shutting down.
        CloseHandle(static_cast<HANDLE>(outputRead_));
        outputRead_ = nullptr;
    }
    if (pseudoConsole_) {
        const ConPtyApi api = LoadConPtyApi();
        if (api.close) {
            api.close(pseudoConsole_);
        }
        pseudoConsole_ = nullptr;
    }
    if (appendExitNotice) {
        Feed(std::string("\r\n\x1b[90m") + Tr("[终端进程已退出，按 Enter 重新启动]") +
             "\x1b[0m\r\n");
    }
}

void Terminal::Stop() {
    CleanupSession(false);
    started_ = false;
}

void Terminal::PollOutput() {
    if (!outputRead_) {
        return;
    }
    size_t totalRead = 0;
    for (int iteration = 0; iteration < 64 && totalRead < 512 * 1024; ++iteration) {
        DWORD available = 0;
        if (!PeekNamedPipe(static_cast<HANDLE>(outputRead_), nullptr, 0, nullptr, &available,
                           nullptr) ||
            available == 0) {
            break;
        }
        char buffer[4096];
        const DWORD want = std::min<DWORD>(available, sizeof(buffer));
        DWORD read = 0;
        if (!ReadFile(static_cast<HANDLE>(outputRead_), buffer, want, &read, nullptr) ||
            read == 0) {
            break;
        }
        Feed(std::string_view(buffer, read));
        totalRead += read;
    }
}

void Terminal::Poll() {
    if (!started_) {
        return;
    }
    PollOutput();
    if (!process_) {
        return;
    }
    if (WaitForSingleObject(static_cast<HANDLE>(process_), 0) != WAIT_OBJECT_0) {
        return;
    }
    // Drain any output that was written just before the child exited.
    PollOutput();
    CloseHandle(static_cast<HANDLE>(process_));
    process_ = nullptr;
    CleanupSession(true);
    started_ = false;
}

void Terminal::WriteInput(const std::string& text) {
    if (!inputWrite_ || text.empty()) {
        return;
    }
    size_t offset = 0;
    while (offset < text.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(text.size() - offset, 4096));
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(inputWrite_), text.data() + offset, chunk, &written,
                       nullptr) ||
            written == 0) {
            break;
        }
        offset += written;
    }
}

void Terminal::UpdateLayout(const Rect& body) {
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    UpdateMetrics();
    int newCols = static_cast<int>(std::floor((body.w - 2.0f * paddingX_) / cellWidth_));
    int newRows = static_cast<int>(std::floor((body.h - 2.0f * paddingY_) / lineHeight_));
    newCols = std::clamp(newCols, 10, 400);
    newRows = std::clamp(newRows, 2, 200);
    if (newCols == cols_ && newRows == rows_ && static_cast<int>(screen_.size()) == rows_) {
        return;
    }
    ResizeGrid(newCols, newRows);
    if (pseudoConsole_) {
        const ConPtyApi api = LoadConPtyApi();
        if (api.resize) {
            api.resize(pseudoConsole_, COORD{static_cast<SHORT>(cols_),
                                             static_cast<SHORT>(rows_)});
        }
    }
}

void Terminal::ResizeGrid(int newCols, int newRows) {
    newCols = std::clamp(newCols, 2, 400);
    newRows = std::clamp(newRows, 1, 200);
    if (newCols == cols_ && newRows == rows_ && static_cast<int>(screen_.size()) == rows_) {
        return;
    }
    for (Line& line : history_) {
        line.resize(static_cast<size_t>(newCols), Cell{});
    }
    for (Line& line : screen_) {
        line.resize(static_cast<size_t>(newCols), Cell{});
    }
    if (screen_.empty()) {
        screen_.assign(static_cast<size_t>(newRows), MakeLine(newCols));
    } else if (static_cast<int>(screen_.size()) < newRows) {
        while (static_cast<int>(screen_.size()) < newRows) {
            screen_.push_back(MakeLine(newCols));
        }
    } else if (static_cast<int>(screen_.size()) > newRows) {
        const int diff = static_cast<int>(screen_.size()) - newRows;
        if (cursorRow_ >= diff) {
            for (int i = 0; i < diff; ++i) {
                Line removed = std::move(screen_.front());
                screen_.erase(screen_.begin());
                PushHistory(std::move(removed));
            }
            cursorRow_ -= diff;
        } else {
            screen_.resize(static_cast<size_t>(newRows));
        }
    }
    cols_ = newCols;
    rows_ = newRows;
    cursorRow_ = std::clamp(cursorRow_, 0, rows_ - 1);
    cursorCol_ = std::clamp(cursorCol_, 0, cols_ - 1);
    scrollTop_ = 0;
    scrollBottom_ = rows_ - 1;
    wrapPending_ = false;
    scrollOffset_ = std::clamp(scrollOffset_, 0, static_cast<int>(history_.size()));
    selecting_ = false;
    selectionActive_ = false;
}

void Terminal::PushHistory(Line&& line) {
    history_.push_back(std::move(line));
    while (history_.size() > kMaxHistoryLines) {
        history_.pop_front();
        if (selectionActive_) {
            selectionAnchor_.line -= 1;
            selectionEnd_.line -= 1;
            if (selectionEnd_.line < 0) {
                selectionActive_ = false;
            }
        }
    }
}

void Terminal::ScrollUpRegion(int top, int bottom, int count) {
    top = std::clamp(top, 0, rows_ - 1);
    bottom = std::clamp(bottom, top, rows_ - 1);
    count = std::clamp(count, 0, bottom - top + 1);
    const bool fullScreen = top == 0 && bottom == rows_ - 1;
    for (int i = 0; i < count; ++i) {
        Line removed = std::move(screen_[static_cast<size_t>(top)]);
        screen_.erase(screen_.begin() + top);
        screen_.insert(screen_.begin() + bottom, MakeLine(cols_));
        if (fullScreen) {
            PushHistory(std::move(removed));
        }
    }
}

void Terminal::ScrollDownRegion(int top, int bottom, int count) {
    top = std::clamp(top, 0, rows_ - 1);
    bottom = std::clamp(bottom, top, rows_ - 1);
    count = std::clamp(count, 0, bottom - top + 1);
    for (int i = 0; i < count; ++i) {
        screen_.erase(screen_.begin() + bottom);
        screen_.insert(screen_.begin() + top, MakeLine(cols_));
    }
}

void Terminal::LineFeed() {
    if (cursorRow_ == scrollBottom_) {
        ScrollUpRegion(scrollTop_, scrollBottom_, 1);
    } else if (cursorRow_ < rows_ - 1) {
        ++cursorRow_;
    }
    wrapPending_ = false;
}

void Terminal::ClearCellForOverwrite(int row, int col) {
    if (row < 0 || row >= rows_ || col < 0 || col >= cols_) {
        return;
    }
    Line& line = screen_[static_cast<size_t>(row)];
    Cell& cell = line[static_cast<size_t>(col)];
    if ((cell.flags & kContinuation) != 0 && col > 0) {
        Cell& lead = line[static_cast<size_t>(col - 1)];
        lead.cp = 0;
        lead.flags = 0;
    }
    if ((cell.flags & kWide) != 0 && col + 1 < cols_) {
        Cell& continuation = line[static_cast<size_t>(col + 1)];
        continuation.cp = 0;
        continuation.flags = 0;
    }
    cell.cp = 0;
    cell.flags = 0;
    cell.fg = kDefaultColor;
    cell.bg = bg_;
}

void Terminal::PutChar(uint32_t cp, int width) {
    if (width <= 0 || screen_.empty()) {
        return;
    }
    if (wrapPending_) {
        cursorCol_ = 0;
        LineFeed();
        wrapPending_ = false;
    }
    if (width == 2 && cursorCol_ >= cols_ - 1) {
        cursorCol_ = 0;
        LineFeed();
    }
    cursorRow_ = std::clamp(cursorRow_, 0, rows_ - 1);
    cursorCol_ = std::clamp(cursorCol_, 0, cols_ - 1);
    Line& line = screen_[static_cast<size_t>(cursorRow_)];
    ClearCellForOverwrite(cursorRow_, cursorCol_);
    Cell cell;
    cell.cp = cp;
    cell.fg = fg_;
    cell.bg = bg_;
    cell.flags = static_cast<uint8_t>(styleFlags_ & (kBold | kUnderline | kInverse));
    if (width == 2 && cursorCol_ + 1 < cols_) {
        ClearCellForOverwrite(cursorRow_, cursorCol_ + 1);
        cell.flags |= kWide;
        line[static_cast<size_t>(cursorCol_)] = cell;
        Cell continuation;
        continuation.cp = 0;
        continuation.fg = cell.fg;
        continuation.bg = cell.bg;
        continuation.flags = static_cast<uint8_t>((cell.flags & (kBold | kUnderline | kInverse)) |
                                                  kContinuation);
        line[static_cast<size_t>(cursorCol_ + 1)] = continuation;
    } else {
        line[static_cast<size_t>(cursorCol_)] = cell;
        width = 1;
    }
    cursorCol_ += width;
    if (cursorCol_ >= cols_) {
        cursorCol_ = cols_ - 1;
        wrapPending_ = true;
    }
}

void Terminal::Feed(std::string_view bytes) {
    if (bytes.empty()) {
        return;
    }
    pending_.append(bytes.data(), bytes.size());
    ParsePending();
}

void Terminal::FeedForPreview(const std::string& bytes) {
    Feed(bytes);
}

void Terminal::HandleOsc(const std::string& payload) {
    // OSC 7: "7;file://host/path" reports the shell's current directory. The
    // cmd prompt is configured to emit it on every prompt so tab titles follow
    // `cd` changes.
    if (payload.size() < 4 || payload[0] != '7' || payload[1] != ';') {
        return;
    }
    const std::string uri = payload.substr(2);
    const std::string prefix = "file://";
    if (uri.size() <= prefix.size() || uri.compare(0, prefix.size(), prefix) != 0) {
        return;
    }
    const std::string rest = uri.substr(prefix.size());
    const size_t slash = rest.find('/');
    if (slash == std::string::npos) {
        return;
    }
    const std::string rawPath = rest.substr(slash);
    std::string decoded;
    decoded.reserve(rawPath.size());
    for (size_t i = 0; i < rawPath.size(); ++i) {
        if (rawPath[i] == '%' && i + 2 < rawPath.size() &&
            std::isxdigit(static_cast<unsigned char>(rawPath[i + 1])) != 0 &&
            std::isxdigit(static_cast<unsigned char>(rawPath[i + 2])) != 0) {
            const auto hexValue = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return c - 'A' + 10;
            };
            decoded.push_back(static_cast<char>(
                (hexValue(rawPath[i + 1]) << 4) | hexValue(rawPath[i + 2])));
            i += 2;
        } else {
            decoded.push_back(rawPath[i]);
        }
    }
    if (decoded.size() >= 3 && decoded[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(decoded[1])) != 0 && decoded[2] == ':') {
        decoded.erase(decoded.begin());
    }
    for (char& ch : decoded) {
        if (ch == '/') {
            ch = '\\';
        }
    }
    if (decoded.empty()) {
        return;
    }
    std::filesystem::path newCwd = platform::PathFromUtf8(decoded);
    std::error_code ec;
    if (!newCwd.empty() && std::filesystem::is_directory(newCwd, ec)) {
        cwd_ = newCwd.lexically_normal();
    }
}

void Terminal::ParsePending() {
    size_t pos = 0;
    const size_t n = pending_.size();
    while (pos < n) {
        const unsigned char c = static_cast<unsigned char>(pending_[pos]);
        if (c == 0x1B) {
            if (pos + 1 >= n) {
                break;
            }
            const char next = pending_[pos + 1];
            if (next == '[') {
                size_t p = pos + 2;
                while (p < n && pending_[p] >= 0x20 && pending_[p] <= 0x3F) {
                    ++p;
                }
                if (p >= n) {
                    break;
                }
                const char finalChar = pending_[p];
                if (finalChar < 0x40 || finalChar > 0x7E) {
                    pos += 2;
                    continue;
                }
                std::string paramPart;
                std::string intermediates;
                for (size_t k = pos + 2; k < p; ++k) {
                    const unsigned char ch = static_cast<unsigned char>(pending_[k]);
                    if (ch >= 0x30) {
                        paramPart.push_back(static_cast<char>(ch));
                    } else {
                        intermediates.push_back(static_cast<char>(ch));
                    }
                }
                HandleCsi(paramPart, finalChar);
                pos = p + 1;
                continue;
            }
            if (next == ']' || next == 'P' || next == '^' || next == '_') {
                size_t p = pos + 2;
                bool found = false;
                size_t endPos = n;
                while (p < n) {
                    if (pending_[p] == 0x07) {
                        endPos = p + 1;
                        found = true;
                        break;
                    }
                    if (pending_[p] == 0x1B && p + 1 < n && pending_[p + 1] == '\\') {
                        endPos = p + 2;
                        found = true;
                        break;
                    }
                    ++p;
                }
                if (!found) {
                    break;
                }
                if (next == ']') {
                    HandleOsc(pending_.substr(pos + 2, p - (pos + 2)));
                }
                pos = endPos;
                continue;
            }
            if (next == '(' || next == ')' || next == '*' || next == '+' || next == '#' ||
                next == '%') {
                if (pos + 2 >= n) {
                    break;
                }
                pos += 3;
                continue;
            }
            switch (next) {
            case '7':
                savedRow_ = cursorRow_;
                savedCol_ = cursorCol_;
                break;
            case '8':
                cursorRow_ = std::clamp(savedRow_, 0, rows_ - 1);
                cursorCol_ = std::clamp(savedCol_, 0, cols_ - 1);
                wrapPending_ = false;
                break;
            case 'D':
                LineFeed();
                break;
            case 'E':
                cursorCol_ = 0;
                LineFeed();
                break;
            case 'M':
                if (cursorRow_ == scrollTop_) {
                    ScrollDownRegion(scrollTop_, scrollBottom_, 1);
                } else if (cursorRow_ > 0) {
                    --cursorRow_;
                }
                wrapPending_ = false;
                break;
            case 'c':
                ResetScreenState();
                break;
            default:
                break;
            }
            pos += 2;
            continue;
        }
        if (c == '\r') {
            cursorCol_ = 0;
            wrapPending_ = false;
            ++pos;
            continue;
        }
        if (c == '\n' || c == '\v' || c == '\f') {
            LineFeed();
            wrapPending_ = false;
            ++pos;
            continue;
        }
        if (c == '\b') {
            if (cursorCol_ > 0) {
                --cursorCol_;
            }
            wrapPending_ = false;
            ++pos;
            continue;
        }
        if (c == '\t') {
            cursorCol_ = std::min(cols_ - 1, ((cursorCol_ / 8) + 1) * 8);
            wrapPending_ = false;
            ++pos;
            continue;
        }
        if (c < 0x20 || c == 0x7F) {
            ++pos;
            continue;
        }
        int length = 1;
        uint32_t cp = 0;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0) {
            length = 2;
            cp = c & 0x1Fu;
        } else if ((c & 0xF0) == 0xE0) {
            length = 3;
            cp = c & 0x0Fu;
        } else if ((c & 0xF8) == 0xF0) {
            length = 4;
            cp = c & 0x07u;
        } else {
            ++pos;
            continue;
        }
        if (pos + static_cast<size_t>(length) > n) {
            break;
        }
        bool valid = true;
        for (int k = 1; k < length; ++k) {
            const unsigned char cc = static_cast<unsigned char>(pending_[pos + k]);
            if ((cc & 0xC0) != 0x80) {
                valid = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if (!valid) {
            ++pos;
            continue;
        }
        const int width = CodepointWidth(cp);
        if (width > 0) {
            PutChar(cp, width);
            lastPrintedCp_ = cp;
            lastPrintedWidth_ = width;
        }
        pos += static_cast<size_t>(length);
    }
    if (pos > 0) {
        pending_.erase(0, pos);
    }
}

void Terminal::ResetAttributes() {
    fg_ = kDefaultColor;
    bg_ = kDefaultColor;
    styleFlags_ = 0;
}

void Terminal::HandleSgr(const std::vector<int>& params) {
    if (params.empty()) {
        ResetAttributes();
        return;
    }
    for (size_t i = 0; i < params.size(); ++i) {
        const int value = params[i];
        switch (value) {
        case 0:
            ResetAttributes();
            break;
        case 1:
            styleFlags_ |= kBold;
            break;
        case 2:
            styleFlags_ |= kBold;
            break;
        case 4:
            styleFlags_ |= kUnderline;
            break;
        case 7:
            styleFlags_ |= kInverse;
            break;
        case 22:
            styleFlags_ &= static_cast<uint8_t>(~kBold);
            break;
        case 24:
            styleFlags_ &= static_cast<uint8_t>(~kUnderline);
            break;
        case 27:
            styleFlags_ &= static_cast<uint8_t>(~kInverse);
            break;
        case 30:
        case 31:
        case 32:
        case 33:
        case 34:
        case 35:
        case 36:
        case 37:
            fg_ = kPaletteFlag | static_cast<uint32_t>(value - 30);
            break;
        case 39:
            fg_ = kDefaultColor;
            break;
        case 40:
        case 41:
        case 42:
        case 43:
        case 44:
        case 45:
        case 46:
        case 47:
            bg_ = kPaletteFlag | static_cast<uint32_t>(value - 40);
            break;
        case 49:
            bg_ = kDefaultColor;
            break;
        case 90:
        case 91:
        case 92:
        case 93:
        case 94:
        case 95:
        case 96:
        case 97:
            fg_ = kPaletteFlag | static_cast<uint32_t>(8 + value - 90);
            break;
        case 100:
        case 101:
        case 102:
        case 103:
        case 104:
        case 105:
        case 106:
        case 107:
            bg_ = kPaletteFlag | static_cast<uint32_t>(8 + value - 100);
            break;
        case 38:
        case 48: {
            const bool foreground = value == 38;
            if (i + 1 < params.size() && params[i + 1] == 5 && i + 2 < params.size()) {
                const int index = std::clamp(params[i + 2], 0, 255);
                const uint32_t color =
                    index < 16 ? (kPaletteFlag | static_cast<uint32_t>(index))
                               : (kRgbFlag | XtermRgb(index));
                if (foreground) {
                    fg_ = color;
                } else {
                    bg_ = color;
                }
                i += 2;
            } else if (i + 1 < params.size() && params[i + 1] == 2 && i + 4 < params.size()) {
                const uint32_t r = static_cast<uint32_t>(std::clamp(params[i + 2], 0, 255));
                const uint32_t g = static_cast<uint32_t>(std::clamp(params[i + 3], 0, 255));
                const uint32_t b = static_cast<uint32_t>(std::clamp(params[i + 4], 0, 255));
                const uint32_t color = kRgbFlag | (r << 16) | (g << 8) | b;
                if (foreground) {
                    fg_ = color;
                } else {
                    bg_ = color;
                }
                i += 4;
            }
            break;
        }
        default:
            break;
        }
    }
}

void Terminal::HandleCsi(const std::string& params, char finalChar) {
    char prefix = 0;
    size_t start = 0;
    if (!params.empty() &&
        (params[0] == '?' || params[0] == '>' || params[0] == '<' || params[0] == '=' ||
         params[0] == '!')) {
        prefix = params[0];
        start = 1;
    }
    std::vector<int> nums;
    {
        const std::string body = params.substr(start);
        size_t i = 0;
        for (;;) {
            const size_t semi = body.find(';', i);
            std::string token =
                body.substr(i, semi == std::string::npos ? std::string::npos : semi - i);
            const size_t colon = token.find(':');
            if (colon != std::string::npos) {
                token = token.substr(0, colon);
            }
            int value = 0;
            bool any = false;
            for (char ch : token) {
                if (ch >= '0' && ch <= '9') {
                    value = value * 10 + (ch - '0');
                    any = true;
                }
            }
            nums.push_back(any ? value : 0);
            if (semi == std::string::npos) {
                break;
            }
            i = semi + 1;
        }
    }
    auto P = [&](size_t index, int fallback) {
        return index < nums.size() && nums[index] > 0 ? nums[index] : fallback;
    };
    auto Raw = [&](size_t index) {
        return index < nums.size() ? nums[index] : 0;
    };

    if (prefix == '?') {
        if (finalChar == 'h' || finalChar == 'l') {
            const bool enable = finalChar == 'h';
            for (int value : nums) {
                if (value == 25) {
                    cursorVisible_ = enable;
                }
            }
            return;
        }
        if (finalChar == 'J' || finalChar == 'K') {
            // Selective erase behaves like regular erase for our grid.
        } else {
            return;
        }
    } else if (prefix != 0) {
        return;
    }

    switch (finalChar) {
    case 'A': {
        const int count = P(0, 1);
        const int minimum = (cursorRow_ >= scrollTop_ && cursorRow_ <= scrollBottom_)
                                ? scrollTop_
                                : 0;
        cursorRow_ = std::max(minimum, cursorRow_ - count);
        wrapPending_ = false;
        break;
    }
    case 'B': {
        const int count = P(0, 1);
        const int maximum = (cursorRow_ >= scrollTop_ && cursorRow_ <= scrollBottom_)
                                ? scrollBottom_
                                : rows_ - 1;
        cursorRow_ = std::min(maximum, cursorRow_ + count);
        wrapPending_ = false;
        break;
    }
    case 'C':
        cursorCol_ = std::min(cols_ - 1, cursorCol_ + P(0, 1));
        wrapPending_ = false;
        break;
    case 'D':
        cursorCol_ = std::max(0, cursorCol_ - P(0, 1));
        wrapPending_ = false;
        break;
    case 'E':
        cursorRow_ = std::min(rows_ - 1, cursorRow_ + P(0, 1));
        cursorCol_ = 0;
        wrapPending_ = false;
        break;
    case 'F':
        cursorRow_ = std::max(0, cursorRow_ - P(0, 1));
        cursorCol_ = 0;
        wrapPending_ = false;
        break;
    case 'G':
        cursorCol_ = std::clamp(P(0, 1) - 1, 0, cols_ - 1);
        wrapPending_ = false;
        break;
    case 'd':
        cursorRow_ = std::clamp(P(0, 1) - 1, 0, rows_ - 1);
        wrapPending_ = false;
        break;
    case 'H':
    case 'f':
        cursorRow_ = std::clamp(P(0, 1) - 1, 0, rows_ - 1);
        cursorCol_ = std::clamp(P(1, 1) - 1, 0, cols_ - 1);
        wrapPending_ = false;
        break;
    case 'J': {
        const int mode = Raw(0);
        if (mode == 0) {
            for (int c = cursorCol_; c < cols_; ++c) {
                ClearCellForOverwrite(cursorRow_, c);
            }
            for (int r = cursorRow_ + 1; r < rows_; ++r) {
                screen_[static_cast<size_t>(r)] = MakeLine(cols_);
            }
        } else if (mode == 1) {
            for (int r = 0; r < cursorRow_; ++r) {
                screen_[static_cast<size_t>(r)] = MakeLine(cols_);
            }
            for (int c = 0; c <= cursorCol_ && c < cols_; ++c) {
                ClearCellForOverwrite(cursorRow_, c);
            }
        } else {
            for (int r = 0; r < rows_; ++r) {
                screen_[static_cast<size_t>(r)] = MakeLine(cols_);
            }
            if (mode == 3) {
                history_.clear();
                selectionActive_ = false;
            }
        }
        wrapPending_ = false;
        break;
    }
    case 'K': {
        const int mode = Raw(0);
        Line& line = screen_[static_cast<size_t>(std::clamp(cursorRow_, 0, rows_ - 1))];
        if (mode == 0) {
            for (int c = cursorCol_; c < cols_; ++c) {
                ClearCellForOverwrite(cursorRow_, c);
            }
        } else if (mode == 1) {
            for (int c = 0; c <= cursorCol_ && c < cols_; ++c) {
                ClearCellForOverwrite(cursorRow_, c);
            }
        } else {
            line = MakeLine(cols_);
        }
        wrapPending_ = false;
        break;
    }
    case 'L': {
        if (cursorRow_ < scrollTop_ || cursorRow_ > scrollBottom_) {
            break;
        }
        const int count = std::min(P(0, 1), scrollBottom_ - cursorRow_ + 1);
        for (int i = 0; i < count; ++i) {
            screen_.erase(screen_.begin() + scrollBottom_);
            screen_.insert(screen_.begin() + cursorRow_, MakeLine(cols_));
        }
        wrapPending_ = false;
        break;
    }
    case 'M': {
        if (cursorRow_ < scrollTop_ || cursorRow_ > scrollBottom_) {
            break;
        }
        const int count = std::min(P(0, 1), scrollBottom_ - cursorRow_ + 1);
        for (int i = 0; i < count; ++i) {
            screen_.erase(screen_.begin() + cursorRow_);
            screen_.insert(screen_.begin() + scrollBottom_, MakeLine(cols_));
        }
        wrapPending_ = false;
        break;
    }
    case 'P': {
        const int count = std::min(P(0, 1), cols_ - cursorCol_);
        Line& line = screen_[static_cast<size_t>(cursorRow_)];
        for (int i = 0; i < count; ++i) {
            line.erase(line.begin() + cursorCol_);
            line.push_back(BlankCell());
        }
        break;
    }
    case '@': {
        const int count = std::min(P(0, 1), cols_ - cursorCol_);
        Line& line = screen_[static_cast<size_t>(cursorRow_)];
        for (int i = 0; i < count; ++i) {
            line.insert(line.begin() + cursorCol_, BlankCell());
            line.pop_back();
        }
        break;
    }
    case 'X': {
        const int count = std::min(P(0, 1), cols_ - cursorCol_);
        for (int i = 0; i < count; ++i) {
            ClearCellForOverwrite(cursorRow_, cursorCol_ + i);
        }
        break;
    }
    case 'S':
        ScrollUpRegion(scrollTop_, scrollBottom_, P(0, 1));
        break;
    case 'T':
        ScrollDownRegion(scrollTop_, scrollBottom_, P(0, 1));
        break;
    case 'm':
        HandleSgr(nums);
        break;
    case 'r': {
        int top = P(0, 1) - 1;
        int bottom = P(1, rows_) - 1;
        top = std::clamp(top, 0, rows_ - 1);
        bottom = std::clamp(bottom, 0, rows_ - 1);
        if (top < bottom) {
            scrollTop_ = top;
            scrollBottom_ = bottom;
        } else {
            scrollTop_ = 0;
            scrollBottom_ = rows_ - 1;
        }
        cursorRow_ = 0;
        cursorCol_ = 0;
        wrapPending_ = false;
        break;
    }
    case 's':
        savedRow_ = cursorRow_;
        savedCol_ = cursorCol_;
        break;
    case 'u':
        cursorRow_ = std::clamp(savedRow_, 0, rows_ - 1);
        cursorCol_ = std::clamp(savedCol_, 0, cols_ - 1);
        wrapPending_ = false;
        break;
    case 'n':
        if (Raw(0) == 6) {
            WriteInput("\x1b[" + std::to_string(cursorRow_ + 1) + ";" +
                       std::to_string(cursorCol_ + 1) + "R");
        } else if (Raw(0) == 5) {
            WriteInput("\x1b[0n");
        }
        break;
    case 'c':
        WriteInput("\x1b[?1;2c");
        break;
    case 'b': {
        if (lastPrintedCp_ != 0) {
            const int count = P(0, 1);
            for (int i = 0; i < count; ++i) {
                PutChar(lastPrintedCp_, lastPrintedWidth_);
            }
        }
        break;
    }
    case 'I':
        cursorCol_ = std::min(cols_ - 1, cursorCol_ + P(0, 1) * 8);
        wrapPending_ = false;
        break;
    case 'Z':
        cursorCol_ = std::max(0, cursorCol_ - P(0, 1) * 8);
        wrapPending_ = false;
        break;
    case 'h':
    case 'l':
        // ANSI modes (wrap, cursor keys, ...) are ignored.
        break;
    default:
        break;
    }
}

Terminal::Line* Terminal::CombinedLine(int index) {
    if (index < 0) {
        return nullptr;
    }
    if (index < static_cast<int>(history_.size())) {
        return &history_[static_cast<size_t>(index)];
    }
    index -= static_cast<int>(history_.size());
    if (index < static_cast<int>(screen_.size())) {
        return &screen_[static_cast<size_t>(index)];
    }
    return nullptr;
}

const Terminal::Line* Terminal::CombinedLine(int index) const {
    if (index < 0) {
        return nullptr;
    }
    if (index < static_cast<int>(history_.size())) {
        return &history_[static_cast<size_t>(index)];
    }
    index -= static_cast<int>(history_.size());
    if (index < static_cast<int>(screen_.size())) {
        return &screen_[static_cast<size_t>(index)];
    }
    return nullptr;
}

std::string Terminal::ScreenText() const {
    const int total = static_cast<int>(history_.size()) + static_cast<int>(screen_.size());
    const int top = std::max(0, total - rows_ - scrollOffset_);
    std::string result;
    for (int row = 0; row < rows_; ++row) {
        const Line* line = CombinedLine(top + row);
        std::string text;
        if (line) {
            for (int col = 0; col < cols_ && col < static_cast<int>(line->size()); ++col) {
                const Cell& cell = (*line)[static_cast<size_t>(col)];
                if ((cell.flags & kContinuation) != 0) {
                    continue;
                }
                if (cell.cp == 0) {
                    text.push_back(' ');
                } else {
                    text += Utf8Encode(cell.cp);
                }
            }
        }
        while (!text.empty() && text.back() == ' ') {
            text.pop_back();
        }
        result += text;
        if (row + 1 < rows_) {
            result.push_back('\n');
        }
    }
    return result;
}

Terminal::Pos Terminal::PositionAt(float x, float y, const Rect& body) const {
    const float contentX = body.x + paddingX_;
    const float contentY = body.y + paddingY_;
    int visibleRow = static_cast<int>(std::floor((y - contentY) / std::max(1.0f, lineHeight_)));
    int col = static_cast<int>(std::floor((x - contentX) / std::max(1.0f, cellWidth_)));
    visibleRow = std::clamp(visibleRow, 0, rows_ - 1);
    col = std::clamp(col, 0, cols_ - 1);
    const int total = static_cast<int>(history_.size()) + static_cast<int>(screen_.size());
    const int top = static_cast<int>(history_.size()) - scrollOffset_;
    int line = top + visibleRow;
    line = std::clamp(line, 0, std::max(0, total - 1));
    return Pos{line, col};
}

bool Terminal::CellSelected(int line, int col) const {
    if (!selectionActive_) {
        return false;
    }
    Pos a = selectionAnchor_;
    Pos b = selectionEnd_;
    if (a.line > b.line || (a.line == b.line && a.col > b.col)) {
        std::swap(a, b);
    }
    if (line < a.line || line > b.line) {
        return false;
    }
    if (a.line == b.line) {
        return col >= a.col && col <= b.col;
    }
    if (line == a.line) {
        return col >= a.col;
    }
    if (line == b.line) {
        return col <= b.col;
    }
    return true;
}

std::string Terminal::SelectionText() const {
    if (!selectionActive_) {
        return {};
    }
    Pos a = selectionAnchor_;
    Pos b = selectionEnd_;
    if (a.line > b.line || (a.line == b.line && a.col > b.col)) {
        std::swap(a, b);
    }
    std::string result;
    for (int line = a.line; line <= b.line; ++line) {
        const Line* source = CombinedLine(line);
        if (!source) {
            continue;
        }
        const int startCol = line == a.line ? a.col : 0;
        const int endCol = line == b.line ? b.col : cols_ - 1;
        std::string row;
        for (int col = startCol; col <= endCol && col < cols_; ++col) {
            const Cell& cell = (*source)[static_cast<size_t>(col)];
            if ((cell.flags & kContinuation) != 0) {
                continue;
            }
            if (cell.cp == 0) {
                row.push_back(' ');
            } else {
                row += Utf8Encode(cell.cp);
            }
        }
        while (!row.empty() && row.back() == ' ') {
            row.pop_back();
        }
        result += row;
        if (line < b.line) {
            result += "\r\n";
        }
    }
    return result;
}

void Terminal::CopySelection() {
    const std::string text = SelectionText();
    if (!text.empty()) {
        (void)platform::SetClipboardUtf8(text);
    }
}

void Terminal::PasteClipboard() {
    std::string text = platform::GetClipboardUtf8();
    if (text.empty()) {
        return;
    }
    std::string normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            normalized.push_back('\r');
        } else if (text[i] == '\n') {
            normalized.push_back('\r');
        } else {
            normalized.push_back(text[i]);
        }
    }
    WriteInput(normalized);
    scrollOffset_ = 0;
}

void Terminal::ScrollByWheel(float scrollY) {
    int lines = static_cast<int>(std::lround(scrollY * 3.0f));
    if (lines == 0) {
        lines = scrollY > 0.0f ? 1 : -1;
    }
    scrollOffset_ = std::clamp(scrollOffset_ + lines, 0, static_cast<int>(history_.size()));
}

bool Terminal::Update(const UiInput& input, const Rect& body, bool focused) {
    UpdateLayout(body);
    Poll();
    lastTime_ = input.time;

    bool handled = false;
    const bool mouseInside = body.contains(input.mouseX, input.mouseY);
    if (mouseInside && std::fabs(input.scrollY) > 0.0001f) {
        ScrollByWheel(input.scrollY);
        handled = true;
    }
    if (!focused) {
        return handled;
    }

    if (input.mousePressed && mouseInside) {
        const Pos pos = PositionAt(input.mouseX, input.mouseY, body);
        if (input.shift && selectionActive_) {
            selectionEnd_ = pos;
        } else {
            selectionAnchor_ = pos;
            selectionEnd_ = pos;
            selectionActive_ = true;
        }
        selecting_ = true;
        handled = true;
    }
    if (selecting_) {
        if (input.mouseDown) {
            selectionEnd_ = PositionAt(input.mouseX, input.mouseY, body);
            handled = true;
        }
        if (input.mouseReleased) {
            selecting_ = false;
            handled = true;
        }
    }

    const bool hasKeyEvent = !input.keys.empty() || !input.chars.empty();
    if (!hasKeyEvent) {
        return handled;
    }

    bool sent = false;
    for (int key : input.keys) {
        if (IsModifierKey(key)) {
            continue;
        }
        if (input.ctrl && input.shift && !input.alt) {
            if (key == GLFW_KEY_C) {
                CopySelection();
                handled = true;
                continue;
            }
            if (key == GLFW_KEY_V) {
                PasteClipboard();
                handled = true;
                continue;
            }
            if (key == GLFW_KEY_A) {
                const int total = static_cast<int>(history_.size()) +
                                  static_cast<int>(screen_.size());
                selectionAnchor_ = Pos{0, 0};
                selectionEnd_ = Pos{std::max(0, total - 1), std::max(0, cols_ - 1)};
                selectionActive_ = total > 0;
                handled = true;
                continue;
            }
        }
        if (input.ctrl && !input.alt) {
            std::string sequence;
            if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
                sequence.push_back(static_cast<char>(key - GLFW_KEY_A + 1));
            } else if (key == GLFW_KEY_LEFT_BRACKET) {
                sequence.push_back(27);
            } else if (key == GLFW_KEY_BACKSLASH) {
                sequence.push_back(28);
            } else if (key == GLFW_KEY_RIGHT_BRACKET) {
                sequence.push_back(29);
            } else if (key == GLFW_KEY_SPACE) {
                sequence.push_back(0);
            }
            if (!sequence.empty()) {
                WriteInput(sequence);
                sent = true;
                handled = true;
            }
            continue;
        }
        if (input.alt) {
            continue;
        }
        if (!Running() && (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER)) {
            Start(cwd_);
            handled = true;
            continue;
        }
        const std::string sequence = KeySequence(key);
        if (!sequence.empty()) {
            WriteInput(sequence);
            sent = true;
            handled = true;
        }
    }
    if (!input.ctrl && !input.alt) {
        std::string text;
        for (uint32_t cp : input.chars) {
            if (cp >= 0x20 && cp != 0x7F) {
                text += Utf8Encode(cp);
            }
        }
        if (!text.empty()) {
            WriteInput(text);
            sent = true;
            handled = true;
        }
    }
    if (sent) {
        scrollOffset_ = 0;
    }
    return handled;
}

void Terminal::Draw(DrawList& drawList, const Rect& body, const Theme& theme,
                    bool focused) const {
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    // Terminal output is raw process data, never UI copy.
    RawTextScope rawText;
    const bool dark = theme.dark;
    const Color defaultBg = dark ? Hex(0x1E1E1E) : Hex(0xFFFFFF);
    const Color defaultFg = dark ? Hex(0xCCCCCC) : Hex(0x333333);
    drawList.AddRect(body, defaultBg);

    const float contentX = body.x + paddingX_;
    const float contentY = body.y + paddingY_;
    const float ascent = fonts_.Ascent(FontAtlas::kFaceMono, pixelSize_);
    const float descent = fonts_.Descent(FontAtlas::kFaceMono, pixelSize_);
    const float baselineOffset = (lineHeight_ - (ascent - descent)) * 0.5f + ascent;
    const int top = static_cast<int>(history_.size()) - scrollOffset_;

    drawList.SetScissor(body);
    for (int row = 0; row < rows_; ++row) {
        const float rowY = contentY + static_cast<float>(row) * lineHeight_;
        if (rowY >= body.bottom()) {
            break;
        }
        const int combined = top + row;
        const Line* line = CombinedLine(combined);
        if (!line) {
            continue;
        }
        // Background runs first, then glyphs, so the draw list only switches
        // primitive kind a handful of times per frame.
        int col = 0;
        while (col < cols_) {
            const Cell& cell = (*line)[static_cast<size_t>(col)];
            Color background = ResolveColor(cell.bg, defaultBg, dark);
            if ((cell.flags & kInverse) != 0) {
                background = ResolveColor(cell.fg, defaultFg, dark);
            }
            if (CellSelected(combined, col)) {
                background = theme.codeSelection;
            }
            const bool isDefault = background.r == defaultBg.r &&
                                   background.g == defaultBg.g &&
                                   background.b == defaultBg.b;
            if (isDefault) {
                ++col;
                continue;
            }
            int run = col + 1;
            while (run < cols_) {
                const Cell& nextCell = (*line)[static_cast<size_t>(run)];
                Color nextBackground = ResolveColor(nextCell.bg, defaultBg, dark);
                if ((nextCell.flags & kInverse) != 0) {
                    nextBackground = ResolveColor(nextCell.fg, defaultFg, dark);
                }
                if (CellSelected(combined, run)) {
                    nextBackground = theme.codeSelection;
                }
                if (nextBackground.r != background.r || nextBackground.g != background.g ||
                    nextBackground.b != background.b) {
                    break;
                }
                ++run;
            }
            drawList.AddRect({contentX + static_cast<float>(col) * cellWidth_, rowY,
                              static_cast<float>(run - col) * cellWidth_, lineHeight_},
                             background);
            col = run;
        }

        for (int c = 0; c < cols_; ++c) {
            const Cell& cell = (*line)[static_cast<size_t>(c)];
            if (cell.cp == 0 || (cell.flags & kContinuation) != 0) {
                continue;
            }
            Color foreground = ResolveColor(cell.fg, defaultFg, dark);
            Color background = ResolveColor(cell.bg, defaultBg, dark);
            if ((cell.flags & kInverse) != 0) {
                std::swap(foreground, background);
            }
            if (foreground.r == background.r && foreground.g == background.g &&
                foreground.b == background.b) {
                continue;
            }
            const float x = contentX + static_cast<float>(c) * cellWidth_;
            if (x >= body.right()) {
                break;
            }
            const int face =
                cell.cp < 0x80 ? FontAtlas::kFaceMono : FontAtlas::kFaceRegular;
            drawList.AddText(fonts_, x, rowY + baselineOffset, Utf8Encode(cell.cp), face,
                             pixelSize_, foreground);
            if ((cell.flags & kUnderline) != 0) {
                const float width = (cell.flags & kWide) != 0 ? cellWidth_ * 2.0f : cellWidth_;
                drawList.AddRect({x, rowY + baselineOffset + 1.0f * scale_, width,
                                  std::max(1.0f, scale_)},
                                 foreground);
            }
        }
    }

    if (!history_.empty()) {
        const float trackW = std::max(2.0f, std::round(4.0f * scale_));
        const float margin = std::round(4.0f * scale_);
        const float trackTop = body.y + margin;
        const float trackH = std::max(0.0f, body.h - margin * 2.0f);
        const int total = static_cast<int>(history_.size()) + rows_;
        const float thumbH =
            std::min(trackH, std::max(std::round(20.0f * scale_),
                                      trackH * static_cast<float>(rows_) /
                                          static_cast<float>(std::max(1, total))));
        const float maxScroll = static_cast<float>(history_.size());
        const float fraction =
            maxScroll > 0.0f ? 1.0f - static_cast<float>(scrollOffset_) / maxScroll : 1.0f;
        const float thumbY = trackTop + (trackH - thumbH) * std::clamp(fraction, 0.0f, 1.0f);
        drawList.AddRoundedRect({body.right() - margin - trackW, thumbY, trackW, thumbH},
                                trackW * 0.5f, WithAlpha(theme.scrollThumb, 200));
    }

    if (cursorVisible_ && process_ != nullptr) {
        const int visibleRow = cursorRow_ + scrollOffset_;
        if (visibleRow >= 0 && visibleRow < rows_) {
            const float x = contentX + static_cast<float>(cursorCol_) * cellWidth_;
            const float y = contentY + static_cast<float>(visibleRow) * lineHeight_;
            const bool caretOn = !focused || std::fmod(lastTime_, 1.0) < 0.65;
            if (caretOn) {
                const Color caret = focused ? theme.accent : WithAlpha(theme.textDim, 160);
                drawList.AddRect({x, y + 1.0f * scale_, std::max(1.5f * scale_, 1.0f),
                                  std::max(1.0f, lineHeight_ - 2.0f * scale_)},
                                 caret);
            }
        }
    }
    drawList.ResetScissor();
}

} // namespace intro
