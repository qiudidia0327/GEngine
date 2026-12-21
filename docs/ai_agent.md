# AI Agent 系统（阶段15 + 15.1）

引擎内置 AI 助手：可插拔 Provider（OpenAI 兼容端点 / 本地 Mock）、工具调用循环、上下文裁剪、
可停靠 AI 面板、MCP 风格本地 Agent Bridge，以及 Token 预算 / 敏感文件禁发 / 审计日志 / 失败降级。
核心库 `ge_ai`（`src/ai/`）不依赖编辑器与 ImGui；编辑器通过 `EditorFacade` 接口提供选中信息、
应用提案（走 `UndoStack`）与动作执行。

## 1. 模块划分

| 文件 | 职责 |
|---|---|
| `platform/HttpClient.h` + `HttpClientWin.cpp` / `HttpClientPosix.cpp` | 同步 HTTP(S) 抽象；Windows 用 WinHTTP（仅出现在 platform 层），Linux 预留 stub |
| `ai/AIProvider.h` | Provider 抽象：`Chat(request, cancel)` / `TestConnection` / `ListModels` |
| `ai/MockProvider` | 本地离线 Provider：可脚本化响应队列（测试/演示），默认兜底回复，也是失败降级目标 |
| `ai/OpenAICompatProvider` | OpenAI 兼容 `POST <base_url>/chat/completions`：SSE 流式（`data:` 增量 content / tool_calls / usage）与普通 JSON 响应；兼容 DeepSeek/OpenRouter/本地 Ollama/中转站 |
| `ai/AiConfig` | `ai_config.local.json` 读写、Provider/权限/预算/上下文开关、Key 解析（env 优先）与掩码 |
| `ai/AiTypes` / `ai/AiDiff` | 消息/工具调用/提案结构、权限与风险枚举、行级 unified diff |
| `ai/AiSafety` | 敏感路径判定、Token 估算、`TokenBudget`、`AuditLog`（JSON Lines） |
| `ai/ToolRegistry` | 工具注册、OpenAI function schema / MCP tools 导出、参数校验与执行 |
| `ai/ContextBuilder` | 系统提示与裁剪上下文（场景树/选中/活动脚本/最近错误/Lua API 摘要） |
| `ai/AgentCore` | 工具调用循环（最多 5 轮）、预算检查、提案收集与自动/手动应用、同步 `RunTurn` 与异步 `StartTurn`/`PollTurn` |
| `ai/AgentBridgeServer` | cpp-httplib 本地 MCP 风格服务（127.0.0.1 随机端口、Bearer token、提案只读） |
| `ai/AiRuntime` | 编辑器侧门面：拥有配置/工具/预算/审计/AgentCore/Bridge，`Update()` 驱动异步回合 |
| `editor/ai_facade/AiEditorFacade` | `EditorFacade` 实现：选中描述、活动脚本、`Unwrap` 提案应用到 SceneEditor 命令 / 文件写命令（入 `ctx.undo`） |
| `editor/ai_panel/AiPanel` | AI 助手面板（Dock 窗口 `panel.ai` 与 `Workspace::AI` 共享状态）、设置弹窗、Diff 预览、权限/Bridge/上下文 chips |

## 2. 配置：`ai_config.local.json`（不入库，已在 `.gitignore`）

```json
{
  "format_version": 1,
  "providers": [
    {
      "id": "openai-compat",
      "type": "openai_compat",
      "name": "Qoder API",
      "base_url": "https://.../v1",
      "api_key_env": "GE_AI_KEY_QODER",
      "model": "qwen2.5-coder"
    },
    {
      "id": "local-ollama",
      "type": "openai_compat",
      "name": "本地 Ollama",
      "base_url": "http://127.0.0.1:11434/v1",
      "api_key": "",
      "model": "qwen2.5-coder"
    },
    { "id": "mock", "type": "mock", "name": "本地 Mock", "model": "mock-agent" }
  ],
  "active_provider": "mock",
  "bridge": { "enabled": false, "port": 0 },
  "permission": "confirm_every_time",
  "send_context": true,
  "budget": { "max_tokens_per_request": 8000, "max_tokens_per_day": 200000 },
  "request_timeout_sec": 120,
  "context": { "scene": true, "selection": true, "script": true, "errors": true, "lua_api": true }
}
```

