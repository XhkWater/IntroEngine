#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/common.h"
#include "editor/code/code_completion.h"
#include "ui/text_edit.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;
class ShortcutManager;
enum class ShortcutAction : int;

enum class CodeLanguage {
    PlainText,
    Cpp,
    Python,
    Json,
    Markdown,
    JavaScript,
    CSharp,
    GLSL,
    CMake,
    Yaml,
    Batch,
    Html,
    Css,
    Sql,
    Ini,
};

CodeLanguage DetectCodeLanguage(const std::filesystem::path& path);
const char* CodeLanguageDisplayName(CodeLanguage language);

enum class CodeTokenKind {
    Text,
    Keyword,
    Type,
    String,
    Number,
    Comment,
    Function,
    Punctuation,
    Heading,
    Link,
    Tag,
    Attribute,
    Property,
};

struct CodeToken {
    size_t start = 0;
    size_t end = 0;
    CodeTokenKind kind = CodeTokenKind::Text;
};

// Tokenizes one source line. `blockComment` and `inFence` carry multi-line
// state between calls (C-style block comments and Markdown code fences).
std::vector<CodeToken> TokenizeCodeLine(std::string_view line, CodeLanguage language,
                                        bool& blockComment, bool& inFence);

// Vulkan-drawn code editor surface hosted inside an EditorWorkspace panel.
// It owns multiple open file tabs; the host panel owns the title row and the
// dock layout.
class CodeEditor {
public:
    explicit CodeEditor(FontAtlas& fonts);
    ~CodeEditor();

    CodeEditor(const CodeEditor&) = delete;
    CodeEditor& operator=(const CodeEditor&) = delete;

    void SetTheme(const Theme& theme) { theme_ = theme; }
    void SetScale(float scale);
    void SetProjectRoot(const std::filesystem::path& root) { projectRoot_ = root; }
    void SetShortcuts(const ShortcutManager* shortcuts) { shortcuts_ = shortcuts; }

    bool OpenFile(const std::filesystem::path& path, std::string* error = nullptr);
    bool OpenBufferForPreview(const std::string& name, const std::string& text,
                              CodeLanguage language = CodeLanguage::PlainText);
    bool SaveActive(std::string* error = nullptr);
    bool SaveTab(int index, std::string* error = nullptr);
    int SaveAll();
    // Called after a tab has been written successfully (Ctrl+S, SaveAll or
    // the workspace's save menu). The host uses this to hot-sync C++ scripts
    // after an actual save, never for unsaved editor text.
    std::function<void(const std::filesystem::path&)> onFileSaved;
    bool RequestCloseTab(int index, bool force = false);
    void ForceCloseTab(int index);
    void SetActiveTab(int index);

    // File-system notifications from the host. Tabs whose file is inside a
    // renamed / moved path follow it (title, language); tabs whose file was
    // deleted are closed. SyncMissingFiles also catches renames done outside
    // the app by matching the file identity recorded when the tab was opened.
    // Each returns the number of tabs that changed.
    int NotifyFilesRenamed(const std::filesystem::path& oldPath,
                           const std::filesystem::path& newPath);
    int NotifyFilesRemoved(const std::filesystem::path& path);
    int SyncMissingFiles(const std::filesystem::path& searchRoot);

    bool Update(const UiInput& input, const Rect& body, bool focused);
    void Draw(DrawList& drawList, const Rect& body);
    void NotifyFocusLost();
    void UpdateCursorAt(float x, float y);
    CursorType Cursor() const { return cursor_; }

    // Layout / geometry (used by the host for hit testing and by previews/tests).
    void Layout(const Rect& body);
    Rect BodyRect() const { return body_; }
    Rect TabBarRect() const { return tabBar_; }
    Rect TabRect(int index) const;
    Rect TabCloseRect(int index) const;
    Rect TextAreaRect() const { return textArea_; }
    Rect GutterRect() const { return gutter_; }
    Rect StatusBarRect() const { return statusBar_; }
    Rect FindBarRect() const { return findBar_; }
    Rect FindFieldRect() const { return findField_; }
    Rect ReplaceFieldRect() const { return replaceField_; }
    Rect FindNextRect() const { return findNext_; }
    Rect FindPrevRect() const { return findPrev_; }
    Rect FindCloseRect() const { return findClose_; }
    Rect ReplaceButtonRect() const { return replaceButton_; }
    Rect ReplaceAllRect() const { return replaceAll_; }
    Rect GoToFieldRect() const { return gotoField_; }
    Rect MatchCaseRect() const { return matchCaseRect_; }
    Rect WholeWordRect() const { return wholeWordRect_; }
    Rect RegexRect() const { return regexRect_; }

