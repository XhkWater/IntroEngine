# -*- coding: utf-8 -*-
"""Chapters 13-14 and the appendices of the Chinese tutorial."""

MORE_BLOCKS = []

# ---------------------------------------------------------------------------
# 第 13 章
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "第 13 章 从源码构建 Debug 与 Release"),
    ("lead", "下载 Release 适合使用引擎；修改引擎源码、检查着色器或做发布资产时，需要从源码构建。项目只依赖 Windows、MSVC、Vulkan SDK、CMake 与 Ninja，第三方源码随仓库自带。本章分别给出 Release 与 Debug 的构建命令，并说明如何验证和发布。"),
    ("h2", "13.1 安装工具与获取源码"),
    ("table", ["工具 / 资源", "要求", "核对方法"], [
        ["Visual Studio", "安装“使用 C++ 的桌面开发”工作负载（MSVC x64、Windows SDK、CMake 组件随该环境提供）", "开始菜单能打开“x64 Native Tools Command Prompt for VS”，其中 `cl` 可用。"],
        ["Vulkan SDK", "从 LunarG 官网安装，安装完成后重新打开终端，`VULKAN_SDK` 指向 SDK 根目录", "`echo $env:VULKAN_SDK`（PowerShell）；应能看到 `include`、`Lib`、`Bin` 等。"],
        ["CMake", "3.25 或更高", "`cmake --version`。"],
        ["Ninja", "通常随 VS 的 CMake 组件提供；`build.bat` 会在 PATH 中找不到时补上 VS 自带路径", "`ninja --version`；手动构建时如找不到，就先进入 VS 开发者命令行。"],
        ["源码", "`git clone https://github.com/XhkWater/IntroEngine.git` 后 `git checkout v0.1.1`，或从 Releases 对应标签的 Code → Download ZIP", "仓库根目录应能看到 `CMakeLists.txt`、`build.bat`、`src\\script\\runtime\\IE.h`、`third_party\\`。"],
    ], [2.5, 8.1, 5.8], 8.7),
    ("p", "仓库自带的 `third_party` 有 GLFW 3.4、`stb` 字形/PNG 写入库和 `nlohmann/json`；不需要 vcpkg、Node.js 或额外的包管理器。Vulkan 头文件、loader 和 `glslangValidator` 来自 Vulkan SDK，构建时所有着色器（UI、阴影 Compute、材质 Compute、运行器场景管线）会编译为 SPIR-V 并嵌入 EXE；所以最终只有一个可执行文件，不依赖单独的 `.spv` 文件。"),
    ("h2", "13.2 一条命令构建 Release：build.bat"),
    ("steps", [
        "打开普通的命令提示符或 PowerShell，`cd` 到源码根目录。",
        "执行 `build.bat`。脚本会检查 `VULKAN_SDK`，用 `vswhere` 找最新安装的 Visual Studio C++ 工具链，进入 x64 MSVC 环境，补上 Ninja 路径，执行 `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`，再执行 `cmake --build build --parallel`。",
        "看到 **Build succeeded: build\\IntroEngine.exe** 就成功；失败时脚本会停在 `:fail` 并返回非零。构建日志中最后的 Ninja 行应链接 `IntroEngine.exe`，而不是停在配置或着色器编译处。",
        "运行 `build\\IntroEngine.exe` 手工验证。脚本还提示了 `build\\IntroEngine.exe --preview previews --validation` 的用法，可做第一轮冒烟检查。",
    ]),
    ("p", "`build.bat` 使用仓库根目录的 `build` 文件夹并固定为 Release，这正是默认 `build\\IntroEngine.exe` 的来源。它不会替你构建 Debug；若你只是改脚本或做 UI 小调整，重复运行 `build.bat` 即可（Ninja 会增量构建）。第一次配置需要几十秒到数分钟，视机器而定。"),
    ("h2", "13.3 手动构建 Release 与 Debug"),
    ("p", "手动构建要先进入 **x64 Native Tools Command Prompt for VS**（从开始菜单打开，具体年份随安装的 Visual Studio 版本而定），让 `cl`、`cmake`、`ninja` 都在 PATH 中；先 `cd` 到源码根目录，再执行下面的命令。普通 PowerShell 里单独运行 `cmd /c VsDevCmd.bat` 不会把编译环境带回父 PowerShell 进程，所以不要用那种方式“初始化”一个普通 PowerShell 窗口。"),
    ("p", "**Release 配置**（输出到 `build\\release\\IntroEngine.exe`）："),
    ("code", "终端 · Release", r"""cmake -S . -B build\release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\release --parallel"""),
    ("p", "**Debug 配置**（输出到 `build\\debug\\IntroEngine.exe`；不要和 Release 共用同一个二进制目录）："),
    ("code", "终端 · Debug", r"""cmake -S . -B build\debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build\debug --parallel"""),
    ("p", "Release 开启优化，体积较小、适合日常使用与发布；Debug 保留调试信息且未优化，体积明显更大，崩溃时更方便挂调试器。两者用同一份源码、相同的 Vulkan 与 glslang 版本构建。仓库的 `.gitignore` 已包含 `/build/`，所以 `build\\release` 与 `build\\debug` 默认不会出现在 `git status` 中；不要把任何构建输出提交到仓库。若你使用别的目录名，请自行忽略或清理。"),
    ("p", "Debug 构建有若干额外的栈与编译器诊断处理：例如项目对 MSVC 编译选项加了 `/utf-8 /W3 /permissive-`，并显式预留 8 MB 栈给未优化场景视口与自测的大栈帧。不要自行删掉这条 `/STACK` 链接选项来“瘦身”，否则 Debug 下自测或场景预览可能栈溢出。"),
    ("h2", "13.4 重新构建、清理与切换配置"),
    ("bullets", [
        "**增量重建**：修改源码后再次执行对应的 `cmake --build build\\release --parallel` 或 `cmake --build build\\debug --parallel`；改 CMakeLists 或着色器也会被重新配置/编译并嵌入。",
        "**彻底重建**：关掉所有 `IntroEngine.exe`，删除你指定的 `build\\release` 或 `build\\debug` 文件夹（核对绝对路径后再删），再执行配置 + 构建命令。不要删除源码的 `shaders\\`、`third_party\\` 或用户项目。",
        "**切换 Release / Debug**：不要只在同一 build 目录传 `-DCMAKE_BUILD_TYPE=Debug` 后直接覆盖；更稳妥的是为两者各用独立目录。`build.bat` 的 `build` 是 Release，可与 `build\\release`、`build\\debug` 并存。",
        "**更新代码后**：`git status` 确认只提交了源码/文档；`build\\`、项目里的 `.intro_build` 通常不应进版本库。",
    ]),
    ("h2", "13.5 构建后的验证顺序"),
    ("p", "每次发布前，至少依次完成下面这些步骤，并把实际结果写进 Release 说明。建议用 PowerShell `Start-Process -Wait -PassThru` 逐个执行，不要让自测/预览相互并发。以下命令可在源码根目录运行的 PowerShell 中直接执行："),
    ("code", "PowerShell · 校验两份构建（串行）", r"""$rel = (Resolve-Path ".\build\release\IntroEngine.exe").Path
$dbg = (Resolve-Path ".\build\debug\IntroEngine.exe").Path
$p = Start-Process $rel -ArgumentList @("--self-test", "$PWD\build\selftest-release") -Wait -PassThru
"Release self-test exit = $($p.ExitCode)"
$p = Start-Process $dbg -ArgumentList @("--self-test", "$PWD\build\selftest-debug") -Wait -PassThru
"Debug self-test exit = $($p.ExitCode)"
$p = Start-Process $rel -ArgumentList @(
    "--preview", "$PWD\build\previews", "--validation"
) -Wait -PassThru
"Release preview exit = $($p.ExitCode)"
Get-Content ".\build\previews\preview-report.txt" -Tail 6"""),
    ("p", "本次编写时的验证结果：Release 与 Debug 均从 v0.1.1 对应源码重新构建并成功链接（已静态链接 MSVC 运行库，体积随源码版本变化）；两份 `--self-test` 各自串行运行，均为 `RESULT PASS`、**各 1494 项 PASS / 0 项 FAIL**。自测包含 v0.1.1 的平面/圆形/圆环、裁切、连接顶点路径、融并共面检查、投影切割的可见面与未切面保留、30° 自动平滑及持久化，也保留“文件 → 打包”文件夹产物、打包后 EXE 直接加载脚本库的无窗口端到端验证、三级脚本日志与虚拟鼠标、脚本删除清理、本文件/继承成员代码提示、聚焦场景重挂载、材质整面板拖放与脚本类型模板。Release 的 `--preview --validation` 不涉及本次网格功能，发布说明以实际运行结果为准。你的硬件/驱动可能让耗时和具体 GPU 统计不同，但 `RESULT PASS` 与退出码 0 应一致。2026-12-27 晚刷新教程截图时又用当前源码重新构建 Release/Debug、串行复跑自测与预览，仍为两个 `RESULT PASS`（各 1494 项 PASS）、预览 `RESULT PASS` 且 `validation errors: 0`；更新后的 ZIP 哈希与大小见 Release 说明。"),
    ("h2", "13.6 发布 v0.1.1 资产与校验"),
    ("p", "本仓库的 Release 标签使用 **v0.1.1**（上一版为 v0.1.0）；每次发布只上传一个 `IntroEngine-v0.1.1-win64.zip`。压缩包内顶层目录为 `IntroEngine-v0.1.1-win64\\`，其中 `IntroEngine-v0.1.1-win64-Release.exe` 与 `IntroEngine-v0.1.1-win64-Debug.exe` 位于根目录，`src\\script\\runtime\\IE.h`、`tutorial.pdf` 与 `LICENSE` 一起打包，保证 `src` 与 EXE 同级。发布说明应写明对应的源码提交、日期、本次变化、Release/Debug 验证结果，以及这个 ZIP 的 SHA-256。"),
    ("code", "PowerShell · 打包 v0.1.1 发布 ZIP 并计算 SHA-256", r'''$stage = ".\build\release-zip\IntroEngine-v0.1.1-win64"
Remove-Item ".\build\release-zip" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item ".\build\IntroEngine-v0.1.1-win64.zip" -Force -ErrorAction SilentlyContinue
New-Item "$stage\src\script\runtime" -ItemType Directory -Force | Out-Null
Copy-Item ".\build\release\IntroEngine.exe" "$stage\IntroEngine-v0.1.1-win64-Release.exe"
Copy-Item ".\build\debug\IntroEngine.exe" "$stage\IntroEngine-v0.1.1-win64-Debug.exe"
Copy-Item ".\src\script\runtime\IE.h" "$stage\src\script\runtime\IE.h"
Copy-Item ".\tutorial.pdf", ".\LICENSE" $stage
Compress-Archive -Path $stage -DestinationPath ".\build\IntroEngine-v0.1.1-win64.zip" -Force
$zip = Get-Item ".\build\IntroEngine-v0.1.1-win64.zip"
$h = Get-FileHash $zip.FullName -Algorithm SHA256
"{0}  {1}  {2} bytes" -f $h.Hash, $zip.Name, $zip.Length"'''),
    ("p", "上传前核对：Assets 中只有一个 `IntroEngine-v0.1.1-win64.zip`，不再单独上传 EXE 或 PDF；压缩包里两个 EXE 位于根目录，`src\\script\\runtime\\IE.h` 与它们同级，并且没有混入 PDB / OBJ 或临时测试文件。GitHub Release 上的资产名会作为下载文件名；下载后的测试应从 Release 页面重新下载 ZIP、解压并从解压目录运行一次，而不是只测本机输出目录。校验哈希时只比较十六进制哈希本身，大小写不敏感；教程正文里的哈希以 Release 页面说明为准。"),
    ("note", "注意", ["发布前不要使用旧的可执行文件冒充新构建：先确认 `git rev-parse --short HEAD` 与版本号，重新构建 Debug 与 Release，再运行自测/预览。发布说明中的哈希必须由**最终要上传的 ZIP** 计算；上传后不要再用别的构建结果替换同名资产而不更新说明。"]),
    ("note", "核对", ["[ ] 能从普通终端运行 `build.bat` 得到 `build\\IntroEngine.exe`。", "[ ] 能在 VS 开发者命令行中用独立目录分别配置并构建 Release 与 Debug。", "[ ] 两个版本都跑过自测且都是 `RESULT PASS`；Release 预览验证错误为 0。", "[ ] 能为最终的 ZIP 计算 SHA-256，并知道 v0.1.1 Release 只用这一个 ZIP 更新说明与同名资产。"]),
    ("h2", "13.7 2026-12-27 的目录重构、语义实现单元与行数统计"),
    ("p", "这次重构没有改业务功能。`src/` 不再直接堆放文件，而是按职责分到以下多级目录；`shaders/` 也按材质、运行器场景/阴影、GPU 阴影和 UI 分组。编译器仍从 `src/` 根目录解析 `#include`，所以源文件使用 `core/...`、`editor/...` 这类路径，而不是旧的平铺文件名。"),
    ("table", ["目录", "内容"], [
        ["`src/app/`、`src/core/`", "程序入口、应用生命周期、托盘；日志、平台封装、公共类型。"],
        ["`src/editor/`", "编辑器布局与窗口；`code/` 放代码编辑器与补全，`workspace/` 放工作区、场景编辑、场景大纲和属性。"],
        ["`src/render/`", "绘图、字体、图标、主题、Vulkan 与 UI 渲染；`gpu/` 放 GPU 场景渲染和 GPU 阴影。"],
        ["`src/scene/`、`src/material/`", "场景数据、历史、材质与贴图；材质图、GPU 求值与材质编辑器。"],
        ["`src/script/`、`src/player/`", "脚本解析/编译与 `runtime/IE.h`；运行时播放器。"],
        ["`src/project/`、`src/ui/`、`src/tests/`", "项目存储与打包；`ui/dialogs/` 对话框、`ui/pages/` 页面；预览与自测。"],
        ["`shaders/material/`、`shaders/shadow/`", "材质计算与阴影可见性计算着色器。"],
        ["`shaders/player/scene/`、`shaders/player/shadow/`、`shaders/ui/`", "运行器场景与阴影着色器；UI 顶点、纯色、文字、图片和背景着色器。"],
    ], [5.0, 11.4], 8.8),
    ("bullets", [
        "**按功能拆分**：把 11 个超过 2000 行的 `.cpp` 按功能拆成 99 个语义命名的实现单元，放在对应模块的 `details/` 下（最大的单元 1,963 行），例如 `code_editor_search.inl`、`editor_workspace_explorer.inl`、`scene_serialization.inl`、`self_test_material_gpu.inl`。入口 `.cpp` 按顺序 `#include` 这些单元；它们共享入口的翻译单元与内部辅助函数，保留了原来的匿名命名空间和静态函数作用域。不要单独编译 `.inl`。",
        "**命名与边界**：单元按文件/标签页、编辑命令、搜索替换、代码补全、渲染、输入、序列化、自测主题等功能划分，每个文件开头用一行说明职责，不再使用 `_partNN` 这类纯序号文件。",
        "**构建入口**：`CMakeLists.txt` 已同步全部独立 `.cpp` 与着色器的子目录路径。以后新增独立 `.cpp` 或着色器时，仍要按新路径登记；只新增或调整 `details/*.inl` 实现单元则不需要单独加入 `target_sources`。",
        "**运行时头文件**：源码构建和官方 ZIP 都在 `src/script/runtime/IE.h`；脚本编译器仍先找构建时源码目录，然后在当前工作目录兼容旧版 `src/runtime/IE.h`，最后回退到新位置。",
    ]),
    ("p", "**总代码行数**（包括空行和注释）：`src/` 191 个文件、107,010 行；`shaders/` 11 个文件、1,688 行；合计 **202 个文件、108,698 行**。统计范围是 `src/` 与 `shaders/` 下的 `.cpp`、`.h`、`.hpp`、`.inl`、`.inc`、`.c`、`.cc`、`.cxx`、`.glsl`、`.vert`、`.frag`、`.comp`，不包含 `build/`、`third_party/`、文档和预览图。最初平铺源码为 108,576 行；本版新增的说明、入口 include 和拆分边界空行使总数变为 108,698 行，逐行对比确认原功能的非空代码保持一致。"),
    ("h2", "13.8 v0.1.1 的网格与交互更新清单"),
    ("bullets", [
        "**基础网格与添加菜单**：新增平面、圆形、圆环三种可编辑网格；圆环仅由闭合 `wireEdges` 构成，没有多边形面，拖动时用线框实时预览。平面子菜单修复为点击展开后保持打开，能稳定选择。",
        "**编辑模式工具**：`K` 裁切（边吸附、中点、X-Ray、折线路径、闭合与确认）、`J` 连接顶点路径；`X/Delete` 删除菜单提供仅删除、融并边、融并面，非共面融并被拒绝。左缘新增对应按钮，快捷键可在个性设置中重绑。",
        "**投影切割**：`P` 或左缘按钮；切割体与目标同时选中，目标为活动物体并进入编辑模式。新增闭合线框（圆环）区域切割与开放线框弦切，清理内部 n-gon 与外部桥接拓扑；目标面自身遮挡测试防止切到背面；未切到的面恢复原多边形和 UV。",
        "**自动平滑着色**：右键菜单新增“自动平滑着色”，默认 30°；角度内的面共享平滑法线，角度外保留锐利边；设置 `autoSmoothAngle` 随 `.iscene` 保存，支持撤销/重做，编辑器和运行器一致。",
        "**其他交互修复**：场景视图方向轴点击更可靠；分隔条拖到边缘时正确环绕；文件树自动刷新、行移动/复制、脚本重挂载、补全、日志/虚拟鼠标与材质拖放等前序功能保留。",
        "**验证与发布**：Debug/Release 都编译，两份无窗口自测各 1494 项通过、0 项失败；v0.1.1 发布资产只含一个 ZIP，说明中记录源码提交、变更、验证与最终 SHA-256。没有修改不相关的 `temp.cpp`、`pathnorm.obj`。",
        "**教程截图与发布包同步**：用 v0.1.1 Release 的 `--preview` 重新截取界面图（包括带“裁切 / 连接顶点 / 投影切割”按钮的新版编辑模式）和 `DemoSpinner` 无窗口运行截帧，更新图 8-1 的说明与正文；重新生成 `tutorial.pdf` 后原位替换 v0.1.1 发布 ZIP 内的同名文档，并同步 Release 说明中的 SHA-256 与大小。",
    ]),
    ("code", "PowerShell · 重新统计源文件、头文件与着色器行数", r'''$ext = @('.cpp','.h','.hpp','.inl','.inc','.c','.cc','.cxx','.glsl','.vert','.frag','.comp')
$files = Get-ChildItem src,shaders -Recurse -File | Where-Object { $_.Extension -in $ext }
$lines = ($files | ForEach-Object { (Get-Content -LiteralPath $_.FullName).Count } | Measure-Object -Sum).Sum
"files=$($files.Count) lines=$lines"'''),
]