- 缺失配置文件时使用默认配置（`mock` Provider，Bridge 关闭，每次确认）。
- 非法 JSON / 高版本 `format_version` → `AiConfigInvalid=7001` 并回退默认配置（不崩）。
- 未知 Provider 类型回退到本地 Mock 并 Warn；`openai_compat` 但 `base_url` 为空也回退 Mock。
- **Key 安全**：`api_key_env` 指定的环境变量非空时优先于 `api_key`；`MaskSecret` 形如 `sk-****abcd`；
  UI 设置弹窗用密码框编辑并只展示掩码；日志/审计只记录 Provider id / 类型 / 模型，从不打印 Key。
- `providers[].type` 预留 `anthropic` / `cli_bridge`（本阶段未实现，回退 mock）。

## 3. 工具清单（ToolRegistry）

所有工具参数在 `ToolRegistry::Call` 与各 handler 内做类型校验，非法参数 Warn 并返回安全错误（`InvalidArgument=1007` 或 `AiToolFailed=7006`）。
写工具**只生成提案**，不直接改场景/文件。

| 工具 | 风险 | 写 | 说明 |
|---|---|---|---|
| `scene.get_tree` | read_only | 否 | 场景树摘要（name/uid/kind/active/position/script/prefab/components，`max_depth`/`max_nodes` 限量） |
| `scene.get_node` | read_only | 否 | 节点完整 JSON（`uid` 或 `name`/`path`） |
| `scene.get_selected` | read_only | 否 | 场景编辑器当前选中的 UID 列表与摘要（经 `EditorFacade`） |
| `script.read` | read_only | 否 | 读取工程内文本文件；敏感路径/越界路径被拦截（`AiSensitiveBlocked=7005`） |
| `blueprint.read` | read_only | 否 | 读取 `.gebp` 文本并给出 name/node_count/link_count 摘要 |
| `logs.recent_errors` | read_only | 否 | 从日志环形缓冲提取最近 Error/Warn 行（`limit` 1..100） |
| `docs.lua_api.search` | read_only | 否 | 搜索 `LuaApiRegistry`（名称/签名/描述/api_version/deprecated） |
| `docs.blueprint_nodes.search` | read_only | 否 | 搜索 `BlueprintNodeRegistry` |
| `assets.list` | read_only | 否 | 列出 `assets/` 下文件（排除敏感路径，最多 200） |
| `project.info` | read_only | 否 | 工程根、场景名、节点数、Lua API/蓝图节点计数 |
| `script.write` | high_risk | 是 | 提案写入 `.gelua`：返回 unified diff；覆盖已存在文件 `high_risk=true`（永远确认），新建文件低风险 |
| `scene.create_node` | low_risk | 是 | 提案创建节点（`name`/`parent_uid`/`parent_path`/`position`/`script_path`） |
| `scene.set_property` | low_risk | 是 | 提案修改 `name`/`position`/`rotation`/`scale`/`active`/`script_path` |
| `scene.add_component` | low_risk | 是 | 提案添加已注册组件并可附带 `properties` |
| `editor.play` / `editor.stop` | low_risk | 是 | 经 `EditorFacade::ExecuteEditorAction` 执行 Play/Stop（需确认） |
| `tests.run_headless` | low_risk | 是 | 经 `EditorFacade::RunHeadlessTests`；编辑器内默认返回“请使用外部 `scripts/run_tests_isolated.ps1`” |

提案结构（`AiProposal`）：`id` / `tool` / `summary` / `target` / `diff` / `payload` / `high_risk` / `status`(`pending|applied|rejected`) / `result_message`。
`AgentCore` 为每个提案生成唯一 id 并写入 `core.Proposals()`，UI 与测试均可按 id 查找。

## 4. 权限档位与应用流程

| 档位 | 行为 |
|---|---|
| `read_only`（只读） | 写工具调用直接被拦截（审计 `blocked` reason=permission），不产生提案；`ApplyProposal` 也拒绝 |
| `confirm_every_time`（默认） | 所有写工具只产生提案，用户在 AI 面板点「应用」才执行；「放弃」记录 reject |
| `auto_approve_low_risk` | 低风险且 `!high_risk` 的提案在工具调用时自动应用（仍经 `UndoStack`，可 Ctrl+Z）；`high_risk`（覆盖现有文件等）永远保持待确认 |

