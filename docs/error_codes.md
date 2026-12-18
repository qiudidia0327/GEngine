# GEngine 错误码表（`ge::ErrorCode`）

日志格式：`[YYYY-MM-DD HH:MM:SS.mmm][级别][模块][code] 消息`

| 段 | 范围 | 模块 |
|---|---|---|
| 0 | `0` | 成功 |
| 1xxx | 1000–1999 | 平台 / 窗口 / IO |
| 2xxx | 2000–2099 | 资源 |
| 3xxx | 3000–3099 | 场景 / 序列化 |
| 4xxx | 4000–4099 | 脚本（Lua） |
| 5xxx | 5000–5099 | 蓝图 |
| 6xxx | 6000–6099 | 物理 |
| 7xxx | 7000–7099 | AI / 网络 |
| 8xxx | 8000–8099 | 打包 / 导出 |
| 9xxx | 9000–9999 | 未知 / 测试 |

## 1xxx 平台 / 窗口 / IO

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 1001 | `WindowInitFailed` | SDL 窗口创建失败 | 无图形环境、驱动异常、参数非法 | 使用 `--headless`；检查显卡驱动 |
| 1002 | `GLContextFailed` | OpenGL 3.3 上下文创建失败 | 显卡不支持 3.3 / 远程桌面 | 更新驱动；无头测试不需要 GL |
| 1003 | `AudioInitFailed` | 音频设备初始化失败 | 无音频设备、独占被占用 | 更换设备；无头/无声模式忽略 |
| 1004 | `FileOpenFailed` | 文件打开失败 | 路径不存在、被占用 | 检查路径与权限 |
| 1005 | `FileReadFailed` | 文件读取失败 | IO 错误 | 检查磁盘/文件完整性 |
| 1006 | `FileWriteFailed` | 文件写入失败 | 目录不可写、磁盘满 | 检查路径与磁盘空间 |
| 1007 | `InvalidArgument` | 参数非法 | 调用方传参错误 | 校验参数（Lua/蓝图/AI 边界必须校验） |
| 1008 | `HeadlessUnsupported` | 无头模式不支持该功能 | 无头下调用了窗口/音频专属功能 | 测试中不要依赖 GUI 功能 |

## 2xxx 资源

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 2001 | `ResourceNotFound` | 资源不存在 | 路径错误、未导入 | 检查相对路径（相对工程根） |
| 2002 | `ResourceLoadFailed` | 资源加载失败 | 解码错误、依赖缺失 | 查看日志；重新导入 |
| 2003 | `ResourceFormatUnsupported` | 不支持的资源格式 | 扩展名不支持 | 使用 png/jpg/obj/ogg/wav |
| 2004 | `ResourceDecodeFailed` | 解码失败 | 文件损坏 | 用导入向导校验 |
| 2005 | `ResourceEmpty` | 资源内容为空 | 0 字节文件 | 重新导出资源 |
| 2010 | `ShaderParseFailed` | 着色器定义解析失败 | `.geshader` JSON 损坏、缺 vertex/fragment、format_version 过高或迁移失败 | 修复文件或用 `ShaderDefinition::RegisterMigration` 补充迁移 |
| 2011 | `MaterialParseFailed` | 材质解析失败 | `.gemat` JSON 损坏、缺 shader 字段、format_version 过高或迁移失败 | 修复材质文件或注册迁移 |
| 2012 | `ShaderCompileFailed` | 着色器编译/链接失败 | GLSL 语法/链接错误、参数 uniform 未声明 | 查看 `GLShaderProgram::Compile` 返回的错误列表并修复 GLSL |

## 3xxx 场景 / 序列化

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 3001 | `SceneFileNotFound` | 场景文件不存在 | 路径错误 | 检查 `--scene` / 工程设置 |
| 3002 | `SceneParseFailed` | JSON 解析失败 | 文件损坏、手改出错 | 用版本控制回滚 |
| 3003 | `SceneFormatVersionUnsupported` | 格式版本过高 | 用新版本引擎保存的文件被旧引擎打开 | 升级引擎；不会静默丢数据 |
| 3004 | `SceneMigrateFailed` | 版本迁移失败 | 迁移函数链缺失或数据异常 | 检查 `migrations` 表 |
| 3005 | `SceneSerializeFailed` | 序列化失败 | 文件不可写 | 检查目录权限 |
| 3006 | `NodeNotFound` | 节点不存在 | UID 失效 | 刷新场景树 |
| 3007 | `PrefabNotFound` | 预制体不存在 | `.geprefab` 缺失或对非实例节点同步 | 检查路径与实例链接 |
| 3008 | `PrefabParseFailed` | 预制体 JSON 解析失败 | 文件损坏或无 root 节点 | 修复 `.geprefab` 内容 |
| 3009 | `PrefabFormatVersionUnsupported` | 预制体格式版本过高 | 旧引擎打开新版本预制体 | 升级引擎 |