    // Introspection for previews / self-tests.
    int TabCount() const { return static_cast<int>(tabs_.size()); }
    int ActiveTab() const { return active_; }
    std::filesystem::path TabPath(int index) const;
    std::string TabTitle(int index) const;
    bool TabUnsupported(int index) const;
    std::string TabUnsupportedDetail(int index) const;
    bool TabDirty(int index) const;
    std::string TabText(int index) const;
    std::filesystem::path ActivePath() const { return TabPath(active_); }
    std::string ActiveText() const { return TabText(active_); }
    std::string ActiveTitle() const { return TabTitle(active_); }
    bool ActiveDirty() const { return TabDirty(active_); }
    CodeLanguage ActiveLanguage() const;
    int ActiveLine() const;
    int ActiveColumn() const;
    size_t ActiveCaret() const;
    size_t ActiveSelectionStart() const;
    size_t ActiveSelectionEnd() const;
    std::string ActiveSelectedText() const;
    float ScrollLine() const;
    int PendingDirtyCloseTab() const { return pendingDirtyClose_; }
    int TakePendingDirtyClose();

    bool FindOpen() const { return findOpen_; }
    bool ReplaceOpen() const { return findOpen_ && replaceVisible_; }
    bool GotoOpen() const { return gotoOpen_; }
    std::string FindQuery() const { return findInput_.text; }
    std::string ReplaceQuery() const { return replaceInput_.text; }
    std::string GotoQuery() const { return gotoInput_.text; }
    std::string GotoError() const { return gotoError_; }
    bool MatchCase() const { return matchCase_; }
    bool WholeWord() const { return wholeWord_; }
    bool UseRegex() const { return useRegex_; }
    int MatchCount();
    int CurrentMatchIndex();
    std::string Error() const { return error_; }

    // Preview / self-test drivers.
    void OpenFindForPreview(bool replace = false);
    void SetFindQueryForPreview(const std::string& query, bool matchCase, bool wholeWord,
                                bool regex, const std::string& replacement = {});
    void FindStepForPreview(bool forward = true);
    void ReplaceCurrentForPreview();
    int ReplaceAllForPreview();
    void RequestGotoForPreview();
    bool JumpToLineForPreview(int oneBasedLine);
    void ToggleCommentForPreview();
    void UndoForPreview();
    void RedoForPreview();

    // Code-completion popup (C++ and Intro Engine script API). Exposed for
    // previews and self-tests; the visible UI is driven by the normal input
    // path (typing, Ctrl+Space, Up/Down, Enter/Tab, Escape, mouse).
    void OpenCompletionForPreview();
    void SetCaretForPreview(std::size_t offset);
    bool CompletionOpen() const { return completion_.open; }
    int CompletionItemCount() const { return static_cast<int>(completion_.result.items.size()); }
    std::string CompletionLabelAt(int index) const;
    std::string CompletionDetailAt(int index) const;
    int CompletionSelectedIndex() const { return completion_.selected; }
    Rect CompletionPopupRect() const;

private:
    struct UndoState {
        std::string text;
        size_t caret = 0;
        size_t anchor = 0;
    };

    struct SearchMatch {
        size_t start = 0;
        size_t end = 0;
    };