# ---------------------------------------------------------------------------
# 第 14 章
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "第 14 章 故障排查与恢复"),
    ("lead", "排查的顺序比猜测更重要。先确认程序处于哪个阶段（启动器、编辑器、脚本编译、运行窗口、GPU 渲染），再看对应的日志或输出抽屉；只要知道退出码，通常能直接缩小到一段代码。"),
    ("h2", "14.1 启动阶段"),
    ("table", ["现象", "优先检查"], [
        ["双击后什么都没有，也没有错误框", "看任务栏与系统托盘是否已有 Intro Engine；首次启动可能稍慢。若都没有，尝试从 PowerShell 用 `Start-Process .\\IntroEngine.exe -PassThru` 启动并看进程是否还在。"],
        ["SmartScreen 阻止启动", "确认下载 URL 是官方 Release、ZIP 大小与 SHA-256 与 Release 说明一致；完整解压后再按“更多信息 → 仍要运行”，不一致就删除重下。"],
        ["提示缺 `vulkan-1.dll` 或 Vulkan 初始化失败", "更新显卡驱动；安装 Vulkan Runtime / SDK。远程桌面或虚拟机需要可用的 Vulkan 设备；看 `%LOCALAPPDATA%\\IntroEngine\\introengine.log` 中设备枚举与错误。"],
        ["启动后窗口大小异常 / 文字太小", "起始页与自绘 UI 使用 DPI 缩放；优先把系统缩放设为 100%～200% 的常见档位并重启引擎。若问题持续，记录 Windows 缩放、分辨率与 GPU 型号。"],
        ["关闭编辑器后窗口不见了", "起始页被隐藏到了系统托盘；点托盘 Intro Engine 图标 →“显示起始页”，或重新启动程序。不是崩溃。"],
    ], [5.3, 11.1], 8.8),
    ("h2", "14.2 脚本编译阶段"),
    ("table", ["输出 / 现象", "原因与处理"], [
        ["`找不到 vswhere.exe` 或 `找不到 Visual Studio C++ 生成工具`", "没有装 Visual Studio C++ 工作负载。安装后重新打开引擎；引擎通过固定位置找 vswhere，不需要你手动配置 PATH。"],
        ["“找不到运行时头文件” / `fatal error C1083: 无法打开包括文件: ...IE.h`", "完整解压官方 ZIP 并从含 `src\\script\\runtime\\IE.h` 与 EXE 的文件夹启动，或把 Release EXE 放进 v0.1.1 源码根目录并从该目录启动（使 `src\\script\\runtime\\IE.h` 在当前工作目录下存在；引擎也兼容旧版 `src\\runtime\\IE.h` 位置）；不要把 EXE 单独移到别处。"],
        ["`error C...` / `error LNK...`", "看编译页第一条错误：通常是 C++ 语法、未包含 `<cmath>`、辅助头路径或自动生成的字段类型不支持。改完源文件 `Ctrl+S`，再编译。"],
        ["编译页提示“默认场景未就绪 / 没有默认相机”", "到“项目 → 项目设置”确认 `defaultScene` 存在，再到目标场景右键 →“场景设置”指定默认相机并保存。"],
        ["挂载后没有脚本卡片", "先确认拖到的是 3D 视口里的物体表面；源文件放在项目内 `Assets\\Scripts` 或由外部拖入复制；打开编译页看解析是否报“没有找到组件类”。外部脚本复制后再拖一次。"],
        ["读的是旧代码 / 旧 DLL", "运行总会重新编译并覆盖 `.intro_build\\IntroScripts.dll`；如果命令直接 `--run`，它不编译，必须先在编辑器执行“运行 → 编译”。关闭进程后删除 `.intro_build` 再重新编译也可作为清理手段。"],
    ], [6.2, 10.2], 8.6),
    ("h2", "14.3 运行阶段"),
    ("p", "看输出抽屉“调试”页或 `.intro_build\\run.log` 第一行确认启动场景；按第 10.4 的退出码表对号处理。退出码 3 是默认相机，退出码 4 是脚本库，退出码 7 是脚本异常。"),
    ("bullets", [
        "**窗口没有出现**：先看是否已有一个运行窗口；若编译失败会阻止启动；若启动失败看调试页。运行窗口可能被编辑器盖住，检查任务栏。",
        "**运行窗口全空或看不到物体**：在编辑器选中默认相机按 `.` 预览，检查相机位置、旋转、FOV/正交大小、裁剪面与背景；确认运行的是默认场景，不是旁边打开的场景。",
        "**脚本不生效**：保存默认场景后再运行；确认物体上脚本卡片里的字段值已按预期修改；确认类名前没有拼写差异。无窗口截帧可用来确认对象是否真的动了。",
        "**按 Esc 不能退出**：这是 v0.1.1 的行为，Esc 交给脚本用；Alt+F4 / 标题栏 X 才是关闭。",
        "**运行窗口卡住/最小化后恢复慢**：先恢复窗口或移动到可见位置；必要时关闭运行窗口重新运行。GPU 驱动异常导致退出码 9 时重启编辑器或电脑，并查看全局日志。",
    ]),
    ("h2", "14.4 材质与画面问题"),
    ("table", ["现象", "处理"], [
        ["材质属性红字“找不到材质文件” / “实时计算失败”", "确认 `.imaterial` 在项目里且路径正确；通过“选择”重新绑定；检查图片纹理引用的文件是否存在、可解码。若只是源文件被移动，重新绑定即可。"],
        ["Mesh Renderer 显示“未指定材质文件”", "这是白色实体材质，不是错误。要上材质就点“选择”或把 `.imaterial` 拖到文件名/按钮上。"],
        ["切到“烘焙”后表面变成 UV 网格预览", "对应的 `Textures\\Baked\\<名称>_BaseColor.png` 尚未生成，或名称不匹配。切回实时计算并烘焙一次，确认文件名前缀与材质名（不含 `.imaterial`）一致；烘焙完成后重新选择烘焙。"],
        ["物体很黑，只有高光，没有灯的感觉", "先确认场景有非零强度灯光；再看灯的世界位置、范围、聚光角度与朝向，是否被父级缩放/旋转带偏。注意导入的材质只是基础色贴图，不会自动包含灯光。"],
        ["预览球正常但场景表面没有法线细节", "v0.1.1 的场景着色不消费切线空间法线/高度贴图；这些通道保留在烘焙输出里。当前外观主要由基础色、平均粗糙度/金属度、平均自发光和几何法线决定。"],
        ["地面网格或编辑辅助出现在预览/截帧", "编辑器视口会画网格、轴、图标与选中描边，运行器和 `--run --headless` 截帧应不画这些。若截帧里有它们，核对截图是不是来自编辑器截屏而不是运行截帧，或确认执行的是 `--run` 而非其他模式。"],
    ], [6.0, 10.4], 8.7),
    ("h2", "14.5 项目与配置恢复"),
    ("steps", [
        "**先关引擎、备份整个项目文件夹。** 不要在编辑器正打开或运行器仍在写入 `.intro_build` 时删除/手工编辑 JSON 或 DLL。",
        "场景改坏：重新打开项目，用场景的 `Ctrl+Z` / `重做历史` 回到保存点；如果已关掉编辑器，检查同目录是否有你备份或版本控制保留的旧 `.iscene`。不要靠猜字段来修复杂 JSON；以能加载的备份为准。",
        "脚本编译产物可疑：关闭运行窗口与编辑器，把项目 `.intro_build` 重命名为 `_intro_build_backup`，重新打开项目，挂载/编译让它重建。此步骤只影响可由源码重建的 DLL、胶水与日志，不会删掉场景/脚本/材质。",
        "界面设置乱了：退出引擎后把 `%APPDATA%\\IntroEngine\\appearance.json`、`shortcuts.json`、`editor_layout.json` 备份并重命名，再打开；引擎会缺省重建。不要在引擎运行时改这些文件。",
        "项目从起始页被移除但仍想找回：如果当时选的是“从列表中移除项目”，磁盘文件仍在原路径，点“文件 → 添加”或用新的起始页重新打开该目录即可；若选的是“从磁盘删除项目”且确认过，则需要从回收站/备份/版本控制恢复。",
    ]),
    ("h2", "14.6 提交问题前的最小信息"),
    ("p", "把下面这些内容打包给维护者，比只发“打不开”有用得多。先删掉或遮盖你不想公开的个人信息、用户名路径和私有项目内容，再在公开 Issue 里附上日志摘录："),
    ("bullets", [
        "版本：`v0.1.1`，下载的是 Release 还是 Debug；如从源码构建，附 `git rev-parse HEAD` 和编译器版本。",
        "环境：Windows 版本、CPU/GPU 型号与驱动版本、显示器缩放比例；是否在远程桌面/虚拟机。",
        "复现步骤：从打开哪个项目、哪一步操作开始，在某个按钮/快捷键后发生；是否每次都能复现。",
        "错误证据：输出抽屉编译页的最后 20 行、`.intro_build\\run.log`、`%LOCALAPPDATA%\\IntroEngine\\introengine.log` 的对应时间片段、退出码；有问题的那一个 `.cpp`、`.iscene` 或 `.imaterial` 最小版本（先备份、去掉私有数据）。",
        "截图/截帧：界面清不清楚、是哪一帧；若是无窗口运行，附截帧 PNG 与是否开启 `--validation`。",
    ]),
    ("h2", "14.7 本版已知限制（避免误报为故障）"),
    ("bullets", [
        "通过“文件 → 打包”可以生成不依赖安装目录的可运行 Windows 文件夹（第 15 章）；但只支持 Windows x64，打包时仍需要本机的 Visual Studio C++ 工具链，且没有内置物理/音频/动画/网络系统。",
        "脚本 `GetComponent` / `GetComponents` 可查询 Transform 和任意自定义脚本组件类（同类多个时任取一个 / 返回全部），但内置灯光、相机、网格和材质还没有脚本类型；自定义脚本不能在属性面板外提供任意控件，也不能直接改变材质图和相机参数。",
        "菜单“文件 → 打开 / 另存为”、“编辑 → 搜索”是占位；编辑器中没有全局搜索对话框。",
        "区域光没有阴影并固定为烘焙模式；法线/高度等材质通道在 v0.1.1 运行器中尚未逐像素消费。",
        "只提供 Windows x64 构建；界面、文档与编译诊断主要为中文，不承诺跨平台运行。",
    ]),
    ("note", "小结", ["先定位是**启动器、场景编辑、脚本编译、运行还是 GPU** 哪一段，再沿输出和退出码查。关掉进程、备份项目、按日志说话；不要用删除用户项目或全局配置的方式做第一步尝试。"]),
]