应用（`AiEditorFacade::ApplyProposal`，主线程）：
- `script.write`：写盘 + `AiFileWriteCommand` 入 `ctx.undo`（Execute 写新内容 / Undo 写回旧内容或删除新建文件），并通知代码编辑器 `ReloadIfOpen` 与 Lua `ReloadScript` 热重载。
- `scene.*`：调用 `SceneEditor::AddNode` / `SetNodeTransform` / `RenameNode` / `SetNodeActive` / `SetNodeScriptPath` / `AddComponent` / `ApplyComponentJson`，自动进入共享 `UndoStack`。
- Play 模式（`!SceneEditor::IsEditable()`）拒绝场景修改。

## 5. AgentCore 循环与异步

- 每回合最多 `kMaxToolRounds=5` 轮 provider 调用；消息历史最多保留 60 条（裁剪后不以孤立 Tool 消息开头）。
- 每轮调用前做预算检查：`EstimateTokens(messages) + 512 输出预留 + tools schema` 对比 `max_tokens_per_request` / `max_tokens_per_day`；
  超限返回 `AiBudgetExceeded=7004`、写审计 `blocked`、不调用 Provider。
- 每次响应记录 `prompt_tokens` / `completion_tokens`（Provider 未返回 usage 时用估算），写入 `TokenBudget` 与审计 `chat`。
- Provider 失败（网络/HTTP/异常）且非 mock 类型时，自动降级调用 `MockProvider` 兜底（记录审计 `fallback`、`result.degraded=true`、UI 显示“已降级到本地 Mock”），不阻塞 UI。
- 同步 `RunTurn`：测试/无头直接驱动；异步 `StartTurn` + 主线程 `PollTurn`：
  - 仅 Provider `Chat(request, cancel)` 在**工作线程**执行（结果通过 `std::atomic` + join 回主线程）；
  - 工具执行、提案写入、自动应用、`UndoStack`、审计/预算均回到主线程；
  - `Cancel()` 设置取消标志（WinHTTP 在读完当前块后返回 cancelled，Mock 立即响应），`PollTurn` 返回 `cancelled=true`；
  - 析构 / `AiRuntime::Shutdown` 调用 `WaitForIdle()` 取消并 join 工作线程。
- `Ctx` 来源：`AiRuntime` 设置 `contextProvider` = `ContextBuilder::BuildContext`；`send_context=false` 时不附带任何上下文（仅系统提示）。

## 6. ContextBuilder

`SystemPrompt()` 说明引擎与提案规则；`BuildContext(inputs, options)` 在 `maxChars`（默认 6000）内按 chips 拼接：
当前场景摘要（最多 40 节点，深度 3）、当前选中（`EditorFacade::DescribeSelection`）、活动脚本（经 `ResolveToolPath`，敏感路径跳过，最多 2000 字符）、最近错误（默认 8 条，来自日志环形缓冲）、Lua API 摘要（默认 40 条，含 `api_version` 与 `[deprecated]` 标记）。
上下文只发送裁剪摘要，默认不发送整个工程。

## 7. 本地 Agent Bridge（MCP 风格，默认关闭）

- 仅绑定 `127.0.0.1`，端口 `0` = 随机空闲端口（`bridge.port` 可固定）；默认关闭，AI 面板勾选或配置 `bridge.enabled=true` 才启动。
- 启动时生成 32 位十六进制随机 Bearer Token 写入 `logs/agent_bridge_token`（若已有则复用），面板显示端口与 Token 并可复制。
- 鉴权：请求头 `Authorization: Bearer <token>`，缺失/错误返回 401；所有请求记录到 `logs/ai_bridge.log`。
- 端点：
  - `GET /mcp/tools`（别名 `GET /tools`）→ `{"protocol":"mcp","version":"1.0","tools":[{name,description,inputSchema,risk,write,requires_confirmation}...]}`
  - `POST /mcp`（JSON-RPC 2.0）：`initialize` / `tools/list` / `tools/call`（`params:{name,arguments}`）。
    `tools/call` 结果：`{"content":[{"type":"text","text":"..."}],"isError":bool,"output":{...},"proposal":{...}?}`。
  - `POST /mcp/tools/call`（别名 `POST /tools/call`）：body `{"name":"tool","arguments":{...}}` → `{ok,tool,text,output,proposal?,blocked?,error?}`。
- 写工具经 Bridge 调用**只返回提案**（含 diff/payload），绝不直接修改工程；提案由引擎内用户确认后应用。
- 外部 IDE 连接示例（PowerShell）：

