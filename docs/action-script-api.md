# 动作播放脚本 API

动作编辑器里创建的动作（clip）会随场景保存到 `.iscene` 的 `actions` 字段中。
玩家运行脚本时可以通过 `IE::Action` 或 `IE::GameObject` 的方法按**动作名字**播放。

运行时版本：`IE::kScriptApiVersion == 8`。旧脚本库（v7 及以前）需要重新编译。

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
            // 播放在门对象及其所有子物体上（含多级子物体）；不循环。
            IE::Action::Play(IE::Scene::FindObject("Door"), "DoorOpen", false, true);
            // 只播放门本身，不动它的子物体。
            IE::Action::Play(IE::Scene::FindObject("Door"), "DoorShake", true, false);
        }
    }
};
```

播放整个集合（集合本身以及它嵌套的所有子集合里的每个物体，连同各自的子物体）：

```cpp
IE::Action::PlayCollection("Enemies", "Walk", true);   // 按集合名字
IE::Action::PlayCollection(IE::Scene::FindCollectionId("Enemies"), "Walk");
IE::Action::StopCollection("Enemies");
```

## 函数

| API | 说明 |
|---|---|
| `bool IE::Action::Play(const IE::GameObject& object, const std::string& actionName, bool loop = true, bool recursive = true)` | 播放场景中名为 `actionName` 的动作。`recursive == true`（默认）会同时驱动 `object` 的**所有子物体，不管嵌套多少级**；`false` 只驱动 `object` 本身。对象无效或动作不存在时返回 `false`。 |
| `bool IE::GameObject::PlayAction(const std::string& actionName, bool loop = true, bool recursive = true)` | 同上；等价于 `IE::Action::Play(*this, ...)`。 |
| `bool IE::Action::PlayCollection(int collectionId, const std::string& actionName, bool loop = true)` | 在该集合、其嵌套子集合的所有物体（含各物体的全部子物体）上播放动作。 |
| `bool IE::Action::PlayCollection(const std::string& collectionName, const std::string& actionName, bool loop = true)` | 按集合名字（不区分大小写，取第一个同名集合）播放整个集合。 |
| `bool IE::Action::StopCollection(int collectionId)` / `StopCollection(const std::string& collectionName)` | 停止集合里各物体上发起的播放；有播放被停止时返回 `true`。 |
| `bool IE::Action::Stop(const IE::GameObject& object)` | 停止在该对象上发起的播放；有播放被停止时返回 `true`。 |
| `bool IE::GameObject::StopAction()` | 同上。 |
| `bool IE::Action::IsPlaying(const IE::GameObject& object)` | 在该对象上发起的播放是否仍在运行。 |
| `bool IE::GameObject::IsActionPlaying()` | 同上。 |
| `bool IE::Action::Exists(const std::string& actionName)` | 当前场景里是否有这个动作。 |
| `void IE::Action::StopAll()` | 停止当前场景的全部动作播放。 |

`recursive == true` 时，子物体按对象 id 匹配动作轨道，没有轨道的子物体会被跳过。

集合播放会在集合中每个顶层物体上各发起一个播放（集合内的子物体已经被它父物体的递归播放覆盖，
不会重复发起）。因此 `IsPlaying(GroupChild)` 对仅被父物体带着动的子物体会返回 `false`；
`IsPlaying(GroupA)` / `IsPlaying(GroupB)` 才是 `true`。`StopCollection` 会停掉这些集合内发起的播放。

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

## 同时播放多个动作 / 播放结束后的姿势

- **同一个物体（同一个根对象）正在播放 A 时再调用 `Play` 播放 B**：A 的播放会被替换掉，
  B 从第 0 帧重新开始（立即应用 B 的第 0 帧）。B 没有关键帧的通道不会被重置，保持当前值。
  集合播放对每个根对象也是这个规则。
- **不同物体**（例如父物体正在播放 A，随后在子物体上播放 B）：两个播放同时存在、各自独立推进。
  如果它们驱动同一个通道（父物体的 A 和子物体的 B 都含该子物体的该通道），**后启动的播放覆盖先启动的**。
- **`loop == true`**：永远循环，不会自己结束，只能用 `Stop`、`StopCollection`、`StopAll` 或再次 `Play` 替换。
- **`loop == false` 播放结束**：应用完 `endFrame` 的那一帧后自动停止并**停在最后一帧的姿势**，
  不会回到第 0 帧或初始姿势；`IsPlaying` 变为 `false`。之后再调用 `Play` 才会从第 0 帧重来。
- 中途 `Stop` 同样不会回退姿势，对象停在停止那一刻的样子。

## 数据与序列化

`SceneDocument::Actions()` 保存所有 `SceneActionClip`（`name`、`fps`、`endFrame`、
`tracks[objectId][channel][keyframe]`）。每个对象的前 9 个通道依次是
position XYZ、rotation XYZ（度）、scale XYZ，之后每根骨骼占 3 个旋转通道。
动作编辑器现在会把这些数据写入场景文件，打开场景时会重新加载并在动作下拉框里选中第一个。

编辑器内部的 `EditorWorkspace::PlaySceneAction*` 仍只用于编辑器里的动作预览；
玩家运行时由脚本 API 驱动。