# ---------------------------------------------------------------------------
# 第 15 章
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "第 15 章 打包：生成可直接运行的 Windows 文件夹"),
    ("lead", "写完场景、材质和 C++ 组件之后，交付给别人时不需要把整个源码工程或编辑器安装目录一起发过去。“文件 → 打包”会重新编译默认场景的脚本，并把项目文件、脚本库和一份引擎 EXE 放进同一个可运行文件夹；把整个文件夹复制到另一台 Windows 10/11 x64 电脑即可运行。它不再生成“追加归档、启动时自解压”的单文件 EXE。"),
    ("h2", "15.1 打包前检查"),
    ("bullets", [
        "**默认场景与默认相机**：打包运行的是 `project.intro` 的 `defaultScene`；该场景必须存在并设置了默认相机，否则打包窗口会直接报错，不会写输出文件夹。",
        "**保存修改**：点击“文件 → 打包”时，引擎会先保存所有已打开且未保存的场景和代码文件；但你仍应确认脚本没有编译错误。",
        "**项目内资源**：只有项目文件夹里的文件会被复制。场景或材质中引用项目外部的绝对路径资源（例如从桌面选择的图片）不会被复制；请先把它们放进项目文件夹并改用相对路径。",
        "**脚本编译环境**：打包和编辑器里的“运行 → 编译”一样，需要本机装有 Visual Studio C++ 工具链；生成的脚本库已经静态链接运行库，分发出的玩家电脑不需要它。",
        "**不要只拷 EXE**：输出是一个文件夹；其中的 `.intro_packaged`、`project.intro`、`Assets` 与 `.intro_build\\IntroScripts.dll` 都是运行所必需的。",
    ]),
    ("h2", "15.2 打开打包窗口并生成文件夹"),
    ("steps", [
        "在编辑器菜单栏点击 **文件 → 打包**（当前没有绑定快捷键）。窗口标题为“打包”。",
        "窗口上方的“选择平台”列表目前只有 **Windows** 一项：左边是四格 Windows 图标，右边是名称和“Windows 10 / 11 · x64 桌面程序”说明，选中项有蓝色描边与勾选标记。列表下方是“打包”按钮。",
        "点击 **打包**（或按 Enter）。窗口会显示旋转指示和当前步骤：正在编译脚本、正在复制项目文件到 `build\\<项目名>` 等。此时再次点击不会重复开始任务。",
        "等待窗口显示“打包成功”。输出是项目文件夹下的 `build\\<项目名>\\` 文件夹。项目名优先取 `project.intro` 的 `name`，没有时取项目文件夹名；中文名会保留，Windows 文件名非法字符会替换为下划线。",
        "确认输出文件夹结构至少包含下面的文件，然后复制整个 `build\\<项目名>\\` 文件夹。重复打包会整体替换这个同名文件夹，旧的多余文件不会残留。若其中的 EXE 正在运行，替换会失败，先关闭它再试。",
    ]),
    ("code", "text · 打包输出文件夹", r"""build\MyGame\
    MyGame.exe                     ← 当前引擎 EXE 的副本，同时充当播放器
    .intro_packaged                ← 文件夹打包标记（运行所必需）
    project.intro
    Assets\
        Scenes\Main.iscene
        Scripts\...
        Materials\...
    .intro_build\
        IntroScripts.dll           ← 打包时重新编译的脚本库
"""),
    ("figure", "package-dialog.png", "图 15-1　“文件 → 打包”窗口：上方是 Windows 平台选项卡（左侧图标、右侧文字），下方是“打包”按钮；再往下是尚未打包时的说明与输出位置。", 14.2),
    ("p", "打包期间窗口不会卡住，编辑器仍可操作；只有关闭打包窗口时才会等待后台打包结束。成功后窗口会显示相对路径 `build\\<项目名>\\<项目名>.exe` 和完整路径；下次打包会整体替换同名文件夹（如果其中的 EXE 没有运行）。"),
    ("h2", "15.3 打包产物里有什么"),
    ("table", ["组成", "说明"], [
        ["引擎可执行文件", "当前运行的 `IntroEngine.exe` 的副本，名为 `<项目名>.exe`，包含 Vulkan 渲染、UI、播放器、字体与内嵌着色器；已用 `/MT` 静态链接 MSVC 运行库。它仍内含编辑器代码，但同目录的标记会让它按播放器模式启动。"],
        ["项目文件", "项目文件夹内除顶层 `build`、`.intro_build`、`.git`、`.vs` 之外的文件和子文件夹（`project.intro`、`Assets` 等）按原相对路径复制，不再打进归档。需要放在项目目录内的资源才会被复制。"],
        ["脚本库", "打包时用 `cl /LD /O2 /MT` 重新编译默认场景挂载的脚本，生成 `.intro_build\\IntroScripts.dll` 并直接复制到输出文件夹；它同样不依赖 VC++ 运行库。"],
        ["文件夹标记", "输出根目录下的 `.intro_packaged`。引擎启动时检查“EXE 同目录有该标记且有 `project.intro`”，就把这个目录当作项目根进入播放器路径。没有标记的普通编辑器 EXE 仍打开起始页 / 编辑器。"],
    ], [3.4, 13.0], 8.8),
    ("p", "因此分发时复制整个 `<项目名>\\` 文件夹。目标电脑需要 Windows 10/11 x64 和支持 Vulkan 的显卡驱动（系统里的 `vulkan-1.dll`）；不需要安装 Visual C++ Redistributable、Vulkan SDK、Python 或 .NET，也不需要原项目源码。输出文件夹里**没有**追加到 EXE 的归档、`IEPK` 头、`IEPKG001` 尾部索引或启动解包目录。"),
    ("h2", "15.4 在新电脑上运行打包的文件夹"),
    ("p", "把整个 `build\\<项目名>\\` 文件夹复制到另一台 Windows 10/11 x64 电脑的可写目录（例如桌面或 `D:\\Games\\`，不要放在只读的 `Program Files` 下），双击其中的 `<项目名>.exe`。引擎直接以 EXE 所在文件夹为项目根，加载同目录的默认场景、默认相机与 `.intro_build\\IntroScripts.dll`，然后打开运行窗口。没有解包步骤，也不会在 `%LOCALAPPDATA%` 创建缓存；窗口标题中的项目目录名就是输出文件夹里的项目名。"),
    ("p", "运行日志在打包文件夹自己的 `.intro_build\\run.log`。如果误删了 `.intro_packaged` 或 `project.intro`，EXE 会按普通编辑器 EXE 启动（缺 `project.intro` 而仍有标记时则报“打包目录缺少 project.intro”），所以不要单独只拷 EXE，也不要移动或改名这几个文件。"),
    ("code", "PowerShell · 无窗口验证打包结果", r"""# 在 build\MyGame\ 的上一级（或任意目录，路径写完整）：
Start-Process ".\build\MyGame\MyGame.exe" -ArgumentList @("--headless", "--run-frames", "3") -Wait -PassThru
# 退出码 0 表示直接加载脚本库并渲染 3 帧成功
Get-Content ".\build\MyGame\.intro_build\run.log" -Tail 20"""),
    ("note", "提示", ["打包后的 EXE 仍可接受 `--headless`、`--run-frames N`、`--run-capture 文件.png`、`--validation` 参数用于自动验证；带 `--run <项目>`、`--self-test`、`--preview` 等显式编辑器参数时，则按原来的编辑器模式运行。", "打包文件夹应放在可写位置（运行日志写在它的 `.intro_build\\run.log`）。删除整个打包文件夹不会影响源项目，重新打包即可再生成。"]),
    ("h2", "15.5 常见问题"),
    ("table", ["现象", "原因与处理"], [
        ["点击“打包”后显示“项目没有默认场景”或“没有默认相机”", "在“项目 → 项目设置”确认默认场景，并在场景设置中指定默认相机后重试。"],
        ["显示脚本编译失败", "上方一行是 MSVC 的第一条错误。修正 `.cpp` 后保存再点“打包”；输出抽屉的编译页有完整诊断。"],
        ["显示“无法覆盖 build\\<项目名>：文件正在运行或被占用”", "关闭仍在运行的旧 `build\\<项目名>\\<项目名>.exe`（或占用该文件夹的程序、预览窗口、杀毒扫描）后重试；也可以先重命名或移除旧文件夹。"],
        ["双击打包后的 EXE 却打开了编辑器 / 起始页", "同目录的 `.intro_packaged` 或 `project.intro` 被删除或改名，或你启动的是原始 `IntroEngine.exe`。重新复制完整的打包文件夹；不要只拷贝 EXE。"],
        ["新电脑上提示缺 `vulkan-1.dll` 或 Vulkan 初始化失败", "更新显卡驱动到带 Vulkan Runtime 的版本；虚拟机或远程桌面需要可用的 Vulkan 设备。"],
        ["运行时缺少某张贴图 / 材质变成洋红", "它可能引用了项目外的绝对路径。把图片放进项目目录后重新选择并重新打包，并带上整个输出文件夹。"],
        ["杀毒软件或 SmartScreen 拦截新 EXE", "检查文件来源与哈希；这是未签名的引擎 EXE 副本的常见提示，可选择“更多信息 → 仍要运行”。"],
    ], [6.0, 10.4], 8.6),
    ("note", "小结", ["打包的最小闭环：**保存项目 → 文件 → 打包 → 选择 Windows → 打包 → 复制整个 build\\<项目名>\\ 文件夹到新电脑 → 运行其中的 <项目名>.exe**。它不再是单文件自解压 EXE；带 C++ 组件的项目要确保打包时脚本能编译通过。"]),
]

