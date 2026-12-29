# UI 物体与组件

UI 是两级结构：**UI 面板**（`UIPanel`）负责位置、HUD 模式、尺寸和背景，**UI 控件**（图片 / 文本 / 按钮 / 复选框 / 滑动条 / 输入框）必须是面板的子物体，只负责内容与交互。

每个 UI 物体仍然是一个场景物体，由 `Transform` 定位。一个物体最多拥有一个 UI 组件；要换类型，先移除旧组件再添加新组件。

## 组件类型

| 组件序列化名 | 编辑器名称 | 逻辑尺寸（设计像素） | 专有参数 |
| --- | --- | --- | --- |
| `UIPanel` | UI 面板 | 默认 960 × 540，可改 | `hud`、`hudDesignSize`、`panelSize`、`backgroundColor` |
| `UIImage` | UI 图片 | 480 × 270 | `imageFile`、占位文字 `text` |
| `UIText` | UI 文本 | 480 × 120 | `text`（支持 `\n` 换行） |
| `UIButton` | UI 按钮 | 320 × 88 | `text`、`hoverColor`、`pressedColor` |
| `UICheckbox` | UI 复选框 | 320 × 64 | `checked`、`text` |
| `UISlider` | UI 滑动条 | 360 × 64 | `value`、`minValue`、`maxValue`、`step`、`showValue` |
| `UIInputField` | UI 输入框 | 420 × 72（单行，边界可调） | `inputText`、`placeholder`、`multiline`、`password`、`maxLength`、`textRectTopLeft` / `textRectBottomRight` |

所有控件共有的参数：`visible`、`fontFile`、`fontSize`、`backgroundColor`、`textColor`、`accentColor`、`cornerRadius`、`padding`、`opacity`。控件不再拥有 `hud` / `hudDesignSize`。

面板专有参数：`visible`、`hud`、`hudDesignSize`、`panelSize`、`backgroundColor`、`cornerRadius`、`opacity`。

- 颜色在脚本通用字段中为 RGBA 字节（`IE::Vector4{r, g, b, a}`，0–255）；检查器里输入 `#RRGGBB` 或 `#RRGGBBAA`。面板背景颜色即 `backgroundColor`。
- 字体文件支持 `.ttf` / `.ttc`；未指定或读取失败时回落引擎字体。自定义字体缺少某字形时逐字回落。
- 图片支持 PNG / JPG / BMP / GIF / TIFF，等比完整显示在内容区域内（`padding` 以内）。
- 输入框的 `text` 字段是 `inputText` 的别名，`GetText()` / `SetText()` 直接读写输入框内容。

### 颜色透明度与不透明度

- 颜色值里的 alpha（`#RRGGBBAA` 的最后两位 / `IE::Vector4` 的 `a`）只属于**这一条颜色**：它决定该颜色本身有多透明，其它颜色属性不受影响。
- `opacity`（检查器里的“不透明度”）是**整个控件**的统一乘数：绘制时把背景色、文字色、强调色、悬停色、按下色（图片控件则包括图片像素）的 alpha 都乘以 `opacity`。例如背景 `#FFFFFF80`（alpha 128）再设 `opacity = 0.5`，最终 alpha 约等于 64；即使某条颜色是 `#FFFFFFFF`，`opacity = 0.5` 也会让它半透明。
- 两者是相乘关系：最终 alpha ≈ 颜色 alpha × `opacity`。`opacity` 只影响渲染，不改变命中测试 / 交互；值越大越不透明，0 为完全透明。

- `Text` 与 `InputField` 都有可拖动的文本框边界（`textRectTopLeft` / `textRectBottomRight`，设计像素，相对控件原点，`+Y` 向上）：在场景视口选中控件后拖动左上 / 右下角的方形手柄，或直接改脚本字段。`Text` 按该边界换行并在超出时省略；`InputField` 的整个控件矩形与该边界一致，高度可随拖动改变。

## 面板与子控件的 2D 布局

| 位置 | 含义 |
| --- | --- |
| 面板 `Transform.position` | 世界面板：面板中心的世界位置；HUD 面板：相对视口中心的偏移（设计像素，`+X` 向右、`+Y` 向上） |
| 面板 `panelSize` | 面板背景矩形的宽高（设计像素） |
| 控件 `Transform.position.x/y` | 相对所属面板中心的 2D 偏移（设计像素，`+X` 向右、`+Y` 向上） |
| 控件 `Transform.position.z` | **忽略** |
| 控件 `Transform.rotation` | **忽略** |
| 控件 `Transform.scale.x/y` | 分别缩放控件的宽 / 高 |
| 控件 `Transform.scale.z` | **忽略** |
| 面板 `Transform.rotation/scale` | 世界面板：完全生效；HUD 面板：缩放生效，旋转忽略 |

