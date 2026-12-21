# GEngine 4.0 实时光照系统升级（lighting 模块）

本模块为 GEngine 4.0 升级「实时光照系统」子任务交付，覆盖：LightComponent V2 字段、全局
`LightingSettings` 数据层与 `lighting.json` 热重载、OpenGL 多动态灯/阴影质量/环境光曝光、
Vulkan 安全同步、3D 视口光照面板与 LightComponent 检查器覆盖、单元测试。

## 1. LightComponent 字段（向后兼容）

`src/components/LightComponent.h/.cpp`，`#define GE_LIGHT_COMPONENT_V2 1`。

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `type` | enum | Directional | `Directional=0 / Point=1 / Spot=2` |
| `color` | Vec3 | (1,0.96,0.88) | 灯光颜色（线性） |
| `intensity` | float | 1.0 | 强度 |
| `radius` | float | 12.0 | 旧版点光半径（独立序列化，保持旧场景往返；`range` 为 V2 新字段，缺失时回退 `radius`） |
| `enabled` | bool | true | 是否启用（旧 JSON 缺失时为 true） |
| `range` | float | 12.0 | Point/Spot 作用范围（世界单位） |
| `innerConeDeg` | float | 25.0 | Spot 全强度内锥半角（度） |
| `outerConeDeg` | float | 45.0 | Spot 零强度外锥半角（度） |
| `castShadows` | bool | false（Directional 构造默认 true） | 是否投射阴影；Point/Spot 仅记录，暂不渲染 |
| `shadowBias` | float | 0.0012 | 阴影深度偏移 |
| `shadowStrength` | float | 0.70 | 阴影暗化强度 0~1 |
| `specular` | float | 1.0 | 高光响应倍率 |
| `ambientContribution` | float | 1.0 | 每灯环境光贡献（数据层保留） |
| `attenuationConstant` | float | 1.0 | 物理衰减 Kc：`1/(Kc+Kl*d+Kq*d²)` |
| `attenuationLinear` | float | 0.0 | 衰减 Kl |
| `attenuationQuadratic` | float | 0.0 | 衰减 Kq |

### JSON 兼容

- 写入（`WriteLightComponentFields`）同时输出旧键 `lightType/color/intensity/radius` 与全部 V2 键。
- 读取（`ReadLightComponentFields`）：旧场景缺少 V2 键时取默认值；`range` 缺失时回退到旧 `radius`；
  未知字段自动忽略；锥角/强度等做范围钳制。
- `ComponentRegistry.cpp` 的 Light 块在 `GE_LIGHT_COMPONENT_V2` 下自动调用上述读写函数。

静态工厂：`LightComponent::MakeDefault(LightType)` 返回 Directional/Point/Spot 的默认配置。

## 2. LightingSettings（全局设置单例）

`src/render/LightingSettings.h/.cpp`，`ge::LightingSettings::Get()`，渲染器未初始化也可安全读写。

### 字段

- 环境：`ambientColor`、`ambientIntensity`、`skyColor`、`exposure`、`toneMapping`（ACES 开关）。
- 阴影：`shadowsEnabled`、`shadowQuality`（Low=512 / Medium=1024 / High=2048）、
  `shadowFilter`（Hard/PCF）、`shadowStrength`。
- 动态灯：`maxDynamicLights`（8/16/32，GLSL 数组上限 32）。
- 2D 一致性：`affect2D`（默认 true）。
- 预设太阳：`sunOverride`、`sunDirection`、`sunColor`、`sunIntensity`。

### 预设

`ApplyPreset(LightingPreset)`：Default / Day / Sunset / Night / Studio，一键设置环境光、曝光、
阴影质量与太阳方向/颜色/强度。Default 关闭 `sunOverride`（沿用场景方向光）；其余预设开启
`sunOverride`，在场景无方向光或强制覆盖时生效。

### 持久化与热重载

- 文件路径：`<ProjectRoot>/lighting.json`（`paths::ProjectRoot()`）。
- `SaveToProject()` / `LoadFromProject()` / `SaveToFile(path)` / `LoadFromFile(path)`。
- `Tick()`：渲染器每帧调用，内部 0.5s 节流轮询文件 mtime，外部修改后自动 `LoadFromFile` 并写日志。
- `CheckFileChanged(path)`：显式 mtime 检查 + 重载（测试/面板“重载”按钮使用）。
- 场景加载后首次渲染会 `EnsureLoaded()`：文件不存在时保留默认值，不报错。

### lighting.json 格式

```json
{
  "version": 1,
  "ambientColor": [0.32, 0.36, 0.44],
  "ambientIntensity": 0.55,
  "skyColor": [0.55, 0.68, 0.85],
  "exposure": 1.0,
  "toneMapping": true,
  "shadowsEnabled": true,
  "shadowQuality": 1,
  "shadowFilter": 1,
  "shadowStrength": 0.7,
  "maxDynamicLights": 16,
  "affect2D": true,
  "sunOverride": false,
  "sunDirection": [0.45, 0.82, 0.35],
  "sunColor": [1.0, 0.96, 0.88],
  "sunIntensity": 1.0
}
```

`shadowQuality`/`shadowFilter` 以整数存储（0/1/2 与 0/1）。坏文件解析失败时保留当前设置并告警。

### 纯函数与灯收集

