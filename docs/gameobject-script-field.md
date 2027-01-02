# GameObject 脚本字段

运行时脚本 API 版本：`IE::kScriptApiVersion == 13`。旧脚本库需要用当前版本重新编译。

组件的公开字段可以声明为 `IE::GameObject`，在场景检查器中把它指向当前场景里的任意物体：

```cpp
class FollowTarget : public IE::Component {
public:
    IE_FIELD IE::GameObject target;

    void Update() {
        if (!target.IsValid()) return;
        IE::Transform* targetTransform = target.GetComponent<IE::Transform>();
        if (targetTransform == nullptr) return;
        GetComponent<IE::Transform>()->position = targetTransform->position;
    }
};
```

## 规则

- 支持 `IE_FIELD IE::GameObject target;` 以及 `IE::GameObject`（省略 `IE::`）和默认值 `= IE::GameObject()` / `= -1`（未指定）；默认值为 `-1`。
- 检查器里显示目标物体的名字，没有目标时显示“无”。
- 可以直接在字段里输入物体名字或 id，输入空、`None`、`null` 或 `-1` 会清空引用；名字或 id 不存在时会提示“物体不存在”。
- 也可以把**场景大纲**里的物体行或**场景 3D 视图**里的物体直接拖到检查器的 `GameObject` 字段上；拖放会修改字段、标脏场景并写入一条“脚本属性 <字段名>”的撤销记录。从大纲拖动未选中的物体时不会切换当前检查器物体。
- 场景保存时字段写成物体 id 数字，重新打开场景时按脚本源码恢复为 `GameObject` 类型。
- 脚本中通过 `target.IsValid()`、`target.Id()`、`target.GetName()`、`target.GetComponent<T>()` 等 `IE::GameObject` 成员访问目标。
- 插件组件可在 `fields_json` 中用 `"type":"gameobject"`（或 `"object"`）声明同样类型的字段。

## 相关源码

- `src/script/scripting.cpp` / `src/script/scripting.h`：字段类型解析与胶水代码生成。
- `src/script/runtime/IE.h`：`IE::GameObject` 与字段 ABI 类型码 `7`。
- `src/editor/workspace/details/scene_properties_*.inl`：检查器显示、编辑与拖放高亮。
- `src/editor/workspace/details/scene_outliner_actions.inl`：大纲/3D 视图拖拽与字段赋值。