# ---------------------------------------------------------------------------
# 附录 A
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "附录 A 默认快捷键速查"),
    ("lead", "下表是 v0.1.1 的默认绑定；你可以在“个性设置”里重绑，界面会显示当前值。数字小键盘按键标为“小键盘 N”，主键盘数字标为普通数字。`Ctrl+O`、`Ctrl+Shift+S`（全局菜单另存为）、`Ctrl+Shift+P` 等虽出现在快捷键列表，但对应菜单是占位，见第 4 章。"),
    ("table", ["编辑器", "默认键", "说明"], [
        ["添加", "`Ctrl+T`", "打开场景/脚本/材质添加窗口。"],
        ["保存", "`Ctrl+S`", "保存当前代码标签，否则保存当前场景；材质图自动保存。"],
        ["编译 / 运行", "`Ctrl+Shift+B` / `Ctrl+F5`", "针对默认场景；运行会先重新编译。"],
        ["撤销 / 重做", "`Ctrl+Z` / `Ctrl+Y`", "作用于当前场景或材质面板的历史。"],
        ["个性设置", "`Ctrl+,`", "打开主题与快捷键设置窗口。"],
    ], [3.3, 3.1, 10.0], 9.0),
    ("table", ["文件资源管理器", "默认键", "说明"], [
        ["新建文件 / 新建文件夹", "`Ctrl+Alt+N` / `Ctrl+Alt+M`", "在当前聚焦目录行内创建。"],
        ["复制 / 剪切 / 粘贴", "`Ctrl+C` / `Ctrl+X` / `Ctrl+V`", "内部与 Windows 文件资源管理器之间可用，重名自动编号。"],
        ["全选", "`Ctrl+A`", "选择当前可见的全部文件和文件夹。"],
        ["重命名 / 删除", "`F2` / `Delete`", "`Delete` 到回收站；`Shift+Delete` 永久删除并警告。"],
    ], [4.1, 3.7, 8.6], 9.0),
    ("table", ["代码编辑器", "默认键", "说明"], [
        ["切换标签 / 关闭标签", "`Ctrl+Tab` / `Ctrl+Shift+Tab`；`Ctrl+W`", "标签过多时循环切换；有未保存内容先询问。"],
        ["查找 / 替换 / 跳转行 / 注释", "`Ctrl+F` / `Ctrl+H` / `Ctrl+G` / `Ctrl+/`", "支持正则与分组替换；跳转行输入行号；Ctrl+/ 切换当前行或选区行注释。"],
        ["保存 / 保存全部", "`Ctrl+S` / `Ctrl+Shift+S`", "仅在代码编辑器上下文保存全部标签。"],
    ], [4.4, 5.2, 6.8], 9.0),
    ("table", ["场景编辑器与场景大纲", "默认键", "说明"], [
        ["观察与标准视图", "中键旋转 / `Shift`+中键平移 / 滚轮缩放；小键盘 `1/3/7` 及 Ctrl 反向视图，`4/6/8/2` 旋转，`5` 透视/正交，`+/-` 缩放", "触控板双指可旋转，Shift 平移，Ctrl 缩放；观察不改变场景物体。"],
        ["复位观察 / 相机预览", "`Home` 或小键盘 `.` / 主键盘 `.`", "选中带 Camera 的物体后按主键盘句点进入/退出预览。"],
        ["飞行导航", "按住 Shift 再按反引号键", "视口内 WASD 移动、Q/E 升降；左键/Enter 确认，Esc/右键取消。"],
        ["移动 / 旋转 / 缩放", "`G` / `R` / `S`", "物体模式作用于所选物体；E 挤出、D 细分在编辑模式使用。"],
        ["添加物体 / 新建集合", "`Ctrl+Alt+N` / `Ctrl+Alt+M`", "场景大纲中作用于当前集合。"],
    ], [4.5, 5.2, 6.7], 8.8),
    ("table", ["编辑模式", "默认键", "说明"], [
        ["进出编辑模式 / 退出到物体模式", "`Tab`", "只有当前物体有非空 Mesh 时能进入。"],
        ["选择模式与全选", "`1` 顶点 / `2` 边 / `3` 面；`A` 全选、`Alt+A` 取消、`Alt+I` 反选", "切换模式会尽量保留并转换已有选择；全选等作用于当前模式的元素。"],
        ["移动 / 旋转 / 缩放 / 挤出 / 细分", "`G` / `R` / `S` / `E` / `D`", "按 X/Y/Z 约束世界轴，数字键输入精确值，Enter/左键确认，Esc/右键取消。"],
        ["裁切 / 连接顶点路径 / 投影切割", "`K` / `J` / `P`", "裁切时单击落点、Enter/空格/双击确认、Esc 取消，`V` 切换 X-Ray；连接顶点需选中同一面边界上的两个点；投影切割先选中切割体和目标物体。"],
        ["删除 / 融并菜单", "`Delete` 或 `X`", "菜单可选择只删除所选元素，或融并共面的边/面；融并面不会合并弯折面。"],
        ["删除选中网格元素", "`Delete` 或 `X`", "不能用于删除场景物体。"],
    ], [4.2, 4.3, 7.9], 8.9),
    ("table", ["UV 材质模式", "默认键", "说明"], [
        ["分配面材质（鼠标在 3D 视口）", "主键盘 `1`–`9`", "对应前九个 Mesh Renderer；选中面与槽的顺序以面板为准。"],
        ["UV 选择模式（鼠标在 UV 编辑器）", "`1` / `2` / `3`", "切换 UV 顶点 / 边 / 面选择，不分配材质。"],
        ["UV 全选 / 取消 / 反选", "`A` / `Alt+A` / `Alt+I`", "作用于当前活动渲染器的可见 UV 元素。"],
        ["移动 / 旋转 / 缩放 UV", "`G` / `R` / `S`", "X/Y 约束 U/V 方向，数字输入精确增量，Enter/左键确认，Esc/右键取消。"],
        ["UV 重置 / 适配 / 旋转 90°", "底部按钮", "重置 UV、适配 0–1、旋转 90°；均在 UV 面板下部。"],
    ], [5.3, 3.6, 7.5], 8.8),
    ("table", ["材质编辑器", "默认键", "说明"], [
        ["添加节点", "`Shift+A` 或空白处右键", "在指针附近或画布中央添加。"],
        ["移动画布 / 缩放", "中键拖动或空格+左键；滚轮", "“适应画布”自动居中；缩放以指针为中心。"],
        ["删除节点或连线", "`Delete` / `Backspace`", "材质输出节点不能删除。"],
        ["撤销 / 重做", "`Ctrl+Z` / `Ctrl+Y`", "材质面板独立 64 步快照历史；每次编辑自动保存。"],
    ], [4.3, 4.4, 7.7], 8.9),
]

