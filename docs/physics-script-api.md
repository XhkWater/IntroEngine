# 物理与 FixedUpdate 脚本 API

本文档说明 FixedUpdate、Collider / Rigidbody 组件以及对应的脚本接口。

## FixedUpdate

- `IE::Component` 新增虚函数 `void FixedUpdate()`，默认每 **0.02 秒** 调用一次，与画面帧率无关。
- 项目设置（编辑 → 项目设置）中的 **FixedUpdate 间隔（秒）** 写入 `project.intro` 的
  `fixedTimestep` 字段（旧项目缺省为 0.02，可设范围 0.001 ~ 10）。
- 每次 FixedUpdate 之后立即推进一次物理模拟（内部自动细分小步长）。
- 脚本运行时可以修改间隔：

```cpp
IE::Time::GetFixedInterval();       // 当前间隔（秒），同 GetFixedDeltaTime()
IE::Time::GetFixedDeltaTime();      // 0.02
IE::Time::GetFixedTime();           // 已累计的固定步时间
IE::Time::fixedDeltaTime;           // 静态成员，同间隔
IE::Time::SetFixedInterval(0.02f);  // 下一次 FixedUpdate 起生效，返回是否接受
IE::Time::SetFixedDeltaTime(0.02f); // 同义
```

## Collider 组件

每个物体最多一个 Collider，字段：

| 字段 | 含义 |
| --- | --- |
| `isTrigger` | 触发器：不阻挡运动，只产生 Trigger 回调 |
| `friction` | 摩擦力 0 ~ 10 |
| `bounciness` | 弹性（恢复系数）0 ~ 1 |
| `shape` | `Auto`（按 Mesh 包围盒自动生成盒）、`Box`（正方体）、`Capsule`（胶囊） |
| `boxPosition` / `boxRotation` / `boxScale` | 盒子的相对位置、欧拉角旋转（度）、完整尺寸（默认 1,1,1） |
| `capsulePosition` | 胶囊相对位置 |
| `capsuleRadius` | 胶囊半径 |
| `capsuleHeight` | 胶囊总高度（含两端半球） |
| `capsuleDirection` | 胶囊轴方向 `X` / `Y` / `Z` |

在属性面板中选中 Collider 卡片后点击 **G/R/S 编辑**，视口中会出现线框；此时
G / R / S 直接修改碰撞体的位置 / 旋转 / 尺寸，Esc 取消，X / Y / Z 约束轴，与物体
Transform 的 G / R / S 操作一致（关闭该按钮后 G / R / S 仍作用于物体）。

## Rigidbody 组件

每个物体最多一个 Rigidbody，字段：`mass`（质量，> 0）、`drag`（阻力）、
`angularDrag`（角阻力）、`useGravity`（重力开关）、`interpolate`（自动补帧，默认
关闭）。带有 Rigidbody 的物体会用
**自己及所有子物体上非触发器的 Collider** 参与碰撞；没有 Rigidbody 的 Collider
是静态障碍。

> **Transform 锁定**：物体一旦拥有 Rigidbody，脚本通过 `IE::Transform` 或
> `GameObject::SetField("Transform", "position"/"rotation", ...)` 修改位置 / 旋转
> 会被拒绝或丢弃。读取 `transform_->position` 仍可看到物理更新后的值。要移动物体
> 请使用下面的 Rigidbody API。

## 脚本接口

```cpp
class Player : public IE::Component {
public:
    void FixedUpdate() {
        IE::Rigidbody* body = GetComponent<IE::Rigidbody>();
        if (!body) return;

        // 位置 / 角度（替代 Transform），欧拉角单位为度
        IE::Vector3 p = body->GetPosition();
        IE::Vector3 r = body->GetRotation();
        body->SetPosition({0.0f, 0.0f, 2.0f});
        body->SetRotation({0.0f, 0.0f, 45.0f});
        body->MovePosition({0.0f, 0.0f, 2.0f});   // 同 SetPosition
        body->MoveRotation({0.0f, 0.0f, 45.0f});  // 同 SetRotation

        // 速度
        body->GetVelocity();  body->SetVelocity({0.0f, 0.0f, 3.0f});
        body->GetAngularVelocity();  body->SetAngularVelocity({0.0f, 0.0f, 1.0f});

        // 属性（也可用 GameObject::GetField / SetField("Rigidbody", ...)）
        body->GetMass(); body->SetMass(2.0f);
        body->GetDrag(); body->SetDrag(0.1f);
        body->GetAngularDrag(); body->SetAngularDrag(0.05f);
        body->GetUseGravity(); body->SetUseGravity(true);
        body->GetInterpolate(); body->SetInterpolate(true);  // 自动补帧，默认 false

        // 力（ForceMode: Force / Impulse / Acceleration / VelocityChange）
        body->AddForce(IE::Vector3::up * 10.0f);                       // 持续力（下一物理步生效）
        body->AddRelativeForce({0.0f, 5.0f, 0.0f}, IE::ForceMode::Impulse);
        body->AddTorque({0.0f, 0.0f, 2.0f});
        body->AddRelativeTorque({1.0f, 0.0f, 0.0f});
        body->AddForceAtPosition(force, worldPoint, IE::ForceMode::Impulse);
        body->AddExplosionForce(30.0f, centre, 5.0f, 1.0f, IE::ForceMode::Impulse);
    }

    void OnCollisionEnter(IE::Collider* other) { /* 非触发器碰撞 */ }
    void OnCollisionStay(IE::Collider* other)  {}
    void OnCollisionExit(IE::Collider* other)  {}
    void OnTriggerEnter(IE::Collider* other)   { /* 触发器 / 碰到触发器 */ }
    void OnTriggerStay(IE::Collider* other)    {}
    void OnTriggerExit(IE::Collider* other)    {}
};
```

