# UI 物体与组件

每个场景物体仍然由 `Transform` 定位。给它添加一个 UI 组件后，它就成为一个 UI 物体。一个物体最多拥有一个 UI 组件；要换类型，先移除旧组件再添加新组件。

## 组件类型

| 组件序列化名 | 编辑器名称 | 逻辑画布（设计像素） | 专有参数 |
| --- | --- | --- | --- |
| `UIImage` | UI 图片 | 480 × 270 | `imageFile`、占位文字 `text` |
| `UIText` | UI 文本 | 480 × 120 | `text`（支持 `\n` 换行） |
| `UIButton` | UI 按钮 | 320 × 88 | `text`、`hoverColor`、`pressedColor` |
| `UICheckbox` | UI 复选框 | 320 × 64 | `checked`、`text` |
| `UISlider` | UI 滑动条 | 360 × 64 | `value`、`minValue`、`maxValue`、`step` |
| `UIInputField` | UI 输入框 | 420 × 72（单行） | `inputText`、`placeholder`、`multiline`、`password`、`maxLength` |

所有控件共有的参数：`visible`、`hud`、`hudDesignSize`、`fontFile`、`fontSize`、`backgroundColor`、`textColor`、`accentColor`、`cornerRadius`、`padding`、`opacity`。

- 颜色在脚本通用字段中为 RGBA 字节（`IE::Vector4{r, g, b, a}`，0–255）；检查器里输入 `#RRGGBB` 或 `#RRGGBBAA`。
- 字体文件支持 `.ttf` / `.ttc`；未指定或读取失败时回落引擎字体。自定义字体缺少某字形时逐字回落。
- 图片支持 PNG / JPG / BMP / GIF / TIFF，等比完整显示在内容区域内（`padding` 以内）。
- 输入框的 `text` 字段是 `inputText` 的别名，`GetText()` / `SetText()` 直接读写输入框内容。

## 世界空间与 HUD

### 世界空间（`hud = false`）

控件是位于物体局部 **XZ 平面**的四边形：局部 `+X` 向右、`+Z` 向上、正面朝向局部 `-Y`。因此默认旋转和默认正视图（相机沿 `+Y` 观察）即可看到正向 UI。位置、旋转、缩放（X 和 Z）以及父级变换全部生效，并使用透视相机投影。1 个逻辑像素对应 `0.01` 世界单位（例如按钮默认约 3.2 × 0.88 世界单位）。

### HUD（`hud = true`）

- 直接渲染在视图层最前面，位于运行时 FPS 文本和世界 UI 之上。
- `hudDesignSize` 是设计基准分辨率，默认 1920 × 1080。适配比例为
  `min(视口宽 / 设计宽, 视口高 / 设计高)`，不拉伸，不裁切。
- `position.x` / `position.y` 是相对视口中心的偏移，以设计像素为单位，`+X` 向右、`+Y` 向上。
- 仍使用 `scale.x` / `scale.y` 缩放控件；`position.z`、`rotation` 和 `scale.z` 被忽略。
- 窗口尺寸变化后立即重新计算比例与像素图，保持清晰。

## 交互

在运行窗口（`--run`）里：

- 按钮：按下并在按钮内松开时产生一次点击脉冲。
- 复选框：点击后切换 `checked`。
- 滑动条：按住/拖动时按轨道位置更新 `value`，支持最小值、最大值和可选步长；到达两端自动夹紧。
- 输入框：点击获得焦点；支持 UTF-8 文本输入、Backspace、单行 Enter 提交并失焦、多行 Enter 换行、Esc 取消焦点。`password` 只影响显示，`inputText` 始终保存真实文本。`maxLength` 按 Unicode 码点计数。
- 点击其它控件或空白处会让输入框失焦；隐藏的 UI 物体不参与命中测试，也不能接收输入。

编辑器属性卡里每个物体名称右侧的“眼睛”按钮切换 `SceneObject::visible`。隐藏会作用于整个子物体树，且不会删除数据；父子任一节点隐藏，子物体都不可见。

## 脚本 API

### 类型化访问

`IE.h` 新增了 `IE::UIImage`、`IE::UIText`、`IE::UIButton`、`IE::UICheckbox`、`IE::UISlider`、`IE::UIInputField`，都继承自 `IE::UIElement`。`GameObject::GetComponent<T>()` 返回当前物体对应的类型化句柄；类型不符或缺少组件时返回 `nullptr`。