```powershell
$token = Get-Content logs\agent_bridge_token -Raw
$token = $token.Trim()
$headers = @{ Authorization = "Bearer $token" }
# 列出工具
Invoke-RestMethod -Uri "http://127.0.0.1:<port>/mcp/tools" -Headers $headers
# JSON-RPC 调用只读工具
$body = '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"scene.get_tree","arguments":{}}}'
Invoke-RestMethod -Uri "http://127.0.0.1:<port>/mcp" -Method Post -Headers $headers -ContentType "application/json" -Body $body
# 写工具：只返回提案
$edit = '{"name":"script.write","arguments":{"path":"assets/scripts/hero.gelua","content":"local hp = 10\n"}}'
Invoke-RestMethod -Uri "http://127.0.0.1:<port>/mcp/tools/call" -Method Post -Headers $headers -ContentType "application/json" -Body $edit
```

## 8. 15.1 安全与成本

- **Token 预算**：`budget.max_tokens_per_request` / `budget.max_tokens_per_day` 可配置；`TokenBudget` 按本地日期滚动重置；超限停止本轮并提示（`AiBudgetExceeded=7004`）。
- **敏感文件禁发**：`IsSensitivePath` 拦截 `.git/`、`ai_config.local.json`、`*.key`、`*.pem`、`*.dmp`、`logs/`、`agent_bridge_token`；`script.read` / `script.write` / `blueprint.read` / `assets.list` / `ContextBuilder` 均应用；越出工程根目录的路径同样拦截（`AiSensitiveBlocked=7005`）。
- **审计日志**：`logs/ai_audit.log` 每行一个 JSON（`time`、`event` 与字段），事件包括：
  `chat`（provider/model/tokens/round/degraded）、`tool_call`、`proposal`、`apply`、`apply_failed`、`reject`、`blocked`（预算/权限/敏感路径）、`fallback`、`user_message`、`permission_changed`、`provider_changed`、`context_toggled`、`config_saved`、`bridge`。
- **失败降级**：远程 Provider 失败自动降级本地 Mock；只读档位下写工具禁用作为只读模式兜底；网络请求在工作线程并带连接 10s / 总超时（默认 120s）与取消。
- **Key 掩码**：发送给模型/UI/审计前均不包含 Key；设置界面以密码框 + 掩码显示。

## 9. AI 面板

- Dock 窗口 `panel.ai`（默认停靠右侧，与检查器同组）与工作区 `AI`（Ctrl+6 / 菜单 AI）共享同一 `AiRuntime` 状态。
- 顶栏：Provider 下拉、模型输入、权限档位下拉、设置弹窗（Provider base_url/model/api_key_env/掩码 api_key、保存配置、配置文件路径）、本地 Agent Bridge 开关 + 地址/Token/复制、上下文总开关与 5 个上下文 chips。
- 状态行：今日 Token 用量 / 每日上限 / 单次上限、降级指示、思考中指示、错误提示。
- 对话区：用户 / AI / 工具结果消息；提案区按提案展示状态、Diff 预览（绿加红减）与「应用 / 放弃」（高危标注必须确认）。
- 底部输入框 + 发送 / 停止（取消当前回合）。
- 输出面板每行右键菜单「把这条错误发给 AI」：自动切到 AI 工作区并把该日志行作为消息发送。

## 9.1 新手连接向导与异步测试（阶段18）

- **8 个内置预设**（`ai::BuiltinAiPresets()`，全部走 OpenAI 兼容 `/chat/completions`）：DeepSeek、通义千问（阿里云百炼）、智谱 GLM、Kimi（月之暗面）、硅基流动 SiliconFlow、OpenAI、本地 Ollama（`http://127.0.0.1:11434/v1`，无需 Key）、自定义 OpenAI 兼容（中转站/自建服务）。每个预设含默认 Base URL、模型、获取 Key 网址与是否需要 Key。
- **配置生成**：`MakeProviderFromPreset(preset, apiKey)` 生成 `AiProviderConfig`；`UpsertProvider(config, provider)` 按 id 原地更新（保持列表顺序）或追加；`AiConfig::IsUsingMockProvider()` 判断当前是否离线模拟模式。
- **异步连接测试**：`AiRuntime::StartConnectionTest(provider)` 在工作线程调用 `CreateProvider(provider)->TestConnection`，UI 通过 `ConnectionTestState()`（`Idle/Running/Success/Failed`）与 `ConnectionTestMessage()` 轮询；`Update()` 在完成后 join 线程；`ResetConnectionTest()` 在切换预设或保存后清空状态；`Shutdown()`/析构也会 join，保证网络请求不阻塞编辑器。
- **AI 面板（新手友好）**：
  - 当前为 Mock 时顶部显示横幅「当前使用离线模拟模式」+ 主按钮「连接真实 AI 模型」+「连接与高级设置」；
  - 已配置真实 Provider 时显示「已连接：<名称> · <模型>」+「测试连接」+「连接与高级设置」；
  - 空会话显示欢迎说明与 3 个快捷提问按钮（介绍场景 / 写旋转脚本 / 检查最近错误），点击即发送；
  - 权限档位/上下文 chips/Token 预算/外部 IDE Bridge 全部收纳到「AI 连接向导」窗口底部的「高级设置」折叠区。