## 4xxx 脚本（Lua）

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 4001 | `ScriptCompileFailed` | Lua 编译/语法错误 | 语法错误 | 看「文件:行」定位并修复 |
| 4002 | `ScriptRuntimeError` | Lua 运行时错误 | nil 访问、类型错误 | 查看输出面板并「发给 AI」 |
| 4003 | `ScriptFileNotFound` | 脚本不存在 | 路径错误 | 检查脚本路径 |
| 4004 | `ScriptBindFailed` | 绑定注册失败 | API 注册冲突 | 检查 `LuaApiRegistry` |

## 5xxx 蓝图

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 5001 | `BlueprintParseFailed` | 蓝图 JSON 解析失败 | 文件损坏 | 回滚版本 |
| 5002 | `BlueprintNodeUnknown` | 未知蓝图节点类型 | 节点被删除/版本不匹配 | 更新引擎或替换节点 |
| 5003 | `BlueprintLinkInvalid` | 非法连线 | 类型不匹配 | 检查引脚类型 |
| 5004 | `BlueprintExecFailed` | 蓝图执行失败 | 运行时异常 | 查看错误日志 |
| 5005 | `BlueprintFormatVersionUnsupported` | 蓝图格式版本过高 | 新引擎保存的文件被旧引擎打开 | 升级引擎（不静默丢数据） |
| 5006 | `BlueprintMigrateFailed` | 蓝图版本迁移失败 | 迁移函数链缺失 | 检查迁移注册 |

## 6xxx 物理

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 6001 | `PhysicsWorldCreateFailed` | 物理世界创建失败 | 初始化错误 | 查看日志 |
| 6002 | `PhysicsBodyInvalid` | 刚体无效 | 节点无刚体组件 | 添加刚体组件 |

## 7xxx AI / 网络

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 7001 | `AiConfigInvalid` | AI 配置无效 | JSON 错误、缺字段 | 检查 `ai_config.local.json` |
| 7002 | `AiNetworkFailed` | 网络请求失败 | 断网、超时 | 自动降级 mock/只读，不阻塞 UI |
| 7003 | `AiProviderError` | Provider 返回错误 | 鉴权失败、限流 | 检查 Key / base_url / model |
| 7004 | `AiBudgetExceeded` | Token 预算超限 | 单次/每日超限 | 调整预算配置 |
| 7005 | `AiSensitiveBlocked` | 敏感文件被拦截 | 试图发送 `.git/`、`*.key` 等 | 不允许发送 |
| 7006 | `AiToolFailed` | AI 工具调用失败 | 参数错误、目标不存在 | 查看审计日志 `logs/ai_audit.log` |
| 7007 | `AiBridgeFailed` | 本地 Bridge 失败 | 端口占用、token 错误 | 重新开启 Bridge |

## 8xxx 打包 / 导出

| 错误码 | 名称 | 含义 | 常见原因 | 修复建议 |
|---|---|---|---|---|
| 8001 | `BuildConfigInvalid` | `.gebuild` 配置无效 | JSON 损坏、字段类型错误、缺名称/起始场景或 `format_version` 过高 | 用 `BuildConfig::LoadFromFile` 错误信息修正配置 |
| 8002 | `BuildStageFailed` | 打包阶段失败 | 起始场景不存在或越出工程根、`GERuntime` 未构建、复制可执行文件/读取资产失败 | 先构建 `GERuntime`；检查 `start_scene` 与 `output_dir` |
| 8003 | `BuildPackageFailed` | 打包产物失败 | `.gepak` 写入/读取/解压失败、条目路径非法或重复、导出后无头 smoke 验证未通过 | 查看 `logs/build_<name>.log` 与 `.gepak` 完整度；确认导出运行时能通过 `--headless --smoke` |

## 9xxx 未知 / 测试

| 错误码 | 名称 | 含义 |
|---|---|---|
| 9000 | `Unknown` | 未知错误 |
| 9001 | `TestFailed` | 测试失败 |
| 9002 | `CrashTest` | 崩溃转储测试标记 |

## 崩溃转储（2.1）

- Windows：`SetUnhandledExceptionFilter` + `MiniDumpWriteDump`。
- 产物：`logs/crash_<YYYYMMDD_HHMMSS>.dmp` + `logs/crash_<YYYYMMDD_HHMMSS>.log`（含异常码、地址、最后 200 条日志）。
- headless / agent 模式不弹框，直接以异常码作为退出码（例如访问违规 = `0xC0000005`）。
- 验证：`GEEditor.exe --headless --crash-test` 或集成测试 `integration.crash_handler_minidump_pipeline`。
