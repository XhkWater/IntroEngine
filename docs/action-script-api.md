# 动作播放脚本 API

动作编辑器里创建的动作（clip）会随场景保存到 `.iscene` 的 `actions` 字段中。
玩家运行脚本时可以通过 `IE::Action` 或 `IE::GameObject` 的方法按**动作名字**播放。

运行时版本：`IE::kScriptApiVersion == 7`。旧脚本库（v6 及以前）需要重新编译。

## 快速上手

```cpp
class DoorController : public IE::Component {
public:
    IE_FIELD std::string openAction = "DoorOpen";

    void Start() {
        IE::GameObject door = IE::Scene::FindObject("Door");
        if (!door.PlayAction(openAction)) {
            IE::Debug::Warn("找不到动作: " + openAction);
        }
    }

    void Update() {
        if (IE::Input::GetKeyDown(IE::KeyCode::Space)) {
            // 播放在门对象及其所有子物体上；不循环。
            IE::Action::Play(IE::Scene::FindObject("Door"), "DoorOpen", false);
        }
    }
};
```

## 函数

| API | 说明 |
|---|---|
| `bool IE::Action::Play(const IE::GameObject& object, const std::string& actionName, bool loop = true)` | 在 `object` 及其**所有子物体**上播放场景中名为 `actionName` 的动作。对象无效或动作不存在时返回 `false`。 |
| `bool IE::GameObject::PlayAction(const std::string& actionName, bool loop = true)` | 同上；等价于 `IE::Action::Play(*this, ...)`。 |
| `bool IE::Action::Stop(const IE::GameObject& object)` | 停止在该对象上发起的播放；有播放被停止时返回 `true`。 |
| `bool IE::GameObject::StopAction()` | 同上。 |
| `bool IE::Action::IsPlaying(const IE::GameObject& object)` | 在该对象上发起的播放是否仍在运行。 |
| `bool IE::GameObject::IsActionPlaying()` | 同上。 |
| `bool IE::Action::Exists(const std::string& actionName)` | 当前场景里是否有这个动作。 |
| `void IE::Action::StopAll()` | 停止当前场景的全部动作播放。 |

`IE::Action::Play` / `PlayAction` 只接受「根对象」：子物体的动作轨会按对象 id 自动递归匹配，
没有轨道的子物体会被跳过。再次在同一个根对象上调用 `Play` 会替换掉它之前的播放并从头开始。

## 播放规则

- 调用 `Play` 时立刻把第 0 帧的值写到对象上；之后每个玩家帧按 `Time::GetDeltaTime() * clip.fps`
  推进采样，并只写 clip 里存在关键帧的通道。
- `loop == true`（默认）：播放到 `endFrame` 后回到开头继续循环（周期为 `endFrame + 1` 帧）。
- `loop == false`：应用完 `endFrame` 的那一帧后自动停止，之后 `IsPlaying` 返回 `false`。
- 动作驱动对象的 position / rotation / scale，以及每根骨骼的本地欧拉角旋转。
  clip 的帧率（1..240）与结束帧（1..120）就是动作编辑器里设置的 `fps` / `endFrame`。
- `Stop` 只停止「在该对象上发起」的播放；如果它是被父对象发起的播放带着动的，
  需要停在父对象上或使用 `StopAll`。
- 播放发生在脚本 `Update` 之后；脚本在后续 `Update` 中通过 `IE::Transform` 读到的是
  上一帧末已经应用的动作结果。正在被动作驱动的通道会被动作持续覆盖。

## 数据与序列化

`SceneDocument::Actions()` 保存所有 `SceneActionClip`（`name`、`fps`、`endFrame`、
`tracks[objectId][channel][keyframe]`）。每个对象的前 9 个通道依次是
position XYZ、rotation XYZ（度）、scale XYZ，之后每根骨骼占 3 个旋转通道。
动作编辑器现在会把这些数据写入场景文件，打开场景时会重新加载并在动作下拉框里选中第一个。

编辑器内部的 `EditorWorkspace::PlaySceneAction*` 仍只用于编辑器里的动作预览；
玩家运行时由脚本 API 驱动。