- **「AI 连接向导」窗口**（`EditorContext::showAiConnect`，由 `EditorShell` 每帧调用 `DrawAiConnectWindow`）：
  1. 服务商卡片网格（含「离线模拟 Mock」卡片可一键切回）；
  2. 表单：Base URL、模型、API Key（密码框 + 显示开关）、获取 Key 页面（打开默认浏览器或复制网址）、高级环境变量 `api_key_env`；
  3. 「测试连接」（异步，不阻塞 UI）、「保存并启用」（写入 `ai_config.local.json`、切换 active provider 并重建 Provider）、「取消」；本地校验：Base URL 必须 `http(s)://`、模型非空、需要 Key 的预设必须提供 Key 或有效环境变量。
- **外部 IDE Bridge 引导**：开启后显示 `Endpoint: http://127.0.0.1:<port>/mcp`、Bearer Token，可复制 Endpoint / Token / 完整连接信息，并说明本服务提供 `POST /mcp`（JSON-RPC：initialize / tools/list / tools/call），只监听 127.0.0.1。

## 9.2 MCP 状态/活动监控与代码编辑器行内 AI（Ctrl+K）

- **McpMonitor（`src/ai/McpMonitor.h/.cpp`）**：读取 `logs/mcp_status/<pid>.json`（`McpServerInfo`：pid/transport/port/client/projectRoot/version/心跳/最近调用/调用计数，`stale`=心跳超 30s）与 `logs/mcp_activity.jsonl`（`McpActivityEvent`：kind/tool/ok/durationMs/summary）。活动流按 offset 增量读取（单帧限量、文件轮转后重置、环形保留 200 条）；`Tick()` 由 AI 面板每帧调用（状态 1s、活动 0.5s 节流）。日志目录解析顺序：`GE_MCP_LOG_DIR` → `paths::EngineRoot()/logs` → `ProjectRoot()/logs` → 可执行文件 `../../logs`。`StartHttp/StopHttp/InstallClients` 以隐藏进程调用 `scripts/start_mcp_http.ps1` / `install_mcp.ps1`。
- **AI 面板「MCP 状态 / 活动流」区**（`AiPanel.cpp` 的 `DrawMcpSection`）：server 卡片（存活/过期、传输、PID、端口、客户端、工程、版本、心跳、最近调用）、活动流（`ai_request`/`ai_response` 渲染为对话气泡，其余为紧凑行）、空状态提示与刷新/启动/停止/安装按钮。
- **行内 AI（Ctrl+K）**：`CodeEditor`（`src/editor/code_editor/CodeEditor.*`）在编辑区按 Ctrl+K（Ctrl+I 可选）弹出单行输入框（`InlineAiSession`，`src/editor/code_editor/InlineAi.*`），状态机 `Input → Generating → Preview → Accept/Reject/Regenerate/Cancel/Error`；提交后经 `AiRuntime::RequestInlineEdit(instruction, InlineEditContext, callback)` 在工作线程调用当前 Provider（Mock 离线可用，`EnqueueInlineMockReply` 供测试/演示注入），回调在 `AiRuntime::Update()` 主线程触发。
- **替换与撤销**：无选区替换鼠标所在整行，有选区替换选区文本；`BuildInlineReplacement` 从回复提取代码块并生成 `ai::UnifiedDiff` 预览；接受时走 `CodeEditor::ApplyAiReplacement → ReplaceBufferText → onProgrammaticEdit`，进入共享撤销栈，可 Ctrl+Z 撤销。
- **演示钩子**：环境变量 `GE_DEMO_INLINE_AI=1` 时，`MultiTabCodeEditor` 自动打开示例脚本，`CodeEditor` 首次绘制直接展示离线 Mock 预览（截图用，不联网）。
- 快捷键帮助/快捷键列表位于共享文件 `src/editor/panels/Panels.cpp`（本模块不拥有），需协调者在帮助面板补充 Ctrl+K 说明；`docs/shortcuts.md` 由协调者更新。

