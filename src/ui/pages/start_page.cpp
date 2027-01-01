#include "ui/pages/start_page.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/platform.h"
#include "plugin/plugin_manager.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;
constexpr float kMenuOpenSeconds = 0.16f;
constexpr float kMenuCloseSeconds = 0.12f;
constexpr float kMenuHoverSeconds = 0.08f;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

const char* SectionTitle(Section section) {
    switch (section) {
    case Section::Projects:
        return Tr("项目");
    case Section::Account:
        return Tr("账户");
    case Section::Help:
        return Tr("帮助");
    case Section::Settings:
        return Tr("设置");
    }
    return Tr("项目");
}

bool IsBuiltinThemeSelection(const std::string& selection) {
    return selection == "system" || selection == "light" || selection == "dark";
}

} // namespace

StartPage::StartPage(ProjectStore& store, FontAtlas& fonts)
    : store_(store), fonts_(fonts) {
    navWidth_ = store_.NavWidth();
    search_.maxBytes = 256;
    name_.maxBytes = 512;
    path_.maxBytes = 1024;
    path_.text = platform::PathToUtf8(store_.DefaultParent());
    path_.SetCaret(path_.text.size());
    search_.SetCaret(0);
    name_.SetCaret(0);
    RebuildVisible();
}

void StartPage::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
}

void StartPage::SetTheme(const Theme& theme) { theme_ = theme; }

float StartPage::S(float value) const { return std::round(value * scale_); }

int StartPage::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float StartPage::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

float StartPage::TopBaseline(float top, int face, int pixelSize) const {
    return top + fonts_.Ascent(face, pixelSize);
}

bool StartPage::MainHover(const Rect& rect) const {
    return !dialogOpen_ && !gearMenuOpen_ && !rowMenuOpen_ && !deleteDialogOpen_ &&
           !languageMenuOpen_ && rect.contains(mouseX_, mouseY_);
}

bool StartPage::DialogHover(const Rect& rect) const {
    return dialogOpen_ && rect.contains(mouseX_, mouseY_);
}

float StartPage::MaxNavWidth() const {
    return std::min(420.0f, std::max(190.0f, (width_ / scale_) * 0.45f));
}

float StartPage::EffectiveNavWidth() const {
    return std::clamp(navWidth_, 190.0f, MaxNavWidth());
}

void StartPage::PreloadFonts() {
    std::set<int> sizes;
    const float dips[] = {12.0f, 13.0f, 14.0f, 15.0f, 16.0f, 17.0f,
                          20.0f, 27.0f, 31.0f};
    for (float dip : dips) {
        sizes.insert(Px(dip));
    }
    for (int size : sizes) {
        fonts_.PrebakeAscii(kFaceRegular, size);
        fonts_.PrebakeAscii(kFaceBold, size);
    }
}

void StartPage::RebuildVisible() {
    visible_.clear();
    const std::string query = search_.text;
    for (const Project& project : store_.Projects()) {
        const bool match = query.empty() ||
                           ContainsCaseInsensitive(project.name, query) ||
                           ContainsCaseInsensitive(platform::PathToUtf8(project.path), query);
        if (match) {
            visible_.push_back(&project);
        }
    }
    std::sort(visible_.begin(), visible_.end(), [&](const Project* a, const Project* b) {
        if (a->modified == b->modified) {
            return a->name < b->name;
        }
        return sortDescending_ ? a->modified > b->modified : a->modified < b->modified;
    });
}

void StartPage::SetSection(Section section) {
    section_ = section;
    gearMenuOpen_ = false;
    rowMenuOpen_ = false;
    rowMenuProjectId_.clear();
    languageMenuOpen_ = false;
    focus_ = Focus::None;
    scroll_ = 0.0f;
    settingsScroll_ = 0.0f;
    ClearPress();
}

void StartPage::SetThemeSelection(const std::string& selection) {
    themeSelection_ = selection.empty() ? "system" : selection;
}

void StartPage::SetLanguage(Language language) {
    language_ = language;
}

void StartPage::SetGearMenuOpen(bool open) {
    gearMenuOpen_ = open;
    if (open) {
        rowMenuOpen_ = false;
        rowMenuProjectId_.clear();
        focus_ = Focus::None;
    }
    ClearPress();
}

void StartPage::SetSearch(const std::string& text) {
    search_.text = text;
    search_.SetCaret(text.size());
    search_.scrollX = 0.0f;
    scroll_ = 0.0f;
    RebuildVisible();
}

void StartPage::ShowToast(const std::string& message) {
    toastText_ = message;
    toastUntil_ = time_ + 2.6;
}

void StartPage::OpenNewProjectDialog() {
    if (dialogOpen_) {
        return;
    }
    dialogOpen_ = true;
    gearMenuOpen_ = false;
    rowMenuOpen_ = false;
    rowMenuProjectId_.clear();
    deleteDialogOpen_ = false;
    deleteProjectId_.clear();
    deleteError_.clear();
    navDragging_ = false;
    focus_ = Focus::Name;
    ClearPress();
    dialogError_.clear();
    selectedTemplate_ = ProjectTemplate::Empty;
    name_.text.clear();
    name_.SetCaret(0);
    name_.scrollX = 0.0f;
    name_.blinkStart = time_;
    name_.mouseSelecting = false;
    path_.text = platform::PathToUtf8(store_.DefaultParent());
    path_.SetCaret(path_.text.size());
    path_.scrollX = 0.0f;
    path_.blinkStart = time_;
    path_.mouseSelecting = false;
    search_.mouseSelecting = false;
    ComputeLayout();
}

void StartPage::CloseNewProjectDialog() {
    dialogOpen_ = false;
    focus_ = Focus::None;
    dialogError_.clear();
    name_.mouseSelecting = false;
    path_.mouseSelecting = false;
    ClearPress();
}

void StartPage::BeginNavResize(const UiInput& input) {
    navDragging_ = true;
    navDragStartMouseX_ = input.mouseX;
    navDragStartWidth_ = EffectiveNavWidth();
    cursor_ = CursorType::ResizeHorizontal;
    ClearPress();
}

void StartPage::EndNavResize() {
    if (!navDragging_) {
        return;
    }
    navDragging_ = false;
    navWidth_ = std::clamp(navWidth_, 190.0f, MaxNavWidth());
    store_.SetNavWidth(navWidth_);
}

void StartPage::SetPress(ClickTarget target, int index, const std::string& projectId) {
    press_.target = target;
    press_.index = index;
    press_.projectId = projectId;
}

void StartPage::ClearPress() {
    press_.target = ClickTarget::None;
    press_.index = -1;
    press_.projectId.clear();
}

bool StartPage::IsPressed(ClickTarget target, int index, const std::string& projectId) const {
    if (press_.target != target) {
        return false;
    }
    if (index >= 0 && press_.index != index) {
        return false;
    }
    if (!projectId.empty() && press_.projectId != projectId) {
        return false;
    }
    return true;
}

const Project* StartPage::FindVisibleProject(const std::string& projectId) const {
    for (const Project* project : visible_) {
        if (project->id == projectId) {
            return project;
        }
    }
    return nullptr;
}

