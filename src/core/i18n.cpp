#include "core/i18n.h"

#include "core/common.h"
#include "core/platform.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_map>

namespace intro {
namespace {

using json = nlohmann::json;

Language g_language = Language::Chinese;

const std::unordered_map<std::string, const char*>& Dictionary() {
    static const std::unordered_map<std::string, const char*> kTranslations = {
        // Start page navigation and common labels
        {"项目", "Projects"},
        {"账户", "Account"},
        {"帮助", "Help"},
        {"设置", "Settings"},
        {"帮助邮箱：2292088327@qq.com", "Support email: 2292088327@qq.com"},
        {"回复时间不保证", "Reply time is not guaranteed"},
        {"暂无内容", "Nothing here yet"},
        {"该页面正在建设中", "This page is under construction"},
        {"主题", "Theme"},
        {"主题颜色", "Theme"},
        {"语言", "Language"},
        {"界面", "Interface"},
        {"跟随系统", "Follow System"},
        {"浅色", "Light"},
        {"深色", "Dark"},
        {"English", "English"},
        {"简体中文", "简体中文"},
        {"插件主题", "Plugin Theme"},
        {"搜索项目", "Search projects"},
        {"导入项目", "Import Project"},
        {"新建项目", "New Project"},
        {"名称", "Name"},
        {"修改时间", "Modified"},
        {"刷新列表", "Refresh List"},
        {"打开项目存储目录", "Open Project Storage Folder"},
        {"在文件资源管理器中显示", "Show in File Explorer"},
        {"从列表中移除项目", "Remove from List"},
        {"从列表中移除“", "Removed \""},
        {"从磁盘中删除项目", "Delete from Disk"},
        {"从磁盘中删除项目？", "Delete project from disk?"},
        {"”及其全部文件将被永久删除。", "\" and all of its files will be permanently deleted."},
        {"此操作不可撤销。", "This action cannot be undone."},
        {"已删除项目“", "Deleted project \""},
        {"已从列表中移除“", "Removed \""},
        {"“", "\""},
        {"”", "\""},
        {"已从列表中移除项目", "Project removed from the list"},
        {"未找到匹配的项目", "No matching projects found"},
        {"尝试使用其他关键词搜索", "Try searching with different keywords"},
        {"还没有项目", "No projects yet"},
        {"点击右上角的“新建项目”或“导入项目”开始创作",
         "Click \"New Project\" or \"Import Project\" in the upper right to get started"},
        {"项目列表已刷新", "Project list refreshed"},
        {"项目文件夹不存在", "Project folder does not exist"},
        {"项目列表读取失败，已从空列表开始",
         "Failed to load the project list; started with an empty list"},
        {"无法打开编辑器窗口", "Could not open the editor window"},
        {"无法打开文件夹选择窗口", "Could not open the folder picker"},
        {"无法打开导入项目窗口", "Could not open the import project window"},
        {"无法创建托盘图标，起始页保持显示",
         "Could not create the tray icon; the start page stays visible"},
        {"类型", "Type"},
        {"项目名称", "Project Name"},
        {"项目路径", "Project Path"},
        {"例如：My First World", "e.g. My First World"},
        {"选择项目保存位置", "Choose where to save the project"},
        {"浏览", "Browse"},
        {"创建位置：—", "Create at: -"},
        {"创建位置：", "Create at: "},
        {"请输入项目名称", "Please enter a project name"},
        {"请选择项目路径", "Please choose a project path"},
        {"当前无法创建项目", "Cannot create a project right now"},
        {"创建项目失败", "Failed to create the project"},
        {"取消", "Cancel"},
        {"创建", "Create"},
        {"删除", "Delete"},
        {"空项目", "Empty Project"},
        {"包含 project.intro、Assets/Scenes/Main.iscene（一个正方体和一个相机）和空的 Scripts 文件夹",
         "Includes project.intro, Assets/Scenes/Main.iscene (a cube and a camera) and an empty Scripts folder"},
        {"导入项目失败", "Failed to import the project"},
        {"请选择项目文件夹", "Please choose a project folder"},
        {"所选项目文件夹不存在", "The selected project folder does not exist"},
        {"所选文件夹不是 IntroEngine 项目（缺少 project.intro）",
         "The selected folder is not an IntroEngine project (missing project.intro)"},
        {"目标文件夹已存在且不为空", "The target folder already exists and is not empty"},
        {"目标路径下已存在同名文件",
         "A file with the same name already exists at the target path"},
        {"无法创建项目文件夹（请检查路径和权限）",
         "Could not create the project folder (check path and permissions)"},
        {"无法写入项目文件（请检查路径权限）",
         "Could not write project files (check path permissions)"},
        {"无法创建项目模板文件（请检查路径权限）",
         "Could not create project template files (check path permissions)"},
        {"无法删除项目文件夹（请检查权限或关闭占用文件的程序）",
         "Could not delete the project folder (check permissions or close programs using it)"},
        {"无法保存项目列表", "Could not save the project list"},
        {"无法锁定项目存储，请稍后重试", "Could not lock project storage; please try again"},
        {"项目不存在", "Project does not exist"},
        {"项目名称过长（最多 96 个字符）",
         "Project name is too long (maximum 96 characters)"},
        {"项目名称包含无效字符", "Project name contains invalid characters"},
        {"项目名称不能以空格或句点结尾",
         "Project name cannot end with a space or period"},
        {"该项目名称是 Windows 保留名称", "That project name is reserved on Windows"},
        {"项目路径无效，已拒绝删除", "Invalid project path; deletion refused"},
        {"project.intro 缺少有效的项目名称",
         "project.intro is missing a valid project name"},

        // Personalization window (Interface / Shortcuts / Plugins)
        {"快捷键", "Shortcuts"},
        {"插件", "Plugins"},
        {"点击右侧按键可重新绑定快捷键", "Click a key button on the right to rebind"},
        {"按下新的快捷键，按 Esc 取消", "Press a new shortcut, or Esc to cancel"},
        {"按下快捷键…", "Press a shortcut..."},
        {"该快捷键已被“", "This shortcut is already used by \""},
        {"”使用", "\""},
        {"该快捷键已被其他操作使用", "This shortcut is already in use"},
        {"无法保存快捷键设置", "Could not save shortcut settings"},
        {"恢复默认", "Restore Defaults"},
        {"全部", "All"},
        {"无", "None"},
        {"GitHub 仓库，例如 owner/repo", "GitHub repository, e.g. owner/repo"},
        {"请输入 GitHub 仓库，例如 owner/repo", "Please enter a GitHub repo, e.g. owner/repo"},
        {"从 GitHub 安装", "Install from GitHub"},
        {"从磁盘安装", "Install from Disk"},
        {"使用国内镜像", "Use China Mirror"},
        {"安装并管理原生 C++ 插件（DLL）", "Install and manage native C++ plugins (DLL)"},
        {"尚未安装插件，可从上方 GitHub 仓库或本地磁盘安装",
         "No plugins installed yet; install from a GitHub repository or local disk above"},
        {"正在通过国内镜像下载并安装…", "Downloading and installing via China mirror..."},
        {"正在从 GitHub 下载并安装…", "Downloading and installing from GitHub..."},
        {"正在安装…", "Installing..."},
        {"安装失败：", "Installation failed: "},
        {"下载失败", "Download failed"},
        {"插件安装成功", "Plugin installed successfully"},
        {"未知错误", "Unknown error"},
        {"保存设置失败：", "Failed to save setting: "},
        {"已更新设置：", "Setting updated: "},
        {"请输入有效数字", "Please enter a valid number"},
        {"已信任并启用：", "Trusted and enabled: "},
        {"已启用：", "Enabled: "},
        {"已禁用：", "Disabled: "},
        {"已卸载：", "Uninstalled: "},
        {"操作失败：", "Operation failed: "},
        {"信任并启用", "Trust & Enable"},
        {"启用", "Enable"},
        {"启用（未加载）", "Enable (not loaded)"},
        {"已启用", "Enabled"},
        {"已启用（未加载）", "Enabled (not loaded)"},
        {"禁用", "Disable"},
        {"已禁用", "Disabled"},
        {"卸载", "Uninstall"},
        {"卸载失败：", "Uninstall failed: "},
        {"关闭", "Close"},
        {"选择插件文件夹（包含 plugin.json 与入口 DLL）",
         "Choose a plugin folder (with plugin.json and the entry DLL)"},
        {"加载失败", "Load failed"},
        {"第三方  ·  ", "Third-party  ·  "},
        {"第三方插件 · 需要信任", "Third-party plugin · Trust required"},
        {"作者：", "Author: "},
        {"剪切", "Cut"},
        {"复制", "Copy"},
        {"粘贴", "Paste"},
        {"全选", "Select All"},
        {"清空", "Clear"},

        // Shortcut categories and actions
        {"编辑器", "Editor"},
        {"视图", "View"},
        {"文件资源管理器", "File Explorer"},
        {"场景编辑器", "Scene Editor"},
        {"场景大纲", "Outliner"},
        {"编辑模式", "Edit Mode"},
        {"UV 材质", "UV Material"},
        {"添加", "Add"},
        {"打开", "Open"},
        {"保存", "Save"},
        {"另存为", "Save As"},
        {"搜索", "Search"},
        {"撤销", "Undo"},
        {"重做", "Redo"},
        {"重做历史", "Redo History"},
        {"删除项目失败", "Failed to delete the project"},
        {"开启", "On"},
        {"编译", "Compile"},
        {"运行", "Run"},
        {"新建文件", "New File"},
        {"新建文件夹", "New Folder"},
        {"重命名", "Rename"},
        {"前视图", "Front View"},
        {"后视图", "Back View"},
        {"右视图", "Right View"},
        {"左视图", "Left View"},
        {"顶视图", "Top View"},
        {"底视图", "Bottom View"},
        {"向上旋转", "Orbit Up"},
        {"向下旋转", "Orbit Down"},
        {"向右旋转", "Orbit Right"},
        {"向左旋转", "Orbit Left"},
        {"放大视图", "Zoom In"},
        {"缩小视图", "Zoom Out"},
        {"切换透视 / 正交", "Toggle Perspective / Orthographic"},
        {"复位视角", "Reset View"},
        {"复位视角（Home）", "Reset View (Home)"},
        {"预览相机视角", "Preview Camera View"},
        {"飞行导航", "Fly Navigation"},
        {"移动", "Move"},
        {"旋转", "Rotate"},
        {"缩放", "Scale"},
        {"约束到 X 轴", "Constrain to X Axis"},
        {"约束到 Y 轴", "Constrain to Y Axis"},
        {"约束到 Z 轴", "Constrain to Z Axis"},
        {"合并物体", "Join Objects"},
        {"添加物体", "Add Object"},
        {"新建集合", "New Collection"},
        {"设置子物体", "Set Parent"},
        {"进入 / 退出编辑模式", "Enter / Exit Edit Mode"},
        {"顶点选择", "Vertex Select"},
        {"边选择", "Edge Select"},
        {"面选择", "Face Select"},
        {"全选元素", "Select All Elements"},
        {"反选元素", "Invert Element Selection"},
        {"取消选择全部元素", "Deselect All Elements"},
        {"删除所选元素", "Delete Selected Elements"},
        {"删除所选元素（Delete）", "Delete Selected Elements (Delete)"},
        {"投影切割", "Knife Project"},
        {"挤出", "Extrude"},
        {"细分", "Subdivide"},
        {"裁切", "Knife Cut"},
        {"分离", "Separate"},
        {"连接顶点路径", "Connect Vertex Path"},
        {"替换", "Replace"},
        {"查找", "Find"},
        {"查找下一个", "Find Next"},
        {"转到行", "Go to Line"},
        {"输入文本", "Type Text"},
        {"切换行注释", "Toggle Line Comment"},
        {"关闭代码标签页", "Close Code Tab"},
        {"上一个代码标签页", "Previous Code Tab"},
        {"下一个代码标签页", "Next Code Tab"},
        {"代码编辑器", "Code Editor"},
        {"代码补全", "Code Completion"},
        {"终端", "Terminal"},
        {"运行服务器", "Run Server"},
        {"材质编辑器", "Material Editor"},
        {"分配给材质 1", "Assign to Material 1"},
        {"分配给材质 2", "Assign to Material 2"},
        {"分配给材质 3", "Assign to Material 3"},
        {"分配给材质 4", "Assign to Material 4"},
        {"分配给材质 5", "Assign to Material 5"},
        {"分配给材质 6", "Assign to Material 6"},
        {"分配给材质 7", "Assign to Material 7"},
        {"分配给材质 8", "Assign to Material 8"},
        {"分配给材质 9", "Assign to Material 9"},

        // Editor top menu and misc
        {"文件", "File"},
        {"编辑", "Edit"},
        {"打包", "Package"},
        {"个性设置", "Preferences"},
        {"项目设置", "Project Settings"},
        {"当前", "Current"},
        {"暂无历史记录", "No history yet"},
    };
    return kTranslations;
}

} // namespace

Language CurrentLanguage() { return g_language; }

void SetCurrentLanguage(Language language) { g_language = language; }

const char* LanguageStorageName(Language language) {
    return language == Language::English ? "en" : "zh-CN";
}

const char* LanguageLabel(Language language) {
    return language == Language::English ? "English" : "简体中文";
}

Language ParseLanguage(const std::string& value, Language fallback) {
    const std::string lowered = ToLowerAscii(TrimAscii(value));
    if (lowered == "en" || lowered == "english" || lowered == "en-us") {
        return Language::English;
    }
    if (lowered == "zh" || lowered == "zh-cn" || lowered == "chinese" ||
        lowered == "简体中文") {
        return Language::Chinese;
    }
    return fallback;
}

bool LoadLanguagePreference(const std::filesystem::path& path, Language& outLanguage) {
    outLanguage = Language::Chinese;
    if (path.empty()) {
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    try {
        json document;
        stream >> document;
        if (!document.is_object() || !document.contains("language") ||
            !document["language"].is_string()) {
            return false;
        }
        outLanguage = ParseLanguage(document["language"].get<std::string>());
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool SaveLanguagePreference(const std::filesystem::path& path, Language language,
                            std::string* error) {
    if (path.empty()) {
        if (error) {
            *error = "外观设置路径为空";
        }
        return false;
    }
    json document = json::object();
    {
        std::ifstream stream(path, std::ios::binary);
        if (stream) {
            try {
                json existing;
                stream >> existing;
                if (existing.is_object()) {
                    document = std::move(existing);
                }
            } catch (const std::exception&) {
            }
        }
    }
    document["language"] = LanguageStorageName(language);
    std::string writeError;
    if (!platform::WriteFileAtomically(path, document.dump(2) + "\n", &writeError)) {
        if (error) {
            *error = writeError;
        }
        return false;
    }
    return true;
}

const char* Tr(const char* chinese) {
    if (!chinese) {
        return "";
    }
    if (g_language != Language::English) {
        return chinese;
    }
    const auto& dict = Dictionary();
    const auto it = dict.find(chinese);
    return it != dict.end() ? it->second : chinese;
}

} // namespace intro
