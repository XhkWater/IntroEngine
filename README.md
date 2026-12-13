# Intro Engine

Intro Engine 的起始页 / 启动器。使用 **C++17 + Vulkan + CMake + MSVC** 构建，所有界面
元素（导航栏、按钮、列表、弹窗、图标、文字）都由项目内的自研 2D Vulkan 渲染器绘制，
没有使用 ImGui、Qt 或其他 UI 框架。字体通过 `stb_truetype` 动态烘焙成字形图集，图标全部
由圆角矩形、圆环、折线和多边形实时绘制。

## 功能

- 跟随系统深浅色主题（读取 Windows `AppsUseLightTheme`，运行中也会自动切换），原生标题栏同步。
- 左侧导航栏：`Intro` 标题、项目 / 账户 / 帮助、底部设置，自绘图标；拖动右边缘可调整宽度（有最小宽度并会记住）。
- 项目页：标题、搜索框、蓝底白字“新建项目”按钮；项目列表含收藏星标、名称与灰色路径、修改时间排序、齿轮菜单。
- 只有项目“名称”这一列可打开项目；每行右侧的 `...` 按钮提供“在文件资源管理器中显示 / 从列表中移除项目 / 从磁盘中删除项目”，磁盘删除带二次确认。
- 收藏星标：暗色主题下为白色，浅色主题下为黄色。
- 新建项目弹窗：项目名称、项目路径、浏览文件夹、输入校验；创建后自动打开编辑器。
- 鼠标交互遵循“按下后松开才触发”（输入框的聚焦/光标定位仍在按下时响应，标题栏为系统原生行为）。
- 打开项目 / 创建项目时，起始页自动隐藏到系统托盘；编辑器先用空窗口占位。
- 托盘菜单支持“显示起始页”和“退出 Intro Engine”。
- 账户 / 帮助 / 设置页面显示“暂无内容”。
- 项目数据持久化到 `%APPDATA%\IntroEngine\projects.json`。

## 环境要求

- Windows 10/11 x64
- Visual Studio（含“使用 C++ 的桌面开发”工作负载，MSVC x64）
- Vulkan SDK（安装后 `VULKAN_SDK` 环境变量存在；项目使用其中的 Vulkan 头文件和 loader）
- CMake 3.25+
- Ninja（Visual Studio 自带；`build.bat` 会自动定位）

第三方库全部放在项目目录中，不依赖全局包管理器：

- `third_party/glfw` — GLFW 3.4（窗口、输入、原生窗口句柄）
- `third_party/stb` — `stb_truetype.h` 字形烘焙，`stb_image_write.h` 预览图输出
- `third_party/nlohmann` — JSON 持久化
- Vulkan 头文件 / loader 来自 `%VULKAN_SDK%`

## 构建

直接运行：

```bat
build.bat
```

脚本会通过 `vswhere` 找到最新 Visual Studio，进入 MSVC x64 环境，然后用 CMake + Ninja
生成并构建：

```text
build\IntroEngine.exe
```

手动构建（在 VS 开发者命令行中）：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

> 项目是 Windows GUI 子系统程序，正常运行时不会出现控制台窗口。

## 运行

```text
build\IntroEngine.exe
```

启动后会显示起始窗口。点击项目名（或项目行）即可打开占位编辑器，起始页会隐藏到系统托盘。

项目文件位置：

```text
%APPDATA%\IntroEngine\projects.json
```

新建项目时，“项目路径”是父目录，实际创建位置为：

```text
<项目路径>\<项目名称>\
    project.intro
```

默认父目录是 `文档\IntroEngine Projects`。

## 操作

- 拖动导航栏右边缘：调整导航栏宽度（最小 190 DIP，最大 420 DIP，窗口较窄时会自动收缩）。
- 点击项目名称（含下方路径）：打开编辑器；点击修改时间列不会打开项目。
- 点击星标：切换收藏；点击“修改时间”表头：切换排序方向。
- 每行右侧 `...`：显示文件资源管理器 / 从列表中移除 / 从磁盘中删除（需要确认）。
- 搜索框：输入即过滤项目名称或路径；`Esc` 清空并退出输入。
- 新建项目弹窗：`Tab` 在名称 / 路径之间切换，`Enter` 创建，`Esc` 关闭，`Ctrl+V` 粘贴。
- 项目表头齿轮：刷新列表 / 打开项目存储目录。
- 编辑器中按 `Alt+F4` 或关闭按钮：销毁占位编辑器，起始页从托盘恢复。

## 无窗口预览与测试

这些模式不会创建任何可见窗口，适合 CI 或检查 UI：

```bat
:: 输出 12 张 UI 预览图（含 100% 和 150% DPI）到 previews\
build\IntroEngine.exe --preview previews --validation

:: 或者直接运行 preview.bat
```

报告：`previews\preview-report.txt`。

其他测试模式：

```bat
:: 逻辑 + 字体 + 项目创建 + UI 交互自测
build\IntroEngine.exe --self-test

:: 隐藏窗口下初始化 Vulkan swapchain 并渲染 4 帧，含一次 resize / swapchain 重建
build\IntroEngine.exe --smoke-window --validation

:: 隐藏的编辑器占位窗口生命周期测试
build\IntroEngine.exe --smoke-editor
```

## 目录结构

```text
src/
  main.cpp              入口、命令行模式
  app.*                 起始窗口、主循环、托盘 / 编辑器切换
  start_page.*          导航栏、项目页、弹窗、搜索 / 收藏 / 排序、布局与交互
  draw.*                自研 2D 绘制列表（圆角矩形、圆环、折线、文字）
  icons.*               全部手绘矢量图标
  font.*                stb_truetype 动态字形图集
  theme.*               深浅色主题
  project_store.*       项目列表 JSON 持久化与新建项目
  vk_context.*          Vulkan instance / device / surface / 队列
  vk_renderer.*         swapchain、MSAA、字形纹理、窗口与离屏渲染
  platform.*            Win32 主题、路径、文件夹选择、托盘图标、剪贴板
  tray.*                系统托盘图标与菜单
  editor_window.*       占位编辑器窗口
  preview.*             离屏 UI 预览、自测、编辑器 smoke test
shaders/                UI SPIR-V 着色器源文件（构建时编译并嵌入 exe）
cmake/, CMakeLists.txt  构建与 SPIR-V 嵌入
third_party/            固定版本第三方源码
```

## 设计说明

- 渲染：单个 Vulkan 设备；窗口模式使用 `VK_KHR_swapchain`，离屏模式直接渲染到图像并回读 PNG。
- 画面：4x MSAA、三角形批量提交、按 scissor 分组；每帧重建绘制列表，文本使用 R8 字形图集。
- 字体：优先 `Microsoft YaHei` / `Microsoft YaHei Bold`，回退到黑体 / Segoe UI；支持中文、英文和用户输入。
- 主题：启动时及运行中读取系统注册表，原生标题栏使用 DWM 同步深色 / 浅色。
- 编辑器目前是带主题背景的空窗口，后续可在 `EditorWindow` 的占位窗口上接入真正的编辑器渲染循环。