int StartPage::FindVisibleRowIndex(const std::string& projectId) const {
    for (size_t i = 0; i < visible_.size(); ++i) {
        if (visible_[i]->id == projectId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void StartPage::OpenProjectMenu(const std::string& projectId) {
    if (!FindVisibleProject(projectId)) {
        return;
    }
    rowMenuOpen_ = true;
    rowMenuProjectId_ = projectId;
    gearMenuOpen_ = false;
    dialogOpen_ = false;
    deleteDialogOpen_ = false;
    focus_ = Focus::None;
    ClearPress();
}

void StartPage::CloseProjectMenu() {
    rowMenuOpen_ = false;
    ClearPress();
}

void StartPage::OpenDeleteDialog(const std::string& projectId) {
    const Project* project = store_.FindById(projectId);
    if (!project) {
        return;
    }
    deleteDialogOpen_ = true;
    deleteProjectId_ = projectId;
    deleteError_.clear();
    rowMenuOpen_ = false;
    rowMenuProjectId_.clear();
    gearMenuOpen_ = false;
    focus_ = Focus::None;
    ClearPress();
}

void StartPage::CloseDeleteDialog() {
    deleteDialogOpen_ = false;
    deleteProjectId_.clear();
    deleteError_.clear();
    ClearPress();
}

void StartPage::ConfirmDeleteProject() {
    const Project* project = store_.FindById(deleteProjectId_);
    if (!project) {
        CloseDeleteDialog();
        return;
    }
    const std::string name = project->name;
    std::string error;
    if (!store_.DeleteFromDisk(deleteProjectId_, error)) {
        deleteError_ = error.empty() ? Tr("删除项目失败") : Tr(error.c_str());
        return;
    }
    CloseDeleteDialog();
    RebuildVisible();
    scroll_ = std::clamp(scroll_, 0.0f, layout_.maxScroll);
    ShowToast(Tr("已删除项目“") + name + Tr("”"));
}

void StartPage::OpenProjectMenuForPreview(const std::string& projectId) {
    OpenProjectMenu(projectId);
}

void StartPage::OpenDeleteDialogForPreview(const std::string& projectId) {
    OpenDeleteDialog(projectId);
}

void StartPage::ResetTransientUiForPreview() {
    CloseNewProjectDialog();
    CloseProjectMenu();
    rowMenuProjectId_.clear();
    CloseDeleteDialog();
    gearMenuOpen_ = false;
    languageMenuOpen_ = false;
    settingsScroll_ = 0.0f;
    gearMenuAnim_ = 0.0f;
    rowMenuAnim_ = 0.0f;
    gearItemHover_[0] = gearItemHover_[1] = 0.0f;
    rowItemHover_[0] = rowItemHover_[1] = rowItemHover_[2] = 0.0f;
    hasAnimTime_ = false;
    focus_ = Focus::None;
    ClearPress();
}

void StartPage::HandleNavResize(const UiInput& input) {
    const float delta = (input.mouseX - navDragStartMouseX_) / scale_;
    navWidth_ = std::clamp(navDragStartWidth_ + delta, 190.0f, MaxNavWidth());
    cursor_ = CursorType::ResizeHorizontal;
    if (!input.mouseDown) {
        EndNavResize();
    }
}

void StartPage::SetFocus(Focus focus) {
    if (focus_ == focus) {
        return;
    }
    focus_ = focus;
    if (focus == Focus::Search) {
        search_.blinkStart = time_;
    } else if (focus == Focus::Name) {
        name_.blinkStart = time_;
    } else if (focus == Focus::Path) {
        path_.blinkStart = time_;
    }
}

void StartPage::RefreshFieldScroll(TextField& field, const Rect& inner, int pixelSize,
                                   bool focused) {
    const float textWidth = fonts_.MeasurePrefix(field.text, field.text.size(), kFaceRegular,
                                                 pixelSize);
    const float caretX =
        fonts_.MeasurePrefix(field.text, field.caret, kFaceRegular, pixelSize);
    const float maxScroll = std::max(0.0f, textWidth - inner.w + 2.0f);
    if (focused) {
        if (caretX - field.scrollX > inner.w - 2.0f) {
            field.scrollX = caretX - inner.w + 2.0f;
        } else if (caretX - field.scrollX < 0.0f) {
            field.scrollX = caretX;
        }
    }
    field.scrollX = std::clamp(field.scrollX, 0.0f, maxScroll);
}

TextEditLimits StartPage::FieldLimits(const TextField& field) const {
    TextEditLimits limits;
    limits.maxBytes = field.maxBytes;
    limits.tabToSpace = true;
    return limits;
}

void StartPage::UpdateFieldMouseSelection(TextField& field, const UiInput& input,
                                          const Rect& inner, int pixelSize, bool focused) {
    if (!focused) {
        field.mouseSelecting = false;
        return;
    }
    if (field.mouseSelecting && input.mouseDown && !input.mousePressed) {
        field.caret = CaretFromMouse(field, input.mouseX, inner, pixelSize);
        field.blinkStart = time_;
        RefreshFieldScroll(field, inner, pixelSize, true);
    }
    if (!input.mouseDown) {
        field.mouseSelecting = false;
    }
}

void StartPage::InsertText(TextField& field, const std::string& rawText) {
    if (TextEditInsertText(field, rawText, FieldLimits(field))) {
        field.blinkStart = time_;
    }
}

bool StartPage::HandleTextFieldKeys(TextField& field, const UiInput& input) {
    const std::string beforeText = field.text;
    const size_t beforeCaret = field.caret;
    const size_t beforeAnchor = field.anchor;
    const bool changed = TextEditHandleKeys(field, input, FieldLimits(field));
    if (field.text != beforeText || field.caret != beforeCaret ||
        field.anchor != beforeAnchor) {
        field.blinkStart = time_;
    }
    return changed;
}

bool StartPage::HandleTextFieldChars(TextField& field, const UiInput& input) {
    const bool changed = TextEditHandleChars(field, input, FieldLimits(field));
    if (changed) {
        field.blinkStart = time_;
    }
    return changed;
}

size_t StartPage::CaretFromMouse(const TextField& field, float mouseX, const Rect& inner,
                                 int pixelSize) const {
    const float local = mouseX - inner.x + field.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    float previous = 0.0f;
    float bestDistance = std::fabs(local - previous);
    size_t best = 0;
    while (index < field.text.size()) {
        const size_t next = Utf8NextIndex(field.text, index);
        const float width = fonts_.MeasurePrefix(field.text, next, kFaceRegular, pixelSize);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        previous = width;
        index = next;
    }
    (void)previous;
    return best;
}

void StartPage::HandleSearchInput(const UiInput& input) {
    if (focus_ != Focus::Search) {
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        search_.text.clear();
        search_.SetCaret(0);
        search_.scrollX = 0.0f;
        search_.mouseSelecting = false;
        focus_ = Focus::None;
        scroll_ = 0.0f;
        RebuildVisible();
        return;
    }
    UpdateFieldMouseSelection(search_, input, layout_.searchInner, Px(14), true);
    bool changed = HandleTextFieldKeys(search_, input);
    changed = HandleTextFieldChars(search_, input) || changed;
    if (changed) {
        search_.scrollX = 0.0f;
        scroll_ = 0.0f;
        RebuildVisible();
    }
}

void StartPage::BrowseForFolder() {
    if (!onBrowseFolder) {
        return;
    }
    std::filesystem::path initial = platform::PathFromUtf8(TrimAscii(path_.text));
    if (initial.empty()) {
        initial = store_.DefaultParent();
    }
    onBrowseFolder(initial);
}

void StartPage::BrowseImportProject() {
    if (!onBrowseImportProject) {
        return;
    }
    std::filesystem::path initial = store_.DefaultParent().parent_path();
    if (initial.empty()) {
        initial = store_.DefaultParent();
    }
    onBrowseImportProject(initial);
}

void StartPage::SetProjectPath(const std::filesystem::path& path) {
    path_.text = platform::PathToUtf8(path);
    path_.SetCaret(path_.text.size());
    path_.scrollX = 0.0f;
    path_.blinkStart = time_;
    path_.mouseSelecting = false;
    focus_ = Focus::Path;
    dialogError_.clear();
}

void StartPage::TryCreateProject() {
    const std::string name = TrimAscii(name_.text);
    const std::string pathText = TrimAscii(path_.text);
    if (name.empty()) {
        dialogError_ = Tr("请输入项目名称");
        SetFocus(Focus::Name);
        return;
    }
    if (pathText.empty()) {
        dialogError_ = Tr("请选择项目路径");
        SetFocus(Focus::Path);
        return;
    }
    if (!onCreateProject) {
        dialogError_ = Tr("当前无法创建项目");
        return;
    }

    const std::filesystem::path parent = platform::PathFromUtf8(pathText);
    std::string error;
    if (!onCreateProject(name, parent, error)) {
        dialogError_ = error.empty() ? Tr("创建项目失败") : Tr(error.c_str());
        return;
    }
    store_.SetDefaultParent(parent);
    CloseNewProjectDialog();
}

void StartPage::HandleDialogInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseNewProjectDialog();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        TryCreateProject();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_TAB)) {
        if (focus_ == Focus::Name) {
            SetFocus(Focus::Path);
            path_.SetCaret(path_.text.size());
        } else {
            SetFocus(Focus::Name);
            name_.SetCaret(name_.text.size());
        }
        name_.mouseSelecting = false;
        path_.mouseSelecting = false;
        return;
    }

    TextField* field = nullptr;
    int pixelSize = Px(14);
    if (focus_ == Focus::Name) {
        field = &name_;
    } else if (focus_ == Focus::Path) {
        field = &path_;
        pixelSize = Px(13);
    }

    if (field) {
        const Rect inner =
            (field == &name_ ? layout_.nameField : layout_.pathField)
                .inset(S(12.0f), 0.0f, S(12.0f), 0.0f);
        UpdateFieldMouseSelection(*field, input, inner, pixelSize, true);
        bool changed = HandleTextFieldKeys(*field, input);
        changed = HandleTextFieldChars(*field, input) || changed;
        if (changed) {
            dialogError_.clear();
        }
    }

    // Text fields react on press (caret/focus), but every button and menu
    // action is committed only after the button is released.
    if (input.mousePressed) {
        ClearPress();
        name_.mouseSelecting = false;
        path_.mouseSelecting = false;
        if (layout_.dialogClose.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DialogClose);
        } else if (layout_.cancelButton.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DialogCancel);
        } else if (layout_.createButton.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DialogCreate);
        } else if (layout_.browseButton.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DialogBrowse);
        } else if (layout_.templateCard.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DialogTemplate);
            focus_ = Focus::None;
        } else if (layout_.nameField.contains(input.mouseX, input.mouseY)) {
            const bool extendSelection = input.shift && focus_ == Focus::Name;
            SetFocus(Focus::Name);
            const Rect inner = layout_.nameField.inset(S(12), 0.0f, S(12), 0.0f);
            const size_t caret = CaretFromMouse(name_, input.mouseX, inner, Px(14));
            if (extendSelection) {
                name_.caret = caret;
            } else {
                name_.SetCaret(caret);
            }
            name_.blinkStart = time_;
            name_.mouseSelecting = true;
            RefreshFieldScroll(name_, inner, Px(14), true);
        } else if (layout_.pathField.contains(input.mouseX, input.mouseY)) {
            const bool extendSelection = input.shift && focus_ == Focus::Path;
            SetFocus(Focus::Path);
            const Rect inner = layout_.pathField.inset(S(12), 0.0f, S(12), 0.0f);
            const size_t caret = CaretFromMouse(path_, input.mouseX, inner, Px(13));
            if (extendSelection) {
                path_.caret = caret;
            } else {
                path_.SetCaret(caret);
            }
            path_.blinkStart = time_;
            path_.mouseSelecting = true;
            RefreshFieldScroll(path_, inner, Px(13), true);
        }
    }

    if (input.mouseReleased) {
        name_.mouseSelecting = false;
        path_.mouseSelecting = false;
        if (IsPressed(ClickTarget::DialogClose) &&
            layout_.dialogClose.contains(input.mouseX, input.mouseY)) {
            CloseNewProjectDialog();
        } else if (IsPressed(ClickTarget::DialogCancel) &&
                   layout_.cancelButton.contains(input.mouseX, input.mouseY)) {
            CloseNewProjectDialog();
        } else if (IsPressed(ClickTarget::DialogCreate) &&
                   layout_.createButton.contains(input.mouseX, input.mouseY)) {
            TryCreateProject();
        } else if (IsPressed(ClickTarget::DialogBrowse) &&
                   layout_.browseButton.contains(input.mouseX, input.mouseY)) {
            BrowseForFolder();
        } else if (IsPressed(ClickTarget::DialogTemplate) &&
                   layout_.templateCard.contains(input.mouseX, input.mouseY)) {
            selectedTemplate_ = ProjectTemplate::Empty;
        }
        ClearPress();
    }
}

void StartPage::HandleGearMenuInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        gearMenuOpen_ = false;
        ClearPress();
        return;
    }
    if (input.mousePressed) {
        ClearPress();
        if (layout_.gearItems[0].contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::GearMenuItem, 0);
        } else if (layout_.gearItems[1].contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::GearMenuItem, 1);
        } else {
            SetPress(ClickTarget::PopupDismiss);
        }
    }

    if (!input.mouseReleased) {
        return;
    }
    if (IsPressed(ClickTarget::GearMenuItem, 0) &&
        layout_.gearItems[0].contains(input.mouseX, input.mouseY)) {
        RefreshProjects();
        gearMenuOpen_ = false;
    } else if (IsPressed(ClickTarget::GearMenuItem, 1) &&
               layout_.gearItems[1].contains(input.mouseX, input.mouseY)) {
        gearMenuOpen_ = false;
        if (onOpenStorage) {
            onOpenStorage();
        }
    } else if (IsPressed(ClickTarget::PopupDismiss)) {
        gearMenuOpen_ = false;
    }
    ClearPress();
}

void StartPage::HandleRowMenuInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseProjectMenu();
        return;
    }
    if (input.mousePressed) {
        ClearPress();
        if (layout_.rowMenuItems[0].contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::RowMenuItem, 0, rowMenuProjectId_);
        } else if (layout_.rowMenuItems[1].contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::RowMenuItem, 1, rowMenuProjectId_);
        } else if (layout_.rowMenuItems[2].contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::RowMenuItem, 2, rowMenuProjectId_);
        } else {
            SetPress(ClickTarget::PopupDismiss);
        }
    }

    if (!input.mouseReleased) {
        return;
    }
    const std::string projectId = rowMenuProjectId_;
    if (IsPressed(ClickTarget::RowMenuItem, 0, projectId) &&
        layout_.rowMenuItems[0].contains(input.mouseX, input.mouseY)) {
        const Project* project = store_.FindById(projectId);
        CloseProjectMenu();
        if (project && onRevealProject) {
            onRevealProject(*project);
        }
    } else if (IsPressed(ClickTarget::RowMenuItem, 1, projectId) &&
               layout_.rowMenuItems[1].contains(input.mouseX, input.mouseY)) {
        const Project* project = store_.FindById(projectId);
        const std::string name = project ? project->name : std::string();
        CloseProjectMenu();
        if (store_.RemoveFromList(projectId)) {
            RebuildVisible();
            scroll_ = std::clamp(scroll_, 0.0f, layout_.maxScroll);
            ShowToast(name.empty() ? Tr("已从列表中移除项目")
                                   : Tr("已从列表中移除“") + name + Tr("”"));
        }
    } else if (IsPressed(ClickTarget::RowMenuItem, 2, projectId) &&
               layout_.rowMenuItems[2].contains(input.mouseX, input.mouseY)) {
        OpenDeleteDialog(projectId);
    } else if (IsPressed(ClickTarget::PopupDismiss)) {
        CloseProjectMenu();
    }
    ClearPress();
}

void StartPage::HandleDeleteDialogInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseDeleteDialog();
        return;
    }
    if (input.mousePressed) {
        ClearPress();
        if (layout_.deleteCancel.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DeleteCancel);
        } else if (layout_.deleteConfirm.contains(input.mouseX, input.mouseY)) {
            SetPress(ClickTarget::DeleteConfirm);
        }
    }
    if (!input.mouseReleased) {
        return;
    }
    if (IsPressed(ClickTarget::DeleteCancel) &&
        layout_.deleteCancel.contains(input.mouseX, input.mouseY)) {
        CloseDeleteDialog();
    } else if (IsPressed(ClickTarget::DeleteConfirm) &&
               layout_.deleteConfirm.contains(input.mouseX, input.mouseY)) {
        ConfirmDeleteProject();
    }
    ClearPress();
}

void StartPage::RefreshProjects() {
    store_.Reload();
    RebuildVisible();
    scroll_ = 0.0f;
    ShowToast(Tr("项目列表已刷新"));
}