# ---------------------------------------------------------------------------
# 附录 B
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "附录 B 项目文件格式速查"),
    ("lead", "这一节帮助你认路和排查，不是鼓励手工编辑。`.intro`、`.iscene`、`.imaterial` 都是 JSON；任何手工编辑前先退出编辑器并备份整个项目。"),
    ("h2", "B.1 project.intro"),
    ("p", "项目元数据位于项目根目录。以下字段名来自实际模板；`id`、`created` 每次创建不同，`name`、`template`、默认场景路径是常用检查点："),
    ("code", "JSON · HelloIntro/project.intro（字段示例）", r"""{
  "engine": "Intro Engine",
  "engineVersion": "0.1.0",
  "formatVersion": 1,
  "id": "创建时生成的项目 ID",
  "name": "HelloIntro",
  "created": "创建时的 ISO 时间",
  "template": "empty",
  "defaultScene": "Assets/Scenes/Main.iscene"
}"""),
    ("h2", "B.2 Main.iscene"),
    ("p", "场景的顶层通常包含 `collections`、`objects`、`rootCollection`、`version`，以及可能的 `defaultCamera`、`cameraDefaults`、`editorCamera`；集合保存 `id`、`name`、`parent`，物体保存 `id`、`name`、`collection`、`type`、`components`、`transform`，还可能有 `parent`、`parentInverse`、`children`、`mesh`、`meshRenderers`、`light`、`camera`、`scripts`。"),
    ("table", ["字段", "内容 / 用途"], [
        ["`components`", "规范顺序为 `Transform`，后接可选 `Mesh`、任意多个 `MeshRenderer`、`Light`、`Camera`。旧文件读取时会被修复/升级。"],
        ["`mesh`", "`vertices`（局部坐标）、`polygons`（每个多边形是一圈顶点索引）、`uvs`（逐角点 UV）；可能含 `edges` 与 `smoothShading`。球体是 960 个真实三角面。"],
        ["`meshRenderers`", "数组，每项有 `id`（编号）、`materialFile`（空字符串 = 白色实体）、`materialMode`（`Realtime` / `Baked`）、`faces`（负责的多边形索引）。旧版单数 `meshRenderer` 会升级为数组第一项。"],
        ["`camera`", "`clearFlags`、`backgroundColor`、`projection`、`fieldOfView`、`orthographicSize`、`nearClipPlane`、`farClipPlane`、`rect`（x/y/width/height）、`depth`、`renderingPath`、`allowHDR`、`allowMSAA`、`occlusionCulling`。"],
        ["`light`", "`type`（Directional / Point / Spot / Area）、`mode`（Realtime / Mixed / Baked）、颜色、强度、间接乘数、范围、聚光内外角、区域光形状/尺寸、阴影类型/强度/偏移/法线偏移/近裁剪面等，名称沿用 Unity。"],
        ["`scripts`", "每项 `{ \"class\": \"类名\", \"path\": \"Assets/Scripts/X.cpp\", \"fields\": { 参数名: 值 } }`；字段值来自属性面板保存。"],
        ["`defaultCamera` / `editorCamera`", "场景显式默认相机物体 ID / 编辑器观察视角（位置、方向、距离、俯仰、偏航、透视）。观察视角与运行相机不是一回事。"],
    ], [4.1, 12.3], 8.5),
    ("h2", "B.3 .imaterial 与生成目录"),
    ("p", "`.imaterial` 保存节点图：节点类型、位置、参数、节点间连线、色标与图片路径；节点拓扑、参数在编辑器每次提交后自动写回。你不需要记住其内部字段，若材质无法解析，重新从“文件 → 添加 → 材质”创建并复制有问题的节点/参数通常比手工改 JSON 稳定。"),
    ("table", ["生成物", "含义 / 是否可删"], [
        ["`.intro_build/generated_components.cpp`、`.obj`、`IntroScripts.dll`", "由当前默认场景挂载的脚本生成和编译；可由“运行 → 编译”重建。不要把它当作脚本源码备份。"],
        ["`.intro_build/run.log`", "最近一次运行器日志，每次运行覆盖；可用于定位启动场景、组件挂载与退出码。"],
        ["`Textures/Baked/<材质名>_BaseColor.png` 等", "材质烘焙输出；删除后重新烘焙即可。绑定“烘焙”模式前确认 BaseColor 存在。"],
        ["`%APPDATA%/IntroEngine/projects.json`、`shortcuts.json`、`editor_layout.json`、`appearance.json`", "用户级配置，不在项目目录里。备份项目时应一并考虑可选的快捷键/布局，但不是必需。"],
    ], [7.5, 8.9], 8.7),
]