## 10. 测试（`tests/unit/TestAiAgent.cpp` 及新增 `TestAiInline.cpp` / `TestMcpMonitor.cpp`，全部无头）

| 测试 | 覆盖 |
|---|---|
| `ai.config_key_masking_and_sensitive_paths` | 敏感路径列表、Key 掩码、配置解析/保存往返、env 解析、非法 JSON/高版本 |
| `ai.tool_registry_read_and_proposals` | 全部读工具、路径越界/敏感拦截、写工具只返回提案与 diff/high_risk、参数校验 |
| `ai.agent_mock_chat_proposal_apply_and_undo` | Mock 对话 → 3 个提案 → 应用脚本写（含 Ctrl+Z 撤销/重做）→ 拒绝属性提案 → 应用创建节点并撤销 → 审计事件齐全 |
| `ai.permission_tiers_and_auto_approve` | 只读档拦截写工具；自动低风险档自动应用创建节点但保留高危覆盖提案待确认；自动应用可撤销 |
| `ai.token_budget_blocks_and_audits` | 预算单测（单次/每日/重置）；超预算不调用 Provider；同步与异步都返回 `AiBudgetExceeded`；审计 `blocked` |
| `ai.provider_failure_falls_back_to_mock` | 同步/异步失败降级到 Mock（`degraded=true`、审计 `fallback`）、异步取消 |
| `ai.openai_compat_sse_and_plain_json` | URL/响应解析、本地 127.0.0.1 mock OpenAI 服务上的 WinHTTP SSE 文本与工具调用分片、非流式 JSON、Authorization/model/tools 校验 |
| `ai.agent_bridge_auth_tools_and_proposals` | 无/错 Token 401；`GET /mcp/tools`；JSON-RPC `tools/list`/`tools/call`；写工具只返回提案不改文件；敏感路径 blocked；桥接日志落盘 |
| `ai.context_builder_clips_and_respects_privacy` | 隐私总开关、节点/字符裁剪、敏感脚本跳过、chips 独立开关、错误日志收集 |
| `ai.runtime_async_turn_bridge_toggle_and_budget` | AiRuntime Initialize/异步回合/权限与上下文切换/Bridge 开关/配置保存/紧预算配置拦截 |
| `ai.editor_facade_applies_scene_proposals_and_actions` | 选中描述、活动脚本、set_property/create_node/add_component 提案应用与逐步撤销、未知动作/工具安全失败 |
| `ai.presets_and_async_connection_test` | 8 个服务商预设字段/Key 需求/本地 Ollama 地址；`MakeProviderFromPreset`/`UpsertProvider` 顺序与去重；`AiRuntime::StartConnectionTest` 异步测试与状态轮询/重置 |
| `ai.inline_edit_mock_request`（TestAiInline） | `RequestInlineEdit` 注入 Mock 回复、`Update()` 回调、取消与错误路径 |
| `inline.session_state_machine_and_diff`（TestAiInline） | 输入→生成→预览→接受/拒绝/重新生成/取消/错误；整行替换、选区替换、代码块提取与 diff 构造；接受后经 CodeEditor 撤销栈可 Ctrl+Z |
| `mcp.status_parse_activity_incremental_cli`（TestMcpMonitor） | 状态 JSON 解析/stale 判定、活动行解析、增量读取与轮转重置、`--status --json` 子进程冒烟、`install_mcp.ps1 -ListClients/-DryRun` 内容检查 |

## 11. 预留与限制

- `AnthropicProvider` 与 `CliBridgeProvider` 未实现（类型字段预留，未知类型回退 Mock）；后续可在 `CreateProvider` 注册。
- `tests.run_headless` 在编辑器内不启子进程（返回明确失败提示），避免在 UI 线程阻塞；可通过外部隔离脚本运行。
- Bridge 请求在 httplib 工作线程执行工具读取；工具调用在 Bridge 内部串行化。外部 IDE 通过 Bridge 写入永远只产生提案，不会绕过主线程编辑。
- Linux HTTP 后端为 stub（`HttpClientPosix.cpp`），Provider 自动降级 Mock；`platform/` 抽象已隔离 WinHTTP，核心不直接包含 `Windows.h`。