### 世界空间面板（`hud = false`）

面板位于物体局部 **XZ 平面**：局部 `+X` 向右、`+Z` 向上、正面朝向局部 `-Y`。因此默认旋转和默认正视图（相机沿 `+Y` 观察）即可看到正向 UI。面板位置、旋转、缩放（X 和 Z）以及父级变换全部生效，并使用透视相机投影。1 个设计像素对应 `0.01` 世界单位（例如 960 × 540 面板约 9.6 × 5.4 世界单位）。

面板的 2D 坐标 `(x, y)` 映射到面板局部 `(x, 0, y)`：子控件 `position.xy` 是设计像素偏移，乘以面板缩放和 `0.01` 后得到相对面板中心的世界偏移。面板背景绘制在控件之下；同一渲染层中远处的世界面板先画。

### HUD 面板（`hud = true`）

- 面板（连同其子控件）直接渲染在视图层最前面，位于运行时 FPS 文本和世界面板 / 世界 UI 之上。
- `hudDesignSize` 是设计基准分辨率，默认 1920 × 1080。适配比例为
  `min(视口宽 / 设计宽, 视口高 / 设计高)`，不拉伸，不裁切；`panelSize` 按该比例缩放。
- 面板 `position.x` / `position.y` 是相对视口中心的偏移，以设计像素为单位，`+X` 向右、`+Y` 向上；`position.z` 与旋转被忽略。
- 子控件的 X/Y 偏移、尺寸都随适配比例和面板缩放变化；窗口尺寸变化后立即重新计算。
- 面板背景支持 RGBA 颜色；HUD 面板还支持圆角，世界面板背景是随面板投影的四边形（不裁剪圆角）。

### 层级约束

- 所有非面板 UI 控件都必须有一个 `UIPanel` 祖先。通过“添加组件”给普通物体添加控件组件时，如果它不在面板下，会自动创建“UI 面板”并把该物体挂进去。
- 不能把面板的子控件拖出面板、清除父级，或把它挂到非面板物体下；可以把控件移动到另一个面板。整个面板子树可以正常移动。
- 仍带有 UI 子控件的面板不能移除 `UIPanel` 组件；先移除 / 删除子控件。
- 旧场景（控件直接带 `hud = true` 等）加载时会自动迁移：HUD 控件按设计分辨率分组挂到透明 HUD 面板下，世界控件挂到一块大的透明世界面板下，屏幕位置保持不变。

## 调试 HUD（场景编辑器）

场景编辑器 3D 视口的右键菜单包含 **“关闭调试HUD” / “开启调试HUD”**（每个场景编辑器面板独立，默认开启）。

- 关闭后，该视口不再绘制 HUD 面板及其子控件；世界面板和普通场景物体照常绘制。
- 这是纯编辑器显示开关，不修改场景数据，不影响运行窗口（`--run`）；运行窗口始终绘制 HUD。
- 编辑器创建 UI 物体：右键菜单“添加 → UI”或 `Ctrl+Alt+N` 打开物体选择器 → “UI”。列表为：面板、图片、文本、按钮、复选框、滑动条、输入框。新建控件会自动选择当前激活面板 / 选中物体所在面板，否则选择目标集合中第一个面板；没有面板时会先自动创建。

## 交互

在运行窗口（`--run`）里：

- 按钮：按下并在按钮内松开时产生一次点击脉冲。
- 复选框：点击后切换 `checked`。
- 滑动条：按住/拖动时按轨道位置更新 `value`，支持最小值、最大值和可选步长；到达两端自动夹紧。`showValue`（检查器“显示数值”，默认开启）控制是否在右上角绘制当前数值（保留两位小数）；可通过 `UISlider::GetShowValue()` / `SetShowValue(bool)` 读写。
- 输入框：点击获得焦点并按点击位置放置插入符；支持 UTF-8 文本输入、Backspace / Delete、单行 Enter 提交并失焦、多行 Enter 换行、Ctrl+Enter 提交、Esc 取消焦点。`password` 只影响显示，`inputText` 始终保存真实文本。`maxLength` 按 Unicode 码点计数。
- 输入框的选择与剪贴板：按住拖动选择（可拖出控件，光标夹到最近位置）、双击选中单词、三击全选、Shift+方向键 / Shift+Home / Shift+End 扩展选区；Ctrl+A 全选、Ctrl+C 复制、Ctrl+X 剪切、Ctrl+V 粘贴；Ctrl+←/→ 按词移动光标，Ctrl+Backspace / Ctrl+Delete 按词删除。方向键 / Home / End 在多行模式下按行移动。
- 检查器里 `Text` 的“显示文本”使用真正的多行文本框（Enter 换行、↑/↓ 在行间移动、自动纵向滚动，编辑内容即时应用，Ctrl+Enter 提交）；多行 `InputField` 的“输入文本”同样是多行文本框，单行控件保持单行编辑。
- 点击其它控件或空白处会让输入框失焦；隐藏的 UI 物体不参与命中测试，也不能接收输入。隐藏面板会隐藏整个子树。