- `PointAttenuation(d, range, kc, kl, kq)`：物理衰减 × 平滑范围截断。
- `SpotConeFactor(cosAngle, innerCos, outerCos)`：锥角 smoothstep 因子。
- `SmoothRangeCutoff(d, range)`：范围末端平滑衰减。
- `Compute2DTint()`：`affect2D` 开启时返回温和的 2D 全局 tint（环境光×强度×曝光向白色混合 35%，
  保证 2D 精灵不会变黑）；关闭时返回 (1,1,1)。
- `CollectSceneLights(scene, maxDynamicLights)`：从 Scene 收集启用的灯，方向光优先（最多 2 盏），
  Point/Spot 按亮度排序，总数截断到 `maxDynamicLights`（≤32）。纯数据层，无 GL 依赖。

## 3. OpenGL 渲染器（SceneRenderer.cpp）

- 主片元 shader 支持：2 盏方向光（第一盏驱动阴影）+ 最多 32 盏 Point/Spot 单 pass 循环累加。
- Point：`1/(Kc+Kl*d+Kq*d²)` 衰减并在 `range` 末端平滑截断；Spot：锥角 `smoothstep` + 方向轴。
- 环境光使用 `uAmbientColor/uAmbientIntensity/uAmbientContribution`；曝光 `uExposure`，
  `uToneMapping=1` 时 ACES，否则线性 clamp，最后 sRGB gamma。
- 阴影 FBO 尺寸由 `shadowQuality` 决定（512/1024/2048），切换质量时重建 FBO；
  `uShadowStrength` 控制阴影暗化程度；阴影总开关 `shadowsEnabled` 与方向光 `castShadows` 共同门控。
- 灯数据每帧由 `CollectSceneLights` 收集后上传 uniform 数组；无方向光时使用设置中的太阳兜底。
- `Tick()` 在渲染入口调用，实现 lighting.json 热重载。

## 4. Vulkan 渲染器（SceneRendererVulkan.cpp）

- 接口同步、可编译、headless 不崩：读取 `LightingSettings` 并 `Tick()`；阴影受
  `shadowsEnabled` 与方向光 `castShadows` 门控；Point 数量按 `maxDynamicLights` 上限（UBO 固定 4 盏）。
- 已知限制：Vulkan 帧 UBO/SPIR-V 为固定布局（4 盏点光，无 ambient/exposure uniform），
  环境光/曝光/多灯视觉接入需要重新生成 SPIR-V 与扩展 UBO，当前安全降级为既有光照表现。

## 5. 编辑器光照面板

`src/editor/lighting/LightingPanel.h/.cpp`，i18n 片段 `src/editor/lighting/i18n/zh-CN.json`、
`en-US.json`（由协调者合并进 `assets/i18n`）。

- 3D 视口（Workspace 0 Scene 与 Workspace 2 3D）右上角「光照」按钮，默认展开浮动面板；
  挂载点为 `Scene3DViewport.cpp` 在 `##scene3d_root` 子窗口 `EndChild()` 之后调用的
  `DrawLightingOverlay(ctx, origin, avail)`（顶层 ImGui 窗口，避免被视口 child 裁剪/遮挡）。
- 面板内容：环境光/曝光/色调映射、阴影开关/质量/过滤/强度、最大灯数、2D 一致性与 tint 预览、
  五个预设、添加方向光/点光/聚光灯（加到选中节点或根节点，可撤销）、场景灯光列表
  （节点名/类型/启用/颜色/强度/范围/锥角/castShadows，点击行选中节点，展开可编辑全部字段）、
  保存/重载按钮与文件路径提示；无灯时显示空状态并可一键添加演示灯。
- 面板改动防抖 0.8s 自动保存 `lighting.json`，也可手动保存。
- `RegisterLightingInspector()` 注册 `LightComponent` 检查器覆盖（`RegisterComponentInspector`），
  包含全部 V2 字段，编辑走 `ApplyComponentJson` 撤销栈；注册在面板首次绘制时惰性完成。

## 6. 单元测试

`tests/unit/TestLighting.cpp`，suite=`lighting`（自动编入 GEEditor）：

- 旧 JSON 兼容、V2 完整往返、未知字段忽略；
- LightingSettings JSON 往返、坏文件安全、预设、mtime 热重载；
- 衰减/锥角/截断纯函数；灯收集排序/上限/禁用排除；2D tint 安全下限；阴影质量尺寸映射。

运行：`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Tests "lighting."`

## 7. 已知限制 / 需协调者处理

1. **2D 精灵 tint 落地**：`LightingSettings::Compute2DTint()` 与 `affect2D` 已就绪，但
   `SpriteBatchRenderer`（不在本任务文件所有权内）尚无全局 tint uniform；需要在 2D 渲染提交处
   乘上 `Compute2DTint()`（建议在 SpriteBatch 顶点色或 shader uniform 注入）。
2. **Vulkan 环境光/曝光/多灯**：需扩展 FrameUbo 并重新生成 `src/render/vulkan/SpirvShaders.h`。
3. **Point/Spot 阴影**：字段 `castShadows` 已记录并在 UI 标注，OpenGL 仅方向光阴影实际渲染。
4. **i18n 合并**：`src/editor/lighting/i18n/*.json` 需协调者合并进 `assets/i18n/zh-CN.json`、`en-US.json`。
5. **CMake**：新增 `cmake/modules/module_lighting.cmake`（ge_scene 加 LightingSettings.cpp，
   ge_editor 加 LightingPanel.cpp）；`LightComponent.cpp` 已在根 CMakeLists 的 ge_scene 列表中，未重复添加。