    struct Tab {
        std::filesystem::path path;
        std::string displayName;
        std::string text;
        std::string savedText;
        size_t caret = 0;
        size_t anchor = 0;
        float scrollLine = 0.0f;
        float scrollX = 0.0f;
        CodeLanguage language = CodeLanguage::PlainText;
        std::vector<UndoState> undo;
        std::vector<UndoState> redo;
        std::vector<size_t> lineStarts;
        std::vector<std::vector<CodeToken>> tokens;
        bool tokensDirty = true;
        bool lineStartsDirty = true;
        bool dirty = false;
        // Binary / oversized files still get a tab, but show a placeholder
        // instead of editable text (and can never be saved back).
        bool unsupported = false;
        std::string unsupportedDetail;
        // Win32 file identity (volume serial + file index), used to follow a
        // file that was renamed outside the app.
        uint64_t fileVolume = 0;
        uint64_t fileIndex = 0;
        int desiredColumn = -1;
        double blinkStart = 0.0;
    };

    enum class FieldFocus {
        None,
        Find,
        Replace,
        Goto,
    };

    enum class DragMode {
        None,
        TextSelect,
        VerticalScroll,
        TabReorder,
    };

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;
    int CodePx() const { return Px(13.0f); }
    float LineHeightPx() const { return S(20.0f); }

    Tab* Active();
    const Tab* Active() const;
    Tab* TabAt(int index);
    const Tab* TabAt(int index) const;
    int TabIndexAt(float x, float y) const;
    int CloseIndexAt(float x, float y) const;

    void EnsureLineStarts(Tab& tab);
    void EnsureTokens(Tab& tab);
    void EnsureDerived();
    void EnsureMatches();
    void MarkChanged(Tab& tab, const UndoState& before);
    UndoState Capture(const Tab& tab) const;
    void RestoreState(Tab& tab, const UndoState& state);
    void PushUndo(Tab& tab);

    bool ReplaceRange(Tab& tab, size_t start, size_t end, const std::string& replacement,
                      size_t* newCaret = nullptr);
    bool InsertText(Tab& tab, const std::string& text);
    bool Backspace(Tab& tab);
    bool DeleteForward(Tab& tab);
    bool IndentSelection(Tab& tab, bool outdent);
    bool ToggleLineComment(Tab& tab);
    bool AutoPair(Tab& tab, uint32_t codepoint);
    void InsertNewline(Tab& tab);

    void MoveLeft(Tab& tab, bool extend, bool byWord);
    void MoveRight(Tab& tab, bool extend, bool byWord);
    void MoveVertical(Tab& tab, int deltaLines, bool extend);
    void MoveHome(Tab& tab, bool extend, bool documentStart);
    void MoveEnd(Tab& tab, bool extend, bool documentEnd);
    void ShiftLines(Tab& tab, int delta, bool copy);
    void GotoOffset(Tab& tab, size_t offset, bool extend = false);
    void SetCaretToTabLine(Tab& tab, int line, int column);

    void UpdateFindAndReplace(Tab& tab);
    void FindStep(bool forward);
    void ScrollActiveMatchIntoView();
    void JumpToMatch(int index, bool select = true);
    bool ReplaceCurrentMatch(bool advance);
    bool ReplaceAllMatches();
    bool JumpToLine(int oneBasedLine);
    std::string RegexReplacement(const std::string& matched, const std::string& replacement) const;
    bool ValidRegex(std::string* error = nullptr) const;