```cpp
class UiDemo : public IE::Component {
public:
    void Update() {
        IE::GameObject buttonObject = IE::Scene::FindObject("开始按钮");
        IE::UIButton* button = buttonObject.GetComponent<IE::UIButton>();
        if (button && button->WasClicked()) {
            IE::Debug::Info("开始游戏");
        }

        IE::UIInputField* input =
            IE::Scene::FindObject("名字输入框").GetComponent<IE::UIInputField>();
        if (input) {
            input->SetPlaceholder("请输入名字");
            input->SetPassword(false);
            IE::Debug::Info(input->GetInputText());
        }

        IE::UISlider* volume =
            IE::Scene::FindObject("音量").GetComponent<IE::UISlider>();
        if (volume) {
            float value = volume->GetValue();
            volume->SetRange(0.0f, 100.0f);
            volume->SetValue(value);
        }

        IE::UICheckbox* fullscreen =
            IE::Scene::FindObject("全屏").GetComponent<IE::UICheckbox>();
        if (fullscreen) {
            fullscreen->SetChecked(true);
        }

        // 物体级隐藏/显示；隐藏后仍会运行脚本，只是不渲染、不参与拾取。
        buttonObject.SetVisible(false);
        buttonObject.SetVisible(true);
    }
};
```

也可直接创建 UI 物体：

```cpp
IE::GameObject panel = IE::Scene::CreateObject(
    "设置面板", IE::GameObject(), -1, {"UIButton"},
    {{"UIButton", "text", IE::FieldValue("设置")},
     {"UIButton", "hud", IE::FieldValue(true)}});
// 按类型取组件；不存在时返回 nullptr。
IE::UIButton* button = panel.GetComponent<IE::UIButton>();
```

### 常用方法

`IE::UIElement` 公共方法：

- `IsValid()`、`IsVisible()`、`SetVisible(bool)`、`IsHud()`、`SetHud(bool)`、`GetHudDesignSize()`、`SetHudDesignSize(width, height)`
- `GetText()` / `SetText(text)`、`GetFontFile()` / `SetFontFile(file)`、`GetFontSize()` / `SetFontSize(px)`
- `GetBackgroundColor()` / `SetBackgroundColor(Vector4)`、`GetTextColor()` / `SetTextColor(Vector4)`、`GetAccentColor()` / `SetAccentColor(Vector4)`
- `GetCornerRadius()` / `SetCornerRadius()`、`GetPadding()` / `SetPadding()`、`GetOpacity()` / `SetOpacity()`
- `WasClicked()`：只对当前帧成立，适合在按钮/复选框/滑动条的 `Update()` 中判断
- `IsDragging()`：滑动条当前是否正在被拖动

各类型额外方法：

- `UIImage`：`GetImageFile()` / `SetImageFile()`
- `UIButton`：`GetHoverColor()` / `SetHoverColor()`、`GetPressedColor()` / `SetPressedColor()`
- `UICheckbox`：`IsChecked()` / `SetChecked()` / `Toggle()`
- `UISlider`：`GetValue()` / `SetValue()`、`GetMinValue()` / `GetMaxValue()`、`SetRange(min, max)`、`GetStep()` / `SetStep()`
- `UIInputField`：`GetInputText()` / `SetInputText()`、`GetPlaceholder()` / `SetPlaceholder()`、`IsMultiline()` / `SetMultiline()`、`IsPassword()` / `SetPassword()`、`GetMaxLength()` / `SetMaxLength()`

物体级：`GameObject::IsVisible()`、`SetVisible(bool)`、`Show()`、`Hide()`。

### 运行时面归属

`Mesh Renderer` 的“面归属”可以在运行时通过 `GameObject` 修改。`rendererIndex` 是物体 `Mesh Renderer` 列表中的顺序（第一个为 0），`polygonIndex` 是 `Mesh.polygons` 中的面索引。

| 方法 | 作用 |
| --- | --- |
| `GetMeshRendererCount()` | 返回该物体的 Mesh Renderer 数量 |
| `GetFaceRenderer(polygonIndex)` | 返回该面当前归属的 renderer；无 renderer、无 Mesh 或索引越界时返回 -1 |
| `SetFaceRenderer(polygonIndex, rendererIndex)` | 把单个面改归指定 renderer；成功返回 true |
| `SetFaceRenderers({...}, rendererIndex)` | 一次改归多个面；任一面或 renderer 越界时整批拒绝，不修改任何面 |