编辑器属性卡里每个物体名称右侧的“眼睛”按钮切换 `SceneObject::visible`。隐藏会作用于整个子物体树，且不会删除数据；父子任一节点隐藏，子物体都不可见。

## 脚本 API

### 类型化访问

`IE.h` 提供 `IE::UIPanel`、`IE::UIImage`、`IE::UIText`、`IE::UIButton`、`IE::UICheckbox`、`IE::UISlider`、`IE::UIInputField`，都继承自 `IE::UIElement`。`GameObject::GetComponent<T>()` 返回当前物体对应的类型化句柄；类型不符或缺少组件时返回 `nullptr`。

`IE::UIElement` 公共方法（面板与控件共有）：

- `IsValid()`、`IsVisible()`、`SetVisible(bool)`
- `GetBackgroundColor()` / `SetBackgroundColor(Vector4)`、`GetCornerRadius()` / `SetCornerRadius()`、`GetOpacity()` / `SetOpacity()`
- `GetTextRectTopLeft()` / `SetTextRectTopLeft(Vector2)`、`GetTextRectBottomRight()` / `SetTextRectBottomRight(Vector2)`（`Text` 与 `InputField` 的文本框边界，设计像素，相对控件中心，`+Y` 向上；设置后自动夹紧到最小 16 像素）

`IE::UIPanel` 额外方法（HUD 相关只属于面板）：

- `IsHud()` / `SetHud(bool)`
- `GetHudDesignSize()` / `SetHudDesignSize(width, height)` / `SetHudDesignSize(Vector2)`
- `GetPanelSize()` / `SetPanelSize(width, height)` / `SetPanelSize(Vector2)`

控件公共方法：`GetText()` / `SetText(text)`、`GetFontFile()` / `SetFontFile(file)`、`GetFontSize()` / `SetFontSize(px)`、`GetTextColor()` / `SetTextColor(Vector4)`、`GetAccentColor()` / `SetAccentColor(Vector4)`、`GetPadding()` / `SetPadding()`、`WasClicked()`、`IsDragging()`。各类型额外方法：

- `UIImage`：`GetImageFile()` / `SetImageFile()`
- `UIButton`：`GetHoverColor()` / `SetHoverColor()`、`GetPressedColor()` / `SetPressedColor()`
- `UICheckbox`：`IsChecked()` / `SetChecked()` / `Toggle()`
- `UISlider`：`GetValue()` / `SetValue()`、`GetMinValue()` / `GetMaxValue()`、`SetRange(min, max)`、`GetStep()` / `SetStep()`、`GetShowValue()` / `IsShowValue()` / `SetShowValue(bool)`
- `UIInputField`：`GetInputText()` / `SetInputText()`、`GetPlaceholder()` / `SetPlaceholder()`、`IsMultiline()` / `SetMultiline()`、`IsPassword()` / `SetPassword()`、`GetMaxLength()` / `SetMaxLength()`

物体级：`GameObject::IsVisible()`、`SetVisible(bool)`、`Show()`、`Hide()`。

```cpp
class UiDemo : public IE::Component {
public:
    void Update() {
        IE::GameObject panelObject = IE::Scene::FindObject("HUD 面板");
        IE::UIPanel* panel = panelObject.GetComponent<IE::UIPanel>();
        if (panel) {
            panel->SetHud(true);
            panel->SetHudDesignSize(1920.0f, 1080.0f);
            panel->SetBackgroundColor(IE::Vector4{12, 18, 30, 200});
        }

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

        buttonObject.SetVisible(false);
        buttonObject.SetVisible(true);
    }
};
```

直接创建面板与控件（控件会自动挂到面板下）：