`GetComponent<IE::Collider>()` / `GetComponent<IE::Rigidbody>()` 返回对应组件的句柄
（`Component::GetComponent` 与 `GameObject::GetComponent` 都支持）；`Collider` 句柄
提供 `IsTrigger() / SetTrigger(bool)`、`GetFriction() / SetFriction(float)`、
`GetBounciness() / SetBounciness(float)`（别名 `GetRestitution / SetRestitution`、
`GetElasticity / SetElasticity`）、`GetShape() / SetShape(...)`、盒子与胶囊的各
字段读写，以及 `Object()` / `IsValid()`。

也可以用名称访问字段：

```cpp
IE::GameObject go = GetComponent<IE::Transform>() ? IE::Scene::FindObject("Box") : IE::GameObject();
go.SetBool("Collider", "isTrigger", true);
go.SetVector3("Collider", "boxScale", {2.0f, 1.0f, 3.0f});
go.SetInt("Collider", "shape", static_cast<int>(IE::ColliderShape::Capsule));
go.SetFloat("Collider", "capsuleRadius", 0.5f);
go.SetFloat("Rigidbody", "mass", 3.0f);         // 实时生效
go.SetBool("Rigidbody", "useGravity", false);
go.SetBool("Rigidbody", "interpolate", true);   // 自动补帧
go.SetVector3("Rigidbody", "velocity", {0.0f, 0.0f, 5.0f});
```

创建物体时也可以直接写组件名：

```cpp
IE::GameObject ground = IE::Scene::CreateObject(
    "Ground", IE::GameObject(), -1, {"Collider"},
    {{"Collider", "shape", IE::FieldValue(1)},
     {"Collider", "boxScale", IE::FieldValue(IE::Vector3{20.0f, 20.0f, 1.0f})}});
IE::GameObject ball = IE::Scene::CreateObject(
    "Ball", IE::GameObject(), -1, {"Mesh", "MeshRenderer", "Collider", "Rigidbody"},
    {{"Rigidbody", "mass", IE::FieldValue(2.0f)}});
```

## 物理行为说明

- 重力加速度 9.81，单位与场景一致；`drag` 使用 Unity 风格的 `v *= 1 / (1 + drag·dt)`。
- 形状：盒（OBB）、胶囊；`Auto` 使用 Mesh 顶点的局部包围盒生成盒。
- 胶囊竖直（沿 Y）立在平面上时只有底部半球的一点接触，属于不稳定的平衡，会像真实
  物体一样倒下；横放的胶囊（沿 X / Z）可稳定停在其半径高度。
- 触发器不参与受力求解，但会与带 Rigidbody 的物体（或另一个动态触发器）产生
  Trigger 回调；同一刚体自身及子碰撞体之间不产生回调。
- 碰撞回调发送到碰撞体所在物体和拥有它的 Rigidbody 物体上的所有脚本组件。
- 物理仅在 FixedUpdate 之后步进；`Update` 中施加的力会在下一个固定步生效。

## 自动补帧（Rigidbody Interpolate）

- 属性面板 Rigidbody 卡片的 **自动补帧** 开关默认关闭；运行时可用
  `SetInterpolate(true)` 或 `SetField("Rigidbody", "interpolate", true)` 开启。
- 开启后，播放器按 `累加器 / 固定步长`（0 ~ 1）在**上一次**与**当前**固定步姿态之间
  插值并只把结果用于渲染；画面不再每 0.02 秒跳一次。物理模拟和脚本读取到的
  Rigidbody / Transform 仍是当前物理步的值。
- 渲染时作为该刚体子物体的 Camera 会跟随插值后的父物体变换，所以相机画面同样
  流畅；刚体的所有子物体（模型、灯光等）也会一起平滑。
- `SetPosition` / `SetRotation` / `MovePosition` 属于传送：会直接显示新位置，不会
  从旧位置滑过去。关闭自动补帧后显示当前物理姿态；再次开启时从最近的固定步开始
  平滑过渡。
- 该选项保存在场景文件的 `rigidbody.interpolate` 中，旧场景缺省为关闭。
