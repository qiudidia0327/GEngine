# 着色器与材质（阶段14 + 14.1）

数据层位于 `ge_resource`（`src/render/`），不依赖编辑器与 ImGui，可在无头/agent 模式下做结构校验与参数解析。

## 1. `.geshader` 着色器定义

JSON 格式（当前 `format_version = 1`）：

```json
{
  "format_version": 1,
  "name": "sprite_tint",
  "vertex": "#version 330 core\nlayout(location=0) in vec3 a_position;\n...",
  "fragment": "#version 330 core\nout vec4 fragColor;\nuniform vec4 u_tint;\nuniform float u_intensity;\n...",
  "params": [
    { "name": "u_tint", "type": "vec4", "default": [1, 1, 1, 1], "description": "染色" },
    { "name": "u_intensity", "type": "float", "default": 1.0 }
  ]
}
```

- 参数类型：`float` / `vec2` / `vec3` / `vec4` / `int` / `bool`。
- `ShaderDefinition::ParseFromString` / `LoadFromFile` 解析（失败返回 `ShaderParseFailed=2010`；文件缺失返回 `ResourceNotFound=2001`）。
- `SaveToString` 可无损回存。
- `format_version` 高于 `kLatestFormatVersion` 拒绝加载（不静默丢数据）；低版本逐级走迁移链（`RegisterMigration(fromVersion, fn)`，见 §4）。

### 结构校验（无 GL 上下文可用）

`ShaderDefinition::Validate(&errors)` / `GLShaderProgram::Compile` 在编译前执行：

1. 顶点/片元源码必须包含 `#version` 与 `void main()`。
2. 去除注释与字符串后检查 `() {} []` 平衡。
3. 每个声明参数必须在顶点或片元源码中有对应的 `uniform <type> <name>;` 声明，且类型名一致。
4. 参数默认值必须符合其声明类型（`ValidateShaderParamValue`）；`float` 参数允许整数数值并规范化（`CoerceShaderParamValue`）。

### GPU 编译（`GLShaderProgram`）

- 通过 `SDL_GL_GetProcAddress` 动态加载 GL 函数（约 18 个），不链接 GL 库、不在无上下文时调用任何 GL。
- 有当前 GL 上下文时：真正创建/编译/链接 VS+FS 程序，失败输出编译日志并返回 false（`ShaderCompileFailed=2012` 语义），`IsValid()/CompiledOnGpu()/Handle()` 反映真实程序。
- 无上下文（headless/agent）：仅结构校验，通过返回 true，`Handle()==0`、`CompiledOnGpu()==false`。

## 2. `.gemat` 材质

```json
{
  "format_version": 1,
  "name": "gold_tint",
  "shader": "assets/shaders/sprite_tint.geshader",
  "params": {
    "u_tint": [1.0, 0.85, 0.2, 1.0],
    "u_intensity": 1.1
  }
}
```

- `Material::ParseFromString` / `LoadFromFile` 解析（失败返回 `MaterialParseFailed=2011`）。
- `ResolveUniforms(shader, outUniforms, outWarnings)`：
  - 按 shader 声明的参数逐个解析，材质值优先（按声明类型强制转换），缺失则使用 shader 默认值；
  - 材质中出现 shader 未声明的参数：Warn 并忽略；
  - 材质值类型非法：Warn 并回退 shader 默认值（不崩溃）。
- `GLShaderProgram::ApplyMaterial(material, def, &warnings)`：解析 uniform 并在 GPU 程序存在时上传；无上下文时只做结构绑定校验。

### 共享缓存（`MaterialLibrary`）

- 单例：`MaterialLibrary::Get()`；`Initialize(baseDir)` 设置资源基准目录。
- `LoadMaterial(path)` / `LoadShader(path)`：相同规范路径返回同一 `shared_ptr<const T>`（跨节点复用）。
- `Reload(path)`：仅清除该路径（及其作为材质关联的缓存项）以便热重载；`Clear()` 清空全部。
- 计数：`CachedMaterialCount()` / `CachedShaderCount()`。

## 3. 组件集成

`MaterialComponent` 新增 `materialPath` 字段：

- JSON 键 `"material"`（向后兼容：缺省为空字符串）。
- 检查器面板提供 `Material` 文本输入 + 浏览提示（`Edit Material`），走 `ApplyComponentJson` 撤销命令。

示例资源：

- `assets/shaders/sprite_tint.geshader`（`u_tint: vec4`，`u_intensity: float`）
- `assets/materials/gold_tint.gemat`

## 4. `format_version` 迁移链（14.1）

`ShaderDefinition`、`Material`、`Prefab`、`Scene`、`Blueprint` 均提供统一的迁移机制：

```cpp
Structure::RegisterMigration(fromVersion, [](nlohmann::json& doc) -> bool {
    // 把 doc 从 fromVersion 就地转换为 fromVersion + 1；返回 false 表示迁移失败
    return true;
});
Structure::ClearMigrations(); // 测试/插件卸载清理
```

加载时若 `format_version < kLatestFormatVersion`，依次执行 `fromVersion → fromVersion+1 → ... → latest`；任一级失败或缺少迁移函数则返回对应 Parse/ScriptMigrate 错误码，不静默丢数据。高版本直接拒绝。

测试覆盖见 `tests/unit/TestShaderMaterial.cpp`、`tests/unit/TestVersionCompat.cpp`：

- `shader.parse_validate_and_compile`
- `material.params_binding_library_reuse_and_migration`
- `versioning.prefab_migration_chain`
- `versioning.blueprint_migration_and_api_versions`（蓝图节点注册表与 Lua API 的 `api_version` / `deprecated` 元数据，蓝图 v0→v1 迁移）