    void ScrollByLines(Tab& tab, float deltaLines);
    void EnsureCaretVisible();
    void EnsureColumnVisible();
    void ClampScroll();
    size_t OffsetFromMouse(const Tab& tab, float x, float y, int* outLine = nullptr,
                           int* outColumn = nullptr) const;
    size_t LineIndexForOffset(const Tab& tab, size_t offset, size_t* column = nullptr) const;
    size_t LineStart(const Tab& tab, int line) const;
    size_t LineEnd(const Tab& tab, int line) const;
    int LineCount(const Tab& tab) const;
    float LineY(const Tab& tab, int line) const;
    float XForOffset(const Tab& tab, size_t lineStart, size_t offset) const;
    size_t OffsetForX(const Tab& tab, int line, float localX) const;
    float MeasureContent(const Tab& tab, size_t start, size_t end) const;
    void DrawTextSegment(DrawList& drawList, float x, float baseline, const std::string& text,
                         size_t start, size_t end, Color color);
    bool AsciiAt(const std::string& text, size_t index) const;
    Color TokenColor(CodeTokenKind kind) const;
    void DrawTabBar(DrawList& drawList);
    void DrawEditorArea(DrawList& drawList);
    void DrawUnsupportedState(DrawList& drawList, const Tab& tab);
    void DrawFindBar(DrawList& drawList);
    void DrawStatusBar(DrawList& drawList);
    void DrawEmptyState(DrawList& drawList);
    void DrawField(DrawList& drawList, const Rect& rect, const TextEditState& field,
                   const std::string& placeholder, bool focused);
    bool HandleFindKey(const UiInput& input);
    bool HandleGotoKey(const UiInput& input);
    bool HandleEditorKeys(const UiInput& input);
    bool HandleTabShortcuts(const UiInput& input);
    bool MatchesCodeShortcut(const UiInput& input, ShortcutAction action,
                             bool allowExtraShift = false,
                             bool allowExtraCtrl = false) const;
    bool HandleMouse(const UiInput& input);
    void RefreshCompletion(bool explicitRequest);
    void CloseCompletion();
    void AcceptCompletion(int index = -1);
    bool HandleCompletionKey(const UiInput& input);
    void MoveCompletionSelection(int delta);
    bool CompletionCursorInCode() const;
    Rect ComputeCompletionPopupRect() const;
    int CompletionIndexAt(float x, float y) const;
    void DrawCompletionPopup(DrawList& drawList);
    void SelectWordAt(Tab& tab, size_t offset);
    void SelectLineAt(Tab& tab, size_t offset);
    void ShowFind(bool replace);
    void CloseOverlays();
    bool HandleFindBarMouse(const UiInput& input);
    void RefreshTabTitles();
    std::vector<std::string> ComputeTabTitles() const;

    FontAtlas& fonts_;
    Theme theme_ = MakeTheme(true);
    float scale_ = 1.0f;
    std::filesystem::path projectRoot_;
    const ShortcutManager* shortcuts_ = nullptr;
    std::vector<std::unique_ptr<Tab>> tabs_;
    int active_ = -1;

    Rect body_{};
    Rect tabBar_{};
    Rect editorArea_{};
    Rect gutter_{};
    Rect textArea_{};
    Rect statusBar_{};
    Rect findBar_{};
    Rect findField_{};
    Rect replaceField_{};
    Rect findNext_{};
    Rect findPrev_{};
    Rect findClose_{};
    Rect replaceButton_{};
    Rect replaceAll_{};
    Rect gotoField_{};
    Rect matchCaseRect_{};
    Rect wholeWordRect_{};
    Rect regexRect_{};
    Rect toggleReplaceRect_{};
    std::vector<Rect> tabRects_;
    std::vector<Rect> tabCloseRects_;
    std::vector<std::string> tabTitles_;
    int firstVisibleTab_ = 0;
    float verticalScrollbarRectX_ = 0.0f;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    double time_ = 0.0;
    CursorType cursor_ = CursorType::Arrow;
    bool focused_ = false;
    bool mouseSelecting_ = false;
    size_t mouseAnchor_ = 0;
    DragMode dragMode_ = DragMode::None;
    float dragStartScroll_ = 0.0f;
    float dragStartY_ = 0.0f;
    int dragTabIndex_ = -1;

    bool findOpen_ = false;
    bool replaceVisible_ = false;
    bool gotoOpen_ = false;
    FieldFocus fieldFocus_ = FieldFocus::None;
    TextEditState findInput_;
    TextEditState replaceInput_;
    TextEditState gotoInput_;
    std::string gotoError_;
    bool matchCase_ = false;
    bool wholeWord_ = false;
    bool useRegex_ = false;
    std::string findError_;
    std::vector<SearchMatch> matches_;
    bool matchesDirty_ = true;
    int currentMatch_ = -1;
    bool replaceAllArmed_ = false;
    std::string error_;
    int pendingDirtyClose_ = -1;
    double lastClickTime_ = -10000.0;
    size_t lastClickOffset_ = 0;
    int lastClickCount_ = 0;

    struct CompletionState {
        bool open = false;
        CompletionResult result;
        int selected = 0;
        int firstVisible = 0;
    } completion_;
};

} // namespace intro