```cpp
IE::GameObject panel = IE::Scene::CreateObject(
    "设置面板", IE::GameObject(), -1, {"UIPanel"},
    {{"UIPanel", "hud", IE::FieldValue(true)},
     {"UIPanel", "panelSize", IE::FieldValue(IE::Vector2{960.0f, 540.0f})}});
IE::GameObject button = IE::Scene::CreateObject(
    "设置按钮", panel, -1, {"UIButton"},
    {{"UIButton", "text", IE::FieldValue("设置")}});
IE::UIButton* typed = button.GetComponent<IE::UIButton>();
// 控件的 Transform.position.xy 是相对面板中心的 2D 偏移（设计像素）。
```

### 通用字段接口

`GameObject::GetFieldType / GetField / SetField / SetFloat / SetBool / SetString / SetVector2 / SetVector4 ...` 直接支持 UI 组件名与参数名。允许的字段按组件类型区分：

| 组件 | 可用字段 |
| --- | --- |
| `UIPanel` | `visible`、`hud`、`hudDesignSize`、`panelSize`、`backgroundColor`、`cornerRadius`、`opacity` |
| 六种控件 | `visible`、`backgroundColor`、`cornerRadius`、`opacity`，以及上表各类型专有字段与 `text`、`fontFile`、`fontSize`、`textColor`、`accentColor`、`padding` 等控件参数 |

控件的 `hud` / `hudDesignSize` / `panelSize` 字段无效并返回 `false` / 类型 `-1`；面板没有文本、图片、勾选等控件字段。

```cpp
IE::GameObject panel = IE::Scene::FindObject("设置面板");
panel.SetBool("UIPanel", "hud", true);
panel.SetVector2("UIPanel", "hudDesignSize", IE::Vector2{1920, 1080});
panel.SetVector2("UIPanel", "panelSize", IE::Vector2{800, 450});
panel.SetVector4("UIPanel", "backgroundColor", IE::Vector4{12, 18, 30, 220});

IE::GameObject button = IE::Scene::FindObject("开始按钮");
button.SetString("UIButton", "text", "继续");
button.SetVector4("UIButton", "hoverColor", IE::Vector4{59, 130, 246, 255});
button.SetFloat("UIButton", "fontSize", 40.0f);
```

UI 字段写入后会校验并夹紧到合法范围（例如透明度 0–1、字号 6–256、`panelSize` / `hudDesignSize` 16–16384、`maxValue >= minValue`、最大长度 0–4096）。

## 运行时面归属

`Mesh Renderer` 的“面归属”可以在运行时通过 `GameObject` 修改。`rendererIndex` 是物体 `Mesh Renderer` 列表中的顺序（第一个为 0），`polygonIndex` 是 `Mesh.polygons` 中的面索引。

| 方法 | 作用 |
| --- | --- |
| `GetMeshRendererCount()` | 返回该物体的 Mesh Renderer 数量 |
| `GetFaceRenderer(polygonIndex)` | 返回该面当前归属的 renderer；无 renderer、无 Mesh 或索引越界时返回 -1 |
| `SetFaceRenderer(polygonIndex, rendererIndex)` | 把单个面改归指定 renderer；成功返回 true |
| `SetFaceRenderers({...}, rendererIndex)` | 一次改归多个面；任一面或 renderer 越界时整批拒绝，不修改任何面 |

未显式列在任何 renderer 中的面默认属于第一个 renderer。把面改归某个 renderer 时，它会从其他 renderer 的面列表中移除；修改在下一帧渲染（编辑器视口重绘或运行窗口下一帧）立即生效。

## 实现说明

- 每帧先按面板计算屏幕矩形（HUD 面板轴对齐，世界面板投影到四边形），再在该矩形内按设计像素 X/Y 放置子控件；每个可见控件生成一张 RGBA8 像素图（相同参数/焦点/悬浮状态命中缓存）并提交为带 UV 的四边形。面板背景先于其子控件绘制。
- 世界面板按相机深度从远到近绘制；HUD 面板随后按文档顺序绘制，始终位于最上层。
- UI 属性编辑、面板 / 控件创建与删除都进入场景历史（可撤销），并随 `.iscene` 保存；面板的 `hud` / `hudDesignSize` / `panelSize` 随面板保存。
- 自测覆盖：面板创建与 `UI` 分类、自动挂面板与层级约束、旧场景迁移、序列化、检查器编辑、调试 HUD 右键菜单、2D 面板相对布局、HUD / 世界面板、按钮 / 复选框 / 滑动条 / 输入框交互与绘制。