void StartPage::HandleMainMouse(const UiInput& input) {
    if (input.mousePressed) {
        ClearPress();
        search_.mouseSelecting = false;
        bool navPressed = false;
        for (int i = 0; i < 4; ++i) {
            if (MainHover(layout_.navItems[i])) {
                SetPress(ClickTarget::Nav, i);
                navPressed = true;
                break;
            }
        }

        if (!navPressed && languageMenuOpen_) {
            bool menuOption = false;
            for (int i = 0; i < 2; ++i) {
                if (layout_.settingsLanguageOptions[i].contains(input.mouseX, input.mouseY)) {
                    SetPress(ClickTarget::SettingsLanguageOption, i);
                    menuOption = true;
                    break;
                }
            }
            if (!menuOption) {
                languageMenuOpen_ = false;
            }
        } else if (!navPressed && section_ == Section::Projects) {
            if (MainHover(layout_.search)) {
                // Text input is the one intentional press-time exception.
                const bool extendSelection = input.shift && focus_ == Focus::Search;
                SetFocus(Focus::Search);
                const Rect inner = layout_.searchInner;
                const size_t caret = CaretFromMouse(search_, input.mouseX, inner, Px(14));
                if (extendSelection) {
                    search_.caret = caret;
                } else {
                    search_.SetCaret(caret);
                }
                search_.blinkStart = time_;
                search_.mouseSelecting = true;
                RefreshFieldScroll(search_, inner, Px(14), true);
            } else if (MainHover(layout_.newButton)) {
                SetPress(ClickTarget::NewProject);
            } else if (MainHover(layout_.importButton)) {
                SetPress(ClickTarget::ImportProject);
            } else if (MainHover(layout_.headerTime)) {
                SetPress(ClickTarget::HeaderTime);
            } else if (MainHover(layout_.headerGear)) {
                SetPress(ClickTarget::HeaderGear);
            } else if (layout_.listViewport.contains(input.mouseX, input.mouseY)) {
                for (size_t i = 0; i < layout_.rows.size() && i < visible_.size(); ++i) {
                    const RowLayout& row = layout_.rows[i];
                    const Project* project = visible_[i];
                    if (row.star.contains(input.mouseX, input.mouseY)) {
                        SetPress(ClickTarget::RowStar, -1, project->id);
                        break;
                    }
                    if (row.more.contains(input.mouseX, input.mouseY)) {
                        SetPress(ClickTarget::RowMore, -1, project->id);
                        break;
                    }
                    if (row.name.contains(input.mouseX, input.mouseY)) {
                        SetPress(ClickTarget::RowName, -1, project->id);
                        break;
                    }
                }
            }
        } else if (!navPressed && section_ == Section::Settings) {
            if (MainHover(layout_.settingsLanguageDropdown)) {
                SetPress(ClickTarget::SettingsLanguageDropdown);
            } else {
                for (int i = 0; i < 3; ++i) {
                    if (MainHover(layout_.settingsThemeOptions[i])) {
                        SetPress(ClickTarget::SettingsThemeOption, i);
                        break;
                    }
                }
                if (press_.target == ClickTarget::None &&
                    layout_.settingsPluginViewport.contains(input.mouseX, input.mouseY)) {
                    for (size_t i = 0; i < layout_.settingsPluginOptions.size(); ++i) {
                        const Rect& option = layout_.settingsPluginOptions[i];
                        if (option.contains(input.mouseX, input.mouseY)) {
                            SetPress(ClickTarget::SettingsPluginTheme, -1,
                                     layout_.settingsPluginIds[i]);
                            break;
                        }
                    }
                }
            }
        }

        if (focus_ == Focus::Search && !MainHover(layout_.search)) {
            SetFocus(Focus::None);
            search_.mouseSelecting = false;
        }
    }

    if (input.mouseReleased) {
        search_.mouseSelecting = false;
        if (IsPressed(ClickTarget::Nav, press_.index) &&
            press_.index >= 0 && press_.index < 4 &&
            layout_.navItems[press_.index].contains(input.mouseX, input.mouseY)) {
            SetSection(static_cast<Section>(press_.index));
        } else if (IsPressed(ClickTarget::SettingsLanguageDropdown) &&
                   layout_.settingsLanguageDropdown.contains(input.mouseX, input.mouseY)) {
            languageMenuOpen_ = !languageMenuOpen_;
        } else if (IsPressed(ClickTarget::SettingsLanguageOption) &&
                   press_.index >= 0 && press_.index < 2 &&
                   layout_.settingsLanguageOptions[press_.index].contains(input.mouseX,
                                                                         input.mouseY)) {
            const Language next =
                press_.index == 0 ? Language::English : Language::Chinese;
            languageMenuOpen_ = false;
            if (language_ != next) {
                language_ = next;
                if (onLanguageChanged) {
                    onLanguageChanged(next);
                }
            }
        } else if (IsPressed(ClickTarget::SettingsThemeOption) &&
                   press_.index >= 0 && press_.index < 3 &&
                   layout_.settingsThemeOptions[press_.index].contains(input.mouseX,
                                                                      input.mouseY)) {
            const ThemeMode modes[3] = {ThemeMode::System, ThemeMode::Light,
                                        ThemeMode::Dark};
            const std::string next = ThemeModeStorageName(modes[press_.index]);
            if (themeSelection_ != next) {
                themeSelection_ = next;
                if (onThemeSelectionChanged) {
                    onThemeSelectionChanged(next);
                }
            }
        } else if (IsPressed(ClickTarget::SettingsPluginTheme) &&
                   layout_.settingsPluginViewport.contains(input.mouseX, input.mouseY)) {
            const std::string next = press_.projectId;
            if (!next.empty() && themeSelection_ != next) {
                themeSelection_ = next;
                if (onThemeSelectionChanged) {
                    onThemeSelectionChanged(next);
                }
            }
        } else if (section_ == Section::Projects) {
            if (IsPressed(ClickTarget::NewProject) &&
                layout_.newButton.contains(input.mouseX, input.mouseY)) {
                OpenNewProjectDialog();
            } else if (IsPressed(ClickTarget::ImportProject) &&
                       layout_.importButton.contains(input.mouseX, input.mouseY)) {
                focus_ = Focus::None;
                BrowseImportProject();
            } else if (IsPressed(ClickTarget::HeaderTime) &&
                       layout_.headerTime.contains(input.mouseX, input.mouseY)) {
                sortDescending_ = !sortDescending_;
                scroll_ = 0.0f;
                RebuildVisible();
            } else if (IsPressed(ClickTarget::HeaderGear) &&
                       layout_.headerGear.contains(input.mouseX, input.mouseY)) {
                gearMenuOpen_ = true;
                focus_ = Focus::None;
            } else if (IsPressed(ClickTarget::RowStar) ||
                       IsPressed(ClickTarget::RowName) ||
                       IsPressed(ClickTarget::RowMore)) {
                const std::string projectId = press_.projectId;
                const Project* project = FindVisibleProject(projectId);
                const int rowIndex = FindVisibleRowIndex(projectId);
                if (project && rowIndex >= 0 &&
                    rowIndex < static_cast<int>(layout_.rows.size()) &&
                    layout_.listViewport.contains(input.mouseX, input.mouseY)) {
                    const RowLayout& row = layout_.rows[static_cast<size_t>(rowIndex)];
                    if (IsPressed(ClickTarget::RowStar) &&
                        row.star.contains(input.mouseX, input.mouseY)) {
                        store_.SetFavorite(projectId, !project->favorite);
                        RebuildVisible();
                        ComputeLayout();
                    } else if (IsPressed(ClickTarget::RowMore) &&
                               row.more.contains(input.mouseX, input.mouseY)) {
                        OpenProjectMenu(project->id);
                    } else if (IsPressed(ClickTarget::RowName) &&
                               row.name.contains(input.mouseX, input.mouseY)) {
                        if (onOpenProject) {
                            onOpenProject(*project);
                        }
                    }
                }
            }
        }
        ClearPress();
    }

    if (input.scrollY != 0.0f && !dialogOpen_ && !gearMenuOpen_ && !rowMenuOpen_ &&
        !deleteDialogOpen_ && !languageMenuOpen_) {
        if (section_ == Section::Projects &&
            layout_.listViewport.contains(mouseX_, mouseY_)) {
            scroll_ = std::clamp(scroll_ - input.scrollY * S(64.0f), 0.0f,
                                 layout_.maxScroll);
        } else if (section_ == Section::Settings &&
                   layout_.settingsPluginViewport.contains(mouseX_, mouseY_)) {
            settingsScroll_ = std::clamp(settingsScroll_ - input.scrollY * S(64.0f), 0.0f,
                                         layout_.settingsMaxScroll);
        }
    }
}

