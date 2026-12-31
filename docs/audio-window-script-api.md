# 音频与窗口脚本 API

运行时版本：`IE::kScriptApiVersion == 12`。该版本的脚本 API 位于 `IE::Audio`、
`IE::Window` 和 `IE::Application`，旧脚本库需要重新编译。

## 音频

`IE::Audio` 在运行窗口中同时只播放一个声音；再次 `Play` 会停止并替换当前声音。
相对路径以项目根目录为基准，也支持绝对路径。支持 WAV、MP3、WMA、ASF、MIDI
（`.mid` / `.midi` / `.rmi`）。隐藏验证模式不会打开音频设备，只推进相同的播放状态。

```cpp
class AmbientSound : public IE::Component {
public:
    void Start() {
        if (!IE::Audio::Play("Assets/Audio/ambient.wav", true, 0.6f)) {
            IE::Debug::Warn("音频文件缺失或格式不支持");
        }
    }

    void Update() {
        if (IE::Input::GetKeyDown(IE::KeyCode::M)) {
            if (IE::Audio::IsPlaying()) {
                IE::Audio::Pause();
            } else if (IE::Audio::IsPaused()) {
                IE::Audio::Resume();
            }
        }
        if (IE::Input::GetKeyDown(IE::KeyCode::N)) {
            IE::Audio::PlayOneShot("Assets/Audio/click.wav", 0.8f);
        }
    }

    void Destroy() {
        IE::Audio::Stop();
    }
};
```

| API | 说明 |
|---|---|
| `bool Play(const std::string& path, bool loop = false, float volume = 1.0f)` | 播放声音。`loop` 为循环开关，`volume` 钳制到 `[0, 1]`。路径不存在、扩展名不支持或启动失败时返回 `false`。 |
| `bool Play(const std::string& path, float volume)` | 非循环、指定音量播放的快捷重载。 |
| `bool PlayOneShot(const std::string& path, float volume = 1.0f)` | 同非循环 `Play`（当前实现仍是单声道播放）。 |
| `void Stop()` / `StopAll()` | 停止并卸载当前声音。 |
| `bool Pause()` / `bool Resume()` | 暂停 / 从暂停位置继续；当前状态不允许时返回 `false`。 |
| `bool IsPlaying()` / `bool IsPaused()` | 是否正在播放 / 是否处于暂停状态。暂停时 `IsPlaying()` 为 `false`。 |
| `bool SetVolume(float volume)` / `float GetVolume()` | 设置 / 读取播放音量。非有限值（NaN、无穷）返回 `false`，其余值钳制到 `[0, 1]`。`SetMasterVolume` / `GetMasterVolume` 为同义接口。 |
| `float GetDuration()` / `float GetPosition()` | 当前声音总时长 / 播放位置（秒）。停止后时长为 0。 |
| `bool SetPosition(float seconds)` / `bool Seek(float seconds)` | 跳转到指定秒数，超出范围时钳制到 `[0, duration]`。 |

非循环声音播放到结尾后 `IsPlaying()` 自动变为 `false`。播放状态在隐藏验证模式下由
WAV 文件头时长推算，不会发出声音。

## 窗口

`IE::Window` 查询和修改运行窗口。宽高和位置使用桌面屏幕坐标（与 `Input` 的鼠标
坐标同单位）；标题栏显示状态对应原生窗口边框 / 标题栏，标题文字由 `GetTitle` /
`SetTitle` 单独控制。

```cpp
class WindowDemo : public IE::Component {
public:
    void Start() {
        int width = 0;
        int height = 0;
        if (IE::Window::TryGetSize(width, height)) {
            IE::Debug::Info("窗口大小: " + std::to_string(width) + "x" +
                            std::to_string(height));
        }
        IE::Window::SetTitle("我的游戏");
        IE::Window::SetSize(1280, 720);
        IE::Window::SetPosition(100, 80);
        IE::Window::SetTitleBarVisible(true);
    }

    void Update() {
        if (IE::Input::GetKeyDown(IE::KeyCode::F11)) {
            IE::Window::ToggleFullscreen();
        }
    }
};
```

| API | 说明 |
|---|---|
| `bool TryGetSize(int& width, int& height)` | 查询客户区宽高；没有运行窗口时返回 `false`。 |
| `int GetWidth()` / `int GetHeight()` | 查询宽 / 高；不可用时返回 0。 |
| `Vector2 GetSize()` | 以 `Vector2{width, height}` 返回窗口大小。 |
| `bool SetSize(int width, int height)` / `SetSize(const Vector2&)` | 修改窗口大小；宽高必须为正数。 |
| `bool TryGetPosition(int& x, int& y)` / `Vector2 GetPosition()` | 查询窗口客户区左上角在桌面上的位置。 |
| `bool SetPosition(int x, int y)` / `SetPosition(const Vector2&)` | 移动窗口。 |
| `std::string GetTitle()` / `bool SetTitle(const std::string&)` | 查询 / 修改窗口标题文字。 |
| `bool IsFullscreen()` / `bool SetFullscreen(bool fullscreen)` | 查询 / 切换全屏。进入全屏时使用主显示器当前分辨率，退出时恢复进入前的窗口位置和大小。 |
| `bool ToggleFullscreen()` / `bool IsWindowed()` | 在全屏与窗口模式间切换 / 是否窗口模式。 |
| `bool IsDecorated()` / `bool SetDecorated(bool decorated)` | 查询 / 设置原生边框与标题栏是否显示。 |
| `bool IsTitleBarVisible()` / `bool SetTitleBarVisible(bool visible)` | 标题栏是否可见及其设置（同 `IsDecorated` / `SetDecorated`）；`ShowTitleBar`、`HideTitleBar`、`SetTitlebarVisible` 为便捷别名。 |
| `bool Close()` / `bool RequestClose()` | 请求正常结束正在运行的游戏（同 `Application::Quit`），关闭运行窗口并结束游戏进程。当前脚本调用继续执行完毕，随后执行 `Destroy` 与资源清理。 |

## 结束游戏

`IE::Application::Quit()` 用于在脚本中正常结束本次运行，关闭游戏窗口并退出游戏进程；
编辑器和编辑器窗口不受影响。`IE::Application::RequestQuit()`、`IE::Application::Exit()` 以及
`IE::Window::Close()` / `IE::Window::RequestClose()` 是相同功能的便捷别名。返回 `true`
表示结束请求已成功发出；不在运行游戏中时返回 `false`。

```cpp
class QuitOnEscape : public IE::Component {
public:
    void Update() {
        if (IE::Input::GetKeyDown(IE::KeyCode::Escape)) {
            IE::Application::Quit();
        }
    }
};
```

隐藏验证模式下同样会结束本次运行，不会显示或聚焦任何窗口。

隐藏验证模式下窗口接口使用独立的虚拟状态（不会显示、移动或聚焦窗口），全屏状态、
标题、大小和位置照常可查询；退出全屏时同样恢复之前的窗口状态。