# ---------------------------------------------------------------------------
# 附录 C
# ---------------------------------------------------------------------------
MORE_BLOCKS += [
    ("h1", "附录 C 完成后的自检与继续扩展"),
    ("lead", "把下面这份清单当作一次完整的验收。每勾选一项，你都应能在磁盘上指出对应文件、在编辑器里重新打开并看到结果。"),
    ("h2", "C.1 端到端验收清单"),
    ("steps", [
        "从 GitHub Releases 的 v0.1.1 页面下载唯一的 `IntroEngine-v0.1.1-win64.zip`；SHA-256 校验通过，完整解压后从解压目录的 Release EXE 正常打开启动器。",
        "创建 `HelloIntro`；磁盘上有 `project.intro`、`Assets\\Scenes\\Main.iscene`、`Assets\\Materials`、`Assets\\Scripts`；起始页点击名称能进入编辑器。",
        "在 `Main.iscene` 添加点光源，设置颜色/强度/范围/软阴影；选中相机按 `.` 检查构图；保存后运行看到物体与灯光。",
        "创建 `PracticeCopper`，调整噪波与颜色渐变，实时预览正常；完成至少 BaseColor 烘焙并绑定到正方体 Mesh Renderer；切换“实时计算 / 烘焙”时能解释正常或回退现象。",
        "进入编辑模式挤出正方体一面并细分；添加第二个 Mesh Renderer、绑定另一材质，在 UV 材质模式中选中部分面按数字键分配，撤销重做后保存重开仍保留。",
        "创建 `DemoSpinner.cpp`、挂到正方体，编译成功 1 个组件类；运行中每秒旋转约 90°，按住空格沿上方向上升；运行窗口用 Alt+F4 关闭并返回退出码 0。",
        "用 `--run ... --headless --run-frames 60 --run-capture ...` 得到 PNG；读 `run.log` 确认加载 1 个组件类并挂载 `DemoSpinner`。",
        "使用 `build.bat` 构建 Release；用 VS 开发者命令行在独立目录构建 Debug；分别串行运行自测且都通过，Release 预览验证无错误。",
    ]),
    ("h2", "C.2 接下来可以练什么"),
    ("bullets", [
        "**做一个三物体转盘场景**：在 `Main.iscene` 里放一个大正方体做底座、两个球体，能分别控制旋转或移动的多个组件。",
"**打磨可调组件**：给物体添加 `IE_FIELD float frequency` 与 `IE_FIELD float amplitude`（`IE_FIELD` 让它们成为属性面板参数），在 `Update` 里用 `std::sin` 和 `deltaTime` 实现升降；把参数改成 UI 里可直接调的实验值。记住“字段类型简单、默认值简单、按时间步进”三个原则。",
        "**建立保存与版本习惯**：场景、材质、脚本分别 `Ctrl+S` 或自动保存；复制整个项目目录到备份位置；如果使用 Git，至少要跟踪 `project.intro`、`Assets/`，不要提交 `.intro_build` 或 `Textures/Baked` 的临时输出（除非你明确需要）。",
        "**做对比实验**：对同一个正方体保存两份材质（实时计算 vs 烘焙），比较运行截帧；对软/硬阴影、平滑/平直着色也各跑一次，保留截图与参数。",
    ]),
    ("h2", "C.3 文档与资源"),
    ("p", "仓库的 `README.md` 是功能最全的参考，涵盖本教程没有逐项展开的菜单动画、UV 细节、文件操作边界与实现说明；源码位于同仓库的 `src/`、`shaders/` 与 `third_party/`。遇到界面行为和描述不一致时，以当前源码与实际 Release 资产为准，并在备份项目的前提下记录复现步骤。"),
    ("p", "本教程中的界面图是在 2026-12-27 用 v0.1.1 Release 的 `--preview` 无窗口模式重新截取的：图 8-1 已显示当前的“裁切 / 连接顶点 / 投影切割”按钮和底部快捷键提示；运行截帧则由教程示例 `DemoSpinner` 以 `--run --headless --run-frames 60 --run-capture` 重新生成。它们不是从网络复制的旧版本界面。由于预览场景使用样例数据（如 `shapes.iscene`、烤铜釉等），图中的文件名、灯光/物体数量和材质名不要求与 `HelloIntro` 一一对应；请把它们当作功能区位置和操作效果的参考。"),
    ("note", "小结", ["你已经走完从 Release 下载到可重复构建与验证的闭环。后续最有价值的练习不是继续加按钮，而是把一个小组件、一个材质和一段启动流程做得可复现：保存、复跑、对比、留下日志。"]),
]
