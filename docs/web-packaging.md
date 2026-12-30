# Web 打包

`文件 → 打包 → Web` 会生成 `build/web/`。它是 Windows 独立运行窗口的浏览器版本：
直接运行项目默认场景，执行同一套 C++ 组件、物理、动作、UI、音频和窗口 API，
不是在网页里预览场景。

| 文件 | 用途 |
| --- | --- |
| `index.html` | 页面入口，直接双击可以运行；也可以把整个 `build/web/` 上传到任意静态托管 |
| `runtime.js` | 播放器主循环、脚本宿主桥接、输入、音频、窗口、物理/动作播放 |
| `scene_core.js` | 场景模型、矩阵与材质节点图计算 |
| `renderer.js` | WebGPU 场景渲染器、材质贴图与阴影 |
| `ui_runtime.js` | 运行时 UI 面板/控件与输入交互 |
| `scripts.wasm` | 项目 C++ 组件与 Web 脚本桥接编译后的 WebAssembly（WASI reactor） |
| `runtime.wasm` | 由同一份 `physics_world.h` / `scene_action.cpp` 编译的物理与动作运行时 |
| `scripts_data.js` / `project_data.js` | `file://` 启动所需的内嵌脚本、运行时、场景与项目资源 |
| `styles.css` | 全屏播放画布与启动画面样式 |

Windows x64 的输出同时是 `build/win64/`（`<项目名>.exe` 加项目文件和脚本库）。

## 浏览器运行时覆盖的功能

- **场景渲染**：WebGPU 顶点/深度/颜色管线；每个 Mesh Renderer 独立材质与
  BaseColor 贴图；实时材质节点图在浏览器中求值（Noise、Voronoi、Wave、Checker、
  ColorRamp、Mix、Math、Image、Bump、Principled 等节点）；烘焙材质贴图；平面/
  平滑着色；方向光、点光、聚光灯、区域光；硬阴影和软阴影（点光六面阴影）。
- **C++ 脚本**：`Start` / `Update` / `FixedUpdate` / `Destroy`、碰撞与触发回调、
  `GetComponent` / `GetComponents`、`IE_FIELD` 参数、`IE::Time`、`IE::Input`、
  `IE::Debug`、`IE::Scene` / `GameObject`、Transform、Mesh、MeshRenderer、Light、
  Camera、Collider、Rigidbody、UI 组件、Action 播放与 Audio/Window API。
- **物理**：与 Windows 播放器相同的刚体、盒/胶囊/Auto 碰撞体、重力、摩擦、弹性、
  力/冲量、碰撞与触发事件、Rigidbody 自动补帧。
- **动作**：与 Windows 播放器相同的动作曲线、对象/子树/集合播放与停止。
- **运行时 UI**：HUD 与世界空间面板、按钮、复选框、滑动条、输入框、文本、图片；
  支持鼠标点击、拖动、键盘输入、占位符、密码、多行和值显示。
- **音频**：WebAudio 播放项目内嵌的 WAV/MP3 等浏览器可解码音频，支持播放、停止、
  暂停、恢复、循环、音量和定位。
- **窗口**：脚本可查询/设置尺寸、位置、标题、全屏和标题栏状态，`Application::Quit`
  会结束播放并显示结束画面。浏览器无法被脚本强制改变操作系统窗口位置，因此
  尺寸/位置由播放器维护为虚拟窗口并等比缩放显示；全屏和标题会同时应用到页面。

## 工具链

Web 打包需要：

- LLVM 22 的 `clang++`（在 PATH 中，或用 `INTRO_CLANGXX` 指定）
- `tools/wasi-sysroot` 里的 WASI libc++ sysroot

在新机器上先执行一次：

```powershell
powershell -ExecutionPolicy Bypass -File tools\web\setup_toolchain.ps1
```

它会通过 npm 安装约 30 MB 的 `wasi-sysroot-wasm32-wasip1@0.1.1`，并把
`node_modules` 保持在本仓库的 `.gitignore` 中。安装/编译过程都使用隐藏进程，不会
弹出控制台窗口。

## 浏览器限制

- WebGPU 要求 Chrome / Edge 113+ 或支持 WebGPU 的浏览器。
- 浏览器通常要求用户先点击或按键后才允许播放音频；脚本调用 `IE::Audio::Play`
  会立即更新播放状态，音频上下文在第一次用户操作后恢复。
- 全屏 API 也要求用户手势；未授权时虚拟全屏状态仍会切换，但浏览器窗口不会真正
  进入全屏。
- 浏览器只能解码其支持的音频格式；不支持的编码会返回播放失败。
- 文件访问通过打包时内嵌的项目资源完成；浏览器包不提供编辑器、脚本动态编译或
  任意磁盘文件写入。