void StartPage::UpdateCursor() {
    cursor_ = CursorType::Arrow;
    if (navDragging_) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (deleteDialogOpen_) {
        if (layout_.deleteCancel.contains(mouseX_, mouseY_) ||
            layout_.deleteConfirm.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (dialogOpen_) {
        if (layout_.nameField.contains(mouseX_, mouseY_) ||
            layout_.pathField.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::IBeam;
        } else if (layout_.dialogClose.contains(mouseX_, mouseY_) ||
                   layout_.browseButton.contains(mouseX_, mouseY_) ||
                   layout_.cancelButton.contains(mouseX_, mouseY_) ||
                   layout_.createButton.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (rowMenuOpen_) {
        if (layout_.rowMenuItems[0].contains(mouseX_, mouseY_) ||
            layout_.rowMenuItems[1].contains(mouseX_, mouseY_) ||
            layout_.rowMenuItems[2].contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (gearMenuOpen_) {
        if (layout_.gearItems[0].contains(mouseX_, mouseY_) ||
            layout_.gearItems[1].contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (layout_.navResizeHandle.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (languageMenuOpen_) {
        if (layout_.settingsLanguageMenu.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (section_ == Section::Settings) {
        if (layout_.settingsLanguageDropdown.contains(mouseX_, mouseY_) ||
            layout_.settingsThemeOptions[0].contains(mouseX_, mouseY_) ||
            layout_.settingsThemeOptions[1].contains(mouseX_, mouseY_) ||
            layout_.settingsThemeOptions[2].contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (layout_.settingsPluginViewport.contains(mouseX_, mouseY_)) {
            for (const Rect& option : layout_.settingsPluginOptions) {
                if (option.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
        }
    }
    if (section_ == Section::Projects && layout_.search.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::IBeam;
        return;
    }
    for (const Rect& navItem : layout_.navItems) {
        if (navItem.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
    }
    if (section_ == Section::Projects &&
        (layout_.importButton.contains(mouseX_, mouseY_) ||
         layout_.newButton.contains(mouseX_, mouseY_) ||
         layout_.headerTime.contains(mouseX_, mouseY_) ||
         layout_.headerGear.contains(mouseX_, mouseY_))) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (section_ == Section::Projects && layout_.listViewport.contains(mouseX_, mouseY_)) {
        for (size_t i = 0; i < layout_.rows.size() && i < visible_.size(); ++i) {
            const RowLayout& row = layout_.rows[i];
            if (row.star.contains(mouseX_, mouseY_) ||
                row.more.contains(mouseX_, mouseY_) ||
                row.name.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
    }
}

CursorType StartPage::Update(const UiInput& input) {
    float dt = 0.0f;
    if (!hasAnimTime_) {
        dt = 0.25f;
        hasAnimTime_ = true;
    } else {
        dt = static_cast<float>(std::clamp(input.time - lastAnimTime_, 0.0, 0.25));
    }
    lastAnimTime_ = input.time;
    time_ = input.time;
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    mouseDown_ = input.mouseDown;

    RebuildVisible();
    ComputeLayout();
    AdvanceMenuAnimations(dt);

    if (navDragging_) {
        HandleNavResize(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    if (deleteDialogOpen_) {
        HandleDeleteDialogInput(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    if (dialogOpen_) {
        HandleDialogInput(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    if (rowMenuOpen_) {
        HandleRowMenuInput(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        if (input.mousePressed || input.mouseReleased ||
            ContainsKey(input, GLFW_KEY_ESCAPE)) {
            return cursor_;
        }
    }

    if (gearMenuOpen_) {
        HandleGearMenuInput(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        if (input.mousePressed || input.mouseReleased ||
            ContainsKey(input, GLFW_KEY_ESCAPE)) {
            return cursor_;
        }
    }

    if (input.mousePressed &&
        layout_.navResizeHandle.contains(input.mouseX, input.mouseY) && !dialogOpen_ &&
        !gearMenuOpen_) {
        BeginNavResize(input);
        RebuildVisible();
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    if (focus_ == Focus::Search) {
        HandleSearchInput(input);
    }
    if (languageMenuOpen_ && ContainsKey(input, GLFW_KEY_ESCAPE)) {
        languageMenuOpen_ = false;
        ClearPress();
    }

    HandleMainMouse(input);

    RebuildVisible();
    ComputeLayout();
    UpdateCursor();
    return cursor_;
}

void StartPage::AdvanceMenuAnimations(float dt) {
    gearMenuAnim_ = Approach(gearMenuAnim_, gearMenuOpen_ ? 1.0f : 0.0f, dt,
                             gearMenuOpen_ ? kMenuOpenSeconds : kMenuCloseSeconds);
    rowMenuAnim_ = Approach(rowMenuAnim_, rowMenuOpen_ ? 1.0f : 0.0f, dt,
                            rowMenuOpen_ ? kMenuOpenSeconds : kMenuCloseSeconds);
    for (int i = 0; i < 2; ++i) {
        const bool hovered = gearMenuOpen_ && layout_.gearItems[i].contains(mouseX_, mouseY_);
        gearItemHover_[i] =
            Approach(gearItemHover_[i], hovered ? 1.0f : 0.0f, dt, kMenuHoverSeconds);
    }
    const bool rowMenuValid = layout_.rowMenu.w > 0.0f && layout_.rowMenu.h > 0.0f;
    for (int i = 0; i < 3; ++i) {
        const bool hovered =
            rowMenuOpen_ && rowMenuValid && layout_.rowMenuItems[i].contains(mouseX_, mouseY_);
        rowItemHover_[i] =
            Approach(rowItemHover_[i], hovered ? 1.0f : 0.0f, dt, kMenuHoverSeconds);
    }
}

void StartPage::ComputeLayout() {
    Layout layout;
    layout.scale = scale_;
    layout.width = width_;
    layout.height = height_;

    const float navWidth = EffectiveNavWidth() * scale_;
    layout.nav = {0.0f, 0.0f, navWidth, height_};
    layout.navResizeHandle = {navWidth - S(4.0f), 0.0f, S(8.0f), height_};
    layout.intro = {S(26.0f), S(25.0f), std::max(0.0f, navWidth - S(52.0f)), S(40.0f)};

    const float navItemX = S(12.0f);
    const float navItemWidth = std::max(0.0f, navWidth - S(24.0f));
    const float navItemHeight = S(44.0f);
    const float navItemGap = S(6.0f);
    for (int i = 0; i < 3; ++i) {
        layout.navItems[i] = {navItemX, S(106.0f) + (navItemHeight + navItemGap) * i,
                              navItemWidth, navItemHeight};
    }
    layout.navItems[3] = {navItemX, height_ - S(18.0f) - navItemHeight, navItemWidth,
                          navItemHeight};

    layout.content = {navWidth, 0.0f, std::max(0.0f, width_ - navWidth), height_};
    const float margin = S(36.0f);
    layout.titleRow = {layout.content.x + margin, S(26.0f),
                       std::max(0.0f, layout.content.w - margin * 2.0f), S(48.0f)};

    const int titlePx = Px(31.0f);
    const float titleWidth =
        fonts_.Measure(SectionTitle(section_), kFaceBold, titlePx);
    layout.title = {layout.titleRow.x, layout.titleRow.y, titleWidth, layout.titleRow.h};

    const float buttonWidth = S(138.0f);
    const float importButtonWidth = S(116.0f);
    const float buttonHeight = S(40.0f);
    const float buttonGap = S(10.0f);
    layout.newButton = {layout.titleRow.right() - buttonWidth,
                        layout.titleRow.y + (layout.titleRow.h - buttonHeight) * 0.5f,
                        buttonWidth, buttonHeight};
    layout.importButton = {layout.newButton.x - buttonGap - importButtonWidth,
                           layout.titleRow.y + (layout.titleRow.h - buttonHeight) * 0.5f,
                           importButtonWidth, buttonHeight};

    const float gap = S(12.0f);
    float searchWidth = layout.titleRow.w - titleWidth - S(24.0f) - buttonWidth -
                        importButtonWidth - buttonGap - gap;
    searchWidth = std::clamp(searchWidth, S(150.0f), S(290.0f));
    const float searchHeight = S(38.0f);
    layout.search = {layout.importButton.x - gap - searchWidth,
                     layout.titleRow.y + (layout.titleRow.h - searchHeight) * 0.5f,
                     searchWidth, searchHeight};
    layout.searchInner = {layout.search.x + S(37.0f), layout.search.y,
                          std::max(0.0f, layout.search.w - S(49.0f)), layout.search.h};

    const float headerY = layout.titleRow.bottom() + S(22.0f);
    layout.header = {layout.content.x + margin, headerY,
                     std::max(0.0f, layout.content.w - margin * 2.0f), S(42.0f)};
    if (layout.header.bottom() > height_) {
        layout.header.h = std::max(0.0f, height_ - headerY);
    }

    const float gearSize = S(34.0f);
    const float gearX = layout.header.right() - S(10.0f) - gearSize;
    const float gearY = layout.header.y + (layout.header.h - gearSize) * 0.5f;
    layout.headerGear = {gearX, gearY, gearSize, gearSize};
    layout.headerStar = {layout.header.x + S(9.0f),
                         layout.header.y + (layout.header.h - S(34.0f)) * 0.5f, S(34.0f),
                         S(34.0f)};

    const float timeWidth = S(170.0f);
    const float timeX = gearX - S(18.0f) - timeWidth;
    layout.headerName = {layout.header.x + S(52.0f), layout.header.y,
                         std::max(0.0f, timeX - (layout.header.x + S(52.0f)) - S(12.0f)),
                         layout.header.h};
    layout.headerTime = {timeX, layout.header.y, timeWidth, layout.header.h};

    const int headerPx = Px(13.0f);
    const float timeLabelWidth = fonts_.Measure(Tr("修改时间"), kFaceRegular, headerPx);
    layout.headerTimeChevron = {timeX + timeLabelWidth + S(7.0f),
                                layout.header.y + (layout.header.h - S(14.0f)) * 0.5f,
                                S(14.0f), S(14.0f)};

    layout.listViewport = {layout.header.x, layout.header.bottom() + S(6.0f),
                           layout.header.w,
                           std::max(0.0f, height_ - S(22.0f) - (layout.header.bottom() + S(6.0f)))};
    layout.rowHeight = S(66.0f);
    layout.maxScroll = std::max(
        0.0f, static_cast<float>(visible_.size()) * layout.rowHeight - layout.listViewport.h);
    scroll_ = std::clamp(scroll_, 0.0f, layout.maxScroll);
    layout.rows.reserve(visible_.size());
    for (size_t i = 0; i < visible_.size(); ++i) {
        RowLayout row;
        row.row = {layout.header.x,
                   layout.listViewport.y - scroll_ + static_cast<float>(i) * layout.rowHeight,
                   layout.header.w, layout.rowHeight};
        row.star = {row.row.x + S(9.0f), row.row.y + (row.row.h - S(34.0f)) * 0.5f,
                    S(34.0f), S(34.0f)};
        row.name = {row.row.x + S(52.0f), row.row.y,
                    std::max(0.0f, timeX - (row.row.x + S(52.0f)) - S(16.0f)), row.row.h};
        row.time = {timeX, row.row.y, timeWidth, row.row.h};
        row.more = {gearX, row.row.y + (row.row.h - S(34.0f)) * 0.5f, gearSize, S(34.0f)};
        layout.rows.push_back(row);
    }

    // 帮助 / 设置 page content.
    const float sectionTop = layout.titleRow.bottom() + S(24.0f);
    const float sectionWidth = layout.content.w - margin * 2.0f;
    layout.helpCard = {layout.content.x + margin, sectionTop + S(4.0f), sectionWidth,
                       std::min(S(160.0f), std::max(0.0f, height_ - sectionTop - S(48.0f)))};
    layout.helpEmail = {layout.helpCard.x + S(28.0f), layout.helpCard.y + S(44.0f),
                        std::max(0.0f, layout.helpCard.w - S(56.0f)), S(28.0f)};
    layout.helpNote = {layout.helpCard.x + S(28.0f), layout.helpCard.y + S(92.0f),
                       std::max(0.0f, layout.helpCard.w - S(56.0f)), S(22.0f)};

    layout.settingsThemeHeading = {layout.content.x + margin, sectionTop, sectionWidth,
                                   S(22.0f)};
    const float themeGap = S(10.0f);
    const float themeWidth =
        std::min(S(180.0f), std::max(S(90.0f), (sectionWidth - themeGap * 2.0f) / 3.0f));
    const float themeY = layout.settingsThemeHeading.bottom() + S(12.0f);
    for (int i = 0; i < 3; ++i) {
        layout.settingsThemeOptions[i] = {
            layout.content.x + margin + static_cast<float>(i) * (themeWidth + themeGap),
            themeY, themeWidth, S(48.0f)};
    }

    layout.settingsLanguageHeading = {layout.content.x + margin,
                                      themeY + S(48.0f) + S(26.0f), sectionWidth, S(22.0f)};
    const float dropdownWidth = std::min(sectionWidth, S(240.0f));
    layout.settingsLanguageDropdown = {
        layout.content.x + margin, layout.settingsLanguageHeading.bottom() + S(10.0f),
        dropdownWidth, S(40.0f)};
    const float langMenuPad = S(4.0f);
    const float langOptionHeight = S(40.0f);
    const float langMenuHeight = langOptionHeight * 2.0f + langMenuPad * 2.0f;
    float langMenuY = layout.settingsLanguageDropdown.bottom() + S(4.0f);
    if (langMenuY + langMenuHeight > height_ - S(8.0f)) {
        langMenuY = std::max(S(8.0f), layout.settingsLanguageDropdown.y - S(4.0f) -
                                          langMenuHeight);
    }
    layout.settingsLanguageMenu = {layout.settingsLanguageDropdown.x, langMenuY,
                                   dropdownWidth, langMenuHeight};
    for (int i = 0; i < 2; ++i) {
        layout.settingsLanguageOptions[i] = {
            layout.settingsLanguageMenu.x + langMenuPad,
            layout.settingsLanguageMenu.y + langMenuPad +
                static_cast<float>(i) * langOptionHeight,
            std::max(0.0f, dropdownWidth - langMenuPad * 2.0f), langOptionHeight};
    }

    const float pluginHeadingY = layout.settingsLanguageDropdown.bottom() + S(28.0f);
    layout.settingsPluginHeading = {layout.content.x + margin, pluginHeadingY, sectionWidth,
                                    S(22.0f)};
    const float pluginTop = layout.settingsPluginHeading.bottom() + S(10.0f);
    layout.settingsPluginViewport = {
        layout.content.x + margin, pluginTop, sectionWidth,
        std::max(0.0f, height_ - S(22.0f) - pluginTop)};
    layout.settingsPluginOptions.clear();
    layout.settingsPluginIds.clear();
    const std::vector<PluginThemeInfo> pluginThemes = Plugins().Themes();
    const float pluginRowHeight = S(40.0f);
    const float pluginRowGap = S(8.0f);
    const float pluginContentHeight =
        pluginThemes.empty()
            ? 0.0f
            : static_cast<float>(pluginThemes.size()) * (pluginRowHeight + pluginRowGap) -
                  pluginRowGap;
    layout.settingsMaxScroll =
        std::max(0.0f, pluginContentHeight - layout.settingsPluginViewport.h);
    settingsScroll_ = std::clamp(settingsScroll_, 0.0f, layout.settingsMaxScroll);
    float pluginThemeY =
        layout.settingsPluginViewport.y - settingsScroll_;
    for (const PluginThemeInfo& info : pluginThemes) {
        layout.settingsPluginIds.push_back(info.id);
        layout.settingsPluginOptions.push_back(
            {layout.content.x + margin, pluginThemeY,
             std::min(sectionWidth, S(360.0f)), pluginRowHeight});
        pluginThemeY += pluginRowHeight + pluginRowGap;
    }

    layout.rowMenu = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!rowMenuProjectId_.empty()) {
        const int rowIndex = FindVisibleRowIndex(rowMenuProjectId_);
        if (rowIndex >= 0 && rowIndex < static_cast<int>(layout.rows.size())) {
            const Rect anchor = layout.rows[static_cast<size_t>(rowIndex)].more;
            const float rowMenuWidth = S(252.0f);
            const float rowMenuItemHeight = S(38.0f);
            const float rowMenuPadding = S(6.0f);
            float rowMenuX = anchor.right() - rowMenuWidth;
            rowMenuX = std::clamp(rowMenuX, S(8.0f),
                                  std::max(S(8.0f), width_ - rowMenuWidth - S(8.0f)));
            float rowMenuY = anchor.bottom() + S(6.0f);
            const float rowMenuHeight = rowMenuItemHeight * 3.0f + rowMenuPadding * 2.0f;
            if (rowMenuY + rowMenuHeight > height_ - S(8.0f)) {
                rowMenuY = anchor.y - S(6.0f) - rowMenuHeight;
            }
            rowMenuY = std::clamp(rowMenuY, S(8.0f),
                                  std::max(S(8.0f), height_ - rowMenuHeight - S(8.0f)));
            layout.rowMenu = {rowMenuX, rowMenuY, rowMenuWidth, rowMenuHeight};
            for (int i = 0; i < 3; ++i) {
                layout.rowMenuItems[i] = {rowMenuX + rowMenuPadding,
                                          rowMenuY + rowMenuPadding +
                                              rowMenuItemHeight * static_cast<float>(i),
                                          rowMenuWidth - rowMenuPadding * 2.0f,
                                          rowMenuItemHeight};
            }
        }
    }

    const float menuWidth = S(218.0f);
    const float menuItemHeight = S(38.0f);
    const float menuPadding = S(6.0f);
    float menuX = layout.headerGear.right() - menuWidth;
    menuX = std::clamp(menuX, S(8.0f), std::max(S(8.0f), width_ - menuWidth - S(8.0f)));
    const float menuY = layout.headerGear.bottom() + S(6.0f);
    layout.gearMenu = {menuX, menuY, menuWidth, menuItemHeight * 2.0f + menuPadding * 2.0f};
    layout.gearItems[0] = {menuX + menuPadding, menuY + menuPadding,
                           menuWidth - menuPadding * 2.0f, menuItemHeight};
    layout.gearItems[1] = {menuX + menuPadding, menuY + menuPadding + menuItemHeight,
                           menuWidth - menuPadding * 2.0f, menuItemHeight};

    const float dialogWidth = std::min(S(680.0f), width_ - S(64.0f));
    const float dialogHeight = std::min(S(400.0f), height_ - S(48.0f));
    layout.dialog = {(width_ - dialogWidth) * 0.5f, (height_ - dialogHeight) * 0.5f,
                     dialogWidth, dialogHeight};
    layout.dialogClose = {layout.dialog.right() - S(18.0f) - S(32.0f),
                          layout.dialog.y + S(16.0f), S(32.0f), S(32.0f)};
    // Left type picker, mirroring the 文件 → 添加 page sidebar.
    const float sidebarWidth = std::min(S(188.0f), dialogWidth * 0.36f);
    layout.dialogSidebar = {layout.dialog.x, layout.dialog.y, sidebarWidth,
                            layout.dialog.h};
    layout.dialogSidebarTitle = {layout.dialog.x + S(20.0f), layout.dialog.y + S(20.0f),
                                 std::max(0.0f, sidebarWidth - S(40.0f)), S(24.0f)};
    const float templateCardWidth = std::max(0.0f, sidebarWidth - S(36.0f));
    layout.templateCard = {layout.dialog.x + (sidebarWidth - templateCardWidth) * 0.5f,
                           layout.dialog.y + S(58.0f), templateCardWidth, S(112.0f)};

    // Right form area.
    const float dialogInnerX = layout.dialog.x + sidebarWidth + S(28.0f);
    const float dialogInnerRight = layout.dialog.right() - S(28.0f);
    layout.dialogTitle = {dialogInnerX, layout.dialog.y + S(24.0f),
                          std::max(0.0f, dialogInnerRight - dialogInnerX - S(44.0f)),
                          S(30.0f)};
    layout.nameLabel = {dialogInnerX, layout.dialog.y + S(76.0f),
                        dialogInnerRight - dialogInnerX, S(18.0f)};
    layout.nameField = {dialogInnerX, layout.dialog.y + S(98.0f),
                        dialogInnerRight - dialogInnerX, S(42.0f)};
    layout.pathLabel = {dialogInnerX, layout.dialog.y + S(156.0f),
                        dialogInnerRight - dialogInnerX, S(18.0f)};

    const float browseWidth = S(76.0f);
    const float pathFieldTop = layout.dialog.y + S(178.0f);
    layout.browseButton = {dialogInnerRight - browseWidth,
                           pathFieldTop + (S(42.0f) - S(38.0f)) * 0.5f, browseWidth, S(38.0f)};
    layout.pathField = {dialogInnerX, pathFieldTop,
                        std::max(S(120.0f), layout.browseButton.x - S(8.0f) - dialogInnerX),
                        S(42.0f)};
    layout.hint = {dialogInnerX, layout.dialog.y + S(230.0f),
                   dialogInnerRight - dialogInnerX, S(18.0f)};
    layout.error = {dialogInnerX, layout.dialog.y + S(252.0f),
                    dialogInnerRight - dialogInnerX, S(20.0f)};

    const float dialogButtonHeight = S(40.0f);
    const float dialogButtonY = layout.dialog.bottom() - S(24.0f) - dialogButtonHeight;
    const float createWidth = S(104.0f);
    const float cancelWidth = S(84.0f);
    layout.createButton = {dialogInnerRight - createWidth, dialogButtonY, createWidth,
                           dialogButtonHeight};
    layout.cancelButton = {layout.createButton.x - S(10.0f) - cancelWidth, dialogButtonY,
                           cancelWidth, dialogButtonHeight};

    const float deleteWidth = std::min(S(540.0f), width_ - S(64.0f));
    const float deleteHeight = std::min(S(252.0f), height_ - S(48.0f));
    layout.deleteDialog = {(width_ - deleteWidth) * 0.5f, (height_ - deleteHeight) * 0.5f,
                           deleteWidth, deleteHeight};
    const float deleteInnerX = layout.deleteDialog.x + S(28.0f);
    const float deleteInnerRight = layout.deleteDialog.right() - S(28.0f);
    layout.deleteTitle = {deleteInnerX, layout.deleteDialog.y + S(22.0f),
                          deleteInnerRight - deleteInnerX, S(30.0f)};
    layout.deleteMessage = {deleteInnerX, layout.deleteDialog.y + S(62.0f),
                            deleteInnerRight - deleteInnerX, S(20.0f)};
    layout.deleteMessage2 = {deleteInnerX, layout.deleteDialog.y + S(84.0f),
                             deleteInnerRight - deleteInnerX, S(20.0f)};
    layout.deletePath = {deleteInnerX, layout.deleteDialog.y + S(112.0f),
                         deleteInnerRight - deleteInnerX, S(18.0f)};
    layout.deleteError = {deleteInnerX, layout.deleteDialog.y + S(136.0f),
                          deleteInnerRight - deleteInnerX, S(20.0f)};
    const float deleteButtonY = layout.deleteDialog.bottom() - S(24.0f) - dialogButtonHeight;
    const float deleteButtonWidth = S(104.0f);
    const float deleteCancelWidth = S(84.0f);
    layout.deleteConfirm = {deleteInnerRight - deleteButtonWidth, deleteButtonY,
                            deleteButtonWidth, dialogButtonHeight};
    layout.deleteCancel = {layout.deleteConfirm.x - S(10.0f) - deleteCancelWidth,
                           deleteButtonY, deleteCancelWidth, dialogButtonHeight};

    layout_ = std::move(layout);
}

void StartPage::DrawNav(DrawList& drawList) {
    drawList.AddRect(layout_.nav, theme_.navBg);
    drawList.AddRect({layout_.nav.right() - S(1.0f), 0.0f, std::max(1.0f, S(1.0f)),
                      height_}, theme_.divider);

    const int introPx = Px(27.0f);
    const float introBaseline =
        TopBaseline(layout_.intro.y + S(1.0f), kFaceBold, introPx);
    drawList.AddText(fonts_, layout_.intro.x, introBaseline, "Intro", kFaceBold, introPx,
                     theme_.text);

    const char* labels[4] = {Tr("项目"), Tr("账户"), Tr("帮助"), Tr("设置")};
    for (int i = 0; i < 4; ++i) {
        const Rect& item = layout_.navItems[i];
        const bool selected = static_cast<int>(section_) == i;
        const bool hover = MainHover(item);
        const bool pressed = IsPressed(ClickTarget::Nav, i);
        Color background = selected ? theme_.navSelectedBg
                                    : (pressed ? Mix(theme_.navHover, theme_.accent, 0.16f)
                                               : (hover ? theme_.navHover
                                                        : Hex(0x000000, 0)));
        if (background.a != 0) {
            drawList.AddRoundedRect(item, S(9.0f), background);
        }

        if (i == 3) {
            drawList.AddRect({item.x + S(8.0f), item.y - S(11.0f),
                              std::max(0.0f, item.w - S(16.0f)), std::max(1.0f, S(1.0f))},
                             WithAlpha(theme_.divider, 190));
        }

        const Color iconColor =
            selected ? theme_.navSelectedIcon : (hover ? theme_.text : theme_.textDim);
        const Color textColor =
            selected ? theme_.navSelectedText : (hover ? theme_.text : theme_.textDim);
        const Rect iconBox{item.x + S(16.0f), item.y + (item.h - S(20.0f)) * 0.5f, S(20.0f),
                           S(20.0f)};
        switch (i) {
        case 0:
            icons::Folder(drawList, iconBox, iconColor);
            break;
        case 1:
            icons::Person(drawList, iconBox, iconColor);
            break;
        case 2:
            icons::Help(drawList, iconBox, iconColor);
            break;
        default:
            icons::Gear(drawList, iconBox, iconColor);
            break;
        }

        const int navPx = Px(15.0f);
        const float baseline = BaselineInRect(item, kFaceRegular, navPx);
        drawList.AddText(fonts_, item.x + S(48.0f), baseline, labels[i], kFaceRegular, navPx,
                         textColor);
    }

    const bool resizing = navDragging_ || layout_.navResizeHandle.contains(mouseX_, mouseY_);
    if (resizing) {
        drawList.AddRect({layout_.nav.right() - S(2.0f), S(8.0f),
                          std::max(1.0f, S(2.0f)), height_ - S(16.0f)},
                         WithAlpha(theme_.accent, navDragging_ ? 220 : 130));
    }
}

void StartPage::DrawProjectsPage(DrawList& drawList) {
    const int titlePx = Px(31.0f);
    drawList.AddText(fonts_, layout_.titleRow.x,
                     BaselineInRect(layout_.titleRow, kFaceBold, titlePx), Tr("项目"),
                     kFaceBold, titlePx, theme_.text);

    const bool searchFocused = focus_ == Focus::Search;
    drawList.AddRoundedRect(layout_.search, S(9.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.search, S(9.0f),
                                   searchFocused ? std::max(1.5f, S(1.6f))
                                                 : std::max(1.0f, S(1.0f)),
                                   searchFocused ? theme_.fieldBorderFocus : theme_.fieldBorder);
    icons::Search(drawList,
                  {layout_.search.x + S(12.0f),
                   layout_.search.y + (layout_.search.h - S(16.0f)) * 0.5f, S(16.0f),
                   S(16.0f)},
                  theme_.textDim);
    DrawFieldContents(drawList, layout_.searchInner, search_, Tr("搜索项目"), searchFocused,
                      Px(14.0f), theme_.text, theme_.textFaint);

    DrawSecondaryButton(drawList, layout_.importButton, Tr("导入项目"),
                        MainHover(layout_.importButton),
                        IsPressed(ClickTarget::ImportProject));
    DrawPrimaryButton(drawList, layout_.newButton, Tr("新建项目"),
                      MainHover(layout_.newButton), IsPressed(ClickTarget::NewProject), true);

    DrawProjectHeader(drawList);
    DrawProjectRows(drawList);
}

void StartPage::DrawProjectHeader(DrawList& drawList) {
    drawList.AddRoundedRect(layout_.header, S(10.0f), theme_.headerBg);
    icons::Star(drawList, layout_.headerStar.center(), S(8.5f), false, theme_.headerText);

    const int headerPx = Px(13.0f);
    const float baseline = BaselineInRect(layout_.header, kFaceRegular, headerPx);
    drawList.AddText(fonts_, layout_.headerName.x, baseline, Tr("名称"), kFaceRegular, headerPx,
                     theme_.headerText);

    const bool timeActive =
        MainHover(layout_.headerTime) || IsPressed(ClickTarget::HeaderTime);
    const Color timeColor = timeActive ? theme_.text : theme_.headerText;
    drawList.AddText(fonts_, layout_.headerTime.x, baseline, Tr("修改时间"), kFaceRegular, headerPx,
                     timeColor);
    icons::Chevron(drawList, layout_.headerTimeChevron, sortDescending_, timeColor);

    // The gear sits directly on the header background; no chip or outline.
    const bool gearActive =
        MainHover(layout_.headerGear) || IsPressed(ClickTarget::HeaderGear);
    const float gearInset = S(8.0f);
    icons::Gear(drawList, layout_.headerGear.inset(gearInset),
                gearActive ? theme_.text : theme_.headerText);
}

void StartPage::DrawProjectRows(DrawList& drawList) {
    if (visible_.empty()) {
        DrawEmptyState(drawList, layout_.listViewport.y, layout_.listViewport.bottom());
        return;
    }

    drawList.SetScissor(layout_.listViewport);
    const int namePx = Px(15.0f);
    const int pathPx = Px(12.0f);
    const int timePx = Px(13.0f);

    for (size_t i = 0; i < layout_.rows.size() && i < visible_.size(); ++i) {
        const RowLayout& row = layout_.rows[i];
        if (row.row.bottom() < layout_.listViewport.y ||
            row.row.y > layout_.listViewport.bottom()) {
            continue;
        }
        const Project& project = *visible_[i];
        const bool hover = layout_.listViewport.contains(mouseX_, mouseY_) &&
                           MainHover(row.row);

        if (hover) {
            drawList.AddRoundedRect(row.row.inset(S(3.0f), S(2.0f), S(3.0f), S(2.0f)),
                                    S(8.0f), theme_.rowHover);
        }

        const bool starHover = layout_.listViewport.contains(mouseX_, mouseY_) &&
                               MainHover(row.star);
        Color starColor = project.favorite ? theme_.starActive : theme_.starIdle;
        if (!project.favorite && starHover) {
            starColor = Mix(theme_.starIdle, theme_.text, 0.55f);
        }
        icons::Star(drawList, row.star.center(), S(8.5f), project.favorite, starColor);

        const float nameBaseline = row.row.y + S(28.0f);
        drawList.AddTextEllipsized(fonts_, row.name.x, nameBaseline, project.name,
                                   kFaceRegular, namePx, theme_.text, row.name.w);

        const std::string pathText = platform::PathToUtf8(project.path);
        drawList.AddTextEllipsized(fonts_, row.name.x, row.row.y + S(47.0f), pathText,
                                   kFaceRegular, pathPx, theme_.textDim, row.name.w);

        const std::string modified = platform::FormatLocalTime(project.modified);
        drawList.AddText(fonts_, row.time.x,
                         BaselineInRect(row.time, kFaceRegular, timePx), modified,
                         kFaceRegular, timePx, theme_.textDim);

        const bool moreHover = layout_.listViewport.contains(mouseX_, mouseY_) &&
                               MainHover(row.more);
        const bool morePressed =
            IsPressed(ClickTarget::RowMore, -1, project.id);
        const bool moreMenuOpen = rowMenuOpen_ && rowMenuProjectId_ == project.id;
        if (moreHover || morePressed || moreMenuOpen) {
            drawList.AddRoundedRect(row.more.inset(S(2.0f)), S(8.0f),
                                    morePressed ? theme_.menuHover : theme_.rowHover);
        }
        icons::More(drawList, row.more.inset(S(7.0f)),
                    moreHover || morePressed || moreMenuOpen ? theme_.text : theme_.textDim);

        if (!hover) {
            drawList.AddRect({row.row.x + S(16.0f), row.row.bottom() - S(1.0f),
                              std::max(0.0f, row.row.w - S(32.0f)), std::max(1.0f, S(1.0f))},
                             theme_.rowSeparator);
        }
    }
    drawList.ResetScissor();

    if (layout_.maxScroll > 0.0f) {
        const float trackX = layout_.header.right() - S(6.0f);
        const float trackY = layout_.listViewport.y + S(4.0f);
        const float trackHeight = std::max(0.0f, layout_.listViewport.h - S(8.0f));
        drawList.AddRoundedRect({trackX, trackY, S(4.0f), trackHeight}, S(2.0f),
                                WithAlpha(theme_.textFaint, 35));
        const float contentHeight =
            static_cast<float>(visible_.size()) * layout_.rowHeight;
        const float thumbHeight =
            std::max(S(28.0f), trackHeight * (layout_.listViewport.h / contentHeight));
        const float ratio = layout_.maxScroll > 0.0f ? scroll_ / layout_.maxScroll : 0.0f;
        const float thumbY = trackY + (trackHeight - thumbHeight) * ratio;
        drawList.AddRoundedRect({trackX, thumbY, S(4.0f), thumbHeight}, S(2.0f),
                                theme_.scrollThumb);
    }
}

void StartPage::DrawEmptyState(DrawList& drawList, float top, float bottom) {
    const float centerY = (top + bottom) * 0.5f;
    const bool searching = !search_.text.empty();
    const std::string title = searching ? Tr("未找到匹配的项目") : Tr("还没有项目");
    const std::string body = searching ? Tr("尝试使用其他关键词搜索")
                                       : Tr("点击右上角的“新建项目”或“导入项目”开始创作");
    const int titlePx = Px(17.0f);
    const int bodyPx = Px(13.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float bodyWidth = fonts_.Measure(body, kFaceRegular, bodyPx);
    const float iconSize = S(38.0f);
    const float centerX = layout_.header.x + layout_.header.w * 0.5f;

    drawList.AddCircle({centerX, centerY - S(48.0f)}, S(28.0f),
                       WithAlpha(theme_.fieldBorder, 100));
    if (searching) {
        icons::Search(drawList,
                      {centerX - iconSize * 0.5f, centerY - S(48.0f) - iconSize * 0.5f,
                       iconSize, iconSize},
                      theme_.textDim);
    } else {
        icons::Folder(drawList,
                      {centerX - iconSize * 0.5f, centerY - S(48.0f) - iconSize * 0.5f,
                       iconSize, iconSize},
                      theme_.textDim);
    }

    drawList.AddText(fonts_, centerX - titleWidth * 0.5f,
                     TopBaseline(centerY - S(4.0f), kFaceBold, titlePx), title, kFaceBold,
                     titlePx, theme_.text);
    drawList.AddText(fonts_, centerX - bodyWidth * 0.5f,
                     TopBaseline(centerY + S(24.0f), kFaceRegular, bodyPx), body,
                     kFaceRegular, bodyPx, theme_.textDim);
}

void StartPage::DrawPlaceholderPage(DrawList& drawList) {
    const int titlePx = Px(31.0f);
    drawList.AddText(fonts_, layout_.titleRow.x,
                     BaselineInRect(layout_.titleRow, kFaceBold, titlePx),
                     SectionTitle(section_), kFaceBold, titlePx, theme_.text);

    const float top = layout_.titleRow.bottom();
    const float centerY = (top + height_) * 0.5f;
    const float centerX = layout_.content.x + layout_.content.w * 0.5f;
    Rect iconBox{centerX - S(27.0f), centerY - S(78.0f), S(54.0f), S(54.0f)};
    switch (section_) {
    case Section::Account:
        icons::Person(drawList, iconBox, theme_.textFaint);
        break;
    case Section::Help:
        icons::Help(drawList, iconBox, theme_.textFaint);
        break;
    default:
        icons::Gear(drawList, iconBox, theme_.textFaint);
        break;
    }

    const int emptyPx = Px(18.0f);
    const int subPx = Px(13.0f);
    const std::string title = Tr("暂无内容");
    const std::string subtitle = Tr("该页面正在建设中");
    const float titleWidth = fonts_.Measure(title, kFaceBold, emptyPx);
    const float subWidth = fonts_.Measure(subtitle, kFaceRegular, subPx);
    drawList.AddText(fonts_, centerX - titleWidth * 0.5f,
                     TopBaseline(centerY + S(4.0f), kFaceBold, emptyPx), title, kFaceBold,
                     emptyPx, theme_.textDim);
    drawList.AddText(fonts_, centerX - subWidth * 0.5f,
                     TopBaseline(centerY + S(34.0f), kFaceRegular, subPx), subtitle,
                     kFaceRegular, subPx, theme_.textFaint);
}

void StartPage::DrawHelpPage(DrawList& drawList) {
    const int titlePx = Px(31.0f);
    drawList.AddText(fonts_, layout_.titleRow.x,
                     BaselineInRect(layout_.titleRow, kFaceBold, titlePx),
                     SectionTitle(section_), kFaceBold, titlePx, theme_.text);

    const Rect& card = layout_.helpCard;
    if (card.w <= 1.0f || card.h <= 1.0f) {
        return;
    }
    drawList.AddRoundedRect(card, S(14.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(card, S(14.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);

    Rect iconBox{layout_.helpEmail.x, layout_.helpEmail.y - S(2.0f), S(24.0f), S(24.0f)};
    icons::Help(drawList, iconBox, theme_.accent);

    const int emailPx = Px(18.0f);
    const std::string email = Tr("帮助邮箱：2292088327@qq.com");
    drawList.AddText(fonts_, iconBox.right() + S(12.0f),
                     BaselineInRect(layout_.helpEmail, kFaceBold, emailPx), email,
                     kFaceBold, emailPx, theme_.text);

    const int notePx = Px(13.0f);
    drawList.AddText(fonts_, layout_.helpNote.x,
                     BaselineInRect(layout_.helpNote, kFaceRegular, notePx),
                     Tr("回复时间不保证"), kFaceRegular, notePx, theme_.textDim);
}

void StartPage::DrawSettingsPage(DrawList& drawList) {
    const int titlePx = Px(31.0f);
    drawList.AddText(fonts_, layout_.titleRow.x,
                     BaselineInRect(layout_.titleRow, kFaceBold, titlePx),
                     SectionTitle(section_), kFaceBold, titlePx, theme_.text);

    const int headingPx = Px(15.0f);
    const int labelPx = Px(13.0f);

    // ---- 主题 ----
    drawList.AddText(fonts_, layout_.settingsThemeHeading.x,
                     BaselineInRect(layout_.settingsThemeHeading, kFaceBold, headingPx),
                     Tr("主题"), kFaceBold, headingPx, theme_.text);

    const ThemeMode modes[3] = {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark};
    for (int i = 0; i < 3; ++i) {
        const Rect& option = layout_.settingsThemeOptions[i];
        if (option.w <= 1.0f) {
            continue;
        }
        const ThemeMode mode = modes[i];
        const bool selected =
            IsBuiltinThemeSelection(themeSelection_) &&
            themeSelection_ == ThemeModeStorageName(mode);
        const bool hovered = MainHover(option);
        const bool pressed = IsPressed(ClickTarget::SettingsThemeOption, i);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.20f : 0.12f);
            border = theme_.accent;
        }
        if (pressed) {
            background = Mix(background, theme_.accent, 0.18f);
        }
        drawList.AddRoundedRect(option, S(8.0f), background);
        drawList.AddRoundedRectOutline(option, S(8.0f),
                                       selected ? std::max(1.5f, S(1.5f))
                                                : std::max(1.0f, S(1.0f)),
                                       border);
        // Swatch: split for 跟随系统, solid for light / dark.
        const float swatch = S(13.0f);
        const Rect swatchRect{option.x + S(12.0f), option.y + (option.h - swatch) * 0.5f,
                              swatch, swatch};
        if (mode != ThemeMode::Dark) {
            drawList.AddRect({swatchRect.x, swatchRect.y,
                              swatchRect.w * (mode == ThemeMode::System ? 0.5f : 1.0f),
                              swatchRect.h},
                             Hex(0xF4F5F8));
        }
        if (mode != ThemeMode::Light) {
            drawList.AddRect({swatchRect.x + (mode == ThemeMode::System
                                                  ? swatchRect.w * 0.5f
                                                  : 0.0f),
                              swatchRect.y,
                              swatchRect.w * (mode == ThemeMode::System ? 0.5f : 1.0f),
                              swatchRect.h},
                             Hex(0x202027));
        }
        drawList.AddRoundedRectOutline(swatchRect, S(3.5f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.textDim, 190));
        const float labelX = swatchRect.right() + S(8.0f);
        const float labelWidth = std::max(0.0f, option.right() - S(8.0f) - labelX);
        drawList.AddTextEllipsized(fonts_, labelX,
                                   BaselineInRect(option, kFaceRegular, labelPx),
                                   ThemeModeLabel(mode), kFaceRegular, labelPx,
                                   selected ? theme_.text : theme_.textDim, labelWidth);
    }

    // ---- 语言 ----
    drawList.AddText(fonts_, layout_.settingsLanguageHeading.x,
                     BaselineInRect(layout_.settingsLanguageHeading, kFaceBold, headingPx),
                     Tr("语言"), kFaceBold, headingPx, theme_.text);

    const Rect& dropdown = layout_.settingsLanguageDropdown;
    if (dropdown.w > 1.0f) {
        const bool hovered = MainHover(dropdown);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (languageMenuOpen_) {
            border = theme_.accent;
        }
        drawList.AddRoundedRect(dropdown, S(8.0f), background);
        drawList.AddRoundedRectOutline(dropdown, S(8.0f),
                                       languageMenuOpen_ ? std::max(1.5f, S(1.5f))
                                                         : std::max(1.0f, S(1.0f)),
                                       border);
        const int valuePx = Px(13.0f);
        drawList.AddTextEllipsized(
            fonts_, dropdown.x + S(12.0f), BaselineInRect(dropdown, kFaceRegular, valuePx),
            LanguageLabel(language_), kFaceRegular, valuePx, theme_.text,
            std::max(0.0f, dropdown.w - S(44.0f)));
        Rect chevron{dropdown.right() - S(26.0f), dropdown.y + (dropdown.h - S(14.0f)) * 0.5f,
                     S(14.0f), S(14.0f)};
        icons::Chevron(drawList, chevron, false, theme_.textDim);
    }

    if (languageMenuOpen_ && layout_.settingsLanguageMenu.w > 1.0f) {
        const Rect& menu = layout_.settingsLanguageMenu;
        drawList.AddRoundedRect(menu, S(10.0f), theme_.menuBg);
        drawList.AddRoundedRectOutline(menu, S(10.0f), std::max(1.0f, S(1.0f)),
                                       theme_.menuBorder);
        const Language options[2] = {Language::English, Language::Chinese};
        for (int i = 0; i < 2; ++i) {
            const Rect& item = layout_.settingsLanguageOptions[i];
            const bool selected = language_ == options[i];
            const bool hovered = menu.contains(mouseX_, mouseY_) &&
                                 item.contains(mouseX_, mouseY_);
            if (hovered) {
                drawList.AddRoundedRect(item, S(7.0f), theme_.menuHover);
            }
            const int itemPx = Px(13.0f);
            drawList.AddText(fonts_, item.x + S(12.0f),
                             BaselineInRect(item, kFaceRegular, itemPx),
                             LanguageLabel(options[i]), kFaceRegular, itemPx,
                             selected ? theme_.text : theme_.textDim);
            if (selected) {
                Rect check{item.right() - S(26.0f), item.y + (item.h - S(14.0f)) * 0.5f,
                           S(14.0f), S(14.0f)};
                icons::Check(drawList, check, theme_.accent);
            }
        }
    }

    // ---- 插件主题 ----
    if (!layout_.settingsPluginIds.empty()) {
        drawList.AddText(fonts_, layout_.settingsPluginHeading.x,
                         BaselineInRect(layout_.settingsPluginHeading, kFaceBold, headingPx),
                         Tr("插件主题"), kFaceBold, headingPx, theme_.text);
    }

    drawList.SetScissor(layout_.settingsPluginViewport);
    for (size_t i = 0; i < layout_.settingsPluginOptions.size(); ++i) {
        if (i >= layout_.settingsPluginIds.size()) {
            break;
        }
        const Rect& option = layout_.settingsPluginOptions[i];
        if (option.bottom() < layout_.settingsPluginViewport.y ||
            option.y > layout_.settingsPluginViewport.bottom()) {
            continue;
        }
        const std::string& themeId = layout_.settingsPluginIds[i];
        Theme preview;
        const bool built = Plugins().BuildPluginTheme(themeId, &preview);
        const bool selected = themeSelection_ == themeId;
        const bool hovered = MainHover(option);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.20f : 0.12f);
            border = theme_.accent;
        }
        drawList.AddRoundedRect(option, S(8.0f), background);
        drawList.AddRoundedRectOutline(option, S(8.0f),
                                       selected ? std::max(1.5f, S(1.5f))
                                                : std::max(1.0f, S(1.0f)),
                                       border);
        const Rect swatch{option.x + S(12.0f), option.y + S(10.0f), S(18.0f), S(18.0f)};
        drawList.AddRect(swatch, built ? preview.contentBg : theme_.fieldBg);
        drawList.AddRect({swatch.x, swatch.y, swatch.w, S(9.0f)},
                         built ? preview.navBg : theme_.navBg);
        drawList.AddRect({swatch.x + S(2.0f), swatch.bottom() - S(4.0f), S(14.0f), S(3.0f)},
                         built ? preview.accent : theme_.accent);
        drawList.AddRoundedRectOutline(swatch, S(3.5f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.textDim, 190));
        std::string label = themeId;
        for (const PluginThemeInfo& info : Plugins().Themes()) {
            if (info.id == themeId) {
                label = info.label;
                break;
            }
        }
        drawList.AddTextEllipsized(
            fonts_, swatch.right() + S(10.0f),
            BaselineInRect(option, kFaceRegular, labelPx), label, kFaceRegular, labelPx,
            selected ? theme_.text : theme_.textDim,
            std::max(0.0f, option.right() - swatch.right() - S(80.0f)));
    }
    drawList.ResetScissor();

    if (layout_.settingsMaxScroll > 0.0f && layout_.settingsPluginViewport.h > S(4.0f)) {
        const float trackWidth = S(6.0f);
        const float trackX = layout_.settingsPluginViewport.right() - S(2.0f) - trackWidth;
        const float trackY = layout_.settingsPluginViewport.y + S(2.0f);
        const float trackHeight =
            std::max(0.0f, layout_.settingsPluginViewport.h - S(4.0f));
        const float contentHeight =
            layout_.settingsPluginViewport.h + layout_.settingsMaxScroll;
        const float thumbHeight = std::max(
            S(28.0f), trackHeight * (layout_.settingsPluginViewport.h /
                                     std::max(contentHeight, 1.0f)));
        const float travel = std::max(0.0f, trackHeight - thumbHeight);
        const float thumbY =
            trackY + travel * std::clamp(settingsScroll_ / layout_.settingsMaxScroll,
                                         0.0f, 1.0f);
        drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                trackWidth * 0.5f, WithAlpha(theme_.divider, 150));
        drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                trackWidth * 0.5f, theme_.textDim);
    }
}

void StartPage::DrawGearMenu(DrawList& drawList) {
    const float alpha = EaseOutCubic(gearMenuAnim_);
    if (alpha <= 0.001f) {
        return;
    }
    const float slide = (1.0f - alpha) * S(7.0f);
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    Rect menu = layout_.gearMenu;
    menu.y -= slide;
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const char* labels[] = {Tr("刷新列表"), Tr("打开项目存储目录")};
    for (int i = 0; i < 2; ++i) {
        Rect item = layout_.gearItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool pressed = IsPressed(ClickTarget::GearMenuItem, i);
        const float hover = pressed ? 1.0f : EaseOutCubic(gearItemHover_[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f), WithOpacity(theme_.menuHover, hover * alpha));
        }
        Rect iconBox{item.x + S(12.0f), item.y + (item.h - S(16.0f)) * 0.5f, S(16.0f),
                     S(16.0f)};
        if (i == 0) {
            icons::Refresh(drawList, iconBox, WithOpacity(theme_.textDim, alpha));
        } else {
            icons::Folder(drawList, iconBox, WithOpacity(theme_.textDim, alpha));
        }
        const int itemPx = Px(13.5f);
        drawList.AddText(fonts_, item.x + S(40.0f), BaselineInRect(item, kFaceRegular, itemPx),
                         labels[i], kFaceRegular, itemPx, WithOpacity(theme_.text, alpha));
        if (i == 0) {
            drawList.AddRect({item.x + S(40.0f), item.bottom() + S(0.5f),
                              std::max(0.0f, item.w - S(48.0f)), std::max(1.0f, S(1.0f))},
                             WithOpacity(WithAlpha(theme_.divider, 150), alpha));
        }
    }
}

void StartPage::DrawRowMenu(DrawList& drawList) {
    const float alpha = EaseOutCubic(rowMenuAnim_);
    if (alpha <= 0.001f || layout_.rowMenu.w <= 0.0f || layout_.rowMenu.h <= 0.0f) {
        return;
    }
    const float slide = (1.0f - alpha) * S(7.0f);
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    Rect menu = layout_.rowMenu;
    menu.y -= slide;
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const char* labels[] = {Tr("在文件资源管理器中显示"), Tr("从列表中移除项目"),
                            Tr("从磁盘中删除项目")};
    for (int i = 0; i < 3; ++i) {
        Rect item = layout_.rowMenuItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool pressed =
            IsPressed(ClickTarget::RowMenuItem, i, rowMenuProjectId_);
        const float hover = pressed ? 1.0f : EaseOutCubic(rowItemHover_[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f), WithOpacity(theme_.menuHover, hover * alpha));
        }
        const Color color = WithOpacity((i == 2) ? theme_.danger : theme_.text, alpha);
        Rect iconBox{item.x + S(12.0f), item.y + (item.h - S(16.0f)) * 0.5f, S(16.0f),
                     S(16.0f)};
        if (i == 0) {
            icons::Folder(drawList, iconBox, WithOpacity(theme_.textDim, alpha));
        } else if (i == 1) {
            icons::MinusCircle(drawList, iconBox, WithOpacity(theme_.textDim, alpha));
        } else {
            icons::Trash(drawList, iconBox, WithOpacity(theme_.danger, alpha));
        }
        const int itemPx = Px(13.5f);
        drawList.AddText(fonts_, item.x + S(40.0f), BaselineInRect(item, kFaceRegular, itemPx),
                         labels[i], kFaceRegular, itemPx, color);
        if (i == 1) {
            drawList.AddRect({item.x + S(40.0f), item.bottom() + S(0.5f),
                              std::max(0.0f, item.w - S(48.0f)), std::max(1.0f, S(1.0f))},
                             WithOpacity(WithAlpha(theme_.divider, 150), alpha));
        }
    }
}

void StartPage::DrawDeleteDialog(DrawList& drawList) {
    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.overlay);
    drawList.AddRoundedRect({layout_.deleteDialog.x + S(2.0f),
                             layout_.deleteDialog.y + S(12.0f), layout_.deleteDialog.w,
                             layout_.deleteDialog.h},
                            S(14.0f), WithAlpha(theme_.shadow, 80));
    drawList.AddRoundedRect(layout_.deleteDialog, S(14.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(layout_.deleteDialog, S(14.0f),
                                   std::max(1.0f, S(1.0f)), theme_.dialogBorder);

    const Project* project = store_.FindById(deleteProjectId_);
    const std::string projectName = project ? project->name : "";
    const std::string projectPath =
        project ? platform::PathToUtf8(project->path) : std::string();

    const int titlePx = Px(19.0f);
    drawList.AddText(fonts_, layout_.deleteTitle.x,
                     BaselineInRect(layout_.deleteTitle, kFaceBold, titlePx),
                     Tr("从磁盘中删除项目？"), kFaceBold, titlePx, theme_.text);

    const int messagePx = Px(13.0f);
    const std::string message =
        Tr("“") + projectName + Tr("”及其全部文件将被永久删除。");
    drawList.AddTextEllipsized(fonts_, layout_.deleteMessage.x,
                               BaselineInRect(layout_.deleteMessage, kFaceRegular, messagePx),
                               message, kFaceRegular, messagePx, theme_.text,
                               layout_.deleteMessage.w);
    drawList.AddText(fonts_, layout_.deleteMessage2.x,
                     BaselineInRect(layout_.deleteMessage2, kFaceRegular, messagePx),
                     Tr("此操作不可撤销。"), kFaceRegular, messagePx, theme_.textDim);
    drawList.AddTextEllipsized(fonts_, layout_.deletePath.x,
                               BaselineInRect(layout_.deletePath, kFaceRegular, Px(12.0f)),
                               projectPath, kFaceRegular, Px(12.0f), theme_.textFaint,
                               layout_.deletePath.w);
    if (!deleteError_.empty()) {
        drawList.AddTextEllipsized(fonts_, layout_.deleteError.x,
                                   BaselineInRect(layout_.deleteError, kFaceRegular, Px(12.0f)),
                                   deleteError_, kFaceRegular, Px(12.0f), theme_.danger,
                                   layout_.deleteError.w);
    }

    const bool cancelHover = deleteDialogOpen_ &&
                             layout_.deleteCancel.contains(mouseX_, mouseY_);
    const bool confirmHover = deleteDialogOpen_ &&
                              layout_.deleteConfirm.contains(mouseX_, mouseY_);
    DrawSecondaryButton(drawList, layout_.deleteCancel, Tr("取消"), cancelHover,
                        IsPressed(ClickTarget::DeleteCancel));

    const Color dangerBase = theme_.dark ? Hex(0xE5484D) : Hex(0xDC2626);
    Color dangerBackground = dangerBase;
    if (IsPressed(ClickTarget::DeleteConfirm)) {
        dangerBackground = Mix(dangerBase, Hex(0x000000), 0.18f);
    } else if (confirmHover) {
        dangerBackground = Mix(dangerBase, Hex(0xFFFFFF), 0.12f);
    }
    drawList.AddRoundedRect(layout_.deleteConfirm, S(9.0f), dangerBackground);
    const int buttonPx = Px(14.0f);
    const float textWidth = fonts_.Measure(Tr("删除"), kFaceRegular, buttonPx);
    drawList.AddText(fonts_, layout_.deleteConfirm.center().x - textWidth * 0.5f,
                     BaselineInRect(layout_.deleteConfirm, kFaceRegular, buttonPx), Tr("删除"),
                     kFaceRegular, buttonPx, Hex(0xFFFFFF));
}

void StartPage::DrawTextField(DrawList& drawList, const Rect& box, TextField& field,
                              const std::string& placeholder, bool focused, int pixelSize,
                              float leftPadding, float rightPadding, bool drawBackground) {
    (void)drawBackground;
    drawList.AddRoundedRect(box, S(9.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(
        box, S(9.0f), focused ? std::max(1.5f, S(1.6f)) : std::max(1.0f, S(1.0f)),
        focused ? theme_.fieldBorderFocus : theme_.fieldBorder);
    const Rect inner{box.x + leftPadding, box.y, std::max(0.0f, box.w - leftPadding - rightPadding),
                     box.h};
    DrawFieldContents(drawList, inner, field, placeholder, focused, pixelSize, theme_.text,
                      theme_.textFaint);
}

void StartPage::DrawFieldContents(DrawList& drawList, const Rect& inner, TextField& field,
                                  const std::string& placeholder, bool focused,
                                  int pixelSize, Color textColor,
                                  Color placeholderColor) {
    RefreshFieldScroll(field, inner, pixelSize, focused);
    if (inner.w <= 0.0f || inner.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(inner);
    const float baseline = BaselineInRect(inner, kFaceRegular, pixelSize);
    if (focused && !field.text.empty() && field.HasSelection()) {
        const float startX =
            inner.x - field.scrollX +
            fonts_.MeasurePrefix(field.text, field.SelectionStart(), kFaceRegular, pixelSize);
        const float endX =
            inner.x - field.scrollX +
            fonts_.MeasurePrefix(field.text, field.SelectionEnd(), kFaceRegular, pixelSize);
        if (endX > startX) {
            drawList.AddRect({startX, inner.y + S(5.0f), endX - startX,
                              std::max(0.0f, inner.h - S(10.0f))},
                             WithAlpha(theme_.accent, 70));
        }
    }
    if (field.text.empty()) {
        drawList.AddText(fonts_, inner.x, baseline, placeholder, kFaceRegular, pixelSize,
                         placeholderColor);
    } else {
        // User-entered text is never translated by the UI dictionary.
        RawTextScope rawText;
        drawList.AddText(fonts_, inner.x - field.scrollX, baseline, field.text, kFaceRegular,
                         pixelSize, textColor);
    }

    if (focused) {
        const double elapsed = time_ - field.blinkStart;
        const bool caretVisible =
            elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
        if (caretVisible) {
            const float caretX =
                inner.x +
                fonts_.MeasurePrefix(field.text, field.caret, kFaceRegular, pixelSize) -
                field.scrollX;
            drawList.AddRect({caretX, inner.y + S(9.0f), std::max(1.5f, S(1.4f)),
                              std::max(0.0f, inner.h - S(18.0f))},
                             theme_.accent);
        }
    }
    drawList.ResetScissor();
}

void StartPage::DrawPrimaryButton(DrawList& drawList, const Rect& rect,
                                  const std::string& label, bool hover, bool pressed,
                                  bool withPlus) {
    Color background = theme_.accent;
    if (pressed) {
        background = theme_.accentPressed;
    } else if (hover) {
        background = theme_.accentHover;
    }
    drawList.AddRoundedRect(rect, S(9.0f), background);

    const int buttonPx = Px(14.0f);
    const float textWidth = fonts_.Measure(label, kFaceRegular, buttonPx);
    const float plusSize = withPlus ? S(14.0f) : 0.0f;
    const float plusGap = withPlus ? S(8.0f) : 0.0f;
    const float groupWidth = textWidth + plusSize + plusGap;
    float x = rect.center().x - groupWidth * 0.5f;
    if (withPlus) {
        icons::Plus(drawList, {x, rect.y + (rect.h - plusSize) * 0.5f, plusSize, plusSize},
                    theme_.accentText);
        x += plusSize + plusGap;
    }
    drawList.AddText(fonts_, x, BaselineInRect(rect, kFaceRegular, buttonPx), label,
                     kFaceRegular, buttonPx, theme_.accentText);
}

void StartPage::DrawSecondaryButton(DrawList& drawList, const Rect& rect,
                                    const std::string& label, bool hover, bool pressed) {
    Color background = hover ? theme_.menuHover : theme_.fieldBg;
    if (pressed) {
        background = theme_.fieldBorder;
    }
    drawList.AddRoundedRect(rect, S(9.0f), background);
    drawList.AddRoundedRectOutline(rect, S(9.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const int px = Px(14.0f);
    const float textWidth = fonts_.Measure(label, kFaceRegular, px);
    drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                     BaselineInRect(rect, kFaceRegular, px), label, kFaceRegular, px,
                     theme_.text);
}

void StartPage::DrawIconButton(DrawList& drawList, const Rect& rect, bool hover) {
    if (hover) {
        drawList.AddRoundedRect(rect, S(7.0f), theme_.menuHover);
    }
    icons::Close(drawList, rect.inset(S(8.0f)),
                 hover ? theme_.text : theme_.textDim);
}

void StartPage::DrawNewProjectDialog(DrawList& drawList) {
    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.overlay);

    drawList.AddRoundedRect({layout_.dialog.x + S(2.0f), layout_.dialog.y + S(12.0f),
                             layout_.dialog.w, layout_.dialog.h},
                            S(14.0f), WithAlpha(theme_.shadow, 80));
    drawList.AddRoundedRect(layout_.dialog, S(14.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(layout_.dialog, S(14.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);

    // Sidebar card matching the 文件 → 添加 type picker.
    const Rect& sidebar = layout_.dialogSidebar;
    drawList.AddRoundedRect(sidebar, S(11.0f), theme_.navBg);
    const int sidebarTitlePx = Px(14.0f);
    drawList.AddText(fonts_, layout_.dialogSidebarTitle.x,
                     BaselineInRect(layout_.dialogSidebarTitle, kFaceBold, sidebarTitlePx),
                     Tr("类型"), kFaceBold, sidebarTitlePx, theme_.text);

    const int dialogTitlePx = Px(20.0f);
    drawList.AddText(fonts_, layout_.dialogTitle.x,
                     BaselineInRect(layout_.dialogTitle, kFaceBold, dialogTitlePx),
                     Tr("新建项目"), kFaceBold, dialogTitlePx, theme_.text);
    DrawIconButton(drawList, layout_.dialogClose, DialogHover(layout_.dialogClose));

    const int labelPx = Px(13.0f);
    drawList.AddText(fonts_, layout_.nameLabel.x,
                     BaselineInRect(layout_.nameLabel, kFaceRegular, labelPx), Tr("项目名称"),
                     kFaceRegular, labelPx, theme_.textDim);
    drawList.AddText(fonts_, layout_.pathLabel.x,
                     BaselineInRect(layout_.pathLabel, kFaceRegular, labelPx), Tr("项目路径"),
                     kFaceRegular, labelPx, theme_.textDim);

    DrawTextField(drawList, layout_.nameField, name_, Tr("例如：My First World"), focus_ == Focus::Name,
                  Px(14.0f), S(12.0f), S(12.0f));
    DrawTextField(drawList, layout_.pathField, path_, Tr("选择项目保存位置"), focus_ == Focus::Path,
                  Px(13.0f), S(12.0f), S(12.0f));

    const bool browseHover = DialogHover(layout_.browseButton);
    DrawSecondaryButton(drawList, layout_.browseButton, "", browseHover,
                        IsPressed(ClickTarget::DialogBrowse));
    {
        const int browsePx = Px(13.0f);
        const float folderSize = S(15.0f);
        const float textWidth = fonts_.Measure(Tr("浏览"), kFaceRegular, browsePx);
        const float gap = S(6.0f);
        const float groupWidth = folderSize + gap + textWidth;
        const float startX = layout_.browseButton.center().x - groupWidth * 0.5f;
        icons::Folder(drawList,
                      {startX, layout_.browseButton.y +
                                   (layout_.browseButton.h - folderSize) * 0.5f,
                       folderSize, folderSize},
                      theme_.textDim);
        drawList.AddText(fonts_, startX + folderSize + gap,
                         BaselineInRect(layout_.browseButton, kFaceRegular, browsePx), Tr("浏览"),
                         kFaceRegular, browsePx, theme_.text);
    }

    // Template chooser card: the same large icon tile + label layout used by
    // the independent 文件 → 添加 type picker.
    {
        const Rect& card = layout_.templateCard;
        const bool selected = selectedTemplate_ == ProjectTemplate::Empty;
        const bool hovered = DialogHover(card);
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        float borderThickness = std::max(1.0f, S(1.0f));
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, 0.14f);
            border = theme_.accent;
            borderThickness = std::max(2.0f, S(2.0f));
        } else if (hovered) {
            background = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
        }
        drawList.AddRoundedRect(card, S(14.0f), background);
        drawList.AddRoundedRectOutline(card, S(14.0f), borderThickness, border);
        const float tileSize = S(56.0f);
        const Rect tile{card.x + (card.w - tileSize) * 0.5f, card.y + S(16.0f), tileSize,
                        tileSize};
        drawList.AddRoundedRect(tile, S(13.0f),
                                Mix(theme_.fieldBg, theme_.accent, selected ? 0.22f : 0.07f));
        if (selected) {
            drawList.AddRoundedRectOutline(tile, S(13.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 150));
        }
        icons::Cube(drawList, tile.inset(S(14.0f)),
                    selected ? theme_.accent : theme_.textDim);
        const int templatePx = Px(14.0f);
        const int templateFace = selected ? kFaceBold : kFaceRegular;
        const std::string templateName = ProjectTemplateName(ProjectTemplate::Empty);
        const float nameWidth = fonts_.Measure(templateName, templateFace, templatePx);
        const Rect nameRect{card.x, tile.bottom() + S(10.0f), card.w, S(22.0f)};
        drawList.AddText(fonts_, card.center().x - nameWidth * 0.5f,
                         BaselineInRect(nameRect, templateFace, templatePx), templateName,
                         templateFace, templatePx, selected ? theme_.text : theme_.textDim);
    }

    std::string targetName = TrimAscii(name_.text);
    if (targetName.empty()) {
        targetName = Tr("项目名称");
    }
    const std::string trimmedPath = TrimAscii(path_.text);
    std::string target;
    if (!trimmedPath.empty()) {
        const std::filesystem::path parent = platform::PathFromUtf8(trimmedPath);
        target = platform::PathToUtf8(parent / platform::Utf8ToWide(targetName));
    }
    const std::string hint = target.empty() ? Tr("创建位置：—") : Tr("创建位置：") + target;
    drawList.AddTextEllipsized(fonts_, layout_.hint.x,
                               BaselineInRect(layout_.hint, kFaceRegular, Px(12.0f)), hint,
                               kFaceRegular, Px(12.0f), theme_.textFaint, layout_.hint.w);

    if (!dialogError_.empty()) {
        drawList.AddTextEllipsized(fonts_, layout_.error.x,
                                   BaselineInRect(layout_.error, kFaceRegular, Px(12.0f)),
                                   dialogError_, kFaceRegular, Px(12.0f), theme_.danger,
                                   layout_.error.w);
    }

    const bool createHover = DialogHover(layout_.createButton);
    const bool cancelHover = DialogHover(layout_.cancelButton);
    DrawSecondaryButton(drawList, layout_.cancelButton, Tr("取消"), cancelHover,
                        IsPressed(ClickTarget::DialogCancel));
    DrawPrimaryButton(drawList, layout_.createButton, Tr("创建"), createHover,
                      IsPressed(ClickTarget::DialogCreate), false);
}

void StartPage::DrawToast(DrawList& drawList) {
    if (toastText_.empty() || time_ >= toastUntil_) {
        return;
    }
    const int px = Px(13.0f);
    const float textWidth = fonts_.Measure(toastText_, kFaceRegular, px);
    const float maxWidth = std::max(S(120.0f), layout_.content.w - S(80.0f));
    const float width = std::min(maxWidth, textWidth + S(30.0f));
    const float height = S(36.0f);
    const float x = layout_.content.x + (layout_.content.w - width) * 0.5f;
    const float y = height_ - S(44.0f) - height;
    float alpha = 1.0f;
    const double remaining = toastUntil_ - time_;
    if (remaining < 0.4) {
        alpha = static_cast<float>(std::max(0.0, remaining / 0.4));
    }
    const Color background = WithAlpha(theme_.menuBg, static_cast<uint8_t>(235 * alpha));
    const Color border = WithAlpha(theme_.menuBorder, static_cast<uint8_t>(220 * alpha));
    const Color textColor = WithAlpha(theme_.text, static_cast<uint8_t>(255 * alpha));
    drawList.AddRoundedRect({x, y, width, height}, S(9.0f), background);
    drawList.AddRoundedRectOutline({x, y, width, height}, S(9.0f), std::max(1.0f, S(1.0f)),
                                   border);
    drawList.AddTextEllipsized(fonts_, x + S(15.0f),
                               BaselineInRect({x, y, width, height}, kFaceRegular, px),
                               toastText_, kFaceRegular, px, textColor, width - S(30.0f));
}

void StartPage::Draw(DrawList& drawList) {
    RebuildVisible();
    ComputeLayout();

    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.contentBg);
    drawList.AddRect(layout_.content, theme_.contentBg);
    DrawNav(drawList);

    if (section_ == Section::Projects) {
        DrawProjectsPage(drawList);
    } else if (section_ == Section::Help) {
        DrawHelpPage(drawList);
    } else if (section_ == Section::Settings) {
        DrawSettingsPage(drawList);
    } else {
        DrawPlaceholderPage(drawList);
    }

    if (gearMenuAnim_ > 0.001f) {
        DrawGearMenu(drawList);
    }
    if (rowMenuAnim_ > 0.001f) {
        DrawRowMenu(drawList);
    }
    DrawToast(drawList);
    if (deleteDialogOpen_) {
        DrawDeleteDialog(drawList);
    } else if (dialogOpen_) {
        DrawNewProjectDialog(drawList);
    }
}

} // namespace intro
