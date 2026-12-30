# Web 打包

`文件 → 打包 → Web` 会生成 `build/web/`，它是一个纯静态前端，不需要服务器端程序：

| 文件 | 用途 |
| --- | --- |
| `index.html` | 页面入口，直接双击可以运行；也可以把整个 `build/web/` 上传到任意静态托管 |
| `runtime.js` | WebGPU 渲染、输入、场景编辑接口桥接、静态资源内嵌 |
| `scripts.wasm` | 项目里的 C++ 脚本与 Web 脚本桥接编译后的 WebAssembly（WASI reactor） |
| `scripts_data.js` | `scripts.wasm` 的内嵌副本，让页面在 `file://` 下也能启动 |
| `project_data.js` | 默认场景和项目元数据 |
| `styles.css` | 简洁的播放界面样式 |

Windows x64 的输出同时改成了 `build/win64/`（`<项目名>.exe` 加项目文件和脚本库）。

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

## 运行时

- 图形 API 使用 **WebGPU**：GPU 顶点/索引数据驻留在显存，逐对象 uniform、深度缓冲
  和 WebGPU 管线负责绘制；不是 Canvas 2D 或软件光栅化。
- C++ 组件通过 `IE::Component` 编译为 WebAssembly，`Start`、`Update`、
  `FixedUpdate`、`Destroy`、`GetComponent<T>`、`GetComponents<T>` 与
  `IE_FIELD` 参数都可用。热路径（按键、鼠标、脚本时钟）用数值调用，避免逐帧 JSON
  序列化。
- 浏览器桥接支持 `IE::Time`、`IE::Input`、`IE::Debug`、Transform，
  `IE::Scene` / `IE::GameObject` 的对象、层级、Transform、内建组件和常用字段
  （Transform、Mesh、MeshRenderer、Light、Camera）以及运行时脚本字段读写。
  平台专属的物理、音频、窗口、动作剪辑和 UI 交互接口在浏览器端保持安全空操作，
  不会导致脚本崩溃；需要这些能力的项目应继续使用 Windows 包。
- 页面用内嵌的 `scripts_data.js` 启动，因此既能部署到静态站点，也能从
  `file://` 直接打开；WebGPU 本身仍要求浏览器支持（Chrome / Edge 113+）。
- 视口操作：拖动旋转、滚轮缩放、`R` 重置相机、`F` 全屏。“操作”按钮里有说明。

打包成功后的组件选择器搜索框固定在面板底部，支持鼠标选字、拖选、双击选词、
`Ctrl+A/C/X/V`、方向键、`Home/End`、`Delete` 和每面板独立的
`Ctrl+Z/Ctrl+Y` 撤销/重做。
