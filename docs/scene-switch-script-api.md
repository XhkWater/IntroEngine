# 场景切换与视角相机脚本 API

运行时脚本 API 版本：`IE::kScriptApiVersion == 13`。旧脚本库需要用当前版本重新编译。

## 项目设置：包含场景

打开 `项目设置`，在“包含场景”列表中管理可以随项目发布的场景：

- 点击“添加”选择项目内的 `.iscene` 文件。
- 点击场景行右侧的垃圾桶图标移除场景。
- **默认场景始终在包含场景列表中，不能移除**。把其他场景设为默认场景时，它也会自动加入列表。
- 列表保存在 `project.intro` 的 `includedScenes` 数组中（相对项目根目录、使用 `/`）。
- 打包时只复制包含场景（连同项目其他资源）；打包脚本会编译所有包含场景中挂载的组件。

## 切换场景

```cpp
class LevelPortal : public IE::Component {
public:
    void Update() {
        if (IE::Input::GetKeyDown(IE::KeyCode::Space)) {
            // 填“包含场景”中显示的项目相对路径；名称唯一时也可以只填文件名。
            if (!IE::Scene::SwitchTo("Assets/Scenes/Level2.iscene")) {
                IE::Debug::Warn("目标场景不在包含场景列表中");
            }
        }
    }
};
```

| API | 说明 |
|---|---|
| `bool IE::Scene::SwitchTo(const std::string& sceneName)` | 请求切换到包含场景中的某个场景。`sceneName` 可以是项目相对路径，或唯一的 `.iscene` 文件名（不区分大小写）。切换请求被接受时返回 `true`；调用会先返回，当前脚本回调结束后才真正切换。切换到当前场景返回 `true` 且不做任何事。目标不在包含场景、另一请求尚未处理、或目标文件加载失败时不会切换（加载失败会写入运行日志）。 |
| `bool IE::Scene::IsIncluded(const std::string& sceneName)` | 判断场景是否在“包含场景”列表中；接受同样的路径 / 唯一文件名写法。 |
| `std::string IE::Scene::CurrentScene()` | 返回当前场景的项目相对路径（`/` 分隔）；不在运行玩家中时返回空字符串。 |

## 设置视角相机

```cpp
IE::GameObject camera = IE::Scene::Find("Main Camera");
if (camera.IsValid() && !IE::Scene::SetViewportCamera(camera)) {
    IE::Debug::Warn("目标物体没有 Camera 组件");
}
```

| API | 说明 |
|---|---|
| `bool IE::Scene::SetViewportCamera(const IE::GameObject& camera)` | 把拥有 `Camera` 组件的物体设为运行玩家当前用于渲染的视角相机；成功返回 `true`。物体不存在或没有 `Camera` 组件时返回 `false`。更改在下一帧生效，直到再次调用或切换场景。 |
| `bool IE::Scene::SetViewportCamera(int objectId)` | 按对象 id 设置视角相机的重载。 |
| `IE::GameObject IE::Scene::GetViewportCamera()` | 返回当前视角相机；场景没有相机或不在运行玩家中时返回无效的 `GameObject`。 |
| `bool IE::GameObject::SetAsViewportCamera() const` | `SetViewportCamera(*this)` 的成员函数写法。 |

## 切换时的行为

- 请求只会在发起的 `Start` / `Update` / `FixedUpdate` / 物理回调返回后应用，不会销毁正在执行的脚本对象。
- 切换顺序：调用旧场景所有组件的 `Destroy` → 释放运行时实例 → 加载新场景 → 重置物理、动作播放、输入、UI 状态和固定时间 → 创建并挂载新场景的组件。新场景的 `Start` 会在下一次 `Update` 前执行。
- 组件字段使用新场景中保存的值；旧场景运行时修改的对象、变换和字段不会带过去。
- 切换失败会保留当前场景继续运行，并在运行日志中说明原因。
- Web 打包提供同样的 `IE::Scene::SwitchTo` / `IsIncluded` / `CurrentScene` 以及 `SetViewportCamera` / `GetViewportCamera`；Web 包同样只携带包含场景。

## 相关源码

- 项目列表读写：`src/project/project_scene_list.cpp`
- 项目设置界面：`src/ui/dialogs/value_settings_window.cpp`、`src/editor/editor_window.cpp`
- 脚本 API 声明：`src/script/runtime/IE.h`
- 桌面玩家切换：`src/player/player.cpp`
- Web 运行时切换：`src/web/runtime/runtime.js`、`src/web/script_host.cpp`