未显式列在任何 renderer 中的面默认属于第一个 renderer。把面改归某个 renderer 时，它会从其他 renderer 的面列表中移除；修改在下一帧渲染（编辑器视口重绘或运行窗口下一帧）立即生效。

```cpp
IE::GameObject cube = IE::Scene::FindObject("正方体");
if (cube.GetMeshRendererCount() >= 2) {
    cube.SetFaceRenderer(0, 1);                   // 顶面/第一个面切到第二个 renderer
    cube.SetFaceRenderers({1, 2, 3}, 1);         // 再批量切三个面
    int owner = cube.GetFaceRenderer(1);         // 此时为 1
}
```

### 通用字段接口

`GameObject::GetFieldType / GetField / SetField / SetFloat / SetBool / SetString / SetVector2 / SetVector4 ...` 直接支持 UI 组件名与参数名，例如：

```cpp
IE::GameObject button = IE::Scene::FindObject("开始按钮");
button.SetString("UIButton", "text", "继续");
button.SetVector4("UIButton", "hoverColor", IE::Vector4{59, 130, 246, 255});
button.SetBool("UIButton", "hud", true);
button.SetVector2("UIButton", "hudDesignSize", IE::Vector2{1920, 1080});
button.SetFloat("UIButton", "fontSize", 40.0f);
```

通用字段名：`visible`、`hud`、`hudDesignSize`、`imageFile`、`text`、`placeholder`、`fontFile`、`inputText`、`fontSize`、`backgroundColor`、`textColor`、`hoverColor`、`pressedColor`、`accentColor`、`cornerRadius`、`padding`、`opacity`、`checked`、`value`、`minValue`、`maxValue`、`step`、`multiline`、`password`、`maxLength`。

UI 字段写入后会校验并夹紧到合法范围（例如透明度 0–1、字号 6–256、`maxValue >= minValue`、最大长度 0–4096）。组件类型本身不是字段：请用 `RemoveComponent` 再 `AddComponent` 切换。

## 脚本 API 当前仍不能修改的内容

以下结论对应本次修改后的通用字段 API 与类型化 API；“只读”表示可读取但不能写入，“不可访问”表示连通用字段名都没有。

| 范围 | 不能通过脚本 API 修改的参数 | 说明 |
| --- | --- | --- |
| Transform | 无 | `position`、`rotation`、`scale` 均可读写 |
| Mesh | `shapeKind`、`vertexCount`、`polygonCount`（只读）；顶点、面、逐角 UV、`wireEdges`、`smoothShading` 以外的网格拓扑（不可访问） | 可写 `smoothShading`、`autoSmoothAngle`；没有脚本网格编辑接口 |
| Mesh Renderer | 第 2 个及之后 renderer 的 `id` / `materialFile` / `materialMode`（不可通过通用字段访问） | 通用字段只操作列表中的第一个 renderer；面归属通过上表的 `GetFaceRenderer` / `SetFaceRenderer` / `SetFaceRenderers` 读写，不限于第一个 renderer |
| Light | 无 | 类型、模式、形状、阴影类型与全部数值/颜色字段均可读写 |
| Camera | `rect.x`、`rect.y`、`rect.width`、`rect.height`（不可访问） | 其余参数可读写 |
| UI 组件（六种） | 组件类型本身（需换组件）；`WasClicked()` / `IsDragging()`（运行时状态，只读） | 检查器中的每个 UI 参数均可通过类型化方法或通用字段修改；不透明度和数值范围会被规范化 |
| 物体 / 骨骼 | 物体 `id`（只读）；骨骼数组及其约束（不可访问） | 名称、父子关系、所属集合、删除物体、可见性有专门 API；骨骼目前只能由编辑器修改 |

## 实现说明

- 每个可见控件每帧生成一张 RGBA8 像素图（相同参数/焦点/悬浮状态会命中缓存），再作为带 UV 的四边形提交到现有 UI 绘制列表；HUD 生成轴对齐四边形，世界 UI 生成由相机投影的任意四边形。
- UI 属性编辑和显示/隐藏按钮都进入场景历史（可撤销），并随 `.iscene` 保存；旧场景没有 UI 数据时按默认值兼容加载。
- 自测覆盖数据增删/序列化、可见性继承、HUD 缩放与忽略旋转/Z、世界 UI 透视与旋转、按钮点击、复选框、滑动条、UTF-8/多行/密码/长度限制输入框、编辑器属性卡、眼睛按钮和保存。
