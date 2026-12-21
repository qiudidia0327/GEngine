# GEngine 4.0 3D 物理模块（Physics3D）

自研轻量纯 CPU 3D 物理，无第三方依赖。与 2D 物理（Box2D，`Physics2D`）并存，由
`SceneModule::OnFixedUpdate` 在 `Physics2D::Step` 之后调用
`Physics3D::Get().Step(scene, fixedDt)` 驱动；场景切换/关闭时调用 `Clear()/Shutdown()`。

## 1. 组件

所有组件通过 `ComponentRegistry` 注册，支持场景 JSON 往返（字段为 camelCase）。

| 类名 | 说明 | 主要字段 |
| --- | --- | --- |
| `RigidBody3DComponent` | 刚体 | `bodyType`(0静态/1动态/2运动学)、`mass`、`gravityScale`、`linearDamping`、`angularDamping`、`fixedRotation`、`useGravity` |
| `BoxCollider3D` | 盒碰撞体 | `offset`、`halfExtents`、`trigger`、`friction`、`restitution`、`category`、`mask` |
| `SphereCollider3D` | 球碰撞体 | `offset`、`radius`、同上过滤/材质字段 |
| `CapsuleCollider3D` | 胶囊碰撞体（沿本地 Y 轴） | `offset`、`radius`、`height`（圆柱段长度，总高 = height + 2*radius） |
| `CharacterController3D` | 胶囊角色控制器 | `speed`、`jumpSpeed`、`gravity`、`radius`、`height`、`stepOffset`；只读 `velocity`、`grounded` |

- 只有 Collider 没有 RigidBody 的节点视为**隐式静态体**。
- 动态体由物理模拟拥有变换，每步写回 Node；静态/运动学体以 Node 变换为准
  （运动学体根据节点位移计算速度以推动动态体）。
- 碰撞回调（在 Step 结束后派发，回调内可安全删除节点）：
  `onTriggerEnter/Stay/Exit`、`onCollisionEnter/Stay/Exit`，签名
  `std::function<void(Node* other)>`，与 `Collider2D` 风格一致。
- `RigidBody3DComponent` 方法：`SetLinearVelocity/LinearVelocity`、
  `SetAngularVelocity/AngularVelocity`、`ApplyImpulse`、`ApplyForce`、
  `ApplyTorqueImpulse`、`Mass/SetMass`。
- `CharacterController3D::Move(desiredDelta)` 把位移排队到下一个固定步；
  `Jump()` 在着地时赋予向上速度；`IsGrounded()` 读取着地状态。

## 2. 物理核心

- 宽相：O(n²) + 包围球/AABB 预筛与 category/mask 过滤；单场景 < 500 刚体可接受。
- 窄相：球-球、球-盒（OBB）、盒-盒（SAT）、球-胶囊、盒-胶囊、胶囊-胶囊
  （胶囊用端点多球近似）。
- 求解：法向冲量（含 restitution）+ 库仑摩擦 + Baumgarte 位置修正，8 次迭代；
  含阻尼、速度上限、着地速度清零与睡眠阈值，保证球/箱落到静态平面稳定停住。
- 射线：`Physics3D::Raycast(scene, origin, dir, maxDistance, outHit, ignore, mask)`，
  精确 ray-sphere / ray-box(ray-AABB) / ray-capsule（圆柱+双半球），返回
  `Physics3DRayHit{node, distance, point, normal}`。
- 角色控制器：胶囊逐轴（X/Z/Y）扫掠移动，X/Z 分离实现沿墙滑动，Y 轴阻挡判定着地，
  带皮肤宽度的地面探针，子步进防止穿地。

## 3. Lua API（`ge.physics3d.*`）

```lua
ge.physics3d.set_gravity(x, y, z)
local gx, gy, gz = ge.physics3d.gravity()
local n = ge.physics3d.body_count()
ge.physics3d.clear()

ge.physics3d.apply_impulse(node, x, y, z)
ge.physics3d.apply_force(node, x, y, z)
ge.physics3d.set_velocity(node, x, y, z)
local vx, vy, vz = ge.physics3d.velocity(node)
ge.physics3d.set_angular_velocity(node, x, y, z)
local m = ge.physics3d.mass(node)
local grounded = ge.physics3d.is_grounded(node)

-- 命中返回 node, distance, px, py, pz, nx, ny, nz；未命中 node 为 nil
local hit, dist, px, py, pz, nx, ny, nz =
    ge.physics3d.raycast(ox, oy, oz, dx, dy, dz, maxDist, [ignoreNode])

-- 胶囊角色移动（dt 可选，默认 1/60），返回 grounded
local grounded = ge.physics3d.move_character(node, dx, dy, dz, [dt])
```

`node` 参数接受 `Node` userdata；失效节点（已销毁）会被安全忽略。

## 4. 编辑器检查器

五个组件均注册了中文 `tr("phys3d.*")` 检查器（类型/质量/重力缩放/阻尼/固定旋转/
尺寸/offset/trigger/摩擦/弹性/分组掩码/速度/跳跃/着地只读等），拖拽编辑通过
`ctx.sceneEditor->ApplyComponentJson` 记录撤销。i18n 片段位于
`src/editor/physics3d/i18n/{zh-CN,en-US}.json`，需运行
`python scripts/merge_i18n_fragments.py` 合并进 `assets/i18n/`。

## 5. 简化假设与限制

1. **旋转与惯性**：使用标量转动惯量（`1/mass`），未实现完整 3x3 惯性张量；
   固定旋转的动态体不参与角冲量。盒-盒接触点为两中心中点，扭矩近似。
2. **父节点变换**：动态体写回世界坐标后换算到父空间（`parentWorldMatrix.Inverse()`），
   父节点带非均匀缩放/旋转时为尽力而为；推荐物理节点直接挂在场景根下。
3. **胶囊近似**：胶囊碰撞用端点球/圆柱组合近似，极端斜向接触可能有轻微误差；
   站立、沿墙滑动与不穿地已由单测覆盖。
4. **宽相复杂度**：O(n²)，面向 < 500 刚体的场景；超大场景需后续接入空间哈希。
5. **触发器**：触发器不产生冲量响应，仅派发 Enter/Stay/Exit；事件在 Step 后统一派发，
   回调内删除节点通过 `Node::IsAlive` 防护。
6. **角色控制器**：不实现台阶自动攀爬（`stepOffset` 字段预留），沿墙滑动与跳跃可用；
   控制器节点建议同时挂 `CapsuleCollider3D`，无需 RigidBody3D（按运动学体处理）。
7. 物理模块不依赖渲染网格，射线只检测 Collider3D 组件（与 `RaycastScene3D` 的
   网格 AABB 射线相互独立）。

## 6. 验证

- 单测：`tests/unit/TestPhysics3D.cpp`（suite `physics3d`，`p3d_*` 用例），
  覆盖自由落体停稳、重力加速度、冲量/力/速度、静态/运动学、球-球/球-盒碰撞、
  触发器事件、射线命中/法线/ignore/未命中、角色控制器着地/滑墙/跳跃/不穿地、
  JSON 往返与注册、Clear、多步稳定性与 Lua smoke。
- 构建：`scripts/agent_build.ps1 -Tests "physics3d."`。